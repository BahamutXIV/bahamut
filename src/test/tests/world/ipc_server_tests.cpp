#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "actor/static_actors.h"
#include "harness/event_packet_harness.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "ipc_server.h"

#include "client_session.h"
#include "common/db/fake_database.h"
#include "common/db/keyed_fake_database.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/loader.h"
#include "deferred_backend_response.h"
#include "fixtures/map_engine_test_access.h"
#include "group/world_group_id_allocator.h"
#include "ipc.h"
#include "ipp.h"
#include "ipp_message.h"
#include "net/tcp_listener.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x017e_group_members_end.h"
#include "protocol/game/s2c/0x018a_unknown_0x18a.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"
#include "route/character_zone.h"
#include "route/route_table.h"
#include "session_lifecycle.h"
#include "social/character_social.h"
#include "world/listener_handlers.h"
#include "world/world_packet_processor.h"
#include "world/world_peer.h"
#include "world/world_session_key.h"
#include "zmq/channel.h"
#include "zmq/zmq_service.h"
#include "zone/zone_record.h"

#include "harness/test_application.h"
#include "harness/test_char.h"
#include "harness/test_player.h"
#include "ipc_client.h"
#include "map_runtime.h"
#include "zone/zone_registry.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::world
{

struct WorldClientSessionRegistryTestAccess
{
    static WorldPartyManager& Parties(WorldClientSessionRegistry& registry)
    {
        return registry.partyManager_;
    }

    static void AdmitMember(WorldClientSessionRegistry& registry, std::uint32_t leader, std::uint32_t member)
    {
        auto&       manager  = registry.partyManager_;
        const auto* oldParty = manager.FindPartyForMember(member);
        REQUIRE(oldParty);
        REQUIRE(oldParty->memberActorIds == std::vector<std::uint32_t>{ member });
        manager.DeleteParty(oldParty->groupId);
        auto* party = manager.FindPartyForMember(leader);
        REQUIRE(party);
        REQUIRE(party->memberActorIds.size() < kPartyMemberLimit);
        party->memberActorIds.push_back(member);
        manager.playerPartyLookup_[member] = party->groupId;
    }

    static WorldRecruitmentPreparation Prepare(WorldClientSessionRegistry& registry, const WorldRecruitmentWork& work, RecruitmentTime now)
    {
        return registry.PrepareRecruitmentDecision(work, now);
    }

    static WorldBackendSessionPlan Cancel(WorldClientSessionRegistry& registry, const WorldRecruitmentCandidate& candidate, RecruitmentTime now)
    {
        return registry.CompleteRecruitmentDecision(candidate, false, false, false, now, registry.CaptureIpcScope(candidate.applicantActorId));
    }
};

} // namespace bahamut::world

using bahamut::tests::harness::BuildEventUpdatePacket;

namespace
{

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
    BAHAMUT_REQUIRE(sessionFrame.has_value(), "ipc server setup session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        zoneId,
        routeTable);

    BAHAMUT_REQUIRE(plan.Succeeded(), "ipc server setup zone session-ID frame should succeed");
    REQUIRE(registry.ApplyScopedSessionBeginConfirm(registry.CaptureIpcScope(sessionId), { sessionId, 0 }).Succeeded());
}

std::optional<std::vector<std::uint8_t>> MakeStream(
    const std::vector<bahamut::protocol::SubPacket>& packets)
{
    std::vector<std::uint8_t> stream;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(packet);
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        stream.insert(stream.end(), bytes->begin(), bytes->end());
    }

    return stream;
}

std::optional<bahamut::protocol::SubPacket> MakeTaggedRelayPacket(std::uint32_t sessionId, std::uint32_t tag)
{
    bahamut::protocol::ByteWriter payload(4);
    if (!payload.WriteUInt32(tag))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Pong),
        sessionId,
        payload.Bytes());
}

std::optional<std::uint32_t> ReadTaggedRelayPacket(const bahamut::protocol::SubPacket& subPacket)
{
    bahamut::protocol::ByteReader reader(subPacket.payload);
    return reader.ReadUInt32();
}

bahamut::world::WorldIpcContext MakeContext(
    bahamut::world::WorldClientSessionRegistry&                                     registry,
    const bahamut::world::RouteTable&                                               routeTable,
    std::unordered_map<std::string, std::uint32_t>&                                 peerSessions,
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>&              peerChannels,
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse>& pendingBackendResponses)
{
    return bahamut::world::WorldIpcContext{ registry, routeTable, peerSessions, peerChannels, pendingBackendResponses };
}

void DrainOutgoing(bahamut::tests::harness::ScopedWorldEndpoint& outgoing)
{
    bahamut::ipc::IppMessage discarded;
    while (outgoing.TryTakePublished(discarded))
    {
    }
}

bahamut::world::WorldPacketProcessorResult ProcessLifecyclePacket(
    bahamut::world::WorldClientSessionRegistry&     registry,
    const bahamut::world::RouteTable&               routes,
    const bahamut::protocol::SubPacket&             subPacket,
    std::optional<bahamut::world::WorldPeerChannel> identity = std::nullopt)
{
    const std::vector<bahamut::protocol::SubPacket> packets{ subPacket };
    const auto                                      base = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone, true, packets, 11);
    REQUIRE(base.has_value());
    const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
    REQUIRE(bytes.has_value());
    return bahamut::world::ProcessWorldClientBasePacket(
        *bytes, registry, routes, 166, identity, "192.0.2.40");
}

bahamut::world::WorldPacketProcessorResult AdmitLifecycleCharacter(
    bahamut::db::testing::ScopedFakeDatabase&   fake,
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routes,
    std::uint32_t                               credential,
    std::uint32_t                               characterId,
    std::uint32_t                               currentZoneId,
    std::uint32_t                               destinationZoneId,
    std::string_view                            name)
{
    using bahamut::db::testing::Row;
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routes);
    const auto firstCall = fake.db.calls.size();
    fake.db.enqueueSelect(
        { "character_id" }, { Row{ static_cast<std::int64_t>(characterId) } });
    fake.db.enqueueSelect(
        { "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
        { Row{ static_cast<std::int64_t>(currentZoneId),
               static_cast<std::int64_t>(destinationZoneId),
               std::string(name),
               std::string() } });
    fake.db.enqueueSelect({ "zone_id" });
    fake.db.enqueueUpdate(1);
    const auto sessionFrame = MakeSessionIdSubPacket(credential);
    REQUIRE(sessionFrame.has_value());
    auto result = ProcessLifecyclePacket(registry, routes, *sessionFrame);
    REQUIRE(result.Succeeded());
    REQUIRE(result.sessionId == characterId);
    REQUIRE(result.establishedIdentity.has_value());
    CHECK(result.establishedIdentity->channel == bahamut::world::WorldClientChannel::Zone);
    CHECK(result.establishedIdentity->ownedSessionId == characterId);
    REQUIRE(fake.db.calls.size() == firstCall + 4);
    CHECK(fake.db.calls[firstCall].query == bahamut::world::kFindWorldSessionKeySql);
    CHECK(std::get<std::uint16_t>(fake.db.calls[firstCall].params.at(1)) == 1);
    CHECK(std::get<std::uint8_t>(fake.db.calls[firstCall].params.at(2)) ==
          static_cast<std::uint8_t>(bahamut::protocol::ConnectionType::Zone));
    CHECK(fake.db.calls[firstCall + 1].query == bahamut::world::kLoadCharacterZoneSql);
    CHECK(std::get<std::uint32_t>(fake.db.calls[firstCall + 1].params.at(0)) == characterId);
    CHECK(fake.db.calls[firstCall + 2].query == bahamut::world::kLoadCharacterJailSql);
    CHECK(std::get<std::uint32_t>(fake.db.calls[firstCall + 2].params.at(0)) == characterId);
    CHECK(fake.db.calls[firstCall + 3].query == bahamut::world::kConsumeWorldSessionKeySql);
    CHECK(std::get<std::uint32_t>(fake.db.calls[firstCall + 3].params.at(1)) == characterId);
    const auto* session = registry.GetZoneSession(characterId);
    REQUIRE(session != nullptr);
    const auto expectedZone = destinationZoneId != 0 ? destinationZoneId : currentZoneId;
    CHECK(session->currentZoneId == expectedZone);
    const auto* zoneServer = routes.GetZoneServer(expectedZone);
    REQUIRE(zoneServer != nullptr);
    CHECK(session->currentRoute == zoneServer->Endpoint());
    CHECK(session->registrationGeneration != 0);
    CHECK(registry.GetSessionName(characterId) == std::string(name));
    REQUIRE(result.backendSends.size() == 1);
    const auto* begin = std::get_if<bahamut::ipc::SessionBegin>(&result.backendSends[0].message);
    REQUIRE(begin != nullptr);
    CHECK(begin->sessionId == characterId);
    CHECK(begin->isLogin);
    CHECK(begin->worldRegistrationGeneration == session->registrationGeneration);
    CHECK(result.backendSends[0].target == *session->currentRoute);
    REQUIRE(registry.ApplyScopedSessionBeginConfirm(result.backendSends[0].scope, { characterId, 0 }).Succeeded());
    return result;
}

bahamut::world::WorldPacketProcessorResult ReplayLifecycleLogin(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routes,
    const bahamut::world::WorldPeerChannel&     identity)
{
    const auto characterId = identity.ownedSessionId;
    auto       login       = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
        characterId,
        std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    REQUIRE(login.has_value());
    login->header.targetId = characterId;
    auto result            = ProcessLifecyclePacket(
        registry, routes, *login, identity);
    REQUIRE(result.Succeeded());
    REQUIRE(result.backendSends.size() >= 2);
    CHECK(std::holds_alternative<bahamut::ipc::PartySync>(result.backendSends.front().message));
    const auto* relay = std::get_if<bahamut::ipc::ClientPacketRelay>(&result.backendSends.back().message);
    REQUIRE(relay != nullptr);
    CHECK(relay->sessionId == characterId);
    const auto stream = MakeStream({ *login });
    REQUIRE(stream.has_value());
    CHECK(relay->stream == *stream);
    CHECK(result.backendSends.back().target == *registry.GetZoneSession(characterId)->currentRoute);
    return result;
}

template <typename Message>
void PumpLifecycleMessage(
    bahamut::tests::harness::ScopedWorldEndpoint& incoming,
    bahamut::world::WorldIpcContext&              context,
    const bahamut::ipc::Ipp&                      source,
    const Message&                                message)
{
    REQUIRE(incoming.Receive(bahamut::ipc::IppMessage{ source, incoming.Encode(context, source, message) }));
    incoming.PumpIncoming(context);
}

template <typename Message>
Message TakeOnlyLifecycleMessage(
    bahamut::tests::harness::ScopedWorldEndpoint& outgoing,
    const bahamut::ipc::Ipp&                      target)
{
    bahamut::ipc::IppMessage sent;
    REQUIRE(outgoing.TryTakePublished(sent));
    CHECK(sent.ipp == target);
    const auto decoded = bahamut::tests::harness::EnvelopeBody<Message>(sent.payload);
    REQUIRE(decoded.has_value());
    bahamut::ipc::IppMessage extra;
    CHECK_FALSE(outgoing.TryTakePublished(extra));
    return *decoded;
}

void CheckLifecycleRegistration(
    const bahamut::world::WorldClientSessionRegistry& registry,
    std::uint32_t                                     characterId,
    const bahamut::world::WorldSession&               before,
    const bahamut::world::WorldPartySnapshot&         partyBefore)
{
    const auto* current = registry.GetZoneSession(characterId);
    REQUIRE(current != nullptr);
    CHECK(current->registrationGeneration == before.registrationGeneration);
    CHECK(current->currentZoneId == before.currentZoneId);
    CHECK(current->currentRoute == before.currentRoute);
    CHECK(current->pendingRoute == before.pendingRoute);
    CHECK(current->partyEntryToken == before.partyEntryToken);
    CHECK(current->partyMembershipGeneration == before.partyMembershipGeneration);
    const auto party = registry.GetPartySnapshot(characterId);
    REQUIRE(party.has_value());
    CHECK(party->groupId == partyBefore.groupId);
    CHECK(party->leaderActorId == partyBefore.leaderActorId);
    CHECK(party->memberActorIds == partyBefore.memberActorIds);
}

TEST_CASE("World IPC SessionEndConfirm redispatches a typed SessionBegin", "[world][ipc-server]")
{
    constexpr std::uint32_t kSessionId = 4200;

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;
    auto&                                        outgoing = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::WorldIpcContext                                                context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    const bahamut::ipc::Ipp currentRouteIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    incoming.Receive(bahamut::ipc::IppMessage{
        currentRouteIpp, incoming.Encode(context, currentRouteIpp, bahamut::ipc::WorldRequestZoneChange{ kSessionId, bahamut::ipc::ZoneTransferDestination{ 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 0, {}, { 0x495043, 1 }, registry.GetZoneSession(kSessionId)->registrationGeneration }) });
    channelFixture.PumpIncoming(context);
    const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, currentRouteIpp);

    incoming.Receive(bahamut::ipc::IppMessage{
        currentRouteIpp, incoming.Encode(context, currentRouteIpp, bahamut::ipc::SessionEndConfirm{ end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId }) });
    channelFixture.PumpIncoming(context);

    const bahamut::world::WorldSession* session = registry.GetZoneSession(kSessionId);
    BAHAMUT_REQUIRE((session != nullptr && session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } && !session->pendingRoute.has_value()), "SessionEndConfirm should update the session to the destination route");

    bahamut::ipc::IppMessage   sent;
    bool                       found = false;
    bahamut::ipc::Ipp          targetIpp;
    bahamut::ipc::SessionBegin decoded{};
    while (outgoing.TryTakePublished(sent))
    {
        std::optional<bahamut::ipc::SessionBegin> parsed =
            bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBegin>(sent.payload);
        if (parsed.has_value())
        {
            decoded   = *parsed;
            targetIpp = sent.ipp;
            found     = true;
        }
    }

    const bahamut::ipc::Ipp expectedTarget(bahamut::ipc::ParseIp("127.0.0.2").value_or(0), 1989);
    BAHAMUT_REQUIRE(found, "SessionEndConfirm should re-dispatch a typed SessionBegin");
    BAHAMUT_REQUIRE(decoded.sessionId == kSessionId, "re-dispatched SessionBegin should carry the session id");
    BAHAMUT_REQUIRE(!decoded.isLogin, "re-dispatched SessionBegin should not carry the login flag");
    BAHAMUT_REQUIRE(decoded.worldRegistrationGeneration == end.worldRegistrationGeneration, "destination Begin should echo the World identity");
    BAHAMUT_REQUIRE(targetIpp == expectedTarget, "re-dispatched SessionBegin should address the destination map's Ipp");
}

TEST_CASE("World IPC client bound packets append to an existing entry and drip in order", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x500;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5000 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId           = kSessionId;
    pending.scope               = registry.CaptureIpcScope(kSessionId);
    pending.backendSendCount    = 1;
    pending.pendingBurstReplies = 1;
    pendingBackendResponses.insert_or_assign(peerKey, std::move(pending));

    std::optional<bahamut::protocol::SubPacket> first  = MakeTaggedRelayPacket(kSessionId, 1);
    std::optional<bahamut::protocol::SubPacket> second = MakeTaggedRelayPacket(kSessionId, 2);
    std::optional<std::vector<std::uint8_t>>    stream = MakeStream({ *first, *second });
    BAHAMUT_REQUIRE((first.has_value() && second.has_value() && stream.has_value()), "burst fixtures should build");

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *stream }) });
    channelFixture.PumpIncoming(context);

    auto entry = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((entry != pendingBackendResponses.end() && entry->second.backendClientSends.size() == 2 && entry->second.pendingBurstReplies == 0), "arrival should append both packets and decrement pendingBurstReplies to zero");

    std::optional<std::vector<std::uint8_t>> firstResponse = bahamut::world::BuildPendingBackendResponse(peer, pendingBackendResponses, &registry, &peerChannels);
    BAHAMUT_REQUIRE(firstResponse.has_value(), "drip should serve the first packet");
    bahamut::protocol::BasePacketParseResult firstParsed = bahamut::protocol::ParseBasePacket(*firstResponse);
    std::optional<std::uint32_t>             firstDecoded =
        firstParsed.Succeeded() ? ReadTaggedRelayPacket(firstParsed.packet->subPackets[0]) : std::nullopt;

    std::optional<std::vector<std::uint8_t>> secondResponse = bahamut::world::BuildPendingBackendResponse(peer, pendingBackendResponses, &registry, &peerChannels);
    BAHAMUT_REQUIRE(secondResponse.has_value(), "drip should serve the second packet");
    bahamut::protocol::BasePacketParseResult secondParsed = bahamut::protocol::ParseBasePacket(*secondResponse);
    std::optional<std::uint32_t>             secondDecoded =
        secondParsed.Succeeded() ? ReadTaggedRelayPacket(secondParsed.packet->subPackets[0]) : std::nullopt;

    std::optional<std::vector<std::uint8_t>> thirdResponse = bahamut::world::BuildPendingBackendResponse(peer, pendingBackendResponses, &registry, &peerChannels);

    BAHAMUT_REQUIRE((firstDecoded.has_value() && *firstDecoded == 1), "drip should serve the burst's first packet before its second");
    BAHAMUT_REQUIRE((secondDecoded.has_value() && *secondDecoded == 2), "drip should serve the burst's second packet after its first");
    BAHAMUT_REQUIRE(!thirdResponse.has_value(), "drip should have nothing left after the burst is exhausted");
    BAHAMUT_REQUIRE(pendingBackendResponses.count(peerKey) == 0, "the exhausted entry should be erased");
}

TEST_CASE("World IPC client bound packets for an unknown session are dropped without state", "[world][ipc-server]")
{
    constexpr std::uint32_t kSessionId = 0x600;

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::WorldIpcContext                                                context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    std::optional<bahamut::protocol::SubPacket> packet = MakeTaggedRelayPacket(kSessionId, 0);
    std::optional<std::vector<std::uint8_t>>    stream = MakeStream({ *packet });
    BAHAMUT_REQUIRE((packet.has_value() && stream.has_value()), "unknown-session fixture should build");

    incoming.Receive(bahamut::ipc::IppMessage{
        bahamut::ipc::Ipp(),
        incoming.Encode(context, bahamut::ipc::Ipp(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989), bahamut::ipc::ClientBoundPackets{ kSessionId, *stream }) });
    channelFixture.PumpIncoming(context);

    BAHAMUT_REQUIRE(pendingBackendResponses.empty(), "an unresolvable session must not create a pending entry");
    BAHAMUT_REQUIRE((peerChannels.empty() && peerSessions.empty()), "an unresolvable session must not touch the peer maps");
}

TEST_CASE("World IPC arrival suppresses the map party roster sequence", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId         = 0x650;
    constexpr std::uint32_t     kUldahZoneId       = 184;
    constexpr std::uint64_t     kPartyGroupId      = 0x8000000000000002ULL;
    constexpr std::uint64_t     kPartyGroupId2     = 0x8000000000000003ULL;
    constexpr std::uint64_t     kLinkshellGroupId  = 0x4000000000000001ULL;
    constexpr std::uint64_t     kLinkshellGroupId2 = 0x4000000000000004ULL;
    constexpr std::uint64_t     kPartySequenceId   = 0x11223344ULL;
    constexpr std::uint64_t     kPartySequenceId2  = 0x55667788ULL;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5100 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::protocol::map::GroupHeader partyGroup;
    partyGroup.groupId     = kPartyGroupId;
    partyGroup.typeId      = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    partyGroup.groupName   = "partyGroup";
    partyGroup.memberCount = 1;

    std::vector<bahamut::protocol::map::GroupMember> members = {
        { 0x0E016EE5, -1, 0, false, true, "Test Test" }
    };

    std::optional<bahamut::protocol::SubPacket> partyHeader =
        bahamut::protocol::map::BuildGroupHeaderPacket(kSessionId, kUldahZoneId, kPartySequenceId, partyGroup);
    std::optional<bahamut::protocol::SubPacket> membersBody =
        bahamut::protocol::map::BuildGroupMembersX08Packet(kSessionId, kUldahZoneId, kPartySequenceId, members);
    std::optional<bahamut::protocol::SubPacket> membersEnd =
        bahamut::protocol::map::BuildGroupMembersEndPacket(kSessionId, kUldahZoneId, kPartySequenceId, kPartyGroupId);
    std::optional<bahamut::protocol::SubPacket> linkshellPacket =
        bahamut::protocol::map::BuildUnknown0x18APacket(kSessionId, kLinkshellGroupId);
    BAHAMUT_REQUIRE((partyHeader.has_value() && membersBody.has_value() && membersEnd.has_value() && linkshellPacket.has_value()), "party roster arrival fixtures should build");

    std::optional<std::vector<std::uint8_t>> stream = MakeStream({ *partyHeader, *membersBody, *membersEnd, *linkshellPacket });
    BAHAMUT_REQUIRE(stream.has_value(), "party roster arrival stream should build");

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId = kSessionId;
    pending.scope     = registry.CaptureIpcScope(kSessionId);
    pending.initializedWorldGroupIds.push_back(kPartyGroupId);
    pending.pendingBurstReplies = 2;
    pendingBackendResponses.insert_or_assign(peerKey, std::move(pending));

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *stream }) });
    channelFixture.PumpIncoming(context);

    auto entry = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((entry != pendingBackendResponses.end() && entry->second.backendClientSends.size() == 1 && entry->second.pendingBurstReplies == 1), "party roster suppression should remove the map roster sequence, keep the entry, and decrement one reply");

    BAHAMUT_REQUIRE(entry->second.backendClientSends[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A), "party roster suppression should preserve the following non-roster packet");

    entry->second.initializedWorldGroupIds.push_back(kPartyGroupId2);

    bahamut::protocol::map::GroupHeader partyGroup2;
    partyGroup2.groupId     = kPartyGroupId2;
    partyGroup2.typeId      = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    partyGroup2.groupName   = "partyGroup2";
    partyGroup2.memberCount = 1;

    std::optional<bahamut::protocol::SubPacket> partyHeader2 =
        bahamut::protocol::map::BuildGroupHeaderPacket(kSessionId, kUldahZoneId, kPartySequenceId2, partyGroup2);
    std::optional<bahamut::protocol::SubPacket> membersBody2 =
        bahamut::protocol::map::BuildGroupMembersX08Packet(kSessionId, kUldahZoneId, kPartySequenceId2, members);
    std::optional<bahamut::protocol::SubPacket> membersEnd2 =
        bahamut::protocol::map::BuildGroupMembersEndPacket(kSessionId, kUldahZoneId, kPartySequenceId2, kPartyGroupId2);
    std::optional<bahamut::protocol::SubPacket> linkshellPacket2 =
        bahamut::protocol::map::BuildUnknown0x18APacket(kSessionId, kLinkshellGroupId2);
    BAHAMUT_REQUIRE((partyHeader2.has_value() && membersBody2.has_value() && membersEnd2.has_value() && linkshellPacket2.has_value()), "second party roster arrival fixtures should build");

    std::optional<std::vector<std::uint8_t>> secondStream =
        MakeStream({ *partyHeader2, *membersBody2, *membersEnd2, *linkshellPacket2 });
    BAHAMUT_REQUIRE(secondStream.has_value(), "second party roster arrival stream should build");

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *secondStream }) });
    channelFixture.PumpIncoming(context);

    auto entryAfterSecond = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((entryAfterSecond != pendingBackendResponses.end() && entryAfterSecond->second.backendClientSends.size() == 2 && entryAfterSecond->second.pendingBurstReplies == 0), "the second group's roster should also be suppressed, its trailing packet kept, and pendingBurstReplies reach zero");
    BAHAMUT_REQUIRE(entryAfterSecond->second.backendClientSends[1].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A), "the second arrival's non-roster packet should be preserved after the first");
}

TEST_CASE("World IPC dispatch backend sends publish typed messages at the target", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x700;
    const bahamut::ZoneEndpoint target{ "10.0.0.5", 2001 };
    const bahamut::ipc::Ipp     expectedTarget(bahamut::ipc::ParseIp("10.0.0.5").value_or(0), 2001);

    auto built = bahamut::world::BuildRouteTable(std::vector<bahamut::ServerZoneRecord>{ { 193, target } });
    REQUIRE(built.table);
    auto                                       routes = std::move(*built.table);
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, kSessionId, 193);
    bahamut::tests::harness::ScopedWorldEndpoint                                   endpoint(routes);
    std::unordered_map<std::string, std::uint32_t>                                 peers;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    auto                                                                           context = MakeContext(registry, routes, peers, channels, pending);
    endpoint.Establish(context);
    const auto scope = registry.CaptureIpcScope(kSessionId);

    bahamut::protocol::ByteWriter pingPayload(4);
    REQUIRE(pingPayload.WriteUInt32(0x11223344));
    const auto packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping), kSessionId, pingPayload.Bytes());
    REQUIRE(packet);
    const auto stream = bahamut::protocol::SerializeSubPacket(*packet);
    REQUIRE(stream);
    const bahamut::ipc::ClientPacketRelay relay{ kSessionId, *stream };
    const bahamut::world::BackendSend     relaySend{ target, relay, scope };
    REQUIRE(endpoint.server.DispatchScopedBackendSends(context, std::span(&relaySend, 1)) == 1);
    bahamut::ipc::IppMessage sent;
    REQUIRE(endpoint.TryTakePublished(sent));
    CHECK(sent.ipp == expectedTarget);
    const auto decodedRelay = bahamut::ipc::DecodeEnvelope(sent.payload);
    REQUIRE(decodedRelay);
    CHECK(decodedRelay->scope == scope);
    const auto* relayBody = std::get_if<bahamut::ipc::ClientPacketRelay>(&decodedRelay->message);
    REQUIRE(relayBody);
    CHECK(relayBody->sessionId == kSessionId);
    CHECK(relayBody->stream == *stream);
    CHECK(bahamut::ipc::ToBytes(*relayBody) == bahamut::ipc::ToBytes(relay));

    const bahamut::ipc::SessionBegin  begin{ kSessionId, true, 0, scope.worldRegistrationGeneration };
    const bahamut::world::BackendSend beginSend{ target, begin, scope };
    REQUIRE(endpoint.server.DispatchScopedBackendSends(context, std::span(&beginSend, 1)) == 1);
    REQUIRE(endpoint.TryTakePublished(sent));
    CHECK(sent.ipp == expectedTarget);
    const auto decodedBegin = bahamut::ipc::DecodeEnvelope(sent.payload);
    REQUIRE(decodedBegin);
    CHECK(decodedBegin->scope == scope);
    const auto* beginBody = std::get_if<bahamut::ipc::SessionBegin>(&decodedBegin->message);
    REQUIRE(beginBody);
    CHECK(bahamut::ipc::ToBytes(*beginBody) == bahamut::ipc::ToBytes(begin));
    CHECK_FALSE(endpoint.TryTakePublished(sent));
}

TEST_CASE("World IPC dispatch count gates completion on all replies arriving", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x900;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5200 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ZoneEndpoint target{ "127.0.0.1", 1989 };
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;
    auto&                                        outgoing = channelFixture;
    auto&                                        server   = channelFixture.server;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);
    std::vector<bahamut::world::BackendSend> sends = {
        bahamut::world::BackendSend{ target, bahamut::ipc::SessionBegin{ kSessionId, true, 0, registry.GetZoneSession(kSessionId)->registrationGeneration }, registry.CaptureIpcScope(kSessionId) },
        bahamut::world::BackendSend{ target, bahamut::ipc::MapDrainPendingSends{ kSessionId }, registry.CaptureIpcScope(kSessionId) }
    };
    const std::size_t dispatchedCount = server.DispatchScopedBackendSends(context, sends);
    BAHAMUT_REQUIRE(dispatchedCount == 2, "both dispatched sends should reach the wire");
    DrainOutgoing(outgoing);

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId           = kSessionId;
    pending.scope               = registry.CaptureIpcScope(kSessionId);
    pending.pendingBurstReplies = static_cast<std::uint32_t>(dispatchedCount);
    pendingBackendResponses.insert_or_assign(peerKey, std::move(pending));

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, {} }) });
    channelFixture.PumpIncoming(context);

    auto afterFirst = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((afterFirst != pendingBackendResponses.end() && !bahamut::world::IsDeferredBackendResponseComplete(afterFirst->second)), "one of two owed replies arriving must not yet complete the entry");

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, {} }) });
    channelFixture.PumpIncoming(context);

    auto afterSecond = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((afterSecond != pendingBackendResponses.end() && bahamut::world::IsDeferredBackendResponseComplete(afterSecond->second)), "both owed replies arriving must complete the entry");
}

TEST_CASE("World IPC arrival with no owed replies floors the count at zero", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x950;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5300 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId           = kSessionId;
    pending.scope               = registry.CaptureIpcScope(kSessionId);
    pending.pendingBurstReplies = 0;
    pendingBackendResponses.insert_or_assign(peerKey, std::move(pending));

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, {} }) });
    channelFixture.PumpIncoming(context);

    auto entry = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((entry != pendingBackendResponses.end() && entry->second.pendingBurstReplies == 0), "an arrival with none owed should floor at zero instead of underflowing");
}

