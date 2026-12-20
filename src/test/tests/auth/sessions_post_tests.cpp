#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <httplib.h>

#include "auth/account_session.h"
#include "auth/auth_engine.h"
#include "auth/auth_login_settings.h"
#include "auth/clock.h"
#include "auth/endpoints/sessions_post.h"
#include "auth/lockout_tracker.h"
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

constexpr std::string_view kKnownPassword = "hunter2hunter";
constexpr std::string_view kFixedSessionId =
    "abcdef0123456789abcdef0123456789abcdef0123456789abcdef01";

class FixedSessionIdGenerator final : public bahamut::auth::ISessionIdGenerator
{
public:
    explicit FixedSessionIdGenerator(std::string value)
    : value_(std::move(value))
    {
    }

    std::string Generate() override
    {
        return value_;
    }

private:
    std::string value_;
};

class FrozenClock final : public bahamut::auth::IClock
{
public:
    explicit FrozenClock(bahamut::auth::TimePoint timePoint)
    : timePoint_(timePoint)
    {
    }

    bahamut::auth::TimePoint Now() override
    {
        return timePoint_;
    }

    bahamut::auth::SteadyTimePoint SteadyNow() override
    {
        return bahamut::auth::SteadyTimePoint{};
    }

private:
    bahamut::auth::TimePoint timePoint_;
};

class AdvanceableClock final : public bahamut::auth::IClock
{
public:
    explicit AdvanceableClock(bahamut::auth::TimePoint start)
    : wallNow_(start)
    {
    }

    bahamut::auth::TimePoint Now() override
    {
        return wallNow_;
    }

    bahamut::auth::SteadyTimePoint SteadyNow() override
    {
        return steadyNow_;
    }

    void SetWallTime(bahamut::auth::TimePoint now)
    {
        wallNow_ = now;
    }

    void AdvanceSteady(std::chrono::seconds delta)
    {
        steadyNow_ += delta;
    }

private:
    bahamut::auth::TimePoint       wallNow_;
    bahamut::auth::SteadyTimePoint steadyNow_{};
};

bahamut::auth::TimePoint FixedLoginTime()
{
    using namespace std::chrono;
    constexpr std::int64_t kEpochSeconds = 1779046524LL;
    return system_clock::time_point(seconds(kEpochSeconds));
}

std::string HashKnownPassword()
{
    bahamut::crypto::Argon2Hasher     hasher;
    bahamut::crypto::Argon2HashResult result = hasher.HashPassword(kKnownPassword);
    return result.phc;
}

std::vector<std::string> kAccountRowColumns{ "id", "username", "password_hash", "status", "privilege" };

void RegisterUsernameNotFound(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(std::string(bahamut::auth::kSelectAccountByUsernameSql), kAccountRowColumns, {});
}

void RegisterAccount(
    ScopedKeyedFakeDatabase& fake,
    std::uint32_t            accountId,
    const std::string&       username,
    const std::string&       passwordHash,
    std::uint8_t             status = bahamut::auth::kActiveAccountStatus)
{
    fake.db.onSelect(
        std::string(bahamut::auth::kSelectAccountByUsernameSql),
        kAccountRowColumns,
        { Row{ static_cast<std::int64_t>(accountId), username, passwordHash, static_cast<std::int64_t>(status), static_cast<std::int64_t>(1) } });
}

void RegisterNotBanned(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(std::string(bahamut::auth::kSelectIsBannedSql), { "1" }, {});
}

void RegisterBanned(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(std::string(bahamut::auth::kSelectIsBannedSql), { "1" }, { Row{ static_cast<std::int64_t>(1) } });
}

bool HasCallTo(const ScopedKeyedFakeDatabase& fake, std::string_view query)
{
    return std::any_of(
        fake.db.calls.begin(),
        fake.db.calls.end(),
        [&](const auto& call)
        {
            return call.query == query;
        });
}

std::size_t CountCallsTo(const ScopedKeyedFakeDatabase& fake, std::string_view query)
{
    return static_cast<std::size_t>(std::count_if(
        fake.db.calls.begin(),
        fake.db.calls.end(),
        [&](const auto& call)
        {
            return call.query == query;
        }));
}

std::size_t FindCallIndex(const ScopedKeyedFakeDatabase& fake, std::string_view query)
{
    const auto it = std::find_if(
        fake.db.calls.begin(),
        fake.db.calls.end(),
        [&](const auto& call)
        {
            return call.query == query;
        });
    return static_cast<std::size_t>(std::distance(fake.db.calls.begin(), it));
}

struct ServerHarness
{
    ScopedKeyedFakeDatabase       fake;
    FixedSessionIdGenerator       sessionIdGenerator{ std::string(kFixedSessionId) };
    bahamut::crypto::Argon2Hasher hasher;
    FrozenClock                   clock{ FixedLoginTime() };
    bahamut::auth::LoginSettings  login;
    bahamut::auth::AuthEngine     engine;
    std::uint16_t                 port = 0;

    ServerHarness()
    : ServerHarness(bahamut::auth::LoginSettings{ .logUserIp = true })
    {
    }

