#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "client_session.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/world_linkshell_harness.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "route/session_handoff.h"
#include "world/world_peer.h"
#include "zone/zone_record.h"

namespace
{

bahamut::ipc::WorldRequestZoneChange IdentifiedZoneRequest(const bahamut::world::WorldClientSessionRegistry& registry, bahamut::ipc::WorldRequestZoneChange request)
{
    static std::uint64_t nextId = 1;
    request.requestId           = { 1, nextId++ };
    if (const auto* session = registry.GetZoneSession(request.sessionId))
    {
        request.worldRegistrationGeneration = session->registrationGeneration;
    }
    return request;
}

bahamut::ipc::SessionEndConfirm ConfirmPlannedSessionEnd(
    const bahamut::world::WorldBackendSessionPlan& plan)
{
    REQUIRE(plan.backendSend.has_value());
    const auto* end = std::get_if<bahamut::ipc::SessionEnd>(&plan.backendSend->message);
    REQUIRE(end != nullptr);
    return { end->sessionId, 0, end->destination.destinationZoneId, end->worldRegistrationGeneration, end->airshipTransfer, end->requestId };
}

bahamut::world::RouteTable MakeRouteTable()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 166, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };

    bahamut::world::RouteTableBuildResult result = bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

bahamut::ipc::ZoneTransferDestination MakeDestination(std::uint32_t zoneId)
{
    return bahamut::ipc::ZoneTransferDestination{
        zoneId,
        1,
        1.0F,
        2.0F,
        3.0F,
        4.0F
    };
}

TEST_CASE("World handoff allocates attachment identity only for a new Begin", "[world][session-handoff]")
{
    using namespace bahamut::world;
    const auto   routes = MakeRouteTable();
    WorldSession session{ 4200, 193 };
    session.registrationGeneration = 7;
    bahamut::ipc::PeerNonce firstPeer{};
    firstPeer[0]            = 3;
    auto secondPeer         = firstPeer;
    secondPeer[0]           = 4;
    session.ipcAssociations = { { { "127.0.0.1", 1989 }, firstPeer }, { { "127.0.0.2", 1989 }, secondPeer } };
    const auto first        = PlanInitialSessionBegin(session, routes, true);
    REQUIRE(first.send);
    CHECK(first.send->scope.attachmentGeneration == 1);
    CHECK(first.send->scope.worldRegistrationGeneration == 7);
    CHECK(first.send->scope.peerIncarnation == firstPeer);
    CHECK(session.nextAttachmentGeneration == 2);

    REQUIRE(PlanZoneServerChange(session, routes, MakeDestination(166)).Succeeded());
    CHECK(session.attachmentScope == first.send->scope);
    const auto end = PlanZoneServerChange(session, routes, MakeDestination(184));
    REQUIRE(end.send);
    CHECK(end.send->scope == first.send->scope);
    const auto second = ApplySessionEndConfirm(session, routes, { 4200, 0, 184, 7 });
    REQUIRE(second.send);
    CHECK(second.send->scope.attachmentGeneration == 2);
    CHECK(second.send->scope.peerIncarnation == secondPeer);
    REQUIRE(PlanZoneServerChange(session, routes, MakeDestination(193)).send);
    const auto third = ApplySessionEndConfirm(session, routes, { 4200, 0, 193, 7 });
    REQUIRE(third.send);
    CHECK(third.send->scope.attachmentGeneration == 3);
    CHECK(third.send->scope.peerIncarnation == firstPeer);
    CHECK(third.send->scope.worldRegistrationGeneration == 7);
    CHECK_FALSE(session.attachmentConfirmed);

    session.nextAttachmentGeneration = std::numeric_limits<std::uint64_t>::max();
    const auto last                  = PlanInitialSessionBegin(session, routes, false);
    REQUIRE(last.send);
    CHECK(last.send->scope.attachmentGeneration == std::numeric_limits<std::uint64_t>::max());
    CHECK(PlanInitialSessionBegin(session, routes, false).error == SessionHandoffError::IdentityExhausted);
}

