#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "client_session.h"
#include "common/db/keyed_fake_database.h"
#include "db/database.h"
#include "group/retainer_group_manager.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/sub_packet_read.h"
#include "harness/world_linkshell_harness.h"
#include "hash/murmur2.h"
#include "ipc_server.h"
#include "listener_handlers.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x00c9_party_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "settings.h"
#include "zone/zone_record.h"

namespace
{

bahamut::ipc::SessionEndConfirm ConfirmWithRequest(
    const bahamut::world::WorldClientSessionRegistry& registry, bahamut::ipc::SessionEndConfirm confirm)
{
    const auto* session = registry.GetZoneSession(confirm.sessionId);
    if (!session)
    {
        session = registry.GetRetiringMapOwner(confirm.sessionId);
    }
    if (session)
    {
        confirm.requestId = session->pendingZoneRequest ? session->pendingZoneRequest->requestId : session->arrivingZoneRequest ? session->arrivingZoneRequest->requestId
                                                                                                                                : session->currentZoneRequestId;
    }
    return confirm;
}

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

const std::vector<std::string> kRetainerColumns = {
    "id", "name", "actor_class_id", "cd_id_offset", "place_name", "conditions", "level"
};

bahamut::db::testing::Row MakeRetainerRow(
    std::uint32_t id,
    std::string   name,
    std::uint32_t actorClassId,
    std::uint32_t cdIDOffset,
    std::uint32_t placeName,
    std::uint32_t conditions,
    std::uint32_t level)
{
    return bahamut::db::testing::Row{
        static_cast<std::int64_t>(id),
        std::move(name),
        static_cast<std::int64_t>(actorClassId),
        static_cast<std::int64_t>(cdIDOffset),
        static_cast<std::int64_t>(placeName),
        static_cast<std::int64_t>(conditions),
        static_cast<std::int64_t>(level)
    };
}

std::size_t RetainerGroupQueryCount(
    const bahamut::tests::harness::FakeLinkshellDatabase& database,
    std::uint32_t                                         characterId)
{
    return static_cast<std::size_t>(std::count_if(
        database.calls.begin(),
        database.calls.end(),
        [characterId](const bahamut::tests::harness::FakeLinkshellDatabase::RecordedCall& call)
        {
            return call.query == bahamut::world::kLoadWorldRetainersSql &&
                   !call.params.empty() &&
                   std::get<std::uint32_t>(call.params[0]) == characterId;
        }));
}

constexpr std::uint16_t kModifyLinkshellNameArg   = 0;
constexpr std::uint16_t kModifyLinkshellCrestArg  = 1;
constexpr std::uint16_t kModifyLinkshellMasterArg = 2;

template <typename MessageT>
const MessageT* AsMessage(const bahamut::world::BackendSend& send)
{
    return std::get_if<MessageT>(&send.message);
}

std::optional<std::int32_t> ParseLinkshellResult(const bahamut::world::BackendSend& send)
{
    const bahamut::ipc::LinkshellResult* result = AsMessage<bahamut::ipc::LinkshellResult>(send);
    if (result == nullptr)
    {
        return std::nullopt;
    }

    return result->result;
}

std::optional<bahamut::protocol::SubPacket> ParseRelayedPacket(const bahamut::world::BackendSend& send)
{
    const bahamut::ipc::ClientPacketRelay* relay = AsMessage<bahamut::ipc::ClientPacketRelay>(send);
    if (relay == nullptr)
    {
        return std::nullopt;
    }

    bahamut::protocol::SubPacketStreamParseResult parsed = bahamut::protocol::ParseSubPacketStream(relay->stream);
    if (!parsed.Succeeded() || parsed.packets.size() != 1)
    {
        return std::nullopt;
    }

    return parsed.packets[0];
}

std::optional<std::uint16_t> ReadUInt16At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || packet.payload.size() - offset < sizeof(std::uint16_t))
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt16();
}

std::optional<std::uint64_t> ReadUInt64At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || packet.payload.size() - offset < sizeof(std::uint64_t))
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt64();
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (packet.payload.size() < offset + value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

bool LoginReplayMessageMatches(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::size_t                                               index,
    std::uint32_t                                             targetSessionId,
    std::string_view                                          message)
{
    if (index >= sends.size())
    {
        return false;
    }

    const bahamut::world::WorldClientPacketSend& send = sends[index];
    return send.targetSessionId == targetSessionId && HasOpcode(send.packet, bahamut::protocol::MapServerOpcode::SendMessage) && ReadUInt32At(send.packet, bahamut::protocol::map::kSendMessageTypeOffset) == bahamut::protocol::map::kMessageTypeGeneralInfo && PayloadMatchesString(send.packet, bahamut::protocol::map::kSendMessageTextOffset, message);
}

bool ContainsGameMessageTextId(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    std::uint16_t                                             textId)
{
    return std::find_if(
               sends.begin(),
               sends.end(),
               [targetSessionId, textId](const bahamut::world::WorldClientPacketSend& send)
               {
                   std::optional<std::uint16_t> opcode = send.packet.GameOpcode();
                   if (send.targetSessionId != targetSessionId || !opcode.has_value())
                   {
                       return false;
                   }

                   if (*opcode < static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithActor1) || *opcode > static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor5))
                   {
                       return false;
                   }

                   std::optional<std::uint16_t> packetTextId =
                       ReadUInt16At(
                           send.packet,
                           *opcode >= static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1)
                               ? bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset
                               : bahamut::protocol::map::kGameMessageWithActorTextIdOffset);
                   return packetTextId == textId;
               }) != sends.end();
}

std::size_t CountOpcode(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    bahamut::protocol::MapServerOpcode                        opcode)
{
    return static_cast<std::size_t>(std::count_if(
        sends.begin(),
        sends.end(),
        [opcode](const bahamut::world::WorldClientPacketSend& send)
        {
            return HasOpcode(send.packet, opcode);
        }));
}

std::size_t CountTargetOpcode(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    bahamut::protocol::MapServerOpcode                        opcode)
{
    return static_cast<std::size_t>(std::count_if(
        sends.begin(),
        sends.end(),
        [targetSessionId, opcode](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == targetSessionId && HasOpcode(send.packet, opcode);
        }));
}

const bahamut::world::WorldClientPacketSend* FindClientSend(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    bahamut::protocol::MapServerOpcode                        opcode,
    std::size_t                                               occurrence = 0)
{
    for (const bahamut::world::WorldClientPacketSend& send : sends)
    {
        if (send.targetSessionId != targetSessionId || !HasOpcode(send.packet, opcode))
        {
            continue;
        }

        if (occurrence == 0)
        {
            return &send;
        }

        --occurrence;
    }

    return nullptr;
}

bool HasStandardSessionFrameClientSends(const bahamut::world::WorldClientSessionPlan& plan)
{
    return plan.clientSends.size() == 2 && plan.clientSends[0] == bahamut::world::WorldClientSendIntent::SessionReady && plan.clientSends[1] == bahamut::world::WorldClientSendIntent::WorldHandshake;
}

TEST_CASE("World client session zone frame starts a backend session", "[world][world-client-session]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "zone session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable);

    BAHAMUT_REQUIRE((plan.Succeeded() && plan.backendSend.has_value()), "zone session-ID frame should start backend session");

    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);
    const bahamut::ipc::SessionBegin*   begin   = AsMessage<bahamut::ipc::SessionBegin>(*plan.backendSend);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldClientSessionAction::SessionStarted, "zone session-ID frame should report session started");
    BAHAMUT_REQUIRE(plan.channel == bahamut::world::WorldClientChannel::Zone, "zone session-ID frame should preserve channel");
    BAHAMUT_REQUIRE(plan.sessionId == 4200, "zone session-ID frame should parse session id");
    BAHAMUT_REQUIRE(HasStandardSessionFrameClientSends(plan), "zone session-ID frame should queue standard client send intents");
    BAHAMUT_REQUIRE(registry.Count(bahamut::world::WorldClientChannel::Zone) == 1, "zone session-ID frame should add one zone session");
    BAHAMUT_REQUIRE(registry.Count(bahamut::world::WorldClientChannel::Chat) == 0, "zone session-ID frame should not add chat session");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == 193), "zone session should store current zone");
    BAHAMUT_REQUIRE((session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "zone session should store current route");
    BAHAMUT_REQUIRE((plan.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "zone backend begin should target owning endpoint");
    BAHAMUT_REQUIRE((begin != nullptr && begin->isLogin), "zone backend begin should carry login flag");
}

TEST_CASE("World client session chat frame does not start a backend session", "[world][world-client-session]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "chat session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Chat,
        0,
        routeTable);

    BAHAMUT_REQUIRE(plan.Succeeded(), "chat session-ID frame should succeed");
    BAHAMUT_REQUIRE(plan.channel == bahamut::world::WorldClientChannel::Chat, "chat session-ID frame should preserve channel");
    BAHAMUT_REQUIRE(HasStandardSessionFrameClientSends(plan), "chat session-ID frame should queue standard client send intents");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Chat, 4200), "chat session-ID frame should add chat session");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "chat session-ID frame should not add zone session");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "chat session-ID frame should not start backend session");
}

TEST_CASE("World client session repeated zone frame waits for the save", "[world][world-client-session]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "repeated session-ID frame should build");

    bahamut::world::WorldClientSessionPlan first = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable);
    BAHAMUT_REQUIRE(first.Succeeded(), "initial repeated zone session-ID frame should succeed");

    bahamut::world::WorldClientSessionPlan second = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        184,
        routeTable);
    BAHAMUT_REQUIRE((second.action == bahamut::world::WorldClientSessionAction::WaitingForSave && second.backendSend.has_value()), "replacement session-ID frame should wait for the retiring map");
    const auto end = std::get<bahamut::ipc::SessionEnd>(second.backendSend->message);
    static_cast<void>(registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, { 4200, 0, 0, end.worldRegistrationGeneration }), routeTable));
    second = registry.ResumeWaitingAdmission(
        { second.channel, second.sessionId, second.admissionCredential, second.connectionGeneration }, routeTable);
    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);

    BAHAMUT_REQUIRE(second.Succeeded(), "repeated zone session-ID frame should succeed");
    BAHAMUT_REQUIRE(registry.Count(bahamut::world::WorldClientChannel::Zone) == 1, "repeated zone session-ID frame should not duplicate session");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == 184), "repeated zone session-ID frame should replace current zone");
    BAHAMUT_REQUIRE((session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "repeated zone session-ID frame should replace route");
}

TEST_CASE("World client session missing route fails without a session", "[world][world-client-session]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "missing route session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        999,
        routeTable);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "missing route zone session-ID frame should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldClientSessionError::MissingRoute, "missing route should report missing route");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "missing route should not add zone session");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "missing route should not produce backend send");
    BAHAMUT_REQUIRE(plan.clientSends.empty(), "missing route should not produce client send intents");
}

TEST_CASE("World client session rejects an invalid session frame", "[world][world-client-session]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> notSessionFrame =
        bahamut::protocol::MakeDirectSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldPing),
            0);

    BAHAMUT_REQUIRE(notSessionFrame.has_value(), "invalid session-ID frame fixture should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *notSessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "non-session-ID packet should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldClientSessionError::InvalidPacket, "non-session-ID should report invalid packet");
}

TEST_CASE("World client session rejects an unsupported connection type", "[world][world-client-session]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "unsupported connection session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Unknown,
        193,
        routeTable);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "unsupported connection should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldClientSessionError::UnsupportedConnectionType, "unsupported connection should report error");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "unsupported connection should not add session");
}

void StartZoneSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId,
    std::uint32_t                               zoneId)
{
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routeTable);
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(sessionId);
    BAHAMUT_REQUIRE(sessionFrame.has_value(), "backend setup session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        zoneId,
        routeTable);

    BAHAMUT_REQUIRE(plan.Succeeded(), "backend setup zone session-ID frame should succeed");
}

TEST_CASE("World refuses only logins routed to an unestablished Map", "[world][world-client-session]")
{
    using namespace bahamut::world;
    const auto                 routes = MakeRouteTable();
    WorldClientSessionRegistry registry(WorldAdmissionConfig{ false, false, 0, false, true });
    bahamut::ipc::PeerNonce    nonce{};
    nonce[0] = 3;
    registry.BindIpcAssociation({ "127.0.0.2", 1989 }, nonce);

    const auto login = [&](std::uint32_t sessionId, std::uint32_t zoneId)
    {
        const auto sessionFrame = MakeSessionIdSubPacket(sessionId);
        REQUIRE(sessionFrame);
        return registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, zoneId, routes);
    };
    const auto refused = login(4200, 193);
    CHECK(refused.error == WorldClientSessionError::MapUnavailable);
    CHECK_FALSE(registry.Contains(WorldClientChannel::Zone, 4200));
    CHECK(login(4300, 184).Succeeded());

    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce);
    CHECK(login(4200, 193).Succeeded());
}

TEST_CASE("World failed Begin ends only its candidate", "[world][world-client-session]")
{
    using namespace bahamut::world;
    const auto                 routes = MakeRouteTable();
    WorldClientSessionRegistry registry;
    bahamut::ipc::PeerNonce    nonce{};
    nonce[0] = 3;
    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce);
    registry.BindIpcAssociation({ "127.0.0.2", 1989 }, nonce);
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 193);
    const auto oldScope = registry.CaptureIpcScope(4200);
    REQUIRE(registry.ApplyScopedSessionBeginConfirm(oldScope, { 4200, 0 }).Succeeded());
    REQUIRE(registry.GetZoneSession(4200)->attachmentConfirmed);

    auto request = IdentifiedZoneRequest(registry, { 4200, { 184 }, 11 });
    auto end     = registry.ApplyBackendWorldRequestZoneChange(request, routes);
    REQUIRE(end.backendSend);
    const auto begin = registry.ApplyBackendSessionEndConfirm(ConfirmPlannedSessionEnd(end), routes);
    REQUIRE(begin.backendSend);
    const auto candidate = begin.backendSend->scope;
    REQUIRE(candidate.attachmentGeneration == 2);
    const auto retry = registry.ApplyBackendWorldRequestZoneChange(request, routes);
    REQUIRE(retry.backendSends.size() == 1);
    CHECK(retry.backendSends.front().scope == candidate);
    CHECK(registry.GetZoneSession(4200)->nextAttachmentGeneration == 3);
    CHECK_FALSE(registry.GetZoneSession(4200)->attachmentConfirmed);

    CHECK_FALSE(registry.ApplyScopedSessionBeginConfirm(oldScope, { 4200, 1 }).Succeeded());
    CHECK_FALSE(registry.ApplyScopedSessionBeginConfirm(oldScope, { 4200, 0 }).Succeeded());
    REQUIRE(registry.GetZoneSession(4200));
    CHECK(registry.GetZoneSession(4200)->attachmentScope == candidate);
    CHECK_FALSE(registry.GetZoneSession(4200)->attachmentConfirmed);
    const auto failed = registry.ApplyScopedSessionBeginConfirm(candidate, { 4200, 1, {}, request.requestId });
    REQUIRE(failed.Succeeded());
    CHECK(registry.GetZoneSession(4200) == nullptr);
    REQUIRE(registry.GetRetiringMapOwner(4200));
    CHECK(registry.GetRetiringMapOwner(4200)->attachmentScope == candidate);
    REQUIRE(failed.backendSend);
    CHECK(failed.backendSend->scope == candidate);
    REQUIRE(registry.GetZoneSession(4300));
    const auto other = registry.CaptureIpcScope(4300);
    CHECK(registry.ApplyScopedSessionBeginConfirm(other, { 4300, 0 }).Succeeded());
    CHECK(registry.GetZoneSession(4300)->attachmentConfirmed);
    CHECK_FALSE(registry.ApplyScopedSessionBeginConfirm(candidate, { 4200, 0, {}, request.requestId }).Succeeded());
    CHECK(registry.GetZoneSession(4300)->attachmentConfirmed);
}

TEST_CASE("World client session backend same-endpoint zone change updates the session", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::ipc::ZoneTransferDestination destination{
        166,
        1,
        10.0F,
        20.0F,
        30.0F,
        1.0F
    };
    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, destination }), routeTable);
    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);

    BAHAMUT_REQUIRE(plan.Succeeded(), "same-endpoint backend zone request should succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SameEndpointZoneChange, "same-endpoint backend request should stay local");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "same-endpoint backend request should not send backend packet");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == 166), "same-endpoint backend request should update zone id");
    BAHAMUT_REQUIRE((session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "same-endpoint backend request should keep route");
}

TEST_CASE("World client session backend cross-endpoint zone change sends SessionEnd", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::ipc::ZoneTransferDestination destination{
        184,
        2,
        1.0F,
        2.0F,
        3.0F,
        4.0F
    };
    bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, destination }), routeTable);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.backendSend.has_value()), "cross-endpoint backend request should send session end");

    const bahamut::world::WorldSession* session    = registry.GetZoneSession(4200);
    const bahamut::ipc::SessionEnd*     sessionEnd = AsMessage<bahamut::ipc::SessionEnd>(*plan.backendSend);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd, "cross-endpoint backend request should send session end");
    BAHAMUT_REQUIRE((plan.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "session end should target old endpoint");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == 184), "cross-endpoint backend request should update destination zone");
    BAHAMUT_REQUIRE((session->pendingRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "cross-endpoint backend request should store pending route");
    BAHAMUT_REQUIRE((sessionEnd != nullptr && sessionEnd->destination.destinationZoneId == 184), "session end should carry destination zone");
}

TEST_CASE("World client session backend SessionEndConfirm starts the destination session", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::ipc::ZoneTransferDestination   destination{ 184, 1, 0.0F, 0.0F, 0.0F, 0.0F };
    bahamut::world::WorldBackendSessionPlan requestPlan =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, destination }), routeTable);
    BAHAMUT_REQUIRE(requestPlan.Succeeded(), "confirm setup zone request should succeed");

    const auto                              confirm = ConfirmPlannedSessionEnd(requestPlan);
    bahamut::world::WorldBackendSessionPlan plan    = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, confirm), routeTable);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.backendSend.has_value()), "session end confirm should send destination begin");

    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);
    const bahamut::ipc::SessionBegin*   begin   = AsMessage<bahamut::ipc::SessionBegin>(*plan.backendSend);

    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin, "session end confirm should send session begin");
    BAHAMUT_REQUIRE((plan.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "destination begin should target new endpoint");
    BAHAMUT_REQUIRE((session != nullptr && session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "session end confirm should update current route");
    BAHAMUT_REQUIRE(!session->pendingRoute.has_value(), "session end confirm should clear pending route");
    BAHAMUT_REQUIRE((begin != nullptr && !begin->isLogin), "destination begin should not carry login flag");
}

TEST_CASE("World client session backend SessionBeginConfirm is handled", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::ipc::SessionBeginConfirm       confirm{ 4200, 0 };
    bahamut::world::WorldBackendSessionPlan plan    = registry.ApplyBackendSessionBeginConfirm(confirm);
    const bahamut::world::WorldSession*     session = registry.GetZoneSession(4200);

    BAHAMUT_REQUIRE(plan.Succeeded(), "session begin confirm should succeed");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::SessionBeginConfirmed, "session begin confirm should report confirmed");
    BAHAMUT_REQUIRE(plan.sessionId == 4200, "session begin confirm should preserve session id");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == 193), "session begin confirm should leave session state intact");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "session begin confirm should not send backend packet");
}

TEST_CASE("World client session backend logout confirm removes zone and chat sessions", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> chatSessionFrame = MakeSessionIdSubPacket(4200);
    BAHAMUT_REQUIRE(chatSessionFrame.has_value(), "logout chat session-ID frame should build");

    bahamut::world::WorldClientSessionPlan chatPlan = registry.ApplySessionId(
        *chatSessionFrame,
        bahamut::protocol::ConnectionType::Chat,
        0,
        routeTable);
    BAHAMUT_REQUIRE(chatPlan.Succeeded(), "logout chat session-ID frame should succeed");

    const auto plan    = registry.ApplyClientDisconnect(4200);
    const auto confirm = ConfirmPlannedSessionEnd(plan);
    const auto late    = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, confirm), routeTable);

    BAHAMUT_REQUIRE((plan.Succeeded() && plan.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd), "final disconnect should plan one logout End");
    BAHAMUT_REQUIRE((plan.backendSend->target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } && confirm.destinationZone == 0 && confirm.worldRegistrationGeneration != 0), "logout End should capture the departing route and identity");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "final disconnect should remove zone session");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Chat, 4200), "final disconnect should remove chat session");
    BAHAMUT_REQUIRE((late.action == bahamut::world::WorldBackendSessionAction::None && !late.backendSend.has_value() && late.backendSends.empty() && late.clientPacketSends.empty()), "late logout confirm should publish no second teardown");
}

TEST_CASE("World retains failed airship arrival context through disconnect and retry", "[world][session][airship][world-client-session]")
{
    constexpr std::uint32_t                    characterId = 4831;
    const auto                                 routes      = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, characterId, 193);
    const auto                                 generation = registry.GetZoneSession(characterId)->registrationGeneration;
    const bahamut::ZoneEndpoint                destinationMap{ "127.0.0.2", 1989 };
    const bahamut::ipc::AirshipTransferContext transfer{ characterId, 0x11, 0x22, 7, 0x33, 0x44 };

    INFO("The active handoff reaches the destination with the prepared context");
    const auto handoff = registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { characterId, { 184, 1, 1.0F, 2.0F, 3.0F, 4.0F }, 91, transfer }), routes);
    REQUIRE(handoff.Succeeded());
    REQUIRE(handoff.backendSend.has_value());
    const auto arrival = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, { characterId, 0, 184, generation, transfer }), routes);
    REQUIRE(arrival.Succeeded());
    REQUIRE(arrival.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin);
    REQUIRE(arrival.backendSend.has_value());
    REQUIRE(arrival.backendSend->target == destinationMap);
    const auto* begin = AsMessage<bahamut::ipc::SessionBegin>(*arrival.backendSend);
    REQUIRE(begin != nullptr);
    REQUIRE(begin->airshipTransfer == transfer);

    INFO("An exact failure BeginConfirm retains the arriving context for teardown");
    const auto failedArrival = registry.ApplyBackendSessionBeginConfirm({ characterId, 1, transfer, begin->requestId });
    REQUIRE(failedArrival.Succeeded());
    REQUIRE(failedArrival.action == bahamut::world::WorldBackendSessionAction::None);
    REQUIRE_FALSE(failedArrival.backendSend.has_value());
    REQUIRE(failedArrival.backendSends.empty());
    REQUIRE(registry.GetZoneSession(characterId) != nullptr);
    REQUIRE(registry.GetZoneSession(characterId)->arrivingAirshipTransfer == transfer);

    INFO("Disconnect copies the failed arrival owner before removing the active session");
    const auto disconnect = registry.ApplyClientDisconnect(characterId);
    REQUIRE(disconnect.Succeeded());
    REQUIRE(disconnect.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd);
    REQUIRE(registry.GetZoneSession(characterId) == nullptr);
    const auto* owner = registry.GetRetiringMapOwner(characterId);
    REQUIRE(owner != nullptr);
    REQUIRE(owner->currentRoute == destinationMap);
    REQUIRE(owner->registrationGeneration == generation);
    REQUIRE_FALSE(owner->pendingRoute.has_value());
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(owner->pendingAirshipTransfer));
    REQUIRE(owner->arrivingAirshipTransfer == transfer);

    INFO("The initial logout End independently carries the failed arrival context");
    REQUIRE(disconnect.backendSend.has_value());
    REQUIRE(disconnect.backendSend->target == destinationMap);
    const auto* initialEnd = AsMessage<bahamut::ipc::SessionEnd>(*disconnect.backendSend);
    REQUIRE(initialEnd != nullptr);
    REQUIRE(initialEnd->sessionId == characterId);
    REQUIRE(initialEnd->worldRegistrationGeneration == generation);
    REQUIRE(initialEnd->destination.destinationZoneId == 0);
    REQUIRE(initialEnd->airshipTransfer == transfer);

    INFO("The timed retry independently carries the same retained context");
    const auto retryAt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    const auto retries = registry.RetryRetiringMapOwners(destinationMap, retryAt);
    REQUIRE(retries.size() == 1);
    REQUIRE(retries[0].target == destinationMap);
    const auto* retryEnd = AsMessage<bahamut::ipc::SessionEnd>(retries[0]);
    REQUIRE(retryEnd != nullptr);
    REQUIRE(retryEnd->sessionId == characterId);
    REQUIRE(retryEnd->worldRegistrationGeneration == generation);
    REQUIRE(retryEnd->destination.destinationZoneId == 0);
    REQUIRE(retryEnd->airshipTransfer == transfer);
    REQUIRE(registry.RetryRetiringMapOwners(destinationMap, retryAt).empty());

    auto wrong = transfer;
    ++wrong.pendingVersion;
    for (const auto& confirm : {
             bahamut::ipc::SessionEndConfirm{ characterId, 0, 0, generation, {} },
             bahamut::ipc::SessionEndConfirm{ characterId, 0, 0, generation, wrong },
             bahamut::ipc::SessionEndConfirm{ characterId, 1, 0, generation, transfer },
             bahamut::ipc::SessionEndConfirm{ characterId, 0, 0, generation + 1, transfer },
             bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, generation, transfer } })
    {
        INFO("Session end requires exact context, zero error, registration and logout destination");
        INFO("error=" << confirm.errorCode << " generation=" << confirm.worldRegistrationGeneration
                      << " destination=" << confirm.destinationZone << " version=" << confirm.airshipTransfer.pendingVersion);
        const auto rejected = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, confirm), routes);
        REQUIRE(rejected.Succeeded());
        REQUIRE(rejected.action == bahamut::world::WorldBackendSessionAction::None);
        REQUIRE_FALSE(rejected.backendSend.has_value());
        REQUIRE(rejected.backendSends.empty());
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);
        REQUIRE(registry.GetRetiringMapOwner(characterId)->arrivingAirshipTransfer == transfer);
    }

    INFO("An exact zero-error EndConfirm ends the failed arrival without a Begin");
    const auto endPlan = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, { characterId, 0, 0, generation, transfer }), routes);
    REQUIRE(endPlan.Succeeded());
    REQUIRE(endPlan.action == bahamut::world::WorldBackendSessionAction::None);
    REQUIRE_FALSE(endPlan.backendSend.has_value());
    REQUIRE(endPlan.backendSends.size() == 1);
    REQUIRE(registry.GetRetiringMapOwner(characterId) == nullptr);
    REQUIRE(registry.GetZoneSession(characterId) == nullptr);
    REQUIRE(registry.RetryRetiringMapOwners(destinationMap, retryAt + std::chrono::seconds(1)).empty());
}

TEST_CASE("World retries a disconnected pending airship source without beginning arrival", "[world][session][airship][world-client-session]")
{
    constexpr std::uint32_t                    characterId = 4832;
    const auto                                 routes      = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, characterId, 193);
    const auto                                  generation = registry.GetZoneSession(characterId)->registrationGeneration;
    const bahamut::ZoneEndpoint                 sourceMap{ "127.0.0.1", 1989 };
    const bahamut::ZoneEndpoint                 destinationMap{ "127.0.0.2", 1989 };
    const bahamut::ipc::AirshipTransferContext  transfer{ characterId, 0x51, 0x62, 9, 0x73, 0x84 };
    const bahamut::ipc::ZoneTransferDestination destination{ 184, 2, 1.25F, 2.5F, 3.75F, 4.5F };

    INFO("The source still owns the pending transfer when the client disconnects");
    const auto handoff = registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { characterId, destination, 92, transfer }), routes);
    REQUIRE(handoff.Succeeded());
    REQUIRE(handoff.backendSend.has_value());
    const auto* sourceEnd = AsMessage<bahamut::ipc::SessionEnd>(*handoff.backendSend);
    REQUIRE(sourceEnd != nullptr);
    REQUIRE(sourceEnd->airshipTransfer == transfer);
    const auto disconnect = registry.ApplyClientDisconnect(characterId);
    REQUIRE(disconnect.Succeeded());
    REQUIRE(disconnect.action == bahamut::world::WorldBackendSessionAction::None);
    REQUIRE_FALSE(disconnect.backendSend.has_value());
    REQUIRE(disconnect.backendSends.empty());
    REQUIRE(registry.GetZoneSession(characterId) == nullptr);
    const auto* owner = registry.GetRetiringMapOwner(characterId);
    REQUIRE(owner != nullptr);
    REQUIRE(owner->currentRoute == sourceMap);
    REQUIRE(owner->pendingRoute == destinationMap);
    REQUIRE(owner->pendingAirshipTransfer == transfer);
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(owner->arrivingAirshipTransfer));

    INFO("The retry targets the source and preserves every original destination field");
    const auto retryAt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    REQUIRE(registry.RetryRetiringMapOwners(destinationMap, retryAt).empty());
    const auto retries = registry.RetryRetiringMapOwners(sourceMap, retryAt);
    REQUIRE(retries.size() == 1);
    REQUIRE(retries[0].target == sourceMap);
    const auto* retryEnd = AsMessage<bahamut::ipc::SessionEnd>(retries[0]);
    REQUIRE(retryEnd != nullptr);
    REQUIRE(retryEnd->sessionId == characterId);
    REQUIRE(retryEnd->worldRegistrationGeneration == generation);
    REQUIRE(retryEnd->destination.destinationZoneId == destination.destinationZoneId);
    REQUIRE(retryEnd->destination.destinationSpawnType == destination.destinationSpawnType);
    REQUIRE(retryEnd->destination.destinationX == destination.destinationX);
    REQUIRE(retryEnd->destination.destinationY == destination.destinationY);
    REQUIRE(retryEnd->destination.destinationZ == destination.destinationZ);
    REQUIRE(retryEnd->destination.destinationRot == destination.destinationRot);
    REQUIRE(retryEnd->airshipTransfer == transfer);

    auto wrong = transfer;
    ++wrong.pendingOperationIdWord1;
    for (const auto& confirm : {
             bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, generation, {} },
             bahamut::ipc::SessionEndConfirm{ characterId, 0, 184, generation, wrong },
             bahamut::ipc::SessionEndConfirm{ characterId, 0, 0, generation, transfer } })
    {
        INFO("A pending source requires its own exact context and original destination to end");
        INFO("destination=" << confirm.destinationZone << " operation=" << confirm.airshipTransfer.pendingOperationIdWord1);
        const auto rejected = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, confirm), routes);
        REQUIRE(rejected.Succeeded());
        REQUIRE(rejected.action == bahamut::world::WorldBackendSessionAction::None);
        REQUIRE_FALSE(rejected.backendSend.has_value());
        REQUIRE(rejected.backendSends.empty());
        REQUIRE(registry.GetRetiringMapOwner(characterId) != nullptr);
        REQUIRE(registry.GetRetiringMapOwner(characterId)->pendingAirshipTransfer == transfer);
    }

    INFO("The exact retiring source confirmation releases ownership without issuing Begin");
    const auto endPlan = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, { characterId, 0, 184, generation, transfer }), routes);
    REQUIRE(endPlan.Succeeded());
    REQUIRE(endPlan.action == bahamut::world::WorldBackendSessionAction::None);
    REQUIRE_FALSE(endPlan.backendSend.has_value());
    REQUIRE(endPlan.backendSends.size() == 1);
    REQUIRE(registry.GetRetiringMapOwner(characterId) == nullptr);
    REQUIRE(registry.GetZoneSession(characterId) == nullptr);
    REQUIRE(registry.RetryRetiringMapOwners(sourceMap, retryAt + std::chrono::seconds(1)).empty());
}