TEST_CASE("World IPC pending response limit sweep closes a stalled peer", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x980;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5500 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             peerActivity;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };
    peerActivity[peerKey] = bahamut::world::WorldPeerActivity{ peer, 1000, false };

    std::optional<bahamut::protocol::SubPacket> firstA       = MakeTaggedRelayPacket(kSessionId, 1);
    std::optional<bahamut::protocol::SubPacket> firstB       = MakeTaggedRelayPacket(kSessionId, 2);
    std::optional<bahamut::protocol::SubPacket> secondA      = MakeTaggedRelayPacket(kSessionId, 3);
    std::optional<bahamut::protocol::SubPacket> secondB      = MakeTaggedRelayPacket(kSessionId, 4);
    std::optional<std::vector<std::uint8_t>>    firstStream  = MakeStream({ *firstA, *firstB });
    std::optional<std::vector<std::uint8_t>>    secondStream = MakeStream({ *secondA, *secondB });
    BAHAMUT_REQUIRE((firstA.has_value() && firstB.has_value() && secondA.has_value() && secondB.has_value() && firstStream.has_value() && secondStream.has_value()), "cap sweep burst fixtures should build");

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *firstStream, true }) });
    channelFixture.PumpIncoming(context);

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *secondStream, true }) });
    channelFixture.PumpIncoming(context);

    auto accumulated = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((accumulated != pendingBackendResponses.end() && accumulated->second.backendClientSends.size() == 4), "both bursts should accumulate in the same entry without draining");

    constexpr std::size_t                                          kByteLimit = 8;
    std::vector<bahamut::world::WorldPendingResponseLimitExceeded> breaches =
        bahamut::world::SweepPendingBackendResponseLimits(pendingBackendResponses, peerActivity, kByteLimit);

    BAHAMUT_REQUIRE(breaches.size() == 1, "exactly one entry should breach the cap");

    const bahamut::world::WorldPendingResponseLimitExceeded& breach = breaches[0];
    BAHAMUT_REQUIRE(breach.peerKey == peerKey, "the breach should name the seeded peer key");
    BAHAMUT_REQUIRE((breach.peer.has_value() && bahamut::net::FormatTcpPeer(*breach.peer) == peerKey), "the breach should carry the seeded peer");
    BAHAMUT_REQUIRE(breach.heldBytes > kByteLimit, "the breach's held bytes should exceed the configured limit");
    BAHAMUT_REQUIRE(pendingBackendResponses.count(peerKey) == 0, "the breaching entry should be erased from the map");
}

TEST_CASE("World IPC pending response limit sweep spares a peer under the limit", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x990;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5600 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             peerActivity;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };
    peerActivity[peerKey] = bahamut::world::WorldPeerActivity{ peer, 1000, false };

    std::optional<bahamut::protocol::SubPacket> firstA       = MakeTaggedRelayPacket(kSessionId, 1);
    std::optional<bahamut::protocol::SubPacket> firstB       = MakeTaggedRelayPacket(kSessionId, 2);
    std::optional<bahamut::protocol::SubPacket> secondA      = MakeTaggedRelayPacket(kSessionId, 3);
    std::optional<bahamut::protocol::SubPacket> secondB      = MakeTaggedRelayPacket(kSessionId, 4);
    std::optional<std::vector<std::uint8_t>>    firstStream  = MakeStream({ *firstA, *firstB });
    std::optional<std::vector<std::uint8_t>>    secondStream = MakeStream({ *secondA, *secondB });
    BAHAMUT_REQUIRE((firstA.has_value() && firstB.has_value() && secondA.has_value() && secondB.has_value() && firstStream.has_value() && secondStream.has_value()), "cap sweep spares-under-limit burst fixtures should build");

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *firstStream, true }) });
    channelFixture.PumpIncoming(context);

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *secondStream, true }) });
    channelFixture.PumpIncoming(context);

    BAHAMUT_REQUIRE(pendingBackendResponses.count(peerKey) == 1, "both bursts should accumulate in the same entry");

    constexpr std::size_t                                          kByteLimit = 10 * 1024 * 1024;
    std::vector<bahamut::world::WorldPendingResponseLimitExceeded> breaches =
        bahamut::world::SweepPendingBackendResponseLimits(pendingBackendResponses, peerActivity, kByteLimit);

    BAHAMUT_REQUIRE(breaches.empty(), "a limit far above the held bytes should report no breach");
    BAHAMUT_REQUIRE(pendingBackendResponses.count(peerKey) == 1, "the spared entry should remain in the map");
}

TEST_CASE("World IPC pending response limit sweep drops an entry without peer activity", "[world][ipc-server]")
{
    const std::string peerKey = "127.0.0.1:5700";

    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    const std::unordered_map<std::string, bahamut::world::WorldPeerActivity>       peerActivity;

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId = 0x9a0;
    bahamut::protocol::SubPacket packet;
    packet.payload.assign(64, 0xab);
    pending.backendClientSends.push_back(std::move(packet));
    pendingBackendResponses.insert_or_assign(peerKey, std::move(pending));

    constexpr std::size_t                                          kByteLimit = 8;
    std::vector<bahamut::world::WorldPendingResponseLimitExceeded> breaches =
        bahamut::world::SweepPendingBackendResponseLimits(pendingBackendResponses, peerActivity, kByteLimit);

    BAHAMUT_REQUIRE(breaches.size() == 1, "the untracked entry should still breach the cap");
    BAHAMUT_REQUIRE((breaches[0].peerKey == peerKey && !breaches[0].peer.has_value()), "the breach should carry the key with no peer to close");
    BAHAMUT_REQUIRE(pendingBackendResponses.count(peerKey) == 0, "the untracked breaching entry should still be erased");
}

TEST_CASE("World IPC pending response cap counts the drained prefix", "[world][ipc-server]")
{
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5800 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);

    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             peerActivity;
    peerActivity[peerKey] = bahamut::world::WorldPeerActivity{ peer, 1000, false };

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId = 0x9b0;
    for (int index = 0; index < 2; ++index)
    {
        bahamut::protocol::SubPacket prefixPacket;
        prefixPacket.payload.assign(4096, 0xcd);
        pending.backendClientSends.push_back(std::move(prefixPacket));
    }
    bahamut::protocol::SubPacket tailPacket;
    tailPacket.payload.assign(16, 0xef);
    pending.backendClientSends.push_back(std::move(tailPacket));
    pending.nextBackendClientSend = 2;
    pendingBackendResponses.insert_or_assign(peerKey, std::move(pending));

    constexpr std::size_t                                          kByteLimit = 5000;
    std::vector<bahamut::world::WorldPendingResponseLimitExceeded> breaches =
        bahamut::world::SweepPendingBackendResponseLimits(pendingBackendResponses, peerActivity, kByteLimit);

    BAHAMUT_REQUIRE(breaches.size() == 1, "the drained prefix should still count against the cap");
    BAHAMUT_REQUIRE(pendingBackendResponses.count(peerKey) == 0, "the resident-heavy entry should be erased");
}

TEST_CASE("World IPC client bound packets stop appending past the cap", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x9c0;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5900 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    std::optional<bahamut::protocol::SubPacket> firstA       = MakeTaggedRelayPacket(kSessionId, 1);
    std::optional<bahamut::protocol::SubPacket> firstB       = MakeTaggedRelayPacket(kSessionId, 2);
    std::optional<bahamut::protocol::SubPacket> secondA      = MakeTaggedRelayPacket(kSessionId, 3);
    std::optional<std::vector<std::uint8_t>>    firstStream  = MakeStream({ *firstA, *firstB });
    std::optional<std::vector<std::uint8_t>>    secondStream = MakeStream({ *secondA });
    BAHAMUT_REQUIRE((firstA.has_value() && firstB.has_value() && secondA.has_value() && firstStream.has_value() && secondStream.has_value()), "append-guard burst fixtures should build");

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);
    context.pendingBackendResponseByteLimit = 1;

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *firstStream, true }) });
    channelFixture.PumpIncoming(context);

    auto entry = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((entry != pendingBackendResponses.end() && entry->second.backendClientSends.size() == 2), "the first burst should create the entry and cross the cap");

    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *secondStream }) });
    channelFixture.PumpIncoming(context);

    entry = pendingBackendResponses.find(peerKey);
    BAHAMUT_REQUIRE((entry != pendingBackendResponses.end() && entry->second.backendClientSends.size() == 2), "a burst arriving for an over-cap entry should be dropped, not appended");
}

TEST_CASE("World IPC SessionEndConfirm is authorized by source Ipp", "[world][ipc-server]")
{
    constexpr std::uint32_t kSessionId = 0x960;

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;
    auto&                                        outgoing = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::WorldIpcContext                                                context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    const bahamut::ipc::Ipp currentRouteIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);
    incoming.Receive(bahamut::ipc::IppMessage{
        currentRouteIpp, incoming.Encode(context, currentRouteIpp, bahamut::ipc::WorldRequestZoneChange{ kSessionId, bahamut::ipc::ZoneTransferDestination{ 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 0, {}, { 0x495043, 2 }, registry.GetZoneSession(kSessionId)->registrationGeneration }) });
    channelFixture.PumpIncoming(context);
    const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, currentRouteIpp);

    const bahamut::ipc::Ipp wrongSourceIpp(bahamut::ipc::ParseIp("127.0.0.2").value_or(0), 1989);
    incoming.Receive(bahamut::ipc::IppMessage{
        wrongSourceIpp, incoming.Encode(context, wrongSourceIpp, bahamut::ipc::SessionEndConfirm{ end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId }) });
    channelFixture.PumpIncoming(context);

    const bahamut::world::WorldSession* sessionAfterWrongSource = registry.GetZoneSession(kSessionId);
    BAHAMUT_REQUIRE((sessionAfterWrongSource != nullptr && sessionAfterWrongSource->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } && sessionAfterWrongSource->pendingRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "SessionEndConfirm from the wrong source Ipp must not change the route");

    incoming.Receive(bahamut::ipc::IppMessage{
        currentRouteIpp, incoming.Encode(context, currentRouteIpp, bahamut::ipc::SessionEndConfirm{ end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId }) });
    channelFixture.PumpIncoming(context);

    const bahamut::world::WorldSession* sessionAfterRealSource = registry.GetZoneSession(kSessionId);
    BAHAMUT_REQUIRE((sessionAfterRealSource != nullptr && sessionAfterRealSource->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } && !sessionAfterRealSource->pendingRoute.has_value()), "SessionEndConfirm from the authorized currentRoute Ipp should update the session to the destination route");
}

TEST_CASE("World IPC client bound packets are authorized by source Ipp", "[world][ipc-server]")
{
    constexpr std::uint32_t     kSessionId = 0x970;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5400 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kSessionId, 193);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    std::optional<bahamut::protocol::SubPacket> packet = MakeTaggedRelayPacket(kSessionId, 0);
    std::optional<std::vector<std::uint8_t>>    stream = MakeStream({ *packet });
    BAHAMUT_REQUIRE((packet.has_value() && stream.has_value()), "wrong-source fixture should build");

    const bahamut::ipc::Ipp wrongSourceIpp(bahamut::ipc::ParseIp("10.0.0.9").value_or(0), 1989);
    incoming.Receive(bahamut::ipc::IppMessage{
        wrongSourceIpp, incoming.Encode(context, wrongSourceIpp, bahamut::ipc::ClientBoundPackets{ kSessionId, *stream }) });
    channelFixture.PumpIncoming(context);

    BAHAMUT_REQUIRE(pendingBackendResponses.empty(), "a ClientBoundPackets burst from an unauthorized source must not create a pending entry");
}

bahamut::map::CharacterCore MakeMapCharacter()
{
    bahamut::map::CharacterCore character;
    character.id                        = 0x100;
    character.name                      = "Aldric";
    character.currentZoneId             = 23001;
    character.tribe                     = 1;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 17;
    character.classLevels.thm           = 17;
    character.currentJob                = bahamut::ClassId::Thm;
    return character;
}

bahamut::map::ZoneRegistry MakeMapZoneRegistry()
{
    bahamut::map::ZoneRegistry   registry;
    bahamut::map::ZoneDefinition zone;
    zone.id        = 23001;
    zone.zoneName  = "sea0Field01";
    zone.regionId  = 101;
    zone.classPath = "/Area/Zone/ZoneMasterSeaS0";
    static_cast<void>(registry.AddZone(zone));
    return registry;
}

std::optional<bahamut::protocol::SubPacket> MakePingPacket(std::uint32_t sessionId, std::uint32_t pingTime)
{
    bahamut::protocol::ByteWriter payload(4);
    if (!payload.WriteUInt32(pingTime))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
        sessionId,
        payload.Bytes());
}

TEST_CASE("World peer liveness expiry closes the association with PeerUnavailable", "[world][ipc-server]")
{
    constexpr std::uint64_t kStartMillis = 2'000'000;
    const bahamut::ipc::Ipp mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        server = channelFixture.server;

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::WorldIpcContext                                                context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);
    channelFixture.Receive(bahamut::ipc::IppMessage{
        mapIpp, channelFixture.Encode(context, mapIpp, bahamut::ipc::Heartbeat{}) });
    channelFixture.PumpIncoming(context, kStartMillis);

    static_cast<void>(server.TickPeerLiveness(kStartMillis + bahamut::ipc::kIpcPeerTimeoutMillis - 1, {}, &channelFixture.peers));
    CHECK_FALSE(channelFixture.peers.Closure(mapIpp));
    const auto dead = server.TickPeerLiveness(kStartMillis + bahamut::ipc::kIpcPeerTimeoutMillis, {}, &channelFixture.peers);
    CHECK(dead.size() == 1);
    const auto closure = channelFixture.peers.Closure(mapIpp);
    REQUIRE(closure);
    CHECK(closure->reason == bahamut::ipc::IpcFaultReason::PeerUnavailable);
    CHECK_FALSE(channelFixture.peers.Current(mapIpp));
}

TEST_CASE("World IPC router dealer delivers a session and a burst end to end", "[world][ipc-server]")
{
    using namespace bahamut;
    net::TcpListener probe({});
    const auto       probeStart = probe.Start();
    REQUIRE(probeStart.Succeeded());
    const auto port = probeStart.localEndpoint.port;
    probe.Stop();
    probe.Run();
    const auto      endpoint = "tcp://127.0.0.1:" + std::to_string(port);
    const ipc::Ipp  mapPeer(ipc::ParseIp("127.0.0.1").value(), 1989);
    const ipc::Ipp  worldPeer(ipc::ParseIp("127.0.0.1").value(), port);
    ipc::ZmqService worldService("ipc-server-test-world-io");
    ipc::ZmqService mapService("ipc-server-test-map-io");
    auto            router = worldService.RegisterRouter(endpoint, { mapPeer });
    auto            dealer = mapService.RegisterDealer(endpoint, mapPeer.RawIpp(), worldPeer);
    REQUIRE(worldService.WaitForOpenEndpoints(std::chrono::seconds(3)));
    REQUIRE(mapService.WaitForOpenEndpoints(std::chrono::seconds(3)));
    world::IpcServer                                                      server(router);
    const auto                                                            routes = MakeRouteTable();
    world::WorldClientSessionRegistry                                     registry;
    std::unordered_map<std::string, std::uint32_t>                        sessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    auto                                                                  context   = MakeContext(registry, routes, sessions, channels, pending);
    constexpr std::uint32_t                                               id        = 0x800;
    auto                                                                  character = MakeMapCharacter();
    character.id                                                                    = id;
    auto                  row                                                       = test::TestChar::Create(std::move(character));
    auto                  zones                                                     = MakeMapZoneRegistry();
    map::SeededMapRuntime runtime(zones);
    map::IpcClient        client(runtime, dealer);
    const auto            pump = [&]
    {
        client.PumpIncoming();
        server.PumpIncoming(context, ipc::SteadyMillisecondsNow(), [](const std::string&)
                            {
                            });
    };
    const auto bootstrapDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (registry.CaptureIpcPeerScope({ "127.0.0.1", 1989 }).kind != ipc::MessageScope::Peer && std::chrono::steady_clock::now() < bootstrapDeadline)
    {
        pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(registry.CaptureIpcPeerScope({ "127.0.0.1", 1989 }).kind == ipc::MessageScope::Peer);
    const auto sessionFrame = MakeSessionIdSubPacket(id);
    REQUIRE(sessionFrame);
    const auto admission = registry.ApplySessionId(*sessionFrame, protocol::ConnectionType::Zone, 193, routes);
    REQUIRE(admission.backendSend);
    const std::string key = "127.0.0.1:9999";
    sessions[key]         = id;
    channels[key]         = { world::WorldClientChannel::Zone, id, admission.admissionCredential, admission.connectionGeneration };
    const auto ping       = MakePingPacket(id, 0x11223344);
    REQUIRE(ping);
    const auto stream = protocol::SerializeSubPacket(*ping);
    REQUIRE(stream);
    REQUIRE(server.PublishBackendSend(context, *admission.backendSend) == ipc::PublicationResult::Queued);
    const world::BackendSend relay{ { "127.0.0.1", 1989 }, ipc::ClientPacketRelay{ id, *stream }, admission.backendSend->scope };
    REQUIRE(server.PublishBackendSend(context, relay) == ipc::PublicationResult::HeldForAdmission);
    bool       received = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!received && std::chrono::steady_clock::now() < deadline)
    {
        pump();
        const auto response = pending.find(key);
        received            = response != pending.end() && response->second.pendingBurstReplies == 0 && !response->second.backendClientSends.empty();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(runtime.Sessions().GetSession(id));
    REQUIRE(registry.GetZoneSession(id)->attachmentConfirmed);
    REQUIRE(received);
    CHECK(pending.at(key).scope == admission.backendSend->scope);
}

TEST_CASE("World IPC dispatch for a new group keeps the earlier group wait armed", "[world][ipc-server]")
{
    constexpr std::uint64_t kGroupA = 0x100000000000AAAAULL;
    constexpr std::uint64_t kGroupB = 0x100000000000BBBBULL;

    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    const std::string                                                              peerKey = "127.0.0.1:60000";

    bahamut::world::DeferredBackendClientResponse entry;
    entry.sessionId                    = 77;
    entry.pendingBurstReplies          = 1;
    entry.waitForWorldGroupInit        = true;
    entry.waitForWorldGroupInitGroupId = kGroupA;
    pending.emplace(peerKey, std::move(entry));

    bahamut::world::RecordDispatchedBackendSends(pending, peerKey, 77, 1, 1, kGroupB, true);

    const bahamut::world::DeferredBackendClientResponse& updated = pending.at(peerKey);

    BAHAMUT_REQUIRE(updated.waitForWorldGroupInit, "recording group B must keep group A's wait armed");
    BAHAMUT_REQUIRE(updated.waitForWorldGroupInitGroupId == kGroupA, "recording group B must not overwrite group A's awaited id");
    BAHAMUT_REQUIRE(std::find(updated.initializedWorldGroupIds.begin(), updated.initializedWorldGroupIds.end(), kGroupB) != updated.initializedWorldGroupIds.end(), "group B must be recorded for arrival-time roster suppression");
    BAHAMUT_REQUIRE(updated.pendingBurstReplies == 2, "the dispatch must still add its owed reply");
}

TEST_CASE("World IPC dispatch with the initialized flag but no group id is inert", "[world][ipc-server]")
{
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    const std::string                                                              peerKey = "127.0.0.1:60001";

    bahamut::world::RecordDispatchedBackendSends(pending, peerKey, 91, 1, 1, std::nullopt, true);

    const auto created = pending.find(peerKey);
    BAHAMUT_REQUIRE(created != pending.end(), "a dispatch with replies owed should still create the entry");

    BAHAMUT_REQUIRE(created->second.initializedWorldGroupIds.empty(), "an initialized flag with no group id must record no group");
    BAHAMUT_REQUIRE(!created->second.waitForWorldGroupInit, "no group id means nothing to wait on");
    BAHAMUT_REQUIRE(created->second.waitForWorldGroupInitGroupId == 0, "no group id means no awaited id");
    BAHAMUT_REQUIRE(created->second.pendingBurstReplies == 1, "the dispatch must still record its owed reply");

    bahamut::world::RecordDispatchedBackendSends(pending, peerKey, 91, 1, 1, std::nullopt, true);

    const bahamut::world::DeferredBackendClientResponse& updated = pending.at(peerKey);
    BAHAMUT_REQUIRE(updated.initializedWorldGroupIds.empty(), "the existing-entry branch must also record no group");
    BAHAMUT_REQUIRE(updated.pendingBurstReplies == 2, "the second dispatch must still add its owed reply");
}

TEST_CASE("World initial group replay records only its attachment", "[world][ipc][ipc-server]")
{
    using namespace bahamut;
    constexpr std::uint32_t    sessionId = 77;
    constexpr std::uint64_t    groupId   = 0x100000000000AAAAULL;
    const ipc::IpcScope        scope{ ipc::MessageScope::Session, sessionId, 1, 1, tests::harness::ScopedIpcFixture::Nonce(3) };
    protocol::map::GroupHeader group;
    group.groupId     = groupId;
    group.typeId      = protocol::game::support::GROUP_TYPE_PARTY;
    const auto header = protocol::map::BuildGroupHeaderPacket(sessionId, 184, 0x11223344ULL, group);
    const auto end    = protocol::map::BuildGroupMembersEndPacket(sessionId, 184, 0x11223344ULL, groupId);
    const auto init   = protocol::map::BuildSynchGroupWorkValuesPacket(sessionId, groupId, "/_init", {});
    REQUIRE(header);
    REQUIRE(end);
    REQUIRE(init);
    std::vector<world::WorldClientPacketSend> sends{ { sessionId, *header }, { sessionId, *init } };
    for (auto& send : sends)
    {
        send.scope = scope;
        ++send.scope.attachmentGeneration;
    }
    world::DeferredBackendClientResponse response;
    response.sessionId           = sessionId;
    response.scope               = scope;
    response.pendingBurstReplies = 1;
    response.backendClientSends.push_back(*header);
    response.backendClientSends.push_back(*end);
    const std::string                                                     peerKey = "127.0.0.1:60000";
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    pending.emplace(peerKey, std::move(response));
    world::ReleasePendingBackendResponseGateForWorldGroupInit(pending, sessionId, sends);
    CHECK(pending.at(peerKey).initializedWorldGroupIds.empty());
    CHECK(pending.at(peerKey).pendingBurstReplies == 1);
    for (auto& send : sends)
    {
        send.scope = scope;
    }
    world::ReleasePendingBackendResponseGateForWorldGroupInit(pending, sessionId, sends);
    world::ReleasePendingBackendResponseGateForWorldGroupInit(pending, sessionId, sends);
    REQUIRE(pending.at(peerKey).initializedWorldGroupIds == std::vector<std::uint64_t>{ groupId });
    CHECK(pending.at(peerKey).pendingBurstReplies == 1);
    for (int index = 0; index < 2; ++index)
    {
        const auto next = world::TakeNextDeferredBackendClientSend(pending.at(peerKey));
        CHECK(next.status == world::DeferredBackendClientSendStatus::Ready);
        CHECK_FALSE(next.heldAfterSend);
    }
    CHECK_FALSE(pending.at(peerKey).waitForWorldGroupInit);
}

TEST_CASE("World group whose index equals the session id still waits for its init", "[world][ipc][ipc-server]")
{
    using namespace bahamut;
    constexpr std::uint32_t sessionId  = 5;
    const auto              takeRoster = [&](std::uint64_t groupId)
    {
        protocol::map::GroupHeader group;
        group.groupId     = groupId;
        group.typeId      = protocol::game::support::GROUP_TYPE_PARTY;
        const auto header = protocol::map::BuildGroupHeaderPacket(sessionId, 184, 0x11223344ULL, group);
        const auto end    = protocol::map::BuildGroupMembersEndPacket(sessionId, 184, 0x11223344ULL, groupId);
        REQUIRE(header);
        REQUIRE(end);
        world::DeferredBackendClientResponse response;
        response.sessionId = sessionId;
        response.backendClientSends.push_back(*header);
        response.backendClientSends.push_back(*end);
        CHECK(world::TakeNextDeferredBackendClientSend(response).status == world::DeferredBackendClientSendStatus::Ready);
        CHECK(world::TakeNextDeferredBackendClientSend(response).status == world::DeferredBackendClientSendStatus::Ready);
        return response.waitForWorldGroupInit;
    };
    // World ids share the 0x8000 nibble with a low counter that can equal a session id.
    CHECK(takeRoster(world::kWorldGroupIdHighBit | sessionId));
    CHECK_FALSE(takeRoster(protocol::game::support::kPlayerWorkGroupFlag | sessionId));
}

TEST_CASE("World IPC peer liveness never reports an endpoint that was never heard", "[world][ipc-server]")
{
    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        server = channelFixture.server;

    const bahamut::ipc::Ipp        neverHeardEndpoint(bahamut::ipc::ParseIp("127.0.0.9").value_or(0), 1989);
    std::vector<bahamut::ipc::Ipp> endpoints{ neverHeardEndpoint };

    std::vector<bahamut::ipc::Ipp> dead =
        server.TickPeerLiveness(bahamut::ipc::kIpcPeerTimeoutMillis * 1000, endpoints);

    BAHAMUT_REQUIRE(dead.empty(), "an endpoint never heard from must never be reported dead (boot grace)");
}

TEST_CASE("World IPC peer liveness reports a silent endpoint exactly once", "[world][ipc-server]")
{
    constexpr std::uint64_t kStartMillis = 2'000'000;
    const bahamut::ipc::Ipp mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;
    auto&                                        server   = channelFixture.server;

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::WorldIpcContext                                                context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);
    incoming.Receive(bahamut::ipc::IppMessage{
        mapIpp, incoming.Encode(context, mapIpp, bahamut::ipc::Heartbeat{}) });

    channelFixture.PumpIncoming(context, kStartMillis);

    server.CheckAssociationTimeouts(channelFixture.peers, kStartMillis + bahamut::ipc::kIpcPeerTimeoutMillis - 1);
    CHECK_FALSE(channelFixture.peers.Closure(mapIpp));
    server.CheckAssociationTimeouts(channelFixture.peers, kStartMillis + bahamut::ipc::kIpcPeerTimeoutMillis);
    const auto firstReport = channelFixture.peers.Closure(mapIpp);
    REQUIRE(firstReport);
    CHECK(firstReport->peer == mapIpp);
    CHECK(firstReport->reason == bahamut::ipc::IpcFaultReason::PeerUnavailable);
    CHECK_FALSE(channelFixture.peers.Current(mapIpp));
    server.CheckAssociationTimeouts(channelFixture.peers, kStartMillis + bahamut::ipc::kIpcPeerTimeoutMillis + 1);
    const auto secondReport = channelFixture.peers.Closure(mapIpp);
    REQUIRE(secondReport);
    CHECK(secondReport->peerIncarnation == firstReport->peerIncarnation);
    bahamut::ipc::IpcFault extra;
    CHECK_FALSE(channelFixture.channel.TryReceiveFault(extra));
}

TEST_CASE("World IPC peer liveness sends a heartbeat to each endpoint at cadence", "[world][ipc-server]")
{
    constexpr std::uint64_t kStartMillis = 3'000'000;
    const bahamut::ipc::Ipp endpointA(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);
    const bahamut::ipc::Ipp endpointB(bahamut::ipc::ParseIp("127.0.0.2").value_or(0), 1989);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;
    auto&                                        outgoing = channelFixture;
    auto&                                        server   = channelFixture.server;

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::WorldIpcContext                                                context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);
    incoming.Receive(bahamut::ipc::IppMessage{ endpointB, incoming.Encode(context, endpointB, bahamut::ipc::Heartbeat{}) });
    incoming.Receive(bahamut::ipc::IppMessage{ endpointA, incoming.Encode(context, endpointA, bahamut::ipc::Heartbeat{}) });

    channelFixture.PumpIncoming(context, kStartMillis);

    std::vector<bahamut::ipc::Ipp> endpoints{ endpointA, endpointB };
    static_cast<void>(server.TickPeerLiveness(kStartMillis, endpoints));

    std::vector<bahamut::ipc::Ipp> heardTargets;
    bahamut::ipc::IppMessage       sent;
    while (outgoing.TryTakePublished(sent))
    {
        if (bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(sent.payload).has_value())
        {
            heardTargets.push_back(sent.ipp);
        }
    }

    const bool sawA = std::find(heardTargets.begin(), heardTargets.end(), endpointA) != heardTargets.end();
    const bool sawB = std::find(heardTargets.begin(), heardTargets.end(), endpointB) != heardTargets.end();
    BAHAMUT_REQUIRE((sawA && sawB), "the first tick should send a Heartbeat to every heard-from endpoint");

    static_cast<void>(server.TickPeerLiveness(kStartMillis + bahamut::ipc::kIpcHeartbeatIntervalMillis - 1, endpoints));
    bahamut::ipc::IppMessage tooSoon;
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(tooSoon), "a tick before the cadence elapses must not resend heartbeats");
}

TEST_CASE("World IPC peer liveness sends no heartbeat to a never heard endpoint", "[world][ipc-server]")
{
    constexpr std::uint64_t kStartMillis = 3'500'000;
    const bahamut::ipc::Ipp neverHeardEndpoint(bahamut::ipc::ParseIp("127.0.0.9").value_or(0), 1989);

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        outgoing = channelFixture;
    auto&                                        server   = channelFixture.server;

    std::vector<bahamut::ipc::Ipp> endpoints{ neverHeardEndpoint };
    static_cast<void>(server.TickPeerLiveness(kStartMillis, endpoints));

    bahamut::ipc::IppMessage sent;
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(sent), "an endpoint never heard from must not receive a heartbeat");
}

} // namespace