    explicit ServerHarness(bahamut::auth::LoginSettings loginSettings)
    : login(std::move(loginSettings))
    , engine([this]
             {
                 bahamut::auth::AuthConfig config;
                 config.bindHost           = "127.0.0.1";
                 config.bindPort           = 0;
                 config.sessionIdGenerator = &sessionIdGenerator;
                 config.hasher             = &hasher;
                 config.clock              = &clock;
                 config.login              = login;
                 return config;
             }())
    {
        fake.db.onUpdate(std::string(bahamut::auth::kInsertAccountSessionSql), 1);
        fake.db.onUpdate(std::string(bahamut::auth::kInsertAccountIpRecordSql), 1);
        RegisterNotBanned(fake);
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

struct AdvanceableHarness
{
    ScopedKeyedFakeDatabase       fake;
    FixedSessionIdGenerator       sessionIdGenerator{ std::string(kFixedSessionId) };
    bahamut::crypto::Argon2Hasher hasher;
    AdvanceableClock              clock{ FixedLoginTime() };
    bahamut::auth::LoginSettings  login;
    bahamut::auth::AuthEngine     engine;
    std::uint16_t                 port = 0;

    explicit AdvanceableHarness(bahamut::auth::LoginSettings loginSettings)
    : login(std::move(loginSettings))
    , engine([this]
             {
                 bahamut::auth::AuthConfig config;
                 config.bindHost           = "127.0.0.1";
                 config.bindPort           = 0;
                 config.sessionIdGenerator = &sessionIdGenerator;
                 config.hasher             = &hasher;
                 config.clock              = &clock;
                 config.login              = login;
                 return config;
             }())
    {
        fake.db.onUpdate(std::string(bahamut::auth::kInsertAccountSessionSql), 1);
        fake.db.onUpdate(std::string(bahamut::auth::kInsertAccountIpRecordSql), 1);
        RegisterNotBanned(fake);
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

    ~AdvanceableHarness()
    {
        engine.Stop();
    }
};

httplib::Client MakeClient(std::uint16_t port)
{
    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(5);
    client.set_read_timeout(10);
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

bool SeedAliceAccount(ServerHarness& harness)
{
    const std::string hashed = HashKnownPassword();
    if (hashed.empty())
    {
        std::cerr << "could not hash the test password" << '\n';
        return false;
    }
    RegisterAccount(harness.fake, 1, "alice", hashed);
    return true;
}

TEST_CASE("Login returns the contract response for valid credentials", "[auth][sessions-post]")
{
    ServerHarness harness;
    REQUIRE(SeedAliceAccount(harness));
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST /api/v1/sessions should respond");

    const std::string formatted = bahamut::auth::FormatRfc3339Utc(
        FixedLoginTime() + bahamut::auth::kAccountSessionDefaultTtl);
    const std::string expectedExpiresLiteral =
        std::string("\"expires_at\":\"") + formatted + "\"";

    BAHAMUT_REQUIRE(response->status == 200, "happy path should return 200");
    BAHAMUT_REQUIRE(response->body.find(std::string("\"session_id\":\"") + std::string(kFixedSessionId) + "\"") != std::string::npos, "response should include the generated session id verbatim");
    BAHAMUT_REQUIRE(response->body.find("\"username\":\"alice\"") != std::string::npos, "response should echo the submitted username");
    BAHAMUT_REQUIRE(response->body.find(expectedExpiresLiteral) != std::string::npos, "expires_at should match clock.Now() + kAccountSessionDefaultTtl, RFC 3339 Z");

    const auto sessionCallIt = std::find_if(
        harness.fake.db.calls.begin(),
        harness.fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kInsertAccountSessionSql;
        });
    BAHAMUT_REQUIRE(sessionCallIt != harness.fake.db.calls.end(), "happy path should insert exactly one session row");

    BAHAMUT_REQUIRE(std::get<std::uint32_t>(sessionCallIt->params.at(1)) == 1, "session should be created for the looked-up account id");
    BAHAMUT_REQUIRE(std::get<std::uint32_t>(sessionCallIt->params.at(2)) == static_cast<std::uint32_t>(bahamut::auth::kAccountSessionDefaultTtl.count()), "session should use kAccountSessionDefaultTtl");
}

TEST_CASE("Login returns invalid credentials for a wrong password", "[auth][sessions-post]")
{
    ServerHarness harness;
    REQUIRE(SeedAliceAccount(harness));
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"wrong-passphrase\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 401, "wrong password should return 401");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"invalid_credentials\"") != std::string::npos, "401 body should carry invalid_credentials code");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountSessionSql), "wrong password should NOT create a session row");
}

