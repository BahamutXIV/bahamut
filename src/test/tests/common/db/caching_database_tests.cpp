#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "db/binding.h"
#include "db/caching_database.h"
#include "db/libmariadb/libmariadb_connection.h"
#include "db/libmariadb/libmariadb_database.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "log/warning_capture.h"
#include "settings.h"

namespace
{

constexpr unsigned int kConnectionErrorErrno = 2006;
constexpr unsigned int kOtherErrorErrno      = 1064;

struct BindRecord
{
    int                     index;
    bahamut::db::BoundValue value;
};

struct TestState
{
    int prepareCalls        = 0;
    int connectionCreations = 0;
    int executeQueryCalls   = 0;
    int executeUpdateCalls  = 0;

    std::vector<BindRecord> binds;

    int  remainingConnectionErrorThrows = 0;
    bool throwOtherError                = false;

    int                   remainingConnectionCreationThrows = 0;
    int                   connectionCreationAttempts        = 0;
    std::string           writerToken;
    bool                  writerSchemaMissing           = false;
    bool                  supersedeOnLoss               = false;
    int                   writerChecks                  = 0;
    bool                  writerBusy                    = false;
    int                   busyChecksRemaining           = 0;
    int                   lostConnectionChecksRemaining = 0;
    std::uint64_t         busyHolder                    = 0;
    std::vector<int>      claimWaits;
    std::function<void()> beforeExecute;
};

class FakeResultSet : public bahamut::db::ResultSet
{
public:
    FakeResultSet(std::string query, bahamut::db::ResultSetType type, std::size_t rowsAffected)
    : ResultSet(std::move(query), type, rowsAffected)
    {
    }

protected:
    bool RawNext() override
    {
        return false;
    }

    std::size_t RawRowsCount() const override
    {
        return 0;
    }

    std::size_t RawColumnCount() const override
    {
        return 0;
    }

    bool RawIsNull(const std::string&) const override
    {
        return false;
    }

    std::string RawColumnLabel(std::uint32_t) const override
    {
        return {};
    }

    std::int64_t RawGetInt64(const std::string&) const override
    {
        return 0;
    }

    std::uint64_t RawGetUInt64(const std::string&) const override
    {
        return 0;
    }

    std::int32_t RawGetInt32(const std::string&) const override
    {
        return 0;
    }

    std::uint32_t RawGetUInt32(const std::string&) const override
    {
        return 0;
    }

    std::int16_t RawGetInt16(const std::string&) const override
    {
        return 0;
    }

    std::uint16_t RawGetUInt16(const std::string&) const override
    {
        return 0;
    }

    std::int8_t RawGetInt8(const std::string&) const override
    {
        return 0;
    }

    std::uint8_t RawGetUInt8(const std::string&) const override
    {
        return 0;
    }

    bool RawGetBool(const std::string&) const override
    {
        return false;
    }

    float RawGetFloat(const std::string&) const override
    {
        return 0.0f;
    }

    double RawGetDouble(const std::string&) const override
    {
        return 0.0;
    }

    std::string RawGetString(const std::string&) const override
    {
        return {};
    }

    std::string RawGetBlobBytes(const std::string&) const override
    {
        return {};
    }
};

void MaybeThrow(TestState& state)
{
    if (state.remainingConnectionErrorThrows > 0)
    {
        --state.remainingConnectionErrorThrows;
        if (state.supersedeOnLoss)
        {
            state.writerToken = "successor";
        }
        throw bahamut::db::DbBackendError("connection lost", kConnectionErrorErrno);
    }
    if (state.throwOtherError)
    {
        throw bahamut::db::DbBackendError("syntax error", kOtherErrorErrno);
    }
}

class FakePreparedStatement : public bahamut::db::PreparedStatement
{
public:
    explicit FakePreparedStatement(TestState& state)
    : state_(state)
    {
    }

    void Bind(int index, const bahamut::db::BoundValue& value) override
    {
        state_.binds.push_back({ index, value });
    }

    std::unique_ptr<bahamut::db::ResultSet> ExecuteQuery(const std::string& query) override
    {
        if (state_.beforeExecute)
        {
            state_.beforeExecute();
        }
        ++state_.executeQueryCalls;
        MaybeThrow(state_);
        return std::make_unique<FakeResultSet>(query, bahamut::db::ResultSetType::Select, 0);
    }

    std::unique_ptr<bahamut::db::ResultSet> ExecuteUpdate(const std::string& query) override
    {
        ++state_.executeUpdateCalls;
        MaybeThrow(state_);
        return std::make_unique<FakeResultSet>(query, bahamut::db::ResultSetType::Update, 1);
    }

private:
    TestState& state_;
};

class FakeConnection : public bahamut::db::Connection
{
public:
    explicit FakeConnection(TestState& state)
    : state_(state)
    {
    }

    std::unique_ptr<bahamut::db::PreparedStatement> Prepare(const std::string&) override
    {
        ++state_.prepareCalls;
        return std::make_unique<FakePreparedStatement>(state_);
    }

    std::string Version() override
    {
        return "fake-1.0";
    }

    std::string DriverVersion() override
    {
        return "fake-driver-1.0";
    }