TEST_CASE("replacement handshake waits for the owning map save confirmation", "[world][ipc][session][admission][ipc-server]")
{
    using bahamut::db::testing::Row;
    bahamut::db::testing::ScopedFakeDatabase                                       fake;
    const auto                                                                     routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry                                     registry(bahamut::world::WorldAdmissionConfig{ true, true, 1 });
    const auto                                                                     original      = AdmitLifecycleCharacter(fake, registry, routes, 777, 4800, 193, 0, "Original Character");
    const auto                                                                     oldGeneration = registry.GetZoneSession(4800)->registrationGeneration;
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    auto&                                                                          server   = channelFixture.server;
    const bahamut::net::TcpPeer                                                    oldPeer{ "192.0.2.40", 60000 };
    const bahamut::net::TcpPeer                                                    newPeer{ "192.0.2.40", 60001 };
    const auto                                                                     oldKey = bahamut::net::FormatTcpPeer(oldPeer);
    const auto                                                                     newKey = bahamut::net::FormatTcpPeer(newPeer);
    std::unordered_map<std::string, std::uint32_t>                                 sessions{ { oldKey, 4800 } };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peers{ { oldKey, *original.establishedIdentity } };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    auto                                                                           context = MakeContext(registry, routes, sessions, peers, pending);
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);

    fake.db.enqueueSelect({ "character_id" }, { Row{ std::uint64_t{ 4800 } } });
    fake.db.enqueueUpdate(1);
    const auto waiting = ProcessLifecyclePacket(registry, routes, *MakeSessionIdSubPacket(778));
    REQUIRE(waiting.Succeeded());
    REQUIRE(waiting.establishedIdentity.has_value());
    CHECK(waiting.clientSends.empty());
    REQUIRE(waiting.backendSends.size() == 1);
    REQUIRE(std::holds_alternative<bahamut::ipc::SessionEnd>(waiting.backendSends[0].message));
    CHECK_FALSE(registry.IsCurrentPeer(*original.establishedIdentity));
    sessions[newKey] = 4800;
    peers[newKey]    = *waiting.establishedIdentity;
    const auto ping  = MakePingPacket(4800, 1);
    REQUIRE(ping.has_value());
    CHECK(ProcessLifecyclePacket(registry, routes, *ping, original.establishedIdentity).error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch);
    const auto heldPing = ProcessLifecyclePacket(registry, routes, *ping, waiting.establishedIdentity);
    CHECK(heldPing.Succeeded());
    CHECK(heldPing.backendSends.empty());
    CHECK(heldPing.clientSends.empty());
    CHECK(server.DispatchScopedBackendSends(context, waiting.backendSends) == 1);
    const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
    CHECK(end.worldRegistrationGeneration == oldGeneration);
    const auto staleDisconnect = bahamut::world::HandleWorldPeerDisconnect(oldKey, registry, sessions, peers, pending, activity);
    CHECK_FALSE(staleDisconnect.backendSend.has_value());
    CHECK(registry.IsWaitingForSave(*waiting.establishedIdentity));
    bool close = false;
    CHECK_FALSE(bahamut::world::BuildWaitingWorldAdmissionResponse(newPeer, *waiting.establishedIdentity, registry, routes, pending, server, context, close).has_value());
    CHECK_FALSE(close);
    CHECK(fake.db.calls.size() == 6);

    PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionEndConfirm{ 4800, 0, 0, oldGeneration });
    REQUIRE(registry.GetRetiringMapOwner(4800) != nullptr);
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ 4800, 0, 0, oldGeneration + 1 });
    REQUIRE(registry.GetRetiringMapOwner(4800) != nullptr);
    CHECK(registry.GetZoneSession(4800) == nullptr);
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ 4800, 0, 0, oldGeneration });
    CHECK(registry.GetRetiringMapOwner(4800) == nullptr);
    fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
                          { Row{ std::uint64_t{ 193 }, std::uint64_t{ 184 }, std::string("Saved Character"), std::string{} } });
    fake.db.enqueueSelect({ "zone_id" });
    const auto response = bahamut::world::BuildWaitingWorldAdmissionResponse(newPeer, *waiting.establishedIdentity, registry, routes, pending, server, context, close);
    REQUIRE(response.has_value());
    CHECK_FALSE(close);
    const auto begin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB);
    CHECK(begin.isLogin);
    CHECK(begin.worldRegistrationGeneration != oldGeneration);
    CHECK(registry.GetZoneSession(4800)->currentZoneId == 184);
    CHECK(registry.GetSessionName(4800) == "Saved Character");
    CHECK(registry.IsCurrentPeer(*waiting.establishedIdentity));
    CHECK(fake.db.calls.size() == 8);
}

TEST_CASE("dead map recovery retries every retained owner at cadence", "[world][ipc][session][ipc-server]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4800, 193);
    StartZoneSession(registry, routes, 4801, 193);
    StartZoneSession(registry, routes, 4802, 184);
    const bahamut::ZoneEndpoint                                                    endpointA{ "127.0.0.1", 1989 };
    const bahamut::ZoneEndpoint                                                    endpointB{ "127.0.0.2", 1989 };
    const bahamut::ipc::Ipp                                                        mapA(bahamut::ipc::ParseIp(endpointA.serverIp).value(), endpointA.serverPort);
    const bahamut::ipc::Ipp                                                        mapB(bahamut::ipc::ParseIp(endpointB.serverIp).value(), endpointB.serverPort);
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    auto&                                                                          server   = channelFixture.server;
    std::unordered_map<std::string, std::uint32_t>                                 sessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peers;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    auto                                                                           context = MakeContext(registry, routes, sessions, peers, pending);
    channelFixture.Establish(context);
    const auto now = bahamut::ipc::SteadyMillisecondsNow();
    incoming.Receive(bahamut::ipc::IppMessage{ mapA, incoming.Encode(context, mapA, bahamut::ipc::Heartbeat{}) });
    channelFixture.PumpIncoming(context, now);
    const std::vector<bahamut::ipc::Ipp> endpoints{ mapA, mapB };
    const auto                           dead = server.TickPeerLiveness(now + bahamut::ipc::kIpcPeerTimeoutMillis, endpoints);
    REQUIRE(dead.size() == 1);
    REQUIRE(dead[0] == mapA);
    DrainOutgoing(outgoing);
    for (const auto sessionId : { 4800U, 4801U })
    {
        const auto lost = bahamut::world::HandleDeadMapSessionDisconnect(sessionId, endpointA, registry, peers, pending);
        CHECK_FALSE(lost.backendSend.has_value());
        REQUIRE(registry.GetRetiringMapOwner(sessionId) != nullptr);
    }
    REQUIRE(registry.ApplyClientDisconnect(4802).backendSend.has_value());
    const auto waiting = registry.ApplySessionId(*MakeSessionIdSubPacket(4800), bahamut::protocol::ConnectionType::Zone, 193, routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    incoming.Receive(bahamut::ipc::IppMessage{ mapB, incoming.Encode(context, mapB, bahamut::ipc::Heartbeat{}) });
    channelFixture.PumpIncoming(context, now + bahamut::ipc::kIpcPeerTimeoutMillis + 1);
    CHECK(outgoing.TakePublished().empty());
    incoming.Receive(bahamut::ipc::IppMessage{ mapA, incoming.Encode(context, mapA, bahamut::ipc::Heartbeat{}) });
    incoming.Receive(bahamut::ipc::IppMessage{ mapA, incoming.Encode(context, mapA, bahamut::ipc::Heartbeat{}) });
    const auto recoveredAt = now + bahamut::ipc::kIpcPeerTimeoutMillis + 2;
    channelFixture.PumpIncoming(context, recoveredAt);
    std::vector<bahamut::ipc::SessionEnd> probes;
    bahamut::ipc::IppMessage              sent;
    while (outgoing.TryTakePublished(sent))
    {
        CHECK(sent.ipp == mapA);
        const auto probe = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEnd>(sent.payload);
        REQUIRE(probe.has_value());
        REQUIRE(registry.GetRetiringMapOwner(probe->sessionId) != nullptr);
        CHECK(probe->worldRegistrationGeneration == registry.GetRetiringMapOwner(probe->sessionId)->registrationGeneration);
        probes.push_back(*probe);
    }
    REQUIRE(probes.size() == 2);
    CHECK(probes[0].sessionId != probes[1].sessionId);
    channelFixture.PumpIncoming(context, recoveredAt + 999);
    CHECK(outgoing.TakePublished().empty());
    channelFixture.PumpIncoming(context, recoveredAt + 1000);
    std::size_t repeatCount = 0;
    while (outgoing.TryTakePublished(sent))
    {
        CHECK(sent.ipp == mapA);
        const auto repeat = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEnd>(sent.payload);
        REQUIRE(repeat.has_value());
        CHECK(repeat->worldRegistrationGeneration == registry.GetRetiringMapOwner(repeat->sessionId)->registrationGeneration);
        ++repeatCount;
    }
    CHECK(repeatCount == 2);
    CHECK(registry.GetZoneSession(4800) == nullptr);
    CHECK(registry.ResumeWaitingAdmission(identity, routes).action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    for (const auto& probe : probes)
    {
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ probe.sessionId, 1, 0, probe.worldRegistrationGeneration });
        CHECK(registry.GetRetiringMapOwner(probe.sessionId) != nullptr);
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ probe.sessionId, 0, 0, probe.worldRegistrationGeneration });
        CHECK(registry.GetRetiringMapOwner(probe.sessionId) == nullptr);
    }
    CHECK(registry.ResumeWaitingAdmission(identity, routes).action == bahamut::world::WorldClientSessionAction::SessionStarted);
    CHECK(registry.ApplySessionId(*MakeSessionIdSubPacket(4801), bahamut::protocol::ConnectionType::Zone, 193, routes).action == bahamut::world::WorldClientSessionAction::SessionStarted);
    CHECK(registry.GetRetiringMapOwner(4802) != nullptr);
    CHECK(outgoing.TakePublished().empty());
}

namespace
{

bahamut::ipc::PeerNonce RecoveredNonce(std::uint8_t value)
{
    bahamut::ipc::PeerNonce nonce{};
    nonce[0] = value;
    return nonce;
}

// One Map endpoint whose association closes and bootstraps again through the production
// server calls, with the registry claiming character session keys.
struct RecoverableMapAssociation
{
    using Ipp = bahamut::ipc::Ipp;

    bahamut::db::testing::ScopedFakeDatabase fake;
    std::uint64_t                            now = bahamut::ipc::SteadyMillisecondsNow();
    const Ipp                                peer{ bahamut::ipc::ParseIp("127.0.0.1").value(), 1989 };
    bahamut::ipc::IpcTransport               transport{ {}, true, {}, [this]
                                                        {
                                              return now;
                                          } };
    bahamut::ipc::Channel channel{ transport };
    bahamut::ipc::IpcPeer peers{
        bahamut::ipc::IpcPeer::Role::World, channel, std::vector<Ipp>{ peer }, bahamut::crypto::IpcNonceGenerator{ [value = std::uint8_t{ 3 }](std::span<std::uint8_t> bytes) mutable
                                                                                                                   {
                                                                                                                       std::fill(bytes.begin(), bytes.end(), 0);
                                                                                                                       bytes.front() = value++;
                                                                                                                       return true;
                                                                                                                   } }
    };
    bahamut::world::IpcServer                                                      server{ channel };
    bahamut::world::WorldClientSessionRegistry                                     registry{ bahamut::world::WorldAdmissionConfig{ false, false, 0, true } };
    const bahamut::world::RouteTable                                               routes = MakeRouteTable();
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingResponses;
    bahamut::world::WorldIpcContext                                                context{ registry, routes, peerSessions, peerChannels, pendingResponses };

    RecoverableMapAssociation()
    {
        REQUIRE(transport.ConfigurePeer(peer));
        Bootstrap(2, 3);
        Flush();
        REQUIRE(peers.IsCurrent(peer, RecoveredNonce(3)));
        REQUIRE(server.BindAssociation(peers, peer));
        registry.BindIpcAssociation(Endpoint(), RecoveredNonce(3));
    }

    static bahamut::ZoneEndpoint Endpoint()
    {
        return { "127.0.0.1", 1989 };
    }

    void Bootstrap(std::uint8_t mapNonce, std::uint8_t incarnation)
    {
        const auto envelope = [](bahamut::ipc::AnyMessage message)
        {
            return bahamut::ipc::IpcEnvelope{ { bahamut::ipc::MessageScope::Bootstrap }, std::move(message) };
        };
        REQUIRE(peers.ProcessBootstrap(peer, envelope(bahamut::ipc::PeerHello{ RecoveredNonce(mapNonce) }), now));
        REQUIRE(peers.ProcessBootstrap(peer, envelope(bahamut::ipc::PeerReady{ RecoveredNonce(mapNonce), RecoveredNonce(incarnation) }), now));
    }

    void Flush()
    {
        static_cast<void>(transport.FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                                  {
                                                      return bahamut::ipc::SendResult::Accepted;
                                                  }));
        peers.Tick(now);
    }

    // A Ready for a second incarnation closes the first, and the server settles it as its pump does.
    void LosePeer(std::uint8_t mapNonce, std::uint8_t incarnation)
    {
        Bootstrap(mapNonce, incarnation);
        const auto fault = peers.Closure(peer);
        REQUIRE(fault);
        Flush();
        REQUIRE_FALSE(peers.Current(peer));
        REQUIRE(server.CloseAssociation(
            context, peers, *fault, [](const std::string&)
            {
            },
            [this](std::span<const bahamut::world::BackendSend> sends)
            {
                static_cast<void>(server.DispatchScopedBackendSends(context, sends));
            }));
    }

    void Recover(std::uint8_t incarnation)
    {
        peers.Tick(now);
        Flush();
        REQUIRE(peers.IsCurrent(peer, RecoveredNonce(incarnation)));
        REQUIRE(server.BindAssociation(peers, peer));
        registry.BindIpcAssociation(Endpoint(), RecoveredNonce(incarnation));
    }

    void QueueClaim()
    {
        fake.db.enqueueSelect({ "lock_wait_timeout" }, { bahamut::db::testing::Row{ std::uint64_t{ 50 } } });
        fake.db.enqueueUpdate(0);
        fake.db.enqueueUpdate(1);
        fake.db.enqueueUpdate(0);
    }

    // Admits a live session and publishes its Begin, as the listener path does.
    bahamut::ipc::IpcScope Admit(std::uint32_t id)
    {
        QueueClaim();
        const auto sessionFrame = MakeSessionIdSubPacket(id);
        REQUIRE(sessionFrame);
        const auto plan = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, routes);
        REQUIRE(plan.Succeeded());
        REQUIRE(plan.backendSend);
        REQUIRE(server.PublishBackendSend(context, *plan.backendSend) == bahamut::ipc::PublicationResult::Queued);
        const auto scope = plan.backendSend->scope;
        REQUIRE(registry.ApplyScopedSessionBeginConfirm(scope, { id, 0 }).Succeeded());
        return scope;
    }

    std::vector<bahamut::ipc::IpcEnvelope> TakeEnds()
    {
        std::vector<bahamut::ipc::IpcEnvelope> ends;
        static_cast<void>(transport.FlushOutbound(now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                                  {
                                                      const auto envelope = bahamut::ipc::DecodeEnvelope(bytes);
                                                      REQUIRE(envelope);
                                                      if (std::holds_alternative<bahamut::ipc::SessionEnd>(envelope->message))
                                                      {
                                                          ends.push_back(*envelope);
                                                      }
                                                      return bahamut::ipc::SendResult::Accepted;
                                                  }));
        peers.Tick(now);
        return ends;
    }

    bool Deliver(const bahamut::ipc::IpcEnvelope& envelope)
    {
        return server.ProcessValidatedEnvelope(context, peers, peer, envelope, now, [&](const Ipp& source, const bahamut::ipc::IpcEnvelope& received)
                                               {
                                                   if (const auto* confirm = std::get_if<bahamut::ipc::SessionEndConfirm>(&received.message))
                                                   {
                                                       server.HandleMessage_SessionEndConfirm(source, *confirm);
                                                       return true;
                                                   }
                                                   if (const auto* begun = std::get_if<bahamut::ipc::SessionBeginConfirm>(&received.message))
                                                   {
                                                       server.HandleMessage_SessionBeginConfirm(source, *begun);
                                                       return true;
                                                   }
                                                   return false;
                                               });
    }

    std::size_t Releases(std::uint32_t id) const
    {
        return static_cast<std::size_t>(std::count_if(fake.db.calls.begin(), fake.db.calls.end(), [&](const auto& call)
                                                      {
                                                          return call.query == bahamut::world::kReleaseCharacterSessionSql &&
                                                                 bahamut::db::testing::ParamAs<std::uint32_t>(call.params[0]) == id;
                                                      }));
    }

    // The ended owner's identity under the recovered association.
    static bahamut::ipc::IpcScope Recovered(bahamut::ipc::IpcScope scope, std::uint8_t incarnation)
    {
        scope.peerIncarnation = RecoveredNonce(incarnation);
        return scope;
    }

    // A confirmation under the ended incarnation or another attachment matches no owner.
    void CheckStaleRefused(const bahamut::ipc::IpcScope& endedScope, const bahamut::ipc::IpcScope& current, const bahamut::ipc::SessionEndConfirm& confirm)
    {
        CHECK_FALSE(Deliver({ endedScope, confirm }));
        auto otherAttachment = current;
        ++otherAttachment.attachmentGeneration;
        CHECK_FALSE(Deliver({ otherAttachment, confirm }));
    }
};

} // namespace

TEST_CASE("World retained End completes over a recovered Map association", "[world][ipc][session][ipc-server]")
{
    RecoverableMapAssociation map;
    const auto                old = map.Admit(4200);
    map.LosePeer(9, 4);
    REQUIRE(map.registry.GetZoneSession(4200) == nullptr);
    REQUIRE(map.registry.GetRetiringMapOwner(4200) != nullptr);
    map.Recover(4);

    // No admission waits on this owner, so only the recovery pass retries its End.
    const auto current = RecoverableMapAssociation::Recovered(old, 4);
    CHECK(map.registry.GetRetiringMapOwner(4200)->attachmentScope == current);
    map.server.TickScopedOwners(map.context, bahamut::ipc::SteadyMillisecondsNow() + 1500);
    const auto ends = map.TakeEnds();
    REQUIRE(ends.size() == 1);
    CHECK(ends.front().scope == current);
    const auto end = std::get<bahamut::ipc::SessionEnd>(ends.front().message);
    CHECK(end.sessionId == 4200);
    CHECK(end.worldRegistrationGeneration == old.worldRegistrationGeneration);

    const bahamut::ipc::SessionEndConfirm confirm{ 4200, 0, 0, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId };
    map.CheckStaleRefused(old, current, confirm);
    CHECK(map.registry.GetRetiringMapOwner(4200) != nullptr);
    CHECK(map.Releases(4200) == 0);
    REQUIRE(map.Deliver({ current, confirm }));
    CHECK(map.registry.GetRetiringMapOwner(4200) == nullptr);
    CHECK(map.Releases(4200) == 1);
    map.server.TickScopedOwners(map.context, bahamut::ipc::SteadyMillisecondsNow() + 3000);
    CHECK(map.TakeEnds().empty());
}

TEST_CASE("World waiting admission retries its End over a recovered Map association", "[world][ipc][session][ipc-server]")
{
    RecoverableMapAssociation map;
    const auto                old = map.Admit(4200);
    map.LosePeer(9, 4);
    map.Recover(4);
    const auto sessionFrame = MakeSessionIdSubPacket(4200);
    REQUIRE(sessionFrame);
    const auto waiting = map.registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, map.routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };

    // The waiting listener retry publishes the End, as the waiting response builder does.
    const auto retry = map.registry.ResumeWaitingAdmission(identity, map.routes, std::chrono::steady_clock::now() + std::chrono::seconds(2));
    REQUIRE(retry.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    REQUIRE(retry.backendSend);
    static_cast<void>(map.server.DispatchScopedBackendSends(map.context, std::span<const bahamut::world::BackendSend>(&*retry.backendSend, 1)));
    const auto current = RecoverableMapAssociation::Recovered(old, 4);
    const auto ends    = map.TakeEnds();
    REQUIRE(ends.size() == 1);
    CHECK(ends.front().scope == current);
    const auto end = std::get<bahamut::ipc::SessionEnd>(ends.front().message);
    CHECK(end.worldRegistrationGeneration == old.worldRegistrationGeneration);

    const bahamut::ipc::SessionEndConfirm confirm{ 4200, 0, 0, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId };
    map.CheckStaleRefused(old, current, confirm);
    CHECK(map.registry.GetRetiringMapOwner(4200) != nullptr);
    REQUIRE(map.Deliver({ current, confirm }));
    CHECK(map.registry.GetRetiringMapOwner(4200) == nullptr);
    CHECK(map.Releases(4200) == 1);

    // The released waiter admits a fresh registration on the recovered association.
    map.QueueClaim();
    const auto started = map.registry.ResumeWaitingAdmission(identity, map.routes, std::chrono::steady_clock::now() + std::chrono::seconds(3));
    REQUIRE(started.action == bahamut::world::WorldClientSessionAction::SessionStarted);
    REQUIRE(started.backendSend);
    CHECK(started.backendSend->scope.worldRegistrationGeneration != old.worldRegistrationGeneration);
    CHECK(started.backendSend->scope.peerIncarnation == RecoveredNonce(4));
    CHECK(map.server.PublishBackendSend(map.context, *started.backendSend) == bahamut::ipc::PublicationResult::Queued);
    CHECK(map.Releases(4200) == 1);
}

// Map's own acceptance of the superseded End is covered by "superseded End completes beside the live
// replacement on Map"; this case holds World's side of the join.
TEST_CASE("World superseded End keeps the replacement binding over a recovered Map association", "[world][ipc][session][ipc-server]")
{
    RecoverableMapAssociation map;
    const auto                old = map.Admit(4200);
    map.LosePeer(9, 4);
    map.Recover(4);
    const auto sessionFrame = MakeSessionIdSubPacket(4200);
    REQUIRE(sessionFrame);
    const auto waiting = map.registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, map.routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };

    // The stalled owner is released and the replacement admits while its End keeps retrying.
    map.QueueClaim();
    const auto releaseAt = std::chrono::steady_clock::now() + std::chrono::seconds(70);
    const auto started   = map.registry.ResumeWaitingAdmission(identity, map.routes, releaseAt);
    REQUIRE(started.action == bahamut::world::WorldClientSessionAction::SessionStarted);
    REQUIRE(started.backendSend);
    REQUIRE(map.registry.SupersededMapOwnerCount(4200) == 1);
    REQUIRE(map.registry.GetRetiringMapOwner(4200) == nullptr);
    const auto replacementScope = started.backendSend->scope;
    REQUIRE(map.server.PublishBackendSend(map.context, *started.backendSend) == bahamut::ipc::PublicationResult::Queued);
    static_cast<void>(map.TakeEnds());
    const auto before = *map.registry.GetZoneSession(4200);
    REQUIRE_FALSE(before.attachmentConfirmed);

    const auto current = RecoverableMapAssociation::Recovered(old, 4);
    const auto millis  = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(releaseAt.time_since_epoch()).count());
    map.server.TickScopedOwners(map.context, millis + 1500);
    const auto ends = map.TakeEnds();
    REQUIRE(ends.size() == 1);
    CHECK(ends.front().scope == current);
    const auto end = std::get<bahamut::ipc::SessionEnd>(ends.front().message);
    CHECK(end.worldRegistrationGeneration == old.worldRegistrationGeneration);

    const bahamut::ipc::SessionEndConfirm confirm{ 4200, 0, 0, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId };
    map.CheckStaleRefused(old, current, confirm);
    CHECK(map.registry.SupersededMapOwnerCount(4200) == 1);
    REQUIRE(map.Deliver({ current, confirm }));
    CHECK(map.registry.SupersededMapOwnerCount(4200) == 0);

    // The republished End leaves the replacement's binding alone, so its delayed Begin confirmation
    // still passes World's session gate after the superseded owner has confirmed.
    REQUIRE(map.Deliver({ replacementScope, bahamut::ipc::SessionBeginConfirm{ 4200, 0 } }));
    const auto* after = map.registry.GetZoneSession(4200);
    REQUIRE(after != nullptr);
    CHECK(after->registrationGeneration == before.registrationGeneration);
    CHECK(after->attachmentScope == before.attachmentScope);
    CHECK(after->attachmentScope == replacementScope);
    CHECK(after->attachmentConfirmed);
    CHECK(after->sessionKey == before.sessionKey);
    CHECK(map.Releases(4200) == 0);
}

TEST_CASE("ended handoff retries preserve the full destination", "[world][session][ipc][ipc-server]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4800, 193);
    const bahamut::ipc::ZoneTransferDestination destination{ 184, 2, 1.000F, 2.000F, 3.000F, 4.000F };
    const auto                                  transfer = registry.ApplyBackendWorldRequestZoneChange({ 4800, destination, 0, {}, { 0x495043, 30 }, registry.GetZoneSession(4800)->registrationGeneration }, routes);
    REQUIRE(transfer.backendSend.has_value());
    const auto generation = std::get<bahamut::ipc::SessionEnd>(transfer.backendSend->message).worldRegistrationGeneration;
    const auto waiting    = registry.ApplySessionId(*MakeSessionIdSubPacket(4800), bahamut::protocol::ConnectionType::Zone, 193, routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    CHECK_FALSE(waiting.backendSend.has_value());
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    const auto                             retry = registry.ResumeWaitingAdmission(identity, routes, std::chrono::steady_clock::now() + std::chrono::seconds(2));
    REQUIRE(retry.backendSend.has_value());
    const auto end = std::get<bahamut::ipc::SessionEnd>(retry.backendSend->message);
    CHECK(end.worldRegistrationGeneration == generation);
    CHECK(end.destination.destinationZoneId == destination.destinationZoneId);
    CHECK(end.destination.destinationSpawnType == destination.destinationSpawnType);
    CHECK(end.destination.destinationX == destination.destinationX);
    CHECK(end.destination.destinationY == destination.destinationY);
    CHECK(end.destination.destinationZ == destination.destinationZ);
    CHECK(end.destination.destinationRot == destination.destinationRot);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ 4800, 0, 0, generation, {}, end.requestId }, routes).Succeeded());
    CHECK(registry.GetRetiringMapOwner(4800) != nullptr);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ 4800, 0, 184, generation, {}, end.requestId }, routes).Succeeded());
    CHECK(registry.ResumeWaitingAdmission(identity, routes).action == bahamut::world::WorldClientSessionAction::SessionStarted);
}

TEST_CASE("waiting peer traffic refreshes activity before the silence sweep", "[world][session][ipc][ipc-server]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4800, 193);
    const auto waiting = registry.ApplySessionId(*MakeSessionIdSubPacket(4800), bahamut::protocol::ConnectionType::Zone, 193, routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    const bahamut::net::TcpPeer                                       peer{ "192.0.2.40", 60001 };
    const auto                                                        peerKey = bahamut::net::FormatTcpPeer(peer);
    std::unordered_map<std::string, std::uint32_t>                    sessions{ { peerKey, 4800 } };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers{
        { peerKey, { waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity{ { peerKey, { peer, 1, true } } };
    bahamut::world::PendingWorldClientPackets                                      packets;
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          outgoing = channelFixture;
    auto&                                                                          server   = channelFixture.server;
    bool                                                                           close    = false;
    CHECK_FALSE(bahamut::world::BuildWorldResponse(peer, {}, registry, routes, 193, sessions, peers, packets, pending, activity, server, &close).has_value());
    CHECK_FALSE(close);
    REQUIRE(activity.at(peerKey).lastActivityMillis > 1);
    CHECK_FALSE(activity.at(peerKey).linkDeadMarked);
    CHECK(bahamut::world::PlanWorldIdleSweep(activity.at(peerKey).lastActivityMillis, activity, 5000, 1000, peers, sessions).peersToClose.empty());
    CHECK(outgoing.TakePublished().empty());
    CHECK(registry.GetZoneSession(4800) == nullptr);
}

TEST_CASE("World late zero end confirm cannot end an authenticated replacement", "[world][ipc][session][ipc-server]")
{
    constexpr std::uint32_t                                                        characterId = 4800;
    constexpr std::uint32_t                                                        partnerId   = 4801;
    bahamut::db::testing::ScopedFakeDatabase                                       fake;
    auto                                                                           routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry                                     registry(bahamut::world::WorldAdmissionConfig{ true, true, 1 });
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    auto                                                                           context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const std::string       peerKey = "192.0.2.40:60000";
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);

    const auto admitted   = AdmitLifecycleCharacter(fake, registry, routes, 777, characterId, 193, 0, "Lifecycle A");
    peerSessions[peerKey] = admitted.sessionId;
    peerChannels[peerKey] = *admitted.establishedIdentity;
    static_cast<void>(ReplayLifecycleLogin(registry, routes, *admitted.establishedIdentity));
    const auto oldGeneration = registry.GetZoneSession(characterId)->registrationGeneration;
    REQUIRE(std::holds_alternative<std::shared_ptr<bahamut::db::BlobWrapper>>(fake.db.calls[0].params[0]));
    const auto oldCredentialDigest = std::get<std::shared_ptr<bahamut::db::BlobWrapper>>(fake.db.calls[0].params[0]);
    REQUIRE(oldCredentialDigest != nullptr);
    const auto teardown = bahamut::world::HandleWorldPeerDisconnect(
        peerKey, registry, peerSessions, peerChannels, pending, activity);
    REQUIRE(teardown.backendSend.has_value());
    const auto* oldEnd = std::get_if<bahamut::ipc::SessionEnd>(&teardown.backendSend->message);
    REQUIRE(oldEnd != nullptr);
    CHECK(oldEnd->sessionId == characterId);
    CHECK(oldEnd->destination.destinationZoneId == 0);
    CHECK(oldEnd->worldRegistrationGeneration == oldGeneration);
    CHECK(teardown.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 });
    REQUIRE(registry.GetZoneSession(characterId) == nullptr);
    CHECK(peerSessions.empty());
    CHECK(peerChannels.empty());

    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 0, oldGeneration });

    const auto replacement = AdmitLifecycleCharacter(fake, registry, routes, 778, characterId, 193, 0, "Lifecycle A");
    REQUIRE(std::holds_alternative<std::shared_ptr<bahamut::db::BlobWrapper>>(fake.db.calls[4].params[0]));
    const auto replacementCredentialDigest = std::get<std::shared_ptr<bahamut::db::BlobWrapper>>(fake.db.calls[4].params[0]);
    REQUIRE(replacementCredentialDigest != nullptr);
    CHECK(replacementCredentialDigest->toString() != oldCredentialDigest->toString());
    peerSessions[peerKey] = replacement.sessionId;
    peerChannels[peerKey] = *replacement.establishedIdentity;
    REQUIRE(registry.GetZoneSession(characterId)->registrationGeneration != oldGeneration);
    static_cast<void>(ReplayLifecycleLogin(registry, routes, *replacement.establishedIdentity));
    const auto        partner    = AdmitLifecycleCharacter(fake, registry, routes, 779, partnerId, 193, 0, "Lifecycle B");
    const std::string partnerKey = "192.0.2.40:60001";
    peerSessions[partnerKey]     = partner.sessionId;
    peerChannels[partnerKey]     = *partner.establishedIdentity;
    static_cast<void>(ReplayLifecycleLogin(registry, routes, *partner.establishedIdentity));
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::PartyInvite{ partnerId, bahamut::ipc::kPartyInviteByActorIdCommand, "", characterId });
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionBeginConfirm{ characterId, 0 });
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionBeginConfirm{ partnerId, 0 });
    REQUIRE(incoming.CompleteRecruitment(context, bahamut::ipc::GroupInviteResult{ characterId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }, bahamut::ipc::SteadyMillisecondsNow()).Succeeded());
    const auto login  = ReplayLifecycleLogin(registry, routes, *replacement.establishedIdentity);
    const auto header = std::find_if(login.clientPacketSends.begin(), login.clientPacketSends.end(), [](const auto& send)
                                     {
                                         return send.packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader);
                                     });
    REQUIRE(header != login.clientPacketSends.end());
    const auto token = bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(header->packet);
    REQUIRE(token.has_value());
    REQUIRE(*token != 0);
    CHECK(registry.GetZoneSession(characterId)->partyEntryToken == token);
    const auto partyBefore = registry.GetPartySnapshot(characterId);
    REQUIRE(partyBefore.has_value());
    REQUIRE((partyBefore->memberActorIds == std::vector<std::uint32_t>{ partnerId, characterId }));
    const auto before = *registry.GetZoneSession(characterId);
    CHECK(before.currentRoute == teardown.backendSend->target);
    DrainOutgoing(outgoing);

    // World-only control: the map echoes the captured end's session and destination.
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ oldEnd->sessionId, 0, oldEnd->destination.destinationZoneId, oldEnd->worldRegistrationGeneration, oldEnd->airshipTransfer, oldEnd->requestId });
    CheckLifecycleRegistration(registry, characterId, before, *partyBefore);
    bahamut::ipc::IppMessage unexpected;
    CHECK_FALSE(outgoing.TryTakePublished(unexpected));
    const auto chat = registry.BuildSelectedGroupChatPlan(characterId, { *token, "replacement message", {} });
    REQUIRE(chat.Succeeded());
    REQUIRE(chat.clientPacketSends.size() == 1);
    CHECK(chat.clientPacketSends[0].targetSessionId == partnerId);
    CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(chat.clientPacketSends[0], registry));
}