TEST_CASE("Login for an unknown username mirrors the wrong password envelope", "[auth][sessions-post]")
{
    const std::string wrongPasswordBody = [&]() -> std::string
    {
        ServerHarness harness;
        if (!SeedAliceAccount(harness))
        {
            return {};
        }
        if (!harness.Start())
        {
            return {};
        }
        httplib::Client client   = MakeClient(harness.port);
        auto            response = client.Post(
            "/api/v1/sessions",
            "{\"username\":\"alice\",\"password\":\"wrong-passphrase\"}",
            "application/json");
        if (!response)
        {
            return {};
        }
        return response->body;
    }();

    const std::string unknownUsernameBody = [&]() -> std::string
    {
        ServerHarness harness;
        RegisterUsernameNotFound(harness.fake);
        if (!harness.Start())
        {
            return {};
        }
        httplib::Client client   = MakeClient(harness.port);
        auto            response = client.Post(
            "/api/v1/sessions",
            "{\"username\":\"nobody\",\"password\":\"wrong-passphrase\"}",
            "application/json");
        if (!response)
        {
            return {};
        }
        return response->body;
    }();

    BAHAMUT_REQUIRE(!wrongPasswordBody.empty(), "wrong-password run should have produced a body");
    BAHAMUT_REQUIRE(!unknownUsernameBody.empty(), "unknown-username run should have produced a body");
    BAHAMUT_REQUIRE(unknownUsernameBody == wrongPasswordBody, "unknown-username envelope must be byte-identical to wrong-password envelope");
}

TEST_CASE("Login returns invalid credentials for a banned account", "[auth][sessions-post]")
{
    ServerHarness harness;
    REQUIRE(SeedAliceAccount(harness));
    RegisterBanned(harness.fake);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 401, "banned account should return 401");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"invalid_credentials\"") != std::string::npos, "banned account should carry invalid_credentials code (not a distinct code)");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountSessionSql), "banned account should NOT create a session row");
    BAHAMUT_REQUIRE(HasCallTo(harness.fake, bahamut::auth::kSelectIsBannedSql), "banned-account path should consult the ban check after credentials verify");
}

TEST_CASE("Login returns invalid credentials for a suspended account", "[auth][sessions-post]")
{
    ServerHarness     harness;
    const std::string hashed = HashKnownPassword();
    if (hashed.empty())
    {
        std::cerr << "could not hash the test password" << '\n';
        REQUIRE(false);
    }
    RegisterAccount(harness.fake, 1, "alice", hashed, 2);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 401, "suspended account should return 401");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"invalid_credentials\"") != std::string::npos, "suspended account should carry invalid_credentials code (not a distinct code)");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountSessionSql), "suspended account should NOT create a session row despite a correct password");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kSelectIsBannedSql), "non-active status should reject before the ban query runs");
}

TEST_CASE("Login rejects malformed JSON", "[auth][sessions-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "not json",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "malformed JSON should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "400 body should carry validation_error code");
}

TEST_CASE("Login rejects a missing password", "[auth][sessions-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "missing password should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "missing password should carry validation_error code");
}

TEST_CASE("Sessions rate limit applies before JSON parsing and any lookup", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpLoginMinute = 1;
    ServerHarness harness(login);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client = MakeClient(harness.port);
    auto            first  = client.Post("/api/v1/sessions", "not json", "application/json");
    auto            second = client.Post("/api/v1/sessions", "not json", "application/json");

    BAHAMUT_REQUIRE((first && second), "both POSTs should respond");

    BAHAMUT_REQUIRE(first->status == 400, "first malformed request should return 400");
    BAHAMUT_REQUIRE(second->status == 429, "second request should be rate-limited before JSON parsing");
    BAHAMUT_REQUIRE(second->body.find("\"code\":\"rate_limited\"") != std::string::npos, "rate-limited body should carry rate_limited code");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) == 0, "rate limiting and validation should perform zero account lookups");
}

TEST_CASE("Login rate window ignores wall clock jumps", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpLoginMinute = 1;
    AdvanceableHarness harness(std::move(login));

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client = MakeClient(harness.port);
    auto            first  = client.Post("/api/v1/sessions", "not json", "application/json");
    harness.clock.SetWallTime(FixedLoginTime() + std::chrono::hours(24));
    auto afterForwardJump = client.Post("/api/v1/sessions", "not json", "application/json");
    harness.clock.SetWallTime(FixedLoginTime() - std::chrono::hours(24));
    auto afterBackwardJump = client.Post("/api/v1/sessions", "not json", "application/json");
    harness.clock.AdvanceSteady(std::chrono::seconds(61));
    auto afterSteadyWindow = client.Post("/api/v1/sessions", "not json", "application/json");

    BAHAMUT_REQUIRE((first && afterForwardJump && afterBackwardJump && afterSteadyWindow), "all four POSTs should respond");

    BAHAMUT_REQUIRE(first->status == 400, "first malformed request should reach JSON validation");
    BAHAMUT_REQUIRE(afterForwardJump->status == 429, "a forward wall-clock jump must not expire the login rate window");
    BAHAMUT_REQUIRE(afterBackwardJump->status == 429, "a backward wall-clock jump must not extend or reset the login rate window");
    BAHAMUT_REQUIRE(afterSteadyWindow->status == 400, "the login rate window should expire after steady time advances");
}