    bool IsConnectionError(const std::exception& e) const override
    {
        const auto* backendError = dynamic_cast<const bahamut::db::DbBackendError*>(&e);
        return backendError != nullptr && backendError->errnum == kConnectionErrorErrno;
    }

    std::string RequireMapWriter(const bahamut::db::MapWriterClaim& claim) override
    {
        ++state_.writerChecks;
        state_.claimWaits.push_back(claim.lockWaitSeconds);
        if (state_.lostConnectionChecksRemaining > 0)
        {
            --state_.lostConnectionChecksRemaining;
            throw bahamut::db::DbBackendError("connection lost", kConnectionErrorErrno);
        }
        if (state_.writerBusy || state_.busyChecksRemaining > 0)
        {
            if (state_.busyChecksRemaining > 0)
            {
                --state_.busyChecksRemaining;
            }
            throw bahamut::db::DbWriterBusyError("lock busy", state_.busyHolder);
        }
        if (state_.writerSchemaMissing)
        {
            throw bahamut::db::DbWriterOwnershipError("missing ownership schema");
        }
        if (claim.initial)
        {
            state_.writerToken = claim.token;
        }
        else if (state_.writerToken != claim.token)
        {
            throw bahamut::db::DbWriterOwnershipError("superseded ownership");
        }
        return "fakedb";
    }

private:
    TestState& state_;
};

class FakeCachingDatabase : public bahamut::db::CachingDatabase
{
public:
    explicit FakeCachingDatabase(TestState& state)
    : state_(state)
    {
    }

protected:
    std::unique_ptr<bahamut::db::Connection> CreateConnection() override
    {
        ++state_.connectionCreationAttempts;
        if (state_.remainingConnectionCreationThrows > 0)
        {
            --state_.remainingConnectionCreationThrows;
            throw bahamut::db::DbBackendError("connection refused", kConnectionErrorErrno);
        }

        ++state_.connectionCreations;
        return std::make_unique<FakeConnection>(state_);
    }

private:
    TestState& state_;
};

FakeCachingDatabase& MakeDatabase(TestState& state)
{
    static std::vector<std::unique_ptr<FakeCachingDatabase>> databases;
    databases.push_back(std::make_unique<FakeCachingDatabase>(state));
    return *databases.back();
}

TEST_CASE("Caching database caches one statement per query text", "[common][database][caching-database]")
{
    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    const std::unique_ptr<bahamut::db::ResultSet> first  = db.Execute("SELECT 1", {});
    const std::unique_ptr<bahamut::db::ResultSet> second = db.Execute("SELECT 1", {});

    BAHAMUT_REQUIRE((first != nullptr && second != nullptr), "both executions of the same query should succeed");
    BAHAMUT_REQUIRE(state.prepareCalls == 1, "the second execution of the same query text should reuse the cached statement");
    BAHAMUT_REQUIRE(state.executeQueryCalls == 2, "each execution should still run the query");
}

TEST_CASE("Caching database binds parameters one-indexed and in order", "[common][database][caching-database]")
{
    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    const std::vector<bahamut::db::BoundValue> params =
        bahamut::db::detail::lowerBoundValues(static_cast<std::int32_t>(10), std::string("abc"));

    db.Execute("SELECT ?, ?", params);

    BAHAMUT_REQUIRE(state.binds.size() == 2, "bind should be called once per parameter");
    if (state.binds.size() == 2)
    {
        BAHAMUT_REQUIRE(state.binds[0].index == 1, "the first parameter should bind at 1-indexed slot 1");
        BAHAMUT_REQUIRE((std::holds_alternative<std::int32_t>(state.binds[0].value) && std::get<std::int32_t>(state.binds[0].value) == 10), "the first parameter's value should be preserved");
        BAHAMUT_REQUIRE(state.binds[1].index == 2, "the second parameter should bind at 1-indexed slot 2");
        BAHAMUT_REQUIRE((std::holds_alternative<std::string>(state.binds[1].value) && std::get<std::string>(state.binds[1].value) == "abc"), "the second parameter's value should be preserved");
    }
}

TEST_CASE("Caching database routes selects to ExecuteQuery and updates to ExecuteUpdate", "[common][database][caching-database]")
{
    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    db.Execute("SELECT 1", {});
    db.Execute("UPDATE foo SET a = 1", {});

    BAHAMUT_REQUIRE(state.executeQueryCalls == 1, "a Select-classified query should route to ExecuteQuery");
    BAHAMUT_REQUIRE(state.executeUpdateCalls == 1, "an Update-classified query should route to ExecuteUpdate");
}

TEST_CASE("Caching database slow query log follows its setting", "[common][database][caching-database]")
{
    struct RestoreLogSettings
    {
        bahamut::common::LogSettings previous = bahamut::common::ActiveLogSettings();

        ~RestoreLogSettings()
        {
            bahamut::common::ShutdownLog();
            bahamut::common::UninstallWarningCapture();
            bahamut::common::SetActiveLogSettings(previous);
        }
    };

    const RestoreLogSettings                            restore;
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("caching_database_tests", "TestSlowQueryLog");

    const auto capturedLine = [&](bool enabled)
    {
        bahamut::common::LogSettings settings;
        settings.sqlSlowQueryLogEnable   = enabled;
        settings.sqlSlowQueryWarningTime = 0;
        bahamut::common::SetActiveLogSettings(settings);
        bahamut::common::InitializeLog("testsvc", (tempDirectory.Path() / "slow-query.log").string());
        bahamut::common::InstallWarningCapture();
        bahamut::common::ResetWarningCapture();

        TestState state;
        state.beforeExecute = []()
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        };
        REQUIRE(MakeDatabase(state).Execute("SELECT 1", {}) != nullptr);

        // Shutting down flushes the asynchronous logger into the capture sink.
        bahamut::common::ShutdownLog();
        std::string line = bahamut::common::FirstCapturedLine();
        bahamut::common::UninstallWarningCapture();
        return line;
    };

