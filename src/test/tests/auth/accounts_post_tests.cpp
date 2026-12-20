#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <httplib.h>

#include "auth/auth_engine.h"
#include "auth/auth_login_settings.h"
#include "auth/clock.h"
#include "auth/endpoints/accounts_post.h"
#include "auth/rate_limiter.h"
#include "common/crypto/argon2_hasher.h"
#include "common/db/fake_database.h"
#include "common/db/keyed_fake_database.h"
#include "db/database.h"
#include "harness/require.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

class AdvanceableClock final : public bahamut::auth::IClock
{
public:
    explicit AdvanceableClock(bahamut::auth::TimePoint wallTime)
    : wallTime_(wallTime)
    {
    }

    bahamut::auth::TimePoint Now() override
    {
        return wallTime_;
    }

    bahamut::auth::SteadyTimePoint SteadyNow() override
    {
        return steadyTime_;
    }

    void SetWallTime(bahamut::auth::TimePoint wallTime)
    {
        wallTime_ = wallTime;
    }

    void AdvanceSteady(std::chrono::seconds delta)
    {
        steadyTime_ += delta;
    }

private:
    bahamut::auth::TimePoint       wallTime_;
    bahamut::auth::SteadyTimePoint steadyTime_{};
};

bahamut::auth::TimePoint FixedRegistrationTime()
{
    using namespace std::chrono;
    constexpr std::int64_t kEpochSeconds = 1779046524LL;
    return system_clock::time_point(seconds(kEpochSeconds));
}

std::vector<std::string> kAccountRowColumns{ "id", "username", "password_hash", "status", "privilege" };

void RegisterUsernameNotFound(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(std::string(bahamut::auth::kSelectAccountByUsernameSql), kAccountRowColumns, {});
}

void RegisterExistingUsername(ScopedKeyedFakeDatabase& fake, std::uint32_t accountId, const std::string& username)
{
    fake.db.onSelect(
        std::string(bahamut::auth::kSelectAccountByUsernameSql),
        kAccountRowColumns,
        { Row{ static_cast<std::int64_t>(accountId), username, std::string("$argon2id$existing"), static_cast<std::int64_t>(1), static_cast<std::int64_t>(1) } });
}

void RegisterSuccessfulInsert(ScopedKeyedFakeDatabase& fake, std::uint32_t newAccountId)
{
    fake.db.onUpdate(std::string(bahamut::auth::kInsertAccountSql), 1);
    fake.db.onSelect(
        std::string(bahamut::auth::kSelectLastInsertIdSql),
        { "LAST_INSERT_ID()" },
        { Row{ static_cast<std::int64_t>(newAccountId) } });
}

struct ServerHarness
{
    ScopedKeyedFakeDatabase       fake;
    bahamut::crypto::Argon2Hasher hasher;
    AdvanceableClock              clock{ FixedRegistrationTime() };
    bahamut::auth::LoginSettings  login;
    bahamut::auth::AuthEngine     engine;
    std::uint16_t                 port = 0;

    ServerHarness()
    : ServerHarness(bahamut::auth::LoginSettings{})
    {
    }

    explicit ServerHarness(bahamut::auth::LoginSettings loginSettings)
    : login(std::move(loginSettings))
    , engine([this]
             {
                 bahamut::auth::AuthConfig config;
                 config.bindHost = "127.0.0.1";
                 config.bindPort = 0;
                 config.hasher   = &hasher;
                 config.clock    = &clock;
                 config.login    = login;
                 return config;
             }())
    {
    }

    bool Start()
    {
        if (!engine.ListenInBackground())
        {
            return false;
        }
        port = engine.BoundPort();
        return port != 0;
    }

    ~ServerHarness()
    {
        engine.Stop();
    }
};

httplib::Client MakeClient(std::uint16_t port)
{
    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(5);
    client.set_read_timeout(5);
    return client;
}

struct BoundEndpointServer
{
    httplib::Server server;
    int             port = 0;
    std::thread     listener;

    bool Start()
    {
        port = server.bind_to_any_port("127.0.0.1");
        if (port <= 0)
        {
            return false;
        }

        listener = std::thread([this]
                               {
                                   server.listen_after_bind();
                               });
        for (int attempts = 0; attempts < 200 && !server.is_running(); ++attempts)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return server.is_running();
    }

