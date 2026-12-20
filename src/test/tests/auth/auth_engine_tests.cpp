#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <string>
#include <string_view>
#include <thread>

#include <httplib.h>

#include "auth/auth_engine.h"
#include "auth/endpoints/healthz.h"
#include "harness/require.h"

namespace
{

using namespace std::chrono_literals;

TEST_CASE("Auth engine binds and serves healthz", "[auth][auth-engine]")
{
    bahamut::auth::AuthConfig config;
    config.bindHost = "127.0.0.1";
    config.bindPort = 0;

    bahamut::auth::AuthEngine engine(std::move(config));

    BAHAMUT_REQUIRE(engine.ListenInBackground(), "engine should start listening in background");

    const std::uint16_t port = engine.BoundPort();
    BAHAMUT_REQUIRE(port != 0, "engine should report a non-zero bound port");

    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(5);
    client.set_read_timeout(5);

    auto response = client.Get(std::string(bahamut::auth::endpoints::kHealthzPath));

    engine.Stop();

    BAHAMUT_REQUIRE(static_cast<bool>(response), "GET /healthz should produce a response");

    BAHAMUT_REQUIRE(response->status == 200, "GET /healthz should return 200");
    BAHAMUT_REQUIRE(response->body == std::string(bahamut::auth::endpoints::kHealthzResponseBody), "GET /healthz should return the documented JSON body");
    BAHAMUT_REQUIRE(response->get_header_value("Content-Type").find(std::string(bahamut::auth::endpoints::kHealthzContentType)) != std::string::npos, "GET /healthz should advertise the application/json content type");
}

TEST_CASE("Auth engine without dependencies serves no account routes", "[auth][auth-engine]")
{
    bahamut::auth::AuthConfig config;
    config.bindHost = "127.0.0.1";
    config.bindPort = 0;

    bahamut::auth::AuthEngine engine(std::move(config));

    BAHAMUT_REQUIRE(engine.ListenInBackground(), "engine should start listening in background");

    httplib::Client client("127.0.0.1", engine.BoundPort());
    client.set_connection_timeout(5);
    client.set_read_timeout(5);

    auto accounts = client.Post("/api/v1/accounts", "{}", "application/json");
    auto sessions = client.Post("/api/v1/sessions", "{}", "application/json");

    engine.Stop();

    BAHAMUT_REQUIRE(static_cast<bool>(accounts), "POST /api/v1/accounts should produce a response");
    BAHAMUT_REQUIRE(accounts->status == 404, "POST /api/v1/accounts should return 404 without dependencies");
    BAHAMUT_REQUIRE(static_cast<bool>(sessions), "POST /api/v1/sessions should produce a response");
    BAHAMUT_REQUIRE(sessions->status == 404, "POST /api/v1/sessions should return 404 without dependencies");
}

TEST_CASE("Auth engine stop is idempotent", "[auth][auth-engine]")
{
    bahamut::auth::AuthConfig config;
    config.bindPort = 0;

    bahamut::auth::AuthEngine engine(std::move(config));

    BAHAMUT_REQUIRE(engine.ListenInBackground(), "engine should start listening");

    engine.Stop();
    engine.Stop();
    BAHAMUT_REQUIRE(engine.BoundPort() == 0, "bound port should be zero after stop");
}

TEST_CASE("Auth engine rejects a duplicate background start", "[auth][auth-engine]")
{
    bahamut::auth::AuthConfig config;
    config.bindPort = 0;

    bahamut::auth::AuthEngine engine(std::move(config));
    const bool                started          = engine.ListenInBackground();
    const std::uint16_t       port             = engine.BoundPort();
    const bool                duplicateStarted = engine.ListenInBackground();
    engine.Stop();

    BAHAMUT_REQUIRE(started, "first background start should succeed");
    BAHAMUT_REQUIRE(port != 0, "first background start should bind an ephemeral port");
    BAHAMUT_REQUIRE(!duplicateStarted, "duplicate background start should be rejected");
    BAHAMUT_REQUIRE(engine.BoundPort() == 0, "stop after duplicate start rejection should clear the port");
}

TEST_CASE("Auth engine retries the background start after a bind failure", "[auth][auth-engine]")
{
    httplib::Server blocker;
    blocker.set_socket_options(
        [](socket_t socket)
        {
#ifdef _WIN32
            httplib::set_socket_opt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
            static_cast<void>(socket);
#endif
        });

    const int blockedPort = blocker.bind_to_any_port("127.0.0.1");
    BAHAMUT_REQUIRE(blockedPort > 0, "port blocker should bind");

    std::thread blockerThread(
        [&blocker]()
        {
            blocker.listen_after_bind();
        });
    blocker.wait_until_ready();

    bahamut::auth::AuthConfig retryConfig;
    retryConfig.bindHost = "127.0.0.1";
    retryConfig.bindPort = static_cast<std::uint16_t>(blockedPort);
    bahamut::auth::AuthEngine retryEngine(std::move(retryConfig));

    const bool firstStart = retryEngine.ListenInBackground();
    if (firstStart)
    {
        retryEngine.Stop();
    }
    blocker.stop();
    blockerThread.join();
    const bool retryStart = retryEngine.ListenInBackground();
    retryEngine.Stop();

    BAHAMUT_REQUIRE(!firstStart, "background start should fail while the port is occupied");
    BAHAMUT_REQUIRE(retryStart, "background start should retry after the port is released");
    BAHAMUT_REQUIRE(retryEngine.BoundPort() == 0, "stop after retry should clear the port");
}

TEST_CASE("Auth engine run stops when close is requested", "[auth][auth-engine]")
{
    std::atomic_bool closeRequested{ false };
    std::atomic_bool runReturned{ false };
    int              runResult = -1;

    bahamut::auth::AuthConfig config;
    config.bindHost       = "127.0.0.1";
    config.bindPort       = 0;
    config.closeRequested = [&closeRequested]()
    {
        return closeRequested.load();
    };

    bahamut::auth::AuthEngine engine(std::move(config));
    std::thread               runThread(
        [&engine, &runResult, &runReturned]()
        {
            runResult = engine.Run();
            runReturned.store(true);
        });

    const auto startupDeadline = std::chrono::steady_clock::now() + 2s;
    while (engine.BoundPort() == 0 && !runReturned.load() && std::chrono::steady_clock::now() < startupDeadline)
    {
        std::this_thread::sleep_for(5ms);
    }

    const std::uint16_t boundPort = engine.BoundPort();
    closeRequested.store(true);

    const auto shutdownDeadline = std::chrono::steady_clock::now() + 2s;
    while (!runReturned.load() && std::chrono::steady_clock::now() < shutdownDeadline)
    {
        std::this_thread::sleep_for(5ms);
    }

    const bool returnedBeforeCleanup = runReturned.load();
    if (!returnedBeforeCleanup)
    {
        engine.Stop();
    }
    runThread.join();

    bahamut::auth::AuthConfig reboundConfig;
    reboundConfig.bindHost = "127.0.0.1";
    reboundConfig.bindPort = boundPort;
    bahamut::auth::AuthEngine reboundEngine(std::move(reboundConfig));
    const bool                rebound = boundPort != 0 && reboundEngine.ListenInBackground();
    reboundEngine.Stop();

    BAHAMUT_REQUIRE(boundPort != 0, "Run should bind an ephemeral auth port");
    BAHAMUT_REQUIRE(returnedBeforeCleanup, "Run should return after close is requested");
    BAHAMUT_REQUIRE(runResult == 0, "requested shutdown should return success");
    BAHAMUT_REQUIRE(engine.BoundPort() == 0, "requested shutdown should clear the bound port");
    BAHAMUT_REQUIRE(rebound, "requested shutdown should release the listener port");
}

} // namespace