TEST_CASE("World client session backend SessionEndConfirm for an unknown session is a quiet no-op", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    bahamut::ipc::SessionEndConfirm            confirm{ 4200, 0, 184 };

    bahamut::world::WorldBackendSessionPlan plan = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, confirm), routeTable);
    BAHAMUT_REQUIRE(plan.Succeeded(), "confirm for an unknown session should not report an error");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::None, "confirm for an unknown session should take no action");
    BAHAMUT_REQUIRE(plan.sessionId == 4200, "confirm for an unknown session should preserve the parsed session id");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "confirm for an unknown session should not send a backend packet");
}

TEST_CASE("World client session chat-only disconnect sends nothing", "[world][world-client-session]")
{
    bahamut::world::WorldClientSessionRegistry registry;

    std::optional<bahamut::protocol::SubPacket> chatSessionFrame = MakeSessionIdSubPacket(4200);
    BAHAMUT_REQUIRE(chatSessionFrame.has_value(), "chat-only disconnect test session-ID frame should build");

    bahamut::world::RouteTable             routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionPlan chatPlan   = registry.ApplySessionId(
        *chatSessionFrame,
        bahamut::protocol::ConnectionType::Chat,
        0,
        routeTable);
    BAHAMUT_REQUIRE(chatPlan.Succeeded(), "chat-only disconnect test session-ID frame should succeed");

    bahamut::world::WorldBackendSessionPlan plan = registry.ApplyClientDisconnect(4200);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.action == bahamut::world::WorldBackendSessionAction::None), "a chat-only disconnect should take no action");
    BAHAMUT_REQUIRE(!plan.backendSend.has_value(), "a chat-only disconnect should send nothing");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Chat, 4200), "a chat-only disconnect should erase the chat entry");
}

void JoinParty(
    bahamut::world::WorldClientSessionRegistry& registry,
    std::uint32_t                               inviterActorId,
    std::uint32_t                               inviteeActorId)
{
    bahamut::ipc::PartyInvite               invite{ inviterActorId, 1, "", inviteeActorId };
    bahamut::world::WorldBackendSessionPlan invitePlan = registry.ApplyBackendPartyInvite(invite);
    BAHAMUT_REQUIRE(invitePlan.Succeeded(), "party join invite should dispatch");

    bahamut::ipc::GroupInviteResult         accept{ inviteeActorId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 };
    bahamut::world::WorldBackendSessionPlan acceptPlan = bahamut::tests::harness::CompletePartyInvite(registry, accept);
    BAHAMUT_REQUIRE(acceptPlan.Succeeded(), "party join accept should succeed");
    BAHAMUT_REQUIRE(acceptPlan.action == bahamut::world::WorldBackendSessionAction::PartyInviteResultHandled, "party join accept should report invite result handled");
    BAHAMUT_REQUIRE(!acceptPlan.backendSends.empty(), "party join accept should emit party sync");
}

TEST_CASE("World client session party invite by actor dispatches without a sync", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    bahamut::ipc::PartyInvite                         invite{ 4200, 1, "", 4300 };
    bahamut::world::WorldBackendSessionPlan           plan         = registry.ApplyBackendPartyInvite(invite);
    std::optional<bahamut::world::WorldPartySnapshot> inviterParty = registry.GetPartySnapshot(4200);
    std::optional<bahamut::world::WorldPartySnapshot> inviteeParty = registry.GetPartySnapshot(4300);

    BAHAMUT_REQUIRE(plan.Succeeded(), "party invite by actor should dispatch");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::PartyInviteDispatched, "party invite by actor should report dispatch");
    BAHAMUT_REQUIRE(plan.backendSends.empty(), "party invite dispatch should not sync before invite result");
    BAHAMUT_REQUIRE((inviterParty.has_value() && inviterParty->memberActorIds.size() == 1), "party invite dispatch should leave inviter party unchanged");
    BAHAMUT_REQUIRE((inviteeParty.has_value() && inviteeParty->memberActorIds.size() == 1), "party invite dispatch should leave invitee party unchanged");
}

TEST_CASE("normal party registry stages acceptance without authority", "[world][party][world-client-session]")
{
    using namespace bahamut;
    const auto                        routes = MakeRouteTable();
    world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 184);
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, ipc::kPartyInviteByActorIdCommand, "", 4300 }).Succeeded());
    const ipc::GroupInviteResult accept{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 };
    const auto                   staged = registry.ApplyBackendGroupInviteResult(accept);
    REQUIRE(staged.recruitmentWork);
    REQUIRE(staged.recruitmentWork->partyInvite);
    CHECK(staged.recruitmentWork->partyInvite->groupId != 0);
    CHECK(staged.recruitmentWork->partyInvite->inviterActorId == 4200);
    CHECK(staged.recruitmentWork->partyInvite->inviteeActorId == 4300);
    CHECK(staged.clientPacketSends.empty());
    CHECK(staged.backendSends.empty());
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
    CHECK(registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
    const auto repeated = registry.ApplyBackendGroupInviteResult(accept);
    REQUIRE(repeated.recruitmentWork);
    CHECK(repeated.recruitmentWork->partyInvite->groupId == staged.recruitmentWork->partyInvite->groupId);
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
    const auto completed = tests::harness::CompletePartyInvite(registry, accept);
    REQUIRE(completed.Succeeded());
    CHECK_FALSE(completed.backendSends.empty());
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    CHECK_FALSE(registry.ApplyBackendGroupInviteResult(accept).Succeeded());
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
}

TEST_CASE("World client session party invite by name dispatches without a sync", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    registry.SetSessionName(4300, "Bahamut Guest");
    bahamut::ipc::PartyInvite               invite{ 4200, 0, "Bahamut Guest", 0 };
    bahamut::world::WorldBackendSessionPlan plan = registry.ApplyBackendPartyInvite(invite);

    BAHAMUT_REQUIRE(plan.Succeeded(), "party invite by name should dispatch");
    BAHAMUT_REQUIRE(plan.action == bahamut::world::WorldBackendSessionAction::PartyInviteDispatched, "party invite by name should report dispatch");
    BAHAMUT_REQUIRE(plan.backendSends.empty(), "party invite by name should not sync before invite result");
}

// A refusal answers the offering player with one line and creates nothing.
static void CheckTradeOfferRefused(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::ipc::TradeOffer&             offer,
    std::uint16_t                               textId)
{
    INFO("refusal text " << textId);
    const auto plan = registry.ApplyBackendTradeOffer(offer);
    REQUIRE(plan.Succeeded());
    CHECK(plan.action != bahamut::world::WorldBackendSessionAction::TradeRelationCreated);
    CHECK(plan.backendSends.empty());
    REQUIRE(plan.clientPacketSends.size() == 1);
    CHECK(ContainsGameMessageTextId(plan.clientPacketSends, offer.sessionId, textId));
}

TEST_CASE("World trade offer refusals tell only the offering player", "[world][trade][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 193);
    StartZoneSession(registry, routeTable, 4500, 184);
    registry.SetSessionName(4200, "Bahamut Host");

    CheckTradeOfferRefused(registry, { 4200, "", 4200 }, 25043);
    CheckTradeOfferRefused(registry, { 4200, "Bahamut Host", 0 }, 25043);
    CheckTradeOfferRefused(registry, { 4200, "Nobody Online", 0 }, 25042);
    CheckTradeOfferRefused(registry, { 4200, "", 9999 }, 25042);
    CheckTradeOfferRefused(registry, { 4200, "", 4500 }, 25042);

    REQUIRE(registry.ApplyBackendTradeOffer({ 4300, "", 4400 }).Succeeded());
    CheckTradeOfferRefused(registry, { 4200, "", 4300 }, 25044);
    CheckTradeOfferRefused(registry, { 4200, "", 4400 }, 25044);
    CheckTradeOfferRefused(registry, { 4300, "", 4200 }, 25045);
    CheckTradeOfferRefused(registry, { 4400, "", 4200 }, 25045);
    CheckTradeOfferRefused(registry, { 4300, "", 4300 }, 25043);

    CHECK(registry.ApplyBackendTradeOffer({ 9999, "", 4200 }).error == bahamut::world::WorldBackendSessionError::MissingSession);
}

TEST_CASE("World client session trade offer creates a relation and syncs the map", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");

    bahamut::ipc::TradeOffer offer;
    offer.sessionId = 4200;
    offer.name      = "Bahamut Guest";

    bahamut::world::WorldBackendSessionPlan plan = registry.ApplyBackendTradeOffer(offer);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.action == bahamut::world::WorldBackendSessionAction::TradeRelationCreated), "trade offer should create a world relation");

    const bahamut::ipc::TradeSync* sync =
        plan.backendSends.empty() ? nullptr : AsMessage<bahamut::ipc::TradeSync>(plan.backendSends.front());

    BAHAMUT_REQUIRE(plan.clientPacketSends.size() >= 2, "trade offer should emit roster/init packets");
    BAHAMUT_REQUIRE((sync != nullptr && sync->sessionId == 4200 && sync->otherActorId == 4300 && sync->relationGroupId != 0), "trade offer should send a start sync to the shared map");
    CheckTradeOfferRefused(registry, bahamut::ipc::TradeOffer{ 4200, "", 4300 }, 25045);
}

TEST_CASE("World client session trade cancel deletes the relation and closes the peer", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    bahamut::ipc::TradeOffer                offer{ 4200, "", 4300 };
    bahamut::world::WorldBackendSessionPlan created = registry.ApplyBackendTradeOffer(offer);
    const bahamut::ipc::TradeSync*          start =
        created.backendSends.empty() ? nullptr : AsMessage<bahamut::ipc::TradeSync>(created.backendSends.front());
    BAHAMUT_REQUIRE(start != nullptr, "trade setup should emit a start sync");

    bahamut::world::WorldBackendSessionPlan staleRollback =
        registry.ApplyBackendTradeCancel(
            bahamut::ipc::TradeCancel{ 4200, start->relationGroupId + 1 });
    BAHAMUT_REQUIRE((staleRollback.Succeeded() && staleRollback.backendSends.empty() && staleRollback.clientPacketSends.empty()), "a stale map rollback should not cancel the current relation");
    CheckTradeOfferRefused(registry, offer, 25045);

    bahamut::world::WorldBackendSessionPlan canceled =
        registry.ApplyBackendTradeCancel(bahamut::ipc::TradeCancel{ 4200, start->relationGroupId });
    const bahamut::ipc::TradeSync* hostClose =
        canceled.backendSends.empty() ? nullptr : AsMessage<bahamut::ipc::TradeSync>(canceled.backendSends.front());
    const bahamut::ipc::TradeSync* otherClose =
        canceled.backendSends.size() < 2 ? nullptr : AsMessage<bahamut::ipc::TradeSync>(canceled.backendSends[1]);

    BAHAMUT_REQUIRE((canceled.Succeeded() && canceled.action == bahamut::world::WorldBackendSessionAction::TradeRelationCanceled), "trade cancel should delete the world relation");
    BAHAMUT_REQUIRE(canceled.clientPacketSends.size() == 2, "trade cancel should send one delete-group packet to each trader");
    BAHAMUT_REQUIRE((hostClose != nullptr && hostClose->sessionId == 4200 && hostClose->relationGroupId == start->relationGroupId && hostClose->cancel), "trade cancel should close the host map transaction");
    BAHAMUT_REQUIRE((otherClose != nullptr && otherClose->sessionId == 4300 && otherClose->relationGroupId == start->relationGroupId && otherClose->cancel), "trade cancel should close the other map transaction");
    BAHAMUT_REQUIRE(registry.ApplyBackendTradeCancel(bahamut::ipc::TradeCancel{ 4200, start->relationGroupId }).Succeeded(), "trade cancel should be idempotent after relation deletion");
    BAHAMUT_REQUIRE(registry.ApplyBackendTradeOffer(offer).Succeeded(), "trade cancel should release both world relation indexes");
    {
        INFO("disconnect cleanup should admit a third session");
        StartZoneSession(registry, routeTable, 4400, 193);
    }
    BAHAMUT_REQUIRE(registry.ApplyClientDisconnect(4200).Succeeded(), "disconnect cleanup should remove the host session");
    BAHAMUT_REQUIRE(registry.ApplyBackendTradeOffer(bahamut::ipc::TradeOffer{ 4300, "", 4400 }).Succeeded(), "disconnect cleanup should release the surviving participant's relation index");
}

TEST_CASE("World client session trade relation releases on zone handoff", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 193);

    BAHAMUT_REQUIRE(registry.ApplyBackendTradeOffer(bahamut::ipc::TradeOffer{ 4200, "", 4300 }).Succeeded(), "zone handoff trade setup should create a relation");

    const bahamut::ipc::ZoneTransferDestination destination{
        184,
        1,
        0.0F,
        0.0F,
        0.0F,
        0.0F
    };
    const bahamut::world::WorldBackendSessionPlan request =
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, destination }), routeTable);
    const bahamut::world::WorldBackendSessionPlan confirm =
        registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(request)), routeTable);
    const bahamut::world::WorldBackendSessionPlan replacement =
        registry.ApplyBackendTradeOffer(bahamut::ipc::TradeOffer{ 4300, "", 4400 });

    BAHAMUT_REQUIRE((request.Succeeded() && confirm.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin && registry.GetZoneSession(4200)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }), "zone handoff should complete");
    BAHAMUT_REQUIRE(replacement.Succeeded(), "zone handoff should release the surviving trader relation index");
}

