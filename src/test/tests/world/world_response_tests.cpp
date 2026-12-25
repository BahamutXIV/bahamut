#include "harness/scoped_ipc_fixture.h"
#include <catch2/catch_test_macros.hpp>

#include "common/db/fake_database.h"
#include "deferred_backend_response.h"
#include "harness/require.h"
#include "harness/world_linkshell_harness.h"
#include "ipc_server.h"
#include "protocol/game/c2s/0x00c9_party_chat.h"
#include "session_response.h"
#include "world/listener_handlers.h"
#include "world/world_peer.h"
#include "world_packet_processor.h"

#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x00c9_selected_group_chat.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x017d_group_members_begin.h"
#include "protocol/game/s2c/0x017e_group_members_end.h"
#include "protocol/game/s2c/0x018a_unknown_0x18a.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/character_zone.h"
#include "route/route_table.h"
#include "world_engine.h"
#include "world_session_key.h"
#include "zone/zone_record.h"

#include <concurrentqueue.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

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

std::optional<std::uint32_t> ReadUInt32At(
    std::span<const std::uint8_t> bytes,
    std::size_t                   offset)
{
    if (offset > bytes.size() || bytes.size() - offset < sizeof(std::uint32_t))
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(bytes.subspan(offset));
    return reader.ReadUInt32();
}

// Header, begin, one member body and end: the roster shape map sends for a party.
std::vector<bahamut::protocol::SubPacket> MakePartyRosterPackets(
    std::uint32_t sessionId,
    std::uint64_t groupId,
    std::uint64_t sequenceId)
{
    constexpr std::uint32_t kUldahZoneId = 184;

    bahamut::protocol::map::GroupHeader partyGroup;
    partyGroup.groupId     = groupId;
    partyGroup.typeId      = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    partyGroup.groupName   = "partyGroup";
    partyGroup.memberCount = 1;

    const std::vector<bahamut::protocol::map::GroupMember> members = {
        { sessionId, -1, 0, false, true, "Test Test" }
    };

    std::optional<bahamut::protocol::SubPacket> header =
        bahamut::protocol::map::BuildGroupHeaderPacket(sessionId, kUldahZoneId, sequenceId, partyGroup);
    std::optional<bahamut::protocol::SubPacket> begin =
        bahamut::protocol::map::BuildGroupMembersBeginPacket(sessionId, kUldahZoneId, sequenceId, groupId, 1);
    std::optional<bahamut::protocol::SubPacket> body =
        bahamut::protocol::map::BuildGroupMembersX08Packet(sessionId, kUldahZoneId, sequenceId, members);
    std::optional<bahamut::protocol::SubPacket> end =
        bahamut::protocol::map::BuildGroupMembersEndPacket(sessionId, kUldahZoneId, sequenceId, groupId);
    REQUIRE((header.has_value() && begin.has_value() && body.has_value() && end.has_value()));
    return { *header, *begin, *body, *end };
}

std::optional<bahamut::protocol::SubPacket> MakeWorldGroupInitPacket(
    std::uint32_t sessionId,
    std::uint64_t groupId)
{
    const std::vector<bahamut::protocol::map::GroupWorkValue> workValues = {
        bahamut::protocol::map::MakeGroupWorkUInt64(0x9DCE039D, 0x12345678)
    };
    return bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(sessionId, groupId, "/_init", workValues);
}

bahamut::world::RouteTable MakeDisconnectRouteTable()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } }
    };

    bahamut::world::RouteTableBuildResult result = bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

std::optional<bahamut::protocol::SubPacket> MakeDisconnectSessionIdSubPacket(std::uint32_t sessionId)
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

std::optional<bahamut::protocol::SubPacket> MakeFirstWireRelaySubPacket(
    std::uint32_t assertedSessionId)
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02),
            assertedSessionId,
            {});
    if (packet.has_value())
    {
        packet->header.targetId = assertedSessionId;
    }
    return packet;
}

void StartDisconnectZoneSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId)
{
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routeTable);
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeDisconnectSessionIdSubPacket(sessionId);
    BAHAMUT_REQUIRE(sessionFrame.has_value(), "disconnect test session-ID frame should build");

    bahamut::world::WorldClientSessionPlan plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable);
    BAHAMUT_REQUIRE(plan.Succeeded(), "disconnect test zone session-ID frame should succeed");
}

void JoinDisconnectParty(
    bahamut::world::WorldClientSessionRegistry& registry,
    std::uint32_t                               inviterActorId,
    std::uint32_t                               inviteeActorId)
{
    const auto invite = registry.ApplyBackendPartyInvite(
        { inviterActorId, 1, "", inviteeActorId });
    const auto accept = bahamut::tests::harness::CompletePartyInvite(registry,
                                                                     { inviteeActorId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 });
    BAHAMUT_REQUIRE((invite.Succeeded() && accept.Succeeded()), "queued-chat test party join should succeed");
}

TEST_CASE("World session frame response builds the bootstrap packets", "[world][world-response]")
{
    std::vector<bahamut::world::WorldClientSendIntent> intents = {
        bahamut::world::WorldClientSendIntent::SessionReady,
        bahamut::world::WorldClientSendIntent::WorldHandshake
    };

    bahamut::world::WorldResponseBuildResult result =
        bahamut::world::BuildWorldResponsePackets(intents, 4200, 1234, 5678);

    BAHAMUT_REQUIRE(result.Succeeded(), "world response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 2, "world response should build two base packets");

    const bahamut::protocol::BasePacket& readyBase     = result.packets[0];
    const bahamut::protocol::BasePacket& handshakeBase = result.packets[1];
    const bahamut::protocol::SubPacket&  ready         = readyBase.subPackets[0];
    const bahamut::protocol::SubPacket&  handshake     = handshakeBase.subPackets[0];

    BAHAMUT_REQUIRE(readyBase.header.isAuthenticated, "session-ready base packet should be authenticated");
    BAHAMUT_REQUIRE(!readyBase.header.isCompressed, "session-ready base packet should not be compressed");
    BAHAMUT_REQUIRE(readyBase.header.connectionType == bahamut::protocol::ConnectionType::Unknown, "session-ready base packet should preserve the unset connection type");
    BAHAMUT_REQUIRE(ready.header.type == static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldSessionReady), "session-ready subpacket should use the 0x0007 type");
    BAHAMUT_REQUIRE(ready.header.sourceId == 0, "session-ready source should be zero");
    BAHAMUT_REQUIRE(ready.header.targetId == 4200, "session-ready target should be the client session");
    BAHAMUT_REQUIRE(ready.header.subpacketSize == 0x18, "session-ready record should match the expected size");
    BAHAMUT_REQUIRE(ReadUInt32At(ready.payload, 0) == bahamut::world::kWorldSessionReadyActorId, "session-ready payload should carry the world session-ready actor id");
    BAHAMUT_REQUIRE(ReadUInt32At(ready.payload, 4) == 1234, "session-ready payload should carry timestamp");
    BAHAMUT_REQUIRE(handshakeBase.header.isAuthenticated, "handshake base packet should be authenticated");
    BAHAMUT_REQUIRE(handshake.header.type == static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldHandshake), "handshake subpacket should use the 0x0002 type");
    BAHAMUT_REQUIRE(handshake.header.targetId == 4200, "handshake target should be the client session");
    BAHAMUT_REQUIRE(handshake.payload.size() == 0x28, "handshake payload should match the expected template size");
    BAHAMUT_REQUIRE(ReadUInt32At(handshake.payload, 0) == 4200, "handshake payload should start with session id");
    BAHAMUT_REQUIRE(ReadUInt32At(handshake.payload, 4) == 0x2BAFD6C8, "handshake payload should retain the expected template bytes");
}

TEST_CASE("World ping response builds a packet for the session id", "[world][world-response]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::world::BuildWorldPingPacket(4200, 1234);

    BAHAMUT_REQUIRE(packet.has_value(), "world ping packet should build");
    BAHAMUT_REQUIRE(packet->header.type == static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldPing), "world ping packet should use the 0x0008 type");
    BAHAMUT_REQUIRE(packet->header.targetId == 4200, "world ping target should be session id");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x18, "world ping record should match the expected size");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, 0) == 4200, "world ping payload should start with session id");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, 4) == 1234, "world ping payload should carry timestamp");
}

TEST_CASE("World response serialization concatenates the base packets", "[world][world-response]")
{
    std::vector<bahamut::world::WorldClientSendIntent> intents = {
        bahamut::world::WorldClientSendIntent::SessionReady,
        bahamut::world::WorldClientSendIntent::WorldHandshake
    };

    bahamut::world::WorldResponseBuildResult result =
        bahamut::world::BuildWorldResponsePackets(intents, 4200, 1234, 5678);
    std::optional<std::vector<std::uint8_t>> bytes =
        bahamut::world::SerializeWorldResponsePackets(result.packets);

    BAHAMUT_REQUIRE(bytes.has_value(), "world response should serialize");

    bahamut::protocol::BasePacketParseResult first =
        bahamut::protocol::ParseBasePacket(*bytes);
    BAHAMUT_REQUIRE(first.Succeeded(), "serialized first base packet should parse");

    bahamut::protocol::BasePacketParseResult second =
        bahamut::protocol::ParseBasePacket(
            std::span<const std::uint8_t>(*bytes).subspan(first.bytesRead));

    BAHAMUT_REQUIRE(second.Succeeded(), "serialized second base packet should parse");
    BAHAMUT_REQUIRE(first.bytesRead + second.bytesRead == bytes->size(), "serialized response should contain exactly two base packets");
}

