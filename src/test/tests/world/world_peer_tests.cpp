#include <catch2/catch_test_macros.hpp>

#include "ipc_server.h"
#include "world_peer.h"

#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/world_linkshell_harness.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x017c_group_header.h"

#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "zone/zone_record.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace
{

bahamut::world::RouteTable MakeDisconnectRouteTable()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } },
        { 166, bahamut::ZoneEndpoint{ "127.0.0.3", 1989 } }
    };

    bahamut::world::RouteTableBuildResult result = bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

std::optional<bahamut::protocol::SubPacket> MakeDisconnectSessionIdSubPacket(std::uint32_t sessionId)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::string               digits = std::to_string(sessionId);
    if (digits.size() > 12)
    {
        return std::nullopt;
    }

    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);

    return bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);
}

void StartDisconnectZoneSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId,
    std::uint32_t                               zoneId = 193)
{
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routeTable);
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeDisconnectSessionIdSubPacket(sessionId);
    BAHAMUT_REQUIRE(sessionFrame.has_value(), "disconnect test session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        zoneId,
        routeTable);
    BAHAMUT_REQUIRE(plan.Succeeded(), "disconnect test zone session-ID frame should succeed");
}

TEST_CASE("World peer disconnect erases the dropped peer state", "[world][world-peer]")
{
    constexpr std::uint32_t kSessionId = 999905;
    const std::string       zoneKey    = "127.0.0.1:5000";
    const std::string       chatKey    = "127.0.0.1:5001";

    std::unordered_map<std::string, std::uint32_t> peerSessions = {
        { zoneKey, kSessionId },
        { chatKey, kSessionId }
    };

    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } },
        { chatKey, { bahamut::world::WorldClientChannel::Chat, kSessionId } }
    };

    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    pending.emplace(zoneKey, bahamut::world::DeferredBackendClientResponse{});

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { bahamut::net::TcpPeer{ "127.0.0.1", 5000 }, 1000 } },
        { chatKey, { bahamut::net::TcpPeer{ "127.0.0.1", 5001 }, 1000 } }
    };

    bahamut::world::EraseDisconnectedWorldPeerState(zoneKey, peerSessions, peerChannels, pending, activity);

    BAHAMUT_REQUIRE(peerSessions.count(zoneKey) == 0, "dropped peer should leave peerSessions");
    BAHAMUT_REQUIRE(peerChannels.count(zoneKey) == 0, "dropped peer should leave peerChannels");
    BAHAMUT_REQUIRE(pending.count(zoneKey) == 0, "dropped peer should leave pendingBackendResponses");
    BAHAMUT_REQUIRE(activity.count(zoneKey) == 0, "dropped peer should leave peerActivity");
    BAHAMUT_REQUIRE(peerSessions.count(chatKey) == 1, "the other channel on the same session should survive in peerSessions");
    BAHAMUT_REQUIRE(peerChannels.count(chatKey) == 1, "the other channel should survive in peerChannels");
    BAHAMUT_REQUIRE(peerSessions.at(chatKey) == kSessionId, "the surviving channel should keep its session id");

    bahamut::world::EraseDisconnectedWorldPeerState(
        "127.0.0.1:54992", peerSessions, peerChannels, pending, activity);
    BAHAMUT_REQUIRE(peerSessions.count(chatKey) == 1, "absent-key erase should not disturb surviving peers");

    bahamut::world::EraseDisconnectedWorldPeerState(chatKey, peerSessions, peerChannels, pending, activity);
    BAHAMUT_REQUIRE(peerSessions.count(chatKey) == 0, "single-map peer should erase from peerSessions");
    BAHAMUT_REQUIRE(peerChannels.count(chatKey) == 0, "single-map peer should erase from peerChannels");
}

TEST_CASE("World peer disconnect keeps the session while another channel is connected", "[world][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kSessionId = 999906;
    StartDisconnectZoneSession(registry, routeTable, kSessionId);

    const std::string zoneKey = "127.0.0.1:6000";
    const std::string chatKey = "127.0.0.1:6001";

    std::unordered_map<std::string, std::uint32_t> peerSessions = {
        { zoneKey, kSessionId },
        { chatKey, kSessionId }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } },
        { chatKey, { bahamut::world::WorldClientChannel::Chat, kSessionId } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;

    bahamut::world::WorldBackendSessionPlan result = bahamut::world::HandleWorldPeerDisconnect(
        zoneKey, registry, peerSessions, peerChannels, pending, activity);

    BAHAMUT_REQUIRE((!result.backendSend.has_value() && result.backendSends.empty() && result.clientPacketSends.empty()), "dropping one of two channels should plan no session end");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Zone, kSessionId), "the backend session should survive while the other channel is connected");
    BAHAMUT_REQUIRE(peerSessions.count(zoneKey) == 0, "the dropped peer key should be erased from peerSessions");
    BAHAMUT_REQUIRE(peerSessions.count(chatKey) == 1, "the surviving peer key should remain in peerSessions");
}

