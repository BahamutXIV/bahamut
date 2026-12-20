#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "map_runtime.h"
#include "protocol/opcodes.h"
#include "settings.h"
#include "world/service_init.h"
#include "zmq/zmq_service.h"

#include <algorithm>
#include <filesystem>
#include <sol/sol.hpp>
#include <stdexcept>

namespace
{

using bahamut::db::testing::FakeDatabase;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kServerZoneColumns = { "id", "server_ip", "server_port" };

void EnqueueCharsetProbe(FakeDatabase& db)
{
    db.enqueueSelect(
        { "character_set_database", "collation_database", "character_set_client", "character_set_connection", "character_set_results" },
        { Row{
            std::string("utf8mb4"),
            std::string("utf8mb4_general_ci"),
            std::string("utf8mb4"),
            std::string("utf8mb4"),
            std::string("utf8mb4") } });
}

Row MakeServerZoneRow(std::uint32_t id, std::string serverIp, std::uint32_t serverPort)
{
    return Row{ static_cast<std::int64_t>(id), std::move(serverIp), static_cast<std::int64_t>(serverPort) };
}

void SetValidConnectionSettings()
{
    bahamut::settings::Set("network.SQL_HOST", std::string("127.0.0.1"));
    bahamut::settings::Set("network.SQL_PORT", 3306.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string("bahamut"));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string(""));
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb"));
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);
}

TEST_CASE("World init rejects an invalid config", "[world][world-init]")
{
    SetValidConnectionSettings();
    bahamut::settings::Set("network.SQL_LOGIN", std::string(""));

    bahamut::world::WorldRuntimeInit init =
        bahamut::world::InitWorldRuntime();

    BAHAMUT_REQUIRE(!init.Succeeded(), "world init should reject invalid database config");
    BAHAMUT_REQUIRE(init.databaseStatus.error == bahamut::db::DbError::InvalidConfig, "invalid database config should report invalid config");
    BAHAMUT_REQUIRE(!init.routeTableLoad.table.has_value(), "invalid database config should not return route table");
}

TEST_CASE("World init loads the route table", "[world][world-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989), MakeServerZoneRow(166, "127.0.0.1", 1989), MakeServerZoneRow(184, "127.0.0.2", 1990) });

    bahamut::world::WorldRuntimeInit init =
        bahamut::world::InitWorldRuntime();

    BAHAMUT_REQUIRE(init.Succeeded(), "world init should load route table");
    BAHAMUT_REQUIRE(init.routeTableLoad.table.has_value(), "world init should return route table");

    const bahamut::world::RouteTable& routeTable = *init.routeTableLoad.table;

    BAHAMUT_REQUIRE(fake.db.calls.size() == 2, "world init should query zones once");
    BAHAMUT_REQUIRE(routeTable.ZoneCount() == 3, "world init should load all zone routes");
    BAHAMUT_REQUIRE(routeTable.ZoneServerCount() == 2, "world init should group routes by endpoint");
}

TEST_CASE("World init maps an empty route table to NoZones", "[world][world-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, {});

    bahamut::world::WorldRuntimeInit init =
        bahamut::world::InitWorldRuntime();

    BAHAMUT_REQUIRE(!init.Succeeded(), "world init should reject empty zones");
    BAHAMUT_REQUIRE(init.databaseStatus.Succeeded(), "empty route table should preserve successful database connection status");
    BAHAMUT_REQUIRE(!init.routeTableLoad.table.has_value(), "empty route table should not return route table");
}

TEST_CASE("World init maps a route query failure", "[world][world-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    fake.db.enqueueFailure(0);

    bahamut::world::WorldRuntimeInit init =
        bahamut::world::InitWorldRuntime();

    BAHAMUT_REQUIRE(!init.Succeeded(), "world init should reject route query failure");
    BAHAMUT_REQUIRE(!init.routeTableLoad.table.has_value(), "route query failure should not return route table");
    BAHAMUT_REQUIRE(init.routeTableLoad.dbStatus.error == bahamut::db::DbError::QueryFailed, "route query failure should preserve db status");
}

} // namespace

TEST_CASE("World init gates IPC until establishment and cleanup", "[world][ipc][world-init]")
{
    using namespace bahamut;
    const common::IpcPolicy policy;
    REQUIRE(common::IsValidIpcPolicy(policy));
    auto invalid               = policy;
    invalid.stallTimeoutMillis = 0;
    CHECK_THROWS_AS(ipc::ZmqService(invalid), std::invalid_argument);

    map::ZoneRegistry                 zones;
    map::SeededMapRuntime             runtime(zones);
    world::WorldClientSessionRegistry registry;
    const auto                        routes = world::BuildRouteTable(std::vector<ServerZoneRecord>{ { 193, ZoneEndpoint{ "127.0.0.1", 1989 } } });
    REQUIRE(routes.table);
    std::unordered_map<std::string, std::uint32_t>                        sessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    world::WorldIpcContext                                                context{ registry, *routes.table, sessions, channels, pending };
    tests::harness::ScopedIpcFixture                                      fixture(runtime, policy);
    const ipc::IpcScope                                                   peerScope{ ipc::MessageScope::Peer, 0, 0, 0, fixture.Nonce(3) };
    CHECK(fixture.worldChannel.Publish(fixture.mapPeer, { peerScope, ipc::Heartbeat{} }) == ipc::PublicationResult::Rejected);
    fixture.Establish(context);
    REQUIRE(registry.CaptureIpcPeerScope({ "127.0.0.1", 1989 }) == peerScope);
    std::vector<std::uint8_t> payload(0x20, 0);
    const std::string         digits = "000000004200";
    std::copy(digits.begin(), digits.end(), payload.begin() + 4);
    const auto sessionFrame = protocol::MakeDirectSubPacket(static_cast<std::uint16_t>(protocol::ClientSubPacketType::SessionId), 0, payload);
    REQUIRE(sessionFrame);
    const auto admission = registry.ApplySessionId(*sessionFrame, protocol::ConnectionType::Zone, 193, *routes.table);
    REQUIRE(admission.backendSend);
    sessions["owner"] = 4200;
    channels["owner"] = { world::WorldClientChannel::Zone, 4200, admission.admissionCredential, admission.connectionGeneration };
    REQUIRE(fixture.server.PublishBackendSend(context, *admission.backendSend) == ipc::PublicationResult::Queued);
    REQUIRE(pending.at("owner").pendingBurstReplies == 1);
    fixture.worldChannel.Close(fixture.mapPeer, peerScope.peerIncarnation, ipc::IpcFaultReason::QueueLimitExceeded);
    std::vector<std::string> closed;
    fixture.server.PumpIncoming(context, fixture.now, [&](const auto& key)
                                {
                                    closed.push_back(key);
                                });
    CHECK(closed == std::vector<std::string>{ "owner" });
    CHECK_FALSE(registry.GetZoneSession(4200));
    CHECK(pending.empty());
    CHECK(registry.CaptureIpcPeerScope({ "127.0.0.1", 1989 }).kind == ipc::MessageScope::Invalid);
    fixture.FlushWorld();
    CHECK(fixture.worldTransport->Usage(fixture.mapPeer).messages == 0);
}
