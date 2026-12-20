#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <httplib.h>

#include "harness/require.h"
#include "http_server.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "zone/zone_record.h"

namespace
{

bahamut::world::RouteTable MakeRouteTable(std::vector<std::uint32_t> zoneIds = { 166, 193 })
{
    std::vector<bahamut::ServerZoneRecord> records;
    records.reserve(zoneIds.size());
    for (std::uint32_t zoneId : zoneIds)
    {
        records.push_back({ zoneId, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } });
    }

    bahamut::world::RouteTableBuildResult result = bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

std::optional<bahamut::protocol::SubPacket> MakeSessionIdSubPacket(std::uint32_t sessionId)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::string               digits = std::to_string(sessionId);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);

    return bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);
}

struct GetResult
{
    bool        responded = false;
    int         status    = 0;
    std::string body;
    std::string contentType;
};

GetResult PerformGetOnRunningServer(
    const bahamut::world::WorldHttpServer& server,
    std::string_view                       path)
{
    GetResult       result;
    httplib::Client client("127.0.0.1", server.BoundPort());
    client.set_connection_timeout(5);
    client.set_read_timeout(5);
    auto response = client.Get(std::string(path));

    if (response)
    {
        result.responded   = true;
        result.status      = response->status;
        result.body        = response->body;
        result.contentType = response->get_header_value("Content-Type");
    }
    return result;
}

GetResult PerformGet(bahamut::world::WorldHttpServer& server, std::string_view path)
{
    if (!server.ListenInBackground())
    {
        return {};
    }

    GetResult result = PerformGetOnRunningServer(server, path);
    server.Stop();
    return result;
}

void ExpectEmpty404(const GetResult& result, std::string_view message)
{
    BAHAMUT_REQUIRE((result.responded && result.status == 404 && result.body.empty()), message);
}

TEST_CASE("World HTTP server healthz serves fixed JSON", "[world][http-server]")
{
    bahamut::world::WorldHttpConfig config;
    config.bindPort = 0;
    bahamut::world::WorldHttpServer server(std::move(config));

    const GetResult result = PerformGet(server, bahamut::world::kWorldHealthzPath);
    server.Stop();

    BAHAMUT_REQUIRE(result.responded, "healthz should respond");
    BAHAMUT_REQUIRE(result.status == 200, "healthz should return 200");
    BAHAMUT_REQUIRE(result.body == bahamut::world::kWorldStatusResponseBody, "healthz should return the fixed ok state");
    BAHAMUT_REQUIRE(result.contentType.find(bahamut::world::kWorldStatusContentType) != std::string::npos, "healthz should return JSON");
    BAHAMUT_REQUIRE(server.BoundPort() == 0, "stop should clear the bound port");
}

TEST_CASE("World HTTP server rejects a duplicate listen", "[world][http-server]")
{
    bahamut::world::WorldHttpConfig config;
    config.bindPort = 0;
    bahamut::world::WorldHttpServer server(std::move(config));

    BAHAMUT_REQUIRE(server.ListenInBackground(), "first listen should succeed");

    BAHAMUT_REQUIRE(!server.ListenInBackground(), "a duplicate listen should be rejected");
    server.Stop();
}

TEST_CASE("World HTTP server stops cleanly after a bind failure", "[world][http-server]")
{
    bahamut::world::WorldHttpConfig config;
    config.bindHost = "not an address";
    config.bindPort = 0;
    bahamut::world::WorldHttpServer server(std::move(config));

    BAHAMUT_REQUIRE(!server.ListenInBackground(), "an invalid bind address should fail startup");
    server.Stop();
    BAHAMUT_REQUIRE(server.BoundPort() == 0, "failed startup should leave no bound port");
}

GetResult PerformStatusGet(std::string_view path)
{
    bahamut::world::WorldHttpConfig config;
    config.bindPort       = 0;
    config.statusProvider = []
    {
        return bahamut::world::WorldStatusSnapshot{ 3, 2, { { 0, 0 }, { 2, 5 } } };
    };
    bahamut::world::WorldHttpServer server(std::move(config));
    return PerformGet(server, path);
}