TEST_CASE("World client session party invite result accepts and syncs", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    bahamut::ipc::PartyInvite       invite{ 4200, 1, "", 4300 };
    bahamut::ipc::GroupInviteResult accept{ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 };

    bahamut::world::WorldBackendSessionPlan invitePlan =
        registry.ApplyBackendPartyInvite(invite);
    bahamut::world::WorldBackendSessionPlan acceptPlan =
        bahamut::tests::harness::CompletePartyInvite(registry, accept);

    std::optional<bahamut::world::WorldPartySnapshot> party = registry.GetPartySnapshot(4200);
    BAHAMUT_REQUIRE(party.has_value(), "joined party snapshot should exist");

    std::optional<bahamut::world::WorldPartySnapshot> inviteeParty = registry.GetPartySnapshot(4300);
    const bahamut::world::WorldClientPacketSend*      hostMembers =
        FindClientSend(acceptPlan.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::GroupMembersX08);
    const bahamut::world::WorldClientPacketSend* guestMembers =
        FindClientSend(acceptPlan.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::GroupMembersX08);
    const bahamut::world::WorldClientPacketSend* hostHeader =
        FindClientSend(acceptPlan.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::GroupHeader);
    const bahamut::world::WorldClientPacketSend* guestHeader =
        FindClientSend(acceptPlan.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::GroupHeader);
    const bahamut::world::WorldSession* hostSession  = registry.GetZoneSession(4200);
    const bahamut::world::WorldSession* guestSession = registry.GetZoneSession(4300);

    BAHAMUT_REQUIRE((invitePlan.Succeeded() && acceptPlan.Succeeded()), "party invite result should accept");
    BAHAMUT_REQUIRE(party->memberActorIds.size() == 2, "joined party should contain two members");
    BAHAMUT_REQUIRE(party->groupId == 1, "joined party should use the world group allocation");
    BAHAMUT_REQUIRE(party->memberActorIds[0] == 4200, "joined party should keep inviter first");
    BAHAMUT_REQUIRE(party->memberActorIds[1] == 4300, "joined party should append invitee");
    BAHAMUT_REQUIRE((inviteeParty.has_value() && inviteeParty->groupId == party->groupId), "invitee should resolve to the joined party");
    BAHAMUT_REQUIRE(CountOpcode(acceptPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2, "party accept should replay roster to both members");
    BAHAMUT_REQUIRE(CountOpcode(acceptPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 0, "party accept should not send party init work values");
    BAHAMUT_REQUIRE((hostMembers != nullptr && ReadUInt32At(hostMembers->packet, 0x10) == 4200 && ReadUInt32At(hostMembers->packet, 0x10 + 0x30) == 4300), "host roster should list the receiving player first");
    BAHAMUT_REQUIRE((guestMembers != nullptr && ReadUInt32At(guestMembers->packet, 0x10) == 4300 && ReadUInt32At(guestMembers->packet, 0x10 + 0x30) == 4200), "guest roster should list the receiving player first");
    BAHAMUT_REQUIRE((hostHeader != nullptr && guestHeader != nullptr && hostSession != nullptr && guestSession != nullptr && hostSession->partyEntryToken == bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(hostHeader->packet) && guestSession->partyEntryToken == bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(guestHeader->packet)), "party sessions should retain the exact token serialized in each recipient GroupHeader");
}

TEST_CASE("World client session party promote and oust route and sync", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");
    JoinParty(registry, 4200, 4300);

    bahamut::ipc::PartyModify                         promote{ 4200, 2, "", 4300 };
    bahamut::world::WorldBackendSessionPlan           promotePlan   = registry.ApplyBackendPartyModify(promote);
    std::optional<bahamut::world::WorldPartySnapshot> promotedParty = registry.GetPartySnapshot(4200);
    BAHAMUT_REQUIRE((promotePlan.Succeeded() && promotedParty.has_value()), "party promote should succeed");

    bahamut::ipc::PartyModify                         oust{ 4300, 1, "Bahamut Host", 0 };
    bahamut::world::WorldBackendSessionPlan           oustPlan       = registry.ApplyBackendPartyModify(oust);
    std::optional<bahamut::world::WorldPartySnapshot> oustedParty    = registry.GetPartySnapshot(4200);
    std::optional<bahamut::world::WorldPartySnapshot> remainingParty = registry.GetPartySnapshot(4300);
    const bahamut::world::WorldClientPacketSend*      leaderWork =
        FindClientSend(promotePlan.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues);
    const bahamut::world::WorldClientPacketSend* oustedInit =
        FindClientSend(oustPlan.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues);

    BAHAMUT_REQUIRE(promotePlan.action == bahamut::world::WorldBackendSessionAction::PartyLeaderPromoted, "party promote should report promoted action");
    BAHAMUT_REQUIRE(!promotePlan.backendSends.empty(), "party promote should emit party sync");
    BAHAMUT_REQUIRE(CountOpcode(promotePlan.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 0, "party promote should not replay roster");
    BAHAMUT_REQUIRE(CountOpcode(promotePlan.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 2, "party promote should send leader work to all members");
    BAHAMUT_REQUIRE((leaderWork != nullptr && ReadUInt32At(leaderWork->packet, 0x0A) == bahamut::hash::MurmurHash2("partyGroupWork._globalTemp.owner") && ReadUInt64At(leaderWork->packet, 0x0E) == ((static_cast<std::uint64_t>(4300) << 32) | 0xB36F92ULL) && PayloadMatchesString(leaderWork->packet, 0x17, "partyGroupWork/leader")), "party promote should target partyGroupWork/leader with packed owner");
    BAHAMUT_REQUIRE(promotedParty->leaderActorId == 4300, "party promote should change leader");
    BAHAMUT_REQUIRE(oustPlan.Succeeded(), "party oust should succeed");
    BAHAMUT_REQUIRE(oustPlan.action == bahamut::world::WorldBackendSessionAction::PartyMemberOusted, "party oust should report ousted action");
    BAHAMUT_REQUIRE(CountOpcode(oustPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2, "party oust should replay remaining and new singleton rosters");
    BAHAMUT_REQUIRE(CountOpcode(oustPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 1, "party oust should init the ousted singleton party");
    BAHAMUT_REQUIRE((oustedInit != nullptr && PayloadMatchesString(oustedInit->packet, 0x17, "/_init")), "party oust singleton init should target /_init");
    BAHAMUT_REQUIRE((oustedParty.has_value() && oustedParty->memberActorIds.size() == 1), "ousted member should be moved to a singleton party");
    BAHAMUT_REQUIRE((remainingParty.has_value() && remainingParty->memberActorIds.size() == 1), "remaining member should stay in a singleton party");
    BAHAMUT_REQUIRE(oustedParty->groupId != remainingParty->groupId, "ousted and remaining members should have different party groups");
}

TEST_CASE("World client session party leave and disband route and sync", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 193);

    JoinParty(registry, 4200, 4300);
    JoinParty(registry, 4200, 4400);

    bahamut::ipc::PartyLeave                          leave{ 4300, false };
    bahamut::world::WorldBackendSessionPlan           leavePlan   = registry.ApplyBackendPartyLeave(leave);
    std::optional<bahamut::world::WorldPartySnapshot> leaverParty = registry.GetPartySnapshot(4300);
    std::optional<bahamut::world::WorldPartySnapshot> hostParty   = registry.GetPartySnapshot(4200);
    BAHAMUT_REQUIRE((leavePlan.Succeeded() && hostParty.has_value() && leaverParty.has_value()), "party leave should succeed");

    bahamut::ipc::PartyLeave                          disband{ 4200, true };
    bahamut::world::WorldBackendSessionPlan           disbandPlan        = registry.ApplyBackendPartyLeave(disband);
    std::optional<bahamut::world::WorldPartySnapshot> hostAfterDisband   = registry.GetPartySnapshot(4200);
    std::optional<bahamut::world::WorldPartySnapshot> memberAfterDisband = registry.GetPartySnapshot(4400);

    BAHAMUT_REQUIRE(leavePlan.action == bahamut::world::WorldBackendSessionAction::PartyLeft, "party leave should report left action");
    BAHAMUT_REQUIRE(!leavePlan.backendSends.empty(), "party leave should emit party sync");
    BAHAMUT_REQUIRE(CountOpcode(leavePlan.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 3, "party leave should replay remaining-party and leaver singleton rosters");
    BAHAMUT_REQUIRE(CountOpcode(leavePlan.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 1, "party leave should init the leaver singleton party");
    BAHAMUT_REQUIRE(leaverParty->memberActorIds.size() == 1, "leaver should get singleton party");
    BAHAMUT_REQUIRE(hostParty->memberActorIds.size() == 2, "host party should retain remaining members");
    BAHAMUT_REQUIRE(disbandPlan.Succeeded(), "party disband should succeed");
    BAHAMUT_REQUIRE(disbandPlan.action == bahamut::world::WorldBackendSessionAction::PartyDisbanded, "party disband should report disband action");
    BAHAMUT_REQUIRE(CountOpcode(disbandPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2, "party disband should replay each new singleton roster");
    BAHAMUT_REQUIRE(CountOpcode(disbandPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 2, "party disband should init each new singleton party");
    BAHAMUT_REQUIRE((hostAfterDisband.has_value() && hostAfterDisband->memberActorIds.size() == 1), "disband should create host singleton party");
    BAHAMUT_REQUIRE((memberAfterDisband.has_value() && memberAfterDisband->memberActorIds.size() == 1), "disband should create member singleton party");
    BAHAMUT_REQUIRE(hostAfterDisband->groupId != memberAfterDisband->groupId, "disbanded members should no longer share a party");

    StartZoneSession(registry, routeTable, 4500, 193);
    StartZoneSession(registry, routeTable, 4600, 193);
    StartZoneSession(registry, routeTable, 4700, 193);
    JoinParty(registry, 4500, 4600);
    JoinParty(registry, 4500, 4700);

    bahamut::ipc::PartyLeave                leaderLeave{ 4500, false };
    bahamut::world::WorldBackendSessionPlan leaderLeavePlan = registry.ApplyBackendPartyLeave(leaderLeave);
    const auto                              successorParty  = registry.GetPartySnapshot(4600);
    BAHAMUT_REQUIRE((leaderLeavePlan.Succeeded() && successorParty.has_value() && successorParty->leaderActorId == 4600), "leader leave should pass leadership to the next member");
    for (std::uint32_t memberActorId : { 4600U, 4700U })
    {
        const auto* leaderWork = FindClientSend(leaderLeavePlan.clientPacketSends, memberActorId, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues);
        BAHAMUT_REQUIRE((leaderWork != nullptr && ReadUInt64At(leaderWork->packet, 0x0E) == ((static_cast<std::uint64_t>(4600) << 32) | 0xB36F92ULL) && PayloadMatchesString(leaderWork->packet, 0x17, "partyGroupWork/leader")), "leader leave should tell each remaining member the new owner");
    }
    BAHAMUT_REQUIRE(CountOpcode(leaderLeavePlan.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 3, "leader leave should send leader work to two members and init the leaver singleton");
    BAHAMUT_REQUIRE(CountOpcode(leaderLeavePlan.clientPacketSends, bahamut::protocol::MapServerOpcode::SendMessage) == 0, "leader handoff should add no text packet");
    BAHAMUT_REQUIRE((!ContainsGameMessageTextId(leaderLeavePlan.clientPacketSends, 4600, 30429) && !ContainsGameMessageTextId(leaderLeavePlan.clientPacketSends, 4700, 30429)), "automatic succession should not announce the new leader");

    StartZoneSession(registry, routeTable, 4800, 193);
    StartZoneSession(registry, routeTable, 4900, 193);
    JoinParty(registry, 4800, 4900);
    bahamut::world::WorldBackendSessionPlan selfOustPlan = registry.ApplyBackendPartyModify({ 4800, 3, "", 4800 });
    const auto*                             oustWork     = FindClientSend(selfOustPlan.clientPacketSends, 4900, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues);
    BAHAMUT_REQUIRE((selfOustPlan.Succeeded() && oustWork != nullptr && ReadUInt64At(oustWork->packet, 0x0E) == ((static_cast<std::uint64_t>(4900) << 32) | 0xB36F92ULL) && PayloadMatchesString(oustWork->packet, 0x17, "partyGroupWork/leader")), "a leader removing itself should tell the remaining member the new owner");
}

TEST_CASE("World client session linkshell create routes result codes", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::world::WorldClientSessionRegistry           registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::ipc::CreateLinkshell create{ 4200, "Bahamut Shell", 0x1234, 4300 };

    bahamut::world::WorldBackendSessionPlan success =
        registry.ApplyBackendCreateLinkshell(create);
    std::optional<bahamut::world::WorldLinkshellSnapshot> snapshot =
        registry.GetLinkshellByName("Bahamut Shell");
    BAHAMUT_REQUIRE(success.Succeeded(), "linkshell create should succeed");
    BAHAMUT_REQUIRE(success.backendSends.size() == 2, "linkshell create should emit the crest plate then the result");

    bahamut::ipc::CreateLinkshell existing{ 4200, "Bahamut Shell", 0x1234, 4200 };

    bahamut::world::WorldBackendSessionPlan existingPlan =
        registry.ApplyBackendCreateLinkshell(existing);

    BAHAMUT_REQUIRE(success.action == bahamut::world::WorldBackendSessionAction::LinkshellCreateHandled, "linkshell create should report handled action");
    BAHAMUT_REQUIRE((success.backendSends[1].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "linkshell create result should target current map");
    BAHAMUT_REQUIRE(ParseLinkshellResult(success.backendSends[1]) == bahamut::world::kLinkshellCreateResultSuccess, "linkshell create should emit the success result");
    BAHAMUT_REQUIRE(repository.db.createRequests.size() == 1, "linkshell create should call repository create once");
    BAHAMUT_REQUIRE(repository.db.createRequests[0].masterCharacterId == 4200, "linkshell create should authenticate master from the session");
    BAHAMUT_REQUIRE(repository.db.addRequests.empty(), "linkshell create should leave founder durability to repository create");
    BAHAMUT_REQUIRE((snapshot.has_value() && snapshot->members.size() == 1), "linkshell create should store runtime linkshell snapshot");
    BAHAMUT_REQUIRE((existingPlan.Succeeded() && ParseLinkshellResult(existingPlan.backendSends[0]) == bahamut::world::kLinkshellCreateResultAlreadyExists), "duplicate linkshell create should emit the exists result");
    BAHAMUT_REQUIRE(repository.db.createRequests.size() == 1, "duplicate create should not create another repository row");
}

TEST_CASE("World client session linkshell modify and active change route", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);

    bahamut::ipc::ModifyLinkshell crest{ 4200, "Bahamut Shell", kModifyLinkshellCrestArg, "", 0x5678, 0 };
    bahamut::ipc::ModifyLinkshell rename{ 4200, "Bahamut Shell", kModifyLinkshellNameArg, "New Shell", 0, 0 };
    bahamut::ipc::ModifyLinkshell master{ 4200, "Bahamut Shell", kModifyLinkshellMasterArg, "", 0, 4300 };
    bahamut::ipc::LinkshellChange active{ 4200, "Bahamut Shell" };
    bahamut::ipc::LinkshellChange inactive{ 4200, "" };

    bahamut::world::WorldBackendSessionPlan crestPlan =
        registry.ApplyBackendModifyLinkshell(crest);
    std::optional<bahamut::world::WorldLinkshellSnapshot> changed =
        registry.GetLinkshellByName("Bahamut Shell");
    bahamut::world::WorldBackendSessionPlan renamePlan =
        registry.ApplyBackendModifyLinkshell(rename);
    bahamut::world::WorldBackendSessionPlan masterPlan =
        registry.ApplyBackendModifyLinkshell(master);
    bahamut::world::WorldBackendSessionPlan activePlan =
        registry.ApplyBackendLinkshellChange(active);
    const bahamut::world::WorldSession*     activeSession  = registry.GetZoneSession(4200);
    const bool                              activeStateSet = activeSession != nullptr && activeSession->activeLinkshellName == "Bahamut Shell" && activeSession->activeLinkshellGroupId != 0;
    bahamut::world::WorldBackendSessionPlan inactivePlan =
        registry.ApplyBackendLinkshellChange(inactive);
    const bahamut::world::WorldSession* inactiveSession = registry.GetZoneSession(4200);
    const bahamut::ipc::LinkshellPlate* activePlate =
        activePlan.backendSends.size() == 1 ? AsMessage<bahamut::ipc::LinkshellPlate>(activePlan.backendSends[0]) : nullptr;
    const bahamut::ipc::LinkshellPlate* inactivePlate =
        inactivePlan.backendSends.size() == 1 ? AsMessage<bahamut::ipc::LinkshellPlate>(inactivePlan.backendSends[0]) : nullptr;

    BAHAMUT_REQUIRE((crestPlan.Succeeded() && crestPlan.action == bahamut::world::WorldBackendSessionAction::LinkshellCrestChanged), "linkshell crest modify should route");
    BAHAMUT_REQUIRE((repository.db.crestRequests.size() == 1 && repository.db.crestRequests[0].crestIcon == 0x5678), "linkshell crest modify should call repository crest update");
    BAHAMUT_REQUIRE((changed.has_value() && changed->crestIcon == 0x5678), "linkshell crest modify should update runtime snapshot");
    BAHAMUT_REQUIRE((!renamePlan.Succeeded() && renamePlan.error == bahamut::world::WorldBackendSessionError::UnsupportedPacket), "linkshell rename should stay blocked without a saved mutation");
    BAHAMUT_REQUIRE((!masterPlan.Succeeded() && masterPlan.error == bahamut::world::WorldBackendSessionError::UnsupportedPacket), "linkshell master change should stay blocked without a saved mutation");
    BAHAMUT_REQUIRE((activePlan.Succeeded() && activePlan.action == bahamut::world::WorldBackendSessionAction::LinkshellActiveChanged), "linkshell active change should route");
    BAHAMUT_REQUIRE(activeStateSet, "linkshell active change should update world session state");
    BAHAMUT_REQUIRE((activePlan.clientPacketSends.size() == 1 && activePlan.clientPacketSends[0].targetSessionId == 4200 && HasOpcode(activePlan.clientPacketSends[0].packet, bahamut::protocol::MapServerOpcode::Unknown0x18A)), "linkshell active change should send the active linkshell projection to the client");
    BAHAMUT_REQUIRE((activePlate != nullptr && activePlate->sessionId == 4200 && activePlate->crestIcon == 0x5678), "linkshell active change should send the map the active crest");
    BAHAMUT_REQUIRE((inactivePlate != nullptr && inactivePlate->crestIcon == 0), "linkshell deactivation should clear the crest plate");
    BAHAMUT_REQUIRE((inactivePlan.Succeeded() && inactiveSession != nullptr && inactiveSession->activeLinkshellName.empty() && inactiveSession->activeLinkshellGroupId == 0), "linkshell empty active change should deactivate");
    BAHAMUT_REQUIRE((repository.db.activeRequests.size() == 2 && repository.db.activeRequests[0].name == "Bahamut Shell" && repository.db.activeRequests[1].name.empty()), "linkshell active change should call repository SetActiveLS shape");
}

TEST_CASE("World client session linkshell disband requires the master and notifies members", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    const bahamut::ipc::LinkshellChange memberActivate{ 4300, "Bahamut Shell" };
    const bahamut::ipc::DeleteLinkshell memberDisband{ 4300, "Bahamut Shell", 0xB01, 7 };
    const bahamut::ipc::DeleteLinkshell masterDisband{ 4200, "Bahamut Shell", 0xB02, 9 };

    bahamut::world::WorldBackendSessionPlan memberActive =
        registry.ApplyBackendLinkshellChange(memberActivate);
    std::optional<bahamut::world::WorldLinkshellSnapshot> before =
        registry.GetLinkshellByName("Bahamut Shell");
    BAHAMUT_REQUIRE((memberActive.Succeeded() && before.has_value()), "disband setup should activate the member shell");
    const std::uint64_t groupId = before->groupId;

    bahamut::world::WorldBackendSessionPlan refused =
        registry.ApplyBackendDeleteLinkshell(memberDisband);
    const bool refusedResultSent =
        refused.backendSends.size() == 1 &&
        refused.backendSends[0].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } &&
        AsMessage<bahamut::ipc::LinkshellResult>(refused.backendSends[0]) != nullptr &&
        AsMessage<bahamut::ipc::LinkshellResult>(refused.backendSends[0])->sessionId == 4300 &&
        AsMessage<bahamut::ipc::LinkshellResult>(refused.backendSends[0])->result == bahamut::world::kLinkshellDisbandResultRefused &&
        AsMessage<bahamut::ipc::LinkshellResult>(refused.backendSends[0])->operationId == 0xB01;
    const bool refusedKeepsShell = registry.GetLinkshellByName("Bahamut Shell").has_value() &&
                                   repository.db.deleteRequests.empty();

    bahamut::world::WorldBackendSessionPlan disbanded =
        registry.ApplyBackendDeleteLinkshell(masterDisband);
    const bahamut::world::WorldSession* member = registry.GetZoneSession(4300);

    std::size_t                          resultCount  = 0;
    const bahamut::ipc::LinkshellResult* masterResult = nullptr;
    const bahamut::ipc::LinkshellPlate*  memberPlate  = nullptr;
    for (const bahamut::world::BackendSend& send : disbanded.backendSends)
    {
        if (const auto* result = AsMessage<bahamut::ipc::LinkshellResult>(send); result != nullptr)
        {
            ++resultCount;
            masterResult = result;
        }
        if (const auto* plate = AsMessage<bahamut::ipc::LinkshellPlate>(send); plate != nullptr && plate->sessionId == 4300)
        {
            memberPlate = plate;
        }
    }

    BAHAMUT_REQUIRE((!refused.Succeeded() && refused.error == bahamut::world::WorldBackendSessionError::InvalidPacket), "non-master disband should be refused");
    BAHAMUT_REQUIRE(refusedResultSent, "non-master disband should answer the requester with the refused result");
    BAHAMUT_REQUIRE(refusedKeepsShell, "non-master disband should preserve the runtime snapshot and the saved row");
    BAHAMUT_REQUIRE((disbanded.Succeeded() && disbanded.action == bahamut::world::WorldBackendSessionAction::LinkshellDeleted), "master disband should succeed");
    BAHAMUT_REQUIRE(!registry.GetLinkshellByName("Bahamut Shell").has_value(), "master disband should remove the runtime snapshot");
    BAHAMUT_REQUIRE((repository.db.deleteRequests.size() == 1 && repository.db.deleteRequests[0] == 0x200), "master disband should delete the saved row");
    BAHAMUT_REQUIRE((CountTargetOpcode(disbanded.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1 && CountTargetOpcode(disbanded.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1), "master disband should send one DeleteGroup to each online member");
    BAHAMUT_REQUIRE((resultCount == 1 && masterResult != nullptr && masterResult->sessionId == 4200 && masterResult->result == bahamut::world::kLinkshellDisbandResultSuccess && masterResult->operationId == 0xB02 && masterResult->sessionGeneration == 9), "master disband should send one success result to the master's map");
    BAHAMUT_REQUIRE((disbanded.backendSends.back().target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "master disband result should target the master's map");
    BAHAMUT_REQUIRE((memberPlate != nullptr && memberPlate->crestIcon == 0), "master disband should clear the crest of a member whose active shell it was");
    BAHAMUT_REQUIRE((member != nullptr && member->activeLinkshellName.empty() && member->activeLinkshellGroupId == 0 && !member->playerLinkshellEntryTokens.contains(groupId)), "master disband should clear member session shell state");
}

TEST_CASE("World client session linkshell disband cancels a pending invite", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x201, "Other Shell", 0x1234, 4200 },
        { { 4200, 0x201, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");

    const bahamut::ipc::LinkshellInvite   invite{ 4200, 4300, "Bahamut Shell" };
    const bahamut::ipc::DeleteLinkshell   disband{ 4200, "Bahamut Shell", 0xB03, 1 };
    const bahamut::ipc::LinkshellInvite   reinvite{ 4200, 4300, "Other Shell" };
    const bahamut::ipc::GroupInviteResult lateAccept{ 4300, bahamut::world::kLinkshellInviteRelationGroupType, 1 };

    bahamut::world::WorldBackendSessionPlan invitePlan  = registry.ApplyBackendLinkshellInvite(invite);
    bahamut::world::WorldBackendSessionPlan disbandPlan = registry.ApplyBackendDeleteLinkshell(disband);
    bahamut::world::WorldBackendSessionPlan latePlan    = registry.ApplyBackendGroupInviteResult(lateAccept);
    bahamut::world::WorldBackendSessionPlan reinvitePlan =
        registry.ApplyBackendLinkshellInvite(reinvite);

    BAHAMUT_REQUIRE((invitePlan.Succeeded() && invitePlan.action == bahamut::world::WorldBackendSessionAction::LinkshellInviteDispatched), "disband setup should leave a pending invite");
    BAHAMUT_REQUIRE((disbandPlan.Succeeded() && disbandPlan.action == bahamut::world::WorldBackendSessionAction::LinkshellDeleted), "disband with a pending invite should succeed");
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(disbandPlan.clientPacketSends, 4200, 25191) && ContainsGameMessageTextId(disbandPlan.clientPacketSends, 4300, 25192)), "disband should send the invite cancel texts to inviter and invitee");
    BAHAMUT_REQUIRE((CountTargetOpcode(disbandPlan.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1 && CountTargetOpcode(disbandPlan.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::DeleteGroup) == 2), "disband should delete the invite relation group on both clients and the shell group for the master");
    BAHAMUT_REQUIRE(!latePlan.Succeeded(), "an invite answer after the disband should find no relation");
    BAHAMUT_REQUIRE((reinvitePlan.Succeeded() && reinvitePlan.action == bahamut::world::WorldBackendSessionAction::LinkshellInviteDispatched && ContainsGameMessageTextId(reinvitePlan.clientPacketSends, 4300, 25150) && !ContainsGameMessageTextId(reinvitePlan.clientPacketSends, 4200, 25196)), "the invitee should accept a new invite after the disband");
}

namespace
{

// Offer from a rank-7 leader, optionally demote that leader through the
// master's rank route, then answer the same relation with an accept.
bahamut::world::WorldBackendSessionPlan AcceptLeaderInviteAfter(
    bahamut::tests::harness::ScopedLinkshellFakeDatabase& repository,
    bool                                                  demoteLeader,
    bool&                                                 relationRemoved)
{
    bahamut::world::RouteTable routeTable = MakeRouteTable();
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4400, 0x200, bahamut::social::kLinkshellRankLeader } });
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 193);
    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");
    registry.SetSessionName(4400, "Bahamut Leader");

    const auto offer = registry.ApplyBackendLinkshellInvite({ 4400, 4300, "Bahamut Shell" });
    BAHAMUT_REQUIRE(offer.Succeeded(), "leader offer should be dispatched");
    if (demoteLeader)
    {
        const auto demoted = registry.ApplyBackendLinkshellRankChange(
            { 4200, "Bahamut Leader", "Bahamut Shell", bahamut::social::kLinkshellRankMember });
        BAHAMUT_REQUIRE(demoted.Succeeded(), "master demotion should succeed");
    }

    auto plan = registry.ApplyBackendGroupInviteResult(
        { 4300, bahamut::world::kLinkshellInviteRelationGroupType, 1 });
    relationRemoved = !registry.ApplyBackendGroupInviteResult(
                                   { 4300, bahamut::world::kLinkshellInviteRelationGroupType, 1 })
                           .Succeeded();
    return plan;
}

} // namespace

TEST_CASE("World client session linkshell accept refuses a revoked issuer", "[world][world-client-session]")
{
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bool                                                 relationRemoved = false;
    const auto                                           plan            = AcceptLeaderInviteAfter(repository, true, relationRemoved);

    CHECK(plan.Succeeded());
    CHECK(repository.db.addRequests.empty());
    CHECK_FALSE(ContainsGameMessageTextId(plan.clientPacketSends, 4300, 25157));
    CHECK_FALSE(ContainsGameMessageTextId(plan.clientPacketSends, 4400, 25284));
    CHECK(CountTargetOpcode(plan.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
    CHECK(CountTargetOpcode(plan.clientPacketSends, 4400, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
    CHECK(relationRemoved);
}

TEST_CASE("World client session linkshell accept keeps the current leader issuer", "[world][world-client-session]")
{
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bool                                                 relationRemoved = false;
    const auto                                           plan            = AcceptLeaderInviteAfter(repository, false, relationRemoved);

    CHECK(plan.Succeeded());
    REQUIRE(repository.db.addRequests.size() == 1);
    CHECK(repository.db.addRequests[0].characterId == 4300);
    CHECK(ContainsGameMessageTextId(plan.clientPacketSends, 4300, 25157));
    CHECK(relationRemoved);
}

TEST_CASE("World client session linkshell member mutations route", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");

    bahamut::ipc::LinkshellRankChange rank{
        4200,
        "Bahamut Guest",
        "Bahamut Shell",
        bahamut::social::kLinkshellRankLeader
    };
    bahamut::ipc::LinkshellLeave leave{ 4300, false, "Bahamut Shell", "" };

    bahamut::world::WorldBackendSessionPlan rankPlan =
        registry.ApplyBackendLinkshellRankChange(rank);
    bahamut::world::WorldBackendSessionPlan leavePlan =
        registry.ApplyBackendLinkshellLeave(leave);

    bahamut::tests::harness::ScopedLinkshellFakeDatabase kickRepository;
    bahamut::tests::harness::AddLinkshell(
        kickRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry kickRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(kickRegistry, routeTable, 4200, 193);
    StartZoneSession(kickRegistry, routeTable, 4300, 193);

    kickRegistry.SetSessionName(4200, "Bahamut Host");
    kickRegistry.SetSessionName(4300, "Bahamut Guest");
    bahamut::ipc::LinkshellLeave kick{ 4200, true, "Bahamut Shell", "Bahamut Guest" };

    bahamut::world::WorldBackendSessionPlan kickPlan =
        kickRegistry.ApplyBackendLinkshellLeave(kick);

    BAHAMUT_REQUIRE((rankPlan.Succeeded() && rankPlan.action == bahamut::world::WorldBackendSessionAction::LinkshellRankChanged), "linkshell rank change should route");
    BAHAMUT_REQUIRE((repository.db.rankRequests.size() == 1 && repository.db.rankRequests[0].characterId == 4300 && repository.db.rankRequests[0].rank == bahamut::social::kLinkshellRankLeader), "linkshell rank change should resolve target name to character id");
    BAHAMUT_REQUIRE((leavePlan.Succeeded() && leavePlan.action == bahamut::world::WorldBackendSessionAction::LinkshellMemberLeft), "linkshell leave should route");
    BAHAMUT_REQUIRE((repository.db.removeRequests.size() == 1 && repository.db.removeRequests[0].characterId == 4300), "linkshell leave should remove requesting member");
    BAHAMUT_REQUIRE((kickPlan.Succeeded() && kickPlan.action == bahamut::world::WorldBackendSessionAction::LinkshellMemberKicked), "linkshell kick should route");
    BAHAMUT_REQUIRE((kickRepository.db.removeRequests.size() == 1 && kickRepository.db.removeRequests[0].characterId == 4300), "linkshell kick should remove named member");
}

TEST_CASE("World client session linkshell management requires an authorized rank", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 193);

    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Member");
    registry.SetSessionName(4400, "Bahamut Target");

    bahamut::ipc::ModifyLinkshell crest{
        4300, "Bahamut Shell", kModifyLinkshellCrestArg, "", 0x5678, 0
    };
    bahamut::ipc::LinkshellRankChange rank{
        4300, "Bahamut Host", "Bahamut Shell", bahamut::social::kLinkshellRankLeader
    };
    bahamut::ipc::LinkshellLeave kick{
        4300, true, "Bahamut Shell", "Bahamut Host"
    };
    bahamut::ipc::LinkshellInvite invite{ 4300, 4400, "Bahamut Shell" };

    const bahamut::world::WorldBackendSessionPlan crestPlan =
        registry.ApplyBackendModifyLinkshell(crest);
    const bahamut::world::WorldBackendSessionPlan rankPlan =
        registry.ApplyBackendLinkshellRankChange(rank);
    const bahamut::world::WorldBackendSessionPlan kickPlan =
        registry.ApplyBackendLinkshellLeave(kick);
    const bahamut::world::WorldBackendSessionPlan invitePlan =
        registry.ApplyBackendLinkshellInvite(invite);

    BAHAMUT_REQUIRE((!crestPlan.Succeeded() && crestPlan.error == bahamut::world::WorldBackendSessionError::InvalidPacket), "normal member should not change linkshell crest");
    BAHAMUT_REQUIRE((!rankPlan.Succeeded() && rankPlan.error == bahamut::world::WorldBackendSessionError::InvalidPacket), "normal member should not change linkshell rank");
    BAHAMUT_REQUIRE((!kickPlan.Succeeded() && kickPlan.error == bahamut::world::WorldBackendSessionError::InvalidPacket), "normal member should not kick linkshell members");
    BAHAMUT_REQUIRE((!invitePlan.Succeeded() && invitePlan.error == bahamut::world::WorldBackendSessionError::InvalidPacket), "normal member should not invite linkshell members");
    BAHAMUT_REQUIRE((repository.db.crestRequests.empty() && repository.db.rankRequests.empty() && repository.db.removeRequests.empty() && repository.db.addRequests.empty()), "authorization failures should not mutate linkshell state");
}

TEST_CASE("World client session linkshell repository failures leave session state unchanged", "[world][world-client-session]")
{
    bahamut::world::RouteTable routeTable = MakeRouteTable();

    bahamut::tests::harness::ScopedLinkshellFakeDatabase activeRepository;
    bahamut::tests::harness::AddLinkshell(
        activeRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    activeRepository.db.activeError = true;
    bahamut::world::WorldClientSessionRegistry activeRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(activeRegistry, routeTable, 4200, 193);

    bahamut::ipc::LinkshellChange active{ 4200, "Bahamut Shell" };

    bahamut::world::WorldBackendSessionPlan activePlan =
        activeRegistry.ApplyBackendLinkshellChange(active);
    const bahamut::world::WorldSession* activeSession =
        activeRegistry.GetZoneSession(4200);

    bahamut::tests::harness::ScopedLinkshellFakeDatabase crestRepository;
    bahamut::tests::harness::AddLinkshell(
        crestRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    crestRepository.db.crestError = true;
    bahamut::world::WorldClientSessionRegistry crestRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(crestRegistry, routeTable, 4200, 193);

    bahamut::ipc::ModifyLinkshell crest{ 4200, "Bahamut Shell", kModifyLinkshellCrestArg, "", 0x5678, 0 };

    bahamut::world::WorldBackendSessionPlan crestPlan =
        crestRegistry.ApplyBackendModifyLinkshell(crest);
    std::optional<bahamut::world::WorldLinkshellSnapshot> crestSnapshot =
        crestRegistry.GetLinkshellByName("Bahamut Shell");

    BAHAMUT_REQUIRE(!activePlan.Succeeded(), "active linkshell save failure should fail");
    BAHAMUT_REQUIRE(activePlan.error == bahamut::world::WorldBackendSessionError::RepositoryFailure, "active linkshell save failure should report repository failure");
    BAHAMUT_REQUIRE(activePlan.backendSends.empty(), "active linkshell save failure should not send projection packet");
    BAHAMUT_REQUIRE((activeSession != nullptr && activeSession->activeLinkshellName.empty()), "active linkshell save failure should not update session active name");
    BAHAMUT_REQUIRE((activeSession != nullptr && activeSession->activeLinkshellGroupId == 0), "active linkshell save failure should not update session active group");
    BAHAMUT_REQUIRE(!crestPlan.Succeeded(), "crest save failure should fail");
    BAHAMUT_REQUIRE(crestPlan.error == bahamut::world::WorldBackendSessionError::RepositoryFailure, "crest save failure should report repository failure");
    BAHAMUT_REQUIRE((crestPlan.backendSends.size() == 1 && AsMessage<bahamut::ipc::LinkshellResult>(crestPlan.backendSends[0]) != nullptr && AsMessage<bahamut::ipc::LinkshellResult>(crestPlan.backendSends[0])->result == 3), "crest save failure should send only failure result");
    BAHAMUT_REQUIRE((crestSnapshot.has_value() && crestSnapshot->crestIcon == 0x1234), "crest save failure should keep runtime crest unchanged");
}

TEST_CASE("World client session linkshell invite relation dispatches and reports failures", "[world][world-client-session]")
{
    bahamut::world::RouteTable routeTable = MakeRouteTable();

    bahamut::tests::harness::ScopedLinkshellFakeDatabase missingInviteeRepository;
    bahamut::tests::harness::AddLinkshell(
        missingInviteeRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry missingInviteeRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(missingInviteeRegistry, routeTable, 4200, 193);

    bahamut::ipc::LinkshellInvite inviteMissing{ 4200, 4300, "Bahamut Shell" };

    bahamut::world::WorldBackendSessionPlan missingInvitee =
        missingInviteeRegistry.ApplyBackendLinkshellInvite(inviteMissing);

    bahamut::tests::harness::ScopedLinkshellFakeDatabase alreadyMemberRepository;
    bahamut::tests::harness::AddLinkshell(
        alreadyMemberRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry alreadyMemberRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(alreadyMemberRegistry, routeTable, 4200, 193);
    StartZoneSession(alreadyMemberRegistry, routeTable, 4300, 193);
    alreadyMemberRegistry.SetSessionName(4300, "Bahamut Guest");

    bahamut::world::WorldBackendSessionPlan alreadyMember =
        alreadyMemberRegistry.ApplyBackendLinkshellInvite(inviteMissing);

    bahamut::tests::harness::ScopedLinkshellFakeDatabase fullRepository;
    std::vector<bahamut::world::LinkshellMemberRecord>   fullMembers;
    fullMembers.reserve(bahamut::social::kLinkshellMaxMembers);
    fullMembers.push_back(
        { 4200, 0x200, bahamut::social::kLinkshellRankMaster });
    for (std::size_t index = 1; index < bahamut::social::kLinkshellMaxMembers; ++index)
    {
        fullMembers.push_back(
            { static_cast<std::uint32_t>(5000 + index), 0x200, bahamut::social::kLinkshellRankMember });
    }
    bahamut::tests::harness::AddLinkshell(
        fullRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        std::move(fullMembers));
    bahamut::world::WorldClientSessionRegistry fullRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(fullRegistry, routeTable, 4200, 193);
    StartZoneSession(fullRegistry, routeTable, 4300, 193);

    bahamut::world::WorldBackendSessionPlan full =
        fullRegistry.ApplyBackendLinkshellInvite(inviteMissing);

    bahamut::tests::harness::ScopedLinkshellFakeDatabase successRepository;
    bahamut::tests::harness::AddLinkshell(
        successRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry successRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(successRegistry, routeTable, 4200, 193);
    StartZoneSession(successRegistry, routeTable, 4300, 193);
    successRegistry.SetSessionName(4200, "Bahamut Host");
    successRegistry.SetSessionName(4300, "Bahamut Guest");

    bahamut::world::WorldBackendSessionPlan success =
        successRegistry.ApplyBackendLinkshellInvite(inviteMissing);
    bahamut::world::WorldBackendSessionPlan pending =
        successRegistry.ApplyBackendLinkshellInvite(inviteMissing);

    // Outer packet fields stay little-endian; only the typed-Lua values are big-endian.
    const auto isSentInvite = [](const bahamut::world::WorldClientPacketSend& send)
    {
        return send.targetSessionId == 4200 &&
               HasOpcode(send.packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor3) &&
               ReadUInt16At(send.packet, 4) == 25151;
    };

    const auto sentMessage = std::find_if(success.clientPacketSends.begin(), success.clientPacketSends.end(), isSentInvite);

    const std::vector<std::uint8_t> expectedLua = {
        0x00, 0x00, 0x00, 0x00, 0x01, 0x05, 0x06, 0x00, 0x00, 0x10, 0xCC, 0x0F
    };
    BAHAMUT_REQUIRE(sentMessage != success.clientPacketSends.end(), "world invite message should exist");
    BAHAMUT_REQUIRE((sentMessage->packet.payload.size() >= 8 + expectedLua.size() && std::equal(expectedLua.begin(), expectedLua.end(), sentMessage->packet.payload.begin() + 8)), "world invite integer and actor payloads should be big-endian");

    BAHAMUT_REQUIRE((missingInvitee.Succeeded() && ContainsGameMessageTextId(missingInvitee.clientPacketSends, 4200, 30544)), "linkshell invite should report missing invitee to inviter");
    BAHAMUT_REQUIRE((alreadyMember.Succeeded() && ContainsGameMessageTextId(alreadyMember.clientPacketSends, 4200, 25282)), "linkshell invite should report already-member invitee");
    BAHAMUT_REQUIRE((full.Succeeded() && ContainsGameMessageTextId(full.clientPacketSends, 4200, 25158)), "linkshell invite should report full linkshell");
    BAHAMUT_REQUIRE((success.Succeeded() && success.action == bahamut::world::WorldBackendSessionAction::LinkshellInviteDispatched), "linkshell invite should create a relation");
    BAHAMUT_REQUIRE(CountOpcode(success.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2, "successful linkshell invite should send relation group headers to host and invitee");
    BAHAMUT_REQUIRE(CountOpcode(success.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 2, "successful linkshell invite should send relation init work values to host and invitee");
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(success.clientPacketSends, 4300, 25150) && ContainsGameMessageTextId(success.clientPacketSends, 4200, 25151)), "successful linkshell invite should send the offer messages");
    BAHAMUT_REQUIRE((pending.Succeeded() && ContainsGameMessageTextId(pending.clientPacketSends, 4200, 25196)), "linkshell invite should report an existing pending invite");
}

TEST_CASE("World client session linkshell invite by name resolves the invitee session", "[world][world-client-session]")
{
    bahamut::world::RouteTable routeTable = MakeRouteTable();

    const auto makeRegistry = [&](bahamut::tests::harness::ScopedLinkshellFakeDatabase& repository,
                                  std::vector<bahamut::world::LinkshellMemberRecord>    members)
    {
        bahamut::tests::harness::AddLinkshell(
            repository.db,
            { 0x200, "Bahamut Shell", 0x1234, 4200 },
            std::move(members));
        auto registry = std::make_unique<bahamut::world::WorldClientSessionRegistry>(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        StartZoneSession(*registry, routeTable, 4200, 193);
        StartZoneSession(*registry, routeTable, 4300, 193);
        registry->SetSessionName(4200, "Bahamut Host");
        registry->SetSessionName(4300, "Bahamut Guest");
        return registry;
    };
    const std::vector<bahamut::world::LinkshellMemberRecord> masterOnly = {
        { 4200, 0x200, bahamut::social::kLinkshellRankMaster }
    };
    // A repeat actor-form invite reports 25196 only when a relation already exists for that invitee.
    const auto hasPendingRelation = [](bahamut::world::WorldClientSessionRegistry& registry, std::uint32_t inviteeId)
    {
        bahamut::ipc::LinkshellInvite probe{ 4200, inviteeId, "Bahamut Shell" };
        return ContainsGameMessageTextId(registry.ApplyBackendLinkshellInvite(probe).clientPacketSends, 4200, 25196);
    };
    const auto byName = [](const char* name, std::uint32_t actorId = 0)
    {
        bahamut::ipc::LinkshellInvite invite;
        invite.sessionId   = 4200;
        invite.actorId     = actorId;
        invite.lsName      = "Bahamut Shell";
        invite.inviteeName = name;
        return invite;
    };

    // Online name: same relation and offer texts as the actor form.
    bahamut::tests::harness::ScopedLinkshellFakeDatabase onlineRepository;
    auto                                                 onlineRegistry = makeRegistry(onlineRepository, masterOnly);
    const auto                                           online         = onlineRegistry->ApplyBackendLinkshellInvite(byName("Bahamut Guest"));
    BAHAMUT_REQUIRE((online.Succeeded() && online.action == bahamut::world::WorldBackendSessionAction::LinkshellInviteDispatched), "invite by name should dispatch");
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(online.clientPacketSends, 4300, 25150) && ContainsGameMessageTextId(online.clientPacketSends, 4200, 25151)), "invite by name should send the offer texts to the resolved invitee and the inviter");
    BAHAMUT_REQUIRE(hasPendingRelation(*onlineRegistry, 4300), "invite by name should relate the inviter to the resolved session id");
    BAHAMUT_REQUIRE(CountOpcode(online.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2, "invite by name should send group headers to both sessions");

    // Unknown name: existing missing-invitee text and no relation.
    bahamut::tests::harness::ScopedLinkshellFakeDatabase unknownRepository;
    auto                                                 unknownRegistry = makeRegistry(unknownRepository, masterOnly);
    const auto                                           unknown         = unknownRegistry->ApplyBackendLinkshellInvite(byName("Nobody Here"));
    BAHAMUT_REQUIRE((unknown.Succeeded() && ContainsGameMessageTextId(unknown.clientPacketSends, 4200, 30544)), "invite by unknown name should report the missing invitee");
    BAHAMUT_REQUIRE((!hasPendingRelation(*unknownRegistry, 4300) && !ContainsGameMessageTextId(unknown.clientPacketSends, 4300, 25150)), "invite by unknown name should not create a relation");

    // Matching is exact, so a different case is unknown.
    bahamut::tests::harness::ScopedLinkshellFakeDatabase caseRepository;
    auto                                                 caseRegistry = makeRegistry(caseRepository, masterOnly);
    const auto                                           cased        = caseRegistry->ApplyBackendLinkshellInvite(byName("bahamut guest"));
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(cased.clientPacketSends, 4200, 30544) && !hasPendingRelation(*caseRegistry, 4300)), "invite by a differently cased name should be refused as unknown");

    // Existing member by name: already-member text.
    bahamut::tests::harness::ScopedLinkshellFakeDatabase memberRepository;
    auto                                                 memberRegistry = makeRegistry(
        memberRepository,
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    const auto member = memberRegistry->ApplyBackendLinkshellInvite(byName("Bahamut Guest"));
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(member.clientPacketSends, 4200, 25282) && !hasPendingRelation(*memberRegistry, 4300)), "invite by name of an existing member should report already-member");

    // A name wins over an actor id.
    bahamut::tests::harness::ScopedLinkshellFakeDatabase bothRepository;
    auto                                                 bothRegistry = makeRegistry(bothRepository, masterOnly);
    StartZoneSession(*bothRegistry, routeTable, 4400, 193);
    const auto both = bothRegistry->ApplyBackendLinkshellInvite(byName("Bahamut Guest", 4400));
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(both.clientPacketSends, 4300, 25150) && !ContainsGameMessageTextId(both.clientPacketSends, 4400, 25150) && hasPendingRelation(*bothRegistry, 4300) && !hasPendingRelation(*bothRegistry, 4400)), "a supplied name should win over an actor id");

    // Self by name flows through the existing checks, as the actor form does.
    bahamut::tests::harness::ScopedLinkshellFakeDatabase selfRepository;
    auto                                                 selfRegistry = makeRegistry(selfRepository, masterOnly);
    const auto                                           self         = selfRegistry->ApplyBackendLinkshellInvite(byName("Bahamut Host"));
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(self.clientPacketSends, 4200, 25282) && !hasPendingRelation(*selfRegistry, 4300)), "invite by the inviter's own name should hit the already-member check");

    // Management checks still apply to a resolved name.
    bahamut::tests::harness::ScopedLinkshellFakeDatabase rankRepository;
    auto                                                 rankRegistry = makeRegistry(
        rankRepository,
        { { 4200, 0x200, bahamut::social::kLinkshellRankMember } });
    const auto denied = rankRegistry->ApplyBackendLinkshellInvite(byName("Bahamut Guest"));
    BAHAMUT_REQUIRE((!denied.Succeeded() && !hasPendingRelation(*rankRegistry, 4300)), "a member without invite rights should be refused for a name invite");
}

TEST_CASE("World client session linkshell invite result accepts declines and cancels", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");

    bahamut::ipc::LinkshellInvite   invite{ 4200, 4300, "Bahamut Shell" };
    bahamut::ipc::GroupInviteResult accept{ 4300, bahamut::world::kLinkshellInviteRelationGroupType, 1 };

    bahamut::world::WorldBackendSessionPlan invitePlan =
        registry.ApplyBackendLinkshellInvite(invite);
    bahamut::world::WorldBackendSessionPlan acceptPlan =
        registry.ApplyBackendGroupInviteResult(accept);

    bahamut::tests::harness::ScopedLinkshellFakeDatabase declineRepository;
    bahamut::tests::harness::AddLinkshell(
        declineRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry declineRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(declineRegistry, routeTable, 4200, 193);
    StartZoneSession(declineRegistry, routeTable, 4300, 193);
    declineRegistry.SetSessionName(4200, "Bahamut Host");
    declineRegistry.SetSessionName(4300, "Bahamut Guest");
    bahamut::world::WorldBackendSessionPlan declineInvite =
        declineRegistry.ApplyBackendLinkshellInvite(invite);
    bahamut::ipc::GroupInviteResult         decline{ 4300, bahamut::world::kLinkshellInviteRelationGroupType, 0 };
    bahamut::world::WorldBackendSessionPlan declinePlan =
        declineRegistry.ApplyBackendGroupInviteResult(decline);

    bahamut::tests::harness::ScopedLinkshellFakeDatabase cancelRepository;
    bahamut::tests::harness::AddLinkshell(
        cancelRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry cancelRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(cancelRegistry, routeTable, 4200, 193);
    StartZoneSession(cancelRegistry, routeTable, 4300, 193);
    cancelRegistry.SetSessionName(4200, "Bahamut Host");
    cancelRegistry.SetSessionName(4300, "Bahamut Guest");
    bahamut::world::WorldBackendSessionPlan cancelInvite =
        cancelRegistry.ApplyBackendLinkshellInvite(invite);
    bahamut::ipc::LinkshellInviteCancel     cancel{ 4200 };
    bahamut::world::WorldBackendSessionPlan cancelPlan =
        cancelRegistry.ApplyBackendLinkshellInviteCancel(cancel);
    bahamut::world::WorldBackendSessionPlan cancelAgain =
        cancelRegistry.ApplyBackendLinkshellInviteCancel(cancel);

    BAHAMUT_REQUIRE((invitePlan.Succeeded() && acceptPlan.Succeeded()), "linkshell accept should follow a successful invite");
    BAHAMUT_REQUIRE(acceptPlan.action == bahamut::world::WorldBackendSessionAction::LinkshellInviteResultHandled, "linkshell accept should report invite result handled");
    BAHAMUT_REQUIRE((repository.db.addRequests.size() == 1 && repository.db.addRequests[0].linkshellId == 0x200 && repository.db.addRequests[0].characterId == 4300 && repository.db.addRequests[0].rank == bahamut::social::kLinkshellRankMember), "linkshell accept should add the invitee as a member");
    BAHAMUT_REQUIRE(CountOpcode(acceptPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2, "linkshell accept should replay linkshell rosters to online members");
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(acceptPlan.clientPacketSends, 4300, 25157) && ContainsGameMessageTextId(acceptPlan.clientPacketSends, 4200, 25284)), "linkshell accept should send sourced join messages");
    BAHAMUT_REQUIRE(CountOpcode(acceptPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::DeleteGroup) == 2, "linkshell accept should send relation delete packets");
    BAHAMUT_REQUIRE((declineInvite.Succeeded() && declinePlan.Succeeded()), "linkshell decline should follow a successful invite");
    BAHAMUT_REQUIRE(declineRepository.db.addRequests.empty(), "linkshell decline should not add the invitee");
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(declinePlan.clientPacketSends, 4300, 25189) && ContainsGameMessageTextId(declinePlan.clientPacketSends, 4200, 25190)), "linkshell decline should send sourced decline messages");
    BAHAMUT_REQUIRE(CountOpcode(declinePlan.clientPacketSends, bahamut::protocol::MapServerOpcode::DeleteGroup) == 2, "linkshell decline should send relation delete packets");
    BAHAMUT_REQUIRE((cancelInvite.Succeeded() && cancelPlan.Succeeded()), "linkshell cancel should follow a successful invite");
    BAHAMUT_REQUIRE(cancelPlan.action == bahamut::world::WorldBackendSessionAction::LinkshellInviteCanceled, "linkshell cancel should report cancel action");
    BAHAMUT_REQUIRE((ContainsGameMessageTextId(cancelPlan.clientPacketSends, 4200, 25191) && ContainsGameMessageTextId(cancelPlan.clientPacketSends, 4300, 25192)), "linkshell cancel should send sourced cancel messages");
    BAHAMUT_REQUIRE(CountOpcode(cancelPlan.clientPacketSends, bahamut::protocol::MapServerOpcode::DeleteGroup) == 2, "linkshell cancel should delete the relation on both clients");
    BAHAMUT_REQUIRE((!cancelAgain.Succeeded() && cancelAgain.error == bahamut::world::WorldBackendSessionError::InvalidPacket), "linkshell cancel should clear the pending relation");
}

TEST_CASE("World client session linkshell invite answer frees both sides for new invites", "[world][world-client-session]")
{
    bahamut::world::RouteTable routeTable = MakeRouteTable();

    // 1 accepts and 0 declines.
    for (const std::uint32_t resultCode : { 1U, 0U })
    {
        bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
        bahamut::tests::harness::AddLinkshell(
            repository.db,
            { 0x200, "Bahamut Shell", 0x1234, 4200 },
            { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
        bahamut::tests::harness::AddLinkshell(
            repository.db,
            { 0x201, "Other Shell", 0x1234, 4400 },
            { { 4400, 0x201, bahamut::social::kLinkshellRankMaster } });
        bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        for (const std::uint32_t sessionId : { 4200U, 4300U, 4400U, 4500U })
        {
            StartZoneSession(registry, routeTable, sessionId, 193);
        }
        registry.SetSessionName(4200, "Bahamut Host");
        registry.SetSessionName(4300, "Bahamut Guest");
        registry.SetSessionName(4400, "Other Host");
        registry.SetSessionName(4500, "Second Guest");

        const bahamut::ipc::LinkshellInvite   invite{ 4200, 4300, "Bahamut Shell" };
        const bahamut::ipc::GroupInviteResult answer{ 4300, bahamut::world::kLinkshellInviteRelationGroupType, resultCode };
        const bahamut::ipc::LinkshellInvite   inviteeAgain{ 4400, 4300, "Other Shell" };
        const bahamut::ipc::LinkshellInvite   inviterAgain{ 4200, 4500, "Bahamut Shell" };

        bahamut::world::WorldBackendSessionPlan invitePlan       = registry.ApplyBackendLinkshellInvite(invite);
        bahamut::world::WorldBackendSessionPlan answerPlan       = registry.ApplyBackendGroupInviteResult(answer);
        bahamut::world::WorldBackendSessionPlan inviteeAgainPlan = registry.ApplyBackendLinkshellInvite(inviteeAgain);
        bahamut::world::WorldBackendSessionPlan inviterAgainPlan = registry.ApplyBackendLinkshellInvite(inviterAgain);

        BAHAMUT_REQUIRE((invitePlan.Succeeded() && answerPlan.Succeeded()), "linkshell invite answer setup should succeed");
        BAHAMUT_REQUIRE((inviteeAgainPlan.Succeeded() && ContainsGameMessageTextId(inviteeAgainPlan.clientPacketSends, 4300, 25150) && !ContainsGameMessageTextId(inviteeAgainPlan.clientPacketSends, 4400, 25196)), "an answered invitee should accept an invite to another shell");
        BAHAMUT_REQUIRE((inviterAgainPlan.Succeeded() && ContainsGameMessageTextId(inviterAgainPlan.clientPacketSends, 4500, 25150) && !ContainsGameMessageTextId(inviterAgainPlan.clientPacketSends, 4200, 25196)), "an answered inviter should invite another player");
    }
}

TEST_CASE("World client session linkshell invitee disconnect revokes the pending relation", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");

    bahamut::ipc::LinkshellInvite                 invite{ 4200, 4300, "Bahamut Shell" };
    const bahamut::world::WorldBackendSessionPlan invitePlan =
        registry.ApplyBackendLinkshellInvite(invite);
    const bahamut::world::WorldBackendSessionPlan disconnectPlan =
        registry.ApplyClientDisconnect(4300);
    REQUIRE(registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(disconnectPlan)), routeTable).Succeeded());
    REQUIRE(registry.GetRetiringMapOwner(4300) == nullptr);
    StartZoneSession(registry, routeTable, 4300, 193);
    registry.SetSessionName(4300, "Bahamut Guest");
    bahamut::ipc::GroupInviteResult accept{
        4300, bahamut::world::kLinkshellInviteRelationGroupType, 1
    };
    const bahamut::world::WorldBackendSessionPlan acceptPlan =
        registry.ApplyBackendGroupInviteResult(accept);

    BAHAMUT_REQUIRE(invitePlan.Succeeded(), "linkshell invite should establish pending relation");
    BAHAMUT_REQUIRE(disconnectPlan.Succeeded(), "linkshell invitee disconnect should succeed");
    BAHAMUT_REQUIRE((!acceptPlan.Succeeded() && acceptPlan.error == bahamut::world::WorldBackendSessionError::InvalidPacket), "disconnected invitee should not retain pending relation authority");
    BAHAMUT_REQUIRE(repository.db.addRequests.empty(), "disconnected invitee should not gain membership from stale acceptance");
}

TEST_CASE("World client session login replay sends party and linkshell state then forwards login", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });

    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    JoinParty(registry, 4200, 4300);
    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");

    bahamut::ipc::LinkshellChange               active{ 4200, "Bahamut Shell" };
    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "login replay setup packets should build");

    bahamut::world::WorldBackendSessionPlan activePlan =
        registry.ApplyBackendLinkshellChange(active);
    BAHAMUT_REQUIRE(activePlan.Succeeded(), "login replay active linkshell setup should succeed");

    bahamut::world::WorldLoginReplayPlan replay =
        registry.BuildLoginReplayPlan(4200, *login);

    BAHAMUT_REQUIRE(replay.Succeeded(), "login replay should succeed");
    BAHAMUT_REQUIRE(replay.backendSends.size() == 3, "login replay should party-sync, forward login, and restore crest");

    const bahamut::ipc::PartySync*              partySync      = AsMessage<bahamut::ipc::PartySync>(replay.backendSends[0]);
    std::optional<bahamut::protocol::SubPacket> forwardedLogin = ParseRelayedPacket(replay.backendSends[1]);

    BAHAMUT_REQUIRE((partySync != nullptr && partySync->ownerActorId == 4200 && partySync->memberActorIds.size() == 2), "login replay should send party sync before forwarding login");
    BAHAMUT_REQUIRE((forwardedLogin.has_value() && forwardedLogin->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login)), "login replay should forward original login after sync");
    BAHAMUT_REQUIRE(CountOpcode(replay.clientPacketSends, bahamut::protocol::MapServerOpcode::SendMessage) == 1, "login replay should send the configured message");
    BAHAMUT_REQUIRE(LoginReplayMessageMatches(replay.clientPacketSends, 0, 4200, "Welcome to Bahamut!"), "login replay should substitute the server name in the default message");
    BAHAMUT_REQUIRE(CountOpcode(replay.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 3, "login replay should send party and loaded linkshell rosters");
    BAHAMUT_REQUIRE((HasOpcode(replay.clientPacketSends[1].packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt32At(replay.clientPacketSends[1].packet, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY), "login replay should send the party roster after login messages");
    BAHAMUT_REQUIRE(HasOpcode(replay.clientPacketSends.back().packet, bahamut::protocol::MapServerOpcode::Unknown0x18A), "login replay should end client replay with active linkshell projection");
    BAHAMUT_REQUIRE(ReadUInt64At(replay.clientPacketSends.back().packet, 0x00) != 0, "login replay should preserve known active linkshell group");
}

// The lobby writes the shared linkshell membership at creation; login loads it
// like any other membership.
TEST_CASE("World client session login replay loads shared linkshell membership", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x300, "Bahamut", 0, 0 },
        { { 4200, 0x300, bahamut::social::kLinkshellRankMember } });

    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    registry.SetSessionName(4200, "New Adventurer");

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "shared linkshell login packet should build");

    const bahamut::world::WorldLoginReplayPlan replay =
        registry.BuildLoginReplayPlan(4200, *login);
    const std::optional<bahamut::world::WorldLinkshellSnapshot> shell =
        registry.GetLinkshellByName("Bahamut");

    BAHAMUT_REQUIRE(replay.Succeeded(), "first login should load the shared linkshell membership");
    BAHAMUT_REQUIRE((shell.has_value() && shell->masterCharacterId == 0), "shared linkshell should retain service ownership");
    BAHAMUT_REQUIRE((shell.has_value() && shell->members.size() == 1 && shell->members[0].characterId == 4200 && shell->members[0].rank == bahamut::social::kLinkshellRankMember), "first login should load normal shared linkshell membership");
    BAHAMUT_REQUIRE(CountOpcode(replay.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 1, "first login should project the shared linkshell roster");
}

TEST_CASE("World client session login replay uses the configured login messages", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "login messages override login replay setup packets should build");

    const std::string originalName    = bahamut::settings::Get<std::string>("main.SERVER_NAME");
    const std::string originalMessage = bahamut::settings::Get<std::string>("main.SERVER_MESSAGE");
    bahamut::settings::Set("main.SERVER_NAME", std::string("Test World"));
    bahamut::settings::Set("main.SERVER_MESSAGE", std::string("Hello {SERVER_NAME}, enjoy {SERVER_NAME}!\r\n\r\nLast line\n"));
    const auto replay = registry.BuildLoginReplayPlan(4200, *login);
    bahamut::settings::Set("main.SERVER_MESSAGE", std::string());
    const auto emptyReplay = registry.BuildLoginReplayPlan(4200, *login);
    bahamut::settings::Set("main.SERVER_MESSAGE", std::string(600, 'x') + "\nAfter long line");
    const auto longReplay = registry.BuildLoginReplayPlan(4200, *login);

    // Restore process-global settings before assertions can return early.
    bahamut::settings::Set("main.SERVER_NAME", originalName);
    bahamut::settings::Set("main.SERVER_MESSAGE", originalMessage);

    BAHAMUT_REQUIRE(replay.Succeeded(), "configured login replay should succeed");
    BAHAMUT_REQUIRE(CountOpcode(replay.clientPacketSends, bahamut::protocol::MapServerOpcode::SendMessage) == 2, "login should send only the two configured nonempty lines");
    BAHAMUT_REQUIRE(LoginReplayMessageMatches(replay.clientPacketSends, 0, 4200, "Hello Test World, enjoy Test World!"), "custom wording should replace every server-name token");
    BAHAMUT_REQUIRE(LoginReplayMessageMatches(replay.clientPacketSends, 1, 4200, "Last line"), "CRLF and blank lines should not alter the last announcement line");
    BAHAMUT_REQUIRE((emptyReplay.Succeeded() && CountOpcode(emptyReplay.clientPacketSends, bahamut::protocol::MapServerOpcode::SendMessage) == 0), "an empty message should suppress all login announcements");
    BAHAMUT_REQUIRE(HasOpcode(emptyReplay.clientPacketSends.back().packet, bahamut::protocol::MapServerOpcode::Unknown0x18A), "suppressing announcements should preserve the remaining login replay");
    BAHAMUT_REQUIRE((longReplay.Succeeded() && CountOpcode(longReplay.clientPacketSends, bahamut::protocol::MapServerOpcode::SendMessage) == 2), "a custom message should not gain an automatic greeting");
    BAHAMUT_REQUIRE(LoginReplayMessageMatches(longReplay.clientPacketSends, 0, 4200, std::string(512, 'x')), "announcement lines should retain the packet's 512-byte limit");
    BAHAMUT_REQUIRE(LoginReplayMessageMatches(longReplay.clientPacketSends, 1, 4200, "After long line"), "login should send the line after a truncated announcement");
}

TEST_CASE("World client session login replay sends the retainer group between party and linkshell", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase linkshellRepository;
    bahamut::tests::harness::AddLinkshell(
        linkshellRepository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember } });
    linkshellRepository.db.onSelect(
        std::string(bahamut::world::kLoadWorldRetainersSql),
        kRetainerColumns,
        { MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50),
          MakeRetainerRow(0x102, "Wardhand", 3001101, 4, 0x1235, 5, 51) });

    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{},
        bahamut::world::WorldClientSessionRegistry::WithRetainerManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    JoinParty(registry, 4200, 4300);
    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Bahamut Guest");
    registry.SetSessionActiveLinkshellState(4200, "Bahamut Shell");

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "retainer replay login packet should build");

    bahamut::world::WorldLoginReplayPlan replay =
        registry.BuildLoginReplayPlan(4200, *login);
    BAHAMUT_REQUIRE(replay.Succeeded(), "retainer login replay should succeed");
    BAHAMUT_REQUIRE(replay.backendSends.size() == 3, "retainer login replay should party-sync, forward login, then send the active crest");
    BAHAMUT_REQUIRE(replay.clientPacketSends.size() == 20, "retainer login replay should emit login messages, party, retainer, linkshell, and active packets");

    const bahamut::ipc::PartySync*              partySync      = AsMessage<bahamut::ipc::PartySync>(replay.backendSends[0]);
    std::optional<bahamut::protocol::SubPacket> forwardedLogin = ParseRelayedPacket(replay.backendSends[1]);
    const bahamut::ipc::LinkshellPlate*         activePlate    = AsMessage<bahamut::ipc::LinkshellPlate>(replay.backendSends[2]);

    BAHAMUT_REQUIRE(registry.GetLinkshellByName("Bahamut Shell").has_value(), "retainer replay should retain the loaded linkshell identity");
    const bahamut::world::WorldClientPacketSend& partyHeader     = replay.clientPacketSends[1];
    const bahamut::world::WorldClientPacketSend& retainerHeader  = replay.clientPacketSends[11];
    const bahamut::world::WorldClientPacketSend& retainerMembers = replay.clientPacketSends[13];
    const bahamut::world::WorldClientPacketSend& linkshellHeader = replay.clientPacketSends[15];
    const bahamut::world::WorldClientPacketSend& activeLinkshell = replay.clientPacketSends.back();
    const auto                                   retainerGroupId = ReadUInt64At(retainerHeader.packet, 0x18);

    BAHAMUT_REQUIRE((partySync != nullptr && partySync->ownerActorId == 4200), "retainer login replay should preserve party sync before forwarded login");
    BAHAMUT_REQUIRE((forwardedLogin.has_value() && forwardedLogin->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login)), "retainer login replay should forward original login after world replay work");
    BAHAMUT_REQUIRE(LoginReplayMessageMatches(replay.clientPacketSends, 0, 4200, "Welcome to Bahamut!"), "retainer login replay should still start with login messages");
    BAHAMUT_REQUIRE((HasOpcode(partyHeader.packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt32At(partyHeader.packet, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY), "retainer login replay should send party group header after login messages");
    BAHAMUT_REQUIRE((HasOpcode(retainerHeader.packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt32At(retainerHeader.packet, 0x30) == bahamut::world::kRetainerGroupType), "retainer login replay should send retainer group header after party");
    BAHAMUT_REQUIRE(ReadUInt32At(retainerHeader.packet, 0x74) == 3, "retainer login replay should count two retainers plus owner");
    BAHAMUT_REQUIRE((retainerGroupId.has_value() && *retainerGroupId + 1 == registry.GetLinkshellByName("Bahamut Shell")->groupId), "retainer login replay should allocate after the party invite relation and before the linkshell");
    BAHAMUT_REQUIRE((ReadUInt32At(retainerMembers.packet, 0x10) == 0xE0000101 && ReadUInt32At(retainerMembers.packet, 0x10 + 0x30) == 0xE0000102 && ReadUInt32At(retainerMembers.packet, 0x10 + (2 * 0x30)) == 4200), "retainer login replay should list retainers first and owner last");
    BAHAMUT_REQUIRE(PayloadMatchesString(retainerMembers.packet, 0x10 + 0x0E, "Bellkeep"), "retainer login replay should write retainer member name");
    BAHAMUT_REQUIRE((HasOpcode(linkshellHeader.packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt32At(linkshellHeader.packet, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL), "retainer login replay should send linkshell group after retainer group");
    BAHAMUT_REQUIRE(ReadUInt64At(linkshellHeader.packet, 0x18) == registry.GetLinkshellByName("Bahamut Shell")->groupId, "retainer login replay should keep shared group ids unique across retainer and linkshell");
    BAHAMUT_REQUIRE((HasOpcode(activeLinkshell.packet, bahamut::protocol::MapServerOpcode::Unknown0x18A) && ReadUInt64At(activeLinkshell.packet, 0x00) == registry.GetLinkshellByName("Bahamut Shell")->groupId), "retainer login replay should set active linkshell after linkshell roster");
    BAHAMUT_REQUIRE((activePlate != nullptr && activePlate->sessionId == 4200 && activePlate->crestIcon == 0x1234), "login replay should send the map the active crest after the forwarded login");
    BAHAMUT_REQUIRE(RetainerGroupQueryCount(linkshellRepository.db, 4200) == 1, "retainer login replay should load the session retainer group once");
}

TEST_CASE("World client session retainer roster change reloads and publishes the group", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    repository.db.onSelect(
        std::string(bahamut::world::kLoadWorldRetainersSql),
        kRetainerColumns,
        { MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50) });

    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithRetainerManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    registry.SetSessionName(4200, "Bahamut Host");

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "roster refresh login packet should build");
    bahamut::world::WorldLoginReplayPlan replay = registry.BuildLoginReplayPlan(4200, *login);
    BAHAMUT_REQUIRE(replay.Succeeded(), "roster refresh login replay should succeed");
    const auto replayHeader = std::find_if(replay.clientPacketSends.begin(), replay.clientPacketSends.end(), [](const bahamut::world::WorldClientPacketSend& send)
                                           {
                                               return HasOpcode(send.packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt32At(send.packet, 0x30) == bahamut::world::kRetainerGroupType;
                                           });
    BAHAMUT_REQUIRE((replayHeader != replay.clientPacketSends.end() && ReadUInt32At(replayHeader->packet, 0x74) == 2), "roster refresh login replay should list one retainer plus the owner");
    const auto groupId = ReadUInt64At(replayHeader->packet, 0x18);

    const auto refresh = [&](std::vector<bahamut::db::testing::Row> rows)
    {
        repository.db.onSelect(std::string(bahamut::world::kLoadWorldRetainersSql), kRetainerColumns, std::move(rows));
        return registry.ApplyBackendRetainerRosterChanged(bahamut::ipc::RetainerRosterChanged{ 4200 });
    };

    // A hire adds a row: the cached group is reloaded and published under the same group id.
    bahamut::world::WorldBackendSessionPlan hired =
        refresh({ MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50), MakeRetainerRow(0x102, "Mirasol", 3001102, 0, 0x1234, 0, 1) });
    BAHAMUT_REQUIRE((hired.Succeeded() && hired.sessionId == 4200 && hired.clientPacketSends.size() == 4), "a hire refresh should publish the group header, begin, members and end");
    const bahamut::world::WorldClientPacketSend& hiredHeader  = hired.clientPacketSends[0];
    const bahamut::world::WorldClientPacketSend& hiredMembers = hired.clientPacketSends[2];
    BAHAMUT_REQUIRE((hiredHeader.targetSessionId == 4200 && HasOpcode(hiredHeader.packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt64At(hiredHeader.packet, 0x18) == groupId && ReadUInt32At(hiredHeader.packet, 0x74) == 3), "a hire refresh should republish the same group with the new member count");
    BAHAMUT_REQUIRE((ReadUInt32At(hiredMembers.packet, 0x10 + 0x30) == 0xE0000102 && PayloadMatchesString(hiredMembers.packet, 0x10 + 0x30 + 0x0E, "Mirasol")), "a hire refresh should list the new retainer");

    // A release removes rows: the group shrinks to the owner alone.
    bahamut::world::WorldBackendSessionPlan released = refresh({});
    BAHAMUT_REQUIRE((released.Succeeded() && released.clientPacketSends.size() == 4 && ReadUInt64At(released.clientPacketSends[0].packet, 0x18) == groupId && ReadUInt32At(released.clientPacketSends[0].packet, 0x74) == 1), "a release refresh should publish the owner-only group");

    BAHAMUT_REQUIRE(!registry.ApplyBackendRetainerRosterChanged(bahamut::ipc::RetainerRosterChanged{ 9999 }).Succeeded(), "a refresh for an unknown session should be refused");

    // A hire saves, the client disconnects before the notification arrives,
    // and the next login must list the new retainer from a fresh load.
    repository.db.onSelect(
        std::string(bahamut::world::kLoadWorldRetainersSql),
        kRetainerColumns,
        { MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50), MakeRetainerRow(0x102, "Mirasol", 3001102, 0, 0x1234, 0, 1) });
    const auto disconnect = registry.ApplyClientDisconnect(4200);
    BAHAMUT_REQUIRE(disconnect.Succeeded(), "roster refresh disconnect should succeed");
    REQUIRE(registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(disconnect)), routeTable).Succeeded());
    StartZoneSession(registry, routeTable, 4200, 193);
    registry.SetSessionName(4200, "Bahamut Host");
    bahamut::world::WorldLoginReplayPlan relogin       = registry.BuildLoginReplayPlan(4200, *login);
    const auto                           reloginHeader = std::find_if(relogin.clientPacketSends.begin(), relogin.clientPacketSends.end(), [](const bahamut::world::WorldClientPacketSend& send)
                                                                      {
                                                return HasOpcode(send.packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt32At(send.packet, 0x30) == bahamut::world::kRetainerGroupType;
                                                                      });
    BAHAMUT_REQUIRE((relogin.Succeeded() && reloginHeader != relogin.clientPacketSends.end() && ReadUInt32At(reloginHeader->packet, 0x74) == 3), "a login after a missed refresh should list the saved retainer");
}

TEST_CASE("World client session login replay sends a singleton party sync then forwards login", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::world::WorldPartySnapshot> party =
        registry.GetPartySnapshot(4200);
    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE((party.has_value() && login.has_value()), "singleton login replay setup should build");

    bahamut::world::WorldLoginReplayPlan replay =
        registry.BuildLoginReplayPlan(4200, *login);
    BAHAMUT_REQUIRE(replay.Succeeded(), "singleton login replay should succeed");
    BAHAMUT_REQUIRE(replay.backendSends.size() == 2, "singleton login replay without linkshell manager should party-sync and forward login");

    const bahamut::ipc::PartySync*              partySync      = AsMessage<bahamut::ipc::PartySync>(replay.backendSends[0]);
    std::optional<bahamut::protocol::SubPacket> forwardedLogin = ParseRelayedPacket(replay.backendSends[1]);

    BAHAMUT_REQUIRE((partySync != nullptr && partySync->partyGroupId == party->groupId && partySync->ownerActorId == 4200 && partySync->memberActorIds == std::vector<std::uint32_t>{ 4200 }), "singleton login replay should sync world party state to map");
    BAHAMUT_REQUIRE((replay.backendSends[0].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "singleton party sync should target the current map route");
    BAHAMUT_REQUIRE((forwardedLogin.has_value() && forwardedLogin->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login)), "singleton login replay should forward original login after party sync");
    BAHAMUT_REQUIRE(CountOpcode(replay.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 0, "singleton login replay should not send a client-side placeholder roster");
}

TEST_CASE("World client session login replay clears an unknown active linkshell", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster } });

    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "unknown-active login packet should build");

    registry.SetSessionActiveLinkshellState(4200, "Missing Shell", 0x8000000000000001ULL);
    repository.db.activeError = true;
    const bahamut::world::WorldLoginReplayPlan failedReplay =
        registry.BuildLoginReplayPlan(4200, *login);
    const std::optional<bahamut::world::WorldLinkshellSnapshot> linkshell =
        registry.GetLinkshellByName("Bahamut Shell");
    const bool failedReplayDidNotRetainToken =
        linkshell.has_value() &&
        !registry.GetPlayerLinkshellEntryToken(4200, linkshell->groupId).has_value() &&
        !registry.GetPlayerLinkshellMembershipGeneration(4200, linkshell->groupId).has_value();
    repository.db.activeError = false;
    BAHAMUT_REQUIRE((!failedReplay.Succeeded() && failedReplay.error == bahamut::world::WorldLoginReplayError::RepositoryFailure), "unknown-active login replay should report active clear failure");
    BAHAMUT_REQUIRE(failedReplayDidNotRetainToken, "failed login replay should not retain an undispatched linkshell token or generation");

    bahamut::world::WorldLoginReplayPlan replay =
        registry.BuildLoginReplayPlan(4200, *login);
    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);

    BAHAMUT_REQUIRE(replay.Succeeded(), "unknown-active login replay should clear active state");
    BAHAMUT_REQUIRE((!repository.db.activeRequests.empty() && repository.db.activeRequests.back().characterId == 4200 && repository.db.activeRequests.back().name.empty()), "unknown-active login replay should persist active linkshell clear");
    BAHAMUT_REQUIRE((session != nullptr && session->activeLinkshellName.empty() && session->activeLinkshellGroupId == 0), "unknown-active login replay should clear runtime active linkshell");
    BAHAMUT_REQUIRE((!replay.clientPacketSends.empty() && HasOpcode(replay.clientPacketSends.back().packet, bahamut::protocol::MapServerOpcode::Unknown0x18A) && ReadUInt64At(replay.clientPacketSends.back().packet, 0x00) == 0), "unknown-active login replay should send inactive linkshell projection");
}