    const std::string enabledLine = capturedLine(true);
    CHECK(enabledLine.find("SQL query took") != std::string::npos);
    CHECK(enabledLine.find("SELECT 1") != std::string::npos);
    CHECK(capturedLine(false).empty());
}

TEST_CASE("Caching database returns null for an invalid query without touching the connection", "[common][database][caching-database]")
{
    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    state.throwOtherError = true;
    db.Execute("SELECT 1", {});
    state.throwOtherError            = false;
    const int creationsBeforeInvalid = state.connectionCreations;

    const std::unique_ptr<bahamut::db::ResultSet> result = db.Execute("GARBAGE QUERY", {});

    BAHAMUT_REQUIRE(result == nullptr, "an unrecognized leading keyword should return nullptr");
    BAHAMUT_REQUIRE(state.connectionCreations == creationsBeforeInvalid, "an invalid query should never reach the connection");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == 0, "a rejected query should clear LastErrorNumber");
}

TEST_CASE("Caching database rejects a content-invalid query", "[common][database][caching-database]")
{
    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    const std::unique_ptr<bahamut::db::ResultSet> result = db.Execute("SELECT 1; SELECT 2", {});

    BAHAMUT_REQUIRE(result == nullptr, "a query with an embedded semicolon should return nullptr");
    BAHAMUT_REQUIRE(state.connectionCreations == 0, "content-invalid queries should never reach the connection");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == 0, "a rejected query should clear LastErrorNumber");
}

TEST_CASE("Caching database reconnects and retries after a connection error", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);

    TestState state;
    state.remainingConnectionErrorThrows = 1;
    FakeCachingDatabase& db              = MakeDatabase(state);

    const std::unique_ptr<bahamut::db::ResultSet> result = db.Execute("SELECT 1", {});

    BAHAMUT_REQUIRE(result != nullptr, "the retried execution should succeed");
    BAHAMUT_REQUIRE(state.connectionCreations == 2, "a connection error should create a fresh connection for the retry");
    BAHAMUT_REQUIRE(state.prepareCalls == 2, "the retry should re-prepare after the statement cache is cleared");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == 0, "a successful retry should reset LastErrorNumber to 0");
}

TEST_CASE("Caching database returns null and sets the last error number for a non-connection error", "[common][database][caching-database]")
{
    TestState state;
    state.throwOtherError   = true;
    FakeCachingDatabase& db = MakeDatabase(state);

    const std::unique_ptr<bahamut::db::ResultSet> result = db.Execute("SELECT 1", {});

    BAHAMUT_REQUIRE(result == nullptr, "a non-connection error should return nullptr");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == kOtherErrorErrno, "a non-connection error should set LastErrorNumber to its errnum");
}

TEST_CASE("Caching database success resets the last error number to zero", "[common][database][caching-database]")
{
    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    const std::unique_ptr<bahamut::db::ResultSet> result = db.Execute("SELECT 1", {});

    BAHAMUT_REQUIRE(result != nullptr, "the execution should succeed");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == 0, "a successful execute should reset LastErrorNumber to 0");
}

TEST_CASE("Caching database does not re-execute a write hit by a connection error", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);

    TestState state;
    state.remainingConnectionErrorThrows = 1;
    FakeCachingDatabase& db              = MakeDatabase(state);

    const std::unique_ptr<bahamut::db::ResultSet> firstResult = db.Execute("UPDATE foo SET a = 1", {});

    BAHAMUT_REQUIRE(firstResult == nullptr, "a write hit by a connection error should return nullptr");
    BAHAMUT_REQUIRE(state.executeUpdateCalls == 1, "a write hit by a connection error must not be re-executed");
    BAHAMUT_REQUIRE(state.connectionCreations == 2, "the failed write should still probe reachability by reconnecting");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == kConnectionErrorErrno, "the ambiguous write should surface the original errnum");

    const std::unique_ptr<bahamut::db::ResultSet> secondResult = db.Execute("UPDATE foo SET a = 2", {});

    BAHAMUT_REQUIRE(secondResult != nullptr, "a following write should succeed on the fresh connection");
    BAHAMUT_REQUIRE(state.executeUpdateCalls == 2, "the following write should be attempted exactly once");
    BAHAMUT_REQUIRE(state.connectionCreations == 2, "a healthy connection should not be recreated again");
}