TEST_CASE("World routes airship context through exact confirmations", "[world][ipc][session][ipc-server]")
{
    constexpr std::uint32_t                    characterId = 4830;
    auto                                       routes      = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, characterId, 193);
    const auto                                                                     generation = registry.GetZoneSession(characterId)->registrationGeneration;
    const bahamut::ipc::AirshipTransferContext                                     transfer{ characterId, 0x11, 0x22, 7, 0x33, 0x44 };
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    auto                                                                           context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);

    INFO("The prepared request sends its exact identity to the source End");
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::WorldRequestZoneChange{ characterId, { 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 91, transfer, { 0x495043, 3 }, registry.GetZoneSession(characterId)->registrationGeneration });
    const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
    REQUIRE(generation != 0);
    REQUIRE(end.sessionId == characterId);
    REQUIRE(end.destination.destinationZoneId == 184);
    REQUIRE(end.worldRegistrationGeneration == generation);
    REQUIRE(end.airshipTransfer == transfer);
    REQUIRE(registry.GetZoneSession(characterId)->pendingAirshipTransfer == transfer);
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(registry.GetZoneSession(characterId)->arrivingAirshipTransfer));

    const bahamut::ipc::ZoneRequestId otherRequest{ end.requestId.word0, end.requestId.word1 + 1 };
    for (const auto& requestId : { bahamut::ipc::ZoneRequestId{}, otherRequest })
    {
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, generation, transfer, requestId });
        REQUIRE(registry.GetZoneSession(characterId)->pendingZoneRequest->requestId == end.requestId);
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
    }

    auto wrong = transfer;
    ++wrong.pendingVersion;
    for (const auto& echo : { bahamut::ipc::AirshipTransferContext{}, wrong })
    {
        INFO("A missing or wrong-version active EndConfirm cannot issue Begin");
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, generation, echo, end.requestId });
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
        REQUIRE(registry.GetZoneSession(characterId)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 });
        REQUIRE(registry.GetZoneSession(characterId)->pendingRoute.has_value());
        REQUIRE(registry.GetZoneSession(characterId)->pendingAirshipTransfer == transfer);
    }

    INFO("Only the exact source confirmation routes Begin and moves pending to arriving");
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, generation, transfer, end.requestId });
    const auto begin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB);
    REQUIRE(begin.sessionId == characterId);
    REQUIRE_FALSE(begin.isLogin);
    REQUIRE(begin.worldRegistrationGeneration == generation);
    REQUIRE(begin.airshipTransfer == transfer);
    REQUIRE_FALSE(registry.GetZoneSession(characterId)->pendingRoute.has_value());
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(registry.GetZoneSession(characterId)->pendingAirshipTransfer));
    REQUIRE(registry.GetZoneSession(characterId)->arrivingAirshipTransfer == transfer);

    for (const auto& confirm : {
             bahamut::ipc::SessionBeginConfirm{ characterId, 1, transfer, begin.requestId },
             bahamut::ipc::SessionBeginConfirm{ characterId, 0, wrong, begin.requestId },
             bahamut::ipc::SessionBeginConfirm{ characterId, 0, {}, begin.requestId },
             bahamut::ipc::SessionBeginConfirm{ characterId, 0, transfer, {} },
             bahamut::ipc::SessionBeginConfirm{ characterId, 0, transfer, otherRequest } })
    {
        INFO("Exact failure, mismatched success and missing context retain arrival ownership");
        PumpLifecycleMessage(incoming, context, mapB, confirm);
        REQUIRE(registry.GetZoneSession(characterId) != nullptr);
        REQUIRE(registry.GetZoneSession(characterId)->arrivingAirshipTransfer == transfer);
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
    }
    PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionBeginConfirm{ characterId, 0, transfer, begin.requestId });
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(registry.GetZoneSession(characterId)->arrivingAirshipTransfer));
    for (const auto& target : { mapA, mapB })
    {
        bahamut::ipc::IppMessage frame;
        REQUIRE(outgoing.TryTakePublished(frame));
        REQUIRE(frame.ipp == target);
        const auto terminal = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::WorldError>(frame.payload);
        REQUIRE(terminal.has_value());
        REQUIRE(terminal->errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
        REQUIRE(terminal->sessionGeneration == 91);
        REQUIRE(terminal->airshipTransfer == transfer);
        REQUIRE(terminal->requestId == end.requestId);
    }
    bahamut::ipc::IppMessage extra;
    REQUIRE_FALSE(outgoing.TryTakePublished(extra));

    INFO("Generic B to A to B remains routable under the same World registration");
    for (const std::uint32_t zone : { 193U, 184U })
    {
        const auto& source = zone == 193 ? mapB : mapA;
        const auto& target = zone == 193 ? mapA : mapB;
        PumpLifecycleMessage(incoming, context, source, bahamut::ipc::WorldRequestZoneChange{ characterId, { zone }, 0, {}, { 0x495043, zone }, registry.GetZoneSession(characterId)->registrationGeneration });
        const auto genericEnd = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, source);
        REQUIRE(genericEnd.worldRegistrationGeneration == generation);
        REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(genericEnd.airshipTransfer));
        PumpLifecycleMessage(incoming, context, source, bahamut::ipc::SessionEndConfirm{ characterId, 0, zone, generation, {}, genericEnd.requestId });
        const auto genericBegin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, target);
        REQUIRE(genericBegin.worldRegistrationGeneration == generation);
        REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(genericBegin.airshipTransfer));
        REQUIRE(registry.GetZoneSession(characterId)->currentZoneId == zone);
        PumpLifecycleMessage(incoming, context, target, bahamut::ipc::SessionBeginConfirm{ characterId, 0, {}, genericBegin.requestId });
        DrainOutgoing(outgoing);
    }

    INFO("Initial login discards retained travel identity and sends a context-free Begin");
    auto login                    = *registry.GetZoneSession(characterId);
    login.pendingAirshipTransfer  = transfer;
    login.arrivingAirshipTransfer = transfer;
    const auto initial            = bahamut::world::PlanInitialSessionBegin(login, routes, true);
    REQUIRE(initial.Succeeded());
    REQUIRE(initial.send.has_value());
    const auto* loginBegin = std::get_if<bahamut::ipc::SessionBegin>(&initial.send->message);
    REQUIRE(loginBegin != nullptr);
    REQUIRE(loginBegin->isLogin);
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(loginBegin->airshipTransfer));
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(login.pendingAirshipTransfer));
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(login.arrivingAirshipTransfer));
}

TEST_CASE("World refuses overlapping or invalid airship handoffs", "[world][ipc][session][ipc-server]")
{
    constexpr std::uint32_t                    characterId = 4831;
    auto                                       routes      = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, characterId, 193);
    const bahamut::ipc::AirshipTransferContext                                     transfer{ characterId, 0x11, 0x22, 7, 0x33, 0x44 };
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    auto                                                                           context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp              mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp              mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);
    auto                                 source = mapA;
    bahamut::ipc::WorldRequestZoneChange request{ characterId, { 184, 1, 5.0F, 6.0F, 7.0F, 8.0F }, 92, transfer, { 0x495043, 31 }, registry.GetZoneSession(characterId)->registrationGeneration };
    bool                                 definitive = false;

    SECTION("same exact airship request retries its pending handoff")
    {
        PumpLifecycleMessage(incoming, context, mapA, request);
        const auto first = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
        PumpLifecycleMessage(incoming, context, mapA, request);
        const auto retry = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
        REQUIRE(bahamut::ipc::ToBytes(first) == bahamut::ipc::ToBytes(retry));
        REQUIRE(registry.GetZoneSession(characterId)->pendingZoneRequest->requestId == request.requestId);
        REQUIRE(registry.GetZoneSession(characterId)->pendingAirshipTransfer == transfer);
        return;
    }

    SECTION("airship cannot replace a pending generic route")
    {
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::WorldRequestZoneChange{ characterId, { 184, 2, 1.0F, 2.0F, 3.0F, 4.0F }, 0, {}, { 0x495043, 5 }, registry.GetZoneSession(characterId)->registrationGeneration });
        static_cast<void>(TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA));
    }
    SECTION("airship cannot route while a retiring owner exists")
    {
        REQUIRE(registry.ApplyClientDisconnect(characterId).Succeeded());
        REQUIRE(registry.GetZoneSession(characterId) == nullptr);
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);
        const auto before = *registry.GetRetiringMapOwner(characterId);
        INFO("The retained owner returns an exact terminal refusal without installing a handoff");
        const auto plan = registry.ApplyBackendWorldRequestZoneChange(request, routes);
        REQUIRE_FALSE(plan.backendSend.has_value());
        REQUIRE(plan.backendSends.size() == 1);
        const auto* error = std::get_if<bahamut::ipc::WorldError>(&plan.backendSends.front().message);
        REQUIRE(error != nullptr);
        REQUIRE(before.currentRoute.has_value());
        REQUIRE(plan.backendSends.front().target == *before.currentRoute);
        REQUIRE(error->errorCode == bahamut::ipc::kWorldErrorZoneChangeAirshipRefused);
        REQUIRE(error->sessionGeneration == request.sessionGeneration);
        REQUIRE(error->airshipTransfer == transfer);
        REQUIRE(error->requestId == request.requestId);
        REQUIRE(registry.GetZoneSession(characterId) == nullptr);
        REQUIRE(registry.GetRetiringMapOwner(characterId)->registrationGeneration == before.registrationGeneration);
        REQUIRE(registry.GetRetiringMapOwner(characterId)->currentRoute == before.currentRoute);
        return;
    }
    SECTION("airship cannot replace arriving airship context")
    {
        PumpLifecycleMessage(incoming, context, mapA, request);
        const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, end.worldRegistrationGeneration, transfer, end.requestId });
        static_cast<void>(TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB));
        source                                = mapB;
        request.destination.destinationZoneId = 193;
        ++request.requestId.word1;
    }
    SECTION("generic request cannot replace pending airship context")
    {
        PumpLifecycleMessage(incoming, context, mapA, request);
        static_cast<void>(TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA));
        request.airshipTransfer               = {};
        request.destination.destinationZoneId = 166;
        ++request.requestId.word1;
    }
    SECTION("generic request cannot replace arriving airship context")
    {
        PumpLifecycleMessage(incoming, context, mapA, request);
        const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, end.worldRegistrationGeneration, transfer, end.requestId });
        static_cast<void>(TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB));
        source                                = mapB;
        request.airshipTransfer               = {};
        request.destination.destinationZoneId = 193;
        ++request.requestId.word1;
    }
    SECTION("malformed nonzero context is refused")
    {
        request.airshipTransfer.pendingVersion = 0;
    }
    SECTION("missing destination is an airship refusal")
    {
        request.destination.destinationZoneId = 999;
        definitive                            = true;
    }
    SECTION("same endpoint destination is an airship refusal")
    {
        request.destination.destinationZoneId = 166;
        definitive                            = true;
    }

    INFO("Refusal echoes request identity without changing the current handoff");
    const auto before = *registry.GetZoneSession(characterId);
    PumpLifecycleMessage(incoming, context, source, request);
    const auto error = TakeOnlyLifecycleMessage<bahamut::ipc::WorldError>(outgoing, source);
    REQUIRE(error.sessionId == characterId);
    REQUIRE(error.errorCode == (definitive ? bahamut::ipc::kWorldErrorZoneChangeAirshipRejected : bahamut::ipc::kWorldErrorZoneChangeAirshipRefused));
    REQUIRE(error.sessionGeneration == request.sessionGeneration);
    REQUIRE(error.airshipTransfer == request.airshipTransfer);
    const auto* after = registry.GetZoneSession(characterId);
    REQUIRE(after != nullptr);
    REQUIRE(after->currentZoneId == before.currentZoneId);
    REQUIRE(after->registrationGeneration == before.registrationGeneration);
    REQUIRE(after->currentRoute == before.currentRoute);
    REQUIRE(after->pendingRoute == before.pendingRoute);
    REQUIRE(after->pendingEndDestination.destinationZoneId == before.pendingEndDestination.destinationZoneId);
    REQUIRE(after->pendingEndDestination.destinationSpawnType == before.pendingEndDestination.destinationSpawnType);
    REQUIRE(after->pendingEndDestination.destinationX == before.pendingEndDestination.destinationX);
    REQUIRE(after->pendingEndDestination.destinationY == before.pendingEndDestination.destinationY);
    REQUIRE(after->pendingEndDestination.destinationZ == before.pendingEndDestination.destinationZ);
    REQUIRE(after->pendingEndDestination.destinationRot == before.pendingEndDestination.destinationRot);
    REQUIRE(after->pendingAirshipTransfer == before.pendingAirshipTransfer);
    REQUIRE(after->arrivingAirshipTransfer == before.arrivingAirshipTransfer);
    if (definitive)
    {
        // A now-routable resend cannot race the already published rejection.
        request.destination.destinationZoneId = 184;
        PumpLifecycleMessage(incoming, context, source, request);
        const auto repeated = TakeOnlyLifecycleMessage<bahamut::ipc::WorldError>(outgoing, source);
        REQUIRE(repeated.errorCode == bahamut::ipc::kWorldErrorZoneChangeAirshipRejected);
        REQUIRE(repeated.airshipTransfer == transfer);
        REQUIRE_FALSE(registry.GetZoneSession(characterId)->pendingRoute);
        REQUIRE(registry.GetZoneSession(characterId)->rejectedAirshipTransfers.size() == 1);
    }
}

TEST_CASE("World end confirm requires the current pending handoff", "[world][ipc][session][ipc-server]")
{
    constexpr std::uint32_t                    characterId = 4810;
    bahamut::db::testing::ScopedFakeDatabase   fake;
    auto                                       routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldAdmissionConfig{ true, true, 1 });
    const auto                                 admitted = AdmitLifecycleCharacter(fake, registry, routes, 787, characterId, 193, 0, "Lifecycle C");
    static_cast<void>(ReplayLifecycleLogin(registry, routes, *admitted.establishedIdentity));
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    auto                                                                           context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);

    SECTION("nonzero confirmation without a pending handoff is inert")
    {
        const auto before      = *registry.GetZoneSession(characterId);
        const auto partyBefore = *registry.GetPartySnapshot(characterId);
        REQUIRE_FALSE(before.pendingRoute.has_value());
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, before.registrationGeneration });
        CheckLifecycleRegistration(registry, characterId, before, partyBefore);
        bahamut::ipc::IppMessage unexpected;
        CHECK_FALSE(outgoing.TryTakePublished(unexpected));
    }

    SECTION("wrong destination cannot consume a real pending handoff")
    {
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::WorldRequestZoneChange{ characterId, { 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 0, {}, { 0x495043, 6 }, registry.GetZoneSession(characterId)->registrationGeneration });
        const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
        REQUIRE(end.destination.destinationZoneId == 184);
        const auto before      = *registry.GetZoneSession(characterId);
        const auto partyBefore = *registry.GetPartySnapshot(characterId);
        REQUIRE((before.pendingRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }));
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ end.sessionId, 0, 166, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId });
        CheckLifecycleRegistration(registry, characterId, before, partyBefore);
        bahamut::ipc::IppMessage unexpected;
        CHECK_FALSE(outgoing.TryTakePublished(unexpected));
    }

    SECTION("matching current confirm retains endpoint authorization and starts destination")
    {
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::WorldRequestZoneChange{ characterId, { 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 0, {}, { 0x495043, 7 }, registry.GetZoneSession(characterId)->registrationGeneration });
        const auto                            end         = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
        const auto                            before      = *registry.GetZoneSession(characterId);
        const auto                            partyBefore = *registry.GetPartySnapshot(characterId);
        const bahamut::ipc::SessionEndConfirm confirm{ end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration, end.airshipTransfer, end.requestId };
        PumpLifecycleMessage(incoming, context, mapB, confirm);
        CheckLifecycleRegistration(registry, characterId, before, partyBefore);
        bahamut::ipc::IppMessage unauthorized;
        REQUIRE_FALSE(outgoing.TryTakePublished(unauthorized));
        PumpLifecycleMessage(incoming, context, mapA, confirm);
        const auto begin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB);
        CHECK(begin.sessionId == characterId);
        CHECK_FALSE(begin.isLogin);
        CHECK(begin.worldRegistrationGeneration == before.registrationGeneration);
        const auto* current = registry.GetZoneSession(characterId);
        REQUIRE(current != nullptr);
        CHECK(current->registrationGeneration == before.registrationGeneration);
        CHECK(current->currentZoneId == end.destination.destinationZoneId);
        CHECK(current->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });
        CHECK_FALSE(current->pendingRoute.has_value());
        CHECK(registry.GetPartySnapshot(characterId)->groupId == partyBefore.groupId);
    }
}

TEST_CASE("World retains exact requests across disconnect ordering", "[world][ipc][session][ipc-server]")
{
    constexpr std::uint32_t                    characterId = 4832;
    const auto                                 routes      = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, characterId, 193);
    const auto                                 generation = registry.GetZoneSession(characterId)->registrationGeneration;
    const bahamut::ipc::WorldRequestZoneChange request{
        characterId, { 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 91, {}, { 0x495043, 32 }, generation
    };
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peers;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    auto                                                                           context = MakeContext(registry, routes, peers, channels, pending);
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);

    SECTION("unaccepted published request receives an exact replayable refusal")
    {
        REQUIRE(registry.ApplyClientDisconnect(characterId).backendSend.has_value());
        REQUIRE(registry.GetZoneSession(characterId) == nullptr);
        PumpLifecycleMessage(incoming, context, mapB, request);
        auto wrongGeneration = request;
        ++wrongGeneration.worldRegistrationGeneration;
        PumpLifecycleMessage(incoming, context, mapA, wrongGeneration);
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));

        PumpLifecycleMessage(incoming, context, mapA, request);
        const auto refusal = TakeOnlyLifecycleMessage<bahamut::ipc::WorldError>(outgoing, mapA);
        REQUIRE(refusal.errorCode == bahamut::ipc::kWorldErrorZoneChangeBusy);
        REQUIRE(refusal.requestId == request.requestId);
        REQUIRE(refusal.sessionGeneration == request.sessionGeneration);
        REQUIRE(refusal.airshipTransfer == request.airshipTransfer);
        PumpLifecycleMessage(incoming, context, mapA, request);
        const auto replay = TakeOnlyLifecycleMessage<bahamut::ipc::WorldError>(outgoing, mapA);
        REQUIRE(bahamut::ipc::ToBytes(replay) == bahamut::ipc::ToBytes(refusal));
        REQUIRE(registry.GetZoneSession(characterId) == nullptr);
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);
        REQUIRE(registry.GetRetiringMapOwner(characterId)->registrationGeneration == generation);
        REQUIRE_FALSE(registry.GetRetiringMapOwner(characterId)->pendingRoute.has_value());
    }
    SECTION("accepted request waits for the real exact Map session end confirmation")
    {
        const auto confirmSessionEnd = [&](const bahamut::ipc::SessionEnd& message)
        {
            auto                                       zones = MakeMapZoneRegistry();
            bahamut::map::SeededMapRuntime             runtime(zones);
            bahamut::tests::harness::ScopedMapEndpoint mapChannelFixture{ runtime };
            auto&                                      mapIncoming = mapChannelFixture;
            auto&                                      mapOutgoing = mapChannelFixture;
            mapChannelFixture.AttachExisting();
            REQUIRE(mapIncoming.Receive(mapIncoming.Encode(message)));
            mapChannelFixture.PumpIncoming();
            std::optional<bahamut::ipc::SessionEndConfirm> confirmation;
            std::vector<std::uint8_t>                      frame;
            while (mapOutgoing.TryTakePublished(frame))
            {
                if (const auto confirm = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(frame))
                {
                    REQUIRE_FALSE(confirmation.has_value());
                    confirmation = *confirm;
                }
                else
                {
                    REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(frame).has_value());
                }
            }
            REQUIRE(confirmation.has_value());
            REQUIRE(confirmation->errorCode == 0);
            REQUIRE(confirmation->requestId == request.requestId);
            return *confirmation;
        };
        PumpLifecycleMessage(incoming, context, mapA, request);
        auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
        REQUIRE(end.requestId == request.requestId);
        bool arriving = false;
        SECTION("pending request")
        {
        }
        SECTION("arriving request")
        {
            PumpLifecycleMessage(incoming, context, mapA, confirmSessionEnd(end));
            const auto begin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB);
            REQUIRE(begin.requestId == request.requestId);
            arriving = true;
        }
        const auto disconnect       = registry.ApplyClientDisconnect(characterId);
        auto       retiringEndpoint = mapA;
        if (arriving)
        {
            REQUIRE(disconnect.backendSend.has_value());
            end              = std::get<bahamut::ipc::SessionEnd>(disconnect.backendSend->message);
            retiringEndpoint = mapB;
        }
        else
        {
            REQUIRE_FALSE(disconnect.backendSend.has_value());
        }
        PumpLifecycleMessage(incoming, context, mapA, request);
        auto changedDestination                          = request;
        changedDestination.destination.destinationZoneId = 166;
        PumpLifecycleMessage(incoming, context, mapA, changedDestination);
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);
        PumpLifecycleMessage(incoming, context, retiringEndpoint, confirmSessionEnd(end));
        const auto terminal = TakeOnlyLifecycleMessage<bahamut::ipc::WorldError>(outgoing, mapA);
        REQUIRE(terminal.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
        REQUIRE(terminal.requestId == request.requestId);
        REQUIRE(terminal.sessionGeneration == request.sessionGeneration);
        REQUIRE(registry.GetRetiringMapOwner(characterId) == nullptr);
    }
}

TEST_CASE("World ends the session when generic destination admission fails", "[world][ipc][session][ipc-server]")
{
    constexpr std::uint32_t                    characterId = 4833;
    const auto                                 routes      = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, characterId, 193);
    const auto                                 generation = registry.GetZoneSession(characterId)->registrationGeneration;
    const bahamut::ipc::WorldRequestZoneChange request{
        characterId, { 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 91, {}, { 0x495043, 33 }, generation
    };
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peers;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    auto                                                                           context = MakeContext(registry, routes, peers, channels, pending);
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);

    PumpLifecycleMessage(incoming, context, mapA, request);
    const auto end = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, generation, {}, end.requestId });
    const auto begin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB);
    REQUIRE(begin.requestId == request.requestId);
    REQUIRE(registry.GetZoneSession(characterId)->arrivingZoneRequest.has_value());

    SECTION("a failure that is not the destination's exact one leaves the arrival untouched")
    {
        PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionBeginConfirm{ characterId, 1, {}, { 0x495043, 99 } });
        PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionBeginConfirm{ characterId, 1, {}, {} });
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionBeginConfirm{ characterId, 1, {}, begin.requestId });
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
        REQUIRE(registry.GetZoneSession(characterId) != nullptr);
        REQUIRE(registry.GetZoneSession(characterId)->arrivingZoneRequest.has_value());
    }
    SECTION("the exact failure releases the destination writer and answers the source")
    {
        PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionBeginConfirm{ characterId, 1, {}, begin.requestId });
        REQUIRE(registry.GetZoneSession(characterId) == nullptr);
        const auto* owner = registry.GetRetiringMapOwner(characterId);
        REQUIRE(owner != nullptr);
        REQUIRE((owner->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }));
        const auto release = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapB);
        REQUIRE(release.sessionId == characterId);
        REQUIRE(release.requestId == request.requestId);
        REQUIRE(release.destination.destinationZoneId == 0);
        REQUIRE(release.worldRegistrationGeneration == generation);

        PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionEndConfirm{ characterId, 0, 0, generation, {}, request.requestId });
        const auto terminal = TakeOnlyLifecycleMessage<bahamut::ipc::WorldError>(outgoing, mapA);
        REQUIRE(terminal.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
        REQUIRE(terminal.requestId == request.requestId);
        REQUIRE(terminal.sessionGeneration == request.sessionGeneration);
        REQUIRE(registry.GetRetiringMapOwner(characterId) == nullptr);
    }
    SECTION("a normal disconnect owner on a healthy map is not resent")
    {
        INFO("A repeated End would discard a dirty position save the map still retains");
        REQUIRE(registry.ApplyClientDisconnect(characterId).backendSend.has_value());
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);
        const auto later = bahamut::ipc::SteadyMillisecondsNow() + 5000;
        channelFixture.PumpIncoming(context, later);
        channelFixture.PumpIncoming(context, later + 5000);
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);
    }
    SECTION("a held cleanup End keeps retrying on a healthy map until the exact confirmation")
    {
        PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionBeginConfirm{ characterId, 1, {}, begin.requestId });
        const auto release = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapB);

        INFO("The destination holds the End and answers with an error confirmation");
        PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionEndConfirm{ characterId, 1, 0, generation, {}, request.requestId });
        bahamut::ipc::IppMessage unexpected;
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);

        INFO("Normal pumps past the interval retry it with no recovery event and no direct registry call");
        const auto later = bahamut::ipc::SteadyMillisecondsNow() + 5000;
        channelFixture.PumpIncoming(context, later);
        const auto retry = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapB);
        REQUIRE(retry.requestId == release.requestId);
        REQUIRE(retry.worldRegistrationGeneration == release.worldRegistrationGeneration);
        REQUIRE(retry.destination.destinationZoneId == 0);
        channelFixture.PumpIncoming(context, later + 999);
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
        channelFixture.PumpIncoming(context, later + 1000);
        static_cast<void>(TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapB));

        INFO("The exact confirmation answers the source and stops the retries");
        PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionEndConfirm{ characterId, 0, 0, generation, {}, request.requestId });
        const auto terminal = TakeOnlyLifecycleMessage<bahamut::ipc::WorldError>(outgoing, mapA);
        REQUIRE(terminal.requestId == request.requestId);
        REQUIRE(registry.GetRetiringMapOwner(characterId) == nullptr);
        channelFixture.PumpIncoming(context, later + 10000);
        REQUIRE_FALSE(outgoing.TryTakePublished(unexpected));
    }
}

