#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>

#include <httplib.h>

#include "auth/clock.h"
#include "auth/endpoints/admin_reset_lockout.h"
#include "auth/lockout_tracker.h"
#include "harness/require.h"

namespace
{

bahamut::auth::SteadyTimePoint BaseTime()
{
    using namespace std::chrono;
    constexpr std::int64_t kEpochSeconds = 1779046524LL;
    return steady_clock::time_point(seconds(kEpochSeconds));
}

TEST_CASE("Loopback address check accepts IPv4 and IPv6 loopback", "[auth][admin-reset-lockout]")
{
    BAHAMUT_REQUIRE(bahamut::auth::endpoints::IsLoopbackRemoteAddr("127.0.0.1"), "IPv4 loopback should be accepted");
    BAHAMUT_REQUIRE(bahamut::auth::endpoints::IsLoopbackRemoteAddr("::1"), "IPv6 loopback should be accepted");
}

TEST_CASE("Loopback address check rejects non-loopback addresses", "[auth][admin-reset-lockout]")
{
    BAHAMUT_REQUIRE(!bahamut::auth::endpoints::IsLoopbackRemoteAddr(""), "empty remote_addr should not pass the gate");
    BAHAMUT_REQUIRE(!bahamut::auth::endpoints::IsLoopbackRemoteAddr("10.0.0.1"), "private RFC1918 address should be rejected");
    BAHAMUT_REQUIRE(!bahamut::auth::endpoints::IsLoopbackRemoteAddr("192.168.1.1"), "private LAN address should be rejected");
    BAHAMUT_REQUIRE(!bahamut::auth::endpoints::IsLoopbackRemoteAddr("1.2.3.4"), "arbitrary public address should be rejected");
    BAHAMUT_REQUIRE(!bahamut::auth::endpoints::IsLoopbackRemoteAddr("127.0.0.2"), "non-localhost 127/8 should still be rejected (strict equality)");
}

TEST_CASE("Admin lockout reset from a loopback caller clears the tracker", "[auth][admin-reset-lockout]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();
    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);

    BAHAMUT_REQUIRE(tracker.IsLocked("alice", t0).locked, "alice should be locked before admin reset");

    httplib::Server server;
    bahamut::auth::endpoints::RegisterAdminResetLockout(server, tracker);

    const int boundPort = server.bind_to_any_port("127.0.0.1");
    BAHAMUT_REQUIRE(boundPort > 0, "bind_to_any_port should succeed");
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
    auto response = client.Post(
        std::string(bahamut::auth::endpoints::kAdminResetLockoutPath),
        "{\"username\":\"alice\"}",
        "application/json");

    server.stop();
    if (serverThread.joinable())
    {
        serverThread.join();
    }

    BAHAMUT_REQUIRE(static_cast<bool>(response), "admin POST should respond");

    BAHAMUT_REQUIRE(response->status == 200, "loopback caller should get 200");
    BAHAMUT_REQUIRE(response->body.find("\"status\":\"ok\"") != std::string::npos, "200 body should report status ok");
    BAHAMUT_REQUIRE(!tracker.IsLocked("alice", t0).locked, "tracker should be reset after admin POST");
}

TEST_CASE("Admin lockout reset returns a validation error for a malformed body", "[auth][admin-reset-lockout]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));

    httplib::Server server;
    bahamut::auth::endpoints::RegisterAdminResetLockout(server, tracker);

    const int boundPort = server.bind_to_any_port("127.0.0.1");
    BAHAMUT_REQUIRE(boundPort > 0, "bind should succeed");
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
    auto response = client.Post(
        std::string(bahamut::auth::endpoints::kAdminResetLockoutPath),
        "not json",
        "application/json");

    server.stop();
    if (serverThread.joinable())
    {
        serverThread.join();
    }

    BAHAMUT_REQUIRE(static_cast<bool>(response), "admin POST should respond");

    BAHAMUT_REQUIRE(response->status == 400, "malformed body should return 400");
    BAHAMUT_REQUIRE(response->body.find("\"code\":\"validation_error\"") != std::string::npos, "malformed body should carry validation_error code");
}

} // namespace
