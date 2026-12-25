#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "common/db/keyed_fake_database.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/sub_packet_read.h"
#include "harness/world_linkshell_harness.h"
#include "hash/murmur2.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x0006_login.h"
#include "protocol/game/c2s/0x00c8_tell.h"
#include "protocol/game/c2s/0x00c9_party_chat.h"
#include "protocol/game/c2s/0x012d_event_start.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/tell_undelivered.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/character_zone.h"
#include "route/route_table.h"
#include "social/character_social.h"
#include "world/ipc_server.h"
#include "world/listener_handlers.h"
#include "world_packet_processor.h"
#include "zone/zone_record.h"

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

std::optional<bahamut::protocol::SubPacket> MakeLanguageCodeSubPacket(
    std::uint32_t sessionId,
    std::uint32_t languageCode)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(0) || !payload.WriteUInt32(languageCode))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        sessionId,
        payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeWorldSessionReadySubPacket(std::uint32_t sessionId)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(sessionId) || !payload.WriteUInt32(1234))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldSessionReady),
        0,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> MakeWorldPingSubPacket(std::uint32_t sessionId)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(sessionId) || !payload.WriteUInt32(1234))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldPing),
        0,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> MakeForwardedUnknownSubPacket(std::uint32_t sessionId)
{
    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02),
        sessionId,
        {});
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeMapPingSubPacket(
    std::uint32_t sessionId,
    std::uint32_t pingTime)
{
    bahamut::protocol::ByteWriter payload(sizeof(std::uint32_t));
    if (!payload.WriteUInt32(pingTime))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
            sessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeLockTargetSubPacket(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t otherValue)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(otherValue))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget),
            sessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeDiagnosticEventStartSubPacket(
    std::uint32_t    sessionId,
    std::uint32_t    diagnosticIndex,
    std::string_view tail)
{
    constexpr std::size_t kLiveDiagnosticPayloadSize = 0xC8;
    constexpr std::size_t kEventNameFieldSize        = 0x20;

    bahamut::protocol::ByteWriter payload(kLiveDiagnosticPayloadSize);
    std::vector<std::uint8_t>     tailBytes(tail.begin(), tail.end());
    if (!payload.WriteUInt32(diagnosticIndex) || !payload.WriteUInt32(3) || !payload.WriteUInt32(0x30400000) || !payload.WriteUInt32(0) || !payload.WriteUInt8(0x7F))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < kEventNameFieldSize; ++index)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    if (!payload.WriteBytes(tailBytes))
    {
        return std::nullopt;
    }

    while (payload.Size() < payload.Capacity())
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart),
        sessionId,
        payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeGroupWorkUpdateSubPacket(
    std::uint32_t    sessionId,
    std::uint64_t    groupId,
    std::string_view workString)
{
    std::vector<std::uint8_t>     nameBytes(workString.begin(), workString.end());
    bahamut::protocol::ByteWriter payload(sizeof(std::uint64_t) + nameBytes.size() + 1);
    if (!payload.WriteUInt64(groupId) || !payload.WriteBytes(nameBytes) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate),
        sessionId,
        payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakePartyChatSubPacket(
    std::uint32_t    sessionId,
    std::uint32_t    selectedGroupEntryToken,
    std::string_view message)
{
    if (message.size() > bahamut::protocol::world::kPartyChatMessageTextSize)
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> messageField(
        bahamut::protocol::world::kPartyChatMessageTextSize,
        0);
    std::copy(message.begin(), message.end(), messageField.begin());
    const std::array<std::uint8_t, bahamut::protocol::world::kPartyChatOpaqueTailSize> opaqueTail = {
        0x80, 0xFF, 0x01, 0x02
    };
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::world::kPartyChatPayloadSize);
    if (!payload.WriteUInt32(selectedGroupEntryToken) ||
        !payload.WriteBytes(messageField) ||
        !payload.WriteBytes(opaqueTail))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::PartyChat),
        sessionId,
        payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId        = sessionId;
        packet->gameMessage->timestamp = bahamut::protocol::world::kPartyChatSelector;
    }

    return packet;
}

std::optional<std::vector<std::uint8_t>> MakeRequestBytes(
    bahamut::protocol::ConnectionType                connectionType,
    const std::vector<bahamut::protocol::SubPacket>& subPackets)
{
    std::optional<bahamut::protocol::BasePacket> packet = bahamut::protocol::MakeBasePacket(
        connectionType,
        true,
        subPackets,
        11);
    if (!packet.has_value())
    {
        return std::nullopt;
    }

    return bahamut::protocol::SerializeBasePacket(*packet);
}

bool HasStandardSessionFrameClientSends(const bahamut::world::WorldPacketProcessorResult& result)
{
    return result.clientSends.size() == 2 && result.clientSends[0] == bahamut::world::WorldClientSendIntent::SessionReady && result.clientSends[1] == bahamut::world::WorldClientSendIntent::WorldHandshake;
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

std::optional<bahamut::protocol::SubPacket> ParseRelayPacket(const bahamut::ipc::AnyMessage& message)
{
    if (!std::holds_alternative<bahamut::ipc::ClientPacketRelay>(message))
    {
        return std::nullopt;
    }

    bahamut::protocol::SubPacketParseResult parsed = bahamut::protocol::ParseSubPacket(
        std::get<bahamut::ipc::ClientPacketRelay>(message).stream);
    if (!parsed.Succeeded())
    {
        return std::nullopt;
    }

    return parsed.packet;
}

std::string LoginGroupLedger(
    std::string_view                                          label,
    const std::vector<bahamut::world::WorldClientPacketSend>& sends)
{
    std::ostringstream ledger;
    ledger << label << " packet ledger:\n";
    for (std::size_t index = 0; index < sends.size(); ++index)
    {
        const bahamut::world::WorldClientPacketSend& send   = sends[index];
        std::optional<std::uint16_t>                 opcode = send.packet.GameOpcode();
        if (!opcode.has_value())
        {
            continue;
        }

        if (*opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader))
        {
            ledger << " [" << index << "] GroupHeader target=" << send.targetSessionId
                   << " location=" << ReadUInt64At(send.packet, 0x00).value_or(0)
                   << " groupId=" << ReadUInt64At(send.packet, 0x28).value_or(0)
                   << " type=" << ReadUInt32At(send.packet, 0x30).value_or(0)
                   << " members=" << ReadUInt32At(send.packet, 0x74).value_or(0)
                   << '\n';
        }
        else if (*opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues))
        {
            ledger << " [" << index << "] SynchGroupWorkValues target=" << send.targetSessionId
                   << " groupId=" << ReadUInt64At(send.packet, 0x00).value_or(0)
                   << " firstProperty=" << ReadUInt32At(send.packet, 0x0A).value_or(0)
                   << '\n';
        }
    }
    return ledger.str();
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

    const bahamut::world::WorldClientPacketSend& send   = sends[index];
    std::optional<std::uint16_t>                 opcode = send.packet.GameOpcode();
    return send.targetSessionId == targetSessionId && opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage) && ReadUInt32At(send.packet, bahamut::protocol::map::kSendMessageTypeOffset) == bahamut::protocol::map::kMessageTypeGeneralInfo && PayloadMatchesString(send.packet, bahamut::protocol::map::kSendMessageTextOffset, message);
}

void StartZoneSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId,
    std::uint32_t                               zoneId)
{
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routeTable);
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(sessionId);
    BAHAMUT_REQUIRE(sessionFrame.has_value(), "world processor setup session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "world processor setup base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, zoneId, std::nullopt);

    BAHAMUT_REQUIRE(result.Succeeded(), "world processor setup should start zone session");
}

void JoinParty(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable& /*routeTable*/,
    std::uint32_t inviterActorId,
    std::uint32_t inviteeActorId)
{
    bahamut::world::WorldBackendSessionPlan invitePlan =
        registry.ApplyBackendPartyInvite(
            bahamut::ipc::PartyInvite{ inviterActorId, 1, "", inviteeActorId });
    BAHAMUT_REQUIRE(invitePlan.Succeeded(), "world processor party invite should dispatch");

    bahamut::world::WorldBackendSessionPlan acceptPlan =
        bahamut::tests::harness::CompletePartyInvite(registry,
                                                     bahamut::ipc::GroupInviteResult{ inviteeActorId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    BAHAMUT_REQUIRE(acceptPlan.Succeeded(), "world processor party accept should succeed");
}

TEST_CASE("World packet processor zone session frame starts a backend session", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "zone session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "zone session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(result.Succeeded(), "zone session-ID base packet should process");
    BAHAMUT_REQUIRE(result.backendSends.size() == 1, "zone session-ID frame should produce one backend send");

    const bahamut::world::BackendSend& send = result.backendSends[0];
    const bahamut::ipc::SessionBegin&  sent = std::get<bahamut::ipc::SessionBegin>(send.message);

    BAHAMUT_REQUIRE(result.bytesRead == bytes->size(), "zone processor should report consumed base packet size");
    BAHAMUT_REQUIRE(result.sessionId == 4200, "zone processor should preserve session id");
    BAHAMUT_REQUIRE(HasStandardSessionFrameClientSends(result), "zone processor should queue typed session-ID frame client sends");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "zone processor should create zone session");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Chat, 4200), "zone processor should not create chat session");
    BAHAMUT_REQUIRE((send.target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "zone processor should target current zone endpoint");
    BAHAMUT_REQUIRE(sent.isLogin, "zone processor should produce login session begin");
}