TEST_CASE("World client session player linkshell chat uses the emitted tokens", "[world][world-client-session]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember },
          { 4400, 0x200, bahamut::social::kLinkshellRankMember } });

    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 184);
    StartZoneSession(registry, routeTable, 4500, 193);

    registry.SetSessionName(4200, "Bahamut Host");
    registry.SetSessionName(4300, "Same Zone");
    registry.SetSessionName(4400, "Cross Zone");
    registry.SetSessionName(4500, "Nonmember");
    registry.SetSessionActiveLinkshellState(4200, "Bahamut Shell");
    const std::optional<bahamut::protocol::SubPacket> chatSessionFrame =
        MakeSessionIdSubPacket(4400);
    BAHAMUT_REQUIRE(chatSessionFrame.has_value(), "player-linkshell chat sibling session-ID frame should build");
    const bahamut::world::WorldClientSessionPlan chatSessionFramePlan = registry.ApplySessionId(
        *chatSessionFrame,
        bahamut::protocol::ConnectionType::Chat,
        0,
        routeTable);
    BAHAMUT_REQUIRE(chatSessionFramePlan.Succeeded(), "player-linkshell chat sibling session-ID frame should succeed");
    JoinParty(registry, 4200, 4500);
    const auto partyTeardown = registry.ApplyBackendPartyLeave({ 4500, false });
    BAHAMUT_REQUIRE(partyTeardown.Succeeded(), "player-linkshell chat fixture should leave a singleton party token");
    const bahamut::world::WorldClientPacketSend* singletonPartyHeader =
        FindClientSend(
            partyTeardown.clientPacketSends,
            4200,
            bahamut::protocol::MapServerOpcode::GroupHeader);
    const std::optional<std::uint32_t> singletonPartyToken =
        singletonPartyHeader == nullptr
            ? std::nullopt
            : bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(
                  singletonPartyHeader->packet);

    const auto login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
        4200,
        std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "player-linkshell chat login packet should build");

    std::unordered_map<std::uint32_t, std::uint32_t> emittedLinkshellTokens;
    for (std::uint32_t sessionId : { 4200U, 4300U, 4400U, 4500U })
    {
        bahamut::protocol::SubPacket sessionLogin = *login;
        sessionLogin.header.sourceId              = sessionId;
        sessionLogin.header.targetId              = sessionId;
        const auto replay                         = registry.BuildLoginReplayPlan(sessionId, sessionLogin);
        BAHAMUT_REQUIRE(replay.Succeeded(), "player-linkshell roster replay should succeed");

        const auto header = std::find_if(
            replay.clientPacketSends.begin(),
            replay.clientPacketSends.end(),
            [](const bahamut::world::WorldClientPacketSend& send)
            {
                return HasOpcode(send.packet, bahamut::protocol::MapServerOpcode::GroupHeader) &&
                       ReadUInt32At(send.packet, 0x30) ==
                           bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL;
            });
        if (sessionId != 4500)
        {
            const std::optional<std::uint32_t> emittedToken =
                header == replay.clientPacketSends.end()
                    ? std::nullopt
                    : bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(
                          header->packet);
            BAHAMUT_REQUIRE(emittedToken.has_value(), "member login replay should emit a player-linkshell GroupHeader");
            emittedLinkshellTokens[sessionId] = *emittedToken;
        }
        else
        {
            BAHAMUT_REQUIRE(header == replay.clientPacketSends.end(), "nonmember login replay should not emit a player-linkshell GroupHeader");
        }
    }

    const std::optional<bahamut::world::WorldLinkshellSnapshot> linkshell =
        registry.GetLinkshellByName("Bahamut Shell");
    BAHAMUT_REQUIRE(linkshell.has_value(), "selected player linkshell should exist");

    const std::optional<std::uint32_t> senderToken =
        registry.GetPlayerLinkshellEntryToken(4200, linkshell->groupId);
    const std::optional<std::uint32_t> sameZoneToken =
        registry.GetPlayerLinkshellEntryToken(4300, linkshell->groupId);
    const std::optional<std::uint32_t> crossZoneToken =
        registry.GetPlayerLinkshellEntryToken(4400, linkshell->groupId);
    const std::optional<std::uint32_t> nonmemberToken =
        registry.GetPlayerLinkshellEntryToken(4500, linkshell->groupId);
    BAHAMUT_REQUIRE((senderToken.has_value() && sameZoneToken.has_value() && crossZoneToken.has_value() && !nonmemberToken.has_value()), "members should retain a player-linkshell GroupHeader token");
    BAHAMUT_REQUIRE((*senderToken == emittedLinkshellTokens[4200] && *sameZoneToken == emittedLinkshellTokens[4300] && *crossZoneToken == emittedLinkshellTokens[4400]), "each retained token should equal the token in that recipient's emitted GroupHeader");

    const bahamut::world::WorldSession*                     senderSession = registry.GetZoneSession(4200);
    const std::optional<bahamut::world::WorldPartySnapshot> senderParty =
        registry.GetPartySnapshot(4200);
    BAHAMUT_REQUIRE((senderSession != nullptr && senderParty.has_value() && senderParty->memberActorIds.size() == 1 && singletonPartyToken.has_value() && singletonPartyToken != senderToken && !senderSession->partyEntryToken.has_value()), "singleton party state should hold no chat token, and its header should not share the linkshell token");

    std::string utf8Message = "linkshell ";
    utf8Message.append("\xE3\x81\x82", 3);
    const bahamut::protocol::world::SelectedGroupChatMessagePacket packet{
        *senderToken,
        utf8Message,
        {}
    };

    registry.SetSessionActiveLinkshellState(4200, "Missing Shell", 0xDEAD);
    const auto missingSelected = registry.BuildSelectedGroupChatPlan(4200, packet);
    registry.SetSessionActiveLinkshellState(4200, "Bahamut Shell", linkshell->groupId);
    registry.SetSessionActiveLinkshellState(4500, "Bahamut Shell", linkshell->groupId);
    const auto nonmember = registry.BuildSelectedGroupChatPlan(4500, packet);

    const auto relayed = registry.BuildSelectedGroupChatPlan(4200, packet);
    BAHAMUT_REQUIRE((!missingSelected.Succeeded() && missingSelected.clientPacketSends.empty()), "player-linkshell chat should require the selected linkshell to exist");
    BAHAMUT_REQUIRE((!nonmember.Succeeded() && nonmember.clientPacketSends.empty()), "a nonmember should not send to the selected player linkshell");
    BAHAMUT_REQUIRE((relayed.Succeeded() && relayed.action == bahamut::world::WorldBackendSessionAction::PlayerLinkshellChatRelayed), "player-linkshell chat should relay without configuration");
    BAHAMUT_REQUIRE(relayed.clientPacketSends.size() == 2, "player-linkshell chat should target members without sender echo or nonmember delivery");

    const auto checkRecipient = [&](const bahamut::world::WorldClientPacketSend& send)
    {
        const std::optional<std::uint32_t> token =
            registry.GetPlayerLinkshellEntryToken(send.targetSessionId, linkshell->groupId);
        const std::optional<std::uint64_t> membershipGeneration =
            registry.GetPlayerLinkshellMembershipGeneration(
                send.targetSessionId,
                linkshell->groupId);
        return token.has_value() && membershipGeneration.has_value() &&
               send.targetSessionId != 4200 &&
               send.targetSessionId != 4500 &&
               send.targetChannel == bahamut::world::WorldClientChannel::Zone &&
               send.selectedGroupAuthorization.has_value() &&
               send.selectedGroupAuthorization->kind ==
                   bahamut::world::WorldClientPacketSend::SelectedGroupAuthorization::Kind::PlayerLinkshell &&
               send.selectedGroupAuthorization->groupId == linkshell->groupId &&
               send.selectedGroupAuthorization->membershipGeneration ==
                   *membershipGeneration &&
               send.selectedGroupAuthorization->entryToken == *token &&
               send.selectedGroupAuthorization->targetSessionId == send.targetSessionId &&
               send.selectedGroupAuthorization->targetChannel == send.targetChannel &&
               send.packet.GameOpcode() == 0x0003 &&
               send.packet.header.sourceId == 4200 &&
               ReadUInt32At(send.packet, 0x20) == 5 &&
               PayloadMatchesString(send.packet, 0x00, "Bahamut Host") &&
               PayloadMatchesString(send.packet, 0x24, utf8Message);
    };
    BAHAMUT_REQUIRE(std::all_of(relayed.clientPacketSends.begin(), relayed.clientPacketSends.end(), checkRecipient), "player-linkshell relay should preserve each recipient's opaque token and UTF-8 bytes");

    const bahamut::protocol::world::SelectedGroupChatMessagePacket unknownToken{
        *senderToken ^ 0xFFFFFFFFU,
        "unknown token",
        {}
    };
    const auto unknown = registry.BuildSelectedGroupChatPlan(4200, unknownToken);

    const auto crossZoneSend = std::find_if(
        relayed.clientPacketSends.begin(),
        relayed.clientPacketSends.end(),
        [](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == 4400;
        });
    const auto sameZoneSend = std::find_if(
        relayed.clientPacketSends.begin(),
        relayed.clientPacketSends.end(),
        [](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == 4300;
        });
    const bool initiallyAuthorized =
        crossZoneSend != relayed.clientPacketSends.end() &&
        sameZoneSend != relayed.clientPacketSends.end() &&
        bahamut::world::IsWorldClientPacketSendAuthorized(*crossZoneSend, registry) &&
        bahamut::world::IsWorldClientPacketSendAuthorized(*sameZoneSend, registry);
    const std::optional<std::uint64_t> previousMembershipGeneration =
        registry.GetPlayerLinkshellMembershipGeneration(4400, linkshell->groupId);

    const auto recipientLeave = registry.ApplyBackendLinkshellLeave(
        { 4400, false, "Bahamut Shell", "" });
    const bool leaveRevokedQueued =
        crossZoneSend != relayed.clientPacketSends.end() &&
        !bahamut::world::IsWorldClientPacketSendAuthorized(*crossZoneSend, registry);
    const bool leaveClearedTokenState =
        !registry.GetPlayerLinkshellEntryToken(4400, linkshell->groupId).has_value() &&
        !registry.GetPlayerLinkshellMembershipGeneration(4400, linkshell->groupId).has_value();
    const std::optional<bahamut::protocol::SubPacket> repeatedSessionFrame =
        MakeSessionIdSubPacket(4400);
    BAHAMUT_REQUIRE(repeatedSessionFrame.has_value(), "repeated zone session-ID frame should build");
    const bahamut::world::WorldClientSessionPlan repeatedSessionFramePlan = registry.ApplySessionId(
        *repeatedSessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        184,
        routeTable,
        {},
        bahamut::world::WorldPeerChannel{
            bahamut::world::WorldClientChannel::Zone,
            4400,
            4400 });
    const bool repeatedSessionFramePreservedRevocation =
        crossZoneSend != relayed.clientPacketSends.end() &&
        repeatedSessionFramePlan.Succeeded() &&
        registry.Contains(bahamut::world::WorldClientChannel::Chat, 4400) &&
        !bahamut::world::IsWorldClientPacketSendAuthorized(*crossZoneSend, registry);
    const auto afterLeave = registry.BuildSelectedGroupChatPlan(4200, packet);

    const auto reinvite = registry.ApplyBackendLinkshellInvite(
        { 4200, 4400, "Bahamut Shell" });
    const auto reaccept = registry.ApplyBackendGroupInviteResult(
        { 4400, bahamut::world::kLinkshellInviteRelationGroupType, 1 });
    const bool rejoinKeptOldQueuedRevoked =
        crossZoneSend != relayed.clientPacketSends.end() &&
        !bahamut::world::IsWorldClientPacketSendAuthorized(*crossZoneSend, registry);
    const auto afterRejoin      = registry.BuildSelectedGroupChatPlan(4200, packet);
    const auto newCrossZoneSend = std::find_if(
        afterRejoin.clientPacketSends.begin(),
        afterRejoin.clientPacketSends.end(),
        [](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == 4400;
        });
    const bool newMembershipAuthorized =
        newCrossZoneSend != afterRejoin.clientPacketSends.end() &&
        bahamut::world::IsWorldClientPacketSendAuthorized(*newCrossZoneSend, registry);
    const std::optional<std::uint64_t> rejoinedMembershipGeneration =
        registry.GetPlayerLinkshellMembershipGeneration(4400, linkshell->groupId);
    const bool rejoinAdvancedGeneration =
        afterRejoin.Succeeded() && previousMembershipGeneration.has_value() &&
        rejoinedMembershipGeneration.has_value() &&
        *rejoinedMembershipGeneration > *previousMembershipGeneration;

    const bahamut::net::TcpPeer recipientChatPeer{ "127.0.0.1", 6201 };
    const std::string           recipientChatPeerKey =
        bahamut::net::FormatTcpPeer(recipientChatPeer);
    const std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { recipientChatPeerKey,
          { bahamut::world::WorldClientChannel::Zone, 4400, 4400 } }
    };
    bahamut::world::PendingWorldClientPackets pending;
    bahamut::world::QueueCrossPeerWorldClientPackets(
        "sender",
        afterRejoin.clientPacketSends,
        peerChannels,
        pending,
        bahamut::world::kWorldPendingClientPacketByteLimit,
        &registry);
    const bool rejoinedDeliveryQueued =
        pending.contains(recipientChatPeerKey) &&
        pending.at(recipientChatPeerKey).sends.size() == 1;

    const auto logout     = registry.ApplyClientDisconnect(4400);
    const auto lateLogout = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(logout)), routeTable);
    REQUIRE(lateLogout.action == bahamut::world::WorldBackendSessionAction::None);
    REQUIRE((lateLogout.backendSends.empty() && lateLogout.clientPacketSends.empty()));
    const bool logoutRevokedQueued =
        newCrossZoneSend != afterRejoin.clientPacketSends.end() &&
        !bahamut::world::IsWorldClientPacketSendAuthorized(*newCrossZoneSend, registry);
    const bahamut::world::WorldClientSessionPlan postLogoutSessionFrame = registry.ApplySessionId(
        *repeatedSessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        184,
        routeTable);
    bahamut::protocol::SubPacket recipientLogin = *login;
    recipientLogin.header.sourceId              = 4400;
    recipientLogin.header.targetId              = 4400;
    const auto postLogoutReplay =
        registry.BuildLoginReplayPlan(4400, recipientLogin);
    const std::optional<std::uint64_t> postLogoutGeneration =
        registry.GetPlayerLinkshellMembershipGeneration(4400, linkshell->groupId);
    const auto staleQueuedResponse = bahamut::world::BuildPendingWorldClientResponse(
        recipientChatPeer,
        pending,
        registry,
        &peerChannels);
    const bool logoutReloginKeptQueuedRevoked =
        logout.Succeeded() &&
        logout.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd &&
        logoutRevokedQueued && postLogoutSessionFrame.Succeeded() &&
        postLogoutReplay.Succeeded() && postLogoutGeneration.has_value() &&
        rejoinedMembershipGeneration.has_value() &&
        *postLogoutGeneration > *rejoinedMembershipGeneration &&
        !staleQueuedResponse.has_value() && pending.empty();

    const auto afterLogoutRelogin      = registry.BuildSelectedGroupChatPlan(4200, packet);
    const auto postLogoutCrossZoneSend = std::find_if(
        afterLogoutRelogin.clientPacketSends.begin(),
        afterLogoutRelogin.clientPacketSends.end(),
        [](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == 4400;
        });
    bahamut::world::QueueCrossPeerWorldClientPackets(
        "sender",
        afterLogoutRelogin.clientPacketSends,
        peerChannels,
        pending,
        bahamut::world::kWorldPendingClientPacketByteLimit,
        &registry);
    const auto currentQueuedResponse = bahamut::world::BuildPendingWorldClientResponse(
        recipientChatPeer,
        pending,
        registry,
        &peerChannels);
    const bool postLogoutDeliveryAuthorized =
        afterLogoutRelogin.Succeeded() &&
        postLogoutCrossZoneSend != afterLogoutRelogin.clientPacketSends.end() &&
        bahamut::world::IsWorldClientPacketSendAuthorized(
            *postLogoutCrossZoneSend,
            registry) &&
        currentQueuedResponse.has_value() && pending.empty();

    const auto secondRecipientLeave = registry.ApplyBackendLinkshellLeave(
        { 4400, false, "Bahamut Shell", "" });

    const auto disconnect = registry.ApplyClientDisconnect(4300);
    const bool disconnectRevokedQueued =
        sameZoneSend != relayed.clientPacketSends.end() &&
        !bahamut::world::IsWorldClientPacketSendAuthorized(*sameZoneSend, registry);
    const auto afterDisconnect = registry.BuildSelectedGroupChatPlan(4200, packet);

    const auto senderLeave = registry.ApplyBackendLinkshellLeave(
        { 4200, false, "Bahamut Shell", "" });
    const auto stale = registry.BuildSelectedGroupChatPlan(4200, packet);

    BAHAMUT_REQUIRE((!unknown.Succeeded() && unknown.clientPacketSends.empty()), "unknown opaque player-linkshell token should be rejected");
    BAHAMUT_REQUIRE(initiallyAuthorized, "same-zone and cross-zone queued linkshell delivery should initially be authorized");
    BAHAMUT_REQUIRE((recipientLeave.Succeeded() && leaveRevokedQueued && leaveClearedTokenState), "linkshell membership change should revoke queued delivery and clear token state");
    BAHAMUT_REQUIRE(repeatedSessionFramePreservedRevocation, "a repeated zone session-ID frame must not reset revoked linkshell authorization");
    BAHAMUT_REQUIRE((afterLeave.Succeeded() && afterLeave.clientPacketSends.size() == 1 && afterLeave.clientPacketSends[0].targetSessionId == 4300), "later linkshell chat should exclude a former member");
    BAHAMUT_REQUIRE((reinvite.Succeeded() && reaccept.Succeeded() && rejoinKeptOldQueuedRevoked && newMembershipAuthorized && rejoinAdvancedGeneration), "leave and rejoin should not reauthorize an old queued delivery");
    BAHAMUT_REQUIRE((rejoinedDeliveryQueued && logoutReloginKeptQueuedRevoked), "logout and relogin must discard an old queued linkshell delivery");
    BAHAMUT_REQUIRE(postLogoutDeliveryAuthorized, "logout and relogin should authorize newly queued linkshell delivery");
    BAHAMUT_REQUIRE(secondRecipientLeave.Succeeded(), "rejoined member should leave again before disconnect coverage");
    BAHAMUT_REQUIRE((disconnect.Succeeded() && disconnectRevokedQueued), "disconnect should revoke queued linkshell delivery");
    BAHAMUT_REQUIRE((afterDisconnect.Succeeded() && afterDisconnect.clientPacketSends.empty()), "later linkshell chat should skip disconnected members");
    BAHAMUT_REQUIRE((senderLeave.Succeeded() && !stale.Succeeded() && stale.clientPacketSends.empty()), "a stale token from a former sender membership should be rejected");
}