TEST_CASE("World replacement handoff cannot consume the old identical confirmation", "[world][ipc][session][ipc-server]")
{
    constexpr std::uint32_t                    characterId = 4820;
    bahamut::db::testing::ScopedFakeDatabase   fake;
    auto                                       routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldAdmissionConfig{ true, true, 1 });
    const auto                                 admitted = AdmitLifecycleCharacter(fake, registry, routes, 797, characterId, 193, 0, "Lifecycle D");
    static_cast<void>(ReplayLifecycleLogin(registry, routes, *admitted.establishedIdentity));
    const auto                                                                     oldGeneration = registry.GetZoneSession(characterId)->registrationGeneration;
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ MakeRouteTable() };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    const std::string                                                              peerKey  = "192.0.2.40:60002";
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions{ { peerKey, admitted.sessionId } };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels{ { peerKey, *admitted.establishedIdentity } };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    auto                                                                           context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::WorldRequestZoneChange{ characterId, { 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 0, {}, { 0x495043, 8 }, registry.GetZoneSession(characterId)->registrationGeneration });
    const auto oldEnd = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
    REQUIRE(oldEnd.destination.destinationZoneId == 184);
    REQUIRE(oldEnd.worldRegistrationGeneration == oldGeneration);
    const auto teardown = bahamut::world::HandleWorldPeerDisconnect(
        peerKey, registry, peerSessions, peerChannels, pending, activity);
    CHECK_FALSE(teardown.backendSend.has_value());
    REQUIRE(registry.GetZoneSession(characterId) == nullptr);

    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ characterId, 0, oldEnd.destination.destinationZoneId, oldGeneration, oldEnd.airshipTransfer, oldEnd.requestId });
    DrainOutgoing(outgoing);

    // Model the destination saved by the old map end; this fixture executes World only.
    const auto replacement = AdmitLifecycleCharacter(fake, registry, routes, 798, characterId, 193, oldEnd.destination.destinationZoneId, "Lifecycle D");
    peerSessions[peerKey]  = replacement.sessionId;
    peerChannels[peerKey]  = *replacement.establishedIdentity;
    REQUIRE(registry.GetZoneSession(characterId)->registrationGeneration != oldGeneration);
    REQUIRE((registry.GetZoneSession(characterId)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }));
    static_cast<void>(ReplayLifecycleLogin(registry, routes, *replacement.establishedIdentity));
    PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::WorldRequestZoneChange{ characterId, { 193, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 0, {}, { 0x495043, 9 }, registry.GetZoneSession(characterId)->registrationGeneration });
    const auto returnEnd = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapB);
    PumpLifecycleMessage(incoming, context, mapB, bahamut::ipc::SessionEndConfirm{ returnEnd.sessionId, 0, returnEnd.destination.destinationZoneId, returnEnd.worldRegistrationGeneration, returnEnd.airshipTransfer, returnEnd.requestId });
    const auto returnBegin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapA);
    CHECK(returnBegin.sessionId == characterId);
    CHECK_FALSE(returnBegin.isLogin);
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionBeginConfirm{ characterId, 0, {}, returnBegin.requestId });
    DrainOutgoing(outgoing);
    REQUIRE((registry.GetZoneSession(characterId)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }));
    PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::WorldRequestZoneChange{ characterId, oldEnd.destination, 0, {}, { 0x495043, 10 }, registry.GetZoneSession(characterId)->registrationGeneration });
    const auto newEnd = TakeOnlyLifecycleMessage<bahamut::ipc::SessionEnd>(outgoing, mapA);
    REQUIRE(newEnd.sessionId == oldEnd.sessionId);
    REQUIRE(newEnd.destination.destinationZoneId == oldEnd.destination.destinationZoneId);
    REQUIRE(newEnd.worldRegistrationGeneration == registry.GetZoneSession(characterId)->registrationGeneration);
    REQUIRE(newEnd.worldRegistrationGeneration != oldEnd.worldRegistrationGeneration);
    CHECK(returnBegin.worldRegistrationGeneration == newEnd.worldRegistrationGeneration);
    const auto before      = *registry.GetZoneSession(characterId);
    const auto partyBefore = *registry.GetPartySnapshot(characterId);
    REQUIRE((before.pendingRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }));

    SECTION("ended registration confirm cannot advance the identical new handoff")
    {
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ oldEnd.sessionId, 0, oldEnd.destination.destinationZoneId, oldEnd.worldRegistrationGeneration, oldEnd.airshipTransfer, oldEnd.requestId });
        CheckLifecycleRegistration(registry, characterId, before, partyBefore);
        bahamut::ipc::IppMessage unexpected;
        CHECK_FALSE(outgoing.TryTakePublished(unexpected));
    }

    SECTION("replacement's matching current confirm advances its handoff")
    {
        PumpLifecycleMessage(incoming, context, mapA, bahamut::ipc::SessionEndConfirm{ newEnd.sessionId, 0, newEnd.destination.destinationZoneId, newEnd.worldRegistrationGeneration, newEnd.airshipTransfer, newEnd.requestId });
        const auto begin = TakeOnlyLifecycleMessage<bahamut::ipc::SessionBegin>(outgoing, mapB);
        CHECK(begin.sessionId == characterId);
        CHECK_FALSE(begin.isLogin);
        CHECK(begin.worldRegistrationGeneration == before.registrationGeneration);
        const auto* current = registry.GetZoneSession(characterId);
        REQUIRE(current != nullptr);
        CHECK(current->registrationGeneration == before.registrationGeneration);
        CHECK(current->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });
        CHECK_FALSE(current->pendingRoute.has_value());
    }
}

TEST_CASE("PartySync replies never settle an owed client reply", "[world][ipc][party][ipc-server]")
{
    constexpr std::uint32_t     kLeader = 4200;
    constexpr std::uint32_t     kMember = 4400;
    const bahamut::net::TcpPeer peer{ "127.0.0.1", 5000 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
    const bahamut::ipc::Ipp     mapIpp(bahamut::ipc::ParseIp("127.0.0.1").value_or(0), 1989);

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, kLeader, 193);
    StartZoneSession(registry, routeTable, kMember, 193);
    REQUIRE(registry.ApplyBackendPartyInvite({ kLeader, 1, "", kMember }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { kMember, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());

    bahamut::tests::harness::ScopedWorldEndpoint channelFixture{ MakeRouteTable() };
    auto&                                        incoming = channelFixture;
    auto&                                        outgoing = channelFixture;
    auto&                                        server   = channelFixture.server;

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    peerChannels[peerKey] = bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kLeader };
    bahamut::world::WorldIpcContext context =
        MakeContext(registry, routeTable, peerSessions, peerChannels, pendingBackendResponses);
    channelFixture.Establish(context);

    const auto reply  = MakeTaggedRelayPacket(kLeader, 1);
    const auto stream = reply.has_value() ? MakeStream({ *reply }) : std::nullopt;
    REQUIRE(stream.has_value());
    const auto registerRequest = [&]()
    {
        bahamut::world::DeferredBackendClientResponse pending;
        pending.sessionId           = kLeader;
        pending.scope               = registry.CaptureIpcScope(kLeader);
        pending.backendSendCount    = 1;
        pending.pendingBurstReplies = 1;
        pendingBackendResponses.insert_or_assign(peerKey, std::move(pending));
    };

    SECTION("a handoff PartySync dispatched before the request registers")
    {
        PumpLifecycleMessage(incoming, context, mapIpp, bahamut::ipc::SessionBeginConfirm{ kMember, 0 });
        bahamut::ipc::IppMessage sent;
        REQUIRE(outgoing.TryTakePublished(sent));
        REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::PartySync>(sent.payload).has_value());
        registerRequest();
        PumpLifecycleMessage(incoming, context, mapIpp, bahamut::ipc::ClientBoundPackets{ kLeader, *stream, true });
        CHECK(pendingBackendResponses.at(peerKey).pendingBurstReplies == 1);
        CHECK(pendingBackendResponses.at(peerKey).backendClientSends.size() == 1);
        PumpLifecycleMessage(incoming, context, mapIpp, bahamut::ipc::ClientBoundPackets{ kLeader, *stream });
        CHECK(pendingBackendResponses.at(peerKey).pendingBurstReplies == 0);
        CHECK(pendingBackendResponses.at(peerKey).backendClientSends.size() == 2);
    }

    SECTION("an unsolicited reply with no waiting request still delivers its packets")
    {
        PumpLifecycleMessage(incoming, context, mapIpp, bahamut::ipc::ClientBoundPackets{ kLeader, *stream, true });
        REQUIRE(pendingBackendResponses.contains(peerKey));
        CHECK(pendingBackendResponses.at(peerKey).pendingBurstReplies == 0);
        CHECK(pendingBackendResponses.at(peerKey).backendClientSends.size() == 1);
    }

    SECTION("a login replay with another session's PartySync owes only the relayed login")
    {
        // The representative member differs from the logging-in session.
        const std::vector<bahamut::world::BackendSend> sends{
            { bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }, bahamut::ipc::PartySync{ kLeader, 1, kLeader, { kLeader, kMember } }, registry.CaptureIpcScope(kLeader) },
            { bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }, bahamut::ipc::ClientPacketRelay{ kMember, {} }, registry.CaptureIpcScope(kMember) },
        };
        CHECK(server.DispatchScopedBackendSends(context, sends) == 1);
    }
}

TEST_CASE("player search social queries collect across maps and expire", "[world][search][ipc-server]")
{
    using namespace bahamut;
    db::testing::ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(social::kLoadBlacklistSql),
                     { "id", "slot", "name", "target_character_id" });
    auto                              routes = MakeRouteTable();
    world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 184);
    registry.SetSessionName(4200, "Requester");
    registry.SetSessionName(4300, "Remote Player");
    bahamut::tests::harness::ScopedWorldEndpoint                          channelFixture{ MakeRouteTable() };
    auto&                                                                 incoming = channelFixture;
    auto&                                                                 outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                        peerSessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    auto                                                                  context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const ipc::Ipp             mapA(*ipc::ParseIp("127.0.0.1"), 1989);
    const ipc::Ipp             mapB(*ipc::ParseIp("127.0.0.2"), 1989);
    ipc::SocialPresenceRequest request;
    request.sessionId         = 4200;
    request.sessionGeneration = 8;
    request.requestId         = 19;
    request.playerSearch      = true;
    request.searchFilters.resize(264, 0);
    REQUIRE(incoming.Receive({ mapA, incoming.Encode(context, mapA, request) }));
    channelFixture.PumpIncoming(context, 100);
    std::vector<ipc::IppMessage> fanout;
    ipc::IppMessage              sent;
    while (outgoing.TryTakePublished(sent))
    {
        fanout.push_back(sent);
    }
    REQUIRE(fanout.size() == 2);
    std::uint64_t queryId = 0;
    for (const auto& send : fanout)
    {
        const auto query = bahamut::tests::harness::EnvelopeBody<ipc::PlayerSearchPeerCollectRequest>(send.payload);
        REQUIRE(query);
        REQUIRE(query->targetCharacterIds.size() == 1);
        CHECK(query->requesterName == "Requester");
        const auto envelope = ipc::DecodeEnvelope(send.payload);
        REQUIRE(envelope);
        CHECK(envelope->scope.kind == ipc::MessageScope::Peer);
        if (send.ipp == mapA)
        {
            CHECK(query->targetCharacterIds[0] == 4200);
        }
        else
        {
            CHECK(send.ipp == mapB);
            CHECK(query->targetCharacterIds[0] == 4300);
        }
        queryId = query->queryId;
    }
    ipc::PlayerSearchPeerCollectResult reply;
    reply.sessionId = 4200;
    reply.queryId   = queryId;
    SECTION("both maps finish")
    {
        REQUIRE(incoming.Receive({ mapA, incoming.Encode(context, mapA, reply) }));
        channelFixture.PumpIncoming(context, 101);
        CHECK_FALSE(outgoing.TryTakePublished(sent));
        protocol::game::support::PlayerSearchResult row;
        row.characterId = 4300;
        row.name        = "Remote Player";
        row.status      = 1;
        reply.searchRows.push_back(row);
        REQUIRE(incoming.Receive({ mapB, incoming.Encode(context, mapB, reply) }));
        channelFixture.PumpIncoming(context, 102);
        const auto result = TakeOnlyLifecycleMessage<ipc::SocialPresenceResult>(outgoing, mapA);
        CHECK(result.requestId == 19);
        CHECK(result.sessionGeneration == 8);
        REQUIRE(result.searchRows.size() == 1);
        CHECK(result.searchRows[0].name == "Remote Player");
        CHECK_FALSE(result.searchFailed);
    }
    SECTION("requester blocking is checked again at delivery")
    {
        fake.db.onSelect(std::string(social::kLoadBlacklistSql),
                         { "id", "slot", "name", "target_character_id" },
                         { { std::uint64_t(1), std::uint64_t(0), std::string("Old Target Name"), std::uint64_t(4300) } });
        REQUIRE(incoming.Receive({ mapA, incoming.Encode(context, mapA, reply) }));
        channelFixture.PumpIncoming(context, 101);
        protocol::game::support::PlayerSearchResult row;
        row.characterId = 4300;
        row.name        = "Remote Player";
        reply.searchRows.push_back(row);
        REQUIRE(incoming.Receive({ mapB, incoming.Encode(context, mapB, reply) }));
        channelFixture.PumpIncoming(context, 102);
        const auto result = TakeOnlyLifecycleMessage<ipc::SocialPresenceResult>(outgoing, mapA);
        CHECK(result.searchRows.empty());
        CHECK_FALSE(result.searchFailed);
    }
    SECTION("a missing map finishes with the error flag")
    {
        REQUIRE(incoming.Receive({ mapA, incoming.Encode(context, mapA, reply) }));
        channelFixture.PumpIncoming(context, 101);
        channelFixture.PumpIncoming(context, 100 + protocol::game::support::kPlayerSearchTimeoutMillis);
        const auto result = TakeOnlyLifecycleMessage<ipc::SocialPresenceResult>(outgoing, mapA);
        CHECK(result.requestId == 19);
        CHECK(result.searchFailed);
        CHECK(result.searchRows.empty());
    }
    SECTION("an unexpected sender cannot satisfy the query")
    {
        const ipc::Ipp stranger(*ipc::ParseIp("127.0.0.3"), 1989);
        const auto     unexpected = ipc::EncodeEnvelope({ ipc::MessageScope::Peer, 0, 0, 0, bahamut::tests::harness::ScopedIpcFixture::Nonce(3) }, reply);
        REQUIRE(unexpected);
        REQUIRE_FALSE(incoming.Receive({ stranger, *unexpected }));
        channelFixture.PumpIncoming(context, 101);
        CHECK_FALSE(outgoing.TryTakePublished(sent));
        channelFixture.PumpIncoming(context, 100 + protocol::game::support::kPlayerSearchTimeoutMillis);
        const auto result = TakeOnlyLifecycleMessage<ipc::SocialPresenceResult>(outgoing, mapA);
        CHECK(result.searchFailed);
    }
}

TEST_CASE("player search skips map owners awaiting session end confirmation", "[world][search][session][ipc-server]")
{
    using namespace bahamut;
    db::testing::ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(social::kLoadBlacklistSql),
                     { "id", "slot", "name", "target_character_id" });
    auto                              routes = MakeRouteTable();
    world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 166);
    // 4400 ends beside live candidates; 4500 is the only owner left on map B.
    StartZoneSession(registry, routes, 4400, 166);
    StartZoneSession(registry, routes, 4500, 184);
    registry.SetSessionName(4200, "Requester");
    registry.SetSessionName(4300, "Live Player");
    REQUIRE(registry.ApplyClientDisconnect(4400).backendSend.has_value());
    REQUIRE(registry.ApplyClientDisconnect(4500).backendSend.has_value());
    REQUIRE(registry.GetRetiringMapOwner(4400) != nullptr);
    REQUIRE(registry.GetRetiringMapOwner(4500) != nullptr);
    bahamut::tests::harness::ScopedWorldEndpoint                          channelFixture{ MakeRouteTable() };
    auto&                                                                 incoming = channelFixture;
    auto&                                                                 outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                        peerSessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    auto                                                                  context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const ZoneEndpoint         endpointA{ "127.0.0.1", 1989 };
    const ZoneEndpoint         endpointB{ "127.0.0.2", 1989 };
    const ipc::Ipp             mapA(*ipc::ParseIp(endpointA.serverIp), endpointA.serverPort);
    const ipc::Ipp             mapB(*ipc::ParseIp(endpointB.serverIp), endpointB.serverPort);
    ipc::SocialPresenceRequest request;
    request.sessionId         = 4200;
    request.sessionGeneration = 8;
    request.requestId         = 19;
    request.playerSearch      = true;
    request.searchFilters.resize(264, 0);
    REQUIRE(incoming.Receive({ mapA, incoming.Encode(context, mapA, request) }));
    channelFixture.PumpIncoming(context, 100);
    const auto                 query   = TakeOnlyLifecycleMessage<ipc::PlayerSearchPeerCollectRequest>(outgoing, mapA);
    std::vector<std::uint32_t> targets = query.targetCharacterIds;
    std::sort(targets.begin(), targets.end());
    INFO("only live sessions routed to map A are searched; map B holds no live candidate");
    REQUIRE(targets == std::vector<std::uint32_t>{ 4200, 4300 });

    // A stale row for the ended owner is rejected with the live result kept.
    ipc::PlayerSearchPeerCollectResult reply;
    reply.sessionId = 4200;
    reply.queryId   = query.queryId;
    const std::vector<std::pair<std::uint32_t, std::string>> rows{ { 4300, "Live Player" }, { 4400, "Ended Player" } };
    for (const auto& [id, name] : rows)
    {
        protocol::game::support::PlayerSearchResult row;
        row.characterId = id;
        row.name        = name;
        reply.searchRows.push_back(row);
    }
    REQUIRE(incoming.Receive({ mapA, incoming.Encode(context, mapA, reply) }));
    channelFixture.PumpIncoming(context, 101);
    const auto result = TakeOnlyLifecycleMessage<ipc::SocialPresenceResult>(outgoing, mapA);
    CHECK(result.requestId == 19);
    CHECK_FALSE(result.searchFailed);
    REQUIRE(result.searchRows.size() == 1);
    CHECK(result.searchRows[0].characterId == 4300);

    INFO("ended owners stay routed for retry and dead-map cleanup until confirmed");
    const auto routedB = registry.SessionIdsRoutedTo(endpointB);
    CHECK(routedB == std::vector<std::uint32_t>{ 4500 });
    for (const auto& [sessionId, source] : { std::pair{ 4400U, mapA }, std::pair{ 4500U, mapB } })
    {
        const auto generation = registry.GetRetiringMapOwner(sessionId)->registrationGeneration;
        PumpLifecycleMessage(incoming, context, source, ipc::SessionEndConfirm{ sessionId, 0, 0, generation });
        CHECK(registry.GetRetiringMapOwner(sessionId) == nullptr);
    }
    CHECK(registry.SessionIdsRoutedTo(endpointB).empty());
    CHECK(outgoing.TakePublished().empty());
}

TEST_CASE("player search world caps sorted rows before loading one blacklist", "[world][search][ipc-server]")
{
    using namespace bahamut;
    db::testing::ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(social::kLoadBlacklistSql),
                     { "id", "slot", "name", "target_character_id" });
    auto                              routes = MakeRouteTable();
    world::WorldClientSessionRegistry registry;
    constexpr std::uint32_t           requesterId = 4200;
    const auto                        rowCount    = protocol::game::support::kPlayerSearchResultLimit + 1;
    for (std::size_t i = 0; i < rowCount; ++i)
    {
        StartZoneSession(registry, routes, requesterId + static_cast<std::uint32_t>(i), 193);
    }
    bahamut::tests::harness::ScopedWorldEndpoint                          channelFixture{ MakeRouteTable() };
    auto&                                                                 incoming = channelFixture;
    auto&                                                                 outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                        peerSessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    auto                                                                  context = MakeContext(registry, routes, peerSessions, peerChannels, pending);
    channelFixture.Establish(context);
    const ipc::Ipp             map(*ipc::ParseIp("127.0.0.1"), 1989);
    ipc::SocialPresenceRequest request;
    request.sessionId         = requesterId;
    request.sessionGeneration = 8;
    request.requestId         = 19;
    request.playerSearch      = true;
    request.searchFilters.resize(264, 0);
    REQUIRE(incoming.Receive({ map, incoming.Encode(context, map, request) }));
    channelFixture.PumpIncoming(context, 100);
    const auto query = TakeOnlyLifecycleMessage<ipc::PlayerSearchPeerCollectRequest>(outgoing, map);
    REQUIRE(query.targetCharacterIds.size() == rowCount);
    ipc::PlayerSearchPeerCollectResult reply;
    reply.sessionId = requesterId;
    reply.queryId   = query.queryId;
    for (std::size_t i = rowCount; i > 0; --i)
    {
        protocol::game::support::PlayerSearchResult row;
        row.characterId = requesterId + static_cast<std::uint32_t>(i - 1);
        row.name        = "Player" + std::to_string(1000 + i);
        reply.searchRows.push_back(std::move(row));
    }
    std::size_t expectedCount = protocol::game::support::kPlayerSearchResultLimit;
    SECTION("unblocked rows are capped and sorted")
    {
    }
    SECTION("blacklist filtering does not refill from beyond the cap")
    {
        fake.db.onSelect(std::string(social::kLoadBlacklistSql),
                         { "id", "slot", "name", "target_character_id" },
                         { { std::uint64_t(1), std::uint64_t(0), std::string("PLAYER1001"), std::monostate{} } });
        --expectedCount;
    }
    fake.db.calls.clear();
    REQUIRE(incoming.Receive({ map, incoming.Encode(context, map, reply) }));
    channelFixture.PumpIncoming(context, 101);
    const auto result = TakeOnlyLifecycleMessage<ipc::SocialPresenceResult>(outgoing, map);
    REQUIRE(result.searchRows.size() == expectedCount);
    CHECK_FALSE(result.searchFailed);
    CHECK(std::is_sorted(result.searchRows.begin(), result.searchRows.end(), [](const auto& left, const auto& right)
                         {
                             return left.name < right.name;
                         }));
    CHECK(result.searchRows.back().name == "Player" + std::to_string(1000 + protocol::game::support::kPlayerSearchResultLimit));
    REQUIRE(fake.db.calls.size() == 1);
    CHECK(fake.db.calls[0].query == social::kLoadBlacklistSql);
    REQUIRE(fake.db.calls[0].params.size() == 1);
    CHECK(db::testing::ParamAs<std::uint32_t>(fake.db.calls[0].params[0]) == requesterId);
}

TEST_CASE("World IPC validated envelopes fence liveness and replies", "[world][ipc-server]")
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
    Channel                            channel(transport);
    bahamut::crypto::IpcNonceGenerator nonces([](std::span<std::uint8_t> bytes)
                                              {
                                                  std::fill(bytes.begin(), bytes.end(), 0);
                                                  bytes.front() = 3;
                                                  return true;
                                              });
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
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerHello{ nonce(2) }), now));
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerReady{ nonce(2), nonce(3) }), now));
    static_cast<void>(transport.FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                              {
                                                  return SendResult::Accepted;
                                              }));
    peers.Tick(now);
    IpcServer server(channel);
    REQUIRE(server.BindAssociation(peers, peer));
    WorldClientSessionRegistry registry;
    const auto                 routes = MakeRouteTable();
    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce(3));
    StartZoneSession(registry, routes, 4200, 193);
    const IpcScope scope{ MessageScope::Session, 4200, registry.GetZoneSession(4200)->registrationGeneration, 1, nonce(3) };
    REQUIRE(server.BindSession(peer, scope));
    std::unordered_map<std::string, std::uint32_t>                 sessions{ { "current", 4200 } };
    std::unordered_map<std::string, WorldPeerChannel>              channels{ { "current", { WorldClientChannel::Zone, 4200 } } };
    std::unordered_map<std::string, DeferredBackendClientResponse> pending;
    pending["current"].pendingBurstReplies = 2;
    pending["current"].scope               = scope;
    pending["current"].sessionId           = scope.sessionId;
    auto        context                    = MakeContext(registry, routes, sessions, channels, pending);
    std::size_t delivered                  = 0;
    const auto  dispatch                   = [&](const Ipp& source, const IpcEnvelope& received)
    {
        ++delivered;
        server.HandleMessage_ClientBoundPackets(source, std::get<ClientBoundPackets>(received.message));
        return true;
    };
    IpcEnvelope envelope{ scope, ClientBoundPackets{ 4200, {}, false } };
    REQUIRE(server.ProcessValidatedEnvelope(context, peers, peer, envelope, now, dispatch));
    CHECK(pending.at("current").pendingBurstReplies == 1);
    envelope.scope.attachmentGeneration = 2;
    CHECK_FALSE(server.ProcessValidatedEnvelope(context, peers, peer, envelope, now + 1, dispatch));
    envelope.scope                 = scope;
    envelope.scope.peerIncarnation = nonce(9);
    CHECK_FALSE(server.ProcessValidatedEnvelope(context, peers, peer, envelope, now + 1, dispatch));
    CHECK(delivered == 1);
    CHECK(pending.at("current").pendingBurstReplies == 1);
    const IpcEnvelope heartbeat{ { MessageScope::Peer, 0, 0, 0, nonce(3) }, Heartbeat{} };
    CHECK_FALSE(server.ProcessValidatedEnvelope(context, peers, peer, heartbeat, now + 1, [](const Ipp&, const IpcEnvelope&)
                                                {
                                                    return false;
                                                }));
    server.CheckAssociationTimeouts(peers, now + kIpcPeerTimeoutMillis);
    REQUIRE(peers.Closure(peer));
    CHECK_FALSE(server.ProcessValidatedEnvelope(context, peers, peer, { scope, ClientBoundPackets{ 4200, {}, false } }, now, dispatch));
    CHECK(pending.at("current").pendingBurstReplies == 1);
}

namespace
{

bahamut::ipc::PeerNonce WorldScopeNonce(std::uint8_t value)
{
    bahamut::ipc::PeerNonce nonce{};
    nonce[0] = value;
    return nonce;
}

struct ScopedWorldIpcFixture
{
    using Ipp      = bahamut::ipc::Ipp;
    using Envelope = bahamut::ipc::IpcEnvelope;

    std::uint64_t              now = 1000;
    const Ipp                  peer{ bahamut::ipc::ParseIp("127.0.0.1").value(), 1989 };
    const Ipp                  otherPeer{ bahamut::ipc::ParseIp("127.0.0.2").value(), 1989 };
    bahamut::ipc::IpcTransport transport{ {}, true, {}, [this]
                                          {
                                              return now;
                                          } };
    bahamut::ipc::Channel channel{ transport };
    bahamut::ipc::IpcPeer peers{
        bahamut::ipc::IpcPeer::Role::World, channel, std::vector<Ipp>{ peer, otherPeer }, bahamut::crypto::IpcNonceGenerator{ [value = std::uint8_t{ 3 }](std::span<std::uint8_t> bytes) mutable
                                                                                                                              {
                                                                                                                                  std::fill(bytes.begin(), bytes.end(), 0);
                                                                                                                                  bytes.front() = value++;
                                                                                                                                  return true;
                                                                                                                              } }
    };
    bahamut::world::IpcServer                                         server{ channel };
    bahamut::world::WorldClientSessionRegistry                        registry;
    const bahamut::world::RouteTable                                  routes = MakeRouteTable();
    std::unordered_map<std::string, std::uint32_t>                    sessions{ { "current", 4200 } };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> channels{
        { "current", { bahamut::world::WorldClientChannel::Zone, 4200 } }
    };
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    bahamut::world::WorldIpcContext                                                context{ registry, routes, sessions, channels, pending };
    bahamut::world::BackendSend                                                    begin;

    ScopedWorldIpcFixture()
    {
        using namespace bahamut::ipc;
        REQUIRE(transport.ConfigurePeer(peer));
        REQUIRE(transport.ConfigurePeer(otherPeer));
        Establish(peer, 2, 3);
        Establish(otherPeer, 5, 4);
        const auto sessionFrame = MakeSessionIdSubPacket(4200);
        REQUIRE(sessionFrame);
        const auto plan = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, routes);
        REQUIRE(plan.backendSend);
        begin = *plan.backendSend;
        REQUIRE(server.BindSession(peer, begin.scope));
    }

    void Establish(const Ipp& endpoint, std::uint8_t mapNonce, std::uint8_t incarnation)
    {
        using namespace bahamut::ipc;
        REQUIRE(peers.ProcessBootstrap(endpoint, { { MessageScope::Bootstrap }, PeerHello{ WorldScopeNonce(mapNonce) } }, now));
        REQUIRE(peers.ProcessBootstrap(endpoint, { { MessageScope::Bootstrap }, PeerReady{ WorldScopeNonce(mapNonce), WorldScopeNonce(incarnation) } }, now));
        static_cast<void>(transport.FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                                  {
                                                      return SendResult::Accepted;
                                                  }));
        peers.Tick(now);
        REQUIRE(server.BindAssociation(peers, endpoint));
        registry.BindIpcAssociation({ endpoint.IpString(), endpoint.Port() }, WorldScopeNonce(incarnation));
    }

    bool Deliver(const Ipp& source, const Envelope& envelope)
    {
        return server.ProcessValidatedEnvelope(context, peers, source, envelope, now, [&](const Ipp& endpoint, const Envelope& received)
                                               {
                                                   return std::visit([&](const auto& message)
                                                                     {
                                                                         using Message  = std::decay_t<decltype(message)>;
                                                                         bool knownType = true;
                                                                         if constexpr (std::is_same_v<Message, bahamut::ipc::ClientBoundPackets>)
                                                                         {
                                                                             server.HandleMessage_ClientBoundPackets(endpoint, message);
                                                                         }
                                                                         else if constexpr (std::is_same_v<Message, bahamut::ipc::WorldRequestZoneChange>)
                                                                         {
                                                                             server.HandleMessage_WorldRequestZoneChange(endpoint, message);
                                                                         }
                                                                         else if constexpr (std::is_same_v<Message, bahamut::ipc::SessionBeginConfirm>)
                                                                         {
                                                                             server.HandleMessage_SessionBeginConfirm(endpoint, message);
                                                                         }
                                                                         else if constexpr (std::is_same_v<Message, bahamut::ipc::SessionEndConfirm>)
                                                                         {
                                                                             server.HandleMessage_SessionEndConfirm(endpoint, message);
                                                                         }
                                                                         else
                                                                         {
                                                                             knownType = false;
                                                                         }
                                                                         return knownType;
                                                                     },
                                                                     received.message);
                                               });
    }

    void ConfirmBegin(const Ipp& endpoint, const bahamut::ipc::IpcScope& scope, bahamut::ipc::ZoneRequestId request = {})
    {
        REQUIRE(Deliver(endpoint, { scope, bahamut::ipc::SessionBeginConfirm{ 4200, 0, {}, request } }));
        REQUIRE(registry.GetZoneSession(4200)->attachmentConfirmed);
    }
};

} // namespace