TEST_CASE("World peer disconnect of the last channel tears down the session", "[world][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kSessionId = 999907;
    StartDisconnectZoneSession(registry, routeTable, kSessionId);

    const std::string zoneKey = "127.0.0.1:6100";

    std::unordered_map<std::string, std::uint32_t>                    peerSessions = { { zoneKey, kSessionId } };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;

    bahamut::world::WorldBackendSessionPlan result = bahamut::world::HandleWorldPeerDisconnect(
        zoneKey, registry, peerSessions, peerChannels, pending, activity);

    const bool sentSessionEnd =
        result.backendSend.has_value() &&
        std::holds_alternative<bahamut::ipc::SessionEnd>(result.backendSend->message) &&
        std::get<bahamut::ipc::SessionEnd>(result.backendSend->message).sessionId == kSessionId &&
        result.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 };

    BAHAMUT_REQUIRE(sentSessionEnd, "dropping the last channel should plan exactly one session end to the last route");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, kSessionId), "the last channel drop should erase the zone session");
    BAHAMUT_REQUIRE((registry.GetPartySnapshot(kSessionId).has_value() && registry.GetPartySnapshot(kSessionId)->memberActorIds == std::vector<std::uint32_t>{ kSessionId }), "the last channel drop should retain offline party membership");

    bahamut::world::WorldBackendSessionPlan secondPlan = registry.ApplyClientDisconnect(kSessionId);
    BAHAMUT_REQUIRE((secondPlan.Succeeded() && secondPlan.action == bahamut::world::WorldBackendSessionAction::None), "a repeated disconnect for an already-torn-down session should be a benign no-op");
    BAHAMUT_REQUIRE(!secondPlan.backendSend.has_value(), "a repeated disconnect should not resend session end");
}

TEST_CASE("World peer disconnect ignores an unknown peer", "[world][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kSessionId = 999915;
    StartDisconnectZoneSession(registry, routeTable, kSessionId);

    const std::string                                                              unknownPeerKey = "127.0.0.1:6199";
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             peerActivity;

    bahamut::world::WorldBackendSessionPlan result = bahamut::world::HandleWorldPeerDisconnect(
        unknownPeerKey,
        registry,
        peerSessions,
        peerChannels,
        pendingBackendResponses,
        peerActivity);

    BAHAMUT_REQUIRE((!result.backendSend.has_value() && result.backendSends.empty() && result.clientPacketSends.empty()), "an unknown peer should produce no backend send");
    BAHAMUT_REQUIRE((registry.Count(bahamut::world::WorldClientChannel::Zone) == 1 && registry.Contains(bahamut::world::WorldClientChannel::Zone, kSessionId)), "an unknown peer disconnect should not mutate the session registry");
}

TEST_CASE("Silent world peer collection follows the timeout", "[world][world-peer]")
{
    const bahamut::net::TcpPeer freshPeer{ "127.0.0.1", 7000 };
    const bahamut::net::TcpPeer stalePeer{ "127.0.0.1", 7001 };

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { "127.0.0.1:7000", { freshPeer, 1000 } },
        { "127.0.0.1:7001", { stalePeer, 1000 } }
    };
    const std::unordered_map<std::string, bahamut::world::WorldPeerChannel> noChannels;
    const std::unordered_map<std::string, std::uint32_t>                    noSessions;

    std::vector<bahamut::net::TcpPeer> underTimeout =
        bahamut::world::CollectTimedOutWorldPeers(1999, activity, 1000, noChannels, noSessions);
    BAHAMUT_REQUIRE(underTimeout.empty(), "a peer under the timeout should not be collected");

    std::vector<bahamut::net::TcpPeer> atTimeout =
        bahamut::world::CollectTimedOutWorldPeers(2000, activity, 1000, noChannels, noSessions);
    BAHAMUT_REQUIRE(atTimeout.size() == 2, "peers at or over the timeout should be collected");

    activity["127.0.0.1:7000"].lastActivityMillis = 1900;
    std::vector<bahamut::net::TcpPeer> afterRefresh =
        bahamut::world::CollectTimedOutWorldPeers(2000, activity, 1000, noChannels, noSessions);

    BAHAMUT_REQUIRE(afterRefresh.size() == 1, "a refreshed peer should not be collected");
    BAHAMUT_REQUIRE(afterRefresh[0].port == stalePeer.port, "the still-idle peer should be the one collected");
}

TEST_CASE("Silent world peer collection exempts a chat peer with a live zone sibling", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 42;
    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 8000 };
    const bahamut::net::TcpPeer chatPeer{ "127.0.0.1", 8001 };
    const std::string           zoneKey = "127.0.0.1:8000";
    const std::string           chatKey = "127.0.0.1:8001";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 1900 } }, // fresh: nowMillis - 1900 < timeout
        { chatKey, { chatPeer, 0 } }     // idle past timeout
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } },
        { chatKey, { bahamut::world::WorldClientChannel::Chat, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId },
        { chatKey, kSessionId }
    };

    std::vector<bahamut::net::TcpPeer> idle =
        bahamut::world::CollectTimedOutWorldPeers(2000, activity, 1000, channels, sessions);

    BAHAMUT_REQUIRE(idle.empty(), "a idle chat peer with a live zone sibling must not be swept");
}

TEST_CASE("Silent world peer collection sweeps both channels when both are silent", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 43;
    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 8100 };
    const bahamut::net::TcpPeer chatPeer{ "127.0.0.1", 8101 };
    const std::string           zoneKey = "127.0.0.1:8100";
    const std::string           chatKey = "127.0.0.1:8101";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 0 } },
        { chatKey, { chatPeer, 0 } }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } },
        { chatKey, { bahamut::world::WorldClientChannel::Chat, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId },
        { chatKey, kSessionId }
    };

    std::vector<bahamut::net::TcpPeer> idle =
        bahamut::world::CollectTimedOutWorldPeers(2000, activity, 1000, channels, sessions);

    const bool sawZone = std::find_if(idle.begin(), idle.end(), [&](const bahamut::net::TcpPeer& peer)
                                      {
                                          return peer.port == zonePeer.port;
                                      }) != idle.end();
    const bool sawChat = std::find_if(idle.begin(), idle.end(), [&](const bahamut::net::TcpPeer& peer)
                                      {
                                          return peer.port == chatPeer.port;
                                      }) != idle.end();

    BAHAMUT_REQUIRE((idle.size() == 2 && sawZone && sawChat), "both channels should be swept when both are idle past the timeout");
}

