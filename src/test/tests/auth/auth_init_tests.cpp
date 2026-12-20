#include <catch2/catch_test_macros.hpp>

#include <string_view>

#include "auth/service_init.h"
#include "common/db/fake_database.h"
#include "harness/require.h"
#include "settings.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

void SetValidConnectionSettings()
{
    bahamut::settings::Set("network.SQL_HOST", std::string("127.0.0.1"));
    bahamut::settings::Set("network.SQL_PORT", 3306.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string("bahamut"));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string(""));
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb"));
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);
}

TEST_CASE("Auth init rejects an invalid database config", "[auth][auth-init]")
{
    SetValidConnectionSettings();
    bahamut::settings::Set("network.SQL_LOGIN", std::string(""));

    bahamut::auth::AuthRuntimeInit init =
        bahamut::auth::InitAuthRuntime();

    BAHAMUT_REQUIRE(!init.Succeeded(), "auth init should reject invalid database config");
    BAHAMUT_REQUIRE(init.databaseStatus.error == bahamut::db::DbError::InvalidConfig, "invalid database config should report invalid config");
    BAHAMUT_REQUIRE(init.sessionIdGenerator == nullptr, "invalid database config should not create session id generator");
}

TEST_CASE("Auth init succeeds with a valid config", "[auth][auth-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        { "character_set_database", "collation_database", "character_set_client", "character_set_connection", "character_set_results" },
        { Row{
            std::string("utf8mb4"),
            std::string("utf8mb4_general_ci"),
            std::string("utf8mb4"),
            std::string("utf8mb4"),
            std::string("utf8mb4") } });

    bahamut::auth::AuthRuntimeInit init =
        bahamut::auth::InitAuthRuntime();

    BAHAMUT_REQUIRE(init.Succeeded(), "a valid config should compose successfully");
    BAHAMUT_REQUIRE(init.sessionIdGenerator != nullptr, "init should create a session id generator");
}

} // namespace