TEST_CASE("Login returns unavailable when the rate limiter is at capacity", "[auth][sessions-post]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(1, std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint  t0{};
    for (std::size_t i = 0; i < bahamut::auth::FixedWindowRateLimiter::kMaxEntries; ++i)
    {
        const auto result = limiter.CheckAndConsume("flood-" + std::to_string(i), t0);
        if (result.status != bahamut::auth::RateLimitStatus::Allowed)
        {
            BAHAMUT_REQUIRE(false, "limiter should admit unique keys until reaching its capacity");
        }
    }

    FixedSessionIdGenerator       sessionIdGenerator{ std::string(kFixedSessionId) };
    bahamut::crypto::Argon2Hasher hasher;
    FrozenClock                   clock{ FixedLoginTime() };
    BoundEndpointServer           endpoint;
    bahamut::auth::endpoints::RegisterSessionsPost(
        endpoint.server,
        sessionIdGenerator,
        hasher,
        clock,
        &limiter,
        nullptr,
        false);

    BAHAMUT_REQUIRE(endpoint.Start(), "direct endpoint should bind and listen");

    httplib::Client client   = MakeClient(static_cast<std::uint16_t>(endpoint.port));
    auto            response = client.Post("/api/v1/sessions", "not json", "application/json");
    BAHAMUT_REQUIRE(static_cast<bool>(response), "login POST should respond");

    BAHAMUT_REQUIRE(response->status == 503, "a full limiter should return temporary unavailability instead of bypassing admission");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "capacity rejection should keep the generic server error envelope");
    BAHAMUT_REQUIRE(response->get_header_value("Retry-After").empty(), "capacity failure has no misleading retry duration");
    BAHAMUT_REQUIRE(limiter.EntryCount() == bahamut::auth::FixedWindowRateLimiter::kMaxEntries, "request saturation must not grow the limiter map");
}

TEST_CASE("Login requires lockout admission before credential verification", "[auth][sessions-post]")
{
    ScopedKeyedFakeDatabase       fake;
    bahamut::auth::LockoutTracker tracker(
        1,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0{};
    for (std::size_t i = 0; i < bahamut::auth::LockoutTracker::kMaxEntries; ++i)
    {
        if (!tracker.RecordFailure("flood-" + std::to_string(i), t0))
        {
            BAHAMUT_REQUIRE(false, "lockout tracker should admit unique identities until reaching its capacity");
        }
    }

    const std::string hashed = HashKnownPassword();
    BAHAMUT_REQUIRE(!hashed.empty(), "known password should hash for the production login route");
    RegisterAccount(fake, 1, "alice", hashed);
    RegisterNotBanned(fake);

    FixedSessionIdGenerator       sessionIdGenerator{ std::string(kFixedSessionId) };
    bahamut::crypto::Argon2Hasher hasher;
    FrozenClock                   clock{ FixedLoginTime() };
    BoundEndpointServer           endpoint;
    bahamut::auth::endpoints::RegisterSessionsPost(
        endpoint.server,
        sessionIdGenerator,
        hasher,
        clock,
        nullptr,
        &tracker,
        false);

    BAHAMUT_REQUIRE(endpoint.Start(), "direct endpoint should bind and listen");

    httplib::Client client = MakeClient(static_cast<std::uint16_t>(endpoint.port));
    auto            wrong  = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"wrong\"}",
        "application/json");
    auto correct = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE((wrong && correct), "wrong and correct credential attempts should respond");

    BAHAMUT_REQUIRE(wrong->status == 503, "a new username must fail closed when no lockout slot can be reserved");
    BAHAMUT_REQUIRE(correct->status == 503, "a correct password must not bypass a full lockout tracker");
    BAHAMUT_REQUIRE(tracker.EntryCount() == bahamut::auth::LockoutTracker::kMaxEntries, "denied login attempts must not exceed the lockout entry cap");
    BAHAMUT_REQUIRE(!HasCallTo(fake, bahamut::auth::kSelectIsBannedSql), "capacity rejection must happen before ban checks");
    BAHAMUT_REQUIRE(!HasCallTo(fake, bahamut::auth::kInsertAccountSessionSql), "capacity rejection must not create an authentication session");
}

TEST_CASE("Login validation runs before the account lookup", "[auth][sessions-post]")
{
    ServerHarness harness;
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "missing password should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "missing password should carry validation_error code");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) == 0, "validation failure should perform zero account lookups");
}

TEST_CASE("Login returns a server error when the account lookup fails", "[auth][sessions-post]")
{
    ServerHarness harness;
    harness.fake.db.onFailure(std::string(bahamut::auth::kSelectAccountByUsernameSql), 2013);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 500, "lookup failure should return 500");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "500 body should carry server_error code");
    BAHAMUT_REQUIRE(response->body.find("account lookup failed") == std::string::npos, "500 body must not leak the internal db status message");
}

TEST_CASE("Login returns a server error when the session create fails", "[auth][sessions-post]")
{
    ServerHarness harness;
    REQUIRE(SeedAliceAccount(harness));
    harness.fake.db.onFailure(std::string(bahamut::auth::kInsertAccountSessionSql), 0);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE(static_cast<bool>(response), "POST should respond");

    BAHAMUT_REQUIRE(response->status == 500, "session create failure should return 500");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "500 body should carry server_error code");
    BAHAMUT_REQUIRE(response->body.find("session insert failed") == std::string::npos, "500 body must not leak DB-side error text");
}

