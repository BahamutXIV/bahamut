#include <catch2/catch_test_macros.hpp>

#include <string_view>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "service/database_bootstrap.h"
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

TEST_CASE("Database bootstrap prepare rejects an invalid config", "[common][database-bootstrap]")
{
    SetValidConnectionSettings();
    bahamut::settings::Set("network.SQL_LOGIN", std::string(""));

    bahamut::DatabaseBootstrapResult result = bahamut::PrepareServiceDatabase();

    BAHAMUT_REQUIRE(!result.Succeeded(), "database bootstrap should reject invalid database config");
    BAHAMUT_REQUIRE(result.databaseStatus.error == bahamut::db::DbError::InvalidConfig, "invalid database config should report invalid config");
}

TEST_CASE("Database bootstrap prepare succeeds with a valid config", "[common][database-bootstrap]")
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

    bahamut::DatabaseBootstrapResult result = bahamut::PrepareServiceDatabase();

    BAHAMUT_REQUIRE(result.Succeeded(), "a valid config should bootstrap successfully");
}

} // namespace