// Each hold test owns its session id: initialized world groups are remembered per session.
TEST_CASE("Deferred backend party roster end waits for the world group init before continuing", "[world][world-response]")
{
    constexpr std::uint32_t kSessionId      = 0x5A1001;
    constexpr std::uint32_t kUldahZoneId    = 184;
    constexpr std::uint64_t kContentGroupId = 0x1000000000000001ULL;
    constexpr std::uint64_t kPartyGroupId   = 0x8000000000005A01ULL;

    bahamut::protocol::map::GroupHeader contentGroup;
    contentGroup.groupId = kContentGroupId;
    contentGroup.typeId =
        bahamut::protocol::game::support::GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B;
    contentGroup.groupName   = "contentGroup";
    contentGroup.memberCount = 1;

    std::optional<bahamut::protocol::SubPacket> contentHeader =
        bahamut::protocol::map::BuildGroupHeaderPacket(
            kSessionId,
            kUldahZoneId,
            1,
            contentGroup);
    std::optional<bahamut::protocol::SubPacket> afterRosterPacket =
        bahamut::protocol::map::BuildUnknown0x18APacket(kSessionId, kPartyGroupId);
    std::optional<bahamut::protocol::SubPacket> wrongInit =
        MakeWorldGroupInitPacket(kSessionId, kContentGroupId);
    std::optional<bahamut::protocol::SubPacket> partyInit =
        MakeWorldGroupInitPacket(kSessionId, kPartyGroupId);
    BAHAMUT_REQUIRE((contentHeader.has_value() && afterRosterPacket.has_value() && wrongInit.has_value() && partyInit.has_value()), "deferred backend packet fixtures should build");

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId          = kSessionId;
    pending.backendSendCount   = 2;
    pending.backendClientSends = { *contentHeader };
    for (bahamut::protocol::SubPacket& packet : MakePartyRosterPackets(kSessionId, kPartyGroupId, 2))
    {
        pending.backendClientSends.push_back(std::move(packet));
    }
    pending.backendClientSends.push_back(*afterRosterPacket);

    bahamut::world::DeferredBackendClientSendResult first =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);
    BAHAMUT_REQUIRE(first.status == bahamut::world::DeferredBackendClientSendStatus::Ready, "deferred backend should send normal packets before the party roster");
    BAHAMUT_REQUIRE(!first.heldAfterSend, "non-party group header should not hold the deferred backend queue");

    constexpr std::array<bahamut::protocol::MapServerOpcode, 3> kRosterLead = {
        bahamut::protocol::MapServerOpcode::GroupHeader,
        bahamut::protocol::MapServerOpcode::GroupMembersBegin,
        bahamut::protocol::MapServerOpcode::GroupMembersX08
    };
    for (bahamut::protocol::MapServerOpcode opcode : kRosterLead)
    {
        bahamut::world::DeferredBackendClientSendResult lead =
            bahamut::world::TakeNextDeferredBackendClientSend(pending);
        BAHAMUT_REQUIRE((lead.status == bahamut::world::DeferredBackendClientSendStatus::Ready && lead.packet.has_value() && lead.packet->GameOpcode() == static_cast<std::uint16_t>(opcode)), "party roster should pass up to its end");
        BAHAMUT_REQUIRE((!lead.heldAfterSend && !pending.waitForWorldGroupInit), "party roster should not hold before its end");
    }

    bahamut::world::DeferredBackendClientSendResult end =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);
    bahamut::world::DeferredBackendClientSendResult blocked =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);
    // The releases below clear the wait, so capture it while the roster end holds.
    const bool waitingAfterEnd      = pending.waitForWorldGroupInit;
    const auto waitingGroupAfterEnd = pending.waitForWorldGroupInitGroupId;

    std::vector<bahamut::world::WorldClientPacketSend> wrongInitSends = {
        { kSessionId, *wrongInit }
    };
    std::vector<bahamut::world::WorldClientPacketSend> partyInitSends = {
        { kSessionId, *partyInit }
    };

    const bool releasedWrongGroup =
        bahamut::world::ReleaseDeferredBackendResponseAfterWorldGroupInit(
            pending,
            wrongInitSends);
    bahamut::world::DeferredBackendClientSendResult stillBlocked =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);
    const bool releasedPartyGroup =
        bahamut::world::ReleaseDeferredBackendResponseAfterWorldGroupInit(
            pending,
            partyInitSends);
    bahamut::world::DeferredBackendClientSendResult afterInit =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);
    bahamut::world::DeferredBackendClientSendResult complete =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);

    BAHAMUT_REQUIRE((end.status == bahamut::world::DeferredBackendClientSendStatus::Ready && end.packet.has_value() && end.packet->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupMembersEnd)), "deferred backend should send the party roster end");
    BAHAMUT_REQUIRE((end.heldAfterSend && end.waitForWorldGroupInitGroupId == kPartyGroupId), "party roster end should hold the deferred backend queue after send");
    BAHAMUT_REQUIRE((waitingAfterEnd && waitingGroupAfterEnd == kPartyGroupId), "party roster end should wait for matching world group init");
    BAHAMUT_REQUIRE(blocked.status == bahamut::world::DeferredBackendClientSendStatus::WaitingForWorldGroupInit, "deferred backend should pause after the party roster end");
    BAHAMUT_REQUIRE(!releasedWrongGroup, "unrelated group init should not release the deferred backend queue");
    BAHAMUT_REQUIRE(stillBlocked.status == bahamut::world::DeferredBackendClientSendStatus::WaitingForWorldGroupInit, "deferred backend should remain paused after unrelated group init");
    BAHAMUT_REQUIRE(releasedPartyGroup, "matching party group init should release the deferred backend queue");
    BAHAMUT_REQUIRE(afterInit.status == bahamut::world::DeferredBackendClientSendStatus::Ready, "deferred backend should continue after matching world group init");
    BAHAMUT_REQUIRE((afterInit.packet.has_value() && afterInit.packet->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A)), "deferred backend should resume with the packet after the roster");
    BAHAMUT_REQUIRE(complete.status == bahamut::world::DeferredBackendClientSendStatus::Complete, "deferred backend should complete after the resumed map packet");
}

TEST_CASE("Deferred backend initial world party hold starts the map burst after the group init", "[world][world-response]")
{
    constexpr std::uint32_t kSessionId    = 0x5A1002;
    constexpr std::uint64_t kPartyGroupId = 0x8000000000005A02ULL;

    std::optional<bahamut::protocol::SubPacket> partyInit =
        MakeWorldGroupInitPacket(kSessionId, kPartyGroupId);
    BAHAMUT_REQUIRE(partyInit.has_value(), "initial world party hold fixtures should build");

    bahamut::world::DeferredBackendClientResponse pending;
    pending.sessionId                    = kSessionId;
    pending.backendSendCount             = 2;
    pending.backendClientSends           = MakePartyRosterPackets(kSessionId, kPartyGroupId, 2);
    pending.waitForWorldGroupInit        = true;
    pending.waitForWorldGroupInitGroupId = kPartyGroupId;

    bahamut::world::DeferredBackendClientSendResult held =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);
    std::vector<bahamut::world::WorldClientPacketSend> partyInitSends = {
        { kSessionId, *partyInit }
    };
    const bool released =
        bahamut::world::ReleaseDeferredBackendResponseAfterWorldGroupInit(
            pending,
            partyInitSends);

    BAHAMUT_REQUIRE(held.status == bahamut::world::DeferredBackendClientSendStatus::WaitingForWorldGroupInit, "initial world party hold should block the map burst");
    BAHAMUT_REQUIRE(released, "matching world party init should release the initial hold");

    bahamut::world::DeferredBackendClientSendResult party =
        bahamut::world::TakeNextDeferredBackendClientSend(pending);
    BAHAMUT_REQUIRE(party.status == bahamut::world::DeferredBackendClientSendStatus::Ready, "released initial hold should start with the map party header");
    BAHAMUT_REQUIRE((party.packet.has_value() && party.packet->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader)), "released initial hold should send the map party header");
    for (std::size_t index = 1; index < pending.backendClientSends.size(); ++index)
    {
        bahamut::world::DeferredBackendClientSendResult rest =
            bahamut::world::TakeNextDeferredBackendClientSend(pending);
        BAHAMUT_REQUIRE((rest.status == bahamut::world::DeferredBackendClientSendStatus::Ready && !rest.heldAfterSend), "an already initialized party roster should not hold the queue again");
    }
    BAHAMUT_REQUIRE(bahamut::world::TakeNextDeferredBackendClientSend(pending).status == bahamut::world::DeferredBackendClientSendStatus::Complete, "an already initialized party roster should let the burst complete");
}

TEST_CASE("Deferred backend resent roster for an initialized group does not hold", "[world][world-response]")
{
    constexpr std::uint32_t kSessionId      = 0x5A1004;
    constexpr std::uint32_t kOtherSessionId = 0x5A1005;
    constexpr std::uint64_t kPartyGroupId   = 0x8000000000005A04ULL;

    std::optional<bahamut::protocol::SubPacket> partyInit =
        MakeWorldGroupInitPacket(kSessionId, kPartyGroupId);
    BAHAMUT_REQUIRE(partyInit.has_value(), "resent roster fixtures should build");

    const auto drain = [](bahamut::world::DeferredBackendClientResponse& response)
    {
        bool held = false;
        while (true)
        {
            bahamut::world::DeferredBackendClientSendResult next =
                bahamut::world::TakeNextDeferredBackendClientSend(response);
            if (next.status != bahamut::world::DeferredBackendClientSendStatus::Ready)
            {
                return std::pair{ held, next.status };
            }
            held = held || next.heldAfterSend;
        }
    };

    bahamut::world::DeferredBackendClientResponse joined;
    joined.sessionId                  = kSessionId;
    joined.backendClientSends         = MakePartyRosterPackets(kSessionId, kPartyGroupId, 2);
    const auto [joinHeld, joinStatus] = drain(joined);
    BAHAMUT_REQUIRE((joinHeld && joinStatus == bahamut::world::DeferredBackendClientSendStatus::WaitingForWorldGroupInit), "the first roster for a world party should wait for its init");

    std::vector<bahamut::world::WorldClientPacketSend> partyInitSends = {
        { kSessionId, *partyInit }
    };
    BAHAMUT_REQUIRE(bahamut::world::ReleaseDeferredBackendResponseAfterWorldGroupInit(joined, partyInitSends), "the party init should release the first roster");

    bahamut::world::DeferredBackendClientResponse resent;
    resent.sessionId                      = kSessionId;
    resent.backendClientSends             = MakePartyRosterPackets(kSessionId, kPartyGroupId, 3);
    const auto [resentHeld, resentStatus] = drain(resent);
    BAHAMUT_REQUIRE((!resentHeld && resentStatus == bahamut::world::DeferredBackendClientSendStatus::Complete), "a resent roster for an initialized group should not wait again");

    bahamut::world::DeferredBackendClientResponse otherSession;
    otherSession.sessionId              = kOtherSessionId;
    otherSession.backendClientSends     = MakePartyRosterPackets(kOtherSessionId, kPartyGroupId, 2);
    const auto [otherHeld, otherStatus] = drain(otherSession);
    BAHAMUT_REQUIRE((otherHeld && otherStatus == bahamut::world::DeferredBackendClientSendStatus::WaitingForWorldGroupInit), "another session's client has not initialized the group and should wait");

    bahamut::world::ForgetInitializedWorldGroups(kSessionId);
    bahamut::world::DeferredBackendClientResponse relogged;
    relogged.sessionId                        = kSessionId;
    relogged.backendClientSends               = MakePartyRosterPackets(kSessionId, kPartyGroupId, 2);
    const auto [reloggedHeld, reloggedStatus] = drain(relogged);
    BAHAMUT_REQUIRE((reloggedHeld && reloggedStatus == bahamut::world::DeferredBackendClientSendStatus::WaitingForWorldGroupInit), "a relogged client should wait for the group init again");
}

TEST_CASE("World party roster suppression keeps later packets", "[world][world-response]")
{
    constexpr std::uint32_t kSessionId        = 999905;
    constexpr std::uint32_t kUldahZoneId      = 184;
    constexpr std::uint64_t kPartyGroupId     = 0x8000000000000002ULL;
    constexpr std::uint64_t kLinkshellGroupId = 0x4000000000000001ULL;
    constexpr std::uint64_t kPartySequenceId  = 0x11223344ULL;

    bahamut::protocol::map::GroupHeader partyGroup;
    partyGroup.groupId     = kPartyGroupId;
    partyGroup.typeId      = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    partyGroup.groupName   = "partyGroup";
    partyGroup.memberCount = 1;

    std::vector<bahamut::protocol::map::GroupMember> members = {
        { 0x0E016EE5, -1, 0, false, true, "Test Test" }
    };

    std::optional<bahamut::protocol::SubPacket> partyHeader =
        bahamut::protocol::map::BuildGroupHeaderPacket(
            kSessionId,
            kUldahZoneId,
            kPartySequenceId,
            partyGroup);
    std::optional<bahamut::protocol::SubPacket> membersBody =
        bahamut::protocol::map::BuildGroupMembersX08Packet(
            kSessionId,
            kUldahZoneId,
            kPartySequenceId,
            members);
    std::optional<bahamut::protocol::SubPacket> membersEnd =
        bahamut::protocol::map::BuildGroupMembersEndPacket(
            kSessionId,
            kUldahZoneId,
            kPartySequenceId,
            kPartyGroupId);
    std::optional<bahamut::protocol::SubPacket> linkshellPacket =
        bahamut::protocol::map::BuildUnknown0x18APacket(
            kSessionId,
            kLinkshellGroupId);

    BAHAMUT_REQUIRE((partyHeader.has_value() && membersBody.has_value() && membersEnd.has_value() && linkshellPacket.has_value()), "initialized party roster suppression fixtures should build");

    std::vector<bahamut::protocol::SubPacket> packets = {
        *partyHeader,
        *membersBody,
        *membersEnd,
        *linkshellPacket
    };
    std::uint64_t worldPartyGroupIds[] = { kPartyGroupId };

    const std::size_t removed =
        bahamut::world::RemoveWorldPartyRosterPackets(
            packets,
            worldPartyGroupIds);

    BAHAMUT_REQUIRE(removed == 3, "world party roster suppression should remove the map roster sequence");
    BAHAMUT_REQUIRE(packets.size() == 1, "world party roster suppression should keep later packets");
    BAHAMUT_REQUIRE(packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A), "world party roster suppression should preserve following packets");
}

