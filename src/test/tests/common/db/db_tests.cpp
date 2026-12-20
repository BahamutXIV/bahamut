#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "db/database.h"
#include "db/transaction.h"
#include "fake_database.h"
#include "harness/require.h"
#include "settings.h"

namespace
{

void SetValidConnectionSettings()
{
    bahamut::settings::Set("network.SQL_HOST", std::string("127.0.0.1"));
    bahamut::settings::Set("network.SQL_PORT", 3306.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string("bahamut"));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string(""));
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb"));
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);
}

TEST_CASE("Connection settings validation accepts the minimum config", "[common][db]")
{
    SetValidConnectionSettings();

    BAHAMUT_REQUIRE(bahamut::db::ValidateConnectionSettings(), "minimum connection settings should validate");
}

TEST_CASE("Connection settings validation rejects a missing user", "[common][db]")
{
    SetValidConnectionSettings();
    bahamut::settings::Set("network.SQL_LOGIN", std::string(""));

    BAHAMUT_REQUIRE(!bahamut::db::ValidateConnectionSettings(), "connection settings should reject missing user");
}

TEST_CASE("Connection settings validation rejects a missing database", "[common][db]")
{
    SetValidConnectionSettings();
    bahamut::settings::Set("network.SQL_DATABASE", std::string(""));

    BAHAMUT_REQUIRE(!bahamut::db::ValidateConnectionSettings(), "connection settings should reject missing database");
}

TEST_CASE("Connection log target omits credentials", "[common][db]")
{
    SetValidConnectionSettings();
    bahamut::settings::Set("network.SQL_HOST", std::string("db.local"));
    bahamut::settings::Set("network.SQL_PORT", 4406.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string("local-user"));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string("local-password"));
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb_test"));

    std::string target = bahamut::db::FormatConnectionLogTarget();

    BAHAMUT_REQUIRE(target == "bahamutdb_test@db.local:4406", "connection log target should include database host and port");
    BAHAMUT_REQUIRE(target.find("local-user") == std::string::npos, "connection log target should omit user");
    BAHAMUT_REQUIRE(target.find("local-password") == std::string::npos, "connection log target should omit password");
}

TEST_CASE("Connection log target brackets IPv6 hosts", "[common][db]")
{
    SetValidConnectionSettings();
    bahamut::settings::Set("network.SQL_HOST", std::string("::1"));
    bahamut::settings::Set("network.SQL_PORT", 3307.0);
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb_ipv6"));

    std::string target = bahamut::db::FormatConnectionLogTarget();

    BAHAMUT_REQUIRE(target == "bahamutdb_ipv6@[::1]:3307", "connection log target should bracket IPv6-style hosts");
}

TEST_CASE("Run transaction returns false when the commit fails", "[common][db]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;

    fake.db.enqueueUpdate(1);     // TransactionStart()
    fake.db.enqueueFailure(1213); // TransactionCommit() fails
    fake.db.enqueueUpdate(1);     // TransactionRollback()

    const std::function<void()> noopTransactionFn = []()
    {
    };

    const bool committed = bahamut::db::RunTransaction(noopTransactionFn);

    BAHAMUT_REQUIRE(!committed, "RunTransaction() should return false when COMMIT fails");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "a failed commit should still roll back");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == "COMMIT", "the second call should be the failing COMMIT");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == "ROLLBACK", "a failed COMMIT should be followed by ROLLBACK");
}

TEST_CASE("Scoped database guards survive out-of-order destruction", "[common][db]")
{
    using bahamut::db::OverrideDatabase;
    using bahamut::db::testing::ScopedFakeDatabase;

    auto guardA = std::make_unique<ScopedFakeDatabase>();
    auto guardB = std::make_unique<ScopedFakeDatabase>();
    BAHAMUT_REQUIRE(OverrideDatabase() == &guardB->db, "the newest install should be active");

    bahamut::db::Database* const bDb = &guardB->db;
    guardA.reset();
    BAHAMUT_REQUIRE(OverrideDatabase() == bDb, "destroying the older guard out of order should not disturb the active install");

    guardB.reset();
    BAHAMUT_REQUIRE(OverrideDatabase() == nullptr, "destroying the last guard should restore the default backend, never a dead predecessor");

    ScopedFakeDatabase outer;
    {
        ScopedFakeDatabase inner;
        BAHAMUT_REQUIRE(OverrideDatabase() == &inner.db, "the inner guard should be active while alive");
    }
    BAHAMUT_REQUIRE(OverrideDatabase() == &outer.db, "the outer guard should be active again after the inner one dies");
}

} // namespace