TEST_CASE("Session handoff plans an initial Begin with the login flag to the owning endpoint", "[world][session-handoff]")
{
    bahamut::world::RouteTable   routeTable = MakeRouteTable();
    bahamut::world::WorldSession session{ 0x100, 193 };

    bahamut::world::SessionHandoffPlan plan = bahamut::world::PlanInitialSessionBegin(session, routeTable, true);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.send.has_value()), "initial session begin should plan a backend send");

    const bahamut::ipc::SessionBegin& sent = std::get<bahamut::ipc::SessionBegin>(plan.send->message);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::SessionHandoffAction::SendSessionBegin, "initial session should send session begin");
    BAHAMUT_REQUIRE((plan.send->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "initial session should target owning endpoint");
    BAHAMUT_REQUIRE((session.currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "initial session should store current route");
    BAHAMUT_REQUIRE(sent.isLogin, "initial session begin should carry login flag");
    BAHAMUT_REQUIRE(sent.sessionId == 0x100, "initial session begin should carry the session id");
}

TEST_CASE("Session handoff same-endpoint zone change sends no backend packet", "[world][session-handoff]")
{
    bahamut::world::RouteTable   routeTable = MakeRouteTable();
    bahamut::world::WorldSession session{ 0x100, 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } };

    bahamut::ipc::ZoneTransferDestination destination = MakeDestination(166);
    destination.destinationX                          = 10.000F;
    destination.destinationY                          = 20.000F;
    destination.destinationZ                          = 30.000F;
    destination.destinationRot                        = 1.000F;

    bahamut::world::SessionHandoffPlan plan = bahamut::world::PlanZoneServerChange(session, routeTable, destination);

    BAHAMUT_REQUIRE(plan.Succeeded(), "same-endpoint zone change should succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::SessionHandoffAction::None, "same-endpoint zone change should not send backend packet");
    BAHAMUT_REQUIRE(!plan.send.has_value(), "same-endpoint zone change should have no backend send");
    BAHAMUT_REQUIRE(session.currentZoneId == 166, "same-endpoint zone change should update current zone");
    BAHAMUT_REQUIRE(!session.pendingRoute.has_value(), "same-endpoint zone change should not set pending route");
}

TEST_CASE("Session handoff cross-endpoint zone change sends SessionEnd to the old endpoint", "[world][session-handoff]")
{
    bahamut::world::RouteTable   routeTable = MakeRouteTable();
    bahamut::world::WorldSession session{ 0x100, 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } };

    bahamut::world::SessionHandoffPlan plan = bahamut::world::PlanZoneServerChange(session, routeTable, MakeDestination(184));
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.send.has_value()), "cross-endpoint zone change should send session end");

    const bahamut::ipc::SessionEnd& sent = std::get<bahamut::ipc::SessionEnd>(plan.send->message);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::SessionHandoffAction::SendSessionEnd, "cross-endpoint zone change should send session end");
    BAHAMUT_REQUIRE((plan.send->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "session end should target old endpoint");
    BAHAMUT_REQUIRE((session.pendingRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "cross-endpoint zone change should set pending route");
    BAHAMUT_REQUIRE(session.currentZoneId == 184, "cross-endpoint zone change should update destination zone");
    BAHAMUT_REQUIRE(sent.destination.destinationZoneId == 184, "session end packet should carry destination zone");
}

TEST_CASE("Session handoff SessionEndConfirm starts a new backend session at the destination", "[world][session-handoff]")
{
    bahamut::world::RouteTable   routeTable = MakeRouteTable();
    bahamut::world::WorldSession session{
        0x100,
        184,
        bahamut::ZoneEndpoint{ "127.0.0.1", 1989 },
        bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }
    };
    session.activeLinkshellCrest = 0x1234;

    bahamut::ipc::SessionEndConfirm    confirm{ 0x100, 0, 184 };
    bahamut::world::SessionHandoffPlan plan = bahamut::world::ApplySessionEndConfirm(session, routeTable, confirm);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.send.has_value()), "session end confirm should start new backend session");

    const bahamut::ipc::SessionBegin& sent = std::get<bahamut::ipc::SessionBegin>(plan.send->message);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::SessionHandoffAction::SendSessionBegin, "session end confirm should send session begin");
    BAHAMUT_REQUIRE((plan.send->target == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "new session begin should target destination endpoint");
    BAHAMUT_REQUIRE((session.currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "session route should switch to destination endpoint");
    BAHAMUT_REQUIRE(!session.pendingRoute.has_value(), "session pending route should clear after confirm");
    BAHAMUT_REQUIRE(!sent.isLogin, "handoff session begin should not carry login flag");
    BAHAMUT_REQUIRE(sent.activeLinkshellCrest == 0x1234, "handoff session begin should carry active linkshell crest");
}

TEST_CASE("Session handoff SessionEndConfirm completes a logout without a new backend packet", "[world][session-handoff]")
{
    bahamut::world::RouteTable   routeTable = MakeRouteTable();
    bahamut::world::WorldSession session{ 0x100, 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } };

    bahamut::ipc::SessionEndConfirm    confirm{ 0x100, 0, 0 };
    bahamut::world::SessionHandoffPlan plan = bahamut::world::ApplySessionEndConfirm(session, routeTable, confirm);

    BAHAMUT_REQUIRE(plan.Succeeded(), "logout confirm should succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::SessionHandoffAction::LogoutComplete, "logout confirm should mark logout complete");
    BAHAMUT_REQUIRE(!plan.send.has_value(), "logout confirm should not send new backend packet");
    BAHAMUT_REQUIRE(!session.currentRoute.has_value(), "logout confirm should clear current route");
}

TEST_CASE("Session handoff fails for a missing initial route", "[world][session-handoff]")
{
    bahamut::world::RouteTable   routeTable = MakeRouteTable();
    bahamut::world::WorldSession session{ 0x100, 999 };

    bahamut::world::SessionHandoffPlan plan = bahamut::world::PlanInitialSessionBegin(session, routeTable, true);
    BAHAMUT_REQUIRE(!plan.Succeeded(), "missing initial route should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::SessionHandoffError::MissingRoute, "missing initial route should report missing route");
}

TEST_CASE("Session handoff keeps rejected airship transfers bounded", "[world][session-handoff]")
{
    bahamut::world::RouteTable   routeTable = MakeRouteTable();
    bahamut::world::WorldSession session{ 0x100, 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } };
    const auto                   transfer = [](std::uint64_t operation)
    {
        return bahamut::ipc::AirshipTransferContext{ 0x100, 1, 0, 1, operation, 0 };
    };

    // Same-endpoint destinations refuse airship travel; each refusal uses a fresh operation.
    for (std::uint64_t operation = 1; operation <= 8; ++operation)
    {
        const auto plan = bahamut::world::PlanZoneServerChange(session, routeTable, MakeDestination(166), transfer(operation));
        BAHAMUT_REQUIRE(plan.error == bahamut::world::SessionHandoffError::AirshipRejected, "same-endpoint airship travel should be rejected");
    }
    BAHAMUT_REQUIRE(session.rejectedAirshipTransfers.size() == 8, "rejected airship contexts should fill the bound");

    // A full list fails closed: a new context is refused unrecorded and no old context is forgotten.
    const auto overflow = bahamut::world::PlanZoneServerChange(session, routeTable, MakeDestination(184), transfer(9));
    BAHAMUT_REQUIRE(overflow.error == bahamut::world::SessionHandoffError::AirshipRejected, "a full rejection list should refuse new airship travel");
    BAHAMUT_REQUIRE(session.rejectedAirshipTransfers.size() == 8, "a refused overflow context should not grow the list");
    const auto replay = bahamut::world::PlanZoneServerChange(session, routeTable, MakeDestination(184), transfer(1));
    BAHAMUT_REQUIRE(replay.error == bahamut::world::SessionHandoffError::AirshipRejected, "the oldest rejected context should stay rejected");
    BAHAMUT_REQUIRE(!session.pendingRoute.has_value(), "a rejected context should not start a handoff");
}

std::optional<bahamut::protocol::SubPacket> MakeSessionIdSubPacket(std::uint32_t sessionId)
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

void StartZoneSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId,
    std::uint32_t                               zoneId)
{
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routeTable);
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(sessionId);
    BAHAMUT_REQUIRE(sessionFrame.has_value(), "backend registry setup session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        zoneId,
        routeTable);

    BAHAMUT_REQUIRE(plan.Succeeded(), "backend registry setup zone session-ID frame should succeed");
}