TEST_CASE("Deferred backend map-owned party group relays while the world party still holds", "[world][world-response]")
{
    constexpr std::uint32_t kSessionId                       = 0x5A1003;
    constexpr std::uint64_t kMapOwnedPartyGroupId            = 0xC0000001005A1003ULL;
    constexpr std::uint64_t kWorldPartyGroupIdClearedHighBit = 0x0000000000005A03ULL;

    bahamut::world::DeferredBackendClientResponse mapOwnedPending;
    mapOwnedPending.sessionId          = kSessionId;
    mapOwnedPending.backendSendCount   = 1;
    mapOwnedPending.backendClientSends = MakePartyRosterPackets(kSessionId, kMapOwnedPartyGroupId, 1);

    bool mapOwnedHeld = false;
    for (std::size_t index = 0; index < mapOwnedPending.backendClientSends.size(); ++index)
    {
        bahamut::world::DeferredBackendClientSendResult next =
            bahamut::world::TakeNextDeferredBackendClientSend(mapOwnedPending);
        BAHAMUT_REQUIRE(next.status == bahamut::world::DeferredBackendClientSendStatus::Ready, "map-owned party roster should send");
        mapOwnedHeld = mapOwnedHeld || next.heldAfterSend;
    }

    bahamut::world::DeferredBackendClientResponse worldPending;
    worldPending.sessionId          = kSessionId;
    worldPending.backendSendCount   = 1;
    worldPending.backendClientSends = MakePartyRosterPackets(kSessionId, kWorldPartyGroupIdClearedHighBit, 1);

    bahamut::world::DeferredBackendClientSendResult worldEnd;
    for (std::size_t index = 0; index < worldPending.backendClientSends.size(); ++index)
    {
        worldEnd = bahamut::world::TakeNextDeferredBackendClientSend(worldPending);
    }

    BAHAMUT_REQUIRE(!mapOwnedHeld, "a map-owned party group id with ordinal >= 1 should not hold the deferred backend queue");
    BAHAMUT_REQUIRE(!mapOwnedPending.waitForWorldGroupInit, "map-owned party roster should not arm waitForWorldGroupInit");
    BAHAMUT_REQUIRE(bahamut::world::TakeNextDeferredBackendClientSend(mapOwnedPending).status == bahamut::world::DeferredBackendClientSendStatus::Complete, "deferred backend should finish a map-owned party roster without holding");
    BAHAMUT_REQUIRE(worldEnd.status == bahamut::world::DeferredBackendClientSendStatus::Ready, "world-coordinated party roster end should send");
    BAHAMUT_REQUIRE(worldEnd.heldAfterSend, "a party group id with a cleared high bit should still hold the deferred backend queue");
    BAHAMUT_REQUIRE((worldPending.waitForWorldGroupInit && worldPending.waitForWorldGroupInitGroupId == kWorldPartyGroupIdClearedHighBit), "world-coordinated party roster should arm waitForWorldGroupInit");
}

TEST_CASE("World response rejects a first wire before admission without authority", "[world][world-response]")
{
    constexpr std::uint32_t kExistingSessionId = 999909;

    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routeTable);
    StartDisconnectZoneSession(registry, routeTable, kExistingSessionId);

    std::optional<bahamut::protocol::SubPacket> relay =
        MakeFirstWireRelaySubPacket(kExistingSessionId);
    BAHAMUT_REQUIRE(relay.has_value(), "first-wire relay fixture should build");

    std::optional<bahamut::protocol::BasePacket> basePacket =
        bahamut::protocol::MakeBasePacket(
            bahamut::protocol::ConnectionType::Zone,
            true,
            std::vector<bahamut::protocol::SubPacket>{ *relay },
            193);
    std::optional<std::vector<std::uint8_t>> bytes =
        basePacket.has_value()
            ? bahamut::protocol::SerializeBasePacket(*basePacket)
            : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "first-wire relay base packet should serialize");

    bahamut::world::WorldPacketProcessorResult processed =
        bahamut::world::ProcessWorldClientBasePacket(
            *bytes,
            registry,
            routeTable,
            193,
            std::nullopt);
    BAHAMUT_REQUIRE(!processed.Succeeded(), "a first-wire relay before admission should fail");
    BAHAMUT_REQUIRE(processed.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch, "a first-wire relay before admission should report identity mismatch");
    BAHAMUT_REQUIRE(!processed.establishedIdentity.has_value(), "a rejected first wire should establish no identity");
    BAHAMUT_REQUIRE((processed.clientSends.empty() && processed.clientPacketSends.empty()), "a rejected first wire should publish no client response authority");
    BAHAMUT_REQUIRE(processed.backendSends.empty(), "a rejected first wire should publish no SessionBegin or relay authority");

    const bahamut::net::TcpPeer peer{ "127.0.0.1", 6201 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::PendingWorldClientPackets                                      pendingWorldClientPackets;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             peerActivity;

    bahamut::tests::harness::ScopedWorldEndpoint endpoint(routeTable);
    bahamut::world::WorldIpcContext              context{ registry, routeTable, peerSessions, peerChannels, pendingBackendResponses };
    endpoint.Establish(context);
    auto& ipcServer = endpoint.server;

    bool                                     closePeer = false;
    std::optional<std::vector<std::uint8_t>> response =
        bahamut::world::BuildWorldResponse(
            peer,
            *bytes,
            registry,
            routeTable,
            193,
            peerSessions,
            peerChannels,
            pendingWorldClientPackets,
            pendingBackendResponses,
            peerActivity,
            ipcServer,
            &closePeer);

    const bool dispatchedBackendMessage = !endpoint.TakePublished().empty();

    BAHAMUT_REQUIRE(closePeer, "a rejected first wire should close the unauthenticated peer");
    BAHAMUT_REQUIRE(!response.has_value(), "a rejected first wire should send no client response");
    BAHAMUT_REQUIRE(peerSessions.find(peerKey) == peerSessions.end(), "a rejected first wire should publish no peer session");
    BAHAMUT_REQUIRE(peerChannels.find(peerKey) == peerChannels.end(), "a rejected first wire should publish no peer channel identity");
    BAHAMUT_REQUIRE(pendingBackendResponses.find(peerKey) == pendingBackendResponses.end(), "a rejected first wire should hold no backend response authority");
    BAHAMUT_REQUIRE((peerActivity.size() == 1 && peerActivity.find(peerKey) != peerActivity.end() && !peerActivity.at(peerKey).linkDeadMarked), "a rejected first wire should leave only unbound activity bookkeeping");
    BAHAMUT_REQUIRE(!dispatchedBackendMessage, "a rejected first wire should dispatch neither SessionBegin nor relay");
    BAHAMUT_REQUIRE((registry.Count(bahamut::world::WorldClientChannel::Zone) == 1 && registry.Contains(bahamut::world::WorldClientChannel::Zone, kExistingSessionId)), "a rejected first wire should not steal or duplicate the existing session");
}

TEST_CASE("World response keeps a failed frame after a session frame reachable by teardown", "[world][world-response]")
{
    bahamut::world::RouteTable                 routeTable = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routeTable);

    constexpr std::uint32_t                     kSessionId   = 999908;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeDisconnectSessionIdSubPacket(kSessionId);
    std::optional<bahamut::protocol::SubPacket> garbage =
        bahamut::protocol::MakeDirectSubPacket(0x0009, 0, {});
    BAHAMUT_REQUIRE((sessionFrame.has_value() && garbage.has_value()), "session-ID-then-garbage fixtures should build");

    const std::vector<bahamut::protocol::SubPacket> subPackets = { *sessionFrame, *garbage };
    std::optional<bahamut::protocol::BasePacket>    basePacket = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets,
        193);
    BAHAMUT_REQUIRE(basePacket.has_value(), "session-ID-then-garbage base packet should build");

    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeBasePacket(*basePacket);
    BAHAMUT_REQUIRE(bytes.has_value(), "session-ID-then-garbage base packet should serialize");

    const bahamut::net::TcpPeer peer{ "127.0.0.1", 6200 };
    const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);

    std::unordered_map<std::string, std::uint32_t>                                 peerSessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pendingBackendResponses;
    bahamut::world::PendingWorldClientPackets                                      pendingWorldClientPackets;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             peerActivity;

    bahamut::tests::harness::ScopedWorldEndpoint endpoint(routeTable);
    bahamut::world::WorldIpcContext              context{ registry, routeTable, peerSessions, peerChannels, pendingBackendResponses };
    endpoint.Establish(context);
    auto& ipcServer = endpoint.server;

    std::optional<std::vector<std::uint8_t>> response = bahamut::world::BuildWorldResponse(
        peer,
        *bytes,
        registry,
        routeTable,
        193,
        peerSessions,
        peerChannels,
        pendingWorldClientPackets,
        pendingBackendResponses,
        peerActivity,
        ipcServer);

    BAHAMUT_REQUIRE(!response.has_value(), "a base packet with a failing trailing subpacket should still fail overall");
    BAHAMUT_REQUIRE((peerSessions.count(peerKey) == 1 && peerSessions.at(peerKey) == kSessionId), "the session-ID frame applied before the failure should still publish peerSessions");
    BAHAMUT_REQUIRE((peerChannels.count(peerKey) == 1 && peerChannels.at(peerKey).channel == bahamut::world::WorldClientChannel::Zone && peerChannels.at(peerKey).ownedSessionId == kSessionId), "the session-ID frame applied before the failure should still publish peerChannels");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Zone, kSessionId), "the session-ID frame's zone session should exist in the registry despite the overall failure");

    bahamut::world::WorldBackendSessionPlan teardown = bahamut::world::HandleWorldPeerDisconnect(
        peerKey, registry, peerSessions, peerChannels, pendingBackendResponses, peerActivity);

    const bool sentSessionEnd =
        teardown.backendSend.has_value() &&
        std::holds_alternative<bahamut::ipc::SessionEnd>(teardown.backendSend->message) &&
        std::get<bahamut::ipc::SessionEnd>(teardown.backendSend->message).sessionId == kSessionId;

    BAHAMUT_REQUIRE(sentSessionEnd, "teardown for the peer key left by the failed frame should plan a session end");
    BAHAMUT_REQUIRE(registry.GetZoneSession(kSessionId) == nullptr, "teardown should clear the zone session the failed frame left behind");
}