TEST_CASE("World packet processor established identity resists a trailing ping spoof", "[world][world-packet-processor]")
{
    constexpr std::uint32_t kAttackerSessionId = 4200;
    constexpr std::uint32_t kVictimSessionId   = 4300;

    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(kAttackerSessionId);
    std::optional<bahamut::protocol::SubPacket> ping         = MakeWorldPingSubPacket(kVictimSessionId);
    BAHAMUT_REQUIRE((sessionFrame.has_value() && ping.has_value()), "spoof base packet subpackets should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame, *ping });
    BAHAMUT_REQUIRE(bytes.has_value(), "spoof base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a trailing ping naming a foreign session should fail the base packet");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "the trailing ping spoof should be reported as a session identity mismatch");
    BAHAMUT_REQUIRE(result.establishedIdentity.has_value(), "a zone session-ID frame should establish the peer identity");
    BAHAMUT_REQUIRE(result.establishedIdentity->channel == bahamut::world::WorldClientChannel::Zone, "the established channel should be Zone");
    BAHAMUT_REQUIRE(result.establishedIdentity->ownedSessionId == kAttackerSessionId, "the established owned session must be the session-ID frame's own session, not the ping's");
    BAHAMUT_REQUIRE(result.sessionId == kVictimSessionId, "the rejected ping should report the foreign id it asserted, for the caller's log line");
}

TEST_CASE("World packet processor chat session frame does not start a backend session", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "chat session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Chat, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "chat session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 0, std::nullopt);

    BAHAMUT_REQUIRE(result.Succeeded(), "chat session-ID base packet should process");
    BAHAMUT_REQUIRE(result.sessionId == 4200, "chat processor should preserve session id");
    BAHAMUT_REQUIRE(HasStandardSessionFrameClientSends(result), "chat processor should queue typed session-ID frame client sends");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "chat session-ID frame should not produce backend send");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Chat, 4200), "chat processor should create chat session");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "chat processor should not create zone session");
}

TEST_CASE("World packet processor zone login forwards to the current map", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);
    std::optional<bahamut::protocol::SubPacket> login        = MakeLanguageCodeSubPacket(4200, 1);

    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value()), "forwarded login setup packets should build");

    std::optional<std::vector<std::uint8_t>> sessionFrameBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(sessionFrameBytes.has_value(), "forwarded login session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult sessionFrameResult =
        bahamut::world::ProcessWorldClientBasePacket(*sessionFrameBytes, registry, routeTable, 193, std::nullopt);
    BAHAMUT_REQUIRE(sessionFrameResult.Succeeded(), "forwarded login setup should start zone session");

    std::optional<std::vector<std::uint8_t>> loginBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "forwarded login base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *loginBytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });
    BAHAMUT_REQUIRE(result.Succeeded(), "forwarded login should process");
    BAHAMUT_REQUIRE(result.backendSends.size() == 2, "forwarded login should sync party then send map login");
    BAHAMUT_REQUIRE(result.clientPacketSends.size() == 2, "forwarded login should send login messages and active linkshell projection");

    const bahamut::ipc::PartySync& partySync = std::get<bahamut::ipc::PartySync>(result.backendSends[0].message);

    std::optional<bahamut::protocol::SubPacket> loginForward = ParseRelayPacket(result.backendSends[1].message);
    BAHAMUT_REQUIRE(loginForward.has_value(), "forwarded login map relay should parse");

    bahamut::protocol::map::LanguageCodePacketParseResult parsed =
        bahamut::protocol::map::ParseLanguageCodePacket(*loginForward);

    BAHAMUT_REQUIRE(result.sessionId == 4200, "forwarded login should preserve session id");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "forwarded login should not send client handshake packets");
    BAHAMUT_REQUIRE((result.backendSends[0].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "forwarded login party sync should target current map route");
    BAHAMUT_REQUIRE((partySync.ownerActorId == 4200 && partySync.memberActorIds == std::vector<std::uint32_t>{ 4200 }), "forwarded login should sync singleton party before LoginReady");
    BAHAMUT_REQUIRE((result.backendSends[1].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "forwarded login should target current map route");
    BAHAMUT_REQUIRE(loginForward->header.targetId == 4200, "forwarded login should preserve target session id");
    BAHAMUT_REQUIRE(LoginReplayMessageMatches(result.clientPacketSends, 0, 4200, "Welcome to Bahamut!"), "forwarded login should send the server greeting first");
    BAHAMUT_REQUIRE(std::none_of(result.clientPacketSends.begin(), result.clientPacketSends.end(), [](const bahamut::world::WorldClientPacketSend& send)
                                 {
                                     return send.packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader);
                                 }),
                    "forwarded singleton login should not advertise a placeholder party roster");
    BAHAMUT_REQUIRE(result.clientPacketSends[1].targetSessionId == 4200, "forwarded login active projection should target login session");
    BAHAMUT_REQUIRE(result.clientPacketSends[1].packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A), "forwarded login should send active linkshell projection");
    BAHAMUT_REQUIRE((parsed.Succeeded() && parsed.packet->languageCode == 1), "forwarded login should preserve language code payload");
}

TEST_CASE("World packet processor rejects a zone login without a session", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> login = MakeLanguageCodeSubPacket(4200, 1);

    BAHAMUT_REQUIRE(login.has_value(), "missing-session login packet should build");

    std::optional<std::vector<std::uint8_t>> loginBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "missing-session login base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *loginBytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing-session login should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::MissingSession, "missing-session login should report missing session");
    BAHAMUT_REQUIRE(result.sessionId == 4200, "missing-session login should preserve session id");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "missing-session login should not send backend packet");
}

TEST_CASE("World packet processor rejects a missing route", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "missing-route session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "missing-route session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 999, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing-route session-ID frame should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::MissingRoute, "missing-route session-ID frame should report missing route");
    BAHAMUT_REQUIRE(result.sessionId == 4200, "missing-route session-ID frame should preserve parsed session id");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "missing-route session-ID frame should not produce backend send");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "missing-route session-ID frame should not create session");
}

TEST_CASE("World packet processor rejects an unsupported connection type", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "unsupported connection session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Unknown, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "unsupported connection base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unsupported connection session-ID frame should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::UnsupportedConnectionType, "unsupported connection session-ID frame should report unsupported connection type");
    BAHAMUT_REQUIRE(result.sessionId == 4200, "unsupported connection session-ID frame should preserve parsed session id");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "unsupported connection session-ID frame should not create zone session");
}

TEST_CASE("World packet processor rejects an invalid session frame", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        {});

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "invalid session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "invalid session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid session-ID frame should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::InvalidPacket, "invalid session-ID frame should report invalid packet");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "invalid session-ID frame should not create session");
}

TEST_CASE("World packet processor rejects a compressed base packet", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);

    BAHAMUT_REQUIRE(sessionFrame.has_value(), "compressed test session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "compressed test base packet should build");

    (*bytes)[1] = 1;

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "compressed world base packet should not process");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::UnsupportedCompressedPacket, "compressed world base packet should report unsupported compression");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4200), "compressed world base packet should not create session");
}

TEST_CASE("World packet processor rejects a malformed base packet", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    std::vector<std::uint8_t>                  bytes(1, 0);

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "malformed world base packet should not process");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::InvalidBasePacket, "malformed world base packet should report invalid base packet");
    BAHAMUT_REQUIRE(result.parseError == bahamut::protocol::PacketParseError::Incomplete, "malformed world base packet should preserve parse error");
}

TEST_CASE("World packet processor rejects an unknown world subpacket", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> unknown = bahamut::protocol::MakeDirectSubPacket(
        0x0009,
        0,
        {});

    BAHAMUT_REQUIRE(unknown.has_value(), "unsupported world subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *unknown });
    BAHAMUT_REQUIRE(bytes.has_value(), "unsupported world base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unsupported world base packet should not process");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::UnsupportedPacket, "unsupported world base packet should report unsupported packet");
    BAHAMUT_REQUIRE(result.bytesRead == bytes->size(), "unsupported world base packet should report consumed packet size");
}

TEST_CASE("World packet processor accepts a world ping without a response", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> ping = MakeWorldPingSubPacket(4200);

    BAHAMUT_REQUIRE(ping.has_value(), "world ping subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Chat, { *ping });
    BAHAMUT_REQUIRE(bytes.has_value(), "world ping base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(result.Succeeded(), "world ping should be accepted as a no-response packet");
    BAHAMUT_REQUIRE(result.sessionId == 0, "a pre-identity world ping should not publish a session id");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "world ping should not build handshake sends");
    BAHAMUT_REQUIRE(result.clientPacketSends.empty(), "world ping should not build client packet sends");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "world ping should not forward to map");
}

TEST_CASE("World packet processor world ping does not block a forwarded map packet", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);
    std::optional<bahamut::protocol::SubPacket> ping         = MakeWorldPingSubPacket(4200);
    std::optional<bahamut::protocol::SubPacket> forwarded    = MakeForwardedUnknownSubPacket(4200);

    BAHAMUT_REQUIRE((sessionFrame.has_value() && ping.has_value() && forwarded.has_value()), "world ping forward setup packets should build");

    std::optional<std::vector<std::uint8_t>> sessionFrameBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(sessionFrameBytes.has_value(), "world ping forward session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult sessionFrameResult =
        bahamut::world::ProcessWorldClientBasePacket(*sessionFrameBytes, registry, routeTable, 193, std::nullopt);
    BAHAMUT_REQUIRE(sessionFrameResult.Succeeded(), "world ping forward setup should start zone session");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *ping, *forwarded });
    BAHAMUT_REQUIRE(bytes.has_value(), "world ping forward base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });
    BAHAMUT_REQUIRE(result.Succeeded(), "world ping should not block forwarded map packet");
    BAHAMUT_REQUIRE(result.backendSends.size() == 1, "world ping forward should send one backend packet");

    std::optional<bahamut::protocol::SubPacket> forwardedPacket = ParseRelayPacket(result.backendSends[0].message);

    BAHAMUT_REQUIRE(result.sessionId == 4200, "world ping forward should preserve session id");
    BAHAMUT_REQUIRE((forwardedPacket.has_value() && forwardedPacket->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02)), "world ping forward should preserve map opcode");
}

