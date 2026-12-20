#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

#include "db/query_validation.h"
#include "harness/require.h"

namespace
{

TEST_CASE("Query validation classifies select-like keywords as select", "[common][query-validation]")
{
    for (const std::string& query : { std::string("SELECT * FROM foo"), std::string("SHOW TABLES") })
    {
        BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword(query) == bahamut::db::ResultSetType::Select, query + " should classify as Select");
    }
}

TEST_CASE("Query validation classifies update-like keywords as update", "[common][query-validation]")
{
    const std::string queries[] = {
        "INSERT INTO foo VALUES (1)",
        "UPDATE foo SET a = 1",
        "DELETE FROM foo",
        "REPLACE INTO foo VALUES (1)",
        "CREATE TABLE foo (a INT)",
        "ALTER TABLE foo ADD b INT",
        "DROP TABLE foo",
        "TRUNCATE TABLE foo",
        "SET @@autocommit = 1",
        "START TRANSACTION",
        "COMMIT",
        "ROLLBACK",
    };

    for (const std::string& query : queries)
    {
        BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword(query) == bahamut::db::ResultSetType::Update, query + " should classify as Update");
    }
}

TEST_CASE("Query validation classifies junk and empty queries as invalid", "[common][query-validation]")
{
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword("") == bahamut::db::ResultSetType::Invalid, "empty query should classify as Invalid");
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword("   \n\n  ") == bahamut::db::ResultSetType::Invalid, "whitespace-only query should classify as Invalid");
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword("GARBAGE QUERY") == bahamut::db::ResultSetType::Invalid, "an unrecognized leading keyword should classify as Invalid");
}

TEST_CASE("Query validation ignores leading whitespace and newlines", "[common][query-validation]")
{
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword("\n\n  SELECT 1") == bahamut::db::ResultSetType::Select, "leading newlines and spaces should not affect classification");
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword("\tUPDATE foo SET a = 1") == bahamut::db::ResultSetType::Update, "a leading tab should not affect classification");
}

TEST_CASE("Query validation classifies lowercase keywords", "[common][query-validation]")
{
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword("select * from foo") == bahamut::db::ResultSetType::Select, "a lowercase keyword should still classify as Select");
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryLeadingKeyword("delete from foo") == bahamut::db::ResultSetType::Update, "a lowercase keyword should still classify as Update");
}

TEST_CASE("Query content validation rejects format holes and semicolons", "[common][query-validation]")
{
    BAHAMUT_REQUIRE(!bahamut::db::detail::validateQueryContent("SELECT {} FROM foo"), "a stray format hole should be rejected");
    BAHAMUT_REQUIRE(!bahamut::db::detail::validateQueryContent("SELECT 1; SELECT 2"), "an embedded semicolon should be rejected");
    BAHAMUT_REQUIRE(bahamut::db::detail::validateQueryContent("SELECT * FROM foo WHERE name LIKE '%bar%'"), "the SQL wildcard '%' should be allowed");
}

TEST_CASE("Statement kind classifies reads and writes", "[common][query-validation]")
{
    using bahamut::db::detail::StatementKind;
    using bahamut::db::detail::statementKind;

    for (const std::string& query : { std::string("SELECT * FROM foo"), std::string("SHOW TABLES") })
    {
        BAHAMUT_REQUIRE(statementKind(query) == StatementKind::Read, query + " should classify as Read");
    }

    const std::string writeQueries[] = {
        "INSERT INTO foo VALUES (1)",
        "UPDATE foo SET a = 1",
        "DELETE FROM foo",
        "REPLACE INTO foo VALUES (1)",
        "CREATE TABLE foo (a INT)",
        "ALTER TABLE foo ADD b INT",
        "DROP TABLE foo",
        "TRUNCATE TABLE foo",
        "SET @@autocommit = 1",
    };
    for (const std::string& query : writeQueries)
    {
        BAHAMUT_REQUIRE(statementKind(query) == StatementKind::Write, query + " should classify as Write");
    }
}

TEST_CASE("Statement kind classifies transaction control", "[common][query-validation]")
{
    using bahamut::db::detail::StatementKind;
    using bahamut::db::detail::statementKind;

    BAHAMUT_REQUIRE(statementKind("START TRANSACTION") == StatementKind::TransactionStart, "START TRANSACTION should classify as TransactionStart");
    BAHAMUT_REQUIRE(statementKind("COMMIT") == StatementKind::TransactionCommit, "COMMIT should classify as TransactionCommit");
    BAHAMUT_REQUIRE(statementKind("ROLLBACK") == StatementKind::TransactionRollback, "ROLLBACK should classify as TransactionRollback");
}

TEST_CASE("Statement kind ignores case and leading whitespace", "[common][query-validation]")
{
    using bahamut::db::detail::StatementKind;
    using bahamut::db::detail::statementKind;

    BAHAMUT_REQUIRE(statementKind("select * from foo") == StatementKind::Read, "a lowercase leading keyword should still classify as Read");
    BAHAMUT_REQUIRE(statementKind("\n\n  commit") == StatementKind::TransactionCommit, "leading whitespace and lowercase should not affect classification");
    BAHAMUT_REQUIRE(statementKind("\trollback") == StatementKind::TransactionRollback, "a leading tab should not affect classification");
}

TEST_CASE("Placeholder count counts question marks", "[common][query-validation]")
{
    using bahamut::db::detail::countPlaceholders;

    BAHAMUT_REQUIRE(countPlaceholders("SELECT 1") == 0, "a query without placeholders should count zero");
    BAHAMUT_REQUIRE(countPlaceholders("SELECT ?, ?, ?") == 3, "each '?' character should be counted");
    BAHAMUT_REQUIRE(countPlaceholders("INSERT INTO foo (a, b) VALUES (?, ?)") == 2, "placeholders should be counted regardless of surrounding SQL");
}

} // namespace