    ~BoundEndpointServer()
    {
        server.stop();
        if (listener.joinable())
        {
            listener.join();
        }
    }
};

TEST_CASE("Register returns the contract response for a valid account", "[auth][accounts-post]")
{
    ServerHarness harness;
    RegisterUsernameNotFound(harness.fake);
    RegisterSuccessfulInsert(harness.fake, 42);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice-1\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST /api/v1/accounts should respond");

    BAHAMUT_REQUIRE(response->status == 201, "happy path should return 201");
    BAHAMUT_REQUIRE(response->body.find("\"username\":\"alice-1\"") != std::string::npos, "response should echo the submitted username verbatim");
    BAHAMUT_REQUIRE(response->body.find("\"created_at\":\"") != std::string::npos, "response should include a created_at field");
    BAHAMUT_REQUIRE(response->body.find("Z\"") != std::string::npos, "created_at must end in Z to be RFC 3339 UTC");
    BAHAMUT_REQUIRE(response->body.find("session_id") == std::string::npos, "registration response must not carry a session token");

    const auto insertCallIt = std::find_if(
        harness.fake.db.calls.begin(),
        harness.fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kInsertAccountSql;
        });
    BAHAMUT_REQUIRE(insertCallIt != harness.fake.db.calls.end(), "registration should call the insert exactly once");

    const std::string passwordHash = std::get<std::string>(insertCallIt->params.at(1));
    BAHAMUT_REQUIRE(passwordHash.rfind("$argon2id$", 0) == 0, "stored password hash should be a PHC string starting with $argon2id$");
    BAHAMUT_REQUIRE(passwordHash.find("hunter2hunter") == std::string::npos, "plaintext password must not appear in the stored hash");

    const std::string formatted       = bahamut::auth::FormatRfc3339Utc(FixedRegistrationTime());
    const std::string expectedLiteral = std::string("\"created_at\":\"") + formatted + "\"";
    BAHAMUT_REQUIRE(response->body.find(expectedLiteral) != std::string::npos, "created_at should match the frozen clock formatted as RFC 3339 UTC");
}

TEST_CASE("Register returns 409 for a taken username", "[auth][accounts-post]")
{
    ServerHarness harness;
    RegisterExistingUsername(harness.fake, 1, "alice");

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    const bool noInsertCalled = std::none_of(
        harness.fake.db.calls.begin(),
        harness.fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kInsertAccountSql;
        });

    BAHAMUT_REQUIRE(response->status == 409, "existing username should return 409");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"username_taken\"") != std::string::npos, "409 body should carry username_taken code");
    BAHAMUT_REQUIRE(noInsertCalled, "409 should not call the insert");
}

TEST_CASE("Register rejects malformed JSON", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "not json",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "malformed JSON should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "400 body should carry validation_error code");
}

TEST_CASE("Register accepts a surrogate pair escape in the password", "[auth][accounts-post]")
{
    ServerHarness harness;
    RegisterUsernameNotFound(harness.fake);
    RegisterSuccessfulInsert(harness.fake, 42);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice-1\",\"password\":\"hunter2\\ud83d\\ude00\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 201, "a surrogate pair escape in the password should be accepted");
}

TEST_CASE("Register rejects invalid UTF-8 in the body", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"hunter2\xC3\x28\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "invalid UTF-8 in the body should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "400 body should carry validation_error code");
    BAHAMUT_REQUIRE(response->body.find("request body must be a JSON object") != std::string::npos, "invalid UTF-8 should be reported as an invalid body");
    BAHAMUT_REQUIRE(harness.fake.db.calls.empty(), "invalid UTF-8 should not reach any query");
}

TEST_CASE("Register rejects a leading byte order mark", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        std::string("\xEF\xBB\xBF") + "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "a leading byte order mark should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "400 body should carry validation_error code");
    BAHAMUT_REQUIRE(response->body.find("request body must be a JSON object") != std::string::npos, "a byte order mark should be reported as an invalid body");
    BAHAMUT_REQUIRE(harness.fake.db.calls.empty(), "a byte order mark should not reach any query");
}

