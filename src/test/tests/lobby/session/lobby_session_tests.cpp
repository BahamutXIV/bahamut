#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "auth/account_session_lookup.h"
#include "common/db/fake_database.h"
#include "harness/require.h"
#include "session/session_auth.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

void SeedActiveSession(ScopedFakeDatabase& fake, std::uint32_t userId)
{
    fake.db.enqueueSelect({ "account_id" }, { Row{ static_cast<std::int64_t>(userId) } });
}

void SeedMissingOrExpiredSession(ScopedFakeDatabase& fake)
{
    fake.db.enqueueSelect({ "account_id" }, {});
}

void SeedQueryFailure(ScopedFakeDatabase& fake)
{
    fake.db.enqueueFailure(0);
}

bahamut::lobby::SessionAcknowledgementRequest MakeRequest()
{
    bahamut::lobby::SessionAcknowledgementRequest request;
    request.sequence = 7;
    request.session  = "active-session-token";
    request.version  = "1.23b";
    return request;
}

TEST_CASE("Session lookup contract uses the accounts sessions table and active filter", "[lobby][lobby-session]")
{
    std::string_view query = bahamut::auth::kSelectAccountIdFromSessionSql;

    BAHAMUT_REQUIRE(query.find("FROM accounts_sessions") != std::string_view::npos, "session lookup query should read accounts_sessions");
    BAHAMUT_REQUIRE(query.find("expires_at > NOW()") != std::string_view::npos, "session lookup query should preserve active-session filter");
}

TEST_CASE("Session acknowledgement accepts an active session", "[lobby][lobby-session]")
{
    ScopedFakeDatabase fake;
    SeedActiveSession(fake, 42);

    bahamut::lobby::SessionAcknowledgementPlan plan =
        bahamut::lobby::PlanSessionAcknowledgement(MakeRequest());

    BAHAMUT_REQUIRE(plan.Succeeded(), "active session acknowledgement should succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::lobby::SessionAcknowledgementAction::SendAccountList, "active session should send account list");
    BAHAMUT_REQUIRE(plan.sequence == 7, "session acknowledgement should preserve sequence");
    BAHAMUT_REQUIRE(plan.currentUserId == 42, "active session should set current user id");
    BAHAMUT_REQUIRE(plan.currentSessionToken == "active-session-token", "active session should preserve session token");
    BAHAMUT_REQUIRE(plan.clientVersion == "1.23b", "active session should preserve client version");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "active session should query the database once");
    BAHAMUT_REQUIRE(std::get<std::string>(fake.db.calls[0].params[0]) == "active-session-token", "active session should query with the parsed token");
    BAHAMUT_REQUIRE(plan.accounts.size() == 1, "active session should return one default account");
    BAHAMUT_REQUIRE(plan.accounts[0].id == bahamut::lobby::kDefaultLobbyAccountId, "default account should preserve account id");
    BAHAMUT_REQUIRE(plan.accounts[0].name == bahamut::lobby::kDefaultLobbyAccountName, "default account should preserve account name");
}

TEST_CASE("Session acknowledgement accepts a parsed session packet", "[lobby][lobby-session]")
{
    ScopedFakeDatabase fake;
    SeedActiveSession(fake, 42);

    bahamut::protocol::lobby::SessionPacket packet;
    packet.sequence = 7;
    packet.session  = "active-session-token";
    packet.version  = "1.23b";

    bahamut::lobby::SessionAcknowledgementPlan plan =
        bahamut::lobby::PlanSessionAcknowledgement(packet);

    BAHAMUT_REQUIRE(plan.Succeeded(), "parsed session packet acknowledgement should succeed");
    BAHAMUT_REQUIRE(plan.sequence == 7, "parsed session packet should preserve sequence");
    BAHAMUT_REQUIRE(plan.currentSessionToken == "active-session-token", "parsed session packet should preserve session token");
    BAHAMUT_REQUIRE(plan.clientVersion == "1.23b", "parsed session packet should preserve client version");
}

TEST_CASE("A missing or expired session returns an error", "[lobby][lobby-session]")
{
    ScopedFakeDatabase fake;
    SeedMissingOrExpiredSession(fake);

    bahamut::lobby::SessionAcknowledgementPlan plan =
        bahamut::lobby::PlanSessionAcknowledgement(MakeRequest());

    BAHAMUT_REQUIRE(!plan.Succeeded(), "missing or expired session should not succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::lobby::SessionAcknowledgementAction::SendExpiredSessionError, "missing or expired session should send expired session error");
    BAHAMUT_REQUIRE(plan.error == bahamut::lobby::SessionAcknowledgementError::MissingOrExpiredSession, "missing or expired session should report missing or expired error");
    BAHAMUT_REQUIRE(plan.clientErrorCode == bahamut::lobby::kExpiredSessionErrorCode, "missing or expired session should preserve error code");
    BAHAMUT_REQUIRE(plan.clientErrorMessage == bahamut::lobby::kExpiredSessionErrorMessage, "missing or expired session should preserve error message");
    BAHAMUT_REQUIRE(plan.accounts.empty(), "missing or expired session should not return accounts");
}

TEST_CASE("An empty session does not query the repository", "[lobby][lobby-session]")
{
    ScopedFakeDatabase                            fake;
    bahamut::lobby::SessionAcknowledgementRequest request = MakeRequest();
    request.session.clear();

    bahamut::lobby::SessionAcknowledgementPlan plan =
        bahamut::lobby::PlanSessionAcknowledgement(request);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "empty session should not succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::lobby::SessionAcknowledgementAction::SendExpiredSessionError, "empty session should send expired session error");
    BAHAMUT_REQUIRE(plan.error == bahamut::lobby::SessionAcknowledgementError::EmptySessionToken, "empty session should report empty token");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "empty session should not query the database");
}

TEST_CASE("A database failure does not become an account list", "[lobby][lobby-session]")
{
    ScopedFakeDatabase fake;
    SeedQueryFailure(fake);

    bahamut::lobby::SessionAcknowledgementPlan plan =
        bahamut::lobby::PlanSessionAcknowledgement(MakeRequest());

    BAHAMUT_REQUIRE(!plan.Succeeded(), "query failure should not succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::lobby::SessionAcknowledgementAction::ReportDatabaseFailure, "query failure should report database failure");
    BAHAMUT_REQUIRE(plan.error == bahamut::lobby::SessionAcknowledgementError::QueryFailed, "query failure should preserve query failed error");
    BAHAMUT_REQUIRE(plan.dbStatus.error == bahamut::db::DbError::QueryFailed, "query failure should preserve db status");
    BAHAMUT_REQUIRE(plan.accounts.empty(), "query failure should not return accounts");
}

TEST_CASE("Session lookup success requires a non-zero user id", "[lobby][lobby-session]")
{
    bahamut::lobby::SessionLookupResult result;
    result.userId = bahamut::lobby::kInvalidAccountId;

    BAHAMUT_REQUIRE(!result.Succeeded(), "session lookup should reject zero user id");
}

} // namespace