TEST_CASE("Session handoff backend SessionBeginConfirm is handled and reported confirmed", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendSessionBeginConfirm(bahamut::ipc::SessionBeginConfirm{ 4200, 0 });

    BAHAMUT_REQUIRE(plan.Succeeded(), "backend session begin confirm should process");
    BAHAMUT_REQUIRE(plan.sessionId == 4200, "backend session begin confirm should preserve session id");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SessionBeginConfirmed, "backend session begin confirm should report confirmed action");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "backend session begin confirm should not send another backend packet");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "backend session begin confirm should keep zone session");
}

TEST_CASE("Session handoff backend same-endpoint zone change updates the session locally", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, bahamut::ipc::WorldRequestZoneChange{ 4200, MakeDestination(166) }),
                                                    routeTable);
    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);

    BAHAMUT_REQUIRE(plan.Succeeded(), "backend same-endpoint zone request should process");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SameEndpointZoneChange, "backend same-endpoint request should stay local");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "backend same-endpoint request should not send backend packet");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == 166), "backend same-endpoint request should update current zone");
    BAHAMUT_REQUIRE((session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "backend same-endpoint request should keep current route");
}

TEST_CASE("Session handoff backend cross-endpoint zone change sends SessionEnd and stores a pending route", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, bahamut::ipc::WorldRequestZoneChange{ 4200, MakeDestination(184) }),
                                                    routeTable);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.backendSend.has_value()), "backend cross-endpoint zone request should send one backend packet");

    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);
    const bahamut::ipc::SessionEnd&     sent    = std::get<bahamut::ipc::SessionEnd>(plan.backendSend->message);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd, "backend cross-endpoint request should report send session end");
    BAHAMUT_REQUIRE((plan.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "backend cross-endpoint session end should target old map endpoint");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == 184), "backend cross-endpoint request should update destination zone");
    BAHAMUT_REQUIRE((session->pendingRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "backend cross-endpoint request should store pending route");
    BAHAMUT_REQUIRE(sent.destination.destinationZoneId == 184, "backend cross-endpoint send should carry destination zone");
}