TEST_CASE("Register rejects a raw NUL after the JSON object", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    using namespace std::string_literals;
    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}\0garbage"s,
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "a raw NUL after the object should return 400");
    BAHAMUT_REQUIRE(response->body.find("request body must be a JSON object") != std::string::npos, "a raw NUL should be reported as an invalid body");
    BAHAMUT_REQUIRE(harness.fake.db.calls.empty(), "a raw NUL should not reach any query");
}

TEST_CASE("Register rejects a missing username", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "missing username should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "missing username should carry validation_error code");
}

TEST_CASE("Register rejects a missing password", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "missing password should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "missing password should carry validation_error code");
}

TEST_CASE("Register rejects forbidden characters in the username", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"user@host\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "bad-char username should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "bad-char username should carry validation_error code");
    BAHAMUT_REQUIRE(harness.fake.db.calls.empty(), "bad-char username should not reach any query");
}

TEST_CASE("Register rejects a short password", "[auth][accounts-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"short\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "short password should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "short password should carry validation_error code");
}

TEST_CASE("Register returns a server error when the account lookup fails", "[auth][accounts-post]")
{
    ServerHarness harness;
    harness.fake.db.onFailure(std::string(bahamut::auth::kSelectAccountByUsernameSql), 2013);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 500, "lookup failure should return 500");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "500 body should carry server_error code");
    BAHAMUT_REQUIRE(response->body.find("account lookup failed") == std::string::npos, "500 body must not leak the internal db status message");
}

TEST_CASE("Register returns 500 for a duplicate key insert with no racing account", "[auth][accounts-post]")
{
    ServerHarness harness;
    RegisterUsernameNotFound(harness.fake);
    harness.fake.db.onFailure(std::string(bahamut::auth::kInsertAccountSql), 1062);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 500, "unknown duplicate-key insert should fall through to 500");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "500 body should carry server_error code");
}

TEST_CASE("Register falls back to 409 when a racing insert hits a duplicate key", "[auth][accounts-post]")
{
    ServerHarness harness;
    harness.fake.db.onSelectOnce(std::string(bahamut::auth::kSelectAccountByUsernameSql), kAccountRowColumns, {});
    RegisterExistingUsername(harness.fake, 7, "alice");
    harness.fake.db.onFailure(std::string(bahamut::auth::kInsertAccountSql), 1062);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 409, "lost registration race should return 409");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"username_taken\"") != std::string::npos, "race 409 body should carry username_taken code");
}

TEST_CASE("Register returns a server error when account creation is disabled", "[auth][accounts-post]")
{
    bahamut::auth::LoginSettings login;
    login.accountCreation = false;
    ServerHarness harness(login);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 500, "ACCOUNT_CREATION=false should return 500");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "disabled body should carry server_error code");
    BAHAMUT_REQUIRE(response->body.find("account creation disabled") != std::string::npos, "disabled body should report the disabled message");
    BAHAMUT_REQUIRE(harness.fake.db.calls.empty(), "disabled handler must not query the database");
}

TEST_CASE("Register returns rate limited above the per-IP limit", "[auth][accounts-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpRegisterHour = 2;
    ServerHarness harness(login);
    RegisterUsernameNotFound(harness.fake);
    RegisterSuccessfulInsert(harness.fake, 1);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client = MakeClient(harness.port);

    auto first = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice-1\",\"password\":\"hunter2hunter\"}",
        "application/json");
    auto second = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice-2\",\"password\":\"hunter2hunter\"}",
        "application/json");
    auto third = client.Post(
        "/api/v1/accounts",
        "{\"username\":\"alice-3\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(first) && static_cast<bool>(second) && static_cast<bool>(third)), "three POSTs should respond");

    BAHAMUT_REQUIRE(first->status == 201, "1st within cap should succeed");
    BAHAMUT_REQUIRE(second->status == 201, "2nd within cap should succeed");
    BAHAMUT_REQUIRE(third->status == 429, "3rd over cap should be rate-limited");
    BAHAMUT_REQUIRE(third->body.find("\"code\":\"rate_limited\"") != std::string::npos, "429 body should carry rate_limited code");
    BAHAMUT_REQUIRE(!third->get_header_value("Retry-After").empty(), "429 must include a Retry-After header");
}