TEST_CASE("World packet processor session ready does not block a forwarded map packet", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);
    std::optional<bahamut::protocol::SubPacket> ready        = MakeWorldSessionReadySubPacket(4200);
    std::optional<bahamut::protocol::SubPacket> forwarded    = MakeForwardedUnknownSubPacket(4200);

    BAHAMUT_REQUIRE((sessionFrame.has_value() && ready.has_value() && forwarded.has_value()), "session-ready forward setup packets should build");

    std::optional<std::vector<std::uint8_t>> sessionFrameBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(sessionFrameBytes.has_value(), "session-ready forward session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult sessionFrameResult =
        bahamut::world::ProcessWorldClientBasePacket(*sessionFrameBytes, registry, routeTable, 193, std::nullopt);
    BAHAMUT_REQUIRE(sessionFrameResult.Succeeded(), "session-ready forward setup should start zone session");

    // Keepalive must not abort later packets in the same bundle.
    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *ready, *forwarded });
    BAHAMUT_REQUIRE(bytes.has_value(), "session-ready forward base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });
    BAHAMUT_REQUIRE(result.Succeeded(), "session-ready should not block forwarded map packet");
    BAHAMUT_REQUIRE(result.backendSends.size() == 1, "session-ready forward should send one backend packet");

    std::optional<bahamut::protocol::SubPacket> forwardedPacket = ParseRelayPacket(result.backendSends[0].message);

    BAHAMUT_REQUIRE((forwardedPacket.has_value() && forwardedPacket->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02)), "session-ready forward should preserve map opcode");
}

TEST_CASE("World packet processor party group work update sends the party init", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::world::WorldPartySnapshot> party =
        registry.GetPartySnapshot(4200);
    BAHAMUT_REQUIRE(party.has_value(), "world party group-created should have a singleton party");

    std::optional<bahamut::protocol::SubPacket> groupCreated =
        MakeGroupWorkUpdateSubPacket(4200, party->groupId, "partyGroupWork");
    BAHAMUT_REQUIRE(groupCreated.has_value(), "world party group-created packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *groupCreated });
    BAHAMUT_REQUIRE(bytes.has_value(), "world party group-created base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });
    BAHAMUT_REQUIRE(result.Succeeded(), "world party group-created should process");
    BAHAMUT_REQUIRE(result.clientPacketSends.size() == 1, "world party group-created should send party init work values");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "world party group-created should not forward world-owned party groups to map");

    BAHAMUT_REQUIRE(result.sessionId == 4200, "world party group-created should preserve session id");
    BAHAMUT_REQUIRE(result.clientPacketSends[0].targetSessionId == 4200, "world party init should target the requesting session");
    BAHAMUT_REQUIRE(result.clientPacketSends[0].packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "world party init should use SynchGroupWorkValues");
    BAHAMUT_REQUIRE(party->groupId == 1, "world party id should use the world group allocation");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientPacketSends[0].packet, 0x00) == party->groupId, "world party init should preserve party group id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientPacketSends[0].packet, 0x0A) == bahamut::hash::MurmurHash2("partyGroupWork._globalTemp.owner"), "world party init should send the party owner property");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientPacketSends[0].packet, 0x0E) == ((static_cast<std::uint64_t>(4200) << 32) | 0xB36F92ULL), "world party init should send the packed owner value");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientPacketSends[0].packet, 0x17, "/_init"), "world party init should target /_init");
}

TEST_CASE("World packet processor diagnostic event starts a forward before the party init", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> firstDiagnostic =
        MakeDiagnosticEventStartSubPacket(4200, 0, "#100 ***** Client diagnostic");
    std::optional<bahamut::protocol::SubPacket> secondDiagnostic =
        MakeDiagnosticEventStartSubPacket(4200, 1, "playerPartyGroup");
    std::optional<bahamut::protocol::SubPacket> thirdDiagnostic =
        MakeDiagnosticEventStartSubPacket(4200, 2, "GroupBaseClass:");
    std::optional<bahamut::world::WorldPartySnapshot> party =
        registry.GetPartySnapshot(4200);
    BAHAMUT_REQUIRE(party.has_value(), "world diagnostic/group-init should have a singleton party");

    std::optional<bahamut::protocol::SubPacket> groupCreated =
        MakeGroupWorkUpdateSubPacket(4200, party->groupId, "partyGroupWork");

    BAHAMUT_REQUIRE((firstDiagnostic.has_value() && secondDiagnostic.has_value() && thirdDiagnostic.has_value() && groupCreated.has_value()), "world diagnostic/group-init sequence packets should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(
            bahamut::protocol::ConnectionType::Zone,
            { *firstDiagnostic, *secondDiagnostic, *thirdDiagnostic, *groupCreated });
    BAHAMUT_REQUIRE(bytes.has_value(), "world diagnostic/group-init base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });
    BAHAMUT_REQUIRE(result.Succeeded(), "world diagnostic/group-init sequence should process");
    BAHAMUT_REQUIRE(result.backendSends.size() == 3, "world should forward diagnostic event starts only");
    BAHAMUT_REQUIRE(result.clientPacketSends.size() == 1, "world should answer the party group init after diagnostics");

    for (std::size_t i = 0; i < 3; ++i)
    {
        const bahamut::world::BackendSend&          send      = result.backendSends[i];
        std::optional<bahamut::protocol::SubPacket> forwarded = ParseRelayPacket(send.message);
        BAHAMUT_REQUIRE((send.target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "diagnostic event start should target current map route");
        BAHAMUT_REQUIRE((forwarded.has_value() && forwarded->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart)), "diagnostic event start should preserve event-start opcode");
    }

    BAHAMUT_REQUIRE(result.clientPacketSends[0].packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "group-created should produce a world-owned party init response");
}

TEST_CASE("World packet processor routes a headless Gridania login and late sequence to the Gridania map", "[world][world-packet-processor]")
{
    constexpr std::uint32_t     kSessionId      = 4200;
    constexpr std::uint32_t     kGridaniaZoneId = 166;
    const bahamut::ZoneEndpoint expectedRoute{ "127.0.0.1", 1989 };

    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(kSessionId);
    std::optional<bahamut::protocol::SubPacket> login        = MakeLanguageCodeSubPacket(kSessionId, 1);

    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value()), "headless Gridania fake client setup packets should build");

    std::optional<std::vector<std::uint8_t>> sessionFrameBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(sessionFrameBytes.has_value(), "headless Gridania session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult sessionFrameResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *sessionFrameBytes,
            registry,
            routeTable,
            kGridaniaZoneId,
            std::nullopt);
    BAHAMUT_REQUIRE(sessionFrameResult.Succeeded(), "headless Gridania session-ID frame should start zone session");

    const std::optional<bahamut::world::WorldPeerChannel> sessionIdentity =
        bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    std::optional<std::vector<std::uint8_t>> loginBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "headless Gridania login base packet should build");

    bahamut::world::WorldPacketProcessorResult loginResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *loginBytes,
            registry,
            routeTable,
            kGridaniaZoneId,
            sessionIdentity);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "headless Gridania login should process");
    BAHAMUT_REQUIRE(loginResult.backendSends.size() == 2, "headless Gridania login should sync party then forward map login");
    BAHAMUT_REQUIRE(loginResult.clientPacketSends.size() == 2, "headless Gridania login should send login messages and active linkshell");

    std::optional<bahamut::protocol::SubPacket> firstDiagnostic =
        MakeDiagnosticEventStartSubPacket(
            kSessionId,
            0,
            "#100 ***** Client Script ERROR ***** lpb version: 50463\n"
            "?:0: attempt to index a nil value\n"
            "stack trace:\n"
            " ?:??? => <#2685403137>P");
    std::optional<bahamut::protocol::SubPacket> secondDiagnostic =
        MakeDiagnosticEventStartSubPacket(
            kSessionId,
            1,
            "layerPartyGroup:initAsPartyGroup() [?:120]\n"
            " ?:??? => <#2685403137>PartyGroupBaseClass:init() [?:138]\n"
            " program => <#2685403137>");
    std::optional<bahamut::protocol::SubPacket> thirdDiagnostic =
        MakeDiagnosticEventStartSubPacket(
            kSessionId,
            2,
            "GroupBaseClass:_onInit() [?:383]\n");
    std::optional<bahamut::world::WorldPartySnapshot> party =
        registry.GetPartySnapshot(kSessionId);
    BAHAMUT_REQUIRE(party.has_value(), "headless Gridania should have a singleton party after login");

    std::optional<bahamut::protocol::SubPacket> groupCreated =
        MakeGroupWorkUpdateSubPacket(kSessionId, party->groupId, "/_init");
    std::optional<bahamut::protocol::SubPacket> lockTarget =
        MakeLockTargetSubPacket(kSessionId, 0xC0000000, 0xFFFFFFFF);
    std::optional<bahamut::protocol::SubPacket> ping =
        MakeMapPingSubPacket(kSessionId, 0x03AFC43E);

    BAHAMUT_REQUIRE((firstDiagnostic.has_value() && secondDiagnostic.has_value() && thirdDiagnostic.has_value() && groupCreated.has_value() && lockTarget.has_value() && ping.has_value()), "headless Gridania late-sequence packets should build");

    std::optional<std::vector<std::uint8_t>> lateBytes =
        MakeRequestBytes(
            bahamut::protocol::ConnectionType::Zone,
            { *firstDiagnostic, *secondDiagnostic, *thirdDiagnostic, *groupCreated, *lockTarget, *ping });
    BAHAMUT_REQUIRE(lateBytes.has_value(), "headless Gridania late base packet should build");

    bahamut::world::WorldPacketProcessorResult lateResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *lateBytes,
            registry,
            routeTable,
            kGridaniaZoneId,
            sessionIdentity);
    BAHAMUT_REQUIRE(lateResult.Succeeded(), "headless Gridania late sequence should process");
    BAHAMUT_REQUIRE(lateResult.backendSends.size() == 5, "headless Gridania late sequence should forward diagnostics, target lock, and ping");
    BAHAMUT_REQUIRE(lateResult.clientPacketSends.size() == 1, "headless Gridania late sequence should answer only world-owned party init");

    const std::vector<std::uint16_t> expectedForwardedOpcodes = {
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart),
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart),
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart),
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget),
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping)
    };
    std::vector<bahamut::protocol::SubPacket> forwardedLate;
    for (std::size_t index = 0; index < expectedForwardedOpcodes.size(); ++index)
    {
        const bahamut::world::BackendSend&          send      = lateResult.backendSends[index];
        std::optional<bahamut::protocol::SubPacket> forwarded = ParseRelayPacket(send.message);
        BAHAMUT_REQUIRE(send.target == expectedRoute, "headless Gridania forwarded packet should target Gridania route");
        BAHAMUT_REQUIRE((forwarded.has_value() && forwarded->GameOpcode() == expectedForwardedOpcodes[index]), "headless Gridania forwarded opcode should match expected sequence");

        forwardedLate.push_back(std::move(*forwarded));
    }

    bahamut::protocol::map::EventStartPacketParseResult parsedDiagnostic =
        bahamut::protocol::map::ParseEventStartPacket(forwardedLate[0]);
    std::optional<std::string> diagnosticText =
        parsedDiagnostic.Succeeded()
            ? bahamut::protocol::map::ExtractEventStartDiagnosticText(*parsedDiagnostic.packet)
            : std::nullopt;
    const bahamut::ipc::PartySync& loginPartySync = std::get<bahamut::ipc::PartySync>(loginResult.backendSends[0].message);

    std::optional<bahamut::protocol::SubPacket> loginForward = ParseRelayPacket(loginResult.backendSends[1].message);
    BAHAMUT_REQUIRE(loginForward.has_value(), "headless Gridania login map relay should parse");

    BAHAMUT_REQUIRE(loginResult.backendSends[0].target == expectedRoute, "headless Gridania party sync should target Gridania route");
    BAHAMUT_REQUIRE((loginPartySync.ownerActorId == kSessionId && loginPartySync.memberActorIds == std::vector<std::uint32_t>{ kSessionId }), "headless Gridania login should sync singleton party before map login");
    BAHAMUT_REQUIRE(loginResult.backendSends[1].target == expectedRoute, "headless Gridania login should target Gridania route");
    BAHAMUT_REQUIRE(loginForward->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), "headless Gridania login should forward map login after party sync");
    BAHAMUT_REQUIRE(std::none_of(loginResult.clientPacketSends.begin(), loginResult.clientPacketSends.end(), [](const bahamut::world::WorldClientPacketSend& send)
                                 {
                                     return send.packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader);
                                 }),
                    "headless Gridania singleton login should not replay a placeholder party roster");
    BAHAMUT_REQUIRE((diagnosticText.has_value() && diagnosticText->find("Client Script ERROR") != std::string::npos && diagnosticText->find("attempt to index a nil value") != std::string::npos), "headless Gridania diagnostic should decode client script error text");
    BAHAMUT_REQUIRE(lateResult.clientPacketSends[0].packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "headless Gridania party group-created should produce world-owned init");
    BAHAMUT_REQUIRE(ReadUInt32At(lateResult.clientPacketSends[0].packet, 0x0A) == bahamut::hash::MurmurHash2("partyGroupWork._globalTemp.owner"), "headless Gridania party init should send the owner work value");
    BAHAMUT_REQUIRE(ReadUInt32At(forwardedLate[4], 0) == 0x03AFC43E, "headless Gridania forwarded ping should preserve ping timestamp");
}