TEST_CASE("Session handoff backend SessionEndConfirm starts the destination session with the active crest", "[world][session-handoff]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut", 4, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    registry.SetSessionName(4200, "Founder");
    REQUIRE(registry.ApplyBackendLinkshellChange({ 4200, "Bahamut" }).Succeeded());
    const bahamut::world::WorldSession* active = registry.GetZoneSession(4200);
    BAHAMUT_REQUIRE((active != nullptr && active->activeLinkshellCrest == 4), "active linkshell change should publish the current crest");
    REQUIRE(registry.ApplyBackendModifyLinkshell({ 4200, "Bahamut", 1, "", 7, 0, 0xA1, 0xB2 }).Succeeded());
    active = registry.GetZoneSession(4200);
    BAHAMUT_REQUIRE((active != nullptr && active->activeLinkshellCrest == 7), "active linkshell modify should refresh the current crest");

    bahamut::world::WorldBackendSessionPlan requestPlan =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, bahamut::ipc::WorldRequestZoneChange{ 4200, MakeDestination(184) }),
                                                    routeTable);
    BAHAMUT_REQUIRE(requestPlan.Succeeded(), "backend confirm setup request should process");

    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendSessionEndConfirm(ConfirmPlannedSessionEnd(requestPlan), routeTable);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.backendSend.has_value()), "backend session end confirm should send one backend packet");

    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);
    const bahamut::ipc::SessionBegin&   sent    = std::get<bahamut::ipc::SessionBegin>(plan.backendSend->message);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin, "backend session end confirm should report send session begin");
    BAHAMUT_REQUIRE((plan.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "backend destination begin should target new map endpoint");
    BAHAMUT_REQUIRE((session != nullptr && session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "backend session end confirm should update current route");
    BAHAMUT_REQUIRE((session != nullptr && !session->pendingRoute.has_value()), "backend session end confirm should clear pending route");
    BAHAMUT_REQUIRE(!sent.isLogin, "backend destination begin should not carry login flag");
    BAHAMUT_REQUIRE(sent.activeLinkshellCrest == 7, "backend destination begin should carry the modified active crest");

    REQUIRE(registry.ApplyBackendSessionBeginConfirm({ sent.sessionId, 0, sent.airshipTransfer, sent.requestId }).Succeeded());
    REQUIRE(registry.ApplyBackendLinkshellLeave({ 4200, false, "Bahamut", "" }).Succeeded());
    active = registry.GetZoneSession(4200);
    BAHAMUT_REQUIRE((active != nullptr && active->activeLinkshellCrest == 0), "active linkshell leave should clear the current crest");
    const bahamut::world::WorldBackendSessionPlan secondRequest =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, bahamut::ipc::WorldRequestZoneChange{ 4200, MakeDestination(193) }),
                                                    routeTable);
    BAHAMUT_REQUIRE(secondRequest.Succeeded(), "zero crest handoff setup should process");
    const bahamut::world::WorldBackendSessionPlan secondPlan =
        registry.ApplyBackendSessionEndConfirm(
            ConfirmPlannedSessionEnd(secondRequest),
            routeTable);
    BAHAMUT_REQUIRE((secondPlan.Succeeded() && secondPlan.backendSend.has_value()), "zero crest handoff should send a destination begin");
    const bahamut::ipc::SessionBegin& secondSent =
        std::get<bahamut::ipc::SessionBegin>(secondPlan.backendSend->message);
    BAHAMUT_REQUIRE(secondSent.worldRegistrationGeneration == registry.GetZoneSession(4200)->registrationGeneration, "destination Begin should retain the World registration identity");
    BAHAMUT_REQUIRE((secondPlan.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin && registry.GetZoneSession(4200)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "zero crest handoff should actually advance the destination route");
    BAHAMUT_REQUIRE(secondSent.activeLinkshellCrest == 0, "cleared active linkshell should send a zero destination crest");
}