TEST_CASE("Silent world peer collection sweeps an orphan chat peer", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 44;
    const bahamut::net::TcpPeer chatPeer{ "127.0.0.1", 8200 };
    const std::string           chatKey = "127.0.0.1:8200";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { chatKey, { chatPeer, 0 } }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { chatKey, { bahamut::world::WorldClientChannel::Chat, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { chatKey, kSessionId }
    };

    std::vector<bahamut::net::TcpPeer> idle =
        bahamut::world::CollectTimedOutWorldPeers(2000, activity, 1000, channels, sessions);

    BAHAMUT_REQUIRE((idle.size() == 1 && idle[0].port == chatPeer.port), "a chat-only orphan should still sweep on the normal timeout");
}

TEST_CASE("Silent world peer collection sweeps an accept-only peer", "[world][world-peer]")
{
    const bahamut::net::TcpPeer neverSentPeer{ "127.0.0.1", 8300 };
    const std::string           peerKey = "127.0.0.1:8300";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { peerKey, { neverSentPeer, 0 } }
    };
    const std::unordered_map<std::string, bahamut::world::WorldPeerChannel> noChannels;
    const std::unordered_map<std::string, std::uint32_t>                    noSessions;

    std::vector<bahamut::net::TcpPeer> idle =
        bahamut::world::CollectTimedOutWorldPeers(2000, activity, 1000, noChannels, noSessions);

    BAHAMUT_REQUIRE((idle.size() == 1 && idle[0].port == neverSentPeer.port), "an accept-only peer with no established channel must still sweep once idle");
}

TEST_CASE("World idle sweep marks at the timeout and closes at the grace", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 45;
    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 8400 };
    const std::string           zoneKey = "127.0.0.1:8400";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 0 } }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId }
    };

    bahamut::world::WorldIdleSweepPlan markedNotClosed =
        bahamut::world::PlanWorldIdleSweep(1000, activity, 1000, 1000, channels, sessions);
    BAHAMUT_REQUIRE(markedNotClosed.peersToClose.empty(), "not past the grace threshold: should not close");
    BAHAMUT_REQUIRE((markedNotClosed.peerKeysToMark.size() == 1 && markedNotClosed.peerKeysToMark[0] == zoneKey), "past the mark threshold: should mark");

    bahamut::world::WorldIdleSweepPlan closed =
        bahamut::world::PlanWorldIdleSweep(2000, activity, 1000, 1000, channels, sessions);
    BAHAMUT_REQUIRE((closed.peersToClose.size() == 1 && closed.peersToClose[0].port == zonePeer.port), "past the grace threshold: should close");
}

TEST_CASE("World idle sweep does not re-mark a marked peer", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 46;
    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 8401 };
    const std::string           zoneKey = "127.0.0.1:8401";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 0, true } } // linkDeadMarked = true
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId }
    };

    bahamut::world::WorldIdleSweepPlan notRemarked =
        bahamut::world::PlanWorldIdleSweep(1000, activity, 1000, 1000, channels, sessions);
    BAHAMUT_REQUIRE(notRemarked.peerKeysToMark.empty(), "an already-marked peer should not be re-marked");

    bahamut::world::WorldIdleSweepPlan closedAtGrace =
        bahamut::world::PlanWorldIdleSweep(2000, activity, 1000, 1000, channels, sessions);
    BAHAMUT_REQUIRE((closedAtGrace.peersToClose.size() == 1 && closedAtGrace.peersToClose[0].port == zonePeer.port), "an already-marked peer should still close past the grace threshold");
}

TEST_CASE("World idle sweep keeps the chat sibling exemption", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 47;
    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 8500 };
    const bahamut::net::TcpPeer chatPeer{ "127.0.0.1", 8501 };
    const std::string           zoneKey = "127.0.0.1:8500";
    const std::string           chatKey = "127.0.0.1:8501";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 1900 } }, // fresh relative to nowMillis = 2000
        { chatKey, { chatPeer, 0 } }     // idle past every threshold
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } },
        { chatKey, { bahamut::world::WorldClientChannel::Chat, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId },
        { chatKey, kSessionId }
    };

    bahamut::world::WorldIdleSweepPlan plan =
        bahamut::world::PlanWorldIdleSweep(2000, activity, 1000, 1000, channels, sessions);

    BAHAMUT_REQUIRE(plan.peerKeysToMark.empty(), "the chat sibling should not be marked");
    BAHAMUT_REQUIRE(plan.peersToClose.empty(), "the chat sibling should not be closed");
}

TEST_CASE("World idle sweep never marks and closes a peer together", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 48;
    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 8600 };
    const std::string           zoneKey = "127.0.0.1:8600";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 0 } }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId }
    };

    bahamut::world::WorldIdleSweepPlan plan =
        bahamut::world::PlanWorldIdleSweep(2000, activity, 1000, 1000, channels, sessions);

    BAHAMUT_REQUIRE((plan.peersToClose.size() == 1 && plan.peersToClose[0].port == zonePeer.port), "a never-marked peer past timeout + grace should close");
    BAHAMUT_REQUIRE(plan.peerKeysToMark.empty(), "a peer landing in peersToClose this pass should not also land in peerKeysToMark");
}