TEST_CASE("World packet processor DB-backed Uldah login keeps the party zone aligned", "[world][world-packet-processor]")
{
    constexpr std::uint32_t     kSessionId              = 999905;
    constexpr std::uint32_t     kFallbackGridaniaZoneId = 166;
    constexpr std::uint32_t     kUldahZoneId            = 184;
    const bahamut::ZoneEndpoint expectedRoute{ "127.0.0.2", 1989 };

    bahamut::db::testing::ScopedKeyedFakeDatabase fakeDb;
    fakeDb.db.onSelect(
        std::string(bahamut::world::kLoadCharacterZoneSql),
        { "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
        { bahamut::db::testing::Row{
            static_cast<std::int64_t>(kUldahZoneId), static_cast<std::int64_t>(0), std::string("Test Test"), std::string() } });
    fakeDb.db.onSelect(std::string(bahamut::world::kLoadCharacterJailSql), {}, {});

    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    registry.SetSessionName(kSessionId, "Test Test");

    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(kSessionId);
    std::optional<bahamut::protocol::SubPacket> login =
        MakeLanguageCodeSubPacket(kSessionId, 1);
    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value()), "headless DB-backed Uldah setup packets should build");

    std::optional<std::vector<std::uint8_t>> sessionFrameBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    std::optional<std::vector<std::uint8_t>> loginBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *login });
    BAHAMUT_REQUIRE((sessionFrameBytes.has_value() && loginBytes.has_value()), "headless DB-backed Uldah streams should build");

    bahamut::world::WorldRequestZoneResolveResult zoneResolution =
        bahamut::world::ResolveWorldRequestCurrentZoneId(
            *sessionFrameBytes,
            kFallbackGridaniaZoneId,
            true);
    bahamut::world::WorldRequestZoneResolveResult loginZoneResolution =
        bahamut::world::ResolveWorldRequestCurrentZoneId(
            *loginBytes,
            kFallbackGridaniaZoneId,
            true);
    const std::optional<bahamut::world::WorldPeerChannel> sessionIdentity =
        bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId };

    bahamut::world::WorldPacketProcessorResult sessionFrameResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *sessionFrameBytes,
            registry,
            routeTable,
            zoneResolution.zoneId,
            std::nullopt);
    bahamut::world::WorldPacketProcessorResult loginResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *loginBytes,
            registry,
            routeTable,
            loginZoneResolution.zoneId,
            sessionIdentity);
    const bahamut::world::WorldSession*               session = registry.GetZoneSession(kSessionId);
    std::optional<bahamut::world::WorldPartySnapshot> party =
        registry.GetPartySnapshot(kSessionId);

    INFO(LoginGroupLedger("headless DB-backed Uldah login", loginResult.clientPacketSends));
    BAHAMUT_REQUIRE((zoneResolution.Resolved() && zoneResolution.zoneId == kUldahZoneId), "headless DB-backed Uldah should resolve the selected character zone");
    BAHAMUT_REQUIRE((loginZoneResolution.status == bahamut::world::WorldRequestZoneResolveStatus::FallbackNoSessionId && loginZoneResolution.zoneId == kFallbackGridaniaZoneId), "headless DB-backed Uldah login request should preserve no-session-ID fallback");
    BAHAMUT_REQUIRE(sessionFrameResult.Succeeded(), "headless DB-backed Uldah session-ID frame should process");
    BAHAMUT_REQUIRE((session != nullptr && session->currentZoneId == kUldahZoneId), "headless DB-backed Uldah world session should use character zone");
    BAHAMUT_REQUIRE((!fakeDb.db.calls.empty() && std::get<std::uint32_t>(fakeDb.db.calls[0].params[0]) == kSessionId), "headless DB-backed Uldah character-zone query should bind the session-ID frame session id");
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "headless DB-backed Uldah login should process");
    BAHAMUT_REQUIRE(party.has_value(), "headless DB-backed Uldah should have singleton party");
    BAHAMUT_REQUIRE(loginResult.backendSends.size() == 2, "headless DB-backed Uldah login should sync party then forward map login");
    BAHAMUT_REQUIRE(loginResult.clientPacketSends.size() >= 2, "headless DB-backed Uldah login should include login messages and active linkshell");

    const bahamut::ipc::PartySync& loginPartySync = std::get<bahamut::ipc::PartySync>(loginResult.backendSends[0].message);

    std::optional<bahamut::protocol::SubPacket> loginForward = ParseRelayPacket(loginResult.backendSends[1].message);
    BAHAMUT_REQUIRE(loginForward.has_value(), "headless DB-backed Uldah login map relay should parse");

    std::optional<bahamut::protocol::SubPacket> groupCreated =
        MakeGroupWorkUpdateSubPacket(kSessionId, party->groupId, "/_init");
    BAHAMUT_REQUIRE(groupCreated.has_value(), "headless DB-backed Uldah group-created should build");

    std::optional<std::vector<std::uint8_t>> groupCreatedBytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *groupCreated });
    BAHAMUT_REQUIRE(groupCreatedBytes.has_value(), "headless DB-backed Uldah group-created stream should build");

    bahamut::world::WorldPacketProcessorResult groupCreatedResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *groupCreatedBytes,
            registry,
            routeTable,
            zoneResolution.zoneId,
            sessionIdentity);

    INFO(LoginGroupLedger(
        "headless DB-backed Uldah group-created",
        groupCreatedResult.clientPacketSends));
    BAHAMUT_REQUIRE(loginResult.backendSends[0].target == expectedRoute, "headless DB-backed Uldah party sync should route to Uldah map");
    BAHAMUT_REQUIRE((loginPartySync.partyGroupId == party->groupId && loginPartySync.ownerActorId == kSessionId && loginPartySync.memberActorIds == std::vector<std::uint32_t>{ kSessionId }), "headless DB-backed Uldah login should sync singleton party before map login");
    BAHAMUT_REQUIRE(loginResult.backendSends[1].target == expectedRoute, "headless DB-backed Uldah login should route to Uldah map");
    BAHAMUT_REQUIRE(loginForward->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), "headless DB-backed Uldah login should forward map login after party sync");
    BAHAMUT_REQUIRE(std::none_of(loginResult.clientPacketSends.begin(), loginResult.clientPacketSends.end(), [](const bahamut::world::WorldClientPacketSend& send)
                                 {
                                     return send.packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader);
                                 }),
                    "headless DB-backed Uldah singleton login should not advertise a placeholder party roster");
    BAHAMUT_REQUIRE(groupCreatedResult.Succeeded(), "headless DB-backed Uldah party group-created should process");
    BAHAMUT_REQUIRE(groupCreatedResult.backendSends.empty(), "headless DB-backed Uldah party group-created should stay world-owned");
    BAHAMUT_REQUIRE(groupCreatedResult.clientPacketSends.size() == 1, "headless DB-backed Uldah party group-created should answer one init packet");
    BAHAMUT_REQUIRE(groupCreatedResult.clientPacketSends[0].packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "headless DB-backed Uldah party group-created should answer with work values");
    BAHAMUT_REQUIRE(ReadUInt32At(groupCreatedResult.clientPacketSends[0].packet, 0x0A) == bahamut::hash::MurmurHash2("partyGroupWork._globalTemp.owner"), "headless DB-backed Uldah party init should carry the owner work value");
}