TEST_CASE("Pending send drain polls only routed zone-channel sessions", "[world][world-response]")
{
    constexpr std::uint32_t     kOwnerSessionId = 999905;
    const bahamut::ZoneEndpoint route{ "127.0.0.1", 1989 };

    bahamut::world::WorldSession zonedSession;
    zonedSession.sessionId     = kOwnerSessionId;
    zonedSession.currentZoneId = 230;
    zonedSession.currentRoute  = route;

    bahamut::world::WorldSession unroutedSession;
    unroutedSession.sessionId = kOwnerSessionId;

    const bool nullSessionNoDrain =
        !bahamut::world::BuildPendingSendDrainBackendSend(kOwnerSessionId, nullptr, true).has_value();
    const bool zeroOwnerNoDrain =
        !bahamut::world::BuildPendingSendDrainBackendSend(0, &zonedSession, true).has_value();
    const bool unroutedNoDrain =
        !bahamut::world::BuildPendingSendDrainBackendSend(kOwnerSessionId, &unroutedSession, true).has_value();
    const bool chatChannelNoDrain =
        !bahamut::world::BuildPendingSendDrainBackendSend(kOwnerSessionId, &zonedSession, false).has_value();

    std::optional<bahamut::world::BackendSend> drain =
        bahamut::world::BuildPendingSendDrainBackendSend(kOwnerSessionId, &zonedSession, true);
    const bool routedEmitsDrain = drain.has_value();
    bool       targetedAtRoute  = false;
    bool       carriesOwner     = false;
    if (routedEmitsDrain)
    {
        targetedAtRoute = drain->target == route;
        carriesOwner    = std::holds_alternative<bahamut::ipc::MapDrainPendingSends>(drain->message) && std::get<bahamut::ipc::MapDrainPendingSends>(drain->message).sessionId == kOwnerSessionId;
    }

    BAHAMUT_REQUIRE(nullSessionNoDrain, "a peer with no known session should emit no drain poll");
    BAHAMUT_REQUIRE(zeroOwnerNoDrain, "a pre-login session id of 0 should emit no drain poll");
    BAHAMUT_REQUIRE(unroutedNoDrain, "a session with no map route should emit no drain poll");
    BAHAMUT_REQUIRE(chatChannelNoDrain, "a chat-channel peer must emit no drain poll for the shared session");
    BAHAMUT_REQUIRE(routedEmitsDrain, "a zoned, routed zone-channel session should emit a drain poll");
    BAHAMUT_REQUIRE(targetedAtRoute, "the drain poll should target the session's current map route");
    BAHAMUT_REQUIRE(carriesOwner, "the drain poll should carry the owner session id");
}

TEST_CASE("Selected group chat queues only the active chat peer", "[world][world-response]")
{
    const bahamut::net::TcpPeer senderPeer{ "127.0.0.1", 6200 };
    const bahamut::net::TcpPeer recipientChatPeer{ "127.0.0.1", 6201 };
    const bahamut::net::TcpPeer recipientZonePeer{ "127.0.0.1", 6202 };
    const std::string           senderKey        = bahamut::net::FormatTcpPeer(senderPeer);
    const std::string           recipientChatKey = bahamut::net::FormatTcpPeer(recipientChatPeer);
    const std::string           recipientZoneKey = bahamut::net::FormatTcpPeer(recipientZonePeer);

    const auto packet = bahamut::protocol::world::BuildSelectedGroupChatMessagePacket(
        0x11112222, "Bahamut Host", "queued chat");
    BAHAMUT_REQUIRE(packet.has_value(), "queued selected-group chat packet should build");

    const std::array<bahamut::world::WorldClientPacketSend, 2> sends = {
        bahamut::world::WorldClientPacketSend{
            4300, *packet, bahamut::world::WorldClientChannel::Chat },
        bahamut::world::WorldClientPacketSend{
            4400, *packet, bahamut::world::WorldClientChannel::Chat }
    };
    const std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peerChannels = {
        { senderKey, { bahamut::world::WorldClientChannel::Chat, 4200 } },
        { recipientChatKey, { bahamut::world::WorldClientChannel::Chat, 4300 } },
        { recipientZoneKey, { bahamut::world::WorldClientChannel::Zone, 4300 } }
    };
    bahamut::world::PendingWorldClientPackets pending;
    bahamut::world::QueueCrossPeerWorldClientPackets(
        senderKey, sends, peerChannels, pending);

    BAHAMUT_REQUIRE((pending.size() == 1 && pending.contains(recipientChatKey) && pending.at(recipientChatKey).sends.size() == 1), "delivery should queue only the active recipient Chat peer");

    bahamut::world::PendingWorldClientPackets capped;
    bahamut::world::QueueCrossPeerWorldClientPackets(
        senderKey, sends, peerChannels, capped, 1);
    BAHAMUT_REQUIRE(capped.empty(), "the pending world-client byte cap should drop oversized queued packets");

    bahamut::world::WorldClientSessionRegistry registry;
    const auto                                 zoneResponse = bahamut::world::BuildPendingWorldClientResponse(
        recipientZonePeer, pending, registry);
    const auto chatResponse = bahamut::world::BuildPendingWorldClientResponse(
        recipientChatPeer, pending, registry, &peerChannels);
    BAHAMUT_REQUIRE((!zoneResponse.has_value() && chatResponse.has_value()), "a Zone peer must not drain Chat delivery and the Chat peer must drain it");

    const auto parsed = bahamut::protocol::ParseBasePacket(*chatResponse);
    BAHAMUT_REQUIRE((parsed.Succeeded() && parsed.packet->subPackets.size() == 1), "queued selected-group response should retain one packet");
    BAHAMUT_REQUIRE((parsed.packet->subPackets[0].GameOpcode() == 0x00C9 && parsed.packet->subPackets[0].header.targetId == 4300), "queued response should retain retail opcode and recipient authority");
    BAHAMUT_REQUIRE(pending.empty(), "draining should erase the exact peer queue while the recipient with no active Chat peer receives nothing");

    const auto routeTable = MakeDisconnectRouteTable();
    StartDisconnectZoneSession(registry, routeTable, 4200);
    StartDisconnectZoneSession(registry, routeTable, 4300);
    JoinDisconnectParty(registry, 4200, 4300);

    const auto* recipient = registry.GetZoneSession(4300);
    BAHAMUT_REQUIRE((recipient != nullptr && recipient->partyEntryToken.has_value()), "queued-chat recipient should retain its emitted Group token");

    const std::array<bahamut::world::WorldSelectedGroupChatRecipient, 1> authorizedRecipient = {
        bahamut::world::WorldSelectedGroupChatRecipient{
            4300, *recipient->partyEntryToken, recipient->partyGroupId, bahamut::world::WorldClientPacketSend::SelectedGroupAuthorization::Kind::Party, recipient->partyMembershipGeneration, bahamut::world::WorldClientChannel::Chat, recipient->registrationGeneration }
    };
    const auto authorizedSends = bahamut::world::BuildWorldSelectedGroupChatSends(
        "Bahamut Host", "revoked before drain", authorizedRecipient);
    BAHAMUT_REQUIRE(authorizedSends.has_value(), "authorized queued-chat delivery should build");

    bahamut::world::QueueCrossPeerWorldClientPackets(
        senderKey, *authorizedSends, peerChannels, pending);
    const auto leave           = registry.ApplyBackendPartyLeave({ 4300, false });
    const auto revokedResponse = bahamut::world::BuildPendingWorldClientResponse(
        recipientChatPeer, pending, registry, &peerChannels);
    BAHAMUT_REQUIRE(leave.Succeeded(), "queued-chat recipient leave should succeed");
    BAHAMUT_REQUIRE((!revokedResponse.has_value() && pending.empty()), "drain should discard queued chat after membership authority changes");
    JoinDisconnectParty(registry, 4200, 4300);

    recipient = registry.GetZoneSession(4300);
    BAHAMUT_REQUIRE((recipient != nullptr && recipient->partyEntryToken.has_value()), "rejoined queued-chat recipient should retain its emitted Group token");

    const std::array<bahamut::world::WorldSelectedGroupChatRecipient, 1> disconnectRecipient = {
        bahamut::world::WorldSelectedGroupChatRecipient{
            4300, *recipient->partyEntryToken, recipient->partyGroupId, bahamut::world::WorldClientPacketSend::SelectedGroupAuthorization::Kind::Party, recipient->partyMembershipGeneration, bahamut::world::WorldClientChannel::Chat, recipient->registrationGeneration }
    };
    const auto disconnectSends = bahamut::world::BuildWorldSelectedGroupChatSends(
        "Bahamut Host", "disconnected before drain", disconnectRecipient);
    BAHAMUT_REQUIRE(disconnectSends.has_value(), "disconnect queued-chat delivery should build");

    bahamut::world::QueueCrossPeerWorldClientPackets(
        senderKey, *disconnectSends, peerChannels, pending);
    const auto disconnect           = registry.ApplyClientDisconnect(4300);
    const auto disconnectedResponse = bahamut::world::BuildPendingWorldClientResponse(
        recipientChatPeer, pending, registry, &peerChannels);
    BAHAMUT_REQUIRE(disconnect.Succeeded(), "queued-chat recipient disconnect should succeed");
    BAHAMUT_REQUIRE((!disconnectedResponse.has_value() && pending.empty()), "drain should discard queued chat after recipient disconnect");
}

} // namespace