TEST_CASE("Sessions returns 429 above the per-IP limit", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpLoginMinute         = 2;
    login.perUsernameFailThreshold = 100;
    ServerHarness     harness(login);
    const std::string hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client = MakeClient(harness.port);
    auto            first  = client.Post("/api/v1/sessions",
                                         "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                         "application/json");
    auto            second = client.Post("/api/v1/sessions",
                                         "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                         "application/json");
    auto            third  = client.Post("/api/v1/sessions",
                                         "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                         "application/json");

    BAHAMUT_REQUIRE((first && second && third), "all three POSTs should respond");

    BAHAMUT_REQUIRE(first->status == 200, "1st within cap should succeed");
    BAHAMUT_REQUIRE(second->status == 200, "2nd within cap should succeed");
    BAHAMUT_REQUIRE(third->status == 429, "3rd over cap should be rate-limited");
    BAHAMUT_REQUIRE(third->body.find("\"code\":\"rate_limited\"") != std::string::npos, "429 body should carry rate_limited code");
    BAHAMUT_REQUIRE(!third->get_header_value("Retry-After").empty(), "429 must include Retry-After header");
}

TEST_CASE("Sessions locks out an account after the failed login threshold", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpLoginMinute         = 100;
    login.perUsernameFailThreshold = 2;
    ServerHarness     harness(login);
    const std::string hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client       = MakeClient(harness.port);
    auto            firstFail    = client.Post("/api/v1/sessions",
                                               "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                               "application/json");
    auto            secondFail   = client.Post("/api/v1/sessions",
                                               "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                               "application/json");
    auto            thirdAttempt = client.Post("/api/v1/sessions",
                                               "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                               "application/json");

    BAHAMUT_REQUIRE((firstFail && secondFail && thirdAttempt), "all three POSTs should respond");

    BAHAMUT_REQUIRE(firstFail->status == 401, "1st failed should return 401");
    BAHAMUT_REQUIRE(secondFail->status == 401, "2nd failed (at threshold) should return 401");
    BAHAMUT_REQUIRE(thirdAttempt->status == 429, "3rd attempt should be blocked by lockout (even with correct password)");
    BAHAMUT_REQUIRE(thirdAttempt->body.find("\"code\":\"rate_limited\"") != std::string::npos, "lockout 429 should carry rate_limited code");
    BAHAMUT_REQUIRE(!thirdAttempt->get_header_value("Retry-After").empty(), "lockout 429 must include Retry-After header");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountSessionSql), "locked-out attempt must not create a session even with correct password");
}

TEST_CASE("Sessions successful login clears the failed counter", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpLoginMinute         = 100;
    login.perUsernameFailThreshold = 2;
    ServerHarness     harness(login);
    const std::string hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client       = MakeClient(harness.port);
    auto            wrong1       = client.Post("/api/v1/sessions",
                                               "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                               "application/json");
    auto            correct      = client.Post("/api/v1/sessions",
                                               "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                               "application/json");
    auto            wrong2       = client.Post("/api/v1/sessions",
                                               "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                               "application/json");
    auto            correctAgain = client.Post("/api/v1/sessions",
                                               "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                               "application/json");

    BAHAMUT_REQUIRE((wrong1 && correct && wrong2 && correctAgain), "all four POSTs should respond");

    BAHAMUT_REQUIRE(wrong1->status == 401, "1st failed should return 401");
    BAHAMUT_REQUIRE(correct->status == 200, "successful login should clear the counter");
    BAHAMUT_REQUIRE(wrong2->status == 401, "post-clear failure should return 401");
    BAHAMUT_REQUIRE(correctAgain->status == 200, "another correct attempt should still succeed (counter cleared once already)");
}

TEST_CASE("Sessions lockout expires after the window despite wall clock jumps", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.perIpLoginMinute         = 100;
    login.perUsernameFailThreshold = 2;
    login.lockoutWindowMin         = 1;
    AdvanceableHarness harness(std::move(login));
    const std::string  hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client        = MakeClient(harness.port);
    auto            wrong1        = client.Post("/api/v1/sessions",
                                                "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                                "application/json");
    auto            wrong2        = client.Post("/api/v1/sessions",
                                                "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                                "application/json");
    auto            duringLockout = client.Post("/api/v1/sessions",
                                                "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                                "application/json");

    harness.clock.SetWallTime(FixedLoginTime() + std::chrono::hours(24));
    auto afterForwardWallJump = client.Post("/api/v1/sessions",
                                            "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                            "application/json");
    harness.clock.SetWallTime(FixedLoginTime() - std::chrono::hours(24));
    auto afterBackwardWallJump = client.Post("/api/v1/sessions",
                                             "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                             "application/json");

    harness.clock.AdvanceSteady(std::chrono::seconds(70));

    auto afterLockout = client.Post("/api/v1/sessions",
                                    "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                    "application/json");

    BAHAMUT_REQUIRE((wrong1 && wrong2 && duringLockout && afterForwardWallJump && afterBackwardWallJump && afterLockout), "all six POSTs should respond");

    BAHAMUT_REQUIRE(wrong1->status == 401, "1st failed -> 401");
    BAHAMUT_REQUIRE(wrong2->status == 401, "2nd failed at threshold -> 401");
    BAHAMUT_REQUIRE(duringLockout->status == 429, "during lockout -> 429");
    BAHAMUT_REQUIRE(afterForwardWallJump->status == 429, "a forward wall-clock jump must not expire the account lockout");
    BAHAMUT_REQUIRE(afterBackwardWallJump->status == 429, "a backward wall-clock jump must not extend or reset the account lockout");
    BAHAMUT_REQUIRE(afterLockout->status == 200, "after steady lockout time expires, correct credentials should succeed");
}

TEST_CASE("Login audit records a success outcome for a successful login", "[auth][sessions-post]")
{
    ServerHarness     harness;
    const std::string hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post("/api/v1/sessions",
                                           "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                           "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(response) && response->status == 200), "happy path should return 200");

    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql) == 1, "success path should record exactly one audit row");

    const auto auditCallIt = std::find_if(
        harness.fake.db.calls.begin(),
        harness.fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kInsertAccountIpRecordSql;
        });

    BAHAMUT_REQUIRE(std::get<std::string>(auditCallIt->params.at(2)) == "success", "audit outcome should be Success");
    BAHAMUT_REQUIRE(std::get<std::uint32_t>(auditCallIt->params.at(0)) == 1, "audit row should attribute the real account id");
    BAHAMUT_REQUIRE(std::get<std::string>(auditCallIt->params.at(1)) == "127.0.0.1", "audit row should capture the loopback IP from cpp-httplib");
}

TEST_CASE("Login audit records a fail outcome with the account id for a wrong password", "[auth][sessions-post]")
{
    ServerHarness     harness;
    const std::string hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post("/api/v1/sessions",
                                           "{\"username\":\"alice\",\"password\":\"wrong-passphrase\"}",
                                           "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(response) && response->status == 401), "wrong password should return 401");

    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql) == 1, "wrong-password path should record one audit row");

    const auto auditCallIt = std::find_if(
        harness.fake.db.calls.begin(),
        harness.fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kInsertAccountIpRecordSql;
        });

    BAHAMUT_REQUIRE(std::get<std::string>(auditCallIt->params.at(2)) == "fail", "audit outcome should be Fail");
    BAHAMUT_REQUIRE(std::get<std::uint32_t>(auditCallIt->params.at(0)) == 1, "wrong-password row should attribute the real account id");
}

TEST_CASE("Login audit records a fail outcome with the sentinel account id for an unknown username", "[auth][sessions-post]")
{
    ServerHarness harness;
    RegisterUsernameNotFound(harness.fake);
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post("/api/v1/sessions",
                                           "{\"username\":\"ghost\",\"password\":\"hunter2hunter\"}",
                                           "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(response) && response->status == 401), "unknown username should return 401");

    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql) == 1, "unknown-username path should record one audit row");

    const auto auditCallIt = std::find_if(
        harness.fake.db.calls.begin(),
        harness.fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kInsertAccountIpRecordSql;
        });

    BAHAMUT_REQUIRE(std::get<std::string>(auditCallIt->params.at(2)) == "fail", "audit outcome should be Fail");
    BAHAMUT_REQUIRE(std::get<std::uint32_t>(auditCallIt->params.at(0)) == bahamut::auth::kUnknownUsernameSentinelAccountId, "unknown-username row should bind the account_id=0 sentinel");
}

TEST_CASE("Login for an unknown username stops before the ban check and session create", "[auth][sessions-post]")
{
    ServerHarness harness;
    RegisterUsernameNotFound(harness.fake);
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"ghost\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(response) && response->status == 401), "unknown username should return 401");

    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kSelectIsBannedSql), "unknown username should stop before the ban query");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountSessionSql), "unknown username should stop before session creation");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql) == 1, "unknown username should retain one failure audit row");

    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) == 1, "unknown username should follow exactly one account lookup");

    const auto auditCallIt = std::find_if(
        harness.fake.db.calls.begin(),
        harness.fake.db.calls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::auth::kInsertAccountIpRecordSql;
        });

    BAHAMUT_REQUIRE(std::get<std::uint32_t>(auditCallIt->params.at(0)) == bahamut::auth::kUnknownUsernameSentinelAccountId, "unknown-username audit should bind the account_id=0 sentinel");
    BAHAMUT_REQUIRE(std::get<std::string>(auditCallIt->params.at(2)) == "fail", "unknown-username audit should retain the Fail outcome");
}