TEST_CASE("World packet processor unknown group work update falls back to the map", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> groupCreated =
        MakeGroupWorkUpdateSubPacket(4200, 0x1122334455667788ULL, "contentGroupWork");
    BAHAMUT_REQUIRE(groupCreated.has_value(), "unknown group-created packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *groupCreated });
    BAHAMUT_REQUIRE(bytes.has_value(), "unknown group-created base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });
    BAHAMUT_REQUIRE(result.Succeeded(), "unknown group-created should process");
    BAHAMUT_REQUIRE(result.backendSends.size() == 1, "unknown group-created should fall back to map forwarding");

    std::optional<bahamut::protocol::SubPacket> forwarded = ParseRelayPacket(result.backendSends[0].message);

    BAHAMUT_REQUIRE(result.sessionId == 4200, "unknown group-created should preserve session id");
    BAHAMUT_REQUIRE(result.clientPacketSends.empty(), "unknown group-created should not emit world init packets");
    BAHAMUT_REQUIRE((result.backendSends[0].target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }), "unknown group-created should target the current map route");
    BAHAMUT_REQUIRE((forwarded.has_value() && forwarded->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate)), "unknown group-created should preserve map opcode");
    BAHAMUT_REQUIRE((forwarded.has_value() && ReadUInt64At(*forwarded, 0x00) == 0x1122334455667788ULL), "unknown group-created should preserve group id payload");
}

TEST_CASE("World packet processor consumes outsider Trade work requests", "[world][trade][world-packet-processor]")
{
    using namespace bahamut::world;
    constexpr std::uint32_t    host     = 4200;
    constexpr std::uint32_t    invitee  = 4300;
    constexpr std::uint32_t    outsider = 4400;
    const auto                 routes   = MakeRouteTable();
    WorldClientSessionRegistry registry;
    StartZoneSession(registry, routes, host, 193);
    StartZoneSession(registry, routes, invitee, 193);
    StartZoneSession(registry, routes, outsider, 193);

    const auto offer = registry.ApplyBackendTradeOffer({ host, "", invitee });
    REQUIRE(offer.Succeeded());
    REQUIRE(offer.backendSends.size() == 1);
    const auto* sync = std::get_if<bahamut::ipc::TradeSync>(&offer.backendSends.front().message);
    REQUIRE(sync != nullptr);
    const auto accepted = registry.ApplyBackendTradeAccept({ invitee, sync->relationGroupId });
    REQUIRE(accepted.Succeeded());
    REQUIRE_FALSE(accepted.clientPacketSends.empty());

    const auto requestInit = [&](std::uint64_t groupId)
    {
        const auto packet = MakeGroupWorkUpdateSubPacket(outsider, groupId, "/_init");
        REQUIRE(packet.has_value());
        const auto bytes = MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *packet });
        REQUIRE(bytes.has_value());
        return ProcessWorldClientBasePacket(*bytes, registry, routes, 193, WorldPeerChannel{ WorldClientChannel::Zone, outsider });
    };

    const auto denied = requestInit(sync->relationGroupId);
    REQUIRE(denied.Succeeded());
    CHECK(denied.sessionId == outsider);
    CHECK(denied.handledPacket);
    CHECK(denied.clientPacketSends.empty());
    CHECK(denied.backendSends.empty());

    constexpr std::uint64_t unknownGroup = 0x1122334455667788ULL;
    const auto              unknown      = requestInit(unknownGroup);
    REQUIRE(unknown.Succeeded());
    CHECK(unknown.sessionId == outsider);
    CHECK_FALSE(unknown.handledPacket);
    CHECK(unknown.clientPacketSends.empty());
    REQUIRE(unknown.backendSends.size() == 1);
    CHECK(unknown.backendSends.front().target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 });
    const auto relay = ParseRelayPacket(unknown.backendSends.front().message);
    REQUIRE(relay.has_value());
    CHECK(relay->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate));
    CHECK(ReadUInt64At(*relay, 0x00) == unknownGroup);
}

TEST_CASE("World packet processor party chat uses recipient tokens and the party snapshot", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);
    StartZoneSession(registry, routeTable, 4400, 184);
    StartZoneSession(registry, routeTable, 4500, 193);

    registry.SetSessionName(4200, "Bahamut Host");
    JoinParty(registry, routeTable, 4200, 4300);
    JoinParty(registry, routeTable, 4200, 4400);

    const bahamut::world::WorldSession* senderSession      = registry.GetZoneSession(4200);
    const bahamut::world::WorldSession* sameZoneRecipient  = registry.GetZoneSession(4300);
    const bahamut::world::WorldSession* crossZoneRecipient = registry.GetZoneSession(4400);
    BAHAMUT_REQUIRE((senderSession != nullptr && senderSession->partyEntryToken.has_value() && sameZoneRecipient != nullptr && sameZoneRecipient->partyEntryToken.has_value() && crossZoneRecipient != nullptr && crossZoneRecipient->partyEntryToken.has_value()), "party roster construction should retain each recipient's Group entry token");

    const std::uint32_t senderToken = *senderSession->partyEntryToken;
    // AT-COMP-007 and AT-CHAT-002: opaque fixed control, with no table/key claim.
    const std::string                           message = std::string(505, 'a') + "\x02\x2E\x04\x02\xF0\xCF\x03";
    std::optional<bahamut::protocol::SubPacket> partyChat =
        MakePartyChatSubPacket(4200, senderToken, message);
    BAHAMUT_REQUIRE(partyChat.has_value(), "party chat packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Chat, { *partyChat });
    BAHAMUT_REQUIRE(bytes.has_value(), "party chat base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Chat, 4200 });

    BAHAMUT_REQUIRE(result.Succeeded(), "selected-group party chat should process");
    BAHAMUT_REQUIRE(result.handledPacket, "selected-group party chat should be world-handled");
    BAHAMUT_REQUIRE(result.sessionId == 4200, "party chat should preserve sender session id");
    BAHAMUT_REQUIRE(result.clientPacketSends.size() == 2, "party chat should target member sessions but not sender or nonmember");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "party chat should stay world-owned");

    const auto checkRecipient = [&](const bahamut::world::WorldClientPacketSend& send)
    {
        const bahamut::world::WorldSession* recipient = registry.GetZoneSession(send.targetSessionId);
        return recipient != nullptr && recipient->partyEntryToken.has_value() &&
               send.targetSessionId != 4200 && send.targetSessionId != 4500 &&
               send.targetChannel == bahamut::world::WorldClientChannel::Chat &&
               send.packet.GameOpcode() == 0x00C9 &&
               ReadUInt32At(send.packet, 0x00) == recipient->partyEntryToken &&
               ReadUInt32At(send.packet, 0x00) != send.targetSessionId &&
               ReadUInt32At(send.packet, 0x00) != recipient->partyGroupId &&
               PayloadMatchesString(send.packet, 0x04, "Bahamut Host") &&
               std::equal(message.begin(), message.end(), send.packet.payload.begin() + 0x24, [](char expected, std::uint8_t actual)
                          {
                              return static_cast<std::uint8_t>(expected) == actual;
                          });
    };
    BAHAMUT_REQUIRE(std::all_of(result.clientPacketSends.begin(), result.clientPacketSends.end(), checkRecipient), "each same-zone and cross-zone recipient should receive its own stored entry token");

    for (std::uint32_t invalidToken : { 4200U, static_cast<std::uint32_t>(senderSession->partyGroupId) })
    {
        const auto invalidPacket = MakePartyChatSubPacket(4200, invalidToken, "wrong token");
        const auto invalidBytes  = MakeRequestBytes(
            bahamut::protocol::ConnectionType::Chat, { *invalidPacket });
        const auto invalid = bahamut::world::ProcessWorldClientBasePacket(
            *invalidBytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Chat, 4200 });
        BAHAMUT_REQUIRE((!invalid.Succeeded() && invalid.error == bahamut::world::WorldPacketProcessorError::InvalidPacket && invalid.clientPacketSends.empty()), "actor and party IDs must not substitute for the selected Group entry token");
    }

    const auto sameZoneQueued = std::find_if(
        result.clientPacketSends.begin(),
        result.clientPacketSends.end(),
        [](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == 4300;
        });
    const auto crossZoneQueued = std::find_if(
        result.clientPacketSends.begin(),
        result.clientPacketSends.end(),
        [](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == 4400;
        });
    const bool queuedInitiallyAuthorized =
        sameZoneQueued != result.clientPacketSends.end() &&
        crossZoneQueued != result.clientPacketSends.end() &&
        bahamut::world::IsWorldClientPacketSendAuthorized(*sameZoneQueued, registry) &&
        bahamut::world::IsWorldClientPacketSendAuthorized(*crossZoneQueued, registry);

    const auto leave = registry.ApplyBackendPartyLeave({ 4400, false });
    const bool membershipChangeRevokedQueuedDelivery =
        crossZoneQueued != result.clientPacketSends.end() &&
        !bahamut::world::IsWorldClientPacketSendAuthorized(*crossZoneQueued, registry);
    const auto afterMembershipChange = bahamut::world::ProcessWorldClientBasePacket(
        *bytes,
        registry,
        routeTable,
        193,
        bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Chat, 4200 });

    const auto disconnect = registry.ApplyClientDisconnect(4300);
    const bool disconnectRevokedQueuedDelivery =
        sameZoneQueued != result.clientPacketSends.end() &&
        !bahamut::world::IsWorldClientPacketSendAuthorized(*sameZoneQueued, registry);
    const auto afterDisconnect = bahamut::world::ProcessWorldClientBasePacket(
        *bytes,
        registry,
        routeTable,
        193,
        bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Chat, 4200 });
    BAHAMUT_REQUIRE(queuedInitiallyAuthorized, "queued party chat should initially remain authorized for current members");
    BAHAMUT_REQUIRE(leave.Succeeded(), "cross-zone member leave should process");
    BAHAMUT_REQUIRE(membershipChangeRevokedQueuedDelivery, "party membership changes should revoke an earlier queued delivery");
    BAHAMUT_REQUIRE((afterMembershipChange.Succeeded() && afterMembershipChange.clientPacketSends.size() == 1 && afterMembershipChange.clientPacketSends[0].targetSessionId == 4300), "later chat should use updated membership and skip the former member");
    BAHAMUT_REQUIRE(disconnect.Succeeded(), "same-zone member disconnect should process");
    BAHAMUT_REQUIRE(disconnectRevokedQueuedDelivery, "disconnect should revoke an earlier queued delivery");
    BAHAMUT_REQUIRE((afterDisconnect.Succeeded() && afterDisconnect.clientPacketSends.empty()), "later chat should skip disconnected recipients");
    BAHAMUT_REQUIRE(result.clientPacketSends.size() == 2, "the earlier delivery plan should retain its intake-time membership snapshot");
}