TEST_CASE("Registration rate window ignores wall clock jumps", "[auth][accounts-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpRegisterHour = 1;
    ServerHarness harness(login);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client = MakeClient(harness.port);
    auto            first  = client.Post("/api/v1/accounts", "not json", "application/json");
    harness.clock.SetWallTime(FixedRegistrationTime() + std::chrono::hours(24));
    auto afterForwardJump = client.Post("/api/v1/accounts", "not json", "application/json");
    harness.clock.SetWallTime(FixedRegistrationTime() - std::chrono::hours(24));
    auto afterBackwardJump = client.Post("/api/v1/accounts", "not json", "application/json");
    harness.clock.AdvanceSteady(std::chrono::hours(1) + std::chrono::seconds(1));
    auto afterSteadyWindow = client.Post("/api/v1/accounts", "not json", "application/json");

    BAHAMUT_REQUIRE((first && afterForwardJump && afterBackwardJump && afterSteadyWindow), "all four POSTs should respond");

    BAHAMUT_REQUIRE(first->status == 400, "first malformed request should reach JSON validation");
    BAHAMUT_REQUIRE(afterForwardJump->status == 429, "a forward wall-clock jump must not expire the registration rate window");
    BAHAMUT_REQUIRE(afterBackwardJump->status == 429, "a backward wall-clock jump must not extend or reset the registration rate window");
    BAHAMUT_REQUIRE(afterSteadyWindow->status == 400, "the registration rate window should expire after steady time advances");
}

TEST_CASE("Register returns unavailable when the rate limiter is at capacity", "[auth][accounts-post]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(1, std::chrono::seconds(3600));
    const bahamut::auth::SteadyTimePoint  t0{};
    for (std::size_t i = 0; i < bahamut::auth::FixedWindowRateLimiter::kMaxEntries; ++i)
    {
        const auto result = limiter.CheckAndConsume("flood-" + std::to_string(i), t0);
        if (result.status != bahamut::auth::RateLimitStatus::Allowed)
        {
            BAHAMUT_REQUIRE(false, "registration limiter should admit unique keys until reaching its capacity");
        }
    }

    bahamut::crypto::Argon2Hasher hasher;
    AdvanceableClock              clock{ FixedRegistrationTime() };
    BoundEndpointServer           endpoint;
    bahamut::auth::endpoints::RegisterAccountsPost(
        endpoint.server,
        hasher,
        clock,
        &limiter,
        true);

    BAHAMUT_REQUIRE(endpoint.Start(), "direct endpoint should bind and listen");

    httplib::Client client   = MakeClient(static_cast<std::uint16_t>(endpoint.port));
    auto            response = client.Post("/api/v1/accounts", "not json", "application/json");
    BAHAMUT_REQUIRE(static_cast<bool>(response), "registration POST should respond");

    BAHAMUT_REQUIRE(response->status == 503, "a full registration limiter should return temporary unavailability");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "capacity rejection should keep the generic server error envelope");
    BAHAMUT_REQUIRE(response->get_header_value("Retry-After").empty(), "capacity failure has no misleading retry duration");
    BAHAMUT_REQUIRE(limiter.EntryCount() == bahamut::auth::FixedWindowRateLimiter::kMaxEntries, "registration saturation must not grow the limiter map");
}

TEST_CASE("Create account inserts the account and returns its id", "[auth][accounts-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);
    fake.db.enqueueSelect({ "LAST_INSERT_ID()" }, { Row{ static_cast<std::int64_t>(42) } });

    bahamut::auth::AccountCreateResult result = bahamut::auth::CreateAccount("alice", "$argon2id$...");

    BAHAMUT_REQUIRE(result.Succeeded(), "create should succeed");
    BAHAMUT_REQUIRE(result.accountId == 42, "create should return new account id");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 2, "create should run the insert then the id select");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::auth::kInsertAccountSql, "create should use insert sql");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.size() == 2, "create should bind username and password hash");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == bahamut::auth::kSelectLastInsertIdSql, "create should fetch LAST_INSERT_ID()");
}

TEST_CASE("Create account reports an insert failure", "[auth][accounts-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::auth::AccountCreateResult result = bahamut::auth::CreateAccount("alice", "$argon2id$...");

    BAHAMUT_REQUIRE(!result.Succeeded(), "create should not succeed on insert failure");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountQueryError::QueryFailed, "create should report query failed");
    BAHAMUT_REQUIRE(result.accountId == bahamut::auth::kInvalidAccountId, "create should return invalid id on failure");
}

} // namespace