TEST_CASE("Login for a wrong password stops before the ban check", "[auth][sessions-post]")
{
    ServerHarness harness;
    REQUIRE(SeedAliceAccount(harness));
    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"wrong-passphrase\"}",
        "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(response) && response->status == 401), "wrong password should return 401");

    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kSelectIsBannedSql), "wrong password should reject before the ban query");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) == 1, "wrong password should follow exactly one account lookup");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountSessionSql), "wrong password should reject before session creation");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql) == 1, "wrong password should retain one failure audit row");
}

TEST_CASE("Login stops before session create and audit when the ban query fails", "[auth][sessions-post]")
{
    ServerHarness harness;
    REQUIRE(SeedAliceAccount(harness));
    harness.fake.db.onFailure(std::string(bahamut::auth::kSelectIsBannedSql), 2013);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(response) && response->status == 500), "ban query failure should return 500");

    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "ban query failure should carry server_error code");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) == 1, "ban query failure should follow exactly one account lookup");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectIsBannedSql) == 1, "ban query failure should attempt exactly one ban query");
    BAHAMUT_REQUIRE(FindCallIndex(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) < FindCallIndex(harness.fake, bahamut::auth::kSelectIsBannedSql), "account lookup should precede the failing ban query");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountSessionSql), "ban query failure should stop before session creation");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql), "ban query failure should stop before audit");
}