TEST_CASE("World packet processor party chat requires the chat lane", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> partyChat =
        MakePartyChatSubPacket(4200, 0x10203040, "wrong lane");
    BAHAMUT_REQUIRE(partyChat.has_value(), "wrong-lane party chat packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *partyChat });
    BAHAMUT_REQUIRE(bytes.has_value(), "wrong-lane party chat base packet should build");

    const bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone-lane party chat should be rejected");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::UnsupportedConnectionType, "zone-lane party chat should report UnsupportedConnectionType");
    BAHAMUT_REQUIRE((result.clientPacketSends.empty() && result.backendSends.empty()), "zone-lane party chat should emit no delivery");
}

TEST_CASE("World packet processor party chat serializes recipient-specific tokens", "[world][world-packet-processor]")
{
    const std::array<bahamut::world::WorldSelectedGroupChatRecipient, 2> recipients = {
        bahamut::world::WorldSelectedGroupChatRecipient{ 4300, 0x11112222, 7 },
        bahamut::world::WorldSelectedGroupChatRecipient{ 4400, 0x33334444, 7 }
    };
    const auto sends = bahamut::world::BuildWorldSelectedGroupChatSends(
        "Bahamut Host", "recipient tokens", recipients);
    BAHAMUT_REQUIRE((sends.has_value() && sends->size() == 2), "recipient-specific selected-group sends should build");
    BAHAMUT_REQUIRE((ReadUInt32At((*sends)[0].packet, 0x00) == 0x11112222 && ReadUInt32At((*sends)[1].packet, 0x00) == 0x33334444), "each recipient packet should preserve its own client-local token");
    BAHAMUT_REQUIRE(((*sends)[0].packet.header.sourceId == 0 && (*sends)[1].packet.header.sourceId == 0), "selected-group token must not be substituted into actor authority");
}

TEST_CASE("World packet processor rejects a forward-to-map naming a foreign session id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    std::optional<bahamut::protocol::SubPacket> forwarded = MakeForwardedUnknownSubPacket(4300);
    BAHAMUT_REQUIRE(forwarded.has_value(), "foreign forward-to-map packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *forwarded });
    BAHAMUT_REQUIRE(bytes.has_value(), "foreign forward-to-map base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "a forward-to-map naming a foreign session should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a forward-to-map naming a foreign session should report identity mismatch");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "a rejected forward-to-map should not forward to the map");
}

TEST_CASE("World packet processor rejects a group work update naming a foreign session id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    std::optional<bahamut::protocol::SubPacket> groupUpdate =
        MakeGroupWorkUpdateSubPacket(4300, 0x1122334455667788ULL, "contentGroupWork");
    BAHAMUT_REQUIRE(groupUpdate.has_value(), "foreign group-work-update packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *groupUpdate });
    BAHAMUT_REQUIRE(bytes.has_value(), "foreign group-work-update base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "a group-work-update naming a foreign session should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a group-work-update naming a foreign session should report identity mismatch");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "a rejected group-work-update should not forward to the map");
}

TEST_CASE("World packet processor rejects party chat naming a foreign session id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    std::optional<bahamut::protocol::SubPacket> partyChat =
        MakePartyChatSubPacket(4300, 0x10203040, "spoofed party chat");
    BAHAMUT_REQUIRE(partyChat.has_value(), "foreign party chat packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Chat, { *partyChat });
    BAHAMUT_REQUIRE(bytes.has_value(), "foreign party chat base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Chat, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "a party chat naming a foreign session should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a party chat naming a foreign session should report identity mismatch");
    BAHAMUT_REQUIRE(result.clientPacketSends.empty(), "a rejected party chat should not be routed to any party member");
}

TEST_CASE("World packet processor rejects a login naming a foreign session id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    std::optional<bahamut::protocol::SubPacket> login = MakeLanguageCodeSubPacket(4300, 1);
    BAHAMUT_REQUIRE(login.has_value(), "foreign login packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "foreign login base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "a login naming a foreign session should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a login naming a foreign session should report identity mismatch");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "a rejected login should not forward to the map");
    BAHAMUT_REQUIRE(result.clientPacketSends.empty(), "a rejected login should not send any client packets");
}

TEST_CASE("World packet processor rejects a relay without an established identity", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> forwarded = MakeForwardedUnknownSubPacket(4200);
    BAHAMUT_REQUIRE(forwarded.has_value(), "no-identity forward-to-map packet should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *forwarded });
    BAHAMUT_REQUIRE(bytes.has_value(), "no-identity forward-to-map base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a relay with no established identity should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a relay with no established identity should report identity mismatch");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "a rejected no-identity relay should not forward to the map");
}

TEST_CASE("World packet processor rejects a foreign source id behind an own target id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);
    StartZoneSession(registry, routeTable, 4300, 193);

    std::optional<bahamut::protocol::SubPacket> forwarded = MakeForwardedUnknownSubPacket(4200);
    BAHAMUT_REQUIRE(forwarded.has_value(), "split-id forward-to-map packet should build");

    forwarded->header.sourceId = 4300;

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *forwarded });
    BAHAMUT_REQUIRE(bytes.has_value(), "split-id forward-to-map base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "a foreign sourceId behind an own targetId should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a foreign sourceId behind an own targetId should report identity mismatch");
    BAHAMUT_REQUIRE(result.backendSends.empty(), "a rejected split-id forward should not relay the foreign sourceId to the map");
}

TEST_CASE("World packet processor rejects a session frame with a zero session id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(0);
    BAHAMUT_REQUIRE(sessionFrame.has_value(), "zero-session session-ID frame should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "zero-session session-ID base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a zero-session session-ID frame should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::InvalidPacket, "a zero-session session-ID frame should report an invalid packet");
    BAHAMUT_REQUIRE(!result.establishedIdentity.has_value(), "a zero-session session-ID frame should not establish an identity");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 0), "a zero-session session-ID frame should not create a zone session");
}

TEST_CASE("World packet processor rejects a repeated frame with a different session id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> repeatedFrame = MakeSessionIdSubPacket(4300);
    BAHAMUT_REQUIRE(repeatedFrame.has_value(), "foreign repeated session-ID frame subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *repeatedFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "foreign repeated session-ID frame base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "a repeated session-ID frame naming a foreign session should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a repeated session-ID frame naming a foreign session should report identity mismatch");
    BAHAMUT_REQUIRE(!result.establishedIdentity.has_value(), "a rejected repeated session-ID frame should not publish a new identity");
    BAHAMUT_REQUIRE(!registry.Contains(bahamut::world::WorldClientChannel::Zone, 4300), "a rejected repeated session-ID frame should not create the foreign zone session");
}

TEST_CASE("World packet processor refreshes on a repeated frame with the same session id", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartZoneSession(registry, routeTable, 4200, 193);

    std::optional<bahamut::protocol::SubPacket> repeatedFrame = MakeSessionIdSubPacket(4200);
    BAHAMUT_REQUIRE(repeatedFrame.has_value(), "same-id repeated session-ID frame subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *repeatedFrame });
    BAHAMUT_REQUIRE(bytes.has_value(), "same-id repeated session-ID frame base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });

    BAHAMUT_REQUIRE(result.Succeeded(), "a same-id repeated session-ID frame should process");
    BAHAMUT_REQUIRE((result.establishedIdentity.has_value() && result.establishedIdentity->ownedSessionId == 4200), "a same-id repeated session-ID frame should re-establish the same identity");
}

TEST_CASE("World packet processor processes a session frame and a login in one frame", "[world][world-packet-processor]")
{
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(4200);
    std::optional<bahamut::protocol::SubPacket> login        = MakeLanguageCodeSubPacket(4200, 1);
    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value()), "session-ID frame+login frame subpackets should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame, *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "session-ID frame+login base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 193, std::nullopt);

    BAHAMUT_REQUIRE(result.Succeeded(), "a session-ID frame+login frame should process");
    BAHAMUT_REQUIRE((result.establishedIdentity.has_value() && result.establishedIdentity->ownedSessionId == 4200), "the session-ID frame should establish the frame's identity");
    BAHAMUT_REQUIRE(result.backendSends.size() == 3, "the frame should send session begin, party sync, and the login relay");
    BAHAMUT_REQUIRE(result.clientPacketSends.size() == 2, "the login should still send login messages and linkshell projection");
}

TEST_CASE("World packet processor rolls back login group tokens when a base packet fails", "[world][world-packet-processor]")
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
    registry.SetSessionActiveLinkshellState(4200, "Missing Shell", 0xDEAD);

    std::optional<bahamut::protocol::SubPacket> login = MakeLanguageCodeSubPacket(4200, 1);
    std::optional<bahamut::protocol::SubPacket> unknown =
        bahamut::protocol::MakeDirectSubPacket(0x0009, 0, {});
    BAHAMUT_REQUIRE((login.has_value() && unknown.has_value()), "login plus invalid subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *login, *unknown });
    BAHAMUT_REQUIRE(bytes.has_value(), "login plus invalid base packet should build");

    bahamut::world::WorldPacketProcessorResult result =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, 4200 });
    const std::optional<bahamut::world::WorldLinkshellSnapshot> linkshell =
        registry.GetLinkshellByName("Bahamut Shell");
    const bahamut::world::WorldSession* session = registry.GetZoneSession(4200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a later invalid subpacket should reject the complete base packet");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldPacketProcessorError::UnsupportedPacket, "a later invalid subpacket should report unsupported packet");
    BAHAMUT_REQUIRE(linkshell.has_value(), "the rollback fixture linkshell should load");
    BAHAMUT_REQUIRE((session != nullptr && session->activeLinkshellName.empty() && session->activeLinkshellGroupId == 0), "a rejected base packet must retain successful active-linkshell cleanup");
    BAHAMUT_REQUIRE(!registry.GetPlayerLinkshellEntryToken(4200, linkshell->groupId).has_value(), "a rejected base packet must not retain a discarded login GroupHeader token");
    BAHAMUT_REQUIRE(!registry.GetPlayerLinkshellMembershipGeneration(4200, linkshell->groupId).has_value(), "a rejected base packet must not retain a discarded login membership generation");
}

constexpr std::uint32_t    kTellSenderId   = 0x15;
constexpr std::uint32_t    kTellTargetId   = 0x0F;
constexpr std::string_view kTellSenderName = "Cutewhmgirl Sixseven";
constexpr std::string_view kTellTargetName = "Kronk Pepikrankenitz";

std::optional<bahamut::protocol::SubPacket> MakeTellSubPacket(
    std::uint32_t    sessionId,
    std::string_view targetName,
    std::string_view message)
{
    std::vector<std::uint8_t> payload(bahamut::protocol::world::kTellPayloadSize, 0);
    std::copy(targetName.begin(), targetName.end(), payload.begin());
    std::copy(
        message.begin(),
        message.end(),
        payload.begin() + bahamut::protocol::world::kTellTargetNameSize);
    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Tell),
        sessionId,
        payload);
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeSocialNameSubPacket(
    std::uint32_t                      sessionId,
    bahamut::protocol::MapClientOpcode opcode,
    std::string_view                   name)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::copy(name.begin(), name.end(), payload.begin());
    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(opcode),
        sessionId,
        payload);
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