TEST_CASE("selected linkshell delivery binds map envelope to recipient authority", "[world][linkshell][world-response]")
{
    const std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };
    const auto routeResult = bahamut::world::BuildRouteTable(records);
    REQUIRE(routeResult.table.has_value());
    const auto                                           routes = *routeResult.table;
    bahamut::tests::harness::ScopedLinkshellFakeDatabase database;
    bahamut::tests::harness::AddLinkshell(database.db,
                                          { 0x100, "Earlier Shell", 0x1234, 4500 },
                                          { { 4500, 0x100, bahamut::social::kLinkshellRankMaster },
                                            { 4300, 0x100, bahamut::social::kLinkshellRankMember } });
    bahamut::tests::harness::AddLinkshell(database.db,
                                          { 0x200, "Shared Shell", 0x1234, 4200 },
                                          { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
                                            { 4300, 0x200, bahamut::social::kLinkshellRankMember },
                                            { 4400, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routes);
    for (const std::uint32_t actor : { 4200U, 4300U, 4400U, 4500U })
    {
        StartDisconnectZoneSession(registry, routes, actor);
        const auto login = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            actor,
            std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
        REQUIRE(login.has_value());
        REQUIRE(registry.BuildLoginReplayPlan(actor, *login).Succeeded());
    }
    registry.SetSessionName(4200, "Text Prefix");
    const auto shell = registry.GetLinkshellByName("Shared Shell");
    REQUIRE(shell.has_value());
    registry.SetSessionActiveLinkshellState(4200, "Shared Shell", shell->groupId);
    // Actor 4200 loaded this shell first, so its group id is the lower one although 4300 lists it second.
    const auto other = registry.GetLinkshellByName("Earlier Shell");
    REQUIRE(other.has_value());
    REQUIRE(shell->groupId < other->groupId);
    REQUIRE(registry.GetPlayerLinkshellSlot(4300, shell->groupId) == 0);
    REQUIRE(registry.GetPlayerLinkshellSlot(4300, other->groupId) == 1);
    REQUIRE(registry.GetPlayerLinkshellSlot(4400, shell->groupId) == 0);

    const auto token = registry.GetPlayerLinkshellEntryToken(4200, shell->groupId);
    REQUIRE(token.has_value());
    std::vector<std::uint8_t> body(bahamut::protocol::world::kPartyChatPayloadSize, 0);
    for (std::size_t i = 0; i < 4; ++i)
    {
        body[i] = static_cast<std::uint8_t>(*token >> (8 * i));
    }
    const std::string message = "exactly once";
    std::copy(message.begin(), message.end(), body.begin() + 4);
    auto request = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::PartyChat), 4200, body);
    REQUIRE(request.has_value());
    request->header.targetId        = 4200;
    request->gameMessage->timestamp = bahamut::protocol::world::kPartyChatSelector;
    const auto base                 = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Chat, true, std::vector<bahamut::protocol::SubPacket>{ *request }, 193);
    REQUIRE(base.has_value());
    const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
    REQUIRE(bytes.has_value());

    const bahamut::net::TcpPeer                    sender{ "127.0.0.1", 6700 };
    const bahamut::net::TcpPeer                    first{ "127.0.0.1", 6701 };
    const bahamut::net::TcpPeer                    second{ "127.0.0.1", 6702 };
    const auto                                     senderKey = bahamut::net::FormatTcpPeer(sender);
    const auto                                     firstKey  = bahamut::net::FormatTcpPeer(first);
    const auto                                     secondKey = bahamut::net::FormatTcpPeer(second);
    std::unordered_map<std::string, std::uint32_t> sessions  = {
        { senderKey, 4200 }, { firstKey, 4300 }, { secondKey, 4400 }
    };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers = {
        { senderKey, { bahamut::world::WorldClientChannel::Chat, 4200 } },
        { firstKey, { bahamut::world::WorldClientChannel::Zone, 4300 } },
        { secondKey, { bahamut::world::WorldClientChannel::Zone, 4400 } },
        { "recipient-chat", { bahamut::world::WorldClientChannel::Chat, 4300 } },
        { "unrelated", { bahamut::world::WorldClientChannel::Zone, 4500 } }
    };
    bahamut::world::PendingWorldClientPackets                                      pending;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> backend;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    bahamut::tests::harness::ScopedWorldEndpoint                                   endpoint(routes);
    bahamut::world::WorldIpcContext                                                context{ registry, routes, sessions, peers, backend };
    endpoint.Establish(context);
    auto&      ipc  = endpoint.server;
    const auto echo = bahamut::world::BuildWorldResponse(sender, *bytes, registry, routes, 193, sessions, peers, pending, backend, activity, ipc);
    CHECK((!echo.has_value() || echo->empty()));
    REQUIRE(pending.size() == 2);
    REQUIRE(pending.at(firstKey).sends.size() == 1);
    REQUIRE(pending.at(secondKey).sends.size() == 1);
    auto send = pending.at(firstKey).sends.front();
    REQUIRE(send.selectedGroupAuthorization.has_value());
    CHECK(send.packet.GameOpcode() == 0x0003);
    CHECK(send.packet.header.sourceId == 4200);
    CHECK(send.packet.payload[0] == 'T');
    CHECK(send.packet.payload[0x20] == 5);
    CHECK(pending.at(secondKey).sends.front().packet.payload[0x20] == 5);
    CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));

    SECTION("current recipients receive one map message")
    {
        for (const auto& peer : { first, second })
        {
            const auto response = bahamut::world::BuildPendingWorldClientResponse(peer, pending, registry, &peers);
            REQUIRE(response.has_value());
            const auto parsed = bahamut::protocol::ParseBasePacket(*response);
            REQUIRE(parsed.Succeeded());
            REQUIRE(parsed.packet->subPackets.size() == 1);
            CHECK(parsed.packet->subPackets[0].GameOpcode() == 0x0003);
            CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(peer, pending, registry, &peers).has_value());
        }
        CHECK(pending.empty());
    }
    SECTION("typed identity and channel cannot be redirected")
    {
        send.targetSessionId = 4400;
        CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));
        send.targetSessionId = 4300;
        send.targetChannel   = bahamut::world::WorldClientChannel::Chat;
        CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));
        peers.at(firstKey).ownedSessionId = 4500;
        CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers).has_value());
    }
    SECTION("leave revokes pending delivery")
    {
        REQUIRE(registry.ApplyBackendLinkshellLeave({ 4300, false, "Shared Shell", "" }).Succeeded());
        CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));
        CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers).has_value());
    }
    SECTION("kick revokes pending delivery")
    {
        registry.SetSessionName(4300, "Guest");
        REQUIRE(registry.ApplyBackendLinkshellLeave({ 4200, true, "Shared Shell", "Guest" }).Succeeded());
        CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));
        CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers).has_value());
    }
    SECTION("replacement session revokes pending delivery")
    {
        StartDisconnectZoneSession(registry, routes, 4300);
        CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));
        CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers).has_value());
    }
    SECTION("rebuilt slot projection precedes newly authorized chat")
    {
        const auto removal = registry.ApplyBackendLinkshellLeave({ 4300, false, "Earlier Shell", "" });
        REQUIRE(removal.Succeeded());
        auto& projection     = backend[firstKey];
        projection.sessionId = 4300;
        projection.scope     = registry.CaptureIpcScope(4300);
        for (const auto& output : removal.clientPacketSends)
        {
            if (output.targetSessionId == 4300)
            {
                projection.backendClientSends.push_back(output.packet);
            }
        }
        const auto projectionPacketCount = projection.backendClientSends.size();
        const auto fresh                 = registry.BuildSelectedGroupChatPlan(4200, { *token, "after projection", {} });
        REQUIRE(fresh.Succeeded());
        pending.clear();
        bahamut::world::QueueCrossPeerWorldClientPackets(senderKey, fresh.clientPacketSends, peers, pending, bahamut::world::kWorldPendingClientPacketByteLimit, &registry);
        REQUIRE(pending.at(firstKey).sends.size() == 1);
        auto normal = pending.at(firstKey).sends.front();
        normal.selectedGroupAuthorization.reset();
        pending.at(firstKey).sends.push_back(normal);
        pending.at(firstKey).heldBytes += sizeof(bahamut::protocol::SubPacket) + normal.packet.payload.size();
        const auto unaffected = bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers, &backend);
        REQUIRE(unaffected.has_value());
        REQUIRE(pending.at(firstKey).sends.size() == 1);
        CHECK(pending.at(firstKey).heldBytes == sizeof(bahamut::protocol::SubPacket) + normal.packet.payload.size());
        CHECK(bahamut::world::BuildPendingWorldClientResponse(second, pending, registry, &peers, &backend).has_value());
        CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers, &backend).has_value());
        std::vector<std::uint16_t> emittedOpcodes;
        while (backend.contains(firstKey))
        {
            const auto projected = bahamut::world::BuildPendingBackendResponse(first, backend, &registry, &peers);
            if (projected.has_value())
            {
                const auto decoded = bahamut::protocol::ParseBasePacket(*projected);
                REQUIRE(decoded.Succeeded());
                emittedOpcodes.push_back(decoded.packet->subPackets.front().GameOpcode().value());
            }
            if (backend.contains(firstKey))
            {
                CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers, &backend).has_value());
            }
        }
        REQUIRE(emittedOpcodes.size() == projectionPacketCount);
        CHECK(emittedOpcodes.front() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::DeleteGroup));
        CHECK(emittedOpcodes.back() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A));
        const auto released = bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers, &backend);
        REQUIRE(released.has_value());
        const auto decoded = bahamut::protocol::ParseBasePacket(*released);
        REQUIRE(decoded.Succeeded());
        REQUIRE(decoded.packet->subPackets.size() == 1);
        CHECK(decoded.packet->subPackets[0].GameOpcode() == 0x0003);
        CHECK(decoded.packet->subPackets[0].payload[0x20] == 5);
        CHECK(pending.empty());
    }
    SECTION("zone transfer retains the membership and recipient slot")
    {
        const auto                                  before = registry.GetZoneSession(4300)->registrationGeneration;
        const bahamut::ipc::ZoneTransferDestination destination{ 184, 1, 0, 0, 0, 0 };
        const auto                                  handoff = registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(registry, { 4300, destination }), routes);
        REQUIRE(handoff.Succeeded());
        const auto completed = registry.ApplyBackendSessionEndConfirm(ConfirmPlannedSessionEnd(handoff), routes);
        REQUIRE(completed.action == bahamut::world::WorldBackendSessionAction::SendSessionBegin);
        REQUIRE(completed.backendSend.has_value());
        CHECK(registry.GetZoneSession(4300)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });
        CHECK(registry.GetZoneSession(4300)->registrationGeneration == before);
        CHECK(registry.GetPlayerLinkshellSlot(4300, shell->groupId) == 0);
        CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));
        CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers).has_value());
        REQUIRE(registry.ApplyScopedSessionBeginConfirm(registry.CaptureIpcScope(4300), { 4300, 0, {}, std::get<bahamut::ipc::SessionBegin>(completed.backendSend->message).requestId }).Succeeded());
        const auto refreshed = registry.BuildSelectedGroupChatPlan(4200, { *token, "after arrival", {} });
        REQUIRE(refreshed.Succeeded());
        bahamut::world::QueueCrossPeerWorldClientPackets(senderKey, refreshed.clientPacketSends, peers, pending, bahamut::world::kWorldPendingClientPacketByteLimit, &registry);
        CHECK(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers).has_value());
    }
    SECTION("leaving another shell rebuilds the list and keeps delivery")
    {
        const auto removal = registry.ApplyBackendLinkshellLeave({ 4300, false, "Earlier Shell", "" });
        REQUIRE(removal.Succeeded());
        std::vector<bahamut::world::WorldClientPacketSend> recipientSends;
        for (const auto& output : removal.clientPacketSends)
        {
            if (output.targetSessionId == 4300)
            {
                recipientSends.push_back(output);
            }
        }
        REQUIRE(recipientSends.size() >= 7);
        CHECK(recipientSends[0].packet.GameOpcode() ==
              static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::DeleteGroup));
        CHECK(recipientSends[1].packet.GameOpcode() ==
              static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::DeleteGroup));
        CHECK(recipientSends[2].packet.GameOpcode() ==
              static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader));
        CHECK(recipientSends.back().packet.GameOpcode() ==
              static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A));
        const auto headerToken = bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(recipientSends[2].packet);
        CHECK(headerToken == registry.GetPlayerLinkshellEntryToken(4300, shell->groupId));
        CHECK(registry.GetPlayerLinkshellSlot(4300, shell->groupId) == 0);
        const auto refreshed = registry.BuildSelectedGroupChatPlan(4200, { *token, "new slot", {} });
        REQUIRE(refreshed.Succeeded());
        const auto recipient = std::find_if(refreshed.clientPacketSends.begin(), refreshed.clientPacketSends.end(), [](const auto& packet)
                                            {
                                                return packet.targetSessionId == 4300;
                                            });
        REQUIRE(recipient != refreshed.clientPacketSends.end());
        CHECK(recipient->packet.payload[0x20] == 5);
        CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(*recipient, registry));
        REQUIRE(registry.ApplyBackendLinkshellInvite({ 4500, 4300, "Earlier Shell" }).Succeeded());
        REQUIRE(registry.ApplyBackendGroupInviteResult(
                            { 4300, bahamut::world::kLinkshellInviteRelationGroupType, 1 })
                    .Succeeded());
        const auto earlier = registry.GetLinkshellByName("Earlier Shell");
        REQUIRE(earlier.has_value());
        // Numbering follows group ids, not the order the client learned the shells.
        CHECK(registry.GetPlayerLinkshellSlot(4300, earlier->groupId) == 1);
        const auto login = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), 4300, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
        REQUIRE(login.has_value());
        const auto replay = registry.BuildLoginReplayPlan(4300, *login);
        REQUIRE(replay.Succeeded());
        std::vector<std::uint64_t> projectedGroups;
        for (const auto& output : replay.clientPacketSends)
        {
            if (output.targetSessionId == 4300 &&
                output.packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader) &&
                ReadUInt32At(output.packet.payload, 0x30) == bahamut::world::kLinkshellGroupType)
            {
                bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(output.packet.payload).subspan(0x28));
                projectedGroups.push_back(reader.ReadUInt64().value());
            }
        }
        CHECK(projectedGroups == std::vector<std::uint64_t>{ shell->groupId, earlier->groupId });
        CHECK(registry.GetPlayerLinkshellSlot(4300, shell->groupId) == 0);
        CHECK(registry.GetPlayerLinkshellSlot(4300, earlier->groupId) == 1);
        // The queued line's number is still the shell's, so it is delivered.
        CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(send, registry));
        CHECK(bahamut::world::BuildPendingWorldClientResponse(first, pending, registry, &peers).has_value());
    }
}