TEST_CASE("World listener replay preserves an unrelated group wait", "[world][ipc][ipc-server]")
{
    using namespace bahamut;
    ScopedWorldIpcFixture fixture;
    fixture.ConfirmBegin(fixture.peer, fixture.begin.scope);
    const auto previous = fixture.registry.GetPartySnapshot(4200);
    REQUIRE(previous);
    StartZoneSession(fixture.registry, fixture.routes, 4300, 193);
    REQUIRE(fixture.registry.ApplyBackendPartyInvite({ 4300, 1, "", 4200 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(fixture.registry, { 4200, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    const auto current = fixture.registry.GetPartySnapshot(4200);
    REQUIRE(current);
    REQUIRE(current->groupId != previous->groupId);

    const net::TcpPeer peer{ "127.0.0.1", 60000 };
    const auto         key = net::FormatTcpPeer(peer);
    fixture.sessions.erase("current");
    fixture.channels.erase("current");
    fixture.sessions[key]                = 4200;
    fixture.channels[key]                = { world::WorldClientChannel::Zone, 4200 };
    auto& pending                        = fixture.pending[key];
    pending.sessionId                    = 4200;
    pending.scope                        = fixture.begin.scope;
    pending.pendingBurstReplies          = 1;
    pending.waitForWorldGroupInit        = true;
    pending.waitForWorldGroupInitGroupId = previous->groupId;

    auto login = protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(protocol::WorldClientOpcode::Login), 4200, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    REQUIRE(login);
    login->header.targetId = 4200;
    const auto base        = protocol::MakeBasePacket(protocol::ConnectionType::Zone, true, std::vector<protocol::SubPacket>{ *login }, 11);
    REQUIRE(base);
    const auto bytes = protocol::SerializeBasePacket(*base);
    REQUIRE(bytes);
    const auto replay = world::ProcessWorldClientBasePacket(*bytes, fixture.registry, fixture.routes, 193, fixture.channels.at(key));
    REQUIRE(replay.Succeeded());
    REQUIRE(world::FindPartyGroupHeaderGroupId(replay.clientPacketSends) == current->groupId);
    REQUIRE(world::ContainsWorldGroupInitResponse(replay.clientPacketSends, current->groupId));

    std::uint32_t expectedReplies = 1;
    SECTION("a rejected dispatch cannot clear the earlier wait")
    {
        fixture.transport.Stop();
    }
    SECTION("a counted dispatch cannot replace the earlier wait")
    {
        expectedReplies += 2; // Login relay and pending-send drain each owe one reply.
    }
    world::PendingWorldClientPackets                          queued;
    std::unordered_map<std::string, world::WorldPeerActivity> activity;
    const auto                                                response = world::BuildWorldResponse(peer, *bytes, fixture.registry, fixture.routes, 193, fixture.sessions, fixture.channels, queued, fixture.pending, activity, fixture.server);
    REQUIRE(response);
    REQUIRE(fixture.pending.contains(key));
    CHECK(fixture.pending.at(key).waitForWorldGroupInit);
    CHECK(fixture.pending.at(key).waitForWorldGroupInitGroupId == previous->groupId);
    CHECK(fixture.pending.at(key).pendingBurstReplies == expectedReplies);
    CHECK(world::TakeNextDeferredBackendClientSend(fixture.pending.at(key)).status ==
          world::DeferredBackendClientSendStatus::WaitingForWorldGroupInit);
}

TEST_CASE("World counted dispatch arms only a newly created group wait", "[world][ipc][ipc-server]")
{
    using namespace bahamut;
    ScopedWorldIpcFixture fixture;
    fixture.ConfirmBegin(fixture.peer, fixture.begin.scope);
    constexpr std::uint64_t groupId = 0x100000000000AAAAULL;
    const auto              drain   = world::BuildPendingSendDrainBackendSend(4200, fixture.registry.GetZoneSession(4200), true);
    REQUIRE(drain);
    REQUIRE(fixture.server.DispatchScopedBackendSends(fixture.context, std::span<const world::BackendSend>(&*drain, 1), groupId, false) == 1);
    auto& pending = fixture.pending.at("current");
    REQUIRE(pending.waitForWorldGroupInit);
    CHECK(pending.waitForWorldGroupInitGroupId == groupId);
    const auto init = protocol::map::BuildSynchGroupWorkValuesPacket(4200, groupId, "/_init", {});
    REQUIRE(init);
    world::WorldClientPacketSend send{ 4200, *init };
    send.scope = fixture.begin.scope;
    world::ReleasePendingBackendResponseGateForWorldGroupInit(fixture.pending, 4200, std::span<const world::WorldClientPacketSend>(&send, 1));
    REQUIRE_FALSE(pending.waitForWorldGroupInit);
    REQUIRE(pending.initializedWorldGroupIds == std::vector<std::uint64_t>{ groupId });

    SECTION("a counted send cannot rearm an initialized group")
    {
        REQUIRE(fixture.server.DispatchScopedBackendSends(fixture.context, std::span<const world::BackendSend>(&*drain, 1), groupId, false) == 1);
        CHECK(pending.pendingBurstReplies == 2);
    }
    SECTION("an uncounted send cannot rearm an initialized group")
    {
        auto uncounted          = *drain;
        uncounted.suppressReply = true;
        REQUIRE(fixture.server.DispatchScopedBackendSends(fixture.context, std::span<const world::BackendSend>(&uncounted, 1), groupId, false) == 0);
        CHECK(pending.pendingBurstReplies == 1);
    }
    CHECK_FALSE(pending.waitForWorldGroupInit);
    CHECK(pending.initializedWorldGroupIds == std::vector<std::uint64_t>{ groupId });
    CHECK(world::TakeNextDeferredBackendClientSend(pending).status == world::DeferredBackendClientSendStatus::AwaitingBurst);
}

TEST_CASE("World held reply keeps its dispatch group metadata", "[world][ipc][ipc-server]")
{
    using namespace bahamut;
    ScopedWorldIpcFixture   fixture;
    constexpr std::uint64_t groupId = 0x100000000000AAAAULL;
    const auto              drain   = world::BuildPendingSendDrainBackendSend(4200, fixture.registry.GetZoneSession(4200), true);
    REQUIRE(drain);
    REQUIRE(fixture.server.PublishBackendSend(fixture.context, *drain, groupId, false) == ipc::PublicationResult::HeldForAdmission);
    CHECK(fixture.pending.empty());
    fixture.ConfirmBegin(fixture.peer, fixture.begin.scope);
    REQUIRE(fixture.pending.contains("current"));
    CHECK(fixture.pending.at("current").pendingBurstReplies == 1);
    CHECK(fixture.pending.at("current").waitForWorldGroupInit);
    CHECK(fixture.pending.at("current").waitForWorldGroupInitGroupId == groupId);
    fixture.ConfirmBegin(fixture.peer, fixture.begin.scope);
    CHECK(fixture.pending.at("current").pendingBurstReplies == 1);
}

TEST_CASE("World old retained reply cannot reach a replacement", "[world][ipc-server]")
{
    using namespace bahamut::ipc;
    using namespace bahamut::world;
    ScopedWorldIpcFixture fixture;
    const auto            old    = fixture.begin.scope;
    const auto            packet = MakeTaggedRelayPacket(4200, 17);
    REQUIRE(packet);
    const auto stream = bahamut::protocol::SerializeSubPacket(*packet);
    REQUIRE(stream);
    const auto retainedBytes = EncodeEnvelope(old, ClientBoundPackets{ 4200, *stream, false });
    REQUIRE(retainedBytes);
    const auto endPlan = fixture.registry.ApplyClientDisconnect(4200);
    REQUIRE(endPlan.backendSend);
    CHECK(endPlan.backendSend->scope == old);
    const auto end = std::get<SessionEnd>(endPlan.backendSend->message);
    REQUIRE(fixture.Deliver(fixture.peer, { old, SessionEndConfirm{ 4200, 0, 0, end.worldRegistrationGeneration } }));
    const auto sessionFrame = MakeSessionIdSubPacket(4200);
    REQUIRE(sessionFrame);
    const auto replacement = fixture.registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, fixture.routes);
    REQUIRE(replacement.backendSend);
    const auto current = replacement.backendSend->scope;
    CHECK(current.worldRegistrationGeneration != old.worldRegistrationGeneration);
    REQUIRE(fixture.server.PublishBackendSend(fixture.context, *replacement.backendSend) == PublicationResult::Queued);
    const auto bytes    = PendingBackendResponseHeldBytes(fixture.pending.at("current"));
    const auto debt     = fixture.pending.at("current").pendingBurstReplies;
    const auto retained = DecodeEnvelope(*retainedBytes);
    REQUIRE(retained);
    CHECK_FALSE(fixture.Deliver(fixture.peer, *retained));
    CHECK_FALSE(fixture.Deliver(fixture.peer, { old, ClientBoundPackets{ 4200, {}, false } }));
    WorldRequestZoneChange request{ 4200, { 184 }, 11, {}, { 1, 1 }, old.worldRegistrationGeneration };
    CHECK_FALSE(fixture.Deliver(fixture.peer, { old, request }));
    CHECK(fixture.registry.GetZoneSession(4200)->currentZoneId == 193);
    CHECK(PendingBackendResponseHeldBytes(fixture.pending.at("current")) == bytes);
    CHECK(fixture.pending.at("current").pendingBurstReplies == debt);
    REQUIRE(fixture.Deliver(fixture.peer, { current, ClientBoundPackets{ 4200, *stream, false } }));
    CHECK(fixture.pending.at("current").pendingBurstReplies == debt - 1);
    CHECK(fixture.pending.at("current").backendClientSends.size() == 1);
    fixture.ConfirmBegin(fixture.peer, current);
    request.worldRegistrationGeneration = current.worldRegistrationGeneration;
    REQUIRE(fixture.Deliver(fixture.peer, { current, request }));
    CHECK(fixture.registry.GetZoneSession(4200)->pendingRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });
}

TEST_CASE("World stale attachment cannot mutate or balance the current visit", "[world][ipc-server]")
{
    using namespace bahamut::ipc;
    using namespace bahamut::world;
    ScopedWorldIpcFixture fixture;
    const auto            first    = fixture.begin.scope;
    const auto            oldDrain = BuildPendingSendDrainBackendSend(4200, fixture.registry.GetZoneSession(4200), true);
    REQUIRE(oldDrain);
    fixture.ConfirmBegin(fixture.peer, first);
    WorldRequestZoneChange request{ 4200, { 184 }, 11, {}, { 1, 1 }, first.worldRegistrationGeneration };
    const auto             firstRequest = request;
    REQUIRE(fixture.Deliver(fixture.peer, { first, request }));
    REQUIRE(fixture.Deliver(fixture.peer, { first, SessionEndConfirm{ 4200, 0, 184, first.worldRegistrationGeneration, {}, request.requestId } }));
    const auto second = fixture.registry.CaptureIpcScope(4200);
    fixture.ConfirmBegin(fixture.otherPeer, second, request.requestId);
    request.destination.destinationZoneId = 193;
    request.requestId                     = { 1, 2 };
    REQUIRE(fixture.Deliver(fixture.otherPeer, { second, request }));
    REQUIRE(fixture.Deliver(fixture.otherPeer, { second, SessionEndConfirm{ 4200, 0, 193, second.worldRegistrationGeneration, {}, request.requestId } }));
    const auto current = fixture.registry.CaptureIpcScope(4200);
    REQUIRE(current.attachmentGeneration == 3);
    REQUIRE(current.worldRegistrationGeneration == first.worldRegistrationGeneration);
    const auto debt  = fixture.pending.at("current").pendingBurstReplies;
    const auto bytes = PendingBackendResponseHeldBytes(fixture.pending.at("current"));
    REQUIRE(fixture.Deliver(fixture.peer, { first, firstRequest }));
    auto alteredRequest                          = firstRequest;
    alteredRequest.destination.destinationZoneId = 166;
    CHECK_FALSE(fixture.Deliver(fixture.peer, { first, alteredRequest }));
    CHECK_FALSE(fixture.Deliver(fixture.peer, { first, ClientBoundPackets{ 4200, {}, false } }));
    CHECK_FALSE(fixture.Deliver(fixture.peer, { first, SessionBeginConfirm{ 4200, 1 } }));
    request.destination.destinationZoneId = 166;
    request.requestId                     = { 1, 3 };
    CHECK_FALSE(fixture.Deliver(fixture.peer, { first, request }));
    CHECK(fixture.server.PublishBackendSend(fixture.context, *oldDrain) == PublicationResult::Rejected);
    CHECK(fixture.registry.GetZoneSession(4200)->currentZoneId == 193);
    CHECK_FALSE(fixture.registry.GetZoneSession(4200)->attachmentConfirmed);
    CHECK(fixture.pending.at("current").pendingBurstReplies == debt);
    CHECK(PendingBackendResponseHeldBytes(fixture.pending.at("current")) == bytes);
    REQUIRE(fixture.Deliver(fixture.peer, { current, ClientBoundPackets{ 4200, {}, false } }));
    CHECK(fixture.pending.at("current").pendingBurstReplies == debt - 1);
    fixture.ConfirmBegin(fixture.peer, current, { 1, 2 });
    const auto drain = BuildPendingSendDrainBackendSend(4200, fixture.registry.GetZoneSession(4200), true);
    REQUIRE(drain);
    CHECK(fixture.server.PublishBackendSend(fixture.context, *drain) == PublicationResult::Queued);
    REQUIRE(fixture.Deliver(fixture.peer, { current, request }));
    CHECK(fixture.registry.GetZoneSession(4200)->currentZoneId == 166);
    CHECK_FALSE(fixture.registry.GetZoneSession(4200)->pendingRoute);
}

TEST_CASE("World rejected publication creates no reply debt", "[world][ipc-server]")
{
    using namespace bahamut::ipc;
    using namespace bahamut::world;
    ScopedWorldIpcFixture fixture;
    auto                  stale = fixture.begin;
    ++stale.scope.attachmentGeneration;
    CHECK(fixture.server.PublishBackendSend(fixture.context, stale) == PublicationResult::Rejected);
    CHECK(fixture.pending.empty());
    REQUIRE(fixture.server.PublishBackendSend(fixture.context, fixture.begin) == PublicationResult::Queued);
    REQUIRE(fixture.pending.at("current").pendingBurstReplies == 1);
    const auto drain = BuildPendingSendDrainBackendSend(4200, fixture.registry.GetZoneSession(4200), true);
    REQUIRE(drain);
    REQUIRE(drain->scope == fixture.begin.scope);
    CHECK(fixture.server.PublishBackendSend(fixture.context, *drain) == PublicationResult::HeldForAdmission);
    CHECK(fixture.transport.Usage(fixture.peer).messages == 2);
    CHECK(fixture.pending.at("current").pendingBurstReplies == 1);
    REQUIRE(fixture.Deliver(fixture.peer, { fixture.begin.scope, ClientBoundPackets{ 4200, {}, false } }));
    CHECK(fixture.pending.at("current").pendingBurstReplies == 0);
    CHECK_FALSE(fixture.registry.GetZoneSession(4200)->attachmentConfirmed);
    std::vector<IpcEnvelope> accepted;
    const auto               flush = [&]
    {
        static_cast<void>(fixture.transport.FlushOutbound(fixture.now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                                          {
                                                              const auto envelope = DecodeEnvelope(bytes);
                                                              REQUIRE(envelope);
                                                              accepted.push_back(*envelope);
                                                              return SendResult::Accepted;
                                                          }));
    };
    flush();
    REQUIRE(accepted.size() == 1);
    CHECK(fixture.transport.Usage(fixture.peer).messages == 1);
    CHECK(std::holds_alternative<SessionBegin>(accepted.front().message));
    fixture.ConfirmBegin(fixture.peer, fixture.begin.scope);
    CHECK(fixture.pending.at("current").pendingBurstReplies == 1);
    CHECK(fixture.transport.Usage(fixture.peer).messages == 1);
    fixture.ConfirmBegin(fixture.peer, fixture.begin.scope);
    CHECK(fixture.pending.at("current").pendingBurstReplies == 1);
    const BackendSend linkDead{ fixture.begin.target, SessionLinkDead{ 4200, true }, fixture.begin.scope };
    CHECK(fixture.server.PublishBackendSend(fixture.context, linkDead) == PublicationResult::Queued);
    CHECK(fixture.pending.at("current").pendingBurstReplies == 1);
    flush();
    REQUIRE(accepted.size() == 3);
    CHECK(std::holds_alternative<MapDrainPendingSends>(accepted[1].message));
    CHECK(std::get<SessionLinkDead>(accepted[2].message).linkDead);
    CHECK(accepted[1].scope == fixture.begin.scope);
    REQUIRE(fixture.Deliver(fixture.peer, { fixture.begin.scope, ClientBoundPackets{ 4200, {}, false } }));
    CHECK(fixture.pending.at("current").pendingBurstReplies == 0);
    fixture.peers.Close(fixture.peer, fixture.begin.scope.peerIncarnation, IpcFaultReason::OwnerClosed);
    CHECK(fixture.server.PublishBackendSend(fixture.context, *drain) == PublicationResult::Rejected);
    CHECK(fixture.pending.at("current").pendingBurstReplies == 0);
}

TEST_CASE("World Peer admission preserves barrier status after cutover", "[world][ipc][admission][ipc-server]")
{
    using namespace bahamut;
    world::WorldClientSessionRegistry                                     registry;
    const auto                                                            routes = MakeRouteTable();
    std::unordered_map<std::string, std::uint32_t>                        sessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    world::WorldIpcContext                                                context{ registry, routes, sessions, channels, pending };
    tests::harness::ScopedWorldEndpoint                                   endpoint(routes);
    endpoint.Establish(context);
    registry.SetAdmissionBarrierPredicate([](std::uint32_t)
                                          {
                                              return true;
                                          });
    const auto sessionFrame = MakeSessionIdSubPacket(4200);
    REQUIRE(sessionFrame);
    const auto waiting = registry.ApplySessionId(*sessionFrame, protocol::ConnectionType::Zone, 193, routes);
    REQUIRE(waiting.Succeeded());
    REQUIRE(waiting.action == world::WorldClientSessionAction::WaitingForSave);
    REQUIRE_FALSE(waiting.backendSends.empty());
    const auto&    send  = waiting.backendSends.front();
    const auto     query = std::get<ipc::MapAdmissionQuery>(send.message);
    const ipc::Ipp peer(ipc::ParseIp(send.target.serverIp).value(), send.target.serverPort);
    const auto     dispatch = [&](const ipc::IpcEnvelope& envelope)
    {
        const auto bytes = ipc::EncodeEnvelope(envelope.scope, envelope.message);
        REQUIRE(bytes);
        REQUIRE(endpoint.transport.Receive(peer, *bytes));
        ipc::Ipp         source;
        ipc::IpcEnvelope received;
        REQUIRE(endpoint.channel.TryReceive(source, received));
        return endpoint.server.ProcessValidatedEnvelope(context, endpoint.peers, source, received, 1000, [&](const auto& from, const auto& value)
                                                        {
                                                            return endpoint.server.DispatchScopedEnvelope(from, value);
                                                        });
    };
    ipc::MapAdmissionChallenge challenge{ query.sessionId, query.barrier, { 10, 11 }, { 12, 13 } };
    auto                       unauthorized = challenge;
    unauthorized.barrier.word0 ^= 1;
    CHECK_FALSE(dispatch({ send.scope, unauthorized }));
    CHECK(endpoint.TakePublished().empty());
    REQUIRE(dispatch({ send.scope, challenge }));
    const auto published = endpoint.TakePublished();
    REQUIRE(published.size() == 1);
    CHECK(published.front().scope == send.scope);
    const auto confirm = std::get<ipc::MapAdmissionConfirm>(published.front().message);
    CHECK(confirm.barrier == query.barrier);
    CHECK(confirm.incarnation == challenge.incarnation);
    CHECK(confirm.challenge == challenge.challenge);
}

namespace
{

struct RecruitmentWorldMessage
{
    bahamut::ipc::Ipp         peer;
    bahamut::ipc::IpcEnvelope envelope;
};

class RecruitmentWorldFixture
{
public:
    using StatusCommand                               = bahamut::ipc::RecruitmentStatusCommand;
    using Result                                      = bahamut::ipc::RecruitmentStatusResult;
    bahamut::world::RouteTable                 routes = MakeRouteTable();
    std::uint64_t                              now    = bahamut::ipc::SteadyMillisecondsNow();
    bahamut::world::WorldClientSessionRegistry registry{ [this]
                                                         {
                                                             return bahamut::world::RecruitmentTime{ std::chrono::milliseconds(now) };
                                                         } };
    bahamut::tests::harness::ScopedWorldEndpoint                                        endpoint;
    std::unordered_map<std::string, std::uint32_t>                                      sessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>                   channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse>      pending;
    bahamut::world::WorldIpcContext                                                     context{ registry, routes, sessions, channels, pending };
    const bahamut::ipc::Ipp                                                             mapA{ bahamut::ipc::ParseIp("127.0.0.1").value(), 1989 };
    const bahamut::ipc::Ipp                                                             mapB{ bahamut::ipc::ParseIp("127.0.0.2").value(), 1989 };
    std::vector<bahamut::world::BackendSend>                                            admissionBegins;
    std::unordered_map<std::uint32_t, std::vector<std::uint8_t>>                        listingKeys;
    std::function<void(std::uint32_t, std::uint16_t, const std::vector<std::uint8_t>&)> clientQuery;
    std::function<void(std::uint32_t, std::uint32_t)>                                   clientJoin;

    explicit RecruitmentWorldFixture(bahamut::common::IpcPolicy policy = {}, bool populate = true, bahamut::world::RouteTable initialRoutes = MakeRouteTable())
    : routes(std::move(initialRoutes))
    , endpoint(routes, policy)
    {
        endpoint.Establish(context);
        if (!populate)
        {
            return;
        }
        Add(4200, 193, "Recruiter One");
        Add(4300, 184, "Applicant Two");
        CHECK(registry.GetZoneSession(4200)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 });
        CHECK(registry.GetZoneSession(4300)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });
        Post(4200);
        pending.clear();
    }

    void Add(std::uint32_t actor, std::uint32_t zone, std::string_view name)
    {
        const auto sessionFrame = MakeSessionIdSubPacket(actor);
        REQUIRE(sessionFrame);
        const auto plan = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, zone, routes);
        REQUIRE(plan.Succeeded());
        REQUIRE(plan.backendSend);
        REQUIRE(std::holds_alternative<bahamut::ipc::SessionBegin>(plan.backendSend->message));
        admissionBegins.push_back(*plan.backendSend);
        const auto key = std::to_string(actor);
        sessions[key]  = actor;
        channels[key]  = { bahamut::world::WorldClientChannel::Zone, actor, plan.admissionCredential, plan.connectionGeneration };
        const std::vector<bahamut::world::BackendSend> sends{ *plan.backendSend };
        static_cast<void>(endpoint.server.DispatchScopedBackendSends(context, sends));
        static_cast<void>(TakeWorld());
        SendActor(actor, bahamut::ipc::SessionBeginConfirm{ actor, 0 });
        registry.SetSessionName(actor, name);
        static_cast<void>(TakeWorld());
        pending.clear();
    }

    void SendActor(std::uint32_t actor, bahamut::ipc::AnyMessage message)
    {
        const auto* owner = registry.GetZoneSession(actor);
        REQUIRE(owner);
        REQUIRE(owner->currentRoute);
        const bahamut::ipc::Ipp peer{ bahamut::ipc::ParseIp(owner->currentRoute->serverIp).value(), owner->currentRoute->serverPort };
        REQUIRE(endpoint.Receive({ peer, endpoint.Encode(context, peer, std::move(message)) }));
        endpoint.PumpIncomingRetained(context, now);
    }

    void Query(std::uint32_t actor, std::uint16_t opcode, const std::vector<std::uint8_t>& payload)
    {
        if (clientQuery)
        {
            clientQuery(actor, opcode, payload);
            return;
        }
        const auto packet = bahamut::protocol::MakeGameMessageSubPacket(opcode, actor, payload);
        REQUIRE(packet);
        const auto bytes = bahamut::protocol::SerializeSubPacket(*packet);
        REQUIRE(bytes);
        SendActor(actor, bahamut::ipc::ClientPacketRelay{ actor, *bytes, false });
    }

    void Post(std::uint32_t poster, std::uint8_t slots = 7)
    {
        std::vector<std::uint8_t> start(0x1BC, 0);
        start[0]  = 16;
        start[22] = slots;
        Query(poster, 0x01C3, start);
        pending.clear();
        Query(4300, 0x01C7, std::vector<std::uint8_t>(56, 0));
        const auto& packets = pending.at("4300").backendClientSends;
        REQUIRE(packets.size() == 1);
        REQUIRE(packets.front().payload.size() >= 24);
        listingKeys[poster] = { packets.front().payload.begin(), packets.front().payload.begin() + 24 };
        pending.clear();
    }

    void Accept(std::uint32_t applicant = 4300, std::uint32_t poster = 4200)
    {
        Query(applicant, 0x01C6, listingKeys.at(poster));
    }

    void Join(std::uint32_t applicant = 4300, std::uint32_t poster = 4200)
    {
        if (clientJoin)
        {
            clientJoin(applicant, poster);
            return;
        }
        SendActor(applicant, bahamut::ipc::PartyInvite{ applicant, bahamut::ipc::kPartyJoinRecruitmentCommand, registry.GetSessionName(poster).value(), 0, false });
    }

    std::vector<RecruitmentWorldMessage> TakeWorld()
    {
        std::vector<RecruitmentWorldMessage> result;
        bahamut::ipc::IppMessage             message;
        while (endpoint.TryTakePublished(message))
        {
            const auto decoded = bahamut::ipc::DecodeEnvelope(message.payload);
            REQUIRE(decoded);
            CHECK_FALSE(std::holds_alternative<bahamut::ipc::ClientBoundPackets>(decoded->message));
            result.push_back({ message.ipp, *decoded });
        }
        return result;
    }

    std::vector<RecruitmentWorldMessage> Controls(std::uint8_t phase)
    {
        std::vector<RecruitmentWorldMessage> controls;
        for (const auto& sent : TakeWorld())
        {
            if (const auto* command = std::get_if<StatusCommand>(&sent.envelope.message))
            {
                REQUIRE(command->phase == phase);
                controls.push_back(sent);
            }
        }
        return controls;
    }

    static Result ReplyBody(const RecruitmentWorldMessage& sent, std::uint8_t status, std::uint8_t restrictedRoles = 0)
    {
        const auto& command = std::get<StatusCommand>(sent.envelope.message);
        Result      result{ command.operationId, command.stage, command.listingKey, command.targetRoles, command.poster, command.applicant, status, restrictedRoles };
        if (status == bahamut::ipc::kRecruitmentStatusHeld || status == bahamut::ipc::kRecruitmentStatusRestricted)
        {
            result.posterLocalGeneration    = (command.targetRoles & bahamut::ipc::kRecruitmentStatusPoster) != 0 ? 71 : 0;
            result.applicantLocalGeneration = (command.targetRoles & bahamut::ipc::kRecruitmentStatusApplicant) != 0 ? 81 : 0;
        }
        return result;
    }

    void RawReply(const RecruitmentWorldMessage& sent, const Result& result)
    {
        const auto bytes = bahamut::ipc::EncodeEnvelope(sent.envelope.scope, result);
        REQUIRE(bytes);
        REQUIRE(endpoint.Receive({ sent.peer, *bytes }));
        endpoint.PumpIncomingRetained(context, now);
    }

    void Reply(const RecruitmentWorldMessage& sent, std::uint8_t status, std::uint8_t restrictedRoles = 0)
    {
        RawReply(sent, ReplyBody(sent, status, restrictedRoles));
    }

    void CompleteAcceptance()
    {
        Accept();
        const auto acquire = Controls(bahamut::ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        for (const auto& sent : acquire)
        {
            Reply(sent, bahamut::ipc::kRecruitmentStatusHeld);
        }
        const auto release = Controls(bahamut::ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        for (const auto& sent : release)
        {
            Reply(sent, bahamut::ipc::kRecruitmentStatusReleased);
        }
        pending.clear();
    }

    void Advance(std::uint64_t millis)
    {
        now += millis;
        endpoint.PumpIncomingRetained(context, now);
    }

    void SettleSessionEnd()
    {
        endpoint.peers.Tick(now);
        for (const auto& peer : { mapA, mapB })
        {
            if (const auto fault = endpoint.peers.Closure(peer))
            {
                REQUIRE(endpoint.server.CloseAssociation(context, endpoint.peers, *fault, [](const std::string&)
                                                         {
                                                         },
                                                         [&](std::span<const bahamut::world::BackendSend> sends)
                                                         {
                                                             static_cast<void>(endpoint.server.DispatchScopedBackendSends(context, sends));
                                                         }));
            }
        }
    }

    bool AcceptanceAnswer(bool accepted) const
    {
        const auto found = pending.find("4300");
        if (found == pending.end())
        {
            return false;
        }
        return std::any_of(found->second.backendClientSends.begin(), found->second.backendClientSends.end(), [&](const auto& packet)
                           {
                               return packet.GameOpcode() == 0x01C6 && packet.payload.at(0) == (accepted ? 1 : 0);
                           });
    }

    std::size_t TextCount(std::uint32_t actor, std::uint16_t textId) const
    {
        const auto found = pending.find(std::to_string(actor));
        if (found == pending.end())
        {
            return 0;
        }
        return static_cast<std::size_t>(std::count_if(found->second.backendClientSends.begin(), found->second.backendClientSends.end(), [&](const auto& packet)
                                                      {
                                                          const auto opcode = packet.GameOpcode();
                                                          if (!opcode || *opcode < static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1) ||
                                                              *opcode > static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor5))
                                                          {
                                                              return false;
                                                          }
                                                          bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset));
                                                          return reader.ReadUInt16() == textId;
                                                      }));
    }

    std::size_t OpcodeCount(std::uint32_t actor, bahamut::protocol::MapServerOpcode opcode) const
    {
        const auto found = pending.find(std::to_string(actor));
        if (found == pending.end())
        {
            return 0;
        }
        return static_cast<std::size_t>(std::count_if(found->second.backendClientSends.begin(), found->second.backendClientSends.end(), [&](const auto& packet)
                                                      {
                                                          return packet.GameOpcode() == static_cast<std::uint16_t>(opcode);
                                                      }));
    }
};

} // namespace