bahamut::world::WorldPacketProcessorResult ProcessFromPeer(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    bahamut::protocol::ConnectionType           connectionType,
    bahamut::world::WorldClientChannel          channel,
    std::uint32_t                               sessionId,
    const bahamut::protocol::SubPacket&         subPacket)
{
    std::optional<std::vector<std::uint8_t>> bytes = MakeRequestBytes(connectionType, { subPacket });
    if (!bytes.has_value())
    {
        bahamut::world::WorldPacketProcessorResult failed;
        failed.error = bahamut::world::WorldPacketProcessorError::InvalidBasePacket;
        return failed;
    }

    return bahamut::world::ProcessWorldClientBasePacket(
        *bytes,
        registry,
        routeTable,
        193,
        bahamut::world::WorldPeerChannel{ channel, sessionId });
}

void StartTellSessions(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable)
{
    StartZoneSession(registry, routeTable, kTellSenderId, 193);
    StartZoneSession(registry, routeTable, kTellTargetId, 193);

    registry.SetSessionName(kTellSenderId, kTellSenderName);
    registry.SetSessionName(kTellTargetId, kTellTargetName);
}

void StartChatSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId)
{
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdSubPacket(sessionId);
    REQUIRE(sessionFrame.has_value());
    std::optional<std::vector<std::uint8_t>> bytes =
        MakeRequestBytes(bahamut::protocol::ConnectionType::Chat, { *sessionFrame });
    REQUIRE(bytes.has_value());
    REQUIRE(bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routeTable, 0, std::nullopt).Succeeded());
    REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Chat, sessionId));
}

bool IsTellUndelivered(const bahamut::world::WorldClientPacketSend& send)
{
    return send.targetSessionId == kTellSenderId &&
           send.targetChannel == bahamut::world::WorldClientChannel::Chat &&
           send.packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::WorldServerOpcode::TellUndelivered) &&
           send.packet.header.sourceId == kTellSenderId &&
           send.packet.payload == std::vector<std::uint8_t>(bahamut::protocol::world::kTellUndeliveredNameSize, 0);
}

} // namespace

TEST_CASE("world tell delivers to the named target only", "[world][tell][world-packet-processor]")
{
    bahamut::db::testing::ScopedKeyedFakeDatabase saved;
    saved.db.onSelect(std::string(bahamut::social::kLoadBlacklistSql), { "id", "slot", "name", "target_character_id" }, {});
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartTellSessions(registry, routeTable);

    std::string message;
    SECTION("plain message")
    {
        message = "hi";
    }
    SECTION("empty message")
    {
        message = "";
    }
    SECTION("full control-bearing field")
    {
        message = std::string(505, 'a') + "\x02\x2E\x04\x02\xF0\xCF\x03";
    }

    // Lowercase target proves the name lookup ignores case.
    std::optional<bahamut::protocol::SubPacket> tell =
        MakeTellSubPacket(kTellSenderId, "kronk pepikrankenitz", message);
    REQUIRE(tell.has_value());

    const bahamut::world::WorldPacketProcessorResult result = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Chat,
        bahamut::world::WorldClientChannel::Chat,
        kTellSenderId,
        *tell);

    REQUIRE(result.Succeeded());
    CHECK(result.handledPacket);
    CHECK(result.backendSends.empty());
    REQUIRE(result.clientPacketSends.size() == 1);
    const bahamut::world::WorldClientPacketSend& send = result.clientPacketSends[0];
    CHECK(send.targetSessionId == kTellTargetId);
    CHECK(send.targetChannel == bahamut::world::WorldClientChannel::Zone);
    CHECK(send.packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage));
    CHECK(send.packet.header.sourceId == kTellSenderId);
    CHECK(ReadUInt32At(send.packet, bahamut::protocol::map::kSendMessageTypeOffset) ==
          bahamut::protocol::map::kMessageTypeTell);
    CHECK(PayloadMatchesString(send.packet, 0, kTellSenderName));
    CHECK(std::equal(message.begin(), message.end(), send.packet.payload.begin() + bahamut::protocol::map::kSendMessageTextOffset, [](char expected, std::uint8_t actual)
                     {
                         return static_cast<std::uint8_t>(expected) == actual;
                     }));
    if (message.size() < 512)
    {
        CHECK(send.packet.payload[bahamut::protocol::map::kSendMessageTextOffset + message.size()] == 0);
    }
}

TEST_CASE("world tell to an offline name sends the sender the undelivered notice", "[world][tell][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartTellSessions(registry, routeTable);
    StartChatSession(registry, routeTable, kTellSenderId);

    std::optional<bahamut::protocol::SubPacket> tell =
        MakeTellSubPacket(kTellSenderId, "Nobody Online", "hi");
    REQUIRE(tell.has_value());

    const bahamut::world::WorldPacketProcessorResult result = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Zone,
        bahamut::world::WorldClientChannel::Zone,
        kTellSenderId,
        *tell);

    REQUIRE(result.Succeeded());
    CHECK(result.backendSends.empty());
    REQUIRE(result.clientPacketSends.size() == 1);
    CHECK(IsTellUndelivered(result.clientPacketSends[0]));
}

TEST_CASE("world tell drops the undelivered notice without a Chat connection", "[world][tell][world-packet-processor]")
{
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartTellSessions(registry, routeTable);

    std::optional<bahamut::protocol::SubPacket> tell =
        MakeTellSubPacket(kTellSenderId, "Nobody Online", "hi");
    REQUIRE(tell.has_value());

    const bahamut::world::WorldPacketProcessorResult result = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Zone,
        bahamut::world::WorldClientChannel::Zone,
        kTellSenderId,
        *tell);

    REQUIRE(result.Succeeded());
    CHECK(result.handledPacket);
    CHECK(result.backendSends.empty());
    CHECK(result.clientPacketSends.empty());
}