TEST_CASE("World client session login replay rejects retainer failures", "[world][world-client-session]")
{
    bahamut::world::RouteTable                    routeTable = MakeRouteTable();
    bahamut::db::testing::ScopedKeyedFakeDatabase failingFake;
    failingFake.db.onFailure(std::string(bahamut::world::kLoadWorldRetainersSql), 0);
    bahamut::world::WorldClientSessionRegistry failingRegistry(
        bahamut::world::WorldClientSessionRegistry::WithRetainerManager{});
    StartZoneSession(failingRegistry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            4200,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(login.has_value(), "retainer failure login packet should build");

    bahamut::world::WorldLoginReplayPlan repositoryFailure =
        failingRegistry.BuildLoginReplayPlan(4200, *login);
    const std::size_t callsBeforeInvalidCharacter = failingFake.db.calls.size();

    bahamut::world::WorldClientSessionRegistry invalidRegistry(
        bahamut::world::WorldClientSessionRegistry::WithRetainerManager{});

    std::optional<bahamut::protocol::SubPacket> zeroLogin =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            0,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    BAHAMUT_REQUIRE(zeroLogin.has_value(), "retainer invalid-character login packet should build");

    bahamut::world::WorldLoginReplayPlan invalidCharacter =
        invalidRegistry.BuildLoginReplayPlan(0, *zeroLogin);

    BAHAMUT_REQUIRE((!repositoryFailure.Succeeded() && repositoryFailure.error == bahamut::world::WorldLoginReplayError::RepositoryFailure), "retainer login replay should reject repository failures");
    BAHAMUT_REQUIRE((!invalidCharacter.Succeeded() && invalidCharacter.error == bahamut::world::WorldLoginReplayError::MissingSession), "retainer login replay should reject a zero session id as sessionless");
    BAHAMUT_REQUIRE(failingFake.db.calls.size() == callsBeforeInvalidCharacter, "retainer login replay should not query the retainer group without an active character id");
}

TEST_CASE("World client session linkshell routing failures are rejected", "[world][world-client-session]")
{
    bahamut::world::RouteTable routeTable = MakeRouteTable();

    bahamut::world::WorldBackendSessionPlan missingSession;
    {
        bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
        bahamut::world::WorldClientSessionRegistry           registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});

        bahamut::ipc::CreateLinkshell missingSessionCreate{ 4200, "Bahamut Shell", 1, 4200 };
        missingSession = registry.ApplyBackendCreateLinkshell(missingSessionCreate);
    }
    BAHAMUT_REQUIRE(!missingSession.Succeeded(), "missing-session linkshell create should fail");

    bahamut::world::WorldBackendSessionPlan missingLinkshellPlan;
    {
        bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
        bahamut::world::WorldClientSessionRegistry           registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        StartZoneSession(registry, routeTable, 4200, 193);

        bahamut::ipc::LinkshellChange missingLinkshell{ 4200, "Missing Shell" };
        missingLinkshellPlan = registry.ApplyBackendLinkshellChange(missingLinkshell);
    }

    bahamut::world::WorldBackendSessionPlan nonMemberPlan;
    {
        bahamut::tests::harness::ScopedLinkshellFakeDatabase nonMemberRepository;
        bahamut::tests::harness::AddLinkshell(
            nonMemberRepository.db,
            { 0x200, "Bahamut Shell", 0x1234, 4300 },
            { { 4300, 0x200, bahamut::social::kLinkshellRankMaster } });
        bahamut::world::WorldClientSessionRegistry nonMemberRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        StartZoneSession(nonMemberRegistry, routeTable, 4200, 193);

        bahamut::ipc::LinkshellChange nonMemberActive{ 4200, "Bahamut Shell" };
        nonMemberPlan = nonMemberRegistry.ApplyBackendLinkshellChange(nonMemberActive);
    }

    bahamut::world::WorldBackendSessionPlan repositoryFailure;
    {
        bahamut::tests::harness::ScopedLinkshellFakeDatabase failingRepository;
        failingRepository.db.existsError = true;
        bahamut::world::WorldClientSessionRegistry failingRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        StartZoneSession(failingRegistry, routeTable, 4200, 193);

        bahamut::ipc::CreateLinkshell failingCreate{ 4200, "Bahamut Shell", 1, 4200 };
        repositoryFailure = failingRegistry.ApplyBackendCreateLinkshell(failingCreate);
    }

    bahamut::world::WorldBackendSessionPlan createRepositoryFailure;
    bool                                    createFailingCached = false;
    {
        bahamut::tests::harness::ScopedLinkshellFakeDatabase createFailingRepository;
        createFailingRepository.db.createBeginError = true;
        bahamut::world::WorldClientSessionRegistry createFailingRegistry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        StartZoneSession(createFailingRegistry, routeTable, 4200, 193);

        bahamut::ipc::CreateLinkshell failingCreate{ 4200, "Bahamut Shell", 1, 4200 };
        createRepositoryFailure = createFailingRegistry.ApplyBackendCreateLinkshell(failingCreate);
        createFailingCached     = createFailingRegistry.GetLinkshellByName("Bahamut Shell").has_value();
    }

    bahamut::world::WorldClientSessionRegistry unsupportedRegistry;
    StartZoneSession(unsupportedRegistry, routeTable, 4200, 193);

    bahamut::ipc::CreateLinkshell           unsupportedCreate{ 4200, "Bahamut Shell", 1, 4200 };
    bahamut::world::WorldBackendSessionPlan unsupported =
        unsupportedRegistry.ApplyBackendCreateLinkshell(unsupportedCreate);

    BAHAMUT_REQUIRE(missingSession.error == bahamut::world::WorldBackendSessionError::MissingSession, "linkshell create should reject missing session");
    BAHAMUT_REQUIRE(missingLinkshellPlan.error == bahamut::world::WorldBackendSessionError::InvalidPacket, "linkshell active change should reject missing linkshell");
    BAHAMUT_REQUIRE(nonMemberPlan.error == bahamut::world::WorldBackendSessionError::InvalidPacket, "linkshell active change should reject non-member");
    BAHAMUT_REQUIRE(repositoryFailure.error == bahamut::world::WorldBackendSessionError::RepositoryFailure, "linkshell repository failure should be surfaced");
    BAHAMUT_REQUIRE(createRepositoryFailure.error == bahamut::world::WorldBackendSessionError::RepositoryFailure, "linkshell create transaction failure should be surfaced");
    BAHAMUT_REQUIRE((createRepositoryFailure.backendSends.size() == 1 && AsMessage<bahamut::ipc::LinkshellResult>(createRepositoryFailure.backendSends[0]) != nullptr && AsMessage<bahamut::ipc::LinkshellResult>(createRepositoryFailure.backendSends[0])->result == 3), "linkshell create repository failure should emit only failure result");
    BAHAMUT_REQUIRE(!createFailingCached, "linkshell create repository failure should not cache runtime group");
    BAHAMUT_REQUIRE(unsupported.error == bahamut::world::WorldBackendSessionError::UnsupportedPacket, "linkshell routing without repository should stay unsupported");
}