GetResult PerformBoundaryZoneGet(std::string_view path)
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable({ 0, 270 });
    bahamut::world::WorldClientSessionRegistry registry;
    const bahamut::world::WorldStatusSnapshot  snapshot =
        bahamut::world::BuildWorldStatusSnapshot(routeTable, registry, {}, {});

    bahamut::world::WorldHttpConfig config;
    config.bindPort       = 0;
    config.statusProvider = [snapshot]
    {
        return snapshot;
    };
    bahamut::world::WorldHttpServer server(std::move(config));
    return PerformGet(server, path);
}

TEST_CASE("World HTTP server status endpoints expose counts only", "[world][http-server]")
{
    const GetResult api      = PerformStatusGet(bahamut::world::kWorldApiPath);
    const GetResult sessions = PerformStatusGet(bahamut::world::kWorldSessionsPath);
    const GetResult ips      = PerformStatusGet(bahamut::world::kWorldIpsPath);
    const GetResult zones    = PerformStatusGet(bahamut::world::kWorldZonesPath);
    const GetResult zone     = PerformStatusGet("/api/zones/2");

    BAHAMUT_REQUIRE((api.status == 200 && api.body == bahamut::world::kWorldStatusResponseBody), "api root should expose only the ok state");
    BAHAMUT_REQUIRE((sessions.status == 200 && sessions.body == "3"), "sessions endpoint should expose only the active count");
    BAHAMUT_REQUIRE((ips.status == 200 && ips.body == "2"), "ips endpoint should expose only the unique count");
    BAHAMUT_REQUIRE((zones.status == 200 && zones.body == "{\"0\":0,\"2\":5}"), "zones endpoint should expose only owned-zone counts");
    BAHAMUT_REQUIRE((zone.status == 200 && zone.body == "5"), "per-zone endpoint should expose only its count");
}

TEST_CASE("World HTTP server answers an empty 404 for invalid zone ids", "[world][http-server]")
{
    const GetResult zero         = PerformBoundaryZoneGet("/api/zones/0");
    const GetResult interiorGap  = PerformBoundaryZoneGet("/api/zones/1");
    const GetResult lastZone     = PerformBoundaryZoneGet("/api/zones/270");
    const GetResult boundary     = PerformBoundaryZoneGet("/api/zones/271");
    const GetResult negative     = PerformBoundaryZoneGet("/api/zones/-1");
    const GetResult nonNumeric   = PerformBoundaryZoneGet("/api/zones/player-name");
    const GetResult empty        = PerformBoundaryZoneGet("/api/zones/");
    const GetResult mixed        = PerformBoundaryZoneGet("/api/zones/1x");
    const GetResult extraSegment = PerformBoundaryZoneGet("/api/zones/270/extra");
    const GetResult overflowing  = PerformBoundaryZoneGet("/api/zones/999999999999999999999999999");

    BAHAMUT_REQUIRE((zero.status == 200 && zero.body == "0"), "owned zone zero should return its count");
    ExpectEmpty404(interiorGap, "an unowned interior zone should return an empty 404");
    BAHAMUT_REQUIRE((lastZone.status == 200 && lastZone.body == "0"), "bahamut's highest known zone should return its count");
    ExpectEmpty404(boundary, "the first zone above bahamut's range should return an empty 404");
    ExpectEmpty404(negative, "a negative zone id should return an empty 404");
    ExpectEmpty404(nonNumeric, "a non-numeric zone id should return an empty 404");
    ExpectEmpty404(empty, "an empty zone id should return an empty 404");
    ExpectEmpty404(mixed, "a mixed zone id should return an empty 404");
    ExpectEmpty404(extraSegment, "an extra path segment should return an empty 404");
    ExpectEmpty404(overflowing, "an overflowing zone id should return an empty 404");
}

TEST_CASE("World HTTP server returns an empty 500 when the provider throws", "[world][http-server]")
{
    bahamut::world::WorldHttpConfig config;
    config.statusProvider = []() -> bahamut::world::WorldStatusSnapshot
    {
        throw std::runtime_error("private session token must not escape");
    };
    bahamut::world::WorldHttpServer server(std::move(config));

    const GetResult result = PerformGet(server, bahamut::world::kWorldSessionsPath);
    BAHAMUT_REQUIRE((result.responded && result.status == 500 && result.body.empty()), "provider exceptions should return an empty 500 body");
}