TEST_CASE("Caching database read survives a failed reconnect attempt", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 2.0);

    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    BAHAMUT_REQUIRE(db.Execute("SELECT 1", {}) != nullptr, "the initial read should succeed");

    state.remainingConnectionErrorThrows    = 1;
    state.remainingConnectionCreationThrows = 1;

    const std::unique_ptr<bahamut::db::ResultSet> result = db.Execute("SELECT 2", {});

    BAHAMUT_REQUIRE(result != nullptr, "a read should still succeed when the first reconnect attempt fails");
    BAHAMUT_REQUIRE(state.connectionCreationAttempts == 3, "the layer should attempt the initial connect, the failing reconnect, then a successful one");
    BAHAMUT_REQUIRE(state.connectionCreations == 2, "only the successful reconnect should yield a connection");
    BAHAMUT_REQUIRE(state.executeQueryCalls == 3, "the read should be re-executed once the reconnect succeeds");
}

TEST_CASE("Caching database abandons a transaction after a connection loss", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);

    TestState            state;
    FakeCachingDatabase& db = MakeDatabase(state);

    const std::unique_ptr<bahamut::db::ResultSet> startResult = db.Execute("START TRANSACTION", {});
    BAHAMUT_REQUIRE(startResult != nullptr, "START TRANSACTION should succeed");

    state.remainingConnectionErrorThrows                          = 1;
    const std::unique_ptr<bahamut::db::ResultSet> deadWriteResult = db.Execute("UPDATE foo SET a = 1", {});
    BAHAMUT_REQUIRE(deadWriteResult == nullptr, "a write that loses the connection mid-transaction should return nullptr");
    const int updateCallsAfterDeath = state.executeUpdateCalls;

    const std::unique_ptr<bahamut::db::ResultSet> rejectedWriteResult = db.Execute("UPDATE foo SET a = 2", {});
    BAHAMUT_REQUIRE(rejectedWriteResult == nullptr, "a write after a broken transaction should be rejected");
    BAHAMUT_REQUIRE(state.executeUpdateCalls == updateCallsAfterDeath, "a rejected write must never reach the connection");

    const std::unique_ptr<bahamut::db::ResultSet> rejectedCommitResult = db.Execute("COMMIT", {});
    BAHAMUT_REQUIRE(rejectedCommitResult == nullptr, "COMMIT after a broken transaction should be rejected");
    BAHAMUT_REQUIRE(state.executeUpdateCalls == updateCallsAfterDeath, "a rejected COMMIT must never reach the connection");

    const std::unique_ptr<bahamut::db::ResultSet> rollbackResult = db.Execute("ROLLBACK", {});
    BAHAMUT_REQUIRE(rollbackResult != nullptr, "ROLLBACK should be allowed through and succeed");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == 0, "a successful ROLLBACK should reset LastErrorNumber");

    const std::unique_ptr<bahamut::db::ResultSet> freshStartResult = db.Execute("START TRANSACTION", {});
    BAHAMUT_REQUIRE(freshStartResult != nullptr, "a fresh START TRANSACTION after recovery should succeed");
    const std::unique_ptr<bahamut::db::ResultSet> freshWriteResult = db.Execute("UPDATE foo SET a = 3", {});
    BAHAMUT_REQUIRE(freshWriteResult != nullptr, "a write inside the fresh transaction should succeed");
    const std::unique_ptr<bahamut::db::ResultSet> freshCommitResult = db.Execute("COMMIT", {});
    BAHAMUT_REQUIRE(freshCommitResult != nullptr, "COMMIT on the fresh transaction should succeed");
}

TEST_CASE("Query retry count is clamped to the maximum", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 999.0);

    BAHAMUT_REQUIRE(bahamut::db::QueryRetryCount() == bahamut::db::kMaxQueryRetryCount, "an excessive retry count should clamp to the maximum");
}

TEST_CASE("Query retry count rejects a non-numeric string", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", std::string("not-a-count"));

    BAHAMUT_REQUIRE(bahamut::db::QueryRetryCount() == 0, "a non-numeric retry count should read back as 0 retries");
}

TEST_CASE("Query retry count rejects a huge value without undefined behavior", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1e300);

    BAHAMUT_REQUIRE(bahamut::db::QueryRetryCount() == 0, "a huge retry count should read back as 0 retries rather than invoking UB");
}

TEST_CASE("Connection settings validation rejects an invalid retry count", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_HOST", std::string("127.0.0.1"));
    bahamut::settings::Set("network.SQL_PORT", 3306.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string("bahamut"));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string(""));
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb"));
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", std::string("not-a-count"));

    BAHAMUT_REQUIRE(!bahamut::db::ValidateConnectionSettings(), "connection settings should reject a non-numeric retry count");
}

TEST_CASE("Unguarded backend retains concurrent thread connections", "[common][database][caching-database]")
{
    std::mutex              mutex;
    std::condition_variable ready;
    int                     arrivals   = 0;
    int                     overlaps   = 0;
    const auto              rendezvous = [&]()
    {
        std::unique_lock lock(mutex);
        ++arrivals;
        ready.notify_all();
        if (ready.wait_for(lock, std::chrono::seconds(1), [&]()
                           {
                               return arrivals == 2;
                           }))
        {
            ++overlaps;
        }
    };

    class ConcurrentDatabase final : public bahamut::db::CachingDatabase
    {
    public:
        explicit ConcurrentDatabase(std::function<void()> callback)
        : callback_(std::move(callback))
        {
        }

    protected:
        std::unique_ptr<bahamut::db::Connection> CreateConnection() override
        {
            thread_local TestState state;
            state.beforeExecute = callback_;
            return std::make_unique<FakeConnection>(state);
        }

    private:
        std::function<void()> callback_;
    } database(rendezvous);

    bool        firstSucceeded  = false;
    bool        secondSucceeded = false;
    std::thread first([&]()
                      {
                          firstSucceeded = database.Execute("SELECT 1", {}) != nullptr;
                      });
    std::thread second([&]()
                       {
                           secondSucceeded = database.Execute("SELECT 1", {}) != nullptr;
                       });
    first.join();
    second.join();
    CHECK(firstSucceeded);
    CHECK(secondSucceeded);
    CHECK(overlaps == 2);
}

