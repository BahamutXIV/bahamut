#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "crypto/world_session_key.h"
#include "data/world_session_key.h"
#include "db/database.h"
#include "harness/require.h"
#include "protocol/opcodes.h"
#include "settings.h"
#include "world_session_key.h"

namespace
{

template <typename... Args>
bool ExecuteQueryRaw(const std::string& sql, std::string_view failureMessage, Args&&... args)
{
    // Raw forms run in cleanup and worker paths that must not throw.
    if (bahamut::db::PreparedStmt(sql, std::forward<Args>(args)...) == nullptr)
    {
        std::cerr << failureMessage << '\n';
        return false;
    }
    return true;
}

template <typename... Args>
void ExecuteQuery(
    const std::string& sql,
    std::string_view   failureMessage,
    Args&&... args)
{
    std::unique_ptr<bahamut::db::ResultSet> result =
        bahamut::db::PreparedStmt(sql, std::forward<Args>(args)...);
    BAHAMUT_REQUIRE(result != nullptr, failureMessage);
}

template <typename... Args>
std::optional<std::uint64_t> QueryUInt64ScalarRaw(
    const std::string& sql, std::string_view failureMessage, Args&&... args)
{
    std::unique_ptr<bahamut::db::ResultSet> result = bahamut::db::PreparedStmt(sql, std::forward<Args>(args)...);
    if (result == nullptr || !result->Next())
    {
        std::cerr << failureMessage << '\n';
        return std::nullopt;
    }
    return result->Get<std::uint64_t>(0);
}

template <typename... Args>
std::optional<std::uint64_t> QueryUInt64Scalar(
    const std::string& sql,
    std::string_view   failureMessage,
    Args&&... args)
{
    std::unique_ptr<bahamut::db::ResultSet> result =
        bahamut::db::PreparedStmt(sql, std::forward<Args>(args)...);
    BAHAMUT_REQUIRE(result != nullptr, failureMessage);
    BAHAMUT_REQUIRE((result != nullptr && result->Next()), failureMessage);
    return result->Get<std::uint64_t>(0);
}

std::optional<std::uint32_t> QueryLastInsertId()
{
    std::optional<std::uint64_t> value = QueryUInt64Scalar(
        "SELECT LAST_INSERT_ID()",
        "world-session fixture should return its last insert id");
    if (!value.has_value() || *value > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(*value);
}

std::string MakeFixtureToken()
{
    std::random_device  random;
    const std::uint64_t value =
        (static_cast<std::uint64_t>(random()) << 32) |
        static_cast<std::uint64_t>(random());
    std::ostringstream stream;
    stream << std::hex << value;
    return stream.str();
}

class WorldSessionFixture
{
public:
    WorldSessionFixture()
    {
        const std::string token = MakeFixtureToken();
        accountName_            = "c2acct_" + token;
        serverName_             = "C2World_" + token;
        otherServerName_        = "C2Other_" + token;
        characterName_          = "C2Chara_" + token;
    }

    ~WorldSessionFixture()
    {
        try
        {
            if (!Cleanup())
            {
                std::cerr << "world-session database fixture cleanup failed\n";
            }
        }
        catch (const std::exception& error)
        {
            std::cerr << "world-session database fixture cleanup failed: " << error.what() << '\n';
        }
    }

    WorldSessionFixture(const WorldSessionFixture&)            = delete;
    WorldSessionFixture& operator=(const WorldSessionFixture&) = delete;

    void SetUp()
    {
        ExecuteQuery(
            "INSERT INTO accounts (username, password_hash) VALUES (?, ?)",
            "world-session fixture should insert its account",
            accountName_,
            std::string("c2-database-test"));
        accountInserted_                       = true;
        std::optional<std::uint32_t> accountId = QueryLastInsertId();
        BAHAMUT_REQUIRE(accountId.has_value(), "world-session fixture should capture account id");
        accountId_ = *accountId;

        ExecuteQuery(
            "INSERT INTO servers "
            "(name, address, port, list_position, is_active) "
            "VALUES (?, '127.0.0.1', 54992, 32000, 1)",
            "world-session fixture should insert its server",
            serverName_);
        serverInserted_                       = true;
        std::optional<std::uint32_t> serverId = QueryLastInsertId();
        BAHAMUT_REQUIRE(serverId.has_value(), "world-session fixture should capture server id");
        serverId_ = *serverId;
        BAHAMUT_REQUIRE(serverId_ <= std::numeric_limits<std::uint16_t>::max(), "world-session fixture server id should fit the world binding");

        ExecuteQuery(
            "INSERT INTO chara (account_id, slot, server_id, name, state) "
            "VALUES (?, 15, ?, ?, 2)",
            "world-session fixture should insert its character",
            accountId_,
            serverId_,
            characterName_);
        characterInserted_                       = true;
        std::optional<std::uint32_t> characterId = QueryLastInsertId();
        BAHAMUT_REQUIRE(characterId.has_value(), "world-session fixture should capture character id");
        characterId_ = *characterId;

        const bahamut::lobby::WorldSessionKeyIssueResult issued =
            bahamut::lobby::IssueWorldSessionKey(
                accountId_,
                characterId_,
                static_cast<std::uint16_t>(serverId_),
                std::chrono::seconds(600));
        BAHAMUT_REQUIRE(issued.Succeeded(), "world-session fixture should issue its credential");
        credential_ = issued.credential;
    }

    void CreateOtherServer()
    {
        ExecuteQuery(
            "INSERT INTO servers "
            "(name, address, port, list_position, is_active) "
            "VALUES (?, '127.0.0.1', 54992, 32001, 1)",
            "world-session fixture should insert its other server",
            otherServerName_);
        otherServerInserted_                       = true;
        std::optional<std::uint32_t> otherServerId = QueryLastInsertId();
        BAHAMUT_REQUIRE(otherServerId.has_value(), "world-session fixture should capture other server id");
        otherServerId_ = *otherServerId;
        BAHAMUT_REQUIRE(otherServerId_ <= std::numeric_limits<std::uint16_t>::max(), "world-session fixture other server id should fit the world binding");
    }

    void SetDatabaseTimestamp(std::uint64_t unixSeconds)
    {
        ExecuteQuery(
            "SET timestamp = ?",
            "world-session fixture should shift MariaDB session time",
            unixSeconds);
        timestampShifted_ = true;
    }

    bool ResetDatabaseTimestamp()
    {
        if (!timestampShifted_)
        {
            return true;
        }
        const bool reset = ExecuteQueryRaw(
            "SET timestamp = DEFAULT",
            "world-session fixture should restore MariaDB session time");
        if (reset)
        {
            timestampShifted_ = false;
        }
        return reset;
    }

    bool Cleanup()
    {
        if (cleaned_)
        {
            return true;
        }

        bool succeeded = ResetDatabaseTimestamp();
        if (accountId_ != 0 && characterId_ != 0 && serverId_ != 0)
        {
            succeeded = ExecuteQueryRaw(
                            "DELETE FROM world_admission_credentials "
                            "WHERE account_id = ? AND character_id = ? AND server_id = ?",
                            "world-session fixture should delete its session rows",
                            accountId_,
                            characterId_,
                            serverId_) &&
                        succeeded;
        }
        if (characterInserted_ && serverId_ != 0)
        {
            succeeded = ExecuteQueryRaw(
                            "DELETE FROM chara WHERE name = ? AND server_id = ?",
                            "world-session fixture should delete its character",
                            characterName_,
                            serverId_) &&
                        succeeded;
        }
        if (serverInserted_)
        {
            succeeded = ExecuteQueryRaw(
                            "DELETE FROM servers WHERE name = ?",
                            "world-session fixture should delete its server",
                            serverName_) &&
                        succeeded;
        }
        if (otherServerInserted_)
        {
            succeeded = ExecuteQueryRaw(
                            "DELETE FROM servers WHERE name = ?",
                            "world-session fixture should delete its other server",
                            otherServerName_) &&
                        succeeded;
        }
        if (accountInserted_)
        {
            succeeded = ExecuteQueryRaw(
                            "DELETE FROM accounts WHERE username = ?",
                            "world-session fixture should delete its account",
                            accountName_) &&
                        succeeded;
        }
        cleaned_ = succeeded;
        return succeeded;
    }

    [[nodiscard]] std::uint32_t AccountId() const
    {
        return accountId_;
    }

    [[nodiscard]] std::uint32_t CharacterId() const
    {
        return characterId_;
    }

    [[nodiscard]] std::uint16_t ServerId() const
    {
        return static_cast<std::uint16_t>(serverId_);
    }

    [[nodiscard]] std::uint32_t Credential() const
    {
        return credential_;
    }

    [[nodiscard]] std::uint16_t OtherServerId() const
    {
        return static_cast<std::uint16_t>(otherServerId_);
    }

private:
    std::string   accountName_;
    std::string   serverName_;
    std::string   otherServerName_;
    std::string   characterName_;
    std::uint32_t accountId_           = 0;
    std::uint32_t serverId_            = 0;
    std::uint32_t characterId_         = 0;
    std::uint32_t credential_          = 0;
    std::uint32_t otherServerId_       = 0;
    bool          accountInserted_     = false;
    bool          serverInserted_      = false;
    bool          characterInserted_   = false;
    bool          otherServerInserted_ = false;
    bool          timestampShifted_    = false;
    bool          cleaned_             = false;
};

std::optional<std::uint64_t> CountSessionRows(
    const WorldSessionFixture&                       fixture,
    std::optional<bahamut::protocol::ConnectionType> channel = std::nullopt)
{
    if (!channel.has_value())
    {
        return QueryUInt64Scalar(
            "SELECT COUNT(*) FROM world_admission_credentials "
            "WHERE account_id = ? AND character_id = ? AND server_id = ?",
            "world-session fixture should count its session rows",
            fixture.AccountId(),
            fixture.CharacterId(),
            fixture.ServerId());
    }

    return QueryUInt64Scalar(
        "SELECT COUNT(*) FROM world_admission_credentials "
        "WHERE account_id = ? AND character_id = ? AND server_id = ? AND channel = ?",
        "world-session fixture should count its channel row",
        fixture.AccountId(),
        fixture.CharacterId(),
        fixture.ServerId(),
        static_cast<std::uint8_t>(*channel));
}

void InitializeWorldSessionDatabase()
{
    std::optional<std::string> initializationError;
    try
    {
        bahamut::settings::Init(".");
    }
    catch (const std::exception& error)
    {
        initializationError = error.what();
    }
    BAHAMUT_REQUIRE(!initializationError.has_value(), "settings::Init failed: " << initializationError.value_or(""));
    BAHAMUT_REQUIRE(bahamut::db::ValidateConnectionSettings(), "database connection settings should validate");
}

TEST_CASE("MariaDB database time expires the Chat credential lookup", "[world][database][world-session-key-database]")
{
    InitializeWorldSessionDatabase();
    WorldSessionFixture fixture;
    fixture.SetUp();

    std::optional<std::uint64_t> rowsBefore = CountSessionRows(fixture);
    std::optional<std::uint64_t> timeBefore = QueryUInt64Scalar(
        "SELECT UNIX_TIMESTAMP()",
        "database-time expiry test should read MariaDB time");
    bahamut::world::WorldSessionKeyLookupResult lookupBefore =
        bahamut::world::FindWorldSessionKey(
            fixture.Credential(),
            fixture.ServerId(),
            bahamut::protocol::ConnectionType::Zone);
    BAHAMUT_REQUIRE(rowsBefore == 2, "database-time expiry fixture should start with two rows");
    BAHAMUT_REQUIRE(timeBefore.has_value(), "database-time expiry fixture should have a DB clock");
    BAHAMUT_REQUIRE((lookupBefore.Succeeded() && lookupBefore.characterId == fixture.CharacterId()), "database-time expiry fixture should be valid before the DB clock shift");

    fixture.SetDatabaseTimestamp(*timeBefore + 3600);
    std::optional<std::uint64_t> timeAfter = QueryUInt64Scalar(
        "SELECT UNIX_TIMESTAMP()",
        "database-time expiry test should observe shifted MariaDB time");

    const bahamut::world::WorldSessionKeyLookupResult zoneLookup =
        bahamut::world::FindWorldSessionKey(
            fixture.Credential(),
            fixture.ServerId(),
            bahamut::protocol::ConnectionType::Zone);
    const bahamut::world::WorldSessionKeyLookupResult chatLookup =
        bahamut::world::FindWorldSessionKey(
            fixture.Credential(),
            fixture.ServerId(),
            bahamut::protocol::ConnectionType::Chat);

    bahamut::db::DbStatus                             zoneStatus;
    bahamut::db::DbStatus                             chatStatus;
    const bahamut::world::WorldSessionKeyConsumeError zoneConsume =
        bahamut::world::ConsumeWorldSessionKey(
            fixture.Credential(),
            fixture.CharacterId(),
            fixture.ServerId(),
            bahamut::protocol::ConnectionType::Zone,
            zoneStatus);
    const bahamut::world::WorldSessionKeyConsumeError chatConsume =
        bahamut::world::ConsumeWorldSessionKey(
            fixture.Credential(),
            fixture.CharacterId(),
            fixture.ServerId(),
            bahamut::protocol::ConnectionType::Chat,
            chatStatus);
    std::optional<std::uint64_t> rowsAfter = CountSessionRows(fixture);

    BAHAMUT_REQUIRE((timeAfter.has_value() && *timeAfter >= *timeBefore + 3599), "database-time expiry test should advance MariaDB by one hour");
    BAHAMUT_REQUIRE((zoneLookup.error == bahamut::world::WorldSessionKeyConsumeError::MissingOrExpired && zoneLookup.characterId == 0), "database time should expire the Zone lookup");
    BAHAMUT_REQUIRE((chatLookup.error == bahamut::world::WorldSessionKeyConsumeError::MissingOrExpired && chatLookup.characterId == 0), "database time should expire the Chat lookup");
    BAHAMUT_REQUIRE((zoneConsume == bahamut::world::WorldSessionKeyConsumeError::MissingOrExpired && zoneStatus.Succeeded()), "database time should reject the Zone consume as expired");
    BAHAMUT_REQUIRE((chatConsume == bahamut::world::WorldSessionKeyConsumeError::MissingOrExpired && chatStatus.Succeeded()), "database time should reject the Chat consume as expired");
    BAHAMUT_REQUIRE(rowsAfter == 2, "expired database rows should remain unconsumed for fixture cleanup");

    BAHAMUT_REQUIRE(fixture.ResetDatabaseTimestamp(), "world-session fixture should restore MariaDB session time");
}

TEST_CASE("MariaDB rejects a credential issued for a different world binding", "[world][database][world-session-key-database]")
{
    InitializeWorldSessionDatabase();
    WorldSessionFixture fixture;
    fixture.SetUp();
    fixture.CreateOtherServer();

    const bahamut::world::WorldSessionKeyLookupResult wrongWorld =
        bahamut::world::FindWorldSessionKey(
            fixture.Credential(),
            fixture.OtherServerId(),
            bahamut::protocol::ConnectionType::Zone);
    const bahamut::world::WorldSessionKeyLookupResult issuedWorld =
        bahamut::world::FindWorldSessionKey(
            fixture.Credential(),
            fixture.ServerId(),
            bahamut::protocol::ConnectionType::Zone);
    const std::optional<std::uint64_t> rowsAfter = CountSessionRows(fixture);

    BAHAMUT_REQUIRE((wrongWorld.error == bahamut::world::WorldSessionKeyConsumeError::MissingOrExpired && wrongWorld.characterId == 0), "a credential should be rejected against a world it was not issued for");
    BAHAMUT_REQUIRE((issuedWorld.Succeeded() && issuedWorld.characterId == fixture.CharacterId()), "the same credential should remain valid for its issued world");
    BAHAMUT_REQUIRE(rowsAfter == 2, "a wrong-world lookup should not consume either issued channel row");
}

struct ConcurrentConsumeResult
{
    std::optional<std::uint64_t>                connectionId;
    bahamut::world::WorldSessionKeyLookupResult lookup;
    bahamut::world::WorldSessionKeyConsumeError consume =
        bahamut::world::WorldSessionKeyConsumeError::QueryFailed;
    bahamut::db::DbStatus dbStatus{
        bahamut::db::DbError::QueryFailed,
        "consume did not run"
    };
    std::string exception;
};

struct ConcurrentConsumeGate
{
    std::mutex              mutex;
    std::condition_variable changed;
    std::size_t             ready     = 0;
    std::size_t             entered   = 0;
    std::size_t             completed = 0;
    bool                    start     = false;
};

class ScopedConsumeWorkers
{
public:
    ScopedConsumeWorkers(ConcurrentConsumeGate& gate, std::vector<std::thread>& workers)
    : gate_(gate)
    , workers_(workers)
    {
    }

    ~ScopedConsumeWorkers() noexcept
    {
        {
            std::lock_guard lock(gate_.mutex);
            gate_.start = true;
            gate_.changed.notify_all();
        }
        if (transactionActive_)
        {
            try
            {
                static_cast<void>(bahamut::db::TransactionRollback());
            }
            catch (...)
            {
                // Preserve an assertion already unwinding while releasing the holder lock.
            }
        }
        for (std::thread& worker : workers_)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }
    }

    void ReleaseTransaction()
    {
        transactionActive_ = false;
    }

private:
    ConcurrentConsumeGate&    gate_;
    std::vector<std::thread>& workers_;
    bool                      transactionActive_ = true;
};

void RunConcurrentConsume(
    const WorldSessionFixture& fixture,
    ConcurrentConsumeGate&     gate,
    ConcurrentConsumeResult&   result)
{
    try
    {
        result.connectionId = QueryUInt64ScalarRaw(
            "SELECT CONNECTION_ID()",
            "concurrent consume worker should identify its MariaDB connection");
        result.lookup = bahamut::world::FindWorldSessionKey(
            fixture.Credential(),
            fixture.ServerId(),
            bahamut::protocol::ConnectionType::Zone);
    }
    catch (const std::exception& error)
    {
        result.exception = error.what();
    }

    {
        std::unique_lock lock(gate.mutex);
        ++gate.ready;
        gate.changed.notify_all();
        gate.changed.wait(lock, [&gate]()
                          {
                              return gate.start;
                          });
        ++gate.entered;
        gate.changed.notify_all();
    }

    if (result.exception.empty() && result.connectionId.has_value() &&
        result.lookup.Succeeded())
    {
        try
        {
            result.dbStatus = {};
            result.consume  = bahamut::world::ConsumeWorldSessionKey(
                fixture.Credential(),
                fixture.CharacterId(),
                fixture.ServerId(),
                bahamut::protocol::ConnectionType::Zone,
                result.dbStatus);
        }
        catch (const std::exception& error)
        {
            result.exception = error.what();
        }
    }

    {
        std::lock_guard lock(gate.mutex);
        ++gate.completed;
        gate.changed.notify_all();
    }
}

bool WaitForGateCount(
    ConcurrentConsumeGate& gate,
    std::size_t ConcurrentConsumeGate::* field,
    std::size_t                          expected)
{
    std::unique_lock lock(gate.mutex);
    return gate.changed.wait_for(
        lock,
        std::chrono::seconds(10),
        [&gate, field, expected]()
        {
            return gate.*field >= expected;
        });
}

TEST_CASE("MariaDB concurrent consume of one credential has exactly one winner", "[world][database][world-session-key-database]")
{
    InitializeWorldSessionDatabase();
    WorldSessionFixture fixture;
    fixture.SetUp();

    ConcurrentConsumeGate                  gate;
    std::array<ConcurrentConsumeResult, 2> results;
    std::vector<std::thread>               workers;
    workers.reserve(results.size());

    std::optional<bahamut::crypto::WorldSessionKeyDigest> digest =
        bahamut::crypto::HashWorldSessionKey(fixture.Credential());
    BAHAMUT_REQUIRE(digest.has_value(), "concurrent consume fixture should hash its credential");
    BAHAMUT_REQUIRE(bahamut::db::TransactionStart(), "concurrent consume fixture should start its holder transaction");

    ScopedConsumeWorkers workerCleanup(gate, workers);

    {
        bahamut::crypto::WorldSessionKeyDigest  boundDigest = *digest;
        std::unique_ptr<bahamut::db::ResultSet> locked      = bahamut::db::PreparedStmt(
            "SELECT character_id FROM world_admission_credentials "
            "WHERE session_key_hash = ? AND character_id = ? AND server_id = ? AND channel = ? "
            "FOR UPDATE",
            boundDigest,
            fixture.CharacterId(),
            fixture.ServerId(),
            static_cast<std::uint8_t>(bahamut::protocol::ConnectionType::Zone));
        BAHAMUT_REQUIRE((locked != nullptr && locked->Next()), "concurrent consume fixture should lock its Zone row");
    }

    for (ConcurrentConsumeResult& result : results)
    {
        workers.emplace_back(RunConcurrentConsume, std::cref(fixture), std::ref(gate), std::ref(result));
    }

    const bool bothReady = WaitForGateCount(gate, &ConcurrentConsumeGate::ready, results.size());
    {
        std::lock_guard lock(gate.mutex);
        gate.start = true;
        gate.changed.notify_all();
    }
    const bool bothEntered = WaitForGateCount(gate, &ConcurrentConsumeGate::entered, results.size());

    bool observedConcurrentDeletes = false;
    if (bothReady && bothEntered && results[0].connectionId.has_value() &&
        results[1].connectionId.has_value())
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < deadline)
        {
            std::optional<std::uint64_t> waitingDeletes = QueryUInt64ScalarRaw(
                "SELECT COUNT(*) FROM information_schema.PROCESSLIST "
                "WHERE (ID = ? OR ID = ?) AND INFO LIKE 'DELETE FROM world_admission_credentials%'",
                "concurrent consume fixture should inspect worker statements",
                *results[0].connectionId,
                *results[1].connectionId);
            if (waitingDeletes == 2)
            {
                observedConcurrentDeletes = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    bool completedWhileLocked = false;
    {
        std::lock_guard lock(gate.mutex);
        completedWhileLocked = gate.completed != 0;
    }

    const bool committed = bahamut::db::TransactionCommit();
    if (!committed)
    {
        static_cast<void>(bahamut::db::TransactionRollback());
    }
    workerCleanup.ReleaseTransaction();
    for (std::thread& worker : workers)
    {
        worker.join();
    }

    std::size_t successes        = 0;
    std::size_t rejections       = 0;
    bool        workerStateValid = true;
    for (const ConcurrentConsumeResult& result : results)
    {
        BAHAMUT_REQUIRE(result.exception.empty(), "concurrent consume worker should not throw");
        BAHAMUT_REQUIRE(result.connectionId.has_value(), "concurrent consume worker should use a MariaDB connection");
        BAHAMUT_REQUIRE((result.lookup.Succeeded() && result.lookup.characterId == fixture.CharacterId()), "both concurrent workers should resolve the row before release");
        BAHAMUT_REQUIRE(result.dbStatus.Succeeded(), "both concurrent consume statements should complete without repository failure");
        successes += result.consume == bahamut::world::WorldSessionKeyConsumeError::None ? 1 : 0;
        rejections +=
            result.consume == bahamut::world::WorldSessionKeyConsumeError::MissingOrExpired ? 1 : 0;
    }

    std::optional<std::uint64_t> remainingZone =
        CountSessionRows(fixture, bahamut::protocol::ConnectionType::Zone);

    BAHAMUT_REQUIRE((bothReady && bothEntered), "both consume workers should reach the simultaneous release gate");
    BAHAMUT_REQUIRE(results[0].connectionId != results[1].connectionId, "concurrent consumes should use two independent MariaDB connections");
    BAHAMUT_REQUIRE(observedConcurrentDeletes, "both DELETE statements should wait concurrently behind the holder lock");
    BAHAMUT_REQUIRE(!completedWhileLocked, "neither consume should complete while the database row lock is held");
    BAHAMUT_REQUIRE(committed, "the holder transaction should release its row lock");
    BAHAMUT_REQUIRE(workerStateValid, "concurrent consume worker state should be valid");
    BAHAMUT_REQUIRE((successes == 1 && rejections == 1), "simultaneous consumes should produce exactly one success and one rejection");
    BAHAMUT_REQUIRE(remainingZone == 0, "the winning consume should remove the Zone credential row");
}

} // namespace