TEST_CASE("queued party chat rejects an old registration after retained reconnect", "[world][party][world-response]")
{
    const auto                                 routes = MakeDisconnectRouteTable();
    bahamut::world::WorldClientSessionRegistry registry;
    StartDisconnectZoneSession(registry, routes, 4200);
    StartDisconnectZoneSession(registry, routes, 4300);
    registry.SetSessionName(4200, "Sender");
    registry.SetSessionName(4300, "Recipient");
    JoinDisconnectParty(registry, 4200, 4300);
    const auto group = registry.GetPartySnapshot(4300);
    REQUIRE(group.has_value());
    const auto oldRecipient = *registry.GetZoneSession(4300);
    REQUIRE(oldRecipient.partyEntryToken.has_value());
    REQUIRE(registry.GetZoneSession(4200)->partyEntryToken.has_value());
    const auto oldChat = registry.BuildSelectedGroupChatPlan(4200,
                                                             { *registry.GetZoneSession(4200)->partyEntryToken, "old registration" });
    REQUIRE(oldChat.Succeeded());
    REQUIRE(oldChat.clientPacketSends.size() == 1);
    REQUIRE(oldChat.clientPacketSends[0].selectedGroupAuthorization.has_value());
    CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(oldChat.clientPacketSends[0], registry));
    const bahamut::net::TcpPeer                                       recipientPeer{ "127.0.0.1", 6901 };
    const auto                                                        recipientKey = bahamut::net::FormatTcpPeer(recipientPeer);
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel> peers        = {
        { "sender", { bahamut::world::WorldClientChannel::Chat, 4200 } },
        { recipientKey, { bahamut::world::WorldClientChannel::Chat, 4300 } }
    };
    bahamut::world::PendingWorldClientPackets pending;
    bahamut::world::QueueCrossPeerWorldClientPackets("sender", oldChat.clientPacketSends, peers, pending, bahamut::world::kWorldPendingClientPacketByteLimit, &registry);
    REQUIRE(pending.contains(recipientKey));
    REQUIRE(registry.ApplyClientDisconnect(4300).Succeeded());
    CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(oldChat.clientPacketSends[0], registry));
    REQUIRE(registry.GetRetiringMapOwner(4300) != nullptr);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ 4300, 0, 0, oldRecipient.registrationGeneration }, routes).Succeeded());
    REQUIRE(registry.GetRetiringMapOwner(4300) == nullptr);
    StartDisconnectZoneSession(registry, routes, 4300);
    const auto login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), 4300, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    REQUIRE(login.has_value());
    REQUIRE(registry.BuildLoginReplayPlan(4300, *login).Succeeded());
    const auto* currentRecipient = registry.GetZoneSession(4300);
    REQUIRE(currentRecipient != nullptr);
    CHECK(currentRecipient->registrationGeneration != oldRecipient.registrationGeneration);
    CHECK(currentRecipient->partyGroupId == group->groupId);
    CHECK(currentRecipient->partyEntryToken == oldRecipient.partyEntryToken);
    CHECK(currentRecipient->partyMembershipGeneration == oldRecipient.partyMembershipGeneration);
    CHECK(registry.GetPartySnapshot(4300)->memberActorIds == group->memberActorIds);
    CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(oldChat.clientPacketSends[0], registry));
    const auto staleResponse = bahamut::world::BuildPendingWorldClientResponse(recipientPeer, pending, registry, &peers);
    CHECK_FALSE(staleResponse.has_value());
    CHECK(pending.empty());

    const auto currentChat = registry.BuildSelectedGroupChatPlan(4200,
                                                                 { *registry.GetZoneSession(4200)->partyEntryToken, "current registration" });
    REQUIRE(currentChat.Succeeded());
    REQUIRE(currentChat.clientPacketSends.size() == 1);
    CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(currentChat.clientPacketSends[0], registry));
    bahamut::world::QueueCrossPeerWorldClientPackets("sender", currentChat.clientPacketSends, peers, pending, bahamut::world::kWorldPendingClientPacketByteLimit, &registry);
    const auto currentResponse = bahamut::world::BuildPendingWorldClientResponse(recipientPeer, pending, registry, &peers);
    REQUIRE(currentResponse.has_value());
    const auto parsed = bahamut::protocol::ParseBasePacket(*currentResponse);
    REQUIRE(parsed.Succeeded());
    REQUIRE(parsed.packet->subPackets.size() == 1);
    CHECK(parsed.packet->subPackets[0].GameOpcode() == 0x00C9);
    CHECK(parsed.packet->subPackets[0].header.targetId == 4300);
    CHECK(ReadUInt32At(parsed.packet->subPackets[0].payload, 0x00) == currentRecipient->partyEntryToken);
    CHECK_FALSE(bahamut::world::BuildPendingWorldClientResponse(recipientPeer, pending, registry, &peers).has_value());
    CHECK(pending.empty());
}

namespace
{

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t      kChatFixtureC2sSize    = 552;
constexpr std::size_t      kChatFixtureS2cSize    = 584;
constexpr std::uint32_t    kChatFixtureToken      = 0x11121314;
constexpr std::string_view kChatFixtureName       = "Synthetic Sender";
constexpr std::string_view kChatFixtureMessage    = "synthetic party message";
constexpr std::size_t      kChatSourceOffset      = 0x04;
constexpr std::size_t      kChatDestinationOffset = 0x08;
constexpr std::size_t      kChatTokenOffset       = 0x20;
constexpr std::uint64_t    kChatFrameTimestamp    = 1234567890123;
constexpr std::uint16_t    kChatServerId          = 1;
constexpr std::uint32_t    kChatSender            = 4200;
constexpr std::uint32_t    kChatSameZone          = 4300;
constexpr std::uint32_t    kChatCrossZone         = 4400;
constexpr std::uint32_t    kChatOutsider          = 4500;
constexpr std::string_view kChatSourceAddress     = "192.0.2.90";

Bytes ReadChatFixture(std::string_view name)
{
    const std::string path = "src/test/tests/fixtures/world_party_chat_00c9/" + std::string(name);
    std::ifstream     file(path, std::ios::binary);
    INFO("fixture " << path);
    REQUIRE(file.is_open());
    return Bytes(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void PutU32(Bytes& bytes, std::size_t offset, std::uint32_t value)
{
    REQUIRE(offset + sizeof(value) <= bytes.size());
    for (std::size_t index = 0; index < sizeof(value); ++index)
    {
        bytes[offset + index] = static_cast<std::uint8_t>(value >> (8 * index));
    }
}

void PutText(Bytes& bytes, std::size_t offset, std::string_view text)
{
    REQUIRE(offset + text.size() <= bytes.size());
    std::copy(text.begin(), text.end(), bytes.begin() + static_cast<std::ptrdiff_t>(offset));
}

std::string TextAt(const Bytes& bytes, std::size_t offset, std::size_t fieldSize)
{
    REQUIRE(offset + fieldSize <= bytes.size());
    const auto begin = bytes.begin() + static_cast<std::ptrdiff_t>(offset);
    const auto end   = begin + static_cast<std::ptrdiff_t>(fieldSize);
    return std::string(begin, std::find(begin, end, std::uint8_t{ 0 }));
}

// Every byte of the published synthetic subevents, rebuilt from field values.
Bytes ExpectedChatFixture(bool serverToClient)
{
    Bytes bytes(serverToClient ? kChatFixtureS2cSize : kChatFixtureC2sSize, 0);
    PutU32(bytes, 0x00, serverToClient ? 0x00030248U : 0x00030228U);
    PutU32(bytes, kChatSourceOffset, 0x01020304);
    PutU32(bytes, kChatDestinationOffset, serverToClient ? 0x05060708U : 0x01020304U);
    PutU32(bytes, 0x0C, serverToClient ? 0U : 0x21222324U);
    PutU32(bytes, 0x10, 0x00C90014);
    PutU32(bytes, 0x18, 10);
    PutU32(bytes, kChatTokenOffset, kChatFixtureToken);
    if (serverToClient)
    {
        PutText(bytes, 0x24, kChatFixtureName);
        PutText(bytes, 0x44, kChatFixtureMessage);
    }
    else
    {
        PutText(bytes, 0x24, kChatFixtureMessage);
        bytes[0x224] = 0xA1;
        bytes[0x225] = 0xB2;
        bytes[0x226] = 0xC3;
        bytes[0x227] = 0xD4;
    }
    return bytes;
}

bahamut::world::RouteTable MakeChatRouteTable()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };
    return std::move(*bahamut::world::BuildRouteTable(records).table);
}

bahamut::world::WorldClientSessionRegistry ComposeChatRegistry()
{
    bahamut::world::WorldConfig config;
    config.serverId = kChatServerId;
    auto registry   = bahamut::world::ComposeWorldClientSessionRegistry(config);
    // Production admission refuses logins routed to a Map without an established association.
    bahamut::ipc::PeerNonce nonce{};
    nonce[0] = 3;
    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce);
    registry.BindIpcAssociation({ "127.0.0.2", 1989 }, nonce);
    return registry;
}

struct ChatStatus
{
    std::uint32_t id                     = 0;
    std::uint32_t token                  = 0;
    std::uint64_t groupId                = 0;
    std::uint64_t membershipGeneration   = 0;
    std::uint64_t registrationGeneration = 0;
};

// Admission, party and queue state that the production listener keeps per world.
struct ChatScenario
{
    bahamut::db::testing::ScopedFakeDatabase                            fake;
    bahamut::world::RouteTable                                          routes   = MakeChatRouteTable();
    bahamut::world::WorldClientSessionRegistry                          registry = ComposeChatRegistry();
    std::unordered_map<std::uint32_t, bahamut::world::WorldPeerChannel> zoneIdentity;
    std::unordered_map<std::uint32_t, bahamut::world::WorldPeerChannel> chatIdentity;
    std::unordered_map<std::uint32_t, bahamut::net::TcpPeer>            zonePeer;
    std::unordered_map<std::uint32_t, bahamut::net::TcpPeer>            chatPeer;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>   peerChannels;
    std::vector<bahamut::world::WorldClientPacketSend>                  produced;
    bahamut::world::PendingWorldClientPackets                           pending;

    bahamut::world::WorldPacketProcessorResult Process(
        bahamut::protocol::ConnectionType               type,
        const bahamut::protocol::SubPacket&             packet,
        std::optional<bahamut::world::WorldPeerChannel> identity,
        std::string_view                                sourceAddress = {})
    {
        const auto base = bahamut::protocol::MakeBasePacket(
            type, true, std::span<const bahamut::protocol::SubPacket>(&packet, 1), kChatFrameTimestamp);
        REQUIRE(base.has_value());
        const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
        REQUIRE(bytes.has_value());
        return bahamut::world::ProcessWorldClientBasePacket(
            *bytes, registry, routes, 193, identity, sourceAddress);
    }

    // One real session-ID frame per channel; the credential and profile rows are scripted at this use site.
    void Admit(
        bahamut::protocol::ConnectionType type,
        std::uint32_t                     id,
        std::uint32_t                     credential,
        std::uint64_t                     zoneId,
        const std::string&                name)
    {
        using bahamut::db::testing::ParamAs;
        using bahamut::db::testing::Row;
        const bool        zone  = type == bahamut::protocol::ConnectionType::Zone;
        const std::size_t start = fake.db.calls.size();
        fake.db.enqueueSelect({ "character_id" }, { Row{ static_cast<std::uint64_t>(id) } });
        if (zone)
        {
            fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
                                  { Row{ zoneId, std::uint64_t{ 0 }, name, std::string{} } });
            fake.db.enqueueSelect({ "zone_id" });
            // The zone registration claims chara_sessions under a zero lock wait, then restores it.
            fake.db.enqueueSelect({ "lock_wait_timeout" }, { Row{ std::uint64_t{ 50 } } });
            fake.db.enqueueUpdate(0);
            fake.db.enqueueUpdate(1);
            fake.db.enqueueUpdate(0);
        }
        fake.db.enqueueUpdate(1);

        const auto sessionFrame = MakeDisconnectSessionIdSubPacket(credential);
        REQUIRE(sessionFrame.has_value());
        const auto result = Process(type, *sessionFrame, std::nullopt, kChatSourceAddress);
        INFO("admit " << id << (zone ? " zone" : " chat"));
        REQUIRE(result.Succeeded());
        REQUIRE(result.establishedIdentity.has_value());
        const bahamut::world::WorldPeerChannel identity = *result.establishedIdentity;
        REQUIRE(identity.channel == (zone ? bahamut::world::WorldClientChannel::Zone : bahamut::world::WorldClientChannel::Chat));
        REQUIRE(identity.ownedSessionId == id);
        REQUIRE(identity.admissionCredential == credential);
        REQUIRE(identity.connectionGeneration != 0);
        REQUIRE(registry.IsCurrentPeer(identity));