TEST_CASE("Map writer gates every thread entry", "[common][database][caching-database]")
{
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    bool        queryDenied   = false;
    bool        versionDenied = false;
    bool        driverDenied  = false;
    std::thread other([&]()
                      {
                          queryDenied = db.Execute("SELECT GET_LOCK('side-effect', 0)", {}) == nullptr;
                          try
                          {
                              db.GetVersion();
                          }
                          catch (const bahamut::db::DbWriterOwnershipError&)
                          {
                              versionDenied = true;
                          }
                          try
                          {
                              db.GetDriverVersion();
                          }
                          catch (const bahamut::db::DbWriterOwnershipError&)
                          {
                              driverDenied = true;
                          }
                      });
    other.join();
    CHECK(queryDenied);
    CHECK(versionDenied);
    CHECK(driverDenied);
    CHECK(state.connectionCreations == 1);
    CHECK(db.Execute("UPDATE foo SET a = 1", {}) != nullptr);
}

TEST_CASE("Map writer preserves reconnect and broken transactions", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 2.0);
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    SECTION("read recovers after a failed reconnect")
    {
        state.remainingConnectionErrorThrows    = 1;
        state.remainingConnectionCreationThrows = 1;
        REQUIRE(db.Execute("SELECT 1", {}) != nullptr);
        CHECK(state.executeQueryCalls == 2);
    }
    SECTION("unknown write is never replayed")
    {
        state.remainingConnectionErrorThrows = 1;
        REQUIRE(db.Execute("UPDATE foo SET a = 1", {}) == nullptr);
        CHECK(state.executeUpdateCalls == 1);
        REQUIRE(db.Execute("UPDATE foo SET a = 2", {}) != nullptr);
        CHECK(state.executeUpdateCalls == 2);
    }
    SECTION("transaction remains broken until rollback")
    {
        REQUIRE(db.Execute("START TRANSACTION", {}) != nullptr);
        state.remainingConnectionErrorThrows = 1;
        REQUIRE(db.Execute("UPDATE foo SET a = 1", {}) == nullptr);
        CHECK(db.Execute("UPDATE foo SET a = 2", {}) == nullptr);
        CHECK(db.Execute("COMMIT", {}) == nullptr);
        CHECK(state.executeUpdateCalls == 2);
        REQUIRE(db.Execute("ROLLBACK", {}) != nullptr);
        CHECK(db.Execute("UPDATE foo SET a = 3", {}) != nullptr);
    }
    CHECK(state.connectionCreations == 2);
    // Each connection is validated once when it opens, never per statement.
    CHECK(state.writerChecks == state.connectionCreations);
}

TEST_CASE("Map writer validates on connect and caches ownership", "[common][database][caching-database]")
{
    TestState           state;
    FakeCachingDatabase db(state);
    CHECK_FALSE(db.MapWriterOwned());
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    CHECK(db.MapWriterOwned());
    REQUIRE(state.writerChecks == 1);
    CHECK(state.claimWaits.front() == bahamut::db::kMapWriterLockWaitSeconds);

    // Statements and the cached flag never issue ownership SQL.
    CHECK(db.Execute("SELECT 1", {}) != nullptr);
    CHECK(db.Execute("UPDATE foo SET a = 1", {}) != nullptr);
    CHECK(db.Execute("START TRANSACTION", {}) != nullptr);
    CHECK(db.Execute("UPDATE foo SET a = 2", {}) != nullptr);
    CHECK(db.Execute("COMMIT", {}) != nullptr);
    bool seenByOtherThread = false;
    std::thread([&]()
                {
                    seenByOtherThread = db.MapWriterOwned();
                })
        .join();
    CHECK(seenByOtherThread);
    CHECK(state.writerChecks == 1);

    CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Owned);
    CHECK(state.writerChecks == 2);
    CHECK(state.claimWaits.back() == 0);

    db.ReleaseMapWriter();
    CHECK_FALSE(db.MapWriterOwned());
}

TEST_CASE("Map writer revalidates on reconnect before the statement runs", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 2.0);
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    std::vector<int> checksAtExecute;
    state.beforeExecute = [&]()
    {
        checksAtExecute.push_back(state.writerChecks);
    };
    state.remainingConnectionErrorThrows = 1;
    REQUIRE(db.Execute("SELECT 1", {}) != nullptr);
    // The failed attempt ran after the acquire check; the retry only ran after
    // the replacement connection was validated.
    const std::vector<int> expected{ 1, 2 };
    CHECK(checksAtExecute == expected);
    CHECK(state.claimWaits.back() == 0);
    CHECK(db.MapWriterOwned());
}