TEST_CASE("Session handoff backend final disconnect makes a late logout confirm inert", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    const auto chatSessionFrame = MakeSessionIdSubPacket(4200);
    BAHAMUT_REQUIRE(chatSessionFrame.has_value(), "final disconnect chat session-ID frame should build");
    const auto chatPlan = registry.ApplySessionId(
        *chatSessionFrame, bahamut::protocol::ConnectionType::Chat, 0, routeTable);
    BAHAMUT_REQUIRE(chatPlan.Succeeded(), "final disconnect chat session-ID frame should succeed");

    const std::string                              zonePeer = "192.0.2.41:60000";
    const std::string                              chatPeer = "192.0.2.41:60001";
    std::unordered_map<std::string, std::uint32_t> peerSessions{
        { zonePeer, 4200 }, { chatPeer, 4200 }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels{
        { zonePeer, { bahamut::world::WorldClientChannel::Zone, 4200 } },
        { chatPeer, { bahamut::world::WorldClientChannel::Chat, 4200 } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    const auto                                                                     siblingClose = bahamut::world::HandleWorldPeerDisconnect(
        zonePeer, registry, peerSessions, peerChannels, pending, activity);
    BAHAMUT_REQUIRE((!siblingClose.backendSend.has_value() && siblingClose.backendSends.empty() && siblingClose.clientPacketSends.empty()), "a remaining sibling should prevent backend teardown");
    BAHAMUT_REQUIRE((registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200) && registry.Contains(bahamut::world::WorldClientChannel::Chat, 4200)), "a sibling close should retain live registration");
    const auto teardown = bahamut::world::HandleWorldPeerDisconnect(
        chatPeer, registry, peerSessions, peerChannels, pending, activity);
    BAHAMUT_REQUIRE((teardown.backendSend.has_value() && std::holds_alternative<bahamut::ipc::SessionEnd>(teardown.backendSend->message)), "final peer teardown should produce typed SessionEnd");
    BAHAMUT_REQUIRE((!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200) && !registry.Contains(bahamut::world::WorldClientChannel::Chat, 4200)), "final peer teardown should erase World before confirmation");
    const auto end = std::get<bahamut::ipc::SessionEnd>(teardown.backendSend->message);
    BAHAMUT_REQUIRE((end.sessionId == 4200 && end.destination.destinationZoneId == 0 && end.worldRegistrationGeneration != 0), "final peer teardown should target logout for its own session");
    const auto confirm = registry.ApplyBackendSessionEndConfirm(
        { end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration }, routeTable);
    BAHAMUT_REQUIRE(confirm.Succeeded(), "late final-teardown confirmation should succeed quietly");
    BAHAMUT_REQUIRE(confirm.action == bahamut::world::WorldBackendSessionAction::None, "late confirmation should perform no second teardown");
    BAHAMUT_REQUIRE((!confirm.backendSend.has_value() && confirm.backendSends.empty() && confirm.clientPacketSends.empty()), "late confirmation should publish no work");
    BAHAMUT_REQUIRE((peerSessions.empty() && peerChannels.empty()), "both closed peers should be ended");
}

TEST_CASE("Session handoff backend ordered zone change and confirm send End then Begin", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::world::WorldBackendSessionPlan first =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, bahamut::ipc::WorldRequestZoneChange{ 4200, MakeDestination(184) }),
                                                    routeTable);
    bahamut::world::WorldBackendSessionPlan second =
        registry.ApplyBackendSessionEndConfirm(ConfirmPlannedSessionEnd(first), routeTable);

    BAHAMUT_REQUIRE((first.Succeeded() && second.Succeeded()), "backend ordered sequence should process both calls");
    BAHAMUT_REQUIRE(first.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd, "backend ordered sequence should send session end first");
    BAHAMUT_REQUIRE(second.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin, "backend ordered sequence should send destination begin second");
    BAHAMUT_REQUIRE((first.backendSend.has_value() && second.backendSend.has_value()), "backend ordered sequence should emit two backend sends");
}

