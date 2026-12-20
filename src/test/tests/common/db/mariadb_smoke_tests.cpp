#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "db/database.h"
#include "harness/require.h"
#include "settings.h"

namespace
{

void InitializeDatabase()
{
    std::string initializationError;
    bool        initialized = false;
    try
    {
        bahamut::settings::Init(".");
        initialized = true;
    }
    catch (const std::exception& ex)
    {
        initializationError = ex.what();
    }
    BAHAMUT_REQUIRE(initialized, "settings::Init failed: " + initializationError);
    BAHAMUT_REQUIRE(bahamut::db::ValidateConnectionSettings(), "database connection settings should validate");
}

struct SmokeTableCleanup
{
    const char* dropQuery;

    ~SmokeTableCleanup()
    {
        try
        {
            (void)bahamut::db::PreparedStmt(dropQuery);
        }
        catch (...)
        {
        }
    }
};

struct SmokeTransactionCleanup
{
    bool active = false;

    ~SmokeTransactionCleanup()
    {
        if (active)
        {
            try
            {
                (void)bahamut::db::TransactionRollback();
            }
            catch (...)
            {
            }
        }
    }
};

TEST_CASE("MariaDB smoke reports a non-empty version", "[common][database][mariadb-smoke]")
{
    InitializeDatabase();
    const std::string version       = bahamut::db::GetDatabaseVersion();
    const std::string driverVersion = bahamut::db::GetDriverVersion();

    BAHAMUT_REQUIRE(!version.empty(), "database version should be non-empty");
    BAHAMUT_REQUIRE(!driverVersion.empty(), "database driver version should be non-empty");
}

TEST_CASE("MariaDB smoke charset check reports UTF-8", "[common][database][mariadb-smoke]")
{
    InitializeDatabase();
    bahamut::db::CheckCharset();

    std::unique_ptr<bahamut::db::ResultSet> rset =
        bahamut::db::PreparedStmt("SELECT @@character_set_database, @@collation_database");
    BAHAMUT_REQUIRE(rset != nullptr, "database charset query should succeed");
    BAHAMUT_REQUIRE(rset->Next(), "database charset query should return one row");

    const std::string charset   = rset->Get<std::string>(0);
    const std::string collation = rset->Get<std::string>(1);
    BAHAMUT_REQUIRE(charset.starts_with("utf8"), "database charset should be utf8*");
    BAHAMUT_REQUIRE(collation.starts_with("utf8"), "database collation should be utf8*");
}

TEST_CASE("MariaDB smoke prepared typed values round-trip", "[common][database][mariadb-smoke]")
{
    InitializeDatabase();
    (void)bahamut::db::PreparedStmt("DROP TEMPORARY TABLE IF EXISTS bahamut_smoke_probe");
    const SmokeTableCleanup tableCleanup{ "DROP TEMPORARY TABLE IF EXISTS bahamut_smoke_probe" };

    std::unique_ptr<bahamut::db::ResultSet> create = bahamut::db::PreparedStmt(
        "CREATE TEMPORARY TABLE bahamut_smoke_probe ("
        "id INT UNSIGNED NOT NULL, "
        "name VARCHAR(64) NOT NULL, "
        "note VARCHAR(64) NULL, "
        "big_value BIGINT UNSIGNED NOT NULL, "
        "amount FLOAT NOT NULL, "
        "PRIMARY KEY (id)) ENGINE=InnoDB");
    BAHAMUT_REQUIRE(create != nullptr, "database typed round-trip table should be created");

    std::unique_ptr<bahamut::db::ResultSet> insertResult = bahamut::db::PreparedStmt(
        "INSERT INTO bahamut_smoke_probe (id, name, big_value, amount) VALUES (?, ?, ?, ?)",
        std::uint32_t{ 1 },
        std::string("bahamut-database-smoke"),
        std::uint64_t{ 9876543210ULL },
        12.5f);
    BAHAMUT_REQUIRE(insertResult != nullptr, "database typed round-trip insert should succeed");
    BAHAMUT_REQUIRE((insertResult != nullptr && insertResult->RowsAffected() == 1), "database typed round-trip insert should affect one row");

    std::unique_ptr<bahamut::db::ResultSet> selectResult = bahamut::db::PreparedStmt(
        "SELECT id, name, note, big_value, amount FROM bahamut_smoke_probe WHERE id = ?", std::uint32_t{ 1 });
    BAHAMUT_REQUIRE(selectResult != nullptr, "database typed round-trip select should succeed");
    BAHAMUT_REQUIRE((selectResult != nullptr && selectResult->Next()), "database typed round-trip select should return one row");

    BAHAMUT_REQUIRE(selectResult->Get<std::uint32_t>("id") == 1, "database typed round-trip should read int column");
    BAHAMUT_REQUIRE(selectResult->Get<std::string>("name") == "bahamut-database-smoke", "database typed round-trip should read string column");
    BAHAMUT_REQUIRE(selectResult->IsNull("note"), "database typed round-trip should read null column");
    BAHAMUT_REQUIRE(selectResult->Get<std::uint64_t>("big_value") == 9876543210ULL, "database typed round-trip should read 64-bit column");
    BAHAMUT_REQUIRE(selectResult->Get<float>("amount") == 12.5f, "database typed round-trip should read float column");

    std::unique_ptr<bahamut::db::ResultSet> deleteResult =
        bahamut::db::PreparedStmt("DELETE FROM bahamut_smoke_probe WHERE id = ?", std::uint32_t{ 1 });
    BAHAMUT_REQUIRE((deleteResult != nullptr && deleteResult->RowsAffected() == 1), "database typed round-trip delete should affect one row");
}

TEST_CASE("MariaDB smoke transaction commit and rollback", "[common][database][mariadb-smoke]")
{
    InitializeDatabase();
    (void)bahamut::db::PreparedStmt("DROP TEMPORARY TABLE IF EXISTS bahamut_smoke_txn");
    const SmokeTableCleanup tableCleanup{ "DROP TEMPORARY TABLE IF EXISTS bahamut_smoke_txn" };
    SmokeTransactionCleanup transactionCleanup;

    std::unique_ptr<bahamut::db::ResultSet> create = bahamut::db::PreparedStmt(
        "CREATE TEMPORARY TABLE bahamut_smoke_txn (id INT UNSIGNED NOT NULL, PRIMARY KEY (id)) ENGINE=InnoDB");
    BAHAMUT_REQUIRE(create != nullptr, "database transaction fixture table should be created");

    transactionCleanup.active = true;
    BAHAMUT_REQUIRE(bahamut::db::TransactionStart(), "database commit transaction should start");

    std::unique_ptr<bahamut::db::ResultSet> committedInsert =
        bahamut::db::PreparedStmt("INSERT INTO bahamut_smoke_txn (id) VALUES (?)", std::uint32_t{ 1 });
    BAHAMUT_REQUIRE(committedInsert != nullptr, "database committed insert should succeed");
    BAHAMUT_REQUIRE(bahamut::db::TransactionCommit(), "database transaction should commit");
    transactionCleanup.active = false;

    std::unique_ptr<bahamut::db::ResultSet> afterCommit =
        bahamut::db::PreparedStmt("SELECT id FROM bahamut_smoke_txn WHERE id = ?", std::uint32_t{ 1 });
    BAHAMUT_REQUIRE((afterCommit != nullptr && afterCommit->Next()), "database committed row should be visible after commit");

    transactionCleanup.active = true;
    BAHAMUT_REQUIRE(bahamut::db::TransactionStart(), "database rollback transaction should start");

    std::unique_ptr<bahamut::db::ResultSet> rolledBackInsert =
        bahamut::db::PreparedStmt("INSERT INTO bahamut_smoke_txn (id) VALUES (?)", std::uint32_t{ 2 });
    BAHAMUT_REQUIRE(rolledBackInsert != nullptr, "database rolled-back insert should succeed before rollback");
    BAHAMUT_REQUIRE(bahamut::db::TransactionRollback(), "database transaction should roll back");
    transactionCleanup.active = false;

    std::unique_ptr<bahamut::db::ResultSet> afterRollback =
        bahamut::db::PreparedStmt("SELECT id FROM bahamut_smoke_txn WHERE id = ?", std::uint32_t{ 2 });
    BAHAMUT_REQUIRE((afterRollback != nullptr && !afterRollback->Next()), "database rolled-back row should not be visible after rollback");
}

TEST_CASE("MariaDB smoke duplicate key reports the last error number", "[common][database][mariadb-smoke]")
{
    InitializeDatabase();
    (void)bahamut::db::PreparedStmt("DROP TEMPORARY TABLE IF EXISTS bahamut_smoke_dup");
    const SmokeTableCleanup tableCleanup{ "DROP TEMPORARY TABLE IF EXISTS bahamut_smoke_dup" };

    std::unique_ptr<bahamut::db::ResultSet> create = bahamut::db::PreparedStmt(
        "CREATE TEMPORARY TABLE bahamut_smoke_dup ("
        "id INT UNSIGNED NOT NULL, "
        "name VARCHAR(32) NOT NULL, "
        "PRIMARY KEY (id), "
        "UNIQUE KEY name_unique (name)) ENGINE=InnoDB");
    BAHAMUT_REQUIRE(create != nullptr, "database duplicate-key fixture table should be created");

    std::unique_ptr<bahamut::db::ResultSet> firstInsert = bahamut::db::PreparedStmt(
        "INSERT INTO bahamut_smoke_dup (id, name) VALUES (?, ?)", std::uint32_t{ 1 }, std::string("bahamut-smoke-dup"));
    BAHAMUT_REQUIRE(firstInsert != nullptr, "database first duplicate-key insert should succeed");

    std::unique_ptr<bahamut::db::ResultSet> duplicateInsert = bahamut::db::PreparedStmt(
        "INSERT INTO bahamut_smoke_dup (id, name) VALUES (?, ?)", std::uint32_t{ 2 }, std::string("bahamut-smoke-dup"));
    BAHAMUT_REQUIRE(duplicateInsert == nullptr, "database duplicate-key insert should fail against the unique index");

    constexpr unsigned int kDuplicateKeyErrorNumber = 1062; // MySQL/MariaDB ER_DUP_ENTRY.
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == kDuplicateKeyErrorNumber, "database duplicate-key insert should report MySQL error 1062");
}

} // namespace