TEST_CASE("World client session lists only the session ids routed to an endpoint", "[world][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;

    StartZoneSession(registry, routeTable, 5100, 193);
    StartZoneSession(registry, routeTable, 5200, 184);

    const bahamut::ZoneEndpoint endpointA{ "127.0.0.1", 1989 };
    const bahamut::ZoneEndpoint endpointB{ "127.0.0.2", 1989 };
    const bahamut::ZoneEndpoint endpointUnused{ "10.0.0.9", 1989 };

    std::vector<std::uint32_t> onA      = registry.SessionIdsRoutedTo(endpointA);
    std::vector<std::uint32_t> onB      = registry.SessionIdsRoutedTo(endpointB);
    std::vector<std::uint32_t> onUnused = registry.SessionIdsRoutedTo(endpointUnused);

    BAHAMUT_REQUIRE((onA.size() == 1 && onA[0] == 5100), "endpoint A's query should return only the session routed to it");
    BAHAMUT_REQUIRE((onB.size() == 1 && onB[0] == 5200), "endpoint B's query should return only the session routed to it");
    BAHAMUT_REQUIRE(onUnused.empty(), "an endpoint with no routed sessions should return empty");
}

constexpr std::uint32_t    kPartyInviterId   = 0x15;
constexpr std::uint32_t    kPartyInviteeId   = 0x0F;
constexpr std::string_view kPartyInviterName = "Cutewhmgirl Sixseven";
constexpr std::string_view kPartyInviteeName = "Kronk Pepikrankenitz";

void StartPartyInviteSessions(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable)
{
    StartZoneSession(registry, routeTable, kPartyInviterId, 193);
    StartZoneSession(registry, routeTable, kPartyInviteeId, 193);

    registry.SetSessionName(kPartyInviterId, kPartyInviterName);
    registry.SetSessionName(kPartyInviteeId, kPartyInviteeName);
}

bool PayloadContains(const bahamut::protocol::SubPacket& packet, std::span<const std::uint8_t> needle)
{
    return std::search(packet.payload.begin(), packet.payload.end(), needle.begin(), needle.end()) !=
           packet.payload.end();
}

bool PayloadContainsText(const bahamut::protocol::SubPacket& packet, std::string_view text)
{
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    return PayloadContains(packet, bytes);
}

std::vector<std::uint8_t> LittleEndianBytes(std::uint64_t value, std::size_t size)
{
    std::vector<std::uint8_t> bytes;
    for (std::size_t index = 0; index < size; ++index)
    {
        bytes.push_back(static_cast<std::uint8_t>(value >> (index * 8)));
    }
    return bytes;
}

// Index of the first matching send to the target, or sends.size() when absent.
std::size_t IndexOfSend(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    bahamut::protocol::MapServerOpcode                        opcode)
{
    for (std::size_t index = 0; index < sends.size(); ++index)
    {
        if (sends[index].targetSessionId == targetSessionId && HasOpcode(sends[index].packet, opcode))
        {
            return index;
        }
    }

    return sends.size();
}

// Any without-actor variant carrying the text id and the name param.
std::size_t IndexOfGameMessage(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    std::uint16_t                                             textId,
    std::string_view                                          nameParam)
{
    for (std::size_t index = 0; index < sends.size(); ++index)
    {
        const bahamut::world::WorldClientPacketSend& send   = sends[index];
        const std::optional<std::uint16_t>           opcode = send.packet.GameOpcode();
        if (send.targetSessionId != targetSessionId || !opcode.has_value() ||
            *opcode < static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1) ||
            *opcode > static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor5))
        {
            continue;
        }

        if (ReadUInt16At(send.packet, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset) == textId &&
            PayloadContainsText(send.packet, nameParam))
        {
            return index;
        }
    }

    return sends.size();
}

// Without-actor game messages carrying the text id, across all targets.
std::size_t CountGameMessages(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint16_t                                             textId)
{
    return static_cast<std::size_t>(std::count_if(
        sends.begin(),
        sends.end(),
        [textId](const bahamut::world::WorldClientPacketSend& send)
        {
            const std::optional<std::uint16_t> opcode = send.packet.GameOpcode();
            return opcode.has_value() &&
                   *opcode >= static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1) &&
                   *opcode <= static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor5) &&
                   ReadUInt16At(send.packet, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset) == textId;
        }));
}

std::optional<std::uint64_t> RelationGroupIdFromInvite(const bahamut::world::WorldBackendSessionPlan& plan)
{
    const bahamut::world::WorldClientPacketSend* header =
        FindClientSend(plan.clientPacketSends, kPartyInviteeId, bahamut::protocol::MapServerOpcode::GroupHeader);
    if (header == nullptr)
    {
        return std::nullopt;
    }

    return ReadUInt64At(header->packet, bahamut::protocol::game::support::kGroupHeaderGroupIdOffset);
}

} // namespace

TEST_CASE("party invite sends the relation roster and both invite texts", "[world][party][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartPartyInviteSessions(registry, routeTable);

    const bahamut::world::WorldBackendSessionPlan plan =
        registry.ApplyBackendPartyInvite(bahamut::ipc::PartyInvite{ kPartyInviterId, 1, "", kPartyInviteeId });
    REQUIRE(plan.Succeeded());
    CHECK(plan.action == bahamut::world::WorldBackendSessionAction::PartyInviteDispatched);
    CHECK(plan.backendSends.empty());
    CHECK(CountOpcode(plan.clientPacketSends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 0);

    const std::optional<std::uint64_t> relationGroupId = RelationGroupIdFromInvite(plan);
    REQUIRE(relationGroupId.has_value());
    CHECK(*relationGroupId != registry.GetPartySnapshot(kPartyInviterId)->groupId);

    for (std::uint32_t targetId : { kPartyInviterId, kPartyInviteeId })
    {
        const bahamut::world::WorldClientPacketSend* header =
            FindClientSend(plan.clientPacketSends, targetId, bahamut::protocol::MapServerOpcode::GroupHeader);
        const bahamut::world::WorldClientPacketSend* members =
            FindClientSend(plan.clientPacketSends, targetId, bahamut::protocol::MapServerOpcode::GroupMembersX08);
        REQUIRE(header != nullptr);
        REQUIRE(members != nullptr);
        CHECK(ReadUInt32At(header->packet, bahamut::protocol::game::support::kGroupHeaderTypeOffset) ==
              bahamut::world::kPartyInviteRelationGroupType);
        CHECK(ReadUInt64At(header->packet, bahamut::protocol::game::support::kGroupHeaderGroupIdOffset) == relationGroupId);
        CHECK(ReadUInt32At(header->packet, bahamut::protocol::map::kGroupHeaderSelectedEntryTokenOffset) == 0x6Du);
        // Both recipients list the inviter first.
        CHECK(ReadUInt32At(members->packet, 0x10) == kPartyInviterId);
        CHECK(ReadUInt32At(members->packet, 0x10 + 0x30) == kPartyInviteeId);
    }

    const std::size_t inviteeRoster =
        IndexOfSend(plan.clientPacketSends, kPartyInviteeId, bahamut::protocol::MapServerOpcode::GroupHeader);
    const std::size_t inviteeText = IndexOfGameMessage(
        plan.clientPacketSends,
        kPartyInviteeId,
        30430,
        kPartyInviterName);
    const std::size_t inviterText = IndexOfGameMessage(
        plan.clientPacketSends,
        kPartyInviterId,
        30433,
        kPartyInviteeName);
    CHECK(inviteeText < plan.clientPacketSends.size());
    CHECK(inviterText < plan.clientPacketSends.size());
    CHECK(inviteeRoster < inviteeText);

    // The client asks for /_init and gets the host and party command.
    const bahamut::world::WorldBackendSessionPlan init = registry.BuildWorldGroupWorkUpdatePlan(
        kPartyInviteeId,
        bahamut::protocol::map::GroupWorkUpdatePacket{ *relationGroupId, "/_init" });
    REQUIRE(init.Succeeded());
    CHECK(init.action == bahamut::world::WorldBackendSessionAction::WorldGroupInitialized);
    REQUIRE(init.clientPacketSends.size() == 1);
    std::vector<std::uint8_t>       host = LittleEndianBytes(bahamut::hash::MurmurHash2("work._globalTemp.host"), 4);
    const std::vector<std::uint8_t> hostValue =
        LittleEndianBytes((static_cast<std::uint64_t>(kPartyInviterId) << 32) | 0x00C17909ULL, 8);
    host.insert(host.end(), hostValue.begin(), hostValue.end());
    std::vector<std::uint8_t> command =
        LittleEndianBytes(bahamut::hash::MurmurHash2("work._globalTemp.variableCommand"), 4);
    const std::vector<std::uint8_t> commandValue = LittleEndianBytes(10001, 4);
    command.insert(command.end(), commandValue.begin(), commandValue.end());
    CHECK(PayloadContains(init.clientPacketSends[0].packet, host));
    CHECK(PayloadContains(init.clientPacketSends[0].packet, command));
}

TEST_CASE("party invite answers pending with 30569 and self and offline targets with 30544", "[world][party][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartPartyInviteSessions(registry, routeTable);
    StartZoneSession(registry, routeTable, 0x30, 193);
    registry.SetSessionName(0x30, "Third Inviter");

    REQUIRE(registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId }).Succeeded());

    const bahamut::world::WorldBackendSessionPlan pending =
        registry.ApplyBackendPartyInvite({ 0x30, 1, "", kPartyInviteeId });
    const bahamut::world::WorldBackendSessionPlan self =
        registry.ApplyBackendPartyInvite({ 0x30, 1, "", 0x30 });
    const bahamut::world::WorldBackendSessionPlan offline =
        registry.ApplyBackendPartyInvite({ 0x30, 0, "Nobody Online", 0 });

    for (const bahamut::world::WorldBackendSessionPlan* plan : { &pending, &self, &offline })
    {
        CHECK(plan->Succeeded());
        CHECK(plan->clientPacketSends.size() == 1);
        CHECK(ContainsGameMessageTextId(plan->clientPacketSends, 0x30, plan == &pending ? 30569 : 30544));
        CHECK(CountOpcode(plan->clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    }
    // 30544 reads "Unable to invite <name>."; without the param the client shows a blank name.
    CHECK(IndexOfGameMessage(self.clientPacketSends, 0x30, 30544, "Third Inviter") < self.clientPacketSends.size());
    CHECK(IndexOfGameMessage(offline.clientPacketSends, 0x30, 30544, "Nobody Online") < offline.clientPacketSends.size());
}

TEST_CASE("party leader leaving closes every open invite", "[world][party][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartPartyInviteSessions(registry, routeTable);
    StartZoneSession(registry, routeTable, 0x30, 193);

    REQUIRE(registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId }).Succeeded());
    REQUIRE(registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", 0x30 }).Succeeded());

    const bahamut::world::WorldBackendSessionPlan left = registry.ApplyClientDisconnect(kPartyInviterId);
    REQUIRE(left.Succeeded());
    CHECK(CountTargetOpcode(left.clientPacketSends, kPartyInviteeId, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
    CHECK(CountTargetOpcode(left.clientPacketSends, 0x30, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
}

TEST_CASE("World party cap answers invitations with the existing full text", "[world][party][world-client-session]")
{
    const auto                                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartPartyInviteSessions(registry, routeTable);
    for (std::uint32_t actor = 0x100; actor < 0x107; ++actor)
    {
        StartZoneSession(registry, routeTable, actor, 193);
        REQUIRE(registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", actor }).Succeeded());
        REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { actor, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    }
    REQUIRE(registry.ApplyClientDisconnect(0x106).Succeeded());
    const auto full = registry.GetPartySnapshot(kPartyInviterId);
    REQUIRE(full.has_value());
    REQUIRE(full->memberActorIds.size() == 8);
    for (const bool byName : { false, true })
    {
        const auto command = byName ? bahamut::ipc::kPartyInviteByNameCommand : bahamut::ipc::kPartyInviteByActorIdCommand;
        const auto refused = registry.ApplyBackendPartyInvite(
            { kPartyInviterId, command, byName ? std::string(kPartyInviteeName) : "", kPartyInviteeId });
        REQUIRE(refused.Succeeded());
        CHECK(refused.action == bahamut::world::WorldBackendSessionAction::PartyInviteDispatched);
        CHECK(refused.clientPacketSends.size() == 1);
        CHECK(ContainsGameMessageTextId(refused.clientPacketSends, kPartyInviterId, 30561));
        CHECK(refused.backendSends.empty());
        CHECK(CountOpcode(refused.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
        CHECK(registry.GetPartySnapshot(kPartyInviterId)->memberActorIds == full->memberActorIds);
        CHECK(registry.GetPartySnapshot(kPartyInviteeId)->memberActorIds == std::vector<std::uint32_t>{ kPartyInviteeId });
    }
}

TEST_CASE("World expired party answer silently closes both clients and releases invites", "[world][party][world-client-session]")
{
    using Clock = bahamut::world::WorldPartyManager::Clock;
    Clock::time_point now{};
    const auto        readNow = [&now]
    {
        return now;
    };
    bahamut::world::WorldClientSessionRegistry registry(readNow);
    const auto                                 routeTable = MakeRouteTable();
    StartPartyInviteSessions(registry, routeTable);
    StartZoneSession(registry, routeTable, 0x30, 193);
    StartZoneSession(registry, routeTable, 0x40, 193);
    const auto offered = registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId });
    REQUIRE(offered.Succeeded());
    const auto relation = RelationGroupIdFromInvite(offered);
    REQUIRE(relation.has_value());
    now += std::chrono::milliseconds(59999);
    const auto pending = registry.ApplyBackendPartyInvite({ 0x30, 1, "", kPartyInviteeId });
    REQUIRE(pending.Succeeded());
    CHECK(ContainsGameMessageTextId(pending.clientPacketSends, 0x30, 30569));
    CHECK(CountOpcode(pending.clientPacketSends, bahamut::protocol::MapServerOpcode::DeleteGroup) == 0);

    now += std::chrono::milliseconds(1);
    const auto expired = bahamut::tests::harness::CompletePartyInvite(registry, { kPartyInviteeId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }, now);
    REQUIRE(expired.Succeeded());
    CHECK(expired.action == bahamut::world::WorldBackendSessionAction::PartyInviteResultHandled);
    CHECK(expired.clientPacketSends.size() == 2);
    CHECK(expired.backendSends.empty());
    for (const std::uint32_t actor : { kPartyInviterId, kPartyInviteeId })
    {
        const auto* deleted = FindClientSend(expired.clientPacketSends, actor, bahamut::protocol::MapServerOpcode::DeleteGroup);
        REQUIRE(deleted != nullptr);
        CHECK(ReadUInt64At(deleted->packet, 0x08) == relation);
        CHECK(registry.GetPartySnapshot(actor)->memberActorIds == std::vector<std::uint32_t>{ actor });
    }
    const auto inviterFree = registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", 0x30 });
    const auto inviteeFree = registry.ApplyBackendPartyInvite({ 0x40, 1, "", kPartyInviteeId });
    REQUIRE(inviterFree.Succeeded());
    REQUIRE(inviteeFree.Succeeded());
    CHECK(CountOpcode(inviterFree.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2);
    CHECK(CountOpcode(inviteeFree.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 2);
}

TEST_CASE("World party re-invite deletes the expired relation before its replacement", "[world][party][world-client-session]")
{
    using Clock = bahamut::world::WorldPartyManager::Clock;
    Clock::time_point now{};
    const auto        readNow = [&now]
    {
        return now;
    };
    bahamut::world::WorldClientSessionRegistry registry(readNow);
    const auto                                 routeTable = MakeRouteTable();
    StartPartyInviteSessions(registry, routeTable);
    const auto original = registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId });
    REQUIRE(original.Succeeded());
    const auto oldRelation = RelationGroupIdFromInvite(original);
    REQUIRE(oldRelation.has_value());
    now += std::chrono::seconds(60);
    const auto replacement = registry.ApplyBackendPartyInvite(
        { kPartyInviterId, 0, std::string(kPartyInviteeName), 0 });
    REQUIRE(replacement.Succeeded());
    const auto newRelation = RelationGroupIdFromInvite(replacement);
    REQUIRE(newRelation.has_value());
    CHECK(newRelation != oldRelation);
    for (const std::uint32_t actor : { kPartyInviterId, kPartyInviteeId })
    {
        const auto deleted = IndexOfSend(replacement.clientPacketSends, actor, bahamut::protocol::MapServerOpcode::DeleteGroup);
        const auto offered = IndexOfSend(replacement.clientPacketSends, actor, bahamut::protocol::MapServerOpcode::GroupHeader);
        REQUIRE(deleted < replacement.clientPacketSends.size());
        REQUIRE(offered < replacement.clientPacketSends.size());
        CHECK(deleted < offered);
        CHECK(ReadUInt64At(replacement.clientPacketSends[deleted].packet, 0x08) == oldRelation);
    }
    const auto oldInit = registry.BuildWorldGroupWorkUpdatePlan(kPartyInviteeId, { *oldRelation, "/_init" });
    REQUIRE(oldInit.Succeeded());
    CHECK(oldInit.action == bahamut::world::WorldBackendSessionAction::None);
    CHECK(oldInit.clientPacketSends.empty());
    const auto newInit = registry.BuildWorldGroupWorkUpdatePlan(kPartyInviteeId, { *newRelation, "/_init" });
    REQUIRE(newInit.Succeeded());
    CHECK(newInit.action == bahamut::world::WorldBackendSessionAction::WorldGroupInitialized);
    CHECK(newInit.clientPacketSends.size() == 1);

    const auto answer = bahamut::tests::harness::CompletePartyInvite(registry, { kPartyInviteeId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }, now);
    REQUIRE(answer.Succeeded());
    CHECK(registry.GetPartySnapshot(kPartyInviterId)->memberActorIds ==
          std::vector<std::uint32_t>{ kPartyInviterId, kPartyInviteeId });
    const auto* deleted = FindClientSend(answer.clientPacketSends, kPartyInviteeId, bahamut::protocol::MapServerOpcode::DeleteGroup);
    REQUIRE(deleted != nullptr);
    CHECK(ReadUInt64At(deleted->packet, 0x08) == newRelation);
}

namespace
{

class RecruitmentCoordinator
{
public:
    RecruitmentCoordinator(bahamut::world::WorldClientSessionRegistry& registry, const bahamut::world::RouteTable& routes, bahamut::world::WorldPartyManager::Now now = []
                                                                                                                           {
                                                                                                                               return std::chrono::steady_clock::now();
                                                                                                                           })
    : registry_(registry)
    , routes_(routes)
    , endpoint_(routes)
    , context_{ registry, routes, sessions_, channels_, pending_ }
    , now_(std::move(now))
    {
        bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry_, routes_);
    }

    bahamut::world::WorldBackendSessionPlan Query(const bahamut::ipc::ClientPacketRelay& message)
    {
        const auto staged = registry_.ApplyBackendSocialQuery(message);
        return staged.recruitmentWork ? Complete(message) : staged;
    }

    bahamut::world::WorldBackendSessionPlan Invite(const bahamut::ipc::PartyInvite& message)
    {
        const auto staged = registry_.ApplyBackendPartyInvite(message);
        return staged.recruitmentWork ? Complete(message) : staged;
    }

private:
    bahamut::world::WorldBackendSessionPlan Complete(bahamut::ipc::AnyMessage message)
    {
        const auto millis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now_().time_since_epoch()).count());
        if (!established_)
        {
            endpoint_.Establish(context_);
            for (const auto& route : routes_.ZoneServers())
            {
                const bahamut::ipc::Ipp peer{ bahamut::ipc::ParseIp(route.Endpoint().serverIp).value(), route.Endpoint().serverPort };
                for (const auto actor : registry_.SessionIdsRoutedTo(route.Endpoint()))
                {
                    const auto key = std::to_string(actor);
                    sessions_[key] = actor;
                    channels_[key] = { bahamut::world::WorldClientChannel::Zone, actor };
                    REQUIRE(endpoint_.Receive({ peer, endpoint_.Encode(context_, peer, bahamut::ipc::SessionBeginConfirm{ actor, 0 }) }));
                }
            }
            endpoint_.PumpIncoming(context_, millis);
            static_cast<void>(endpoint_.TakePublished());
            pending_.clear();
            established_ = true;
        }
        return endpoint_.CompleteRecruitment(context_, std::move(message), millis);
    }

    bahamut::world::WorldClientSessionRegistry&                                    registry_;
    const bahamut::world::RouteTable&                                              routes_;
    bahamut::tests::harness::ScopedWorldEndpoint                                   endpoint_;
    std::unordered_map<std::string, std::uint32_t>                                 sessions_;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels_;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending_;
    bahamut::world::WorldIpcContext                                                context_;
    bahamut::world::WorldPartyManager::Now                                         now_;
    bool                                                                           established_ = false;
};

} // namespace

TEST_CASE("World recruitment acceptance expires a lapsed invitation at sixty seconds", "[world][recruitment][world-client-session]")
{
    using namespace bahamut;
    using Clock = world::WorldPartyManager::Clock;
    Clock::time_point now{};
    const auto        readNow = [&now]
    {
        return now;
    };
    world::WorldClientSessionRegistry registry(readNow);
    const auto                        routes = MakeRouteTable();
    RecruitmentCoordinator            coordinator(registry, routes, readNow);
    StartPartyInviteSessions(registry, routes);
    StartZoneSession(registry, routes, 4200, 184);
    registry.SetSessionName(4200, "Recruiter One");
    const auto query = [&coordinator](std::uint32_t actor, std::uint16_t opcode, const std::vector<std::uint8_t>& payload)
    {
        const auto packet = protocol::MakeGameMessageSubPacket(opcode, actor, payload);
        REQUIRE(packet);
        const auto stream = protocol::SerializeSubPacket(*packet);
        REQUIRE(stream);
        return coordinator.Query({ actor, *stream, false });
    };
    std::vector<std::uint8_t> start(0x1BC, 0);
    REQUIRE(protocol::game::support::WriteUInt32At(start, 0, 16));
    start[22] = 1;
    REQUIRE(query(4200, 0x01C3, start).Succeeded());
    const auto searched = query(kPartyInviteeId, 0x01C7, std::vector<std::uint8_t>(56, 0));
    REQUIRE(searched.Succeeded());
    const auto& rows        = searched.clientPacketSends[0].packet.payload;
    const auto  selectedKey = std::vector<std::uint8_t>(rows.begin(), rows.begin() + 24);

    const auto offered = registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId });
    REQUIRE(offered.Succeeded());
    const auto relation = RelationGroupIdFromInvite(offered);
    REQUIRE(relation.has_value());
    now += std::chrono::milliseconds(59999);
    const auto pending = query(kPartyInviteeId, 0x01C6, selectedKey);
    REQUIRE(pending.Succeeded());
    REQUIRE(pending.clientPacketSends.size() == 1);
    CHECK(pending.clientPacketSends[0].packet.payload[0] == 0);

    now += std::chrono::milliseconds(1);
    const auto accepted = query(kPartyInviteeId, 0x01C6, selectedKey);
    REQUIRE(accepted.Succeeded());
    REQUIRE(accepted.clientPacketSends.size() == 3);
    const auto answer = IndexOfSend(accepted.clientPacketSends, kPartyInviteeId, protocol::MapServerOpcode::RecruitmentAcceptanceAnswer);
    REQUIRE(answer < accepted.clientPacketSends.size());
    CHECK(accepted.clientPacketSends[answer].packet.payload[0] == 1);
    for (const std::uint32_t actor : { kPartyInviterId, kPartyInviteeId })
    {
        INFO("actor " << actor);
        const auto deleted = IndexOfSend(accepted.clientPacketSends, actor, protocol::MapServerOpcode::DeleteGroup);
        REQUIRE(deleted < answer);
        CHECK(ReadUInt64At(accepted.clientPacketSends[deleted].packet, 0x08) == relation);
    }
    const auto joined = coordinator.Invite({ kPartyInviteeId, ipc::kPartyJoinRecruitmentCommand, "Recruiter One", 0 });
    REQUIRE(joined.Succeeded());
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, kPartyInviteeId });
}

TEST_CASE("party accept sends the roster and the join text and the relation delete", "[world][party][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartPartyInviteSessions(registry, routeTable);

    const bahamut::world::WorldBackendSessionPlan invite =
        registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId });
    const std::optional<std::uint64_t> relationGroupId = RelationGroupIdFromInvite(invite);
    REQUIRE(relationGroupId.has_value());

    const bahamut::world::WorldBackendSessionPlan accept = bahamut::tests::harness::CompletePartyInvite(registry,
                                                                                                        bahamut::ipc::GroupInviteResult{ kPartyInviteeId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    REQUIRE(accept.Succeeded());
    CHECK(accept.action == bahamut::world::WorldBackendSessionAction::PartyInviteResultHandled);

    for (std::uint32_t targetId : { kPartyInviterId, kPartyInviteeId })
    {
        const std::size_t roster =
            IndexOfSend(accept.clientPacketSends, targetId, bahamut::protocol::MapServerOpcode::GroupHeader);
        const std::size_t joined = IndexOfGameMessage(
            accept.clientPacketSends,
            targetId,
            30427,
            kPartyInviteeName);
        const std::size_t deleted =
            IndexOfSend(accept.clientPacketSends, targetId, bahamut::protocol::MapServerOpcode::DeleteGroup);
        REQUIRE(deleted < accept.clientPacketSends.size());
        CHECK(ReadUInt32At(accept.clientPacketSends[roster].packet, bahamut::protocol::game::support::kGroupHeaderTypeOffset) ==
              bahamut::protocol::game::support::GROUP_TYPE_PARTY);
        CHECK(roster < joined);
        CHECK(joined < deleted);
        CHECK(ReadUInt64At(accept.clientPacketSends[deleted].packet, 0x08) == relationGroupId);
    }

    CHECK(registry.GetPartySnapshot(kPartyInviterId)->memberActorIds.size() == 2);
}

TEST_CASE("party promote, oust, leave and disband send their texts to the affected members", "[world][party][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    for (const std::uint32_t sessionId : { 4200U, 4300U, 4400U, 4500U })
    {
        StartZoneSession(registry, routeTable, sessionId, 193);
    }
    registry.SetSessionName(4200, "First Member");
    registry.SetSessionName(4300, "Second Member");
    registry.SetSessionName(4400, "Third Member");
    registry.SetSessionName(4500, "Fourth Member");
    JoinParty(registry, 4200, 4300);
    JoinParty(registry, 4200, 4400);
    JoinParty(registry, 4200, 4500);

    // Promote: 30429 with the new leader's name to every member.
    const auto promote = registry.ApplyBackendPartyModify({ 4200, bahamut::ipc::kPartyPromoteByActorIdCommand, "", 4300 });
    REQUIRE(promote.Succeeded());
    CHECK(CountGameMessages(promote.clientPacketSends, 30429) == 4);
    for (const std::uint32_t member : { 4200U, 4300U, 4400U, 4500U })
    {
        INFO("member " << member);
        CHECK(IndexOfGameMessage(promote.clientPacketSends, member, 30429, "Second Member") < promote.clientPacketSends.size());
    }

    // Refused requests change nothing and send no text.
    const auto refusedPromote = registry.ApplyBackendPartyModify({ 4200, bahamut::ipc::kPartyPromoteByActorIdCommand, "", 4400 });
    const auto refusedOust    = registry.ApplyBackendPartyModify({ 4200, bahamut::ipc::kPartyOustByActorIdCommand, "", 4400 });
    const auto refusedDisband = registry.ApplyBackendPartyLeave({ 4200, true });
    for (const auto* refused : { &refusedPromote, &refusedOust, &refusedDisband })
    {
        CHECK_FALSE(refused->Succeeded());
        CHECK(refused->clientPacketSends.empty());
    }
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 4);

    // Oust: 30410 to the ousted member, 30428 with its name to the others.
    const auto oust = registry.ApplyBackendPartyModify({ 4300, bahamut::ipc::kPartyOustByActorIdCommand, "", 4400 });
    REQUIRE(oust.Succeeded());
    CHECK(CountGameMessages(oust.clientPacketSends, 30410) == 1);
    CHECK(IndexOfGameMessage(oust.clientPacketSends, 4400, 30410, "") < oust.clientPacketSends.size());
    CHECK(CountGameMessages(oust.clientPacketSends, 30428) == 3);
    CHECK_FALSE(ContainsGameMessageTextId(oust.clientPacketSends, 4400, 30428));
    for (const std::uint32_t member : { 4200U, 4300U, 4500U })
    {
        INFO("member " << member);
        CHECK(IndexOfGameMessage(oust.clientPacketSends, member, 30428, "Third Member") < oust.clientPacketSends.size());
    }

    // Leave: 30431 with the leaver's name to the remaining members and the leaver.
    const auto leave = registry.ApplyBackendPartyLeave({ 4500, false });
    REQUIRE(leave.Succeeded());
    CHECK(CountGameMessages(leave.clientPacketSends, 30431) == 3);
    for (const std::uint32_t member : { 4200U, 4300U, 4500U })
    {
        INFO("member " << member);
        CHECK(IndexOfGameMessage(leave.clientPacketSends, member, 30431, "Fourth Member") < leave.clientPacketSends.size());
    }

    // Disband: 30401 to every former member.
    const auto disband = registry.ApplyBackendPartyLeave({ 4300, true });
    REQUIRE(disband.Succeeded());
    CHECK(CountGameMessages(disband.clientPacketSends, 30401) == 2);
    for (const std::uint32_t member : { 4200U, 4300U })
    {
        INFO("member " << member);
        CHECK(ContainsGameMessageTextId(disband.clientPacketSends, member, 30401));
    }

    // A solo player leaving or disbanding gets no text.
    const auto soloLeave = registry.ApplyBackendPartyLeave({ 4400, false });
    REQUIRE(soloLeave.Succeeded());
    CHECK(CountGameMessages(soloLeave.clientPacketSends, 30431) == 0);
    const auto soloDisband = registry.ApplyBackendPartyLeave({ 4400, true });
    REQUIRE(soloDisband.Succeeded());
    CHECK(CountGameMessages(soloDisband.clientPacketSends, 30401) == 0);
}