namespace
{

class RecruitmentRuntimePair
{
public:
    bahamut::test::TestApplication                  a{ bahamut::test::ProductionMapStaticData(), { .sessionId = 4200, .zoneId = 130, .name = "Recruiter One" } };
    bahamut::test::TestApplication                  b{ bahamut::test::ProductionMapStaticData(), { .sessionId = 4300, .zoneId = 184, .name = "Applicant Two" } };
    bahamut::tests::harness::RecruitmentMapEndpoint mapA{ a.Runtime() };
    bahamut::tests::harness::RecruitmentMapEndpoint mapB{ b.Runtime() };
    RecruitmentWorldFixture                         world{ {}, false, *bahamut::world::BuildRouteTable(std::vector<bahamut::ServerZoneRecord>{ { 130, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } }, { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } } }).table };
    bahamut::test::TestPlayer                       poster{ a, 4200 };
    bahamut::test::TestPlayer                       applicant{ b, 4300 };
    std::optional<bool>                             lastApplicantRestriction;

    RecruitmentRuntimePair()
    {
        using namespace bahamut;
        const auto camp = db::PreparedStmt("SELECT zone_id,position_x AS x,position_y AS y,position_z AS z FROM actor_spawn_locations WHERE actor_class_id=? AND unique_id=?", 1280005U, "Camp_Bloodshore_Aetheryte");
        REQUIRE(camp);
        REQUIRE(camp->Next());
        test::PlayerSpec spec;
        spec.sessionId     = 4200;
        spec.name          = "Recruiter One";
        spec.zoneId        = 130;
        spec.position      = { camp->Get<double>("x"), camp->Get<double>("y"), camp->Get<double>("z"), 0 };
        spec.mainSkill     = 3;
        const auto catalog = db::PreparedStmt("SELECT level,aim_num1,aim_num2,aim_num3,aim_num4 FROM guildleve WHERE id=?", 10861U);
        REQUIRE(catalog);
        REQUIRE(catalog->Next());
        spec.mainSkillLevel = catalog->Get<std::uint16_t>("level");
        test::TestRegionalGuildleveSpec accepted;
        accepted.guildleveId = 10861;
        accepted.aimTargets  = { catalog->Get<std::uint8_t>("aim_num1"), catalog->Get<std::uint8_t>("aim_num2"), catalog->Get<std::uint8_t>("aim_num3"), catalog->Get<std::uint8_t>("aim_num4") };
        spec.regionalGuildleves.push_back(accepted);
        auto character                                 = test::MakeTestCharacter(spec);
        character.regionalGuildleves.front().rewardGil = 100;
        character.regionalGuildleves.front().rewardExp = 500;
        a.RegisterCharacter(std::move(character));
        spec.sessionId = 4300;
        spec.name      = "Applicant Two";
        spec.zoneId    = 184;
        spec.regionalGuildleves.clear();
        b.RegisterCharacter(test::MakeTestCharacter(spec));
        Admit(4200, 130, "Recruiter One");
        Admit(4300, 184, "Applicant Two");
        REQUIRE(poster.FinishLogin().succeeded);
        REQUIRE(applicant.FinishLogin().succeeded);
        REQUIRE(poster.CompleteZoneIn().succeeded);
        REQUIRE(applicant.CompleteZoneIn().succeeded);
        REQUIRE_FALSE(a.Runtime().Sessions().Contains(4300));
        REQUIRE_FALSE(b.Runtime().Sessions().Contains(4200));
        world.clientQuery = [&](std::uint32_t actor, std::uint16_t opcode, const std::vector<std::uint8_t>& payload)
        {
            const auto packet = protocol::MakeGameMessageSubPacket(opcode, actor, payload);
            REQUIRE(packet);
            ClientInput(actor, *packet);
        };
        world.clientJoin = [&](std::uint32_t actor, std::uint32_t recruiter)
        {
            const auto name = world.registry.GetSessionName(recruiter);
            REQUIRE(name);
            std::vector<std::uint8_t> tail{ 0x02 };
            tail.insert(tail.end(), name->begin(), name->end());
            tail.push_back(0);
            tail.push_back(0x0f);
            const auto packet = tests::harness::BuildEventStartPacket(actor, actor, map::kStaticActorIdBase | 24204U, 0, 0, 2, "commandContent", tail);
            REQUIRE(packet);
            ClientInput(actor, *packet);
        };
        world.Post(4200);
    }

    void ClientInput(std::uint32_t actor, const bahamut::protocol::SubPacket& packet)
    {
        const auto* session = world.registry.GetZoneSession(actor);
        REQUIRE(session);
        REQUIRE(session->currentRoute);
        const bahamut::ipc::Ipp peer{ bahamut::ipc::ParseIp(session->currentRoute->serverIp).value(), session->currentRoute->serverPort };
        const auto              bytes = bahamut::protocol::SerializeSubPacket(packet);
        REQUIRE(bytes);
        auto& map = Map(peer);
        map.Queue({ world.registry.CaptureIpcScope(actor), bahamut::ipc::ClientPacketRelay{ actor, *bytes, false } });
        map.Pump();
        const auto replies = map.TakePublished();
        for (const auto& reply : replies)
        {
            if (const auto* query = std::get_if<bahamut::ipc::ClientPacketRelay>(&reply.message); query && query->sessionId == 4300)
            {
                lastApplicantRestriction = query->recruitmentContentRestricted;
            }
            if (const auto* join = std::get_if<bahamut::ipc::PartyInvite>(&reply.message); join && join->sessionId == 4300)
            {
                lastApplicantRestriction = join->recruitmentContentRestricted;
            }
        }
        Receive(peer, replies);
    }

    bahamut::tests::harness::RecruitmentMapEndpoint& Map(const bahamut::ipc::Ipp& peer)
    {
        REQUIRE((peer == world.mapA || peer == world.mapB));
        return peer == world.mapA ? mapA : mapB;
    }

    void Receive(const bahamut::ipc::Ipp& peer, const std::vector<bahamut::ipc::IpcEnvelope>& replies)
    {
        for (const auto& reply : replies)
        {
            const auto bytes = bahamut::ipc::EncodeEnvelope(reply.scope, reply.message);
            REQUIRE(bytes);
            REQUIRE(world.endpoint.Receive({ peer, *bytes }));
        }
        world.endpoint.PumpIncomingRetained(world.context, world.now);
    }

    std::vector<bahamut::ipc::IpcEnvelope> Deliver(const RecruitmentWorldMessage& sent)
    {
        auto& map = Map(sent.peer);
        map.Queue(sent.envelope);
        map.Pump();
        return map.TakePublished();
    }

    void Exchange()
    {
        for (unsigned turn = 0; turn < 16; ++turn)
        {
            const auto sends = world.TakeWorld();
            if (sends.empty())
            {
                return;
            }
            for (const auto& sent : sends)
            {
                auto  replies = Deliver(sent);
                auto& map     = Map(sent.peer);
                if (map.client.GameplayResuming())
                {
                    auto& app = sent.peer == world.mapA ? a : b;
                    static_cast<void>(app.EngineForTest().ResumeGameplayTurn(1000, map.client));
                    const auto resumed = map.TakePublished();
                    replies.insert(replies.end(), resumed.begin(), resumed.end());
                }
                Receive(sent.peer, replies);
            }
        }
        FAIL("real recruitment peers did not settle");
    }

    void Admit(std::uint32_t actor, std::uint32_t zone, std::string_view name)
    {
        const auto sessionFrame = MakeSessionIdSubPacket(actor);
        REQUIRE(sessionFrame);
        const auto plan = world.registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, zone, world.routes);
        REQUIRE(plan.Succeeded());
        REQUIRE(plan.backendSend);
        world.sessions[std::to_string(actor)] = actor;
        world.channels[std::to_string(actor)] = { bahamut::world::WorldClientChannel::Zone, actor, plan.admissionCredential, plan.connectionGeneration };
        static_cast<void>(world.endpoint.server.DispatchScopedBackendSends(world.context, std::vector<bahamut::world::BackendSend>{ *plan.backendSend }));
        Exchange();
        if (plan.action == bahamut::world::WorldClientSessionAction::WaitingForSave)
        {
            REQUIRE_FALSE(world.registry.GetRetiringMapOwner(actor));
            const auto resumed = world.registry.ResumeWaitingAdmission(world.channels.at(std::to_string(actor)), world.routes);
            REQUIRE(resumed.Succeeded());
            REQUIRE(resumed.backendSend);
            REQUIRE(std::holds_alternative<bahamut::ipc::SessionBegin>(resumed.backendSend->message));
            static_cast<void>(world.endpoint.server.DispatchScopedBackendSends(world.context, std::vector<bahamut::world::BackendSend>{ *resumed.backendSend }));
            Exchange();
        }
        REQUIRE(world.registry.GetZoneSession(actor));
        world.registry.SetSessionName(actor, name);
        world.pending.clear();
    }

    static const RecruitmentWorldMessage& Role(const std::vector<RecruitmentWorldMessage>& controls, std::uint8_t role)
    {
        const auto found = std::find_if(controls.begin(), controls.end(), [&](const auto& sent)
                                        {
                                            return std::get<bahamut::ipc::RecruitmentStatusCommand>(sent.envelope.message).targetRoles == role;
                                        });
        REQUIRE(found != controls.end());
        return *found;
    }

    void Restrict(bool restrictPoster)
    {
        auto& runtime = restrictPoster ? a.Runtime() : b.Runtime();
        auto* session = runtime.Sessions().GetSession(restrictPoster ? 4200 : 4300);
        REQUIRE(session);
        bahamut::map::MapDirectorState director;
        director.isOwned   = true;
        director.isStarted = true;
        director.zoneId    = session->zoneId;
        director.guildleve.emplace();
        director.guildleve->phase = bahamut::map::MapDirectorState::Guildleve::Phase::Started;
        session->directors.push_back(std::move(director));
        REQUIRE(bahamut::map::IsRecruitmentContentRestricted(runtime.Sessions(), session->sessionId));
    }

    void PreparePosterStart()
    {
        const auto camp = bahamut::test::ProductionScriptActorId(130, "Camp_Bloodshore_Aetheryte");
        REQUIRE(camp != 0);
        poster.SeedHomePoint(1280005);
        poster.SeedStreamedActor(camp);
        REQUIRE(poster.StartEvent(camp, "talkDefault", 2).succeeded);
        REQUIRE(poster.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
        REQUIRE(poster.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, 0x2a, 0x6d, 0x0f }).succeeded);
        REQUIRE(poster.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x03, 0x0f }).succeeded);
        REQUIRE(poster.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
    }

    void QueuePosterStart()
    {
        const auto camp   = bahamut::test::ProductionScriptActorId(130, "Camp_Bloodshore_Aetheryte");
        const auto packet = BuildEventUpdatePacket(4200, camp, 0, 0, 0, 2, { 0x00, 0, 0, 0, 3, 0x0f });
        REQUIRE(packet);
        const auto bytes = bahamut::protocol::SerializeSubPacket(*packet);
        REQUIRE(bytes);
        mapA.Queue({ world.registry.CaptureIpcScope(4200), bahamut::ipc::ClientPacketRelay{ 4200, *bytes, false } });
        mapA.Pump();
    }

    void EnterPosterContent()
    {
        const auto master = poster.FindDirector("Guildleve/PrivateGLBattleSweepNormal");
        REQUIRE(master != 0);
        REQUIRE_FALSE(mapA.client.GameplayHeld());
        REQUIRE(poster.StartEvent(master, "noticeEvent", 5).succeeded);
        const auto now    = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                           std::chrono::system_clock::now().time_since_epoch())
                                                           .count());
        auto&      engine = a.EngineForTest();
        bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, now);
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, bahamut::map::MapGameplayPollKind::Runtime, now, mapA.client));
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, bahamut::map::MapGameplayPollKind::Runtime, now + 3000, mapA.client));
        REQUIRE(bahamut::map::IsRecruitmentContentRestricted(a.Runtime().Sessions(), 4200));
        static_cast<void>(mapA.TakePublished());
    }
};

} // namespace

TEST_CASE("normal party invites require fresh Map authority", "[world][ipc][party][lua][database][ipc-server]")
{
    using namespace bahamut;
    RecruitmentRuntimePair pair;
    auto&                  fixture = pair.world;
    SECTION("a restricted inviter sends only its unavailable text")
    {
        for (const auto command : { ipc::kPartyInviteByActorIdCommand, ipc::kPartyInviteByNameCommand })
        {
            fixture.pending.clear();
            fixture.SendActor(4200, ipc::PartyInvite{ 4200, command, "Applicant Two", 4300, true });
            CHECK(fixture.TakeWorld().empty());
            CHECK(fixture.TextCount(4200, 30544) == 1);
            REQUIRE(fixture.pending.contains("4200"));
            CHECK(fixture.pending.at("4200").backendClientSends.size() == 1);
            CHECK_FALSE(fixture.pending.contains("4300"));
            CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
            CHECK(fixture.registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
        }
        fixture.pending.clear();
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300, false });
        CHECK(fixture.TextCount(4300, 30430) == 1);
        REQUIRE(fixture.pending.contains("4300"));
        CHECK_FALSE(fixture.pending.at("4300").backendClientSends.empty());
    }
    SECTION("accept completes once after both Maps hold")
    {
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
        const auto& offer  = fixture.pending.at("4300").backendClientSends;
        const auto  header = std::find_if(offer.begin(), offer.end(), [](const auto& packet)
                                          {
                                             return packet.GameOpcode() == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupHeader);
                                          });
        REQUIRE(header != offer.end());
        protocol::ByteReader invitation(std::span<const std::uint8_t>(header->payload).subspan(protocol::game::support::kGroupHeaderGroupIdOffset));
        const auto           invitationKey = invitation.ReadUInt64();
        pair.Exchange();
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        const auto& command = std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message);
        CHECK(command.stage == ipc::kRecruitmentStatusPartyInvite);
        REQUIRE(invitationKey);
        CHECK(command.listingKey == *invitationKey);
        CHECK(command.listingKey != 0);
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK(fixture.TakeWorld().empty());
        pair.Receive(acquire.front().peer, pair.Deliver(acquire.front()));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        const auto held = pair.Deliver(acquire.back());
        pair.Receive(acquire.back().peer, held);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
        pair.Receive(acquire.back().peer, held);
        pair.Exchange();
        REQUIRE(pair.a.Runtime().Sessions().GetSession(4200)->currentParty);
        REQUIRE(pair.b.Runtime().Sessions().GetSession(4300)->currentParty);
        CHECK(pair.a.Runtime().Sessions().GetSession(4200)->currentParty->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
        CHECK(pair.b.Runtime().Sessions().GetSession(4300)->currentParty->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
        CHECK_FALSE(pair.mapA.client.GameplayHeld());
        CHECK_FALSE(pair.mapB.client.GameplayHeld());
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK(fixture.TakeWorld().empty());
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    }
    SECTION("either actor becoming restricted consumes the invitation")
    {
        const bool posterRestricted = GENERATE(true, false);
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
        pair.Exchange();
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        const auto  role    = posterRestricted ? ipc::kRecruitmentStatusPoster : ipc::kRecruitmentStatusApplicant;
        const auto& healthy = pair.Role(acquire, posterRestricted ? ipc::kRecruitmentStatusApplicant : ipc::kRecruitmentStatusPoster);
        const auto& denied  = pair.Role(acquire, role);
        pair.Receive(healthy.peer, pair.Deliver(healthy));
        pair.Restrict(posterRestricted);
        const auto replies = pair.Deliver(denied);
        REQUIRE(replies.size() == 1);
        REQUIRE(std::get<ipc::RecruitmentStatusResult>(replies.front().message).status == ipc::kRecruitmentStatusRestricted);
        pair.Receive(denied.peer, replies);
        CHECK(fixture.TextCount(4200, 30544) == 1);
        CHECK(fixture.TextCount(4300, 30544) == 1);
        CHECK(fixture.TextCount(4300, 30548) == 0);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        CHECK(fixture.registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
        pair.Exchange();
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK(fixture.TakeWorld().empty());
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
        fixture.Query(4300, 0x01C7, std::vector<std::uint8_t>(56, 0));
        protocol::ByteReader count(std::span<const std::uint8_t>(fixture.pending.at("4300").backendClientSends.back().payload).subspan(0x960));
        CHECK(count.ReadUInt32() == 1);
    }
}

TEST_CASE("normal party cancellation preserves a replacement invitation", "[world][ipc][party][ipc-server]")
{
    using namespace bahamut;
    RecruitmentWorldFixture fixture;
    fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
    fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
    REQUIRE(acquire.size() == 2);
    fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
    const auto oldKey   = std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message).listingKey;
    const auto declined = fixture.registry.ApplyBackendGroupInviteResult({ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 0 });
    REQUIRE(declined.Succeeded());
    CHECK(std::count_if(declined.clientPacketSends.begin(), declined.clientPacketSends.end(), [](const auto& send)
                        {
                            return send.packet.GameOpcode() == static_cast<std::uint16_t>(protocol::MapServerOpcode::DeleteGroup);
                        }) == 2);
    REQUIRE(fixture.registry.ApplyBackendPartyInvite({ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 }).Succeeded());
    auto&      parties     = world::WorldClientSessionRegistryTestAccess::Parties(fixture.registry);
    const auto replacement = parties.GetInviteRelation(4300);
    REQUIRE(replacement);
    REQUIRE(replacement->groupId != oldKey);
    fixture.pending.clear();
    fixture.Advance(0);
    fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
    for (const auto actor : { 4200U, 4300U })
    {
        CHECK(fixture.TextCount(actor, 30544) == 0);
        CHECK(fixture.OpcodeCount(actor, protocol::MapServerOpcode::DeleteGroup) == 0);
    }
    REQUIRE(parties.GetInviteRelation(4300));
    CHECK(parties.GetInviteRelation(4300)->groupId == replacement->groupId);
    const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
    REQUIRE(release.size() == 2);
    for (const auto& sent : release)
    {
        fixture.Reply(sent, ipc::kRecruitmentStatusReleased);
    }
    fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    const auto fresh = fixture.Controls(ipc::kRecruitmentStatusAcquire);
    REQUIRE(fresh.size() == 2);
    CHECK(std::get<ipc::RecruitmentStatusCommand>(fresh.front().envelope.message).listingKey == replacement->groupId);
    for (const auto& sent : fresh)
    {
        fixture.Reply(sent, ipc::kRecruitmentStatusHeld);
    }
    CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
}

TEST_CASE("normal party disconnect does not duplicate invite cancellation", "[world][ipc][party][ipc-server]")
{
    using namespace bahamut;
    RecruitmentWorldFixture fixture;
    fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
    fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
    REQUIRE(acquire.size() == 2);
    fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
    const auto disconnected = fixture.registry.ApplyClientDisconnect(4300);
    REQUIRE(disconnected.Succeeded());
    CHECK(std::count_if(disconnected.clientPacketSends.begin(), disconnected.clientPacketSends.end(), [](const auto& send)
                        {
                            return send.targetSessionId == 4200 && send.packet.GameOpcode() == static_cast<std::uint16_t>(protocol::MapServerOpcode::DeleteGroup);
                        }) == 1);
    fixture.pending.clear();
    fixture.Advance(0);
    fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
    CHECK(fixture.TextCount(4200, 30544) == 0);
    CHECK(fixture.TextCount(4300, 30544) == 0);
    CHECK(fixture.OpcodeCount(4200, protocol::MapServerOpcode::DeleteGroup) == 0);
    CHECK(fixture.OpcodeCount(4300, protocol::MapServerOpcode::DeleteGroup) == 0);
    CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
    CHECK(fixture.registry.GetZoneSession(4300) == nullptr);
    CHECK(fixture.Controls(ipc::kRecruitmentStatusRelease).size() == 2);
}