TEST_CASE("world tell honors the target's saved blacklist", "[world][tell][world-packet-processor]")
{
    bahamut::db::testing::ScopedKeyedFakeDatabase saved;
    saved.db.onSelect(std::string(bahamut::social::kLoadBlacklistSql), { "id", "slot", "name", "target_character_id" }, {});
    bahamut::world::RouteTable                 routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartTellSessions(registry, routeTable);
    StartChatSession(registry, routeTable, kTellSenderId);

    std::optional<bahamut::protocol::SubPacket> block = MakeSocialNameSubPacket(
        kTellTargetId, bahamut::protocol::MapClientOpcode::AddBlacklist, kTellSenderName);
    std::optional<bahamut::protocol::SubPacket> unblock = MakeSocialNameSubPacket(
        kTellTargetId, bahamut::protocol::MapClientOpcode::RemoveBlacklist, kTellSenderName);
    std::optional<bahamut::protocol::SubPacket> tell =
        MakeTellSubPacket(kTellSenderId, kTellTargetName, "hi");
    REQUIRE((block.has_value() && unblock.has_value() && tell.has_value()));

    const bahamut::world::WorldPacketProcessorResult blocked = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Zone,
        bahamut::world::WorldClientChannel::Zone,
        kTellTargetId,
        *block);
    REQUIRE(blocked.Succeeded());
    CHECK(blocked.backendSends.size() == 1);
    CHECK(!registry.IsBlacklistedBy(kTellTargetId, "cutewhmgirl sixseven"));
    saved.db.onSelect(std::string(bahamut::social::kLoadBlacklistSql),
                      { "id", "slot", "name", "target_character_id" },
                      { { std::uint64_t(7), std::uint64_t(7), std::string(kTellSenderName), std::uint64_t(kTellSenderId) } });
    CHECK(registry.IsBlacklistedBy(kTellTargetId, "cutewhmgirl sixseven"));

    const bahamut::world::WorldPacketProcessorResult refused = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Zone,
        bahamut::world::WorldClientChannel::Zone,
        kTellSenderId,
        *tell);
    REQUIRE(refused.Succeeded());
    REQUIRE(refused.clientPacketSends.size() == 1);
    CHECK(IsTellUndelivered(refused.clientPacketSends[0]));

    // Blocked and offline targets get the same notice.
    std::optional<bahamut::protocol::SubPacket> offlineTell =
        MakeTellSubPacket(kTellSenderId, "Nobody Online", "hi");
    REQUIRE(offlineTell.has_value());
    const bahamut::world::WorldPacketProcessorResult offline = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Zone,
        bahamut::world::WorldClientChannel::Zone,
        kTellSenderId,
        *offlineTell);
    REQUIRE(offline.clientPacketSends.size() == 1);
    CHECK(offline.clientPacketSends[0].packet.payload == refused.clientPacketSends[0].packet.payload);
    CHECK(offline.clientPacketSends[0].packet.GameOpcode() == refused.clientPacketSends[0].packet.GameOpcode());
    CHECK(offline.clientPacketSends[0].packet.header.sourceId == refused.clientPacketSends[0].packet.header.sourceId);

    const bahamut::world::WorldPacketProcessorResult unblocked = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Zone,
        bahamut::world::WorldClientChannel::Zone,
        kTellTargetId,
        *unblock);
    REQUIRE(unblocked.Succeeded());
    CHECK(registry.IsBlacklistedBy(kTellTargetId, kTellSenderName));
    saved.db.onSelect(std::string(bahamut::social::kLoadBlacklistSql), { "id", "slot", "name", "target_character_id" }, {});

    const bahamut::world::WorldPacketProcessorResult delivered = ProcessFromPeer(
        registry,
        routeTable,
        bahamut::protocol::ConnectionType::Zone,
        bahamut::world::WorldClientChannel::Zone,
        kTellSenderId,
        *tell);
    REQUIRE(delivered.Succeeded());
    REQUIRE(delivered.clientPacketSends.size() == 1);
    CHECK(delivered.clientPacketSends[0].targetSessionId == kTellTargetId);
}

TEST_CASE("typed tell delivery rechecks saved blocking and peer custody", "[world][tell][ipc][world-packet-processor]")
{
    bahamut::db::testing::ScopedKeyedFakeDatabase saved;
    const auto                                    empty = [&]()
    {
        saved.db.onSelect(std::string(bahamut::social::kLoadBlacklistSql),
                          { "id", "slot", "name", "target_character_id" },
                          {});
    };
    empty();
    auto                                       routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartTellSessions(registry, routes);
    const auto plan = registry.BuildTellPlan(kTellSenderId, { std::string(kTellTargetName), "queued" });
    REQUIRE(plan.Succeeded());
    REQUIRE(plan.clientPacketSends.size() == 1);
    const auto send = plan.clientPacketSends.front();
    REQUIRE(send.tellAuthorization.has_value());
    CHECK(registry.IsTellDeliveryAuthorized(send));
    const bahamut::net::TcpPeer                                       peer{ "127.0.0.1", 6291 };
    const auto                                                        key = bahamut::net::FormatTcpPeer(peer);
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers;
    peers[key] = { bahamut::world::WorldClientChannel::Zone, kTellTargetId };
    bahamut::world::PendingWorldClientPackets pending;
    bahamut::world::QueueCrossPeerWorldClientPackets("sender", plan.clientPacketSends, peers, pending, bahamut::world::kWorldPendingClientPacketByteLimit, &registry);
    REQUIRE(pending.size() == 1);
    saved.db.onSelect(std::string(bahamut::social::kLoadBlacklistSql),
                      { "id", "slot", "name", "target_character_id" },
                      { { std::uint64_t(7), std::uint64_t(7), std::string("Former Sender Name"), std::uint64_t(kTellSenderId) } });
    CHECK(!registry.IsTellDeliveryAuthorized(send));
    CHECK(!bahamut::world::BuildPendingWorldClientResponse(peer, pending, registry, &peers).has_value());
    CHECK(pending.empty());
    empty();
    bahamut::world::QueueCrossPeerWorldClientPackets("sender", plan.clientPacketSends, peers, pending, bahamut::world::kWorldPendingClientPacketByteLimit, &registry);
    peers[key].ownedSessionId = kTellSenderId;
    CHECK(!bahamut::world::BuildPendingWorldClientResponse(peer, pending, registry, &peers).has_value());
    CHECK(pending.empty());
    peers[key].ownedSessionId = kTellTargetId;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> backend;
    std::unordered_map<std::string, std::uint32_t>                                 peerSessions{ { key, kTellTargetId } };
    bahamut::world::WorldIpcContext                                                context{ registry, routes, peerSessions, peers, backend };
    bahamut::world::StashWorldClientPacketSendForDelivery(context, send);
    REQUIRE(backend.contains(key));
    REQUIRE(backend.at(key).authorizedClientSends.contains(0));
    REQUIRE(backend.at(key).authorizedClientSends.at(0).tellAuthorization.has_value());
    CHECK(backend.at(key).authorizedClientSends.at(0).targetChannel == bahamut::world::WorldClientChannel::Zone);
    CHECK(backend.at(key).authorizedClientSends.at(0).tellAuthorization->senderGeneration == send.tellAuthorization->senderGeneration);
    const auto disconnect = registry.ApplyClientDisconnect(kTellTargetId);
    REQUIRE(disconnect.backendSend.has_value());
    const auto end = std::get<bahamut::ipc::SessionEnd>(disconnect.backendSend->message);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ kTellTargetId, 0, 0, end.worldRegistrationGeneration }, routes).Succeeded());
    StartZoneSession(registry, routes, kTellTargetId, 193);
    registry.SetSessionName(kTellTargetId, kTellTargetName);
    CHECK(!registry.IsTellDeliveryAuthorized(send));
    CHECK(!bahamut::world::BuildPendingBackendResponse(peer, backend, &registry, &peers).has_value());
    CHECK(backend.empty());
}

TEST_CASE("World relay and drain capture the creation attachment", "[world][world-packet-processor]")
{
    using namespace bahamut::world;
    const auto                 routes = MakeRouteTable();
    WorldClientSessionRegistry registry;
    bahamut::ipc::PeerNonce    nonce{};
    nonce[0] = 3;
    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce);
    const auto sessionFrame = MakeSessionIdSubPacket(4200);
    REQUIRE(sessionFrame);
    const auto sessionFrameBytes = MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *sessionFrame });
    REQUIRE(sessionFrameBytes);
    const auto admission = ProcessWorldClientBasePacket(*sessionFrameBytes, registry, routes, 193, std::nullopt);
    REQUIRE(admission.establishedIdentity);
    REQUIRE(admission.backendSends.size() == 1);
    const auto scope  = admission.backendSends.front().scope;
    const auto packet = MakeForwardedUnknownSubPacket(4200);
    REQUIRE(packet);
    const auto bytes = MakeRequestBytes(bahamut::protocol::ConnectionType::Zone, { *packet });
    REQUIRE(bytes);
    const auto relay = ProcessWorldClientBasePacket(*bytes, registry, routes, 193, admission.establishedIdentity);
    REQUIRE(relay.backendSends.size() == 1);
    CHECK(relay.backendSends.front().scope == scope);
    const auto drain = BuildPendingSendDrainBackendSend(4200, registry.GetZoneSession(4200), true);
    REQUIRE(drain);
    CHECK(drain->scope == scope);
    const auto endPlan = registry.ApplyClientDisconnect(4200);
    REQUIRE(endPlan.backendSend);
    CHECK(endPlan.backendSend->scope == scope);
    CHECK(relay.backendSends.front().scope == scope);
    CHECK(drain->scope == scope);
    CHECK_FALSE(registry.MatchesIpcScope(scope));
    CHECK(registry.MatchesIpcScope(scope, true));
}

TEST_CASE("World-built messages carry the server clock", "[world][tell][world-packet-processor]")
{
    bahamut::db::testing::ScopedKeyedFakeDatabase saved;
    saved.db.onSelect(std::string(bahamut::social::kLoadBlacklistSql),
                      { "id", "slot", "name", "target_character_id" },
                      {});
    auto                                       routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartTellSessions(registry, routes);
    const auto now = []()
    {
        return static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    };
    const std::uint32_t before = now();

    const auto plan = registry.BuildTellPlan(kTellSenderId, { std::string(kTellTargetName), "clock" });

    REQUIRE(plan.clientPacketSends.size() == 1);
    REQUIRE(plan.clientPacketSends.front().packet.gameMessage.has_value());
    CHECK(plan.clientPacketSends.front().packet.gameMessage->timestamp >= before);
    CHECK(plan.clientPacketSends.front().packet.gameMessage->timestamp <= now());

    // The chat lane's selector is a literal and stays.
    std::vector<bahamut::world::WorldSelectedGroupChatRecipient> recipients(2);
    recipients[0].sessionId     = kTellTargetId;
    recipients[0].groupKind     = bahamut::world::WorldClientPacketSend::SelectedGroupAuthorization::Kind::PlayerLinkshell;
    recipients[0].targetChannel = bahamut::world::WorldClientChannel::Zone;
    recipients[0].linkshellSlot = 0;
    recipients[1].sessionId     = kTellTargetId;
    recipients[1].entryToken    = 1;
    const auto chat             = bahamut::world::BuildWorldSelectedGroupChatSends("Sender", "clock", recipients, kTellSenderId);

    REQUIRE(chat.has_value());
    REQUIRE(chat->size() == 2);
    CHECK((*chat)[0].packet.gameMessage->timestamp >= before);
    CHECK((*chat)[1].packet.gameMessage->timestamp == bahamut::protocol::world::kPartyChatSelector);
}