TEST_CASE("Login stops before the success audit when the session create fails", "[auth][sessions-post]")
{
    ServerHarness harness;
    REQUIRE(SeedAliceAccount(harness));
    harness.fake.db.onFailure(std::string(bahamut::auth::kInsertAccountSessionSql), 0);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client   = MakeClient(harness.port);
    auto            response = client.Post(
        "/api/v1/sessions",
        "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
        "application/json");

    BAHAMUT_REQUIRE((static_cast<bool>(response) && response->status == 500), "session create failure should return 500");

    BAHAMUT_REQUIRE(response->body.find("\"code\":\"server_error\"") != std::string::npos, "session create failure should carry server_error code");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) == 1, "session create failure should follow exactly one account lookup");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kSelectIsBannedSql) == 1, "session create failure should follow exactly one ban query");
    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kInsertAccountSessionSql) == 1, "session create failure should attempt one session insert");
    BAHAMUT_REQUIRE(FindCallIndex(harness.fake, bahamut::auth::kSelectAccountByUsernameSql) < FindCallIndex(harness.fake, bahamut::auth::kSelectIsBannedSql), "account lookup should precede the ban query");
    BAHAMUT_REQUIRE(FindCallIndex(harness.fake, bahamut::auth::kSelectIsBannedSql) < FindCallIndex(harness.fake, bahamut::auth::kInsertAccountSessionSql), "ban query should precede session creation");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql), "session create failure should stop before success audit");
}

TEST_CASE("Login audit records a lockout outcome for a locked out attempt", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.logUserIp                = true;
    login.perIpLoginMinute         = 100;
    login.perUsernameFailThreshold = 1;
    ServerHarness     harness(login);
    const std::string hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client = MakeClient(harness.port);
    auto            first  = client.Post("/api/v1/sessions",
                                         "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                         "application/json");
    auto            second = client.Post("/api/v1/sessions",
                                         "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                         "application/json");

    BAHAMUT_REQUIRE((first && second && first->status == 401 && second->status == 429), "1st -> 401, 2nd -> 429 lockout");

    BAHAMUT_REQUIRE(CountCallsTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql) == 2, "two audit rows expected (Fail then Lockout)");

    std::vector<const bahamut::db::testing::KeyedFakeDatabase::RecordedCall*> auditCalls;
    for (const auto& call : harness.fake.db.calls)
    {
        if (call.query == bahamut::auth::kInsertAccountIpRecordSql)
        {
            auditCalls.push_back(&call);
        }
    }

    BAHAMUT_REQUIRE(std::get<std::string>(auditCalls.at(0)->params.at(2)) == "fail", "first audit row should be Fail");
    BAHAMUT_REQUIRE(std::get<std::string>(auditCalls.at(1)->params.at(2)) == "lockout", "second audit row should be Lockout");
    BAHAMUT_REQUIRE(std::get<std::uint32_t>(auditCalls.at(1)->params.at(0)) == 1, "lockout row should still attribute the real account id when the username is known");
}

TEST_CASE("Login audit records nothing when the log-user-IP setting is false", "[auth][sessions-post]")
{
    bahamut::auth::LoginSettings login;
    login.logUserIp                = false;
    login.perUsernameFailThreshold = 1;
    ServerHarness     harness(login);
    const std::string hashed = HashKnownPassword();
    REQUIRE(!hashed.empty());
    RegisterAccount(harness.fake, 1, "alice", hashed);

    BAHAMUT_REQUIRE(harness.Start(), "harness should bind and listen");

    httplib::Client client     = MakeClient(harness.port);
    auto            okResp     = client.Post("/api/v1/sessions",
                                             "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                             "application/json");
    auto            wrongResp  = client.Post("/api/v1/sessions",
                                             "{\"username\":\"alice\",\"password\":\"wrong\"}",
                                             "application/json");
    auto            ghostResp  = client.Post("/api/v1/sessions",
                                             "{\"username\":\"ghost\",\"password\":\"whatever\"}",
                                             "application/json");
    auto            lockedResp = client.Post("/api/v1/sessions",
                                             "{\"username\":\"alice\",\"password\":\"hunter2hunter\"}",
                                             "application/json");

    BAHAMUT_REQUIRE((okResp && wrongResp && ghostResp && lockedResp), "all four POSTs should respond");

    BAHAMUT_REQUIRE(okResp->status == 200, "1st: success");
    BAHAMUT_REQUIRE(wrongResp->status == 401, "2nd: wrong password 401");
    BAHAMUT_REQUIRE(ghostResp->status == 401, "3rd: unknown username 401");
    BAHAMUT_REQUIRE(lockedResp->status == 429, "4th: alice now locked, 429");
    BAHAMUT_REQUIRE(!HasCallTo(harness.fake, bahamut::auth::kInsertAccountIpRecordSql), "LOG_USER_IP=false should suppress audit writes across every outcome path");
}

TEST_CASE("Audit outcome wire strings match the schema enum", "[auth][sessions-post]")
{
    BAHAMUT_REQUIRE(bahamut::auth::AuditOutcomeToWire(bahamut::auth::AuditOutcome::Success) == "success", "Success should map to 'success'");
    BAHAMUT_REQUIRE(bahamut::auth::AuditOutcomeToWire(bahamut::auth::AuditOutcome::Fail) == "fail", "Fail should map to 'fail'");
    BAHAMUT_REQUIRE(bahamut::auth::AuditOutcomeToWire(bahamut::auth::AuditOutcome::Lockout) == "lockout", "Lockout should map to 'lockout'");
}

TEST_CASE("Log login attempt uses the insert-ignore SQL", "[auth][sessions-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::db::DbStatus status = bahamut::auth::LogLoginAttempt(
        42,
        "127.0.0.1",
        bahamut::auth::AuditOutcome::Success);

    BAHAMUT_REQUIRE(status.Succeeded(), "LogLoginAttempt should report success on healthy database");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "one INSERT should run");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::auth::kInsertAccountIpRecordSql, "LogLoginAttempt should use the INSERT IGNORE SQL");
    BAHAMUT_REQUIRE(fake.db.calls[0].query.find("INSERT IGNORE") != std::string::npos, "SQL should be INSERT IGNORE so PK collisions do not error the audit path");
}