TEST_CASE("party refuse and disconnect delete the invite relation", "[world][party][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartPartyInviteSessions(registry, routeTable);

    REQUIRE(registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId }).Succeeded());
    const bahamut::world::WorldBackendSessionPlan refuse = registry.ApplyBackendGroupInviteResult(
        bahamut::ipc::GroupInviteResult{ kPartyInviteeId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 2 });
    REQUIRE(refuse.Succeeded());
    CHECK(CountOpcode(refuse.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    CHECK(CountTargetOpcode(refuse.clientPacketSends, kPartyInviterId, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
    CHECK(CountTargetOpcode(refuse.clientPacketSends, kPartyInviteeId, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
    CHECK(ContainsGameMessageTextId(refuse.clientPacketSends, kPartyInviterId, 30573));
    CHECK(registry.GetPartySnapshot(kPartyInviterId)->memberActorIds.size() == 1);

    // The refusal freed both participants for a new invite.
    const bahamut::world::WorldBackendSessionPlan reinvite =
        registry.ApplyBackendPartyInvite({ kPartyInviterId, 1, "", kPartyInviteeId });
    REQUIRE(reinvite.Succeeded());
    REQUIRE(RelationGroupIdFromInvite(reinvite).has_value());

    const bahamut::world::WorldBackendSessionPlan disconnect = registry.ApplyClientDisconnect(kPartyInviteeId);
    REQUIRE(disconnect.Succeeded());
    CHECK(CountTargetOpcode(disconnect.clientPacketSends, kPartyInviterId, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
    CHECK(CountTargetOpcode(disconnect.clientPacketSends, kPartyInviteeId, bahamut::protocol::MapServerOpcode::DeleteGroup) == 0);
}

TEST_CASE("Recruitment query answers across map routes and joins", "[world][recruitment][world-client-session]")
{
    using namespace bahamut;
    world::WorldClientSessionRegistry registry;
    const auto                        routes = MakeRouteTable();
    RecruitmentCoordinator            coordinator(registry, routes);
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 184);
    StartZoneSession(registry, routes, 4400, 184);
    registry.SetSessionName(4200, "Recruiter One");
    registry.SetSessionName(4300, "Applicant Two");
    const auto query = [&coordinator](std::uint32_t actor, std::uint16_t opcode, const std::vector<std::uint8_t>& payload, bool contentRestricted = false)
    {
        const auto packet = protocol::MakeGameMessageSubPacket(opcode, actor, payload);
        REQUIRE(packet);
        const auto stream = protocol::SerializeSubPacket(*packet);
        REQUIRE(stream);
        return coordinator.Query({ actor, *stream, contentRestricted });
    };
    std::vector<std::uint8_t> start(0x1BC, 0);
    REQUIRE(protocol::game::support::WriteUInt32At(start, 0, 16));
    REQUIRE(protocol::game::support::WriteUInt32At(start, 4, 100));
    REQUIRE(protocol::game::support::WriteUInt32At(start, 8, 200));
    start[20] = 10;
    start[21] = 50;
    start[22] = 1;
    std::fill_n(start.begin() + 0x3C, 360, std::uint8_t{ 'H' });
    const auto postRefused = query(4200, 0x01C3, start, true);
    REQUIRE(postRefused.Succeeded());
    REQUIRE(postRefused.clientPacketSends.size() == 2);
    CHECK(postRefused.clientPacketSends[0].packet.payload[0] == 0);
    CHECK(ContainsGameMessageTextId(postRefused.clientPacketSends, 4200, 30526));
    const auto emptySearch = query(4300, 0x01C7, std::vector<std::uint8_t>(56, 0));
    REQUIRE(emptySearch.Succeeded());
    REQUIRE(emptySearch.clientPacketSends.size() == 1);
    CHECK(ReadUInt32At(emptySearch.clientPacketSends[0].packet, 0x960) == 0);
    const auto started = query(4200, 0x01C3, start);
    REQUIRE(started.Succeeded());
    REQUIRE(started.clientPacketSends.size() == 1);
    CHECK(started.clientPacketSends[0].packet.payload[0] == 1);
    const auto searched = query(4300, 0x01C7, std::vector<std::uint8_t>(56, 0));
    REQUIRE(searched.Succeeded());
    REQUIRE(searched.clientPacketSends.size() == 1);
    CHECK(searched.clientPacketSends[0].targetSessionId == 4300);
    const auto& rows = searched.clientPacketSends[0].packet;
    REQUIRE(rows.payload.size() == 0x968);
    CHECK(ReadUInt32At(rows, 0x960) == 1);
    const auto selectedPair = std::vector<std::uint8_t>(rows.payload.begin(), rows.payload.begin() + 8);
    const auto detail       = query(4300, 0x01C8, selectedPair);
    REQUIRE(detail.Succeeded());
    REQUIRE(detail.clientPacketSends.size() == 1);
    CHECK(detail.clientPacketSends[0].packet.payload[0x1E0] == 1);
    CHECK(detail.clientPacketSends[0].packet.payload[0x40] == 'H');
    CHECK(detail.clientPacketSends[0].packet.payload[0x40 + 359] == 'H');
    CHECK(detail.clientPacketSends[0].packet.payload[0x40 + 360] == 0);
    const auto selectedKey   = std::vector<std::uint8_t>(rows.payload.begin(), rows.payload.begin() + 24);
    const auto acceptRefused = query(4300, 0x01C6, selectedKey, true);
    REQUIRE(acceptRefused.Succeeded());
    REQUIRE(acceptRefused.clientPacketSends.size() == 2);
    CHECK(acceptRefused.clientPacketSends[0].packet.payload[0] == 0);
    CHECK(ContainsGameMessageTextId(acceptRefused.clientPacketSends, 4300, 30548));
    const auto unauthorized = coordinator.Invite(
        { 4300, ipc::kPartyJoinRecruitmentCommand, "Recruiter One", 0 });
    REQUIRE(unauthorized.Succeeded());
    CHECK(unauthorized.action == world::WorldBackendSessionAction::PartyRecruitmentJoinRefused);
    CHECK(registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
    const auto accepted = query(4300, 0x01C6, selectedKey);
    REQUIRE(accepted.Succeeded());
    REQUIRE(accepted.clientPacketSends.size() == 1);
    CHECK(accepted.clientPacketSends[0].packet.GameOpcode() == 0x01C6);
    CHECK(accepted.clientPacketSends[0].packet.payload[0] == 1);
    const auto secondAccepted = query(4400, 0x01C6, selectedKey);
    REQUIRE(secondAccepted.Succeeded());
    REQUIRE(secondAccepted.clientPacketSends.size() == 1);
    CHECK(secondAccepted.clientPacketSends[0].packet.payload[0] == 1);
    const auto leaderState = query(4200, 0x01C5, {});
    REQUIRE(leaderState.Succeeded());
    CHECK(leaderState.clientPacketSends[0].packet.payload[12] == 1);
    CHECK(leaderState.clientPacketSends[0].packet.payload[13] == 1);
    const auto joinRefused = coordinator.Invite(
        { 4300, ipc::kPartyJoinRecruitmentCommand, "Recruiter One", 0, true });
    REQUIRE(joinRefused.Succeeded());
    CHECK(joinRefused.action == world::WorldBackendSessionAction::PartyRecruitmentJoinRefused);
    CHECK(joinRefused.backendSends.empty());
    CHECK(ContainsGameMessageTextId(joinRefused.clientPacketSends, 4300, 30548));
    CHECK(registry.GetPartySnapshot(4300)->memberActorIds == std::vector<std::uint32_t>{ 4300 });
    const auto consumed = coordinator.Invite(
        { 4300, ipc::kPartyJoinRecruitmentCommand, "Recruiter One", 0 });
    REQUIRE(consumed.Succeeded());
    CHECK(consumed.action == world::WorldBackendSessionAction::PartyRecruitmentJoinRefused);
    const auto reaccepted = query(4300, 0x01C6, selectedKey);
    REQUIRE(reaccepted.Succeeded());
    REQUIRE(reaccepted.clientPacketSends.size() == 1);
    REQUIRE(reaccepted.clientPacketSends[0].packet.payload[0] == 1);
    const auto joined = coordinator.Invite(
        { 4300, ipc::kPartyJoinRecruitmentCommand, "Recruiter One", 0 });
    REQUIRE(joined.Succeeded());
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    CHECK(joined.backendSends.size() == 2);
    CHECK_FALSE(joined.clientPacketSends.empty());
    CHECK(CountOpcode(joined.clientPacketSends, protocol::MapServerOpcode::RecruiterState) == 0);
    const auto refused = coordinator.Invite(
        { 4400, ipc::kPartyJoinRecruitmentCommand, "Recruiter One", 0 });
    REQUIRE(refused.Succeeded());
    CHECK(refused.action == world::WorldBackendSessionAction::PartyRecruitmentJoinRefused);
    CHECK(refused.clientPacketSends.empty());
    CHECK_FALSE(ContainsGameMessageTextId(refused.clientPacketSends, 4400, 30544));
    CHECK(registry.GetPartySnapshot(4400)->memberActorIds == std::vector<std::uint32_t>{ 4400 });
    const auto gone = query(4300, 0x01C8, selectedPair);
    REQUIRE(gone.Succeeded());
    CHECK(gone.clientPacketSends[0].packet.payload[0x1E0] == 0);
    const auto stale = query(4300, 0x01C6, selectedKey);
    REQUIRE(stale.Succeeded());
    CHECK(stale.clientPacketSends[0].packet.payload[0] == 0);
    REQUIRE(query(4200, 0x01C3, start).Succeeded());
    const auto state = query(4300, 0x01C5, {});
    REQUIRE(state.Succeeded());
    CHECK(state.clientPacketSends[0].packet.payload[12] == 0);
    CHECK(state.clientPacketSends[0].packet.payload[13] == 1);
    REQUIRE(query(4200, 0x01C4, {}).Succeeded());
    const auto ended = query(4300, 0x01C5, {});
    REQUIRE(ended.Succeeded());
    CHECK(ended.clientPacketSends[0].packet.payload[13] == 0);
    CHECK_FALSE(query(4300, 0x0001, {}).Succeeded());
    CHECK_FALSE(query(4300, 0x01C6, {}).Succeeded());
    const auto foreignPacket = protocol::MakeGameMessageSubPacket(0x01C3, 4200, start);
    REQUIRE(foreignPacket);
    const auto foreignStream = protocol::SerializeSubPacket(*foreignPacket);
    REQUIRE(foreignStream);
    CHECK_FALSE(registry.ApplyBackendSocialQuery({ 4300, *foreignStream }).Succeeded());
}

TEST_CASE("Recruitment lifecycle answers state only on request", "[world][recruitment][world-client-session]")
{
    using namespace bahamut;
    world::WorldClientSessionRegistry registry;
    const auto                        routes = MakeRouteTable();
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 184);
    registry.SetSessionName(4200, "Recruiter One");
    registry.SetSessionName(4300, "Member Two");
    JoinParty(registry, 4200, 4300);
    const auto query = [&registry](std::uint32_t actor, std::uint16_t opcode, const std::vector<std::uint8_t>& payload)
    {
        const auto packet = protocol::MakeGameMessageSubPacket(opcode, actor, payload);
        REQUIRE(packet);
        const auto stream = protocol::SerializeSubPacket(*packet);
        REQUIRE(stream);
        return registry.ApplyBackendSocialQuery({ actor, *stream });
    };
    std::vector<std::uint8_t> start(0x1BC, 0);
    start[22] = 1;
    REQUIRE(query(4200, 0x01C3, start).Succeeded());
    for (const auto member : { 4200U, 4300U })
    {
        const auto state = query(member, 0x01C5, {});
        REQUIRE(state.Succeeded());
        REQUIRE(state.clientPacketSends.size() == 1);
        CHECK(state.clientPacketSends[0].packet.payload[13] == 1);
    }

    world::WorldBackendSessionPlan removed;
    bool                           disconnected = false;
    SECTION("disband")
    {
        removed = registry.ApplyBackendPartyLeave({ 4200, true });
    }
    SECTION("promote")
    {
        removed = registry.ApplyBackendPartyModify({ 4200, ipc::kPartyPromoteByActorIdCommand, "", 4300 });
    }
    SECTION("leader leaves")
    {
        removed = registry.ApplyBackendPartyLeave({ 4200, false });
    }
    SECTION("owner disconnects")
    {
        removed      = registry.ApplyClientDisconnect(4200);
        disconnected = true;
    }
    SECTION("owner stops recruitment")
    {
        removed = query(4200, 0x01C4, {});
    }
    SECTION("replacement keeps the current recruiting state")
    {
        const auto replaced = query(4200, 0x01C3, start);
        REQUIRE(replaced.Succeeded());
        CHECK(CountOpcode(replaced.clientPacketSends, protocol::MapServerOpcode::RecruiterState) == 0);
        return;
    }
    REQUIRE(removed.Succeeded());
    CHECK(CountOpcode(removed.clientPacketSends, protocol::MapServerOpcode::RecruiterState) == 0);
    for (const auto member : { 4200U, 4300U })
    {
        if (disconnected && member == 4200)
        {
            continue;
        }
        const auto state = query(member, 0x01C5, {});
        REQUIRE(state.Succeeded());
        REQUIRE(state.clientPacketSends.size() == 1);
        const auto& reply = state.clientPacketSends[0].packet;
        CHECK(ReadUInt32At(reply, 0) == 0);
        CHECK(ReadUInt32At(reply, 4) == 0);
        CHECK(reply.payload[12] == 0);
        CHECK(reply.payload[13] == 0);
    }
}

TEST_CASE("Recruitment listing filled by a join stays closed after the member leaves", "[world][recruitment][world-client-session]")
{
    using namespace bahamut;
    world::WorldClientSessionRegistry registry;
    const auto                        routes = MakeRouteTable();
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 184);
    registry.SetSessionName(4200, "Recruiter One");
    registry.SetSessionName(4300, "Member Two");
    const auto query = [&registry](std::uint32_t actor, std::uint16_t opcode, const std::vector<std::uint8_t>& payload)
    {
        const auto packet = protocol::MakeGameMessageSubPacket(opcode, actor, payload);
        REQUIRE(packet);
        const auto stream = protocol::SerializeSubPacket(*packet);
        REQUIRE(stream);
        return registry.ApplyBackendSocialQuery({ actor, *stream });
    };
    std::vector<std::uint8_t> start(0x1BC, 0);
    start[22]          = 1;
    const auto started = query(4200, 0x01C3, start);
    REQUIRE(started.Succeeded());
    REQUIRE(started.clientPacketSends[0].packet.payload[0] == 1);
    JoinParty(registry, 4200, 4300);
    REQUIRE(registry.ApplyBackendPartyLeave({ 4300, false }).Succeeded());

    const auto state = query(4200, 0x01C5, {});
    REQUIRE(state.Succeeded());
    REQUIRE(state.clientPacketSends.size() == 1);
    CHECK(state.clientPacketSends[0].packet.payload[13] == 0);
}

namespace
{

// Returns the opcodes one trader receives, in plan order.
std::vector<std::uint16_t> TargetOpcodes(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId)
{
    std::vector<std::uint16_t> opcodes;
    for (const bahamut::world::WorldClientPacketSend& send : sends)
    {
        if (send.targetSessionId == targetSessionId)
        {
            opcodes.push_back(send.packet.GameOpcode().value_or(0));
        }
    }
    return opcodes;
}

std::vector<const bahamut::protocol::SubPacket*> TargetPackets(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId)
{
    std::vector<const bahamut::protocol::SubPacket*> packets;
    for (const bahamut::world::WorldClientPacketSend& send : sends)
    {
        if (send.targetSessionId == targetSessionId)
        {
            packets.push_back(&send.packet);
        }
    }
    return packets;
}

void CheckTradeRelationDelete(
    const bahamut::world::WorldBackendSessionPlan& plan,
    std::uint32_t                                  recipient,
    std::uint64_t                                  relationId)
{
    const auto packets = TargetPackets(plan.clientPacketSends, recipient);
    REQUIRE(packets.size() == 1);
    const auto& packet = *packets.front();
    CHECK(HasOpcode(packet, bahamut::protocol::MapServerOpcode::DeleteGroup));
    CHECK(ReadUInt64At(packet, 0x08) == relationId);
    CHECK(ReadUInt64At(packet, 0x18) == relationId);
}

// Reads the big-endian actor param the offer texts carry.
std::optional<std::uint32_t> OfferTextActorParam(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    std::uint16_t                                             textId)
{
    for (const bahamut::world::WorldClientPacketSend& send : sends)
    {
        if (send.targetSessionId != targetSessionId ||
            !HasOpcode(send.packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2) ||
            ReadUInt16At(send.packet, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset) != textId)
        {
            continue;
        }
        const std::vector<std::uint8_t>& payload = send.packet.payload;
        const std::size_t                offset  = bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset;
        if (payload.size() < offset + 5 || payload[offset] != 0x06)
        {
            return std::nullopt;
        }
        return (static_cast<std::uint32_t>(payload[offset + 1]) << 24) |
               (static_cast<std::uint32_t>(payload[offset + 2]) << 16) |
               (static_cast<std::uint32_t>(payload[offset + 3]) << 8) |
               static_cast<std::uint32_t>(payload[offset + 4]);
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("World trade offer sends the request texts", "[world][trade][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    const bahamut::world::WorldBackendSessionPlan offer =
        registry.ApplyBackendTradeOffer(bahamut::ipc::TradeOffer{ 4200, "", 4300 });
    REQUIRE(offer.Succeeded());

    // The inviter reads "You request to trade with" the invitee, and the
    // invitee reads that the inviter wishes to trade.
    CHECK(OfferTextActorParam(offer.clientPacketSends, 4200, 25101) == std::optional<std::uint32_t>(4300));
    CHECK(OfferTextActorParam(offer.clientPacketSends, 4300, 25037) == std::optional<std::uint32_t>(4200));
    CHECK_FALSE(ContainsGameMessageTextId(offer.clientPacketSends, 4200, 25037));
    CHECK_FALSE(ContainsGameMessageTextId(offer.clientPacketSends, 4300, 25101));

    // The text follows the relation roster on each client.
    for (std::uint32_t target : { 4200U, 4300U })
    {
        const std::vector<std::uint16_t> opcodes = TargetOpcodes(offer.clientPacketSends, target);
        const auto                       membersEnd =
            std::find(opcodes.begin(), opcodes.end(), static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupMembersEnd));
        REQUIRE(membersEnd != opcodes.end());
        REQUIRE(membersEnd + 1 != opcodes.end());
        CHECK(*(membersEnd + 1) == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2));
    }
}

TEST_CASE("World trade accept opens the widget for both traders", "[world][trade][world-client-session]")
{
    using bahamut::protocol::MapServerOpcode;

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 193);
    const auto offered = registry.ApplyBackendTradeOffer(bahamut::ipc::TradeOffer{ 4200, "", 4300 });
    REQUIRE(offered.Succeeded());
    REQUIRE(offered.backendSends.size() == 1);
    const auto relationId = std::get<bahamut::ipc::TradeSync>(offered.backendSends[0].message).relationGroupId;

    // Only the invitee's confirmation opens the trade.
    const bahamut::world::WorldBackendSessionPlan inviterAccept =
        registry.ApplyBackendTradeAccept(bahamut::ipc::TradeAccept{ 4200, relationId });
    REQUIRE(inviterAccept.Succeeded());
    CHECK(inviterAccept.clientPacketSends.empty());
    CHECK(inviterAccept.backendSends.empty());

    const bahamut::world::WorldBackendSessionPlan accept =
        registry.ApplyBackendTradeAccept(bahamut::ipc::TradeAccept{ 4300, relationId });
    REQUIRE(accept.Succeeded());
    CHECK(accept.action == bahamut::world::WorldBackendSessionAction::TradeRelationAccepted);
    // The map keeps the transaction it started at offer time.
    CHECK(accept.backendSends.empty());

    const auto op = [](MapServerOpcode opcode)
    {
        return static_cast<std::uint16_t>(opcode);
    };
    const std::vector<std::uint16_t> expected = {
        op(MapServerOpcode::SynchGroupWorkValues),
        op(MapServerOpcode::InventoryBeginChange),
        op(MapServerOpcode::InventorySetBegin),
        op(MapServerOpcode::InventorySetEnd),
        op(MapServerOpcode::InventoryEndChange),
        op(MapServerOpcode::InventoryBeginChange),
        op(MapServerOpcode::InventorySetBegin),
        op(MapServerOpcode::InventorySetEnd),
        op(MapServerOpcode::InventoryEndChange),
        op(MapServerOpcode::KickEvent)
    };

    for (std::uint32_t target : { 4200U, 4300U })
    {
        INFO("target " << target);
        REQUIRE(TargetOpcodes(accept.clientPacketSends, target) == expected);

        const std::vector<const bahamut::protocol::SubPacket*> packets =
            TargetPackets(accept.clientPacketSends, target);

        const auto& invitation = *packets.front();
        CHECK(ReadUInt64At(invitation, 0x00) == relationId);
        CHECK(invitation.payload.at(0x08) == 0x22);
        CHECK(invitation.payload.at(0x09) == 4);
        CHECK(ReadUInt32At(invitation, 0x0A) == 0x7558CE71U);
        CHECK(ReadUInt32At(invitation, 0x0E) == 0U);
        CHECK(invitation.payload.at(0x12) == 0x9A);
        const std::string_view confirmTag = "work/confirmGroupCommand";
        CHECK(std::equal(confirmTag.begin(), confirmTag.end(), invitation.payload.begin() + 0x13));

        const auto resync = registry.BuildWorldGroupWorkUpdatePlan(
            target, bahamut::protocol::map::GroupWorkUpdatePacket{ relationId, "/_init" });
        REQUIRE(resync.Succeeded());
        REQUIRE(resync.clientPacketSends.size() == 1);
        CHECK(resync.clientPacketSends.front().targetSessionId == target);
        const auto& init = resync.clientPacketSends.front().packet;
        CHECK(HasOpcode(init, MapServerOpcode::SynchGroupWorkValues));
        CHECK(ReadUInt64At(init, 0x00) == relationId);
        CHECK(init.payload.at(0x08) == 0x1D);
        CHECK(init.payload.at(0x09) == 8);
        CHECK(ReadUInt32At(init, 0x0A) == 0x29B0C541U);
        CHECK(ReadUInt32At(init, 0x12) == 4200U);
        CHECK(init.payload.at(0x16) == 4);
        CHECK(ReadUInt32At(init, 0x17) == 0x7558CE71U);
        CHECK(ReadUInt32At(init, 0x1B) == 0U);
        CHECK(init.payload.at(0x1F) == 0x88);
        const std::string_view initTag = "/_init";
        CHECK(std::equal(initTag.begin(), initTag.end(), init.payload.begin() + 0x20));

        // Inviter's empty offer package first, then the invitee's, each sourced
        // from its owner.
        const std::uint32_t owners[2] = { 4200, 4300 };
        for (std::size_t index = 0; index < 2; ++index)
        {
            const bahamut::protocol::SubPacket& begin    = *packets[1 + index * 4];
            const bahamut::protocol::SubPacket& setBegin = *packets[2 + index * 4];
            CHECK(begin.header.sourceId == owners[index]);
            CHECK(begin.payload.at(0) == 2);
            CHECK(setBegin.header.sourceId == owners[index]);
            CHECK(ReadUInt32At(setBegin, 0) == owners[index]);
            CHECK(ReadUInt16At(setBegin, 4) == 4);
            CHECK(ReadUInt16At(setBegin, 6) == 0x00FD);
        }

        // commandContent kicked as type 0 on TradeExecuteCommand with
        // (nil, nil, nil, 16, nil, nil, nil, nil, nil).
        const bahamut::protocol::SubPacket& kick = *packets.back();
        CHECK(ReadUInt32At(kick, 0x00) == target);
        CHECK(ReadUInt32At(kick, 0x04) == 0xA0F05E9AU);
        CHECK(kick.payload.at(0x08) == 0);
        const std::string_view eventName = "commandContent";
        CHECK(std::equal(eventName.begin(), eventName.end(), kick.payload.begin() + 0x10));
        const std::vector<std::uint8_t> params = {
            0x05, 0x05, 0x05, 0x00, 0x00, 0x00, 0x00, 0x10, 0x05, 0x05, 0x05, 0x05, 0x05, 0x0F
        };
        CHECK(std::equal(params.begin(), params.end(), kick.payload.begin() + 0x30));
    }
    CHECK(TargetOpcodes(accept.clientPacketSends, 4400).empty());
    const auto outsider = registry.BuildWorldGroupWorkUpdatePlan(
        4400, bahamut::protocol::map::GroupWorkUpdatePacket{ relationId, "/_init" });
    REQUIRE(outsider.Succeeded());
    CHECK(outsider.action == bahamut::world::WorldBackendSessionAction::WorldGroupInitialized);
    CHECK(outsider.clientPacketSends.empty());
    CHECK(outsider.backendSends.empty());

    // Accepted custody lasts until the matching terminal cancel.
    const bahamut::world::WorldBackendSessionPlan repeat =
        registry.ApplyBackendTradeAccept(bahamut::ipc::TradeAccept{ 4300, relationId });
    CHECK(repeat.Succeeded());
    CHECK(repeat.clientPacketSends.empty());
    CheckTradeOfferRefused(registry, bahamut::ipc::TradeOffer{ 4400, "", 4300 }, 25044);
    for (std::uint64_t staleId : { relationId + 1, std::uint64_t{ 0 } })
    {
        const auto stale = registry.ApplyBackendTradeCancel(bahamut::ipc::TradeCancel{ 4300, staleId });
        CHECK(stale.backendSends.empty());
        CHECK(stale.clientPacketSends.empty());
    }
    const auto canceled = registry.ApplyBackendTradeCancel(bahamut::ipc::TradeCancel{ 4300, relationId });
    REQUIRE(canceled.Succeeded());
    REQUIRE(canceled.backendSends.size() == 2);
    REQUIRE(canceled.clientPacketSends.size() == 2);
    CheckTradeRelationDelete(canceled, 4200, relationId);
    CheckTradeRelationDelete(canceled, 4300, relationId);
    CHECK(registry.ApplyBackendTradeOffer(bahamut::ipc::TradeOffer{ 4300, "", 4400 }).Succeeded());
}

TEST_CASE("World departure withdraws the retained Trade roster", "[world][trade][world-client-session]")
{
    using bahamut::protocol::MapServerOpcode;

    auto                                       routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 193);
    StartZoneSession(registry, routes, 4400, 193);
    const auto offered = registry.ApplyBackendTradeOffer({ 4200, "", 4300 });
    REQUIRE(offered.Succeeded());
    const auto relation = std::get<bahamut::ipc::TradeSync>(offered.backendSends.at(0).message).relationGroupId;
    REQUIRE(registry.ApplyBackendTradeAccept({ 4300, relation }).Succeeded());

    SECTION("disconnect withdraws the roster from the surviving client")
    {
        const auto departure = registry.ApplyClientDisconnect(4200);
        REQUIRE(departure.Succeeded());
        CHECK(CountOpcode(departure.clientPacketSends, MapServerOpcode::DeleteGroup) == 1);
        CheckTradeRelationDelete(departure, 4300, relation);
    }

    SECTION("handoff with no prior Map cancel withdraws the roster from both clients")
    {
        const bahamut::ipc::ZoneTransferDestination destination{ 184, 1, 0, 0, 0 };
        const auto                                  handoff = registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, destination }), routes);
        REQUIRE(handoff.Succeeded());
        const auto departure = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(handoff)), routes);
        REQUIRE(departure.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin);
        REQUIRE(departure.backendSend.has_value());
        CHECK(CountOpcode(departure.clientPacketSends, MapServerOpcode::DeleteGroup) == 2);
        CheckTradeRelationDelete(departure, 4200, relation);
        CheckTradeRelationDelete(departure, 4300, relation);
    }

    const auto resync = registry.BuildWorldGroupWorkUpdatePlan(
        4300, bahamut::protocol::map::GroupWorkUpdatePacket{ relation, "/_init" });
    REQUIRE(resync.Succeeded());
    CHECK(resync.clientPacketSends.empty());

    const auto replacement = registry.ApplyBackendTradeOffer({ 4400, "", 4300 });
    REQUIRE(replacement.Succeeded());
    const auto replacementId = std::get<bahamut::ipc::TradeSync>(replacement.backendSends.at(0).message).relationGroupId;
    CHECK(replacementId != relation);
    const auto stale = registry.ApplyBackendTradeCancel({ 4300, relation });
    REQUIRE(stale.Succeeded());
    CHECK(stale.clientPacketSends.empty());
    CHECK(stale.backendSends.empty());
    const auto accept = registry.ApplyBackendTradeAccept({ 4300, replacementId });
    REQUIRE(accept.Succeeded());
    CHECK(CountOpcode(accept.clientPacketSends, MapServerOpcode::KickEvent) == 2);
}