TEST_CASE("World HTTP server cached provider builds one snapshot within the TTL", "[world][http-server]")
{
    std::atomic<std::uint32_t>      buildCount{ 0 };
    bahamut::world::WorldHttpConfig config;
    config.statusProvider = bahamut::world::MakeCachedWorldStatusProvider(
        [&buildCount]
        {
            ++buildCount;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            return bahamut::world::WorldStatusSnapshot{ 4, 3, { { 0, 4 } } };
        },
        std::chrono::minutes(1));
    bahamut::world::WorldHttpServer server(std::move(config));
    BAHAMUT_REQUIRE(server.ListenInBackground(), "cached-provider server should listen");

    constexpr std::size_t    kRequestCount = 12;
    std::atomic<bool>        start{ false };
    std::atomic<std::size_t> successCount{ 0 };
    std::vector<std::thread> requestThreads;
    requestThreads.reserve(kRequestCount);
    for (std::size_t index = 0; index < kRequestCount; ++index)
    {
        requestThreads.emplace_back(
            [&server, &start, &successCount]
            {
                while (!start.load())
                {
                    std::this_thread::yield();
                }
                const GetResult result =
                    PerformGetOnRunningServer(server, bahamut::world::kWorldZonesPath);
                if (result.responded && result.status == 200 && result.body == "{\"0\":4}")
                {
                    ++successCount;
                }
            });
    }

    start.store(true);
    for (std::thread& requestThread : requestThreads)
    {
        requestThread.join();
    }
    server.Stop();

    BAHAMUT_REQUIRE(successCount.load() == kRequestCount, "every concurrent request should receive the cached snapshot");
    BAHAMUT_REQUIRE(buildCount.load() == 1, "concurrent requests inside the TTL should build one snapshot");
}

TEST_CASE("World HTTP status snapshot uses live world state", "[world][http-server]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    const auto firstSessionFrame  = MakeSessionIdSubPacket(4200);
    const auto secondSessionFrame = MakeSessionIdSubPacket(4300);
    BAHAMUT_REQUIRE((firstSessionFrame.has_value() && secondSessionFrame.has_value()), "session-ID frame should build");

    static_cast<void>(registry.ApplySessionId(
        *firstSessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable));
    static_cast<void>(registry.ApplySessionId(
        *secondSessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        166,
        routeTable));

    const std::unordered_map<std::string, std::uint32_t> peerSessions = {
        { "first-zone", 4200 },
        { "first-chat", 4200 },
        { "second-zone", 4300 },
        { "unknown", 9999 }
    };
    const std::unordered_map<std::string, bahamut::world::WorldPeerActivity> peerActivity = {
        { "first-zone", { { "10.0.0.1", 1000 }, 1 } },
        { "first-chat", { { "10.0.0.1", 1001 }, 1 } },
        { "second-zone", { { "10.0.0.2", 1002 }, 1 } },
        { "unknown", { { "10.0.0.3", 1003 }, 1 } }
    };

    const bahamut::world::WorldStatusSnapshot snapshot =
        bahamut::world::BuildWorldStatusSnapshot(
            routeTable, registry, peerSessions, peerActivity);

    BAHAMUT_REQUIRE(snapshot.activeSessionCount == 2, "snapshot should count live zone sessions");
    BAHAMUT_REQUIRE(snapshot.activeUniqueIpCount == 2, "snapshot should deduplicate IPs and ignore unknown sessions");
    BAHAMUT_REQUIRE(snapshot.zonePlayerCounts.size() == routeTable.ZoneCount(), "snapshot should expose only zones owned by the route table");
    BAHAMUT_REQUIRE((snapshot.zonePlayerCounts.at(166) == 1 && snapshot.zonePlayerCounts.at(193) == 1), "snapshot should count each session in its live zone");
}

} // namespace