TEST_CASE("Map writer permanently fences a superseded reconnect", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    const auto original                  = state.writerToken;
    state.supersedeOnLoss                = true;
    state.remainingConnectionErrorThrows = 1;
    CHECK(db.Execute("UPDATE foo SET a = 1", {}) == nullptr);
    const auto calls = state.executeUpdateCalls;
    // Restoring the row or releasing a successor does not un-fence this scope.
    state.writerToken = original;
    CHECK(db.Execute("UPDATE foo SET a = 2", {}) == nullptr);
    CHECK(state.executeUpdateCalls == calls);
    CHECK_THROWS_AS(db.GetVersion(), bahamut::db::DbWriterOwnershipError);
    CHECK_FALSE(db.MapWriterOwned());
    CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Fenced);
}

TEST_CASE("Map writer periodic validation fences lost ownership", "[common][database][caching-database]")
{
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    const auto original = state.writerToken;
    SECTION("ownership table disappeared")
    {
        state.writerSchemaMissing = true;
    }
    SECTION("saved row disappeared")
    {
        state.writerToken.clear();
    }
    SECTION("successor replaced the token")
    {
        state.writerToken = "successor";
    }
    // Lost ownership fences on the first failed check, without waiting for
    // the sustained-failure threshold.
    CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Fenced);
    CHECK_FALSE(db.MapWriterOwned());
    state.writerSchemaMissing = false;
    state.writerToken         = original;
    CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Fenced);
    CHECK(db.Execute("UPDATE foo SET a = 1", {}) == nullptr);
    CHECK(state.executeUpdateCalls == 0);
    CHECK_THROWS_AS(db.GetVersion(), bahamut::db::DbWriterOwnershipError);
}

TEST_CASE("Map writer periodic validation fences only after sustained failure", "[common][database][caching-database]")
{
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    state.busyHolder           = 77;
    const auto failTransiently = [&]()
    {
        state.writerBusy = true;
        for (std::uint32_t failure = 1; failure < bahamut::db::kMapWriterMaxFailedRenewals; ++failure)
        {
            CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Degraded);
            CHECK_FALSE(db.MapWriterOwned());
        }
    };
    failTransiently();
    SECTION("a success resets the failure count")
    {
        state.writerBusy = false;
        CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Owned);
        CHECK(db.MapWriterOwned());
        failTransiently();
        state.writerBusy = false;
        CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Owned);
        CHECK(db.Execute("UPDATE foo SET a = 1", {}) != nullptr);
    }
    SECTION("consecutive failures fence the writer")
    {
        CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Fenced);
        CHECK_FALSE(db.MapWriterOwned());
        // The lock coming back does not un-fence this scope.
        state.writerBusy = false;
        CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Fenced);
        CHECK(db.Execute("UPDATE foo SET a = 1", {}) == nullptr);
        CHECK(state.executeUpdateCalls == 0);
        CHECK_THROWS_AS(db.GetVersion(), bahamut::db::DbWriterOwnershipError);
    }
}

TEST_CASE("Map writer periodic validation reconnects a dropped connection", "[common][database][caching-database]")
{
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    SECTION("the immediate reconnect succeeds")
    {
        state.lostConnectionChecksRemaining = 1;
        CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Owned);
        CHECK(db.MapWriterOwned());
        CHECK(state.writerChecks == 3);
        CHECK(state.connectionCreations == 2);
    }
    SECTION("a failed reconnect counts once and the next tick recovers")
    {
        state.lostConnectionChecksRemaining = 2;
        CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Degraded);
        CHECK_FALSE(db.MapWriterOwned());
        CHECK(state.writerChecks == 3);
        CHECK(db.RenewMapWriter() == bahamut::db::MapWriterRenewal::Owned);
        CHECK(db.MapWriterOwned());
    }
}

TEST_CASE("Map writer acquisition is bounded and reports the holder", "[common][database][caching-database]")
{
    TestState           state;
    FakeCachingDatabase db(state);
    const auto          contains = [](const std::string& text, const char* part)
    {
        return text.find(part) != std::string::npos;
    };
    SECTION("a holder that outlasts every attempt")
    {
        state.writerBusy  = true;
        state.busyHolder  = 4242;
        const auto status = db.AcquireMapWriter("127.0.0.1:1989");
        CHECK_FALSE(status.Succeeded());
        CHECK(state.writerChecks == bahamut::db::kMapWriterAcquireAttempts);
        CHECK(state.connectionCreations == bahamut::db::kMapWriterAcquireAttempts);
        for (const int wait : state.claimWaits)
        {
            CHECK(wait == bahamut::db::kMapWriterLockWaitSeconds);
        }
        CHECK(contains(status.message, "127.0.0.1:1989"));
        CHECK(contains(status.message, "database connection 4242"));
        CHECK(contains(status.message, "half-open"));
        CHECK_FALSE(db.MapWriterOwned());
        CHECK(db.Execute("SELECT 1", {}) == nullptr);
    }
    SECTION("a holder the server no longer reports")
    {
        state.writerBusy  = true;
        const auto status = db.AcquireMapWriter("127.0.0.1:1989");
        CHECK_FALSE(status.Succeeded());
        CHECK(contains(status.message, "unknown connection"));
    }
    SECTION("a holder that leaves during the retries")
    {
        state.busyChecksRemaining = bahamut::db::kMapWriterAcquireAttempts - 1;
        state.busyHolder          = 4242;
        REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
        CHECK(state.writerChecks == bahamut::db::kMapWriterAcquireAttempts);
        CHECK(db.MapWriterOwned());
        CHECK(db.Execute("SELECT 1", {}) != nullptr);
    }
}