TEST_CASE("Session handoff backend failed generic Begin ends the session and keeps the owner retry", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    const auto requestPlan = registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, bahamut::ipc::WorldRequestZoneChange{ 4200, MakeDestination(184) }),
                                                                         routeTable);
    BAHAMUT_REQUIRE(requestPlan.Succeeded(), "failed Begin setup request should process");
    const auto arrival = registry.ApplyBackendSessionEndConfirm(ConfirmPlannedSessionEnd(requestPlan), routeTable);
    BAHAMUT_REQUIRE((arrival.Succeeded() && arrival.backendSend.has_value()), "failed Begin setup should send the destination Begin");
    const auto begin = std::get<bahamut::ipc::SessionBegin>(arrival.backendSend->message);

    const auto stale = registry.ApplyBackendSessionBeginConfirm({ 4200, 1, {}, { 0xBAD, 1 } });
    BAHAMUT_REQUIRE((stale.action == bahamut::world::WorldBackendSessionAction::None && !stale.backendSend.has_value()), "a failure for another request should not end the arrival");
    BAHAMUT_REQUIRE((registry.GetZoneSession(4200) != nullptr && registry.GetZoneSession(4200)->arrivingZoneRequest.has_value()), "a failure for another request should retain the arrival");

    const auto failed = registry.ApplyBackendSessionBeginConfirm({ 4200, 1, {}, begin.requestId });
    BAHAMUT_REQUIRE((failed.Succeeded() && failed.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd), "the exact generic failure should end the session");
    BAHAMUT_REQUIRE((failed.backendSend.has_value() && failed.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "the release End should target the destination map");
    const auto& release = std::get<bahamut::ipc::SessionEnd>(failed.backendSend->message);
    BAHAMUT_REQUIRE((release.requestId == begin.requestId && release.destination.destinationZoneId == 0 && release.worldRegistrationGeneration == begin.worldRegistrationGeneration), "the release End should carry the arriving request and registration");
    BAHAMUT_REQUIRE(registry.GetZoneSession(4200) == nullptr, "the failed arrival should leave no World session");

    const auto* owner = registry.GetRetiringMapOwner(4200);
    BAHAMUT_REQUIRE((owner != nullptr && owner->arrivingZoneRequest.has_value() && owner->zoneRequestSource.has_value()), "the destination writer should be retained for the End retry");
    const auto retries = registry.RetryRetiringMapOwners(bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }, std::chrono::steady_clock::now() + std::chrono::seconds(2));
    BAHAMUT_REQUIRE(retries.size() == 1, "the existing retiring-owner driver should retry the release End");
    BAHAMUT_REQUIRE(std::get<bahamut::ipc::SessionEnd>(retries[0].message).requestId == begin.requestId, "the retry should carry the arriving request");

    const auto done = registry.ApplyBackendSessionEndConfirm({ 4200, 0, 0, begin.worldRegistrationGeneration, {}, begin.requestId }, routeTable);
    BAHAMUT_REQUIRE((done.Succeeded() && done.backendSends.size() == 1), "the exact release confirmation should answer the source request");
    BAHAMUT_REQUIRE((done.backendSends[0].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "the answer should reach the source map");
    BAHAMUT_REQUIRE(registry.GetRetiringMapOwner(4200) == nullptr, "the confirmation should end the owner");
}