TEST_CASE("Log login attempt binds the account id and IP and outcome", "[auth][sessions-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    (void)bahamut::auth::LogLoginAttempt(42, "10.0.0.7", bahamut::auth::AuditOutcome::Fail);

    if (fake.db.calls.size() != 1)
    {
        BAHAMUT_REQUIRE(false, "expected one execution");
    }
    const auto& params = fake.db.calls[0].params;
    BAHAMUT_REQUIRE(params.size() == 3, "LogLoginAttempt should bind three parameters");
    BAHAMUT_REQUIRE(std::holds_alternative<std::uint32_t>(params[0]), "first bind should be the account id as uint32_t");
    BAHAMUT_REQUIRE(std::get<std::uint32_t>(params[0]) == 42, "first bind should carry the account id value");
    BAHAMUT_REQUIRE(std::holds_alternative<std::string>(params[1]), "second bind should be the client IP as string");
    BAHAMUT_REQUIRE(std::get<std::string>(params[1]) == "10.0.0.7", "second bind should carry the client IP value");
    BAHAMUT_REQUIRE(std::holds_alternative<std::string>(params[2]), "third bind should be the outcome wire string");
    BAHAMUT_REQUIRE(std::get<std::string>(params[2]) == "fail", "third bind should carry the outcome wire string");
}

TEST_CASE("Log login attempt accepts the sentinel account id", "[auth][sessions-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::db::DbStatus status = bahamut::auth::LogLoginAttempt(
        bahamut::auth::kUnknownUsernameSentinelAccountId,
        "127.0.0.1",
        bahamut::auth::AuditOutcome::Fail);

    if (fake.db.calls.size() != 1)
    {
        BAHAMUT_REQUIRE(false, "expected one execution");
    }
    const auto& params = fake.db.calls[0].params;
    BAHAMUT_REQUIRE(status.Succeeded(), "sentinel-account write should succeed");
    BAHAMUT_REQUIRE(std::get<std::uint32_t>(params[0]) == 0, "unknown-username path should bind account_id = 0 sentinel");
}

TEST_CASE("Log login attempt surfaces an executor failure", "[auth][sessions-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::db::DbStatus status = bahamut::auth::LogLoginAttempt(
        1,
        "127.0.0.1",
        bahamut::auth::AuditOutcome::Lockout);

    BAHAMUT_REQUIRE(!status.Succeeded(), "LogLoginAttempt should propagate a database failure status");
    BAHAMUT_REQUIRE(status.error == bahamut::db::DbError::QueryFailed, "propagated error should be QueryFailed");
}

TEST_CASE("Is-account-banned returns true when a ban row exists", "[auth][sessions-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "1" }, { Row{ static_cast<std::int64_t>(1) } });

    bahamut::auth::AccountIsBannedResult result = bahamut::auth::IsAccountBanned(42);

    BAHAMUT_REQUIRE(result.Succeeded(), "is-banned query should succeed");
    BAHAMUT_REQUIRE(result.banned, "is-banned should be true when ban row exists");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "is-banned should run one query");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::auth::kSelectIsBannedSql, "is-banned should use ban-check sql");
}

TEST_CASE("Is-account-banned returns false when no ban row exists", "[auth][sessions-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "1" }, {});

    bahamut::auth::AccountIsBannedResult result = bahamut::auth::IsAccountBanned(42);

    BAHAMUT_REQUIRE(result.Succeeded(), "is-banned query should succeed");
    BAHAMUT_REQUIRE(!result.banned, "is-banned should be false when no ban row exists");
}

TEST_CASE("Is-account-banned reports a query failure", "[auth][sessions-post]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(2013);

    bahamut::auth::AccountIsBannedResult result = bahamut::auth::IsAccountBanned(42);

    BAHAMUT_REQUIRE(!result.Succeeded(), "is-banned should not succeed on query failure");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountQueryError::QueryFailed, "is-banned should report query failed");
}

} // namespace