TEST_CASE("World idle sweep saturates a huge timeout", "[world][world-peer]")
{
    constexpr std::uint32_t     kSessionId = 49;
    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 8700 };
    const std::string           zoneKey = "127.0.0.1:8700";

    const std::uint64_t hugeTimeoutMillis = std::numeric_limits<std::uint64_t>::max() - 1;
    const std::uint64_t graceMillis       = 5000;

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 0 } } // idle for a few seconds relative to nowMillis
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId }
    };

    bahamut::world::WorldIdleSweepPlan plan =
        bahamut::world::PlanWorldIdleSweep(3000, activity, hugeTimeoutMillis, graceMillis, channels, sessions);

    BAHAMUT_REQUIRE(plan.peersToClose.empty(), "a saturated close threshold must not be reached by a peer idle only a few seconds");
    BAHAMUT_REQUIRE(plan.peerKeysToMark.empty(), "the mark threshold (timeoutMillis alone) is also nowhere near reached");
}

TEST_CASE("Link-dead send plan returns a send for a routed zone peer", "[world][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kSessionId = 999909;
    StartDisconnectZoneSession(registry, routeTable, kSessionId);

    const std::string zoneKey = "127.0.0.1:6300";

    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> peerSessions = { { zoneKey, kSessionId } };

    std::optional<bahamut::world::BackendSend> result =
        bahamut::world::PlanSessionLinkDeadSend(zoneKey, true, peerChannels, peerSessions, registry);

    const bool sentSessionLinkDead =
        result.has_value() &&
        std::holds_alternative<bahamut::ipc::SessionLinkDead>(result->message) &&
        std::get<bahamut::ipc::SessionLinkDead>(result->message).sessionId == kSessionId &&
        std::get<bahamut::ipc::SessionLinkDead>(result->message).linkDead == true &&
        result->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 };

    BAHAMUT_REQUIRE(sentSessionLinkDead, "a routed zone peer should produce a SessionLinkDead send round-tripping its sessionId and linkDead flag");
}

