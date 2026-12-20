#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>

#include "auth/account_session_lookup.h"
#include "common/db/fake_database.h"
#include "harness/require.h"
#include "session/session_auth.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

TEST_CASE("Session repository queries the session table", "[lobby][lobby-session-auth]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, { Row{ static_cast<std::int64_t>(42) } });

    bahamut::lobby::SessionLookupResult result = bahamut::lobby::GetUserIdFromSession("session-token");

    BAHAMUT_REQUIRE(result.Succeeded(), "active session lookup should succeed");
    BAHAMUT_REQUIRE(result.userId == 42, "active session lookup should return userid");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "session repository should execute one query");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::auth::kSelectAccountIdFromSessionSql, "session repository should use session lookup SQL");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.size() == 1, "session repository should bind one parameter");
    BAHAMUT_REQUIRE(result.dbStatus.Succeeded(), "active session lookup should preserve success status");
}

TEST_CASE("Session repository maps no rows to missing or expired", "[lobby][lobby-session-auth]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, {});

    bahamut::lobby::SessionLookupResult result = bahamut::lobby::GetUserIdFromSession("missing-token");

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing session lookup should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::SessionLookupError::MissingOrExpiredSession, "missing session lookup should report missing or expired");
    BAHAMUT_REQUIRE(result.userId == bahamut::lobby::kInvalidAccountId, "missing session lookup should return invalid user id");
    BAHAMUT_REQUIRE(result.dbStatus.Succeeded(), "missing session lookup should preserve successful query status");
}

TEST_CASE("Session repository maps a query failure", "[lobby][lobby-session-auth]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::lobby::SessionLookupResult result = bahamut::lobby::GetUserIdFromSession("session-token");

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed session lookup should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::SessionLookupError::QueryFailed, "failed session lookup should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed session lookup should preserve db error");
    BAHAMUT_REQUIRE(result.userId == bahamut::lobby::kInvalidAccountId, "failed session lookup should return invalid user id");
}

TEST_CASE("Session repository rejects a non-numeric scalar", "[lobby][lobby-session-auth]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, { Row{ std::string("not-a-user-id") } });

    bahamut::lobby::SessionLookupResult result = bahamut::lobby::GetUserIdFromSession("session-token");

    BAHAMUT_REQUIRE(!result.Succeeded(), "non-numeric scalar should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::SessionLookupError::QueryFailed, "non-numeric scalar should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "non-numeric scalar should set db query failed status");
}

TEST_CASE("Session repository rejects a zero user id", "[lobby][lobby-session-auth]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, { Row{ static_cast<std::int64_t>(bahamut::lobby::kInvalidAccountId) } });

    bahamut::lobby::SessionLookupResult result = bahamut::lobby::GetUserIdFromSession("session-token");

    BAHAMUT_REQUIRE(!result.Succeeded(), "zero userid should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::SessionLookupError::QueryFailed, "zero userid should report query failed");
    BAHAMUT_REQUIRE(result.userId == bahamut::lobby::kInvalidAccountId, "zero userid should return invalid user id");
}

} // namespace