        const auto& calls = fake.db.calls;
        REQUIRE(calls.size() == start + (zone ? 8U : 2U));
        const std::uint8_t channelByte = static_cast<std::uint8_t>(type);
        const auto&        lookup      = calls[start];
        const auto&        consume     = calls.back();
        REQUIRE(lookup.query == bahamut::world::kFindWorldSessionKeySql);
        REQUIRE(ParamAs<std::uint16_t>(lookup.params[1]) == kChatServerId);
        REQUIRE(ParamAs<std::uint8_t>(lookup.params[2]) == channelByte);
        REQUIRE(consume.query == bahamut::world::kConsumeWorldSessionKeySql);
        REQUIRE(ParamAs<std::uint32_t>(consume.params[1]) == id);
        REQUIRE(ParamAs<std::uint16_t>(consume.params[2]) == kChatServerId);
        REQUIRE(ParamAs<std::uint8_t>(consume.params[3]) == channelByte);
        if (zone)
        {
            REQUIRE(calls[start + 1].query == bahamut::world::kLoadCharacterZoneSql);
            REQUIRE(ParamAs<std::uint32_t>(calls[start + 1].params[0]) == id);
            REQUIRE(calls[start + 2].query == bahamut::world::kLoadCharacterJailSql);
            REQUIRE(ParamAs<std::uint32_t>(calls[start + 2].params[0]) == id);
            REQUIRE(calls[start + 3].query == bahamut::world::kReadLockWaitTimeoutSql);
            REQUIRE(calls[start + 4].query == bahamut::world::kSetLockWaitTimeoutSql);
            REQUIRE(calls[start + 5].query == bahamut::world::kClaimCharacterSessionSql);
            REQUIRE(calls[start + 6].query == bahamut::world::kSetLockWaitTimeoutSql);
            REQUIRE(ParamAs<std::uint32_t>(calls[start + 5].params[0]) == id);
            REQUIRE(registry.GetZoneSession(id) != nullptr);
            REQUIRE(registry.GetZoneSession(id)->currentZoneId == zoneId);
            REQUIRE(registry.GetSessionName(id) == name);
            // The routed Map confirms Begin, as it does before releasing client traffic.
            REQUIRE(registry.ApplyScopedSessionBeginConfirm(registry.CaptureIpcScope(id), { id, 0 }).Succeeded());
        }

        const auto port                          = static_cast<std::uint16_t>(7000 + id % 1000 * 2 + (zone ? 0 : 1));
        const auto peer                          = bahamut::net::TcpPeer{ "127.0.0.1", port };
        (zone ? zoneIdentity : chatIdentity)[id] = identity;
        (zone ? zonePeer : chatPeer).insert_or_assign(id, peer);
        peerChannels[bahamut::net::FormatTcpPeer(peer)] = identity;
    }

    void AdmitPlayer(std::uint32_t id, std::uint64_t zoneId, const std::string& name)
    {
        Admit(bahamut::protocol::ConnectionType::Zone, id, id + 7000, zoneId, name);
        Admit(bahamut::protocol::ConnectionType::Chat, id, id + 7000, zoneId, name);
    }

    void Keep(const bahamut::world::WorldBackendSessionPlan& plan)
    {
        REQUIRE(plan.Succeeded());
        produced.insert(produced.end(), plan.clientPacketSends.begin(), plan.clientPacketSends.end());
    }

    void JoinParty(std::uint32_t inviter, std::uint32_t invitee)
    {
        Keep(registry.ApplyBackendPartyInvite({ inviter, 1, "", invitee }));
        Keep(bahamut::tests::harness::CompletePartyInvite(registry, { invitee, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }));
    }

    // Reads the latest produced GroupHeader at application +0x64, apart from registry state.
    std::optional<std::uint32_t> ProducedToken(std::uint32_t id) const
    {
        for (auto send = produced.rbegin(); send != produced.rend(); ++send)
        {
            if (send->targetSessionId == id &&
                send->packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader))
            {
                return ReadUInt32At(send->packet.payload, 0x64);
            }
        }
        return std::nullopt;
    }

    ChatStatus ChatStatusFor(std::uint32_t id) const
    {
        INFO("chat status " << id);
        const auto* session = registry.GetZoneSession(id);
        REQUIRE(session != nullptr);
        REQUIRE(session->partyEntryToken.has_value());
        REQUIRE(ProducedToken(id) == session->partyEntryToken);
        const auto party = registry.GetPartySnapshot(id);
        REQUIRE(party.has_value());
        REQUIRE(party->groupId == session->partyGroupId);
        return { id, *session->partyEntryToken, session->partyGroupId, session->partyMembershipGeneration, session->registrationGeneration };
    }

    // The fixture request with only the admitted sender and its roster token replaced.
    bahamut::world::WorldPacketProcessorResult SendChat(const Bytes& c2s)
    {
        Bytes request = c2s;
        PutU32(request, kChatSourceOffset, kChatSender);
        PutU32(request, kChatDestinationOffset, kChatSender);
        PutU32(request, kChatTokenOffset, ChatStatusFor(kChatSender).token);
        const auto parsed = bahamut::protocol::ParseSubPacket(request);
        REQUIRE(parsed.Succeeded());
        REQUIRE(parsed.bytesRead == request.size());
        return Process(bahamut::protocol::ConnectionType::Chat, *parsed.packet, chatIdentity.at(kChatSender));
    }

    void Queue(const bahamut::world::WorldPacketProcessorResult& processed)
    {
        bahamut::world::QueueCrossPeerWorldClientPackets(
            bahamut::net::FormatTcpPeer(chatPeer.at(kChatSender)), processed.clientPacketSends, peerChannels, pending, bahamut::world::kWorldPendingClientPacketByteLimit, &registry);
    }

    std::optional<Bytes> Drain(const bahamut::net::TcpPeer& peer)
    {
        return bahamut::world::BuildPendingWorldClientResponse(peer, pending, registry, &peerChannels);
    }

    bool Queued(std::uint32_t id) const
    {
        return pending.contains(bahamut::net::FormatTcpPeer(chatPeer.at(id)));
    }
};

// Processor output must hold exactly these recipients, each with its own captured chat status.
void RequireProcessedRecipients(
    const bahamut::world::WorldPacketProcessorResult& processed,
    const std::vector<ChatStatus>&                    recipients,
    const bahamut::world::WorldClientSessionRegistry& registry)
{
    REQUIRE(processed.Succeeded());
    REQUIRE(processed.error == bahamut::world::WorldPacketProcessorError::None);
    REQUIRE(processed.handledPacket);
    REQUIRE(processed.sessionId == kChatSender);
    REQUIRE(processed.clientSends.empty());
    REQUIRE(processed.backendSends.empty());
    REQUIRE(processed.clientPacketSends.size() == recipients.size());
    for (const ChatStatus& recipient : recipients)
    {
        INFO("recipient " << recipient.id);
        const auto send = std::find_if(
            processed.clientPacketSends.begin(), processed.clientPacketSends.end(), [&](const auto& candidate)
            {
                return candidate.targetSessionId == recipient.id;
            });
        REQUIRE(send != processed.clientPacketSends.end());
        REQUIRE(send->targetChannel == bahamut::world::WorldClientChannel::Chat);
        REQUIRE(send->packet.GameOpcode() == 0x00C9);
        REQUIRE(send->packet.header.sourceId == 0);
        REQUIRE(ReadUInt32At(send->packet.payload, 0) == recipient.token);
        REQUIRE(send->selectedGroupAuthorization.has_value());
        const auto& authorization = *send->selectedGroupAuthorization;
        REQUIRE(authorization.kind == bahamut::world::WorldClientPacketSend::SelectedGroupAuthorization::Kind::Party);
        REQUIRE(authorization.groupId == recipient.groupId);
        REQUIRE(authorization.membershipGeneration == recipient.membershipGeneration);
        REQUIRE(authorization.entryToken == recipient.token);
        REQUIRE(authorization.targetSessionId == recipient.id);
        REQUIRE(authorization.targetChannel == bahamut::world::WorldClientChannel::Chat);
        REQUIRE(authorization.sessionGeneration == recipient.registrationGeneration);
        REQUIRE(bahamut::world::IsWorldClientPacketSendAuthorized(*send, registry));
    }
}

// The drained frame against the pristine s2c with only source, destination and token replaced.
void RequireDeliveredFrame(
    const std::optional<Bytes>& response,
    const Bytes&                s2c,
    std::uint32_t               recipient,
    std::uint32_t               token)
{
    INFO("delivery to " << recipient);
    REQUIRE(response.has_value());
    REQUIRE(response->size() == bahamut::protocol::kBasePacketHeaderSize + s2c.size());
    const auto parsed = bahamut::protocol::ParseBasePacket(*response);
    REQUIRE(parsed.Succeeded());
    REQUIRE(parsed.bytesRead == response->size());
    REQUIRE(parsed.packet->header.isAuthenticated);
    REQUIRE_FALSE(parsed.packet->header.isCompressed);
    REQUIRE(parsed.packet->header.connectionType == bahamut::protocol::ConnectionType::Unknown);
    REQUIRE(parsed.packet->header.numSubpackets == 1);
    REQUIRE(parsed.packet->subPackets.size() == 1);

    Bytes expected = s2c;
    PutU32(expected, kChatSourceOffset, 0);
    PutU32(expected, kChatDestinationOffset, recipient);
    PutU32(expected, kChatTokenOffset, token);
    const auto& packet = parsed.packet->subPackets[0];
    REQUIRE(bahamut::protocol::SerializeSubPacket(packet) == expected);
    REQUIRE(packet.GameOpcode() == 0x00C9);
    REQUIRE(packet.header.subpacketSize == s2c.size());
    REQUIRE(packet.header.sourceId == 0);
    REQUIRE(packet.header.targetId == recipient);
    REQUIRE(ReadUInt32At(packet.payload, 0) == token);
    REQUIRE(TextAt(packet.payload, 0x04, 0x20) == kChatFixtureName);
    REQUIRE(TextAt(packet.payload, 0x24, 0x200) == kChatFixtureMessage);
}

} // namespace

TEST_CASE("World party chat synthetic fixtures retain pinned bytes", "[world][party][world-response]")
{
    const Bytes c2s = ReadChatFixture("c2s.bin");
    const Bytes s2c = ReadChatFixture("s2c.bin");
    REQUIRE(c2s.size() == kChatFixtureC2sSize);
    REQUIRE(s2c.size() == kChatFixtureS2cSize);
    REQUIRE(c2s == ExpectedChatFixture(false));
    REQUIRE(s2c == ExpectedChatFixture(true));
    REQUIRE(ReadUInt32At(c2s, kChatSourceOffset) == 0x01020304U);
    REQUIRE(ReadUInt32At(s2c, kChatSourceOffset) == 0x01020304U);
    REQUIRE(ReadUInt32At(s2c, kChatDestinationOffset) == 0x05060708U);

    for (const Bytes* fixture : { &c2s, &s2c })
    {
        const auto parsed = bahamut::protocol::ParseSubPacket(*fixture);
        REQUIRE(parsed.Succeeded());
        REQUIRE(parsed.bytesRead == fixture->size());
        REQUIRE(parsed.packet->GameOpcode() == 0x00C9);
        REQUIRE(bahamut::protocol::SerializeSubPacket(*parsed.packet) == *fixture);
    }

    const auto request = bahamut::protocol::ParseSubPacket(c2s);
    REQUIRE(request.Succeeded());
    const auto inner = bahamut::protocol::world::ParsePartyChatMessagePacket(*request.packet);
    REQUIRE(inner.Succeeded());
    REQUIRE(inner.packet->selectedGroupEntryToken == kChatFixtureToken);
    REQUIRE(inner.packet->message == kChatFixtureMessage);
    const std::array<std::uint8_t, 4> tail = { 0xA1, 0xB2, 0xC3, 0xD4 };
    REQUIRE(inner.packet->opaqueTail == tail);

    // Native output keeps source and destination zero and differs from the pristine capture only there.
    Bytes expected = s2c;
    PutU32(expected, kChatSourceOffset, 0);
    PutU32(expected, kChatDestinationOffset, 0);
    const auto built = bahamut::protocol::world::BuildSelectedGroupChatMessagePacket(
        kChatFixtureToken, kChatFixtureName, kChatFixtureMessage);
    REQUIRE(built.has_value());
    REQUIRE(built->header.sourceId == 0);
    REQUIRE(bahamut::protocol::SerializeSubPacket(*built) == expected);
}