TEST_CASE("Map writer busy reconnect retains automatic recovery", "[common][database][caching-database]")
{
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 2.0);
    TestState           state;
    FakeCachingDatabase db(state);
    REQUIRE(db.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    state.remainingConnectionErrorThrows = 1;
    state.writerBusy                     = true;
    // The write's outcome is unknown and the replacement connection could not
    // prove ownership, so nothing runs on it.
    CHECK(db.Execute("UPDATE foo SET a = 1", {}) == nullptr);
    CHECK(state.executeUpdateCalls == 1);
    CHECK_FALSE(db.MapWriterOwned());
    state.writerBusy = false;
    CHECK(db.Execute("UPDATE foo SET a = 2", {}) != nullptr);
    CHECK(state.executeUpdateCalls == 2);
    CHECK(state.connectionCreations == 3);
    CHECK(db.MapWriterOwned());
}

std::uint64_t ConnectionId(bahamut::db::Database& database)
{
    auto result = database.Execute("SELECT CONNECTION_ID() AS id", {});
    REQUIRE(result);
    REQUIRE(result->Next());
    return result->Get<std::uint64_t>("id");
}

void KillConnection(std::uint64_t id)
{
    auto       admin = bahamut::db::LibMariaDbConnection::Connect();
    const auto sql   = "KILL CONNECTION " + std::to_string(id);
    admin->Prepare(sql)->ExecuteUpdate(sql);
}

