#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include <httplib.h>

#include "auth/account_session.h"
#include "auth/endpoints/session_current.h"
#include "common/db/keyed_fake_database.h"
#include "harness/require.h"

namespace
{

using bahamut::auth::AccountSessionQueryError;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

struct GetResult
{
    bool        responded = false;
    int         status    = 0;
    std::string body;
};

GetResult PerformSessionCurrentGet(
    const std::string&      path,
    const httplib::Headers& headers)
{
    httplib::Server server;
    bahamut::auth::endpoints::RegisterSessionCurrent(server);

    GetResult result;

    const int boundPort = server.bind_to_any_port("127.0.0.1");
    if (boundPort <= 0)
    {
        return result;
    }

    std::thread serverThread([&]
                             {
                                 server.listen_after_bind();
                             });
    for (int attempts = 0; attempts < 200 && !server.is_running(); ++attempts)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    httplib::Client client("127.0.0.1", boundPort);
    client.set_connection_timeout(5);
    client.set_read_timeout(5);
    auto response = client.Get(path, headers);

    server.stop();
    if (serverThread.joinable())
    {
        serverThread.join();
    }

    if (response)
    {
        result.responded = true;
        result.status    = response->status;
        result.body      = response->body;
    }

    return result;
}

void RegisterValidSession(ScopedKeyedFakeDatabase& fake, std::uint32_t accountId)
{
    fake.db.onSelect(
        std::string(bahamut::auth::kSelectAccountIdFromSessionSql),
        { "account_id" },
        { Row{ static_cast<std::int64_t>(accountId) } });
}

void RegisterFailedLookup(ScopedKeyedFakeDatabase& fake, AccountSessionQueryError error)
{
    if (error == AccountSessionQueryError::QueryFailed)
    {
        fake.db.onFailure(std::string(bahamut::auth::kSelectAccountIdFromSessionSql), 2013);
        return;
    }

    fake.db.onSelect(std::string(bahamut::auth::kSelectAccountIdFromSessionSql), { "account_id" }, {});
}

const std::string kPath{ bahamut::auth::endpoints::kSessionCurrentPath };

bool BodyReportsValid(const GetResult& result, bool expectedValid)
{
    const std::string needle = expectedValid ? "\"valid\":true" : "\"valid\":false";
    return result.body.find(needle) != std::string::npos;
}

TEST_CASE("Session current returns 200 for a valid bearer token", "[auth][session-current]")
{
    ScopedKeyedFakeDatabase fake;
    RegisterValidSession(fake, 42);

    const GetResult result = PerformSessionCurrentGet(
        kPath, { { "Authorization", "Bearer live-token" } });

    const auto lookupCallIt = std::find_if(
        fake.db.calls.begin(),
        fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kSelectAccountIdFromSessionSql;
        });

    BAHAMUT_REQUIRE(result.responded, "endpoint should respond to a Bearer GET");
    BAHAMUT_REQUIRE(result.status == 200, "a valid session should return 200");
    BAHAMUT_REQUIRE(BodyReportsValid(result, true), "200 body should report valid:true");
    BAHAMUT_REQUIRE(lookupCallIt != fake.db.calls.end(), "the repository should be queried exactly once");
    BAHAMUT_REQUIRE(std::get<std::string>(lookupCallIt->params.at(0)) == "live-token", "the Bearer prefix should be stripped before lookup");
}

TEST_CASE("Session current returns 401 for a missing authorization header", "[auth][session-current]")
{
    ScopedKeyedFakeDatabase fake;
    RegisterValidSession(fake, 42);

    const GetResult result = PerformSessionCurrentGet(kPath, {});

    BAHAMUT_REQUIRE(result.responded, "endpoint should respond without a header");
    BAHAMUT_REQUIRE(result.status == 401, "a missing token should return 401");
    BAHAMUT_REQUIRE(BodyReportsValid(result, false), "401 body should report valid:false");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "an empty token should short-circuit before any lookup");
}

TEST_CASE("Session current returns 401 for a non-bearer authorization header", "[auth][session-current]")
{
    ScopedKeyedFakeDatabase fake;
    RegisterValidSession(fake, 42);

    const GetResult result = PerformSessionCurrentGet(
        kPath, { { "Authorization", "live-token" } });

    BAHAMUT_REQUIRE(result.responded, "endpoint should respond to a non-Bearer header");
    BAHAMUT_REQUIRE(result.status == 401, "an Authorization header without the Bearer prefix should return 401");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "a non-Bearer header should not be treated as a token");
}

TEST_CASE("Session current returns 401 for an unknown session", "[auth][session-current]")
{
    ScopedKeyedFakeDatabase fake;
    RegisterFailedLookup(fake, AccountSessionQueryError::NotFound);

    const GetResult result = PerformSessionCurrentGet(
        kPath, { { "Authorization", "Bearer expired-token" } });

    const auto lookupCallIt = std::find_if(
        fake.db.calls.begin(),
        fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kSelectAccountIdFromSessionSql;
        });

    BAHAMUT_REQUIRE(result.responded, "endpoint should respond");
    BAHAMUT_REQUIRE(result.status == 401, "an unknown or expired session should return 401");
    BAHAMUT_REQUIRE(BodyReportsValid(result, false), "401 body should report valid:false");
    BAHAMUT_REQUIRE((lookupCallIt != fake.db.calls.end() && std::get<std::string>(lookupCallIt->params.at(0)) == "expired-token"), "the extracted token should reach the repository");
}

TEST_CASE("Session current returns 503 when the lookup query fails", "[auth][session-current]")
{
    ScopedKeyedFakeDatabase fake;
    RegisterFailedLookup(fake, AccountSessionQueryError::QueryFailed);

    const GetResult result = PerformSessionCurrentGet(
        kPath, { { "Authorization", "Bearer any-token" } });

    BAHAMUT_REQUIRE(result.responded, "endpoint should respond");
    BAHAMUT_REQUIRE(result.status == 503, "a failed lookup query should return 503, not 401");
    BAHAMUT_REQUIRE(BodyReportsValid(result, false), "503 body should report valid:false");
}

TEST_CASE("Session current ignores a token query parameter", "[auth][session-current]")
{
    ScopedKeyedFakeDatabase fake;
    RegisterValidSession(fake, 42);

    const GetResult result = PerformSessionCurrentGet(
        kPath + "?token=live-token", {});

    BAHAMUT_REQUIRE(result.responded, "endpoint should respond to a ?token= GET");
    BAHAMUT_REQUIRE(result.status == 401, "a token supplied only via the query string should be rejected");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "the query-string token must not be honored");
}

} // namespace