TEST_CASE("World party chat composes admitted recipient delivery", "[world][party][admission][world-response]")
{
    const Bytes c2s = ReadChatFixture("c2s.bin");
    const Bytes s2c = ReadChatFixture("s2c.bin");

    ChatScenario scenario;
    scenario.AdmitPlayer(kChatSender, 193, std::string(kChatFixtureName));
    scenario.AdmitPlayer(kChatSameZone, 193, "Same Zone");
    scenario.AdmitPlayer(kChatCrossZone, 184, "Cross Zone");
    scenario.AdmitPlayer(kChatOutsider, 193, "Outsider");
    scenario.JoinParty(kChatSender, kChatSameZone);
    scenario.JoinParty(kChatSender, kChatCrossZone);

    const auto party = scenario.registry.GetPartySnapshot(kChatSender);
    REQUIRE(party.has_value());
    REQUIRE(party->memberActorIds.size() == 3);
    const auto outsider = scenario.registry.GetPartySnapshot(kChatOutsider);
    REQUIRE((!outsider.has_value() || outsider->groupId != party->groupId));
    REQUIRE(scenario.registry.GetZoneSession(kChatOutsider)->partyGroupId != party->groupId);
    const ChatStatus same  = scenario.ChatStatusFor(kChatSameZone);
    const ChatStatus cross = scenario.ChatStatusFor(kChatCrossZone);
    REQUIRE(same.groupId == party->groupId);
    REQUIRE(cross.groupId == party->groupId);

    const auto processed = scenario.SendChat(c2s);
    RequireProcessedRecipients(processed, { same, cross }, scenario.registry);

    scenario.Queue(processed);
    REQUIRE(scenario.pending.size() == 2);
    for (const ChatStatus& recipient : { same, cross })
    {
        REQUIRE(scenario.Queued(recipient.id));
        const auto& queued = scenario.pending.at(bahamut::net::FormatTcpPeer(scenario.chatPeer.at(recipient.id)));
        REQUIRE(queued.sends.size() == 1);
        REQUIRE(queued.sends[0].packet.header.sourceId == 0);
        REQUIRE(queued.sends[0].packet.header.targetId == recipient.id);
    }
    for (const std::uint32_t excluded : { kChatSender, kChatOutsider })
    {
        REQUIRE_FALSE(scenario.Queued(excluded));
    }
    for (const std::uint32_t id : { kChatSender, kChatSameZone, kChatCrossZone, kChatOutsider })
    {
        REQUIRE_FALSE(scenario.pending.contains(bahamut::net::FormatTcpPeer(scenario.zonePeer.at(id))));
    }

    REQUIRE_FALSE(scenario.Drain(scenario.zonePeer.at(kChatSameZone)).has_value());
    REQUIRE(scenario.pending.size() == 2);
    RequireDeliveredFrame(scenario.Drain(scenario.chatPeer.at(kChatSameZone)), s2c, kChatSameZone, same.token);
    REQUIRE(scenario.pending.size() == 1);
    REQUIRE_FALSE(scenario.Queued(kChatSameZone));
    RequireDeliveredFrame(scenario.Drain(scenario.chatPeer.at(kChatCrossZone)), s2c, kChatCrossZone, cross.token);
    REQUIRE(scenario.pending.empty());
    REQUIRE_FALSE(scenario.Drain(scenario.chatPeer.at(kChatSameZone)).has_value());
    REQUIRE_FALSE(scenario.Drain(scenario.chatPeer.at(kChatCrossZone)).has_value());
}

TEST_CASE("World party chat replacement revokes old recipient delivery", "[world][party][admission][world-response]")
{
    const Bytes c2s = ReadChatFixture("c2s.bin");
    const Bytes s2c = ReadChatFixture("s2c.bin");

    ChatScenario scenario;
    scenario.AdmitPlayer(kChatSender, 193, std::string(kChatFixtureName));
    scenario.AdmitPlayer(kChatSameZone, 193, "Same Zone");
    scenario.AdmitPlayer(kChatCrossZone, 184, "Cross Zone");
    scenario.JoinParty(kChatSender, kChatSameZone);
    scenario.JoinParty(kChatSender, kChatCrossZone);

    const ChatStatus same         = scenario.ChatStatusFor(kChatSameZone);
    const ChatStatus oldCross     = scenario.ChatStatusFor(kChatCrossZone);
    const auto       oldProcessed = scenario.SendChat(c2s);
    RequireProcessedRecipients(oldProcessed, { same, oldCross }, scenario.registry);
    const auto oldCrossSend = std::find_if(
        oldProcessed.clientPacketSends.begin(), oldProcessed.clientPacketSends.end(), [](const auto& send)
        {
            return send.targetSessionId == kChatCrossZone;
        });
    REQUIRE(oldCrossSend != oldProcessed.clientPacketSends.end());
    scenario.Queue(oldProcessed);
    REQUIRE(scenario.pending.size() == 2);

    scenario.Keep(scenario.registry.ApplyBackendPartyLeave({ kChatCrossZone, false }));
    REQUIRE_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(*oldCrossSend, scenario.registry));
    scenario.JoinParty(kChatSender, kChatCrossZone);
    // The token number returns, so only the membership generation can keep the old send revoked.
    const ChatStatus newCross = scenario.ChatStatusFor(kChatCrossZone);
    REQUIRE(newCross.groupId == oldCross.groupId);
    REQUIRE(newCross.token == oldCross.token);
    REQUIRE(newCross.membershipGeneration != oldCross.membershipGeneration);
    REQUIRE(newCross.registrationGeneration == oldCross.registrationGeneration);
    REQUIRE_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(*oldCrossSend, scenario.registry));
    REQUIRE(scenario.ChatStatusFor(kChatSameZone).membershipGeneration == same.membershipGeneration);

    REQUIRE_FALSE(scenario.Drain(scenario.chatPeer.at(kChatCrossZone)).has_value());
    REQUIRE_FALSE(scenario.Queued(kChatCrossZone));
    REQUIRE(scenario.Queued(kChatSameZone));
    RequireDeliveredFrame(scenario.Drain(scenario.chatPeer.at(kChatSameZone)), s2c, kChatSameZone, same.token);
    REQUIRE(scenario.pending.empty());

    const auto freshProcessed = scenario.SendChat(c2s);
    RequireProcessedRecipients(freshProcessed, { scenario.ChatStatusFor(kChatSameZone), newCross }, scenario.registry);
    scenario.Queue(freshProcessed);
    REQUIRE(scenario.pending.size() == 2);
    RequireDeliveredFrame(scenario.Drain(scenario.chatPeer.at(kChatSameZone)), s2c, kChatSameZone, same.token);
    RequireDeliveredFrame(scenario.Drain(scenario.chatPeer.at(kChatCrossZone)), s2c, kChatCrossZone, newCross.token);
    REQUIRE(scenario.pending.empty());
    REQUIRE_FALSE(scenario.Drain(scenario.chatPeer.at(kChatSameZone)).has_value());
    REQUIRE_FALSE(scenario.Drain(scenario.chatPeer.at(kChatCrossZone)).has_value());
}

TEST_CASE("World queued recipient work retains its original scope", "[world][world-response]")
{
    using namespace bahamut::world;
    const auto                 routes = MakeDisconnectRouteTable();
    WorldClientSessionRegistry registry;
    bahamut::ipc::PeerNonce    nonce{};
    nonce[0] = 3;
    registry.BindIpcAssociation({ "127.0.0.1", 1989 }, nonce);
    StartDisconnectZoneSession(registry, routes, 4200);
    StartDisconnectZoneSession(registry, routes, 4300);
    JoinDisconnectParty(registry, 4200, 4300);
    const auto oldScope  = registry.CaptureIpcScope(4300);
    const auto departure = registry.ApplyClientDisconnect(4200);
    REQUIRE(registry.GetZoneSession(4200) == nullptr);
    REQUIRE(departure.backendSend);
    CHECK(departure.backendSend->scope.sessionId == 4200);
    REQUIRE_FALSE(departure.clientPacketSends.empty());
    const auto recipient = std::find_if(departure.clientPacketSends.begin(), departure.clientPacketSends.end(), [](const auto& send)
                                        {
                                            return send.targetSessionId == 4300;
                                        });
    REQUIRE(recipient != departure.clientPacketSends.end());
    CHECK(recipient->scope == oldScope);
    const bahamut::net::TcpPeer                                    peer{ "127.0.0.1", 6201 };
    const auto                                                     key = bahamut::net::FormatTcpPeer(peer);
    std::unordered_map<std::string, WorldPeerChannel>              channels{ { key, { WorldClientChannel::Zone, 4300 } } };
    std::unordered_map<std::string, std::uint32_t>                 sessions{ { key, 4300 } };
    std::unordered_map<std::string, DeferredBackendClientResponse> backend;
    PendingWorldClientPackets                                      queued;
    QueueCrossPeerWorldClientPackets("sender", std::span<const WorldClientPacketSend>(&*recipient, 1), channels, queued, kWorldPendingClientPacketByteLimit, &registry);
    REQUIRE(queued.at(key).sends.size() == 1);
    CHECK(queued.at(key).sends.front().scope == oldScope);
    WorldIpcContext context{ registry, routes, sessions, channels, backend };
    StashWorldClientPacketSendForDelivery(context, *recipient);
    REQUIRE(backend.at(key).scope == oldScope);

    const auto endPlan = registry.ApplyClientDisconnect(4300);
    REQUIRE(endPlan.backendSend);
    const auto end = std::get<bahamut::ipc::SessionEnd>(endPlan.backendSend->message);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ 4300, 0, 0, end.worldRegistrationGeneration }, routes).Succeeded());
    StartDisconnectZoneSession(registry, routes, 4300);
    const auto current = registry.CaptureIpcScope(4300);
    CHECK(current != oldScope);
    CHECK_FALSE(BuildPendingWorldClientResponse(peer, queued, registry, &channels).has_value());
    CHECK(queued.empty());
    CHECK_FALSE(BuildPendingBackendResponse(peer, backend, &registry, &channels).has_value());
    CHECK(backend.empty());
    StashWorldClientPacketSendForDelivery(context, *recipient);
    CHECK(backend.empty());
    QueueCrossPeerWorldClientPackets("sender", std::span<const WorldClientPacketSend>(&*recipient, 1), channels, queued, kWorldPendingClientPacketByteLimit, &registry);
    CHECK(queued.empty());

    const auto fresh = registry.MakeClientPacketSend(4300, recipient->packet);
    CHECK(fresh.scope == current);
    QueueCrossPeerWorldClientPackets("sender", std::span<const WorldClientPacketSend>(&fresh, 1), channels, queued, kWorldPendingClientPacketByteLimit, &registry);
    REQUIRE(BuildPendingWorldClientResponse(peer, queued, registry, &channels).has_value());
    StashWorldClientPacketSendForDelivery(context, fresh);
    REQUIRE(backend.at(key).scope == current);
    REQUIRE(BuildPendingBackendResponse(peer, backend, &registry, &channels).has_value());
}