TEST_CASE("Session handoff backend request for a missing session is a quiet no-op", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendSessionEndConfirm(bahamut::ipc::SessionEndConfirm{ 4200, 0, 184 }, routeTable);

    BAHAMUT_REQUIRE(plan.Succeeded(), "backend missing session should be a quiet no-op");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldBackendSessionError::None, "backend missing session should report no error");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "backend missing session should not send backend packets");
}

TEST_CASE("Session handoff backend party invite for a missing session is rejected", "[world][session-handoff]")
{
    bahamut::world::WorldClientSessionRegistry registry;

    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendPartyInvite(bahamut::ipc::PartyInvite{ 4200, 1, "", 4300 });

    BAHAMUT_REQUIRE(!plan.Succeeded(), "backend party invite missing session should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldBackendSessionError::MissingSession, "backend party invite missing session should report missing session");
}

TEST_CASE("Session handoff backend party invite with an invalid command is rejected", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendPartyInvite(bahamut::ipc::PartyInvite{ 4200, 9, "", 0 });

    BAHAMUT_REQUIRE(!plan.Succeeded(), "backend party invite invalid command should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldBackendSessionError::InvalidPacket, "backend party invite invalid command should report invalid packet");
}

TEST_CASE("Session handoff backend party invite result emits a party sync", "[world][session-handoff]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    bahamut::world::WorldBackendSessionPlan invitePlan =
        registry.ApplyBackendPartyInvite(bahamut::ipc::PartyInvite{ 4200, 1, "", 4300 });
    bahamut::world::WorldBackendSessionPlan acceptPlan =
        bahamut::tests::harness::CompletePartyInvite(registry,
                                                     bahamut::ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });

    BAHAMUT_REQUIRE((invitePlan.Succeeded() && acceptPlan.Succeeded()), "backend party invite result should succeed");

    BAHAMUT_REQUIRE(acceptPlan.backendSends.size() == 1, "backend party invite result should emit one party sync for one route");

    const bahamut::ipc::PartySync& sync = std::get<bahamut::ipc::PartySync>(acceptPlan.backendSends.front().message);

    BAHAMUT_REQUIRE(invitePlan.action == bahamut::world::WorldBackendSessionAction::PartyInviteDispatched, "backend party invite should dispatch");
    BAHAMUT_REQUIRE(acceptPlan.action == bahamut::world::WorldBackendSessionAction::PartyInviteResultHandled, "backend party invite result should be handled");
    BAHAMUT_REQUIRE(sync.memberActorIds.size() == 2, "backend party invite result sync should include both members");
}

} // namespace