TEST_CASE("Link-dead send plan returns nothing for a chat channel", "[world][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kSessionId = 999910;
    StartDisconnectZoneSession(registry, routeTable, kSessionId);

    const std::string chatKey = "127.0.0.1:6301";

    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { chatKey, { bahamut::world::WorldClientChannel::Chat, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> peerSessions = { { chatKey, kSessionId } };

    std::optional<bahamut::world::BackendSend> result =
        bahamut::world::PlanSessionLinkDeadSend(chatKey, true, peerChannels, peerSessions, registry);

    BAHAMUT_REQUIRE(!result.has_value(), "a chat-channel peer should never produce a SessionLinkDead send");
}

TEST_CASE("Link-dead send plan returns nothing for a session with no route", "[world][world-peer]")
{
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kSessionId = 999911;
    const std::string       zoneKey    = "127.0.0.1:6302";

    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> peerSessions = { { zoneKey, kSessionId } };

    std::optional<bahamut::world::BackendSend> result =
        bahamut::world::PlanSessionLinkDeadSend(zoneKey, true, peerChannels, peerSessions, registry);

    BAHAMUT_REQUIRE(!result.has_value(), "a session with no route should never produce a SessionLinkDead send");
}

TEST_CASE("Applying link-dead marks flags only on dispatched peers", "[world][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kRoutedSessionId = 999912;
    StartDisconnectZoneSession(registry, routeTable, kRoutedSessionId);

    constexpr std::uint32_t     kUnroutedSessionId = 999913;
    const bahamut::net::TcpPeer routedPeer{ "127.0.0.1", 6303 };
    const bahamut::net::TcpPeer unroutedPeer{ "127.0.0.1", 6304 };
    const std::string           routedKey   = "127.0.0.1:6303";
    const std::string           unroutedKey = "127.0.0.1:6304";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { routedKey, { routedPeer, 0 } },
        { unroutedKey, { unroutedPeer, 0 } }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { routedKey, { bahamut::world::WorldClientChannel::Zone, kRoutedSessionId } },
        { unroutedKey, { bahamut::world::WorldClientChannel::Zone, kUnroutedSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { routedKey, kRoutedSessionId },
        { unroutedKey, kUnroutedSessionId }
    };

    const std::vector<std::string>           peerKeysToMark = { routedKey, unroutedKey };
    std::vector<bahamut::world::BackendSend> sends =
        bahamut::world::ApplyLinkDeadMarks(peerKeysToMark, activity, channels, sessions, registry);

    BAHAMUT_REQUIRE(sends.size() == 1, "only the routed peer should produce a mark send");
    BAHAMUT_REQUIRE((std::holds_alternative<bahamut::ipc::SessionLinkDead>(sends[0].message) && std::get<bahamut::ipc::SessionLinkDead>(sends[0].message).sessionId == kRoutedSessionId && std::get<bahamut::ipc::SessionLinkDead>(sends[0].message).linkDead == true), "the mark send should carry the routed peer's sessionId with linkDead=true");
    BAHAMUT_REQUIRE(activity.at(routedKey).linkDeadMarked, "the routed peer should be flagged marked");
    BAHAMUT_REQUIRE(!activity.at(unroutedKey).linkDeadMarked, "the unrouted peer should stay unmarked");
}

TEST_CASE("Refreshing world peer activity clears the mark and plans a clear", "[world][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    constexpr std::uint32_t kSessionId = 999914;
    StartDisconnectZoneSession(registry, routeTable, kSessionId);

    const bahamut::net::TcpPeer zonePeer{ "127.0.0.1", 6305 };
    const std::string           zoneKey = "127.0.0.1:6305";

    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity = {
        { zoneKey, { zonePeer, 0, true } } // linkDeadMarked = true
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels = {
        { zoneKey, { bahamut::world::WorldClientChannel::Zone, kSessionId } }
    };
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { zoneKey, kSessionId }
    };

    std::optional<bahamut::world::BackendSend> clearSend =
        bahamut::world::RefreshWorldPeerActivity(activity, zoneKey, zonePeer, 5000, channels, sessions, registry);

    BAHAMUT_REQUIRE((clearSend.has_value() && std::holds_alternative<bahamut::ipc::SessionLinkDead>(clearSend->message) && std::get<bahamut::ipc::SessionLinkDead>(clearSend->message).sessionId == kSessionId && std::get<bahamut::ipc::SessionLinkDead>(clearSend->message).linkDead == false), "a marked peer's refresh should plan a clear send with linkDead=false");
    BAHAMUT_REQUIRE(!activity.at(zoneKey).linkDeadMarked, "the refreshed entry should be unmarked");
    BAHAMUT_REQUIRE(activity.at(zoneKey).lastActivityMillis == 5000, "the refreshed entry should carry the new timestamp");

    std::optional<bahamut::world::BackendSend> secondRefresh =
        bahamut::world::RefreshWorldPeerActivity(activity, zoneKey, zonePeer, 6000, channels, sessions, registry);
    BAHAMUT_REQUIRE(!secondRefresh.has_value(), "a second refresh of an already-unmarked peer should not double-clear");

    const std::string                                                  unmarkedKey = "127.0.0.1:6306";
    const bahamut::net::TcpPeer                                        unmarkedPeer{ "127.0.0.1", 6306 };
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity> unmarkedActivity;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>  noChannels;
    std::unordered_map<std::string, std::uint32_t>                     noSessions;
    std::optional<bahamut::world::BackendSend>                         freshPeerRefresh = bahamut::world::RefreshWorldPeerActivity(
        unmarkedActivity, unmarkedKey, unmarkedPeer, 1000, noChannels, noSessions, registry);

    BAHAMUT_REQUIRE(!freshPeerRefresh.has_value(), "an unmarked peer's refresh should never plan a send");
}

} // namespace

TEST_CASE("world peer disconnect queues departure sends for the remaining zone peer", "[world][party][world-peer]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    constexpr std::uint32_t                    kInviterId = 999950;
    constexpr std::uint32_t                    kInviteeId = 999951;
    StartDisconnectZoneSession(registry, routeTable, kInviterId);
    StartDisconnectZoneSession(registry, routeTable, kInviteeId);
    REQUIRE(registry.ApplyBackendPartyInvite(bahamut::ipc::PartyInvite{ kInviterId, 1, "", kInviteeId }).Succeeded());

    const std::string                              inviterKey   = "127.0.0.1:6400";
    const std::string                              inviteeKey   = "127.0.0.1:6401";
    std::unordered_map<std::string, std::uint32_t> peerSessions = {
        { inviterKey, kInviterId },
        { inviteeKey, kInviteeId }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { inviterKey, { bahamut::world::WorldClientChannel::Zone, kInviterId } },
        { inviteeKey, { bahamut::world::WorldClientChannel::Zone, kInviteeId } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;

    const bahamut::world::WorldBackendSessionPlan sessionEnd = bahamut::world::HandleWorldPeerDisconnect(
        inviteeKey, registry, peerSessions, peerChannels, pending, activity);

    CHECK(sessionEnd.backendSend.has_value());
    CHECK(pending.count(inviteeKey) == 0);
    REQUIRE(pending.count(inviterKey) == 1);
    const bahamut::world::DeferredBackendClientResponse& queued = pending.at(inviterKey);
    CHECK(queued.sessionId == kInviterId);
    REQUIRE(queued.backendClientSends.size() == 1);
    CHECK(queued.backendClientSends[0].GameOpcode() ==
          static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::DeleteGroup));
    CHECK(queued.backendClientSends[0].header.targetId == kInviterId);
}

TEST_CASE("party invitation lifetime follows final authenticated peer teardown", "[world][party][world-peer]")
{
    const auto                                 routes = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartDisconnectZoneSession(registry, routes, 4200);
    StartDisconnectZoneSession(registry, routes, 4300);
    const auto offer = registry.ApplyBackendPartyInvite({ 4200, 1, "", 4300 });
    REQUIRE(offer.Succeeded());
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { "inviter-zone", 4200 }, { "inviter-chat", 4200 }, { "invitee-zone", 4300 }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers = {
        { "inviter-zone", { bahamut::world::WorldClientChannel::Zone, 4200 } },
        { "inviter-chat", { bahamut::world::WorldClientChannel::Chat, 4200 } },
        { "invitee-zone", { bahamut::world::WorldClientChannel::Zone, 4300 } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    CHECK_FALSE(bahamut::world::HandleWorldPeerDisconnect(
                    "inviter-chat", registry, sessions, peers, pending, activity)
                    .backendSend.has_value());
    CHECK(registry.GetZoneSession(4200) != nullptr);
    CHECK(pending.empty());

    SECTION("current invitation accepts while the zone sibling remains live")
    {
        const auto accepted = bahamut::tests::harness::CompletePartyInvite(registry, { 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        REQUIRE(accepted.Succeeded());
        CHECK_FALSE(accepted.backendSends.empty());
        CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 2);
    }
    SECTION("final inviter departure clears outgoing invitation")
    {
        CHECK(bahamut::world::HandleWorldPeerDisconnect(
                  "inviter-zone", registry, sessions, peers, pending, activity)
                  .backendSend.has_value());
        REQUIRE(pending.contains("invitee-zone"));
        REQUIRE(pending.at("invitee-zone").backendClientSends.size() == 1);
        CHECK(pending.at("invitee-zone").backendClientSends[0].GameOpcode() ==
              static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::DeleteGroup));
        CHECK_FALSE(registry.ApplyBackendGroupInviteResult({ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
        CHECK(registry.GetPartySnapshot(4300)->memberActorIds.size() == 1);
    }
}

TEST_CASE("final world peer publishes party presence after either sibling close order", "[world][party][world-peer]")
{
    const auto                                 routes = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartDisconnectZoneSession(registry, routes, 4200);
    StartDisconnectZoneSession(registry, routes, 4300);
    registry.SetSessionName(4200, "Departing");
    registry.SetSessionName(4300, "Survivor");
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4300 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    const auto original = registry.GetPartySnapshot(4200);
    REQUIRE(original.has_value());
    std::unordered_map<std::string, std::uint32_t> sessions = {
        { "depart-zone", 4200 }, { "depart-chat", 4200 }, { "survivor-zone", 4300 }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers = {
        { "depart-zone", { bahamut::world::WorldClientChannel::Zone, 4200 } },
        { "depart-chat", { bahamut::world::WorldClientChannel::Chat, 4200 } },
        { "survivor-zone", { bahamut::world::WorldClientChannel::Zone, 4300 } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    std::string                                                                    first;
    std::string                                                                    final;
    SECTION("zone closes first")
    {
        first = "depart-zone";
        final = "depart-chat";
    }
    SECTION("chat closes first")
    {
        first = "depart-chat";
        final = "depart-zone";
    }
    const auto sibling = bahamut::world::HandleWorldPeerDisconnect(first, registry, sessions, peers, pending, activity);
    CHECK_FALSE(sibling.backendSend.has_value());
    CHECK(sibling.backendSends.empty());
    CHECK(sibling.clientPacketSends.empty());
    CHECK(pending.empty());
    CHECK(registry.GetZoneSession(4200) != nullptr);
    CHECK(registry.GetPartySnapshot(4200)->leaderActorId == 4200);

    const auto departure = bahamut::world::HandleWorldPeerDisconnect(final, registry, sessions, peers, pending, activity);
    REQUIRE(departure.backendSend.has_value());
    REQUIRE(std::holds_alternative<bahamut::ipc::SessionEnd>(departure.backendSend->message));
    CHECK(std::get<bahamut::ipc::SessionEnd>(departure.backendSend->message).sessionId == 4200);
    REQUIRE(departure.backendSends.size() == 1);
    const auto* sync = std::get_if<bahamut::ipc::PartySync>(&departure.backendSends[0].message);
    REQUIRE(sync != nullptr);
    CHECK(sync->sessionId == 4300);
    CHECK(sync->ownerActorId == 4300);
    CHECK(sync->partyGroupId == original->groupId);
    CHECK(sync->memberActorIds == original->memberActorIds);
    REQUIRE(departure.clientPacketSends.size() == 5);
    REQUIRE(pending.size() == 1);
    REQUIRE(pending.contains("survivor-zone"));
    REQUIRE(pending.at("survivor-zone").backendClientSends.size() == 5);
    for (const auto& packet : pending.at("survivor-zone").backendClientSends)
    {
        CHECK(packet.header.targetId == 4300);
    }
    const auto& rows = pending.at("survivor-zone").backendClientSends[2];
    REQUIRE(rows.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupMembersX08));
    bahamut::protocol::ByteReader recipient(std::span<const std::uint8_t>(rows.payload).subspan(0x10));
    bahamut::protocol::ByteReader departed(std::span<const std::uint8_t>(rows.payload).subspan(0x40));
    CHECK(recipient.ReadUInt32() == 4300);
    CHECK(departed.ReadUInt32() == 4200);
    CHECK(rows.payload[0x1D] == 1);
    CHECK(rows.payload[0x4D] == 0);
    const auto& header = pending.at("survivor-zone").backendClientSends[0];
    CHECK(registry.GetZoneSession(4300)->partyEntryToken == bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(header));
    CHECK(registry.GetZoneSession(4200) == nullptr);
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == original->memberActorIds);
    CHECK(registry.GetSessionName(4200) == "Departing");
    const auto repeated = bahamut::world::HandleWorldPeerDisconnect(final, registry, sessions, peers, pending, activity);
    CHECK_FALSE(repeated.backendSend.has_value());
    CHECK(repeated.backendSends.empty());
    CHECK(pending.at("survivor-zone").backendClientSends.size() == 5);
}

TEST_CASE("dead map teardown publishes surviving party linkshell and invite output", "[world][party][linkshell][world-peer]")
{
    const auto                                           routes = MakeDisconnectRouteTable();
    const bahamut::ZoneEndpoint                          deadEndpoint{ "127.0.0.1", 1989 };
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(repository.db,
                                          { 0x200, "Retained Shell", 0x1234, 4200 },
                                          { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
                                            { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartDisconnectZoneSession(registry, routes, 4200, 193);
    StartDisconnectZoneSession(registry, routes, 4300, 184);
    StartDisconnectZoneSession(registry, routes, 4400, 184);
    StartDisconnectZoneSession(registry, routes, 4500, 166);
    registry.SetSessionName(4200, "Dead Map Member");
    registry.SetSessionName(4300, "Survivor");
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4300 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4400 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { 4400, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    for (std::uint32_t id : { 4200U, 4300U })
    {
        const auto login = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), id, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
        REQUIRE(login.has_value());
        REQUIRE(registry.BuildLoginReplayPlan(id, *login).Succeeded());
    }
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4500 }).Succeeded());
    const auto group = registry.GetPartySnapshot(4200);
    REQUIRE(group.has_value());
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers = {
        { "dead-zone", { bahamut::world::WorldClientChannel::Zone, 4200 } },
        { "live-first", { bahamut::world::WorldClientChannel::Zone, 4300 } },
        { "live-second", { bahamut::world::WorldClientChannel::Zone, 4400 } },
        { "invitee", { bahamut::world::WorldClientChannel::Zone, 4500 } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    const auto                                                                     wrongRoute = bahamut::world::HandleDeadMapSessionDisconnect(4300, deadEndpoint, registry, peers, pending);
    CHECK(wrongRoute.backendSends.empty());
    CHECK(wrongRoute.clientPacketSends.empty());
    CHECK(registry.GetZoneSession(4300) != nullptr);
    const auto unknown = bahamut::world::HandleDeadMapSessionDisconnect(4999, deadEndpoint, registry, peers, pending);
    CHECK(unknown.backendSends.empty());
    CHECK(pending.empty());

    const auto departure = bahamut::world::HandleDeadMapSessionDisconnect(4200, deadEndpoint, registry, peers, pending);
    REQUIRE(departure.Succeeded());
    CHECK_FALSE(departure.backendSend.has_value());
    REQUIRE(departure.backendSends.size() == 1);
    CHECK(departure.backendSends[0].target != deadEndpoint);
    const auto* sync = std::get_if<bahamut::ipc::PartySync>(&departure.backendSends[0].message);
    REQUIRE(sync != nullptr);
    CHECK(sync->partyGroupId == group->groupId);
    CHECK(sync->ownerActorId == 4300);
    CHECK(sync->memberActorIds == group->memberActorIds);
    REQUIRE(pending.size() == 3);
    CHECK_FALSE(pending.contains("dead-zone"));
    REQUIRE(pending.at("live-first").backendClientSends.size() == 10);
    REQUIRE(pending.at("live-second").backendClientSends.size() == 5);
    REQUIRE(pending.at("invitee").backendClientSends.size() == 1);
    CHECK(pending.at("invitee").backendClientSends[0].GameOpcode() ==
          static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::DeleteGroup));
    for (const std::size_t index : { std::size_t{ 2 }, std::size_t{ 7 } })
    {
        const auto& rows = pending.at("live-first").backendClientSends[index];
        REQUIRE(rows.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupMembersX08));
        const std::size_t             departedOffset = index == 2 ? 0x40 : 0x10;
        const std::size_t             survivorOffset = index == 2 ? 0x10 : 0x40;
        bahamut::protocol::ByteReader departed(std::span<const std::uint8_t>(rows.payload).subspan(departedOffset));
        CHECK(departed.ReadUInt32() == 4200);
        CHECK(rows.payload[survivorOffset + 0x0D] == 1);
        CHECK(rows.payload[departedOffset + 0x0D] == 0);
        const std::string name = "Dead Map Member";
        CHECK(std::equal(name.begin(), name.end(), rows.payload.begin() + departedOffset + 0x0E));
    }
    CHECK_FALSE(registry.ApplyBackendGroupInviteResult({ 4500, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    CHECK(registry.GetZoneSession(4200) == nullptr);
    CHECK(registry.GetPartySnapshot(4200)->groupId == group->groupId);
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == group->memberActorIds);
    const auto repeated = bahamut::world::HandleDeadMapSessionDisconnect(4200, deadEndpoint, registry, peers, pending);
    CHECK(repeated.backendSends.empty());
    CHECK(pending.at("live-first").backendClientSends.size() == 10);
}

TEST_CASE("dead map sweep filters routes still awaiting their departure transition", "[world][party][world-peer]")
{
    const auto                                 routes = MakeDisconnectRouteTable();
    const bahamut::ZoneEndpoint                deadEndpoint{ "127.0.0.1", 1989 };
    bahamut::world::WorldClientSessionRegistry registry;
    StartDisconnectZoneSession(registry, routes, 4200, 193);
    StartDisconnectZoneSession(registry, routes, 4300, 193);
    StartDisconnectZoneSession(registry, routes, 4400, 184);
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4300 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4400 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { 4400, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    const auto group = registry.GetPartySnapshot(4200);
    REQUIRE(group.has_value());
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers = {
        { "dead-first", { bahamut::world::WorldClientChannel::Zone, 4200 } },
        { "dead-second", { bahamut::world::WorldClientChannel::Zone, 4300 } },
        { "survivor", { bahamut::world::WorldClientChannel::Zone, 4400 } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    const auto                                                                     routed = registry.SessionIdsRoutedTo(deadEndpoint);
    REQUIRE(routed.size() == 2);
    for (std::uint32_t departingId : routed)
    {
        const auto departure = bahamut::world::HandleDeadMapSessionDisconnect(departingId, deadEndpoint, registry, peers, pending);
        REQUIRE(departure.backendSends.size() == 1);
        CHECK_FALSE(departure.backendSend.has_value());
        CHECK(departure.backendSends[0].target != deadEndpoint);
        CHECK(std::all_of(departure.clientPacketSends.begin(), departure.clientPacketSends.end(), [](const auto& send)
                          {
                              return send.targetSessionId == 4400;
                          }));
    }
    REQUIRE(pending.size() == 1);
    REQUIRE(pending.at("survivor").backendClientSends.size() == 10);
    const auto& finalRows = pending.at("survivor").backendClientSends[7];
    REQUIRE(finalRows.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupMembersX08));
    CHECK(finalRows.payload[0x1D] == 1);
    CHECK(finalRows.payload[0x4D] == 0);
    CHECK(finalRows.payload[0x7D] == 0);
    CHECK(registry.GetPartySnapshot(4400)->leaderActorId == 4400);
    CHECK(registry.GetPartySnapshot(4400)->groupId == group->groupId);
    CHECK(registry.GetPartySnapshot(4400)->memberActorIds == group->memberActorIds);
    CHECK(registry.GetZoneSession(4200) == nullptr);
    CHECK(registry.GetZoneSession(4300) == nullptr);
}

TEST_CASE("World IPC closure cleans only its captured incarnation", "[world][world-peer]")
{
    using namespace bahamut::ipc;
    using namespace bahamut::world;
    std::uint64_t          now = 1000;
    const Ipp              peer(ParseIp("127.0.0.1").value(), 1989);
    const std::vector<Ipp> configured{ peer };
    IpcTransport           transport({}, true, {}, [&]
                                     {
                               return now;
                                     });
    REQUIRE(transport.ConfigurePeer(peer));
    bahamut::crypto::IpcNonceGenerator nonces([value = std::uint8_t{ 3 }](std::span<std::uint8_t> bytes) mutable
                                              {
                                                  std::fill(bytes.begin(), bytes.end(), 0);
                                                  bytes.front() = value++;
                                                  return true;
                                              });
    Channel                            channel(transport);
    IpcPeer                            peers(IpcPeer::Role::World, channel, configured, std::move(nonces));
    auto                               nonce = [](std::uint8_t value)
    {
        PeerNonce result{};
        result[0] = value;
        return result;
    };
    auto bootstrap = [](AnyMessage message)
    {
        return IpcEnvelope{ { MessageScope::Bootstrap }, std::move(message) };
    };
    auto flush = [&]
    {
        static_cast<void>(transport.FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                                  {
                                                      return SendResult::Accepted;
                                                  }));
        peers.Tick(now);
    };
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerHello{ nonce(2) }), now));
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerReady{ nonce(2), nonce(3) }), now));
    flush();
    REQUIRE(peers.IsCurrent(peer, nonce(3)));
    IpcServer server(channel);
    REQUIRE(server.BindAssociation(peers, peer));

    const auto                 routes = MakeDisconnectRouteTable();
    WorldClientSessionRegistry registry;
    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce(3));
    StartDisconnectZoneSession(registry, routes, 4200);
    StartDisconnectZoneSession(registry, routes, 4300, 184);
    const IpcScope first{ MessageScope::Session, 4200, registry.GetZoneSession(4200)->registrationGeneration, 1, nonce(3) };
    REQUIRE(server.BindSession(peer, first));
    std::unordered_map<std::string, std::uint32_t>    sessions{ { "dead", 4200 }, { "other", 4300 } };
    std::unordered_map<std::string, WorldPeerChannel> channels{
        { "dead", { WorldClientChannel::Zone, 4200 } }, { "other", { WorldClientChannel::Zone, 4300 } }
    };
    std::unordered_map<std::string, DeferredBackendClientResponse> pending;
    pending["dead"].pendingBurstReplies  = 1;
    pending["other"].pendingBurstReplies = 2;
    WorldIpcContext context{ registry, routes, sessions, channels, pending };
    // Matching Ready closes P1, but cannot install P2 until this actual owner runs.
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerHello{ nonce(9) }), now));
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerReady{ nonce(9), nonce(4) }), now));
    const auto fault = peers.Closure(peer);
    REQUIRE(fault);
    flush();
    CHECK_FALSE(peers.Current(peer));
    std::vector<std::string> closed;
    const auto               close = [&](const std::string& key)
    {
        closed.push_back(key);
    };
    const auto dispatch = [](std::span<const BackendSend>)
    {
    };
    REQUIRE(server.CloseAssociation(context, peers, *fault, close, dispatch));
    REQUIRE(closed == std::vector<std::string>{ "dead" });
    CHECK_FALSE(pending.contains("dead"));
    CHECK(pending.at("other").pendingBurstReplies == 2);
    CHECK(registry.GetZoneSession(4200) == nullptr);
    CHECK(registry.GetZoneSession(4300) != nullptr);
    peers.Tick(now);
    flush();
    REQUIRE(peers.IsCurrent(peer, nonce(4)));
    REQUIRE(server.BindAssociation(peers, peer));

    // A restarted registration reuses G/A; P still fences its pending replies and teardown.
    WorldClientSessionRegistry replacement;
    replacement.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce(4));
    StartDisconnectZoneSession(replacement, routes, 4200);
    REQUIRE(replacement.CaptureIpcPeerScope({ "127.0.0.1", 1989 }).peerIncarnation == nonce(4));
    REQUIRE(replacement.GetZoneSession(4200)->registrationGeneration == first.worldRegistrationGeneration);
    auto second            = first;
    second.peerIncarnation = nonce(4);
    REQUIRE(server.BindSession(peer, second));
    sessions["replacement"]                    = 4200;
    channels["replacement"]                    = { WorldClientChannel::Zone, 4200 };
    pending["replacement"].pendingBurstReplies = 5;
    pending["replacement"].scope               = second;
    pending["replacement"].sessionId           = second.sessionId;
    WorldIpcContext current{ replacement, routes, sessions, channels, pending };
    CHECK_FALSE(server.CloseAssociation(current, peers, *fault, close, dispatch));
    CHECK(pending.at("replacement").pendingBurstReplies == 5);
    CHECK(replacement.GetZoneSession(4200) != nullptr);
    CHECK(peers.IsCurrent(peer, nonce(4)));
    const auto deliver = [&](const Ipp& source, const IpcEnvelope& envelope)
    {
        server.HandleMessage_ClientBoundPackets(source, std::get<ClientBoundPackets>(envelope.message));
        return true;
    };
    CHECK_FALSE(server.ProcessValidatedEnvelope(current, peers, peer, { first, ClientBoundPackets{ 4200, {}, false } }, now, deliver));
    CHECK(pending.at("replacement").pendingBurstReplies == 5);
    REQUIRE(server.ProcessValidatedEnvelope(current, peers, peer, { second, ClientBoundPackets{ 4200, {}, false } }, now, deliver));
    CHECK(pending.at("replacement").pendingBurstReplies == 4);
}