TEST_CASE("normal party cancellation preserves replacement recruitment resets", "[world][ipc][party][lua][database][ipc-server]")
{
    using namespace bahamut;
    RecruitmentRuntimePair pair;
    auto&                  fixture = pair.world;
    REQUIRE(fixture.registry.ApplyBackendPartyInvite({ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 }).Succeeded());
    const auto staged = fixture.registry.ApplyBackendGroupInviteResult({ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    REQUIRE(staged.recruitmentWork);
    const auto prepared = world::WorldClientSessionRegistryTestAccess::Prepare(fixture.registry, *staged.recruitmentWork, world::RecruitmentTime{ std::chrono::milliseconds(fixture.now) });
    REQUIRE(prepared.candidate);
    pair.Admit(4200, 130, "Recruiter One");
    REQUIRE(fixture.registry.GetZoneSession(4200)->registrationGeneration != prepared.candidate->posterGeneration);
    REQUIRE(pair.poster.FinishLogin().succeeded);
    REQUIRE(pair.poster.CompleteZoneIn().succeeded);
    fixture.Post(4200);
    world::WorldClientSessionRegistryTestAccess::Parties(fixture.registry).EndRecruitment(4200);
    const auto canceled = world::WorldClientSessionRegistryTestAccess::Cancel(fixture.registry, *prepared.candidate, world::RecruitmentTime{ std::chrono::milliseconds(fixture.now) });
    REQUIRE(canceled.Succeeded());
    REQUIRE(canceled.clientPacketSends.size() == 1);
    CHECK(canceled.clientPacketSends.front().targetSessionId == 4200);
    CHECK(canceled.clientPacketSends.front().packet.GameOpcode() == static_cast<std::uint16_t>(protocol::MapServerOpcode::RecruiterState));
    const auto& payload = canceled.clientPacketSends.front().packet.payload;
    REQUIRE(payload.size() >= 14);
    CHECK(payload[12] == 0);
    CHECK(payload[13] == 0);
}

TEST_CASE("normal party capacity race retains the full party text", "[world][ipc][party][ipc-server]")
{
    using namespace bahamut;
    RecruitmentWorldFixture fixture;
    for (std::uint32_t actor = 4400; actor < 4406; ++actor)
    {
        fixture.Add(actor, 193, "Earlier Member " + std::to_string(actor));
        world::WorldClientSessionRegistryTestAccess::AdmitMember(fixture.registry, 4200, actor);
    }
    fixture.Add(4500, 184, "Last Member");
    REQUIRE(fixture.registry.GetPartySnapshot(4200)->memberActorIds.size() == world::kPartyMemberLimit - 1);
    fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
    fixture.pending.clear();
    fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
    REQUIRE(acquire.size() == 2);
    fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
    world::WorldClientSessionRegistryTestAccess::AdmitMember(fixture.registry, 4200, 4500);
    fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
    for (const auto actor : { 4200U, 4300U })
    {
        CHECK(fixture.TextCount(actor, 30511) == 1);
        CHECK(fixture.TextCount(actor, 30544) == 0);
        CHECK(fixture.OpcodeCount(actor, protocol::MapServerOpcode::DeleteGroup) == 1);
    }
    CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds.size() == world::kPartyMemberLimit);
    CHECK(fixture.registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
    CHECK_FALSE(world::WorldClientSessionRegistryTestAccess::Parties(fixture.registry).GetInviteRelation(4300));
    CHECK(fixture.Controls(ipc::kRecruitmentStatusRelease).size() == 2);
}

TEST_CASE("normal party scope mismatch consumes the pending invitation", "[world][ipc][party][ipc-server]")
{
    using namespace bahamut;
    RecruitmentWorldFixture fixture;
    fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
    const auto staged = fixture.registry.ApplyBackendGroupInviteResult({ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    REQUIRE(staged.recruitmentWork);
    auto scope = fixture.registry.CaptureIpcScope(4300);
    ++scope.attachmentGeneration;
    fixture.pending.clear();
    fixture.endpoint.QueueRecruitmentWithScope(fixture.context, *staged.recruitmentWork, scope);
    CHECK(fixture.TakeWorld().empty());
    for (const auto actor : { 4200U, 4300U })
    {
        CHECK(fixture.TextCount(actor, 30544) == 1);
        CHECK(fixture.OpcodeCount(actor, protocol::MapServerOpcode::DeleteGroup) == 1);
        CHECK(fixture.registry.GetPartySnapshot(actor)->memberActorIds == std::vector<std::uint32_t>{ actor });
    }
    CHECK_FALSE(world::WorldClientSessionRegistryTestAccess::Parties(fixture.registry).GetInviteRelation(4300));
    fixture.pending.clear();
    fixture.endpoint.QueueRecruitmentWithScope(fixture.context, *staged.recruitmentWork, scope);
    CHECK(fixture.pending.empty());
}

TEST_CASE("normal party authority respects deadlines and shared Maps", "[world][ipc][party][ipc-server]")
{
    using namespace bahamut;
    RecruitmentWorldFixture fixture;
    SECTION("a shared Map receives one combined authority command")
    {
        fixture.Add(4400, 193, "Shared Invitee");
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4400 });
        fixture.pending.clear();
        fixture.SendActor(4400, ipc::GroupInviteResult{ 4400, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 1);
        CHECK(std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message).targetRoles == 3);
        CHECK(std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message).stage == ipc::kRecruitmentStatusPartyInvite);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4400 });
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 1);
        fixture.Reply(release.front(), ipc::kRecruitmentStatusReleased);
    }
    SECTION("deadline or invitation expiry cancels at equality")
    {
        const bool invitationExpiry = GENERATE(false, true);
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
        if (invitationExpiry)
        {
            fixture.Advance(59999);
        }
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        if (!invitationExpiry)
        {
            fixture.Advance(14999);
            CHECK(fixture.TakeWorld().empty());
            CHECK(fixture.TextCount(4300, 30544) == 0);
        }
        fixture.Advance(1);
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        CHECK(fixture.TextCount(4200, 30544) == 1);
        CHECK(fixture.TextCount(4300, 30544) == 1);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        for (const auto& sent : release)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusReleased);
        }
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK(fixture.TakeWorld().empty());
    }
    SECTION("either unavailable Map consumes the invitation")
    {
        const bool posterUnavailable = GENERATE(true, false);
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        for (const auto& sent : acquire)
        {
            const auto& command = std::get<ipc::RecruitmentStatusCommand>(sent.envelope.message);
            if (command.targetRoles == (posterUnavailable ? ipc::kRecruitmentStatusPoster : ipc::kRecruitmentStatusApplicant))
            {
                fixture.Reply(sent, ipc::kRecruitmentStatusUnavailable);
                break;
            }
        }
        CHECK(fixture.TextCount(4200, 30544) == 1);
        CHECK(fixture.TextCount(4300, 30544) == 1);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        CHECK(fixture.registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        for (const auto& sent : release)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusReleased);
        }
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK(fixture.TakeWorld().empty());
    }
    SECTION("a leader change cancels held acceptance")
    {
        fixture.Add(4400, 193, "Next Leader");
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4400 });
        REQUIRE(fixture.endpoint.CompleteRecruitment(fixture.context, ipc::GroupInviteResult{ 4400, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }, fixture.now).Succeeded());
        REQUIRE(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4400 });
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        fixture.SendActor(4200, ipc::PartyModify{ 4200, ipc::kPartyPromoteByActorIdCommand, "", 4400 });
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        CHECK(fixture.TextCount(4200, 30544) == 1);
        CHECK(fixture.TextCount(4300, 30544) == 1);
        CHECK(fixture.registry.GetPartySnapshot(4200)->leaderActorId == 4400);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4400 });
        CHECK(fixture.registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
    }
    SECTION("an inviter beginning a zone change cancels held acceptance")
    {
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
        fixture.pending.clear();
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        const auto generation = fixture.registry.CaptureIpcScope(4200).worldRegistrationGeneration;
        fixture.SendActor(4200, ipc::WorldRequestZoneChange{ 4200, { 184, 1, 0, 0, 0, 0 }, 0, {}, { 1, 101 }, generation });
        REQUIRE(fixture.registry.GetZoneSession(4200)->pendingRoute);
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        CHECK(fixture.TextCount(4200, 30544) == 1);
        CHECK(fixture.TextCount(4300, 30544) == 1);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        CHECK(fixture.registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
        CHECK(fixture.Controls(ipc::kRecruitmentStatusRelease).size() == 2);
    }
    SECTION("waiting for busy Maps does not extend ingress deadline")
    {
        fixture.Add(4400, 193, "Queued Inviter");
        fixture.Add(4500, 184, "Queued Invitee");
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 });
        fixture.SendActor(4300, ipc::GroupInviteResult{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        REQUIRE(fixture.Controls(ipc::kRecruitmentStatusAcquire).size() == 2);
        fixture.Advance(100);
        fixture.SendActor(4400, ipc::PartyInvite{ 4400, ipc::kPartyInviteByActorIdCommand, "", 4500 });
        fixture.pending.clear();
        fixture.SendActor(4500, ipc::GroupInviteResult{ 4500, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK(fixture.TakeWorld().empty());
        fixture.Advance(14900);
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        CHECK(fixture.TextCount(4500, 30544) == 0);
        fixture.Advance(100);
        CHECK(fixture.TakeWorld().empty());
        CHECK(fixture.TextCount(4400, 30544) == 1);
        CHECK(fixture.TextCount(4500, 30544) == 1);
        CHECK(fixture.registry.GetPartySnapshot(4400)->memberActorIds == std::vector<std::uint32_t>{ 4400 });
        CHECK(fixture.registry.GetPartySnapshot(4500)->memberActorIds == std::vector<std::uint32_t>{ 4500 });
        for (const auto& sent : release)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusReleased);
        }
        fixture.SendActor(4500, ipc::GroupInviteResult{ 4500, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK(fixture.TakeWorld().empty());
    }
}

TEST_CASE("recruitment rechecks a remote poster before acceptance and join", "[world][ipc][recruitment][lua][database][ipc-server]")
{
    using namespace bahamut;
    RecruitmentRuntimePair pair;
    auto&                  fixture = pair.world;
    SECTION("unrestricted peers complete acceptance and join once")
    {
        fixture.Accept();
        auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        auto first = pair.Deliver(acquire.front());
        pair.Receive(acquire.front().peer, first);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        auto second = pair.Deliver(acquire.back());
        pair.Receive(acquire.back().peer, second);
        CHECK(fixture.AcceptanceAnswer(true));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        pair.Exchange();
        fixture.pending.clear();
        fixture.Join();
        acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        first = pair.Deliver(acquire.front());
        pair.Receive(acquire.front().peer, first);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        second = pair.Deliver(acquire.back());
        pair.Receive(acquire.back().peer, second);
        const auto party = fixture.registry.GetPartySnapshot(4200);
        REQUIRE(party);
        CHECK(party->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
        pair.Receive(acquire.back().peer, second);
        pair.Exchange();
        REQUIRE(pair.a.Runtime().Sessions().GetSession(4200)->currentParty);
        REQUIRE(pair.b.Runtime().Sessions().GetSession(4300)->currentParty);
        CHECK(pair.a.Runtime().Sessions().GetSession(4200)->currentParty->memberActorIds == party->memberActorIds);
        CHECK(pair.b.Runtime().Sessions().GetSession(4300)->currentParty->memberActorIds == party->memberActorIds);
        fixture.Join();
        pair.Exchange();
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == party->memberActorIds);
    }
    SECTION("a newly restricted actor refuses either stage")
    {
        bool finalJoin    = false;
        bool posterDenied = true;
        SECTION("poster before acceptance")
        {
        }
        SECTION("poster before final join")
        {
            finalJoin = true;
        }
        SECTION("applicant before acceptance")
        {
            posterDenied = false;
        }
        SECTION("applicant before final join")
        {
            posterDenied = false;
            finalJoin    = true;
        }
        if (finalJoin)
        {
            fixture.Accept();
            pair.Exchange();
            REQUIRE(fixture.AcceptanceAnswer(true));
            fixture.pending.clear();
            fixture.Join();
        }
        else
        {
            fixture.Accept();
        }
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        REQUIRE(pair.lastApplicantRestriction == std::optional<bool>{ false });
        const auto  role    = posterDenied ? ipc::kRecruitmentStatusPoster : ipc::kRecruitmentStatusApplicant;
        const auto& waiting = pair.Role(acquire, role);
        const auto& healthy = pair.Role(acquire, posterDenied ? ipc::kRecruitmentStatusApplicant : ipc::kRecruitmentStatusPoster);
        pair.Receive(healthy.peer, pair.Deliver(healthy));
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        pair.Restrict(posterDenied);
        if (posterDenied)
        {
            CHECK_FALSE(map::IsRecruitmentContentRestricted(pair.b.Runtime().Sessions(), 4300));
        }
        const auto replies = pair.Deliver(waiting);
        REQUIRE(replies.size() == 1);
        const auto* denied = std::get_if<ipc::RecruitmentStatusResult>(&replies.front().message);
        REQUIRE(denied);
        CHECK(denied->status == ipc::kRecruitmentStatusRestricted);
        CHECK(denied->restrictedRoles == role);
        pair.Receive(waiting.peer, replies);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        if (!finalJoin)
        {
            CHECK(fixture.AcceptanceAnswer(false));
        }
        pair.Exchange();
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
        fixture.pending.clear();
        fixture.Query(4300, 0x01C7, std::vector<std::uint8_t>(56, 0));
        const auto& packets = fixture.pending.at("4300").backendClientSends;
        REQUIRE(packets.size() == 1);
        protocol::ByteReader count(std::span<const std::uint8_t>(packets.front().payload).subspan(0x960));
        CHECK(count.ReadUInt32() == (posterDenied ? 0U : 1U));
        fixture.pending.clear();
        fixture.Accept();
        pair.Exchange();
        CHECK(fixture.AcceptanceAnswer(false));
        fixture.Join();
        pair.Exchange();
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
    }
}

TEST_CASE("recruitment poster authority cannot cross content or registration changes", "[world][ipc][recruitment][guildleve][lua][database][ipc-server]")
{
    using namespace bahamut;
    RecruitmentRuntimePair pair;
    auto&                  fixture = pair.world;
    SECTION("an emitted local grant freezes real content until World releases it")
    {
        pair.PreparePosterStart();
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        const auto& poster    = pair.Role(acquire, ipc::kRecruitmentStatusPoster);
        const auto& applicant = pair.Role(acquire, ipc::kRecruitmentStatusApplicant);
        const auto  delayed   = pair.Deliver(poster);
        REQUIRE(pair.mapA.client.GameplayHeld());
        pair.QueuePosterStart();
        auto& engine = pair.a.EngineForTest();
        bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, 1000);
        CHECK(bahamut::map::MapEngineTestAccess::Poll(engine, map::MapGameplayPollKind::Runtime, 2000, pair.mapA.client).resultCode == map::MapGameplayPollResultCode::Deferred);
        const auto* session = pair.a.Runtime().Sessions().GetSession(4200);
        REQUIRE(session);
        CHECK(session->character->regionalGuildleves.front().state == map::CharacterRegionalGuildleve::AttemptState::Accepted);
        CHECK(session->contentAreas.empty());
        CHECK(pair.poster.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
        CHECK(pair.mapA.TakePublished().empty());
        pair.Receive(applicant.peer, pair.Deliver(applicant));
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        pair.Receive(poster.peer, delayed);
        CHECK(fixture.AcceptanceAnswer(true));
        CHECK(session->character->regionalGuildleves.front().state == map::CharacterRegionalGuildleve::AttemptState::Accepted);
        pair.Exchange();
        pair.EnterPosterContent();
        CHECK(session->character->regionalGuildleves.front().state == map::CharacterRegionalGuildleve::AttemptState::Active);
        CHECK(map::IsRecruitmentContentRestricted(pair.a.Runtime().Sessions(), 4200));
        fixture.pending.clear();
        fixture.Join();
        pair.Exchange();
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
    }
    SECTION("real content entry before acquisition denies the poster")
    {
        pair.PreparePosterStart();
        pair.QueuePosterStart();
        static_cast<void>(pair.mapA.TakePublished());
        pair.EnterPosterContent();
        REQUIRE(map::IsRecruitmentContentRestricted(pair.a.Runtime().Sessions(), 4200));
        fixture.Accept();
        pair.Exchange();
        CHECK(fixture.AcceptanceAnswer(false));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
    }
    SECTION("World replacement ends the old operation before admitting G2")
    {
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        const auto& poster    = pair.Role(acquire, ipc::kRecruitmentStatusPoster);
        const auto& applicant = pair.Role(acquire, ipc::kRecruitmentStatusApplicant);
        const auto  delayed   = pair.Deliver(poster);
        pair.Receive(applicant.peer, pair.Deliver(applicant));
        const auto oldScope = fixture.registry.CaptureIpcScope(4200);
        const auto oldLocal = pair.a.Runtime().Sessions().GetSession(4200)->registrationGeneration;
        const auto oldKey   = fixture.listingKeys.at(4200);
        pair.Admit(4200, 130, "Recruiter One");
        const auto current = fixture.registry.CaptureIpcScope(4200);
        REQUIRE(current.worldRegistrationGeneration != oldScope.worldRegistrationGeneration);
        REQUIRE(pair.a.Runtime().Sessions().GetSession(4200)->registrationGeneration != oldLocal);
        REQUIRE(pair.poster.FinishLogin().succeeded);
        REQUIRE(pair.poster.CompleteZoneIn().succeeded);
        fixture.Post(4200);
        REQUIRE(fixture.listingKeys.at(4200) != oldKey);
        fixture.Accept();
        const auto fresh = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(fresh.size() == 2);
        const auto& currentPoster    = pair.Role(fresh, ipc::kRecruitmentStatusPoster);
        const auto& currentApplicant = pair.Role(fresh, ipc::kRecruitmentStatusApplicant);
        const auto  held             = pair.Deliver(currentPoster);
        REQUIRE(held.size() == 1);
        REQUIRE(pair.mapA.client.GameplayHeld());
        pair.Receive(poster.peer, delayed);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        auto oldRelease                                                            = poster;
        std::get<ipc::RecruitmentStatusCommand>(oldRelease.envelope.message).phase = ipc::kRecruitmentStatusRelease;
        static_cast<void>(pair.Deliver(oldRelease));
        CHECK(pair.mapA.client.GameplayHeld());
        auto  altered = held;
        auto& wrong   = std::get<ipc::RecruitmentStatusResult>(altered.front().message);
        ++wrong.poster.attachmentGeneration;
        pair.Receive(currentPoster.peer, altered);
        altered = held;
        ++std::get<ipc::RecruitmentStatusResult>(altered.front().message).listingKey;
        pair.Receive(currentPoster.peer, altered);
        altered                                                               = held;
        std::get<ipc::RecruitmentStatusResult>(altered.front().message).stage = ipc::kRecruitmentStatusFinalJoin;
        pair.Receive(currentPoster.peer, altered);
        altered                        = held;
        auto& roles                    = std::get<ipc::RecruitmentStatusResult>(altered.front().message);
        roles.targetRoles              = ipc::kRecruitmentStatusPoster | ipc::kRecruitmentStatusApplicant;
        roles.applicantLocalGeneration = pair.b.Runtime().Sessions().GetSession(4300)->registrationGeneration;
        pair.Receive(currentPoster.peer, altered);
        pair.Receive(currentApplicant.peer, held);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        pair.Receive(currentPoster.peer, held);
        altered = held;
        ++std::get<ipc::RecruitmentStatusResult>(altered.front().message).posterLocalGeneration;
        pair.Receive(currentPoster.peer, altered);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        pair.Receive(currentApplicant.peer, pair.Deliver(currentApplicant));
        CHECK(fixture.AcceptanceAnswer(true));
        pair.Exchange();
        fixture.pending.clear();
        fixture.Join();
        pair.Exchange();
        REQUIRE(fixture.registry.GetPartySnapshot(4200));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    }
    SECTION("a roster reaching the posted capacity cancels an already-held grant")
    {
        test::PlayerSpec spec;
        spec.sessionId = 4400;
        spec.name      = "Earlier Invitee";
        spec.zoneId    = 184;
        pair.b.RegisterCharacter(test::MakeTestCharacter(spec));
        pair.Admit(4400, 184, spec.name);
        test::TestPlayer earlier(pair.b, 4400);
        REQUIRE(earlier.FinishLogin().succeeded);
        REQUIRE(earlier.CompleteZoneIn().succeeded);
        fixture.Post(4200, 1);
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        REQUIRE(std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message).stage == ipc::kRecruitmentStatusAcceptance);
        pair.Receive(acquire.front().peer, pair.Deliver(acquire.front()));
        const auto delayed = pair.Deliver(acquire.back());
        REQUIRE(delayed.size() == 1);
        REQUIRE(std::get<ipc::RecruitmentStatusResult>(delayed.front().message).status == ipc::kRecruitmentStatusHeld);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK_FALSE(fixture.AcceptanceAnswer(false));
        const auto bytes = ipc::EncodeEnvelope(delayed.front().scope, delayed.front().message);
        REQUIRE(bytes);
        REQUIRE(fixture.endpoint.Receive({ acquire.back().peer, *bytes }));
        ipc::Ipp                 source;
        ipc::IpcEnvelope         envelope;
        ipc::IncomingReservation reservation;
        REQUIRE(fixture.endpoint.channel.TryReceive(source, envelope, reservation));
        REQUIRE(fixture.endpoint.server.ProcessValidatedEnvelope(fixture.context, fixture.endpoint.peers, source, envelope, fixture.now, [&](const auto& from, const auto& received)
                                                                 {
                                                                     // Change the World roster after the periodic sweep, at final Held dispatch.
                                                                     world::WorldClientSessionRegistryTestAccess::AdmitMember(fixture.registry, 4200, 4400);
                                                                     return fixture.endpoint.server.DispatchScopedEnvelope(from, received);
                                                                 },
                                                                 std::move(reservation)));
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK(fixture.AcceptanceAnswer(false));
        pair.Exchange();
        REQUIRE(fixture.registry.GetPartySnapshot(4200));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4400 });
    }
    SECTION("a queued acceptance refuses preparation after a normal join fills the listing")
    {
        test::PlayerSpec spec;
        spec.sessionId = 4400;
        spec.name      = "Earlier Invitee";
        spec.zoneId    = 184;
        pair.b.RegisterCharacter(test::MakeTestCharacter(spec));
        pair.Admit(4400, 184, spec.name);
        test::TestPlayer earlier(pair.b, 4400);
        REQUIRE(earlier.FinishLogin().succeeded);
        REQUIRE(earlier.CompleteZoneIn().succeeded);
        fixture.Post(4200, 1);
        fixture.SendActor(4200, ipc::PartyInvite{ 4200, ipc::kPartyInviteByActorIdCommand, "", 4400 });
        pair.Exchange();
        fixture.pending.clear();
        fixture.SendActor(4400, ipc::GroupInviteResult{ 4400, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        CHECK(std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message).stage == ipc::kRecruitmentStatusPartyInvite);
        fixture.Accept();
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK(fixture.TakeWorld().empty());
        pair.Receive(acquire.front().peer, pair.Deliver(acquire.front()));
        pair.Receive(acquire.back().peer, pair.Deliver(acquire.back()));
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK(fixture.AcceptanceAnswer(false));
        pair.Exchange();
        REQUIRE(fixture.registry.GetPartySnapshot(4200));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4400 });
    }
}

TEST_CASE("recruitment status cancellation and release remain fenced", "[world][ipc][recruitment][ipc-server]")
{
    using namespace bahamut;
    RecruitmentWorldFixture fixture;
    auto&                   registry = fixture.registry;

    SECTION("the inclusive pre-acceptance deadline cancels before a late Held")
    {
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        fixture.Advance(14999);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK(fixture.TakeWorld().empty());
        fixture.Advance(1);
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        CHECK(fixture.AcceptanceAnswer(false));
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        fixture.Join();
        CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
        fixture.Reply(release.front(), ipc::kRecruitmentStatusReleased);
        fixture.Reply(release.front(), ipc::kRecruitmentStatusReleased);
        fixture.Advance(14999);
        CHECK(registry.GetZoneSession(4300) != nullptr);
        fixture.Advance(1);
        fixture.SettleSessionEnd();
        CHECK_FALSE(registry.CaptureIpcPeerScope({ release.back().peer.IpString(), release.back().peer.Port() }).kind == ipc::MessageScope::Peer);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
    }
    SECTION("a missing Acquire result releases both captured associations")
    {
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        fixture.Advance(15000);
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        for (const auto& sent : release)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusReleased);
        }
        fixture.Accept();
        const auto current = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(current.size() == 2);
        CHECK(std::get<ipc::RecruitmentStatusCommand>(current.front().envelope.message).operationId > std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message).operationId);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        fixture.Reply(release.front(), ipc::kRecruitmentStatusReleased);
        CHECK(fixture.TakeWorld().empty());
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        for (const auto& sent : current)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusHeld);
        }
        CHECK(fixture.AcceptanceAnswer(true));
        const auto currentRelease = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(currentRelease.size() == 2);
    }
    SECTION("a final join keeps the original authorization expiry")
    {
        fixture.CompleteAcceptance();
        fixture.Advance(14999);
        fixture.Join();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        CHECK(std::get<ipc::RecruitmentStatusCommand>(acquire.front().envelope.message).stage == ipc::kRecruitmentStatusFinalJoin);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        fixture.Advance(1);
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
        for (const auto& sent : release)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusReleased);
        }
        fixture.Join();
        CHECK(fixture.Controls(ipc::kRecruitmentStatusAcquire).empty());
        CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
    }
    SECTION("a blocked Release closes its association at the cleanup deadline")
    {
        fixture.CompleteAcceptance();
        fixture.Join();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        for (const auto& sent : acquire)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusHeld);
        }
        std::size_t blocked = 0;
        static_cast<void>(fixture.endpoint.transport.FlushOutbound(1000, [&](const auto&, std::span<const std::uint8_t> bytes)
                                                                   {
                                                                       const auto envelope = ipc::DecodeEnvelope(bytes);
                                                                       REQUIRE(envelope);
                                                                       if (const auto* command = std::get_if<ipc::RecruitmentStatusCommand>(&envelope->message);
                                                                           command && command->phase == ipc::kRecruitmentStatusRelease)
                                                                       {
                                                                           ++blocked;
                                                                           return ipc::SendResult::WouldBlock;
                                                                       }
                                                                       return ipc::SendResult::Accepted;
                                                                   }));
        CHECK(blocked == 2);
        fixture.Advance(14999);
        fixture.endpoint.peers.Tick(fixture.now);
        CHECK_FALSE(fixture.endpoint.peers.Closure(fixture.mapA));
        fixture.Advance(1);
        fixture.endpoint.peers.Tick(fixture.now);
        REQUIRE(fixture.endpoint.peers.Closure(fixture.mapA));
        CHECK(fixture.endpoint.peers.Closure(fixture.mapA)->reason == ipc::IpcFaultReason::PeerUnavailable);
        fixture.SettleSessionEnd();
        const auto party = registry.GetPartySnapshot(4200);
        REQUIRE(party);
        CHECK(party->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    }
    SECTION("invalid echoes and inconsistent duplicate local generations cannot complete")
    {
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        const auto reply = RecruitmentWorldFixture::ReplyBody(acquire.front(), ipc::kRecruitmentStatusHeld);
        auto       wrong = reply;
        ++wrong.listingKey;
        fixture.RawReply(acquire.front(), wrong);
        wrong       = reply;
        wrong.stage = ipc::kRecruitmentStatusFinalJoin;
        fixture.RawReply(acquire.front(), wrong);
        wrong = reply;
        ++wrong.applicant.attachmentGeneration;
        fixture.RawReply(acquire.front(), wrong);
        auto wrongPeer           = acquire.front();
        wrongPeer.peer           = acquire.back().peer;
        wrongPeer.envelope.scope = acquire.back().envelope.scope;
        fixture.RawReply(wrongPeer, reply);
        auto wrongScope = acquire.front();
        wrongScope.envelope.scope.peerIncarnation.front() ^= 0x80;
        const auto wrongScopeBytes = ipc::EncodeEnvelope(wrongScope.envelope.scope, reply);
        REQUIRE(wrongScopeBytes);
        CHECK_FALSE(fixture.endpoint.Receive({ wrongScope.peer, *wrongScopeBytes }));
        fixture.endpoint.PumpIncomingRetained(fixture.context, fixture.now);
        CHECK(fixture.TakeWorld().empty());
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        auto inconsistent = RecruitmentWorldFixture::ReplyBody(acquire.back(), ipc::kRecruitmentStatusHeld);
        ++inconsistent.applicantLocalGeneration;
        fixture.RawReply(acquire.back(), inconsistent);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        fixture.RawReply(acquire.front(), reply);
        CHECK(fixture.AcceptanceAnswer(true));
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
    }
    SECTION("poster and applicant denials have distinct listing ownership")
    {
        bool poster = false;
        SECTION("poster restriction removes the captured listing")
        {
            poster = true;
        }
        SECTION("applicant restriction preserves the healthy poster")
        {
        }
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        const auto selected = std::find_if(acquire.begin(), acquire.end(), [&](const auto& sent)
                                           {
                                               return std::get<ipc::RecruitmentStatusCommand>(sent.envelope.message).targetRoles == (poster ? ipc::kRecruitmentStatusPoster : ipc::kRecruitmentStatusApplicant);
                                           });
        REQUIRE(selected != acquire.end());
        fixture.Reply(*selected, ipc::kRecruitmentStatusRestricted, poster ? ipc::kRecruitmentStatusPoster : ipc::kRecruitmentStatusApplicant);
        CHECK(fixture.AcceptanceAnswer(false));
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        fixture.Query(4300, 0x01C7, std::vector<std::uint8_t>(56, 0));
        const auto& packets = fixture.pending.at("4300").backendClientSends;
        const auto  search  = std::find_if(packets.begin(), packets.end(), [](const auto& packet)
                                           {
                                             return packet.GameOpcode() == 0x01C7;
                                           });
        REQUIRE(search != packets.end());
        protocol::ByteReader count(std::span<const std::uint8_t>(search->payload).subspan(0x960));
        CHECK(count.ReadUInt32() == (poster ? 0U : 1U));
        const bool text = std::any_of(packets.begin(), packets.end(), [](const auto& packet)
                                      {
                                          if (packet.GameOpcode() != static_cast<std::uint16_t>(protocol::MapServerOpcode::GameMessageWithoutActor1))
                                          {
                                              return false;
                                          }
                                          protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(protocol::map::kGameMessageWithoutActorTextIdOffset));
                                          return reader.ReadUInt16() == 30548;
                                      });
        CHECK(text == !poster);
    }
    SECTION("release cleanup cannot retry or roll back an accepted join")
    {
        fixture.CompleteAcceptance();
        fixture.Join();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        for (const auto& sent : acquire)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusHeld);
        }
        CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
        const auto published = fixture.TakeWorld();
        for (const auto& peer : { fixture.mapA, fixture.mapB })
        {
            const auto sync    = std::find_if(published.begin(), published.end(), [&](const auto& sent)
                                              {
                                               return sent.peer == peer && std::holds_alternative<ipc::PartySync>(sent.envelope.message);
                                              });
            const auto release = std::find_if(published.begin(), published.end(), [&](const auto& sent)
                                              {
                                                  return sent.peer == peer && std::holds_alternative<ipc::RecruitmentStatusCommand>(sent.envelope.message);
                                              });
            REQUIRE(sync != published.end());
            REQUIRE(release != published.end());
            CHECK(sync < release);
        }
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        fixture.Advance(15000);
        fixture.SettleSessionEnd();
        const auto party = registry.GetPartySnapshot(4200);
        REQUIRE(party);
        CHECK(party->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    }
    SECTION("fenced peer loss cancels and releases the surviving target")
    {
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        fixture.endpoint.peers.Close(fixture.mapA, acquire.front().envelope.scope.peerIncarnation, ipc::IpcFaultReason::PeerUnavailable);
        fixture.SettleSessionEnd();
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 1);
        CHECK(release.front().peer == fixture.mapB);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
    }
    SECTION("owner loss and an in-flight route transition cancel acquired work")
    {
        fixture.Accept();
        const auto acquire = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acquire.size() == 2);
        fixture.Reply(acquire.front(), ipc::kRecruitmentStatusHeld);
        SECTION("the poster disconnects")
        {
            const auto endPlan = registry.ApplyClientDisconnect(4200);
            REQUIRE(endPlan.Succeeded());
            REQUIRE(endPlan.backendSend);
            const std::vector<world::BackendSend> sends{ *endPlan.backendSend };
            static_cast<void>(fixture.endpoint.server.DispatchScopedBackendSends(fixture.context, sends));
            fixture.Advance(0);
        }
        SECTION("the applicant disconnects")
        {
            const auto endPlan = registry.ApplyClientDisconnect(4300);
            REQUIRE(endPlan.Succeeded());
            REQUIRE(endPlan.backendSend);
            const std::vector<world::BackendSend> sends{ *endPlan.backendSend };
            static_cast<void>(fixture.endpoint.server.DispatchScopedBackendSends(fixture.context, sends));
            fixture.Advance(0);
        }
        SECTION("a previously sent zone request changes the pending route")
        {
            const auto generation = registry.CaptureIpcScope(4200).worldRegistrationGeneration;
            fixture.SendActor(4200, ipc::WorldRequestZoneChange{ 4200, { 184, 1, 0, 0, 0, 0 }, 0, {}, { 1, 101 }, generation });
            REQUIRE(registry.GetZoneSession(4200)->pendingRoute);
        }
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        fixture.Reply(acquire.back(), ipc::kRecruitmentStatusHeld);
        CHECK_FALSE(fixture.AcceptanceAnswer(true));
        CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
    }
}

TEST_CASE("recruitment queues serialize maps without starving gameplay", "[world][ipc][recruitment][ipc-server]")
{
    using namespace bahamut;
    SECTION("captured inputs retain the shared count and byte reservations")
    {
        common::IpcPolicy policy;
        policy.queueMessagesPerPeer = 3;
        policy.queueMessagesTotal   = 6;
        RecruitmentWorldFixture bounded(policy);
        const auto              packet = protocol::MakeGameMessageSubPacket(0x01C6, 4300, bounded.listingKeys.at(4200));
        REQUIRE(packet);
        const auto stream = protocol::SerializeSubPacket(*packet);
        REQUIRE(stream);
        const auto bytes = bounded.endpoint.Encode(bounded.context, bounded.mapB, ipc::ClientPacketRelay{ 4300, *stream, false });
        bounded.Accept();
        REQUIRE(bounded.Controls(ipc::kRecruitmentStatusAcquire).size() == 2);
        bounded.Accept();
        bounded.Accept();
        CHECK(bounded.endpoint.transport.Usage(bounded.mapB, true).messages == 3);
        CHECK(bounded.endpoint.transport.Usage(bounded.mapB, true).bytes == 3 * (bytes.size() + sizeof(std::uint64_t)));
        CHECK_FALSE(bounded.endpoint.Receive({ bounded.mapB, bytes }));
        bounded.SettleSessionEnd();
        const auto release = bounded.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 1);
        CHECK(release.front().peer == bounded.mapA);
        bounded.Reply(release.front(), ipc::kRecruitmentStatusReleased);
        bounded.Advance(0);
        CHECK(bounded.endpoint.transport.Usage(bounded.mapB, true).messages == 0);
        CHECK(bounded.endpoint.transport.Usage(bounded.mapB, true).bytes == 0);
        CHECK(bounded.endpoint.transport.Usage(bounded.mapA, true).messages == 0);
        bounded.Advance(0);
        CHECK(bounded.endpoint.transport.Usage(bounded.mapB, true).messages == 0);
        return;
    }
    RecruitmentWorldFixture fixture;
    fixture.Add(4400, 193, "Applicant Local");
    fixture.Add(4500, 184, "Recruiter Remote");
    fixture.Add(4600, 184, "Applicant Remote");
    fixture.Post(4500);
    fixture.Accept(4400);
    const auto local = fixture.Controls(ipc::kRecruitmentStatusAcquire);
    REQUIRE(local.size() == 1);
    CHECK(local.front().peer == fixture.mapA);
    CHECK(std::get<ipc::RecruitmentStatusCommand>(local.front().envelope.message).targetRoles == 3);

    SECTION("a waiting cross-Map decision reserves neither association")
    {
        fixture.Accept();
        CHECK(fixture.TakeWorld().empty());
        fixture.Accept(4600, 4500);
        const auto remote = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(remote.size() == 1);
        CHECK(remote.front().peer == fixture.mapB);
        fixture.Reply(local.front(), ipc::kRecruitmentStatusHeld);
        const auto localRelease = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(localRelease.size() == 1);
        fixture.Reply(localRelease.front(), ipc::kRecruitmentStatusReleased);
        CHECK(fixture.TakeWorld().empty());
        fixture.Reply(remote.front(), ipc::kRecruitmentStatusHeld);
        const auto remoteRelease = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(remoteRelease.size() == 1);
        CHECK(fixture.TakeWorld().empty());
        fixture.Reply(remoteRelease.front(), ipc::kRecruitmentStatusReleased);
        const auto crossMap = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(crossMap.size() == 2);
        CHECK(std::get<ipc::RecruitmentStatusCommand>(crossMap.front().envelope.message).operationId > std::get<ipc::RecruitmentStatusCommand>(remote.front().envelope.message).operationId);
    }
    SECTION("one applicant's later requests wait through release completion")
    {
        fixture.Accept();
        fixture.Join();
        fixture.Join();
        CHECK(fixture.TakeWorld().empty());
        fixture.Reply(local.front(), ipc::kRecruitmentStatusHeld);
        const auto localRelease = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(localRelease.size() == 1);
        fixture.Reply(localRelease.front(), ipc::kRecruitmentStatusReleased);
        const auto acceptance = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(acceptance.size() == 2);
        for (const auto& sent : acceptance)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusHeld);
        }
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 2);
        CHECK(fixture.AcceptanceAnswer(true));
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
        fixture.Reply(release.front(), ipc::kRecruitmentStatusReleased);
        CHECK(fixture.TakeWorld().empty());
        fixture.Reply(release.back(), ipc::kRecruitmentStatusReleased);
        const auto join = fixture.Controls(ipc::kRecruitmentStatusAcquire);
        REQUIRE(join.size() == 2);
        CHECK(std::get<ipc::RecruitmentStatusCommand>(join.front().envelope.message).stage == ipc::kRecruitmentStatusFinalJoin);
        for (const auto& sent : join)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusHeld);
        }
        const auto joinedRelease = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(joinedRelease.size() == 2);
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
        for (const auto& sent : joinedRelease)
        {
            fixture.Reply(sent, ipc::kRecruitmentStatusReleased);
        }
        CHECK(fixture.Controls(ipc::kRecruitmentStatusAcquire).empty());
        CHECK(fixture.registry.GetPartySnapshot(4200)->memberActorIds.size() == 2);
    }
    SECTION("authority controls leave normal reply debt unchanged")
    {
        world::DeferredBackendClientResponse response;
        response.sessionId           = 4400;
        response.scope               = fixture.registry.CaptureIpcScope(4400);
        response.pendingBurstReplies = 1;
        fixture.pending["4400"]      = response;
        fixture.Reply(local.front(), ipc::kRecruitmentStatusHeld);
        CHECK(fixture.pending.at("4400").pendingBurstReplies == 1);
        const auto release = fixture.Controls(ipc::kRecruitmentStatusRelease);
        REQUIRE(release.size() == 1);
        fixture.Reply(release.front(), ipc::kRecruitmentStatusReleased);
        CHECK(fixture.pending.at("4400").pendingBurstReplies == 1);
        CHECK(fixture.TakeWorld().empty());
    }
}
