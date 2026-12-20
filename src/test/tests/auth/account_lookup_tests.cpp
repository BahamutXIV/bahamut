#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>

#include "auth/account_lookup.h"
#include "common/db/fake_database.h"
#include "harness/require.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

Row MakeAccountRow(
    std::uint32_t    id,
    std::string_view username,
    std::string_view passwordHash,
    std::int64_t     status,
    std::int64_t     priv)
{
    return Row{
        static_cast<std::int64_t>(id),
        std::string(username),
        std::string(passwordHash),
        status,
        priv
    };
}

TEST_CASE("Account lookup by username maps the row", "[auth][account-lookup]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        { "id", "username", "password_hash", "status", "privilege" },
        { MakeAccountRow(7, "alice", "$argon2id$abc", 1, 2) });

    bahamut::auth::AccountLookupResult result = bahamut::auth::LookupAccountByUsername("alice");

    BAHAMUT_REQUIRE(result.Succeeded(), "lookup should succeed");
    BAHAMUT_REQUIRE(result.account.id == 7, "lookup should map account id");
    BAHAMUT_REQUIRE(result.account.username == "alice", "lookup should map username");
    BAHAMUT_REQUIRE(result.account.passwordHash == "$argon2id$abc", "lookup should map password hash");
    BAHAMUT_REQUIRE(result.account.status == 1, "lookup should map status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "lookup should run one query");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::auth::kSelectAccountByUsernameSql, "lookup should use lookup sql");
}

TEST_CASE("Account lookup by username reports not found for an empty result", "[auth][account-lookup]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id", "username", "password_hash", "status", "privilege" }, {});

    bahamut::auth::AccountLookupResult result = bahamut::auth::LookupAccountByUsername("missing");

    BAHAMUT_REQUIRE(!result.Succeeded(), "lookup should not succeed on empty result");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountQueryError::NotFound, "lookup should report not found");
}

TEST_CASE("Account lookup by username reports a query failure", "[auth][account-lookup]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(2013);

    bahamut::auth::AccountLookupResult result = bahamut::auth::LookupAccountByUsername("alice");

    BAHAMUT_REQUIRE(!result.Succeeded(), "lookup should not succeed on query failure");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountQueryError::QueryFailed, "lookup should report query failed");
}

} // namespace