// KILL CONNECTION can return before the server frees the killed session's lock.
bool WaitForMapWriterLockRelease(std::uint64_t id)
{
    auto       admin    = bahamut::db::LibMariaDbConnection::Connect();
    const auto sql      = "SELECT IFNULL(IS_USED_LOCK(SHA2(CONCAT('bahamut:map:', DATABASE(), ':', '127.0.0.1:1989'), 256)), 0) = " +
                          std::to_string(id) + " AS held";
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline)
    {
        auto result = admin->Prepare(sql)->ExecuteQuery(sql);
        if (result->Next() && result->Get<std::uint32_t>("held") == 0)
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

class WriterTestSchema
{
public:
    WriterTestSchema()
    : admin_(bahamut::db::LibMariaDbConnection::Connect())
    {
        static std::atomic_uint sequence{ 0 };
        const std::string       idQuery = "SELECT CONNECTION_ID() AS id";
        auto                    id      = admin_->Prepare(idQuery)->ExecuteQuery(idQuery);
        if (!id->Next())
        {
            throw std::runtime_error("missing schema owner connection id");
        }
        name = "bahamut_writer_test_" + std::to_string(id->Get<std::uint64_t>("id")) + "_" + std::to_string(++sequence);
        Execute("CREATE DATABASE `" + name + "`");
    }

    ~WriterTestSchema()
    {
        try
        {
            Execute("DROP DATABASE `" + name + "`");
        }
        catch (const std::exception& error)
        {
            ShowErrorFmt("Failed to remove test schema {}: {}", name, error.what());
        }
    }

    void CreateOwnershipTable()
    {
        Execute("CREATE TABLE `" + name + "`.map_writer_ownership LIKE map_writer_ownership");
    }

    std::string name;

private:
    void Execute(const std::string& sql)
    {
        admin_->Prepare(sql)->ExecuteUpdate(sql);
    }

    std::unique_ptr<bahamut::db::Connection> admin_;
};

TEST_CASE("MariaDB Map writers exclude duplicates and recover without takeover", "[common][database][caching-database]")
{
    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 2.0);
    bahamut::db::LibMariaDbDatabase owner;
    bahamut::db::LibMariaDbDatabase duplicate;
    bahamut::db::LibMariaDbDatabase independent;
    REQUIRE(owner.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    const auto original = ConnectionId(owner);
    const auto denied   = duplicate.AcquireMapWriter("127.0.0.1:1989");
    CHECK_FALSE(denied.Succeeded());
    CHECK(denied.message.find("database connection " + std::to_string(original)) != std::string::npos);
    REQUIRE(independent.AcquireMapWriter("127.0.0.1:1990").Succeeded());
    KillConnection(original);
    REQUIRE(WaitForMapWriterLockRelease(original));
    const auto recovered = ConnectionId(owner);
    CHECK(recovered != original);
    CHECK(owner.MapWriterOwned());
    // Repeated validation must not recursively acquire GET_LOCK: a single
    // RELEASE_LOCK below has to free it. Removing the IS_USED_LOCK guard leaves
    // the lock held twice and fails the availability check.
    for (int renewal = 0; renewal < 3; ++renewal)
    {
        CHECK(owner.RenewMapWriter() == bahamut::db::MapWriterRenewal::Owned);
    }
    CHECK(ConnectionId(owner) == recovered);
    REQUIRE(owner.Execute(
                "SELECT RELEASE_LOCK(SHA2(CONCAT('bahamut:map:', DATABASE(), ':', '127.0.0.1:1989'), 256)) AS released", {}) != nullptr);
    bahamut::db::LibMariaDbDatabase admin;
    auto                            free = admin.Execute(
        "SELECT IS_FREE_LOCK(SHA2(CONCAT('bahamut:map:', DATABASE(), ':', '127.0.0.1:1989'), 256)) AS available", {});
    REQUIRE(free);
    REQUIRE(free->Next());
    CHECK(free->Get<std::uint32_t>("available") == 1);
    owner.ReleaseMapWriter();
    duplicate.ReleaseMapWriter();
    REQUIRE(duplicate.AcquireMapWriter("127.0.0.1:1989").Succeeded());
}

TEST_CASE("MariaDB takeover fences stale writer after successor exits", "[common][database][caching-database]")
{
    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 2.0);
    bahamut::db::LibMariaDbDatabase stale;
    bahamut::db::LibMariaDbDatabase successor;
    REQUIRE(stale.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    const auto id = ConnectionId(stale);
    KillConnection(id);
    REQUIRE(successor.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    successor.ReleaseMapWriter();
    CHECK(stale.Execute("SELECT 1", {}) == nullptr);
    CHECK(stale.Execute("UPDATE map_writer_ownership SET owner_token = owner_token", {}) == nullptr);
    CHECK_THROWS_AS(stale.GetVersion(), bahamut::db::DbWriterOwnershipError);
    bahamut::db::LibMariaDbDatabase next;
    REQUIRE(next.AcquireMapWriter("127.0.0.1:1989").Succeeded());
}

TEST_CASE("MariaDB writer namespaces separate schemas", "[common][database][caching-database]")
{
    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::db::LibMariaDbDatabase owner;
    REQUIRE(owner.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    WriterTestSchema schema;
    schema.CreateOwnershipTable();
    const auto original = bahamut::db::GetConnectionSettings().database;
    bahamut::settings::Set("network.SQL_DATABASE", schema.name);
    bahamut::db::LibMariaDbDatabase independent;
    const auto                      status = independent.AcquireMapWriter("127.0.0.1:1989");
    bahamut::settings::Set("network.SQL_DATABASE", original);
    REQUIRE(status.Succeeded());
    CHECK(independent.Execute("SELECT 1", {}) != nullptr);
    CHECK(owner.Execute("SELECT 1", {}) != nullptr);
}

TEST_CASE("MariaDB folded schema aliases share writer ownership", "[common][database][caching-database]")
{
    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::db::LibMariaDbDatabase owner;
    REQUIRE(owner.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    auto mode = owner.Execute("SELECT @@lower_case_table_names AS folded", {});
    REQUIRE(mode);
    REQUIRE(mode->Next());
    if (mode->Get<std::uint32_t>("folded") == 0)
    {
        return;
    }
    const auto original = bahamut::db::GetConnectionSettings().database;
    auto       alias    = original;
    for (auto& character : alias)
    {
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    }
    bahamut::settings::Set("network.SQL_DATABASE", alias);
    bahamut::db::LibMariaDbDatabase duplicate;
    const auto                      status = duplicate.AcquireMapWriter("127.0.0.1:1989");
    bahamut::settings::Set("network.SQL_DATABASE", original);
    CHECK_FALSE(status.Succeeded());
}

TEST_CASE("MariaDB busy renewal degrades then recovers", "[common][database][caching-database]")
{
    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::db::LibMariaDbDatabase owner;
    bahamut::db::LibMariaDbDatabase oldSession;
    REQUIRE(owner.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    REQUIRE(owner.Execute("SELECT RELEASE_ALL_LOCKS() AS released", {}) != nullptr);
    auto held = oldSession.Execute(
        "SELECT GET_LOCK(SHA2(CONCAT('bahamut:map:', DATABASE(), ':', '127.0.0.1:1989'), 256), 0) AS held", {});
    REQUIRE(held);
    REQUIRE(held->Next());
    REQUIRE(held->Get<std::uint32_t>("held") == 1);
    // Statements do not validate ownership; only the periodic check notices.
    CHECK(owner.RenewMapWriter() == bahamut::db::MapWriterRenewal::Degraded);
    CHECK_FALSE(owner.MapWriterOwned());
    REQUIRE(oldSession.Execute("SELECT RELEASE_ALL_LOCKS() AS released", {}) != nullptr);
    CHECK(owner.RenewMapWriter() == bahamut::db::MapWriterRenewal::Owned);
    CHECK(owner.MapWriterOwned());
    CHECK(owner.Execute("SELECT 1", {}) != nullptr);
}

TEST_CASE("MariaDB missing renewal row fails closed", "[common][database][caching-database]")
{
    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 2.0);
    bahamut::db::LibMariaDbDatabase owner;
    bahamut::db::LibMariaDbDatabase admin;
    REQUIRE(owner.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    const auto id = ConnectionId(owner);
    REQUIRE(admin.Execute("DELETE FROM map_writer_ownership WHERE endpoint = '127.0.0.1:1989'", {}) != nullptr);
    KillConnection(id);
    CHECK(owner.Execute("SELECT 1", {}) == nullptr);
    CHECK(owner.Execute("UPDATE map_writer_ownership SET owner_token = owner_token", {}) == nullptr);
}

} // namespace