TEST_CASE("World trade accept after a handoff opens no widget", "[world][trade][world-client-session]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    const auto offered = registry.ApplyBackendTradeOffer(bahamut::ipc::TradeOffer{ 4200, "", 4300 });
    REQUIRE(offered.Succeeded());
    REQUIRE(offered.backendSends.size() == 1);
    const auto relationId = std::get<bahamut::ipc::TradeSync>(offered.backendSends[0].message).relationGroupId;

    const bahamut::ipc::ZoneTransferDestination destination{ 184, 1, 0.0F, 0.0F, 0.0F, 0.0F };
    const auto                                  handoff = registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, destination }), routeTable);
    REQUIRE(handoff.Succeeded());
    const auto completed = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(handoff)), routeTable);
    REQUIRE(completed.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin);
    REQUIRE(completed.backendSend.has_value());
    CHECK(registry.GetZoneSession(4200)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });

    // A pair on different maps cannot open one transaction.
    const bahamut::world::WorldBackendSessionPlan accept =
        registry.ApplyBackendTradeAccept(bahamut::ipc::TradeAccept{ 4300, relationId });
    CHECK(accept.Succeeded());
    CHECK(CountOpcode(accept.clientPacketSends, bahamut::protocol::MapServerOpcode::KickEvent) == 0);
    CHECK(CountOpcode(accept.clientPacketSends, bahamut::protocol::MapServerOpcode::InventorySetBegin) == 0);
}

TEST_CASE("accepted World trade releases only its original transfer cancel", "[world][trade][world-client-session]")
{
    auto                                       routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 193);
    StartZoneSession(registry, routes, 4400, 193);
    const auto offered = registry.ApplyBackendTradeOffer({ 4200, "", 4300 });
    REQUIRE(offered.Succeeded());
    const auto relation = std::get<bahamut::ipc::TradeSync>(offered.backendSends.at(0).message).relationGroupId;
    REQUIRE(registry.ApplyBackendTradeAccept({ 4300, relation }).Succeeded());
    const bahamut::ipc::ZoneTransferDestination destination{ 184, 1, 0, 0, 0, 0 };
    const auto                                  handoff = registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, destination }), routes);
    REQUIRE(handoff.Succeeded());
    CheckTradeOfferRefused(registry, { 4400, "", 4300 }, 25044);
    const auto canceled = registry.ApplyBackendTradeCancel({ 4200, relation });
    REQUIRE(canceled.Succeeded());
    REQUIRE(canceled.backendSends.size() == 2);
    for (const auto& backend : canceled.backendSends)
    {
        const auto* sync = std::get_if<bahamut::ipc::TradeSync>(&backend.message);
        REQUIRE(sync != nullptr);
        CHECK(sync->relationGroupId == relation);
        CHECK(sync->cancel);
    }
    const auto completed = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(handoff)), routes);
    REQUIRE(completed.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin);
    REQUIRE(completed.backendSend.has_value());
    CHECK(registry.GetZoneSession(4200)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });
    REQUIRE(completed.clientPacketSends.size() == 1);
    CheckTradeRelationDelete(completed, 4200, relation);
    const auto replacement = registry.ApplyBackendTradeOffer({ 4400, "", 4300 });
    REQUIRE(replacement.Succeeded());
    const auto replacementId = std::get<bahamut::ipc::TradeSync>(replacement.backendSends.at(0).message).relationGroupId;
    CHECK(replacementId != relation);
    CHECK(registry.ApplyBackendTradeCancel({ 4300, relation }).backendSends.empty());
    CHECK(registry.ApplyBackendTradeCancel({ 4200, relation }).backendSends.empty());
    CHECK(registry.ApplyBackendTradeAccept({ 4300, replacementId }).clientPacketSends.size() == 20);
    CHECK(registry.ApplyBackendTradeCancel({ 4300, replacementId }).backendSends.size() == 2);
}

TEST_CASE("World handoff restages only unsent Trade roster deletion", "[world][trade][world-client-session]")
{
    using namespace bahamut::world;
    using bahamut::protocol::MapServerOpcode;
    constexpr std::uint32_t    departing               = 4200;
    constexpr std::uint32_t    companion               = 4300;
    const bool                 serializedBeforeHandoff = GENERATE(false, true);
    const auto                 routes                  = MakeRouteTable();
    WorldClientSessionRegistry registry;
    bahamut::ipc::PeerNonce    nonce{};
    nonce[0] = 3;
    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce);
    nonce[0] = 4;
    registry.BindIpcAssociation({ "127.0.0.2", 1989 }, nonce);
    StartZoneSession(registry, routes, departing, 193);
    StartZoneSession(registry, routes, companion, 193);
    const auto oldScope = registry.CaptureIpcScope(departing);
    REQUIRE(oldScope.kind == bahamut::ipc::MessageScope::Session);

    const auto offered = registry.ApplyBackendTradeOffer({ departing, "", companion });
    REQUIRE(offered.Succeeded());
    const auto relation = std::get<bahamut::ipc::TradeSync>(offered.backendSends.at(0).message).relationGroupId;
    REQUIRE(registry.ApplyBackendTradeAccept({ companion, relation }).Succeeded());

    const bahamut::net::TcpPeer                                    peer{ "127.0.0.1", 6201 };
    const auto                                                     key = bahamut::net::FormatTcpPeer(peer);
    std::unordered_map<std::string, WorldPeerChannel>              channels{ { key, { WorldClientChannel::Zone, departing } } };
    std::unordered_map<std::string, std::uint32_t>                 sessions{ { key, departing } };
    std::unordered_map<std::string, DeferredBackendClientResponse> backend;
    WorldIpcContext                                                context{ registry, routes, sessions, channels, backend };
    const auto                                                     checkSerializedDelete = [&]()
    {
        const auto bytes = BuildPendingBackendResponse(peer, backend, &registry, &channels);
        REQUIRE(bytes.has_value());
        const auto frame = bahamut::protocol::ParseBasePacket(*bytes);
        REQUIRE(frame.Succeeded());
        REQUIRE(frame.packet->subPackets.size() == 1);
        const auto& packet = frame.packet->subPackets.front();
        CHECK(packet.header.targetId == departing);
        CHECK(HasOpcode(packet, MapServerOpcode::DeleteGroup));
        CHECK(ReadUInt64At(packet, 0x08) == relation);
        CHECK(ReadUInt64At(packet, 0x18) == relation);
        CHECK(registry.GetZoneSession(departing)->pendingTradeRosterDeletes.empty());
    };

    REQUIRE_FALSE(registry.GetZoneSession(departing)->pendingRoute.has_value());
    const auto canceled = registry.ApplyBackendTradeCancel({ departing, relation });
    REQUIRE(canceled.Succeeded());
    CheckTradeRelationDelete(canceled, departing, relation);
    CheckTradeRelationDelete(canceled, companion, relation);
    const auto oldDelete = std::find_if(
        canceled.clientPacketSends.begin(), canceled.clientPacketSends.end(), [](const WorldClientPacketSend& send)
        {
            return send.targetSessionId == departing;
        });
    REQUIRE(oldDelete != canceled.clientPacketSends.end());
    REQUIRE(oldDelete->scope == oldScope);
    StashWorldClientPacketSendForDelivery(context, *oldDelete);
    REQUIRE(backend.at(key).scope == oldScope);

    if (serializedBeforeHandoff)
    {
        checkSerializedDelete();
    }

    const auto transfer = registry.ApplyBackendWorldRequestZoneChange(
        IdentifiedZoneRequest(registry, { departing, { 184 } }), routes);
    REQUIRE(transfer.Succeeded());
    const auto arrived = registry.ApplyBackendSessionEndConfirm(
        ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(transfer)), routes);
    REQUIRE(arrived.action == WorldBackendSessionAction::SendSessionBegin);
    const auto newScope = registry.CaptureIpcScope(departing);
    CHECK(newScope.worldRegistrationGeneration == oldScope.worldRegistrationGeneration);
    CHECK(newScope.attachmentGeneration != oldScope.attachmentGeneration);
    CHECK_FALSE(BuildPendingBackendResponse(peer, backend, &registry, &channels).has_value());
    CHECK(backend.empty());

    if (serializedBeforeHandoff)
    {
        CHECK(arrived.clientPacketSends.empty());
    }
    else
    {
        REQUIRE(arrived.clientPacketSends.size() == 1);
        CheckTradeRelationDelete(arrived, departing, relation);
        const auto& currentDelete = arrived.clientPacketSends.front();
        CHECK(currentDelete.scope == newScope);
        StashWorldClientPacketSendForDelivery(context, currentDelete);
        checkSerializedDelete();
        CHECK_FALSE(BuildPendingBackendResponse(peer, backend, &registry, &channels).has_value());
    }
}

TEST_CASE("World friend presence follows admitted identities across maps", "[world][social][world-client-session]")
{
    auto                                       routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 184);
    const bahamut::ipc::SocialPresenceRequest request{ 4200, 0xABC, 9, { 4300, 4400, 0 } };
    const auto                                online = registry.BuildSocialPresencePlan(request);
    REQUIRE(online.Succeeded());
    REQUIRE(online.backendSends.size() == 1);
    const auto first = std::get<bahamut::ipc::SocialPresenceResult>(online.backendSends[0].message);
    CHECK(first.sessionGeneration == request.sessionGeneration);
    CHECK(first.requestId == request.requestId);
    CHECK(first.online == std::vector<std::uint8_t>{ 1, 0, 0 });
    REQUIRE(registry.ApplyClientDisconnect(4300).Succeeded());
    const auto offline = registry.BuildSocialPresencePlan(request);
    CHECK(std::get<bahamut::ipc::SocialPresenceResult>(offline.backendSends[0].message).online ==
          std::vector<std::uint8_t>{ 0, 0, 0 });
    REQUIRE(registry.ApplyClientDisconnect(4200).Succeeded());
    CHECK_FALSE(registry.BuildSocialPresencePlan(request).Succeeded());
}

TEST_CASE("party invite cannot survive either World registration replacement", "[world][party][world-client-session]")
{
    for (const std::uint32_t replaced : { 4200U, 4300U })
    {
        auto                                       routes = MakeRouteTable();
        bahamut::world::WorldClientSessionRegistry registry;
        StartZoneSession(registry, routes, 4200, 193);
        StartZoneSession(registry, routes, 4300, 193);
        REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4300 }).Succeeded());
        const auto oldGeneration = registry.GetZoneSession(replaced)->registrationGeneration;
        const auto disconnect    = registry.ApplyClientDisconnect(replaced);
        REQUIRE(registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(disconnect)), routes).Succeeded());
        StartZoneSession(registry, routes, replaced, 193);
        CHECK(registry.GetZoneSession(replaced)->registrationGeneration != oldGeneration);
        const auto result = registry.ApplyBackendGroupInviteResult({ 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
        CHECK_FALSE(result.Succeeded());
        CHECK(result.backendSends.empty());
        CHECK(result.clientPacketSends.empty());
        CHECK(CountOpcode(disconnect.clientPacketSends, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
        CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 1);
        CHECK(registry.GetPartySnapshot(4300)->memberActorIds.size() == 1);
    }
}

TEST_CASE("party chat authority cannot return after membership replacement", "[world][party][world-client-session]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    for (const std::uint32_t actor : { 4200U, 4300U, 4400U })
    {
        StartZoneSession(registry, routes, actor, 193);
    }
    JoinParty(registry, 4200, 4300);
    JoinParty(registry, 4200, 4400);
    const auto token = registry.GetZoneSession(4200)->partyEntryToken;
    REQUIRE(token.has_value());
    const auto plan = registry.BuildSelectedGroupChatPlan(4200, { *token, "old party message", {} });
    REQUIRE(plan.Succeeded());
    const auto target = std::find_if(plan.clientPacketSends.begin(), plan.clientPacketSends.end(), [](const auto& send)
                                     {
                                         return send.targetSessionId == 4300;
                                     });
    REQUIRE(target != plan.clientPacketSends.end());
    CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(*target, registry));

    SECTION("leave and rejoin")
    {
        REQUIRE(registry.ApplyBackendPartyLeave({ 4300, false }).Succeeded());
    }
    SECTION("kick and rejoin")
    {
        registry.SetSessionName(4300, "Guest");
        REQUIRE(registry.ApplyBackendPartyModify({ 4200, 1, "Guest" }).Succeeded());
    }
    SECTION("disband and rejoin")
    {
        REQUIRE(registry.ApplyBackendPartyLeave({ 4200, true }).Succeeded());
    }
    CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(*target, registry));
    JoinParty(registry, 4200, 4300);
    CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(*target, registry));
    const auto current = registry.BuildSelectedGroupChatPlan(4200,
                                                             { *registry.GetZoneSession(4200)->partyEntryToken, "new party message", {} });
    REQUIRE(current.Succeeded());
    REQUIRE_FALSE(current.clientPacketSends.empty());
    CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(current.clientPacketSends.front(), registry));
}

TEST_CASE("session begin confirm replays the party to the admitting map", "[world][party][world-client-session]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4400, 184);
    JoinParty(registry, 4200, 4400);
    const auto party = registry.GetPartySnapshot(4400);
    REQUIRE(party.has_value());
    const auto confirmed = registry.ApplyBackendSessionBeginConfirm({ 4400, 0 });
    REQUIRE(confirmed.Succeeded());
    REQUIRE_FALSE(confirmed.backendSends.empty());
    bool admitting = false;
    for (const auto& send : confirmed.backendSends)
    {
        const auto* sync = AsMessage<bahamut::ipc::PartySync>(send);
        REQUIRE(sync != nullptr);
        CHECK(sync->partyGroupId == party->groupId);
        CHECK(sync->memberActorIds == party->memberActorIds);
        admitting = admitting || send.target == registry.GetZoneSession(4400)->currentRoute;
    }
    CHECK(admitting);
}

TEST_CASE("party departure publishes retained offline rows and connected leadership", "[world][party][world-client-session]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 193);
    StartZoneSession(registry, routes, 4400, 184);
    StartZoneSession(registry, routes, 4500, 193);
    registry.SetSessionName(4200, "Leader");
    registry.SetSessionName(4300, "Earlier Offline");
    registry.SetSessionName(4400, "Connected");
    JoinParty(registry, 4200, 4300);
    JoinParty(registry, 4200, 4400);
    const auto original = registry.GetPartySnapshot(4200);
    REQUIRE(original.has_value());
    const auto offline = registry.ApplyClientDisconnect(4300);
    REQUIRE(offline.Succeeded());
    CHECK(offline.backendSend.has_value());
    REQUIRE(offline.backendSends.size() == 2);
    CHECK(registry.GetSessionName(4300) == "Earlier Offline");
    const auto* rows = FindClientSend(offline.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::GroupMembersX08);
    REQUIRE(rows != nullptr);
    CHECK(ReadUInt32At(rows->packet, 0x10) == 4200);
    CHECK(ReadUInt32At(rows->packet, 0x40) == 4300);
    CHECK(ReadUInt32At(rows->packet, 0x70) == 4400);
    CHECK(rows->packet.payload[0x1D] == 1);
    CHECK(rows->packet.payload[0x4D] == 0);
    CHECK(rows->packet.payload[0x7D] == 1);
    CHECK(PayloadMatchesString(rows->packet, 0x4E, "Earlier Offline"));
    CHECK(CountTargetOpcode(offline.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    REQUIRE(registry.GetZoneSession(4200)->partyEntryToken.has_value());
    const auto chat = registry.BuildSelectedGroupChatPlan(4200, { *registry.GetZoneSession(4200)->partyEntryToken, "still connected" });
    REQUIRE(chat.Succeeded());
    REQUIRE(chat.clientPacketSends.size() == 1);
    CHECK(chat.clientPacketSends[0].targetSessionId == 4400);
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4500 }).Succeeded());

    const auto departure = registry.ApplyClientDisconnect(4200);
    REQUIRE(departure.Succeeded());
    REQUIRE(departure.backendSends.size() == 1);
    const auto* sync = AsMessage<bahamut::ipc::PartySync>(departure.backendSends[0]);
    REQUIRE(sync != nullptr);
    CHECK(sync->sessionId == 4400);
    CHECK(sync->partyGroupId == original->groupId);
    CHECK(sync->ownerActorId == 4400);
    CHECK(sync->memberActorIds == original->memberActorIds);
    CHECK((departure.backendSends[0].target == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }));
    CHECK(CountTargetOpcode(departure.clientPacketSends, 4500, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
    CHECK_FALSE(registry.ApplyBackendGroupInviteResult({ 4500, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    const auto retained = registry.GetPartySnapshot(4200);
    REQUIRE(retained.has_value());
    CHECK(retained->groupId == original->groupId);
    CHECK(retained->memberActorIds == original->memberActorIds);
    CHECK(retained->leaderActorId == 4400);
    const auto* work = FindClientSend(departure.clientPacketSends, 4400, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues);
    REQUIRE(work != nullptr);
    CHECK(ReadUInt64At(work->packet, 0x0E) == ((std::uint64_t{ 4400 } << 32) | 0xB36F92ULL));
    CHECK(PayloadMatchesString(work->packet, 0x17, "/_init"));
    CHECK_FALSE(ContainsGameMessageTextId(departure.clientPacketSends, 4400, 30427));
}

TEST_CASE("party Login refreshes each live recipient and deduplicates map endpoints", "[world][party][world-client-session]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 193);
    StartZoneSession(registry, routes, 4400, 184);
    registry.SetSessionName(4200, "Original");
    registry.SetSessionName(4300, "Same Map");
    registry.SetSessionName(4400, "Other Map");
    JoinParty(registry, 4200, 4300);
    JoinParty(registry, 4200, 4400);
    const auto group = registry.GetPartySnapshot(4200);
    REQUIRE(group.has_value());
    const auto oldGeneration = registry.GetZoneSession(4200)->registrationGeneration;
    const auto disconnect    = registry.ApplyClientDisconnect(4200);
    REQUIRE(registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(disconnect)), routes).Succeeded());
    StartZoneSession(registry, routes, 4200, 193);
    registry.SetSessionName(4200, "Returned");
    CHECK(registry.GetZoneSession(4200)->registrationGeneration != oldGeneration);
    CHECK(registry.GetPartySnapshot(4200)->leaderActorId == 4300);
    const auto login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), 4200, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    REQUIRE(login.has_value());
    const auto replay = registry.BuildLoginReplayPlan(4200, *login);
    REQUIRE(replay.Succeeded());
    REQUIRE(replay.backendSends.size() == 3);
    for (std::size_t index = 0; index < 2; ++index)
    {
        const auto* sync = AsMessage<bahamut::ipc::PartySync>(replay.backendSends[index]);
        REQUIRE(sync != nullptr);
        CHECK(sync->partyGroupId == group->groupId);
        CHECK(sync->ownerActorId == 4300);
        CHECK(sync->memberActorIds == group->memberActorIds);
    }
    CHECK(replay.backendSends[0].target != replay.backendSends[1].target);
    CHECK(std::holds_alternative<bahamut::ipc::ClientPacketRelay>(replay.backendSends.back().message));
    REQUIRE(replay.clientPacketSends.size() == 17);
    CHECK(replay.clientPacketSends[1].targetSessionId == 4200);
    std::vector<std::uint64_t> membershipGenerations;
    for (std::uint32_t target : { 4200U, 4300U, 4400U })
    {
        CHECK(CountTargetOpcode(replay.clientPacketSends, target, bahamut::protocol::MapServerOpcode::GroupHeader) == 1);
        CHECK(CountTargetOpcode(replay.clientPacketSends, target, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 1);
        const auto* header = FindClientSend(replay.clientPacketSends, target, bahamut::protocol::MapServerOpcode::GroupHeader);
        const auto* rows   = FindClientSend(replay.clientPacketSends, target, bahamut::protocol::MapServerOpcode::GroupMembersX08);
        const auto* work   = FindClientSend(replay.clientPacketSends, target, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues);
        REQUIRE(header != nullptr);
        REQUIRE(rows != nullptr);
        REQUIRE(work != nullptr);
        CHECK(registry.GetZoneSession(target)->partyEntryToken == bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(header->packet));
        CHECK(ReadUInt32At(rows->packet, 0x10) == target);
        CHECK(rows->packet.payload[0x1D] == 1);
        CHECK(rows->packet.payload[0x4D] == 1);
        CHECK(rows->packet.payload[0x7D] == 1);
        const std::size_t returnedIndex = target == 4200 ? 0 : 1;
        CHECK(PayloadMatchesString(rows->packet, 0x1E + 0x30 * returnedIndex, "Returned"));
        CHECK(ReadUInt64At(work->packet, 0x0E) == ((std::uint64_t{ 4300 } << 32) | 0xB36F92ULL));
        CHECK(PayloadMatchesString(work->packet, 0x17, "/_init"));
        CHECK_FALSE(ContainsGameMessageTextId(replay.clientPacketSends, target, 30427));
        membershipGenerations.push_back(registry.GetZoneSession(target)->partyMembershipGeneration);
    }
    const auto repeated = registry.BuildLoginReplayPlan(4200, *login);
    REQUIRE(repeated.Succeeded());
    for (std::size_t index = 0; index < group->memberActorIds.size(); ++index)
    {
        CHECK(registry.GetZoneSession(group->memberActorIds[index])->partyMembershipGeneration == membershipGenerations[index]);
    }
    CHECK(registry.GetPartySnapshot(4200)->leaderActorId == 4300);
}

TEST_CASE("failed Login replay leaves returner and peer party authorization unchanged", "[world][party][world-client-session]")
{
    const auto                                           routes = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::world::WorldClientSessionRegistry           registry(bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 193);
    JoinParty(registry, 4200, 4300);
    const auto disconnect = registry.ApplyClientDisconnect(4200);
    REQUIRE(registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, ConfirmPlannedSessionEnd(disconnect)), routes).Succeeded());
    StartZoneSession(registry, routes, 4200, 193);
    registry.SetSessionActiveLinkshellState(4200, "Missing Shell", 0x8000000000000001ULL);
    const auto beforeReturner = *registry.GetZoneSession(4200);
    const auto beforePeer     = *registry.GetZoneSession(4300);
    REQUIRE_FALSE(beforeReturner.partyEntryToken.has_value());
    repository.db.activeError = true;
    const auto login          = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), 4200, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    REQUIRE(login.has_value());
    const auto replay = registry.BuildLoginReplayPlan(4200, *login);
    CHECK_FALSE(replay.Succeeded());
    CHECK(replay.error == bahamut::world::WorldLoginReplayError::RepositoryFailure);
    CHECK(registry.GetZoneSession(4200)->partyEntryToken == beforeReturner.partyEntryToken);
    CHECK(registry.GetZoneSession(4200)->partyMembershipGeneration == beforeReturner.partyMembershipGeneration);
    CHECK(registry.GetZoneSession(4300)->partyEntryToken == beforePeer.partyEntryToken);
    CHECK(registry.GetZoneSession(4300)->partyMembershipGeneration == beforePeer.partyMembershipGeneration);
    CHECK(CountOpcode(replay.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    CHECK(replay.backendSends.empty());
    repository.db.activeError = false;
    REQUIRE(registry.BuildLoginReplayPlan(4200, *login).Succeeded());
    CHECK(registry.GetZoneSession(4200)->partyEntryToken.has_value());
}

TEST_CASE("unroutable zone change request returns a WorldError to the requesting map", "[world][zone][world-client-session]")
{
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, 4200, 193);

    static constexpr std::uint64_t kMapSessionGeneration = 0x1234000000000077ULL;
    const auto                     expectWorldError      = [](const bahamut::world::WorldBackendSessionPlan& plan, std::uint32_t errorCode)
    {
        CHECK_FALSE(plan.Succeeded());
        CHECK(plan.error == bahamut::world::WorldBackendSessionError::MissingRoute);
        CHECK_FALSE(plan.backendSend.has_value());
        REQUIRE(plan.backendSends.size() == 1);
        CHECK(plan.backendSends[0].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 });
        const auto* error = AsMessage<bahamut::ipc::WorldError>(plan.backendSends[0]);
        REQUIRE(error != nullptr);
        CHECK(error->sessionId == 4200);
        CHECK(error->errorCode == errorCode);
        CHECK(error->sessionGeneration == kMapSessionGeneration);
    };

    const bahamut::ipc::ZoneTransferDestination unrouted{ 999, 2, 1.0F, 2.0F, 3.0F, 4.0F };
    expectWorldError(
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, unrouted, kMapSessionGeneration }), routes),
        bahamut::ipc::kWorldErrorZoneChangeMissingRoute);

    const bahamut::ipc::ZoneTransferDestination noZone{ 0, 2, 1.0F, 2.0F, 3.0F, 4.0F };
    expectWorldError(
        registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4200, noZone, kMapSessionGeneration }), routes),
        bahamut::ipc::kWorldErrorZoneChangeInvalidDestination);

    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);
    REQUIRE(session != nullptr);
    CHECK(session->currentZoneId == 193);
    CHECK(session->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 });
    CHECK_FALSE(session->pendingRoute.has_value());
}

TEST_CASE("recruitment registry stages admission without bypassing authority", "[world][recruitment][world-client-session]")
{
    using namespace bahamut;
    world::WorldClientSessionRegistry registry;
    const auto                        routes = MakeRouteTable();
    RecruitmentCoordinator            coordinator(registry, routes);
    StartZoneSession(registry, routes, 4200, 193);
    StartZoneSession(registry, routes, 4300, 184);
    registry.SetSessionName(4200, "Recruiter One");
    registry.SetSessionName(4300, "Applicant Two");
    const auto relay = [](std::uint32_t actor, std::uint16_t opcode, const std::vector<std::uint8_t>& payload)
    {
        const auto packet = protocol::MakeGameMessageSubPacket(opcode, actor, payload);
        REQUIRE(packet);
        const auto bytes = protocol::SerializeSubPacket(*packet);
        REQUIRE(bytes);
        return ipc::ClientPacketRelay{ actor, *bytes, false };
    };
    std::vector<std::uint8_t> start(0x1BC, 0);
    REQUIRE(protocol::game::support::WriteUInt32At(start, 0, 16));
    start[22] = 1;
    REQUIRE(coordinator.Query(relay(4200, 0x01C3, start)).Succeeded());
    const auto search = coordinator.Query(relay(4300, 0x01C7, std::vector<std::uint8_t>(56, 0)));
    REQUIRE(search.clientPacketSends.size() == 1);
    const auto& rows             = search.clientPacketSends.at(0).packet.payload;
    const auto  acceptance       = relay(4300, 0x01C6, { rows.begin(), rows.begin() + 24 });
    const auto  stagedAcceptance = registry.ApplyBackendSocialQuery(acceptance);
    REQUIRE(stagedAcceptance.recruitmentWork);
    CHECK(stagedAcceptance.clientPacketSends.empty());
    CHECK(stagedAcceptance.backendSends.empty());
    const ipc::PartyInvite join{ 4300, ipc::kPartyJoinRecruitmentCommand, "Recruiter One", 0 };
    CHECK(coordinator.Invite(join).action == world::WorldBackendSessionAction::PartyRecruitmentJoinRefused);
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
    const auto accepted = coordinator.Query(acceptance);
    REQUIRE(accepted.clientPacketSends.size() == 1);
    REQUIRE(accepted.clientPacketSends.at(0).packet.payload.at(0) == 1);
    const auto stagedJoin = registry.ApplyBackendPartyInvite(join);
    REQUIRE(stagedJoin.recruitmentWork);
    CHECK(stagedJoin.clientPacketSends.empty());
    CHECK(stagedJoin.backendSends.empty());
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200 });
    REQUIRE(coordinator.Invite(join).Succeeded());
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    CHECK(coordinator.Invite(join).action == world::WorldBackendSessionAction::PartyRecruitmentJoinRefused);
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds.size() == 2);
}
