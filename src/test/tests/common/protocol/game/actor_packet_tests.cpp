#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x00ca_position_update.h"
#include "protocol/game/c2s/0x00cc_lock_target.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/c2s/0x00cf_countdown_request.h"
#include "protocol/game/s2c/0x000f_unknown_0xf.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x00cc_actor_instantiate.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00cf_move_actor_to_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x00d3_set_actor_target_animated.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/game/s2c/0x00d8_set_actor_bg_properties.h"
#include "protocol/game/s2c/0x00d9_play_bg_animation.h"
#include "protocol/game/s2c/0x00da_unknown_0xda.h"
#include "protocol/game/s2c/0x00db_set_actor_target.h"
#include "protocol/game/s2c/0x00de_reset_head.h"
#include "protocol/game/s2c/0x00e1_unknown_0xe1.h"
#include "protocol/game/s2c/0x00e3_set_actor_quest_graphic.h"
#include "protocol/game/s2c/0x00e4_set_sheathed_weapon_hidden.h"
#include "protocol/game/s2c/0x00e5_start_countdown.h"
#include "protocol/game/s2c/0x012e_set_talk_event_condition.h"
#include "protocol/game/s2c/0x0132_unknown_0x132.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0136_set_event_status.h"
#include "protocol/game/s2c/0x013c_command_result_x00.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/s2c/0x0145_set_actor_icon.h"
#include "protocol/game/s2c/0x016b_set_notice_event_condition.h"
#include "protocol/game/s2c/0x016c_set_emote_event_condition.h"
#include "protocol/game/s2c/0x016f_set_push_event_condition_with_circle.h"
#include "protocol/game/s2c/0x0170_set_push_event_condition_with_fan.h"
#include "protocol/game/s2c/0x0175_set_push_event_condition_with_trigger_box.h"
#include "protocol/game/s2c/0x0177_set_actor_status.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "protocol/game/s2c/0x0193_set_control_state.h"
#include "protocol/game/s2c/0x0195_set_enmity_indicator.h"
#include "protocol/game/s2c/command_results.h"
#include "protocol/game/s2c/gathering_strike.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

std::optional<bahamut::protocol::SubPacket> RoundTrip(const bahamut::protocol::SubPacket& packet)
{
    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(packet);
    if (!bytes.has_value())
    {
        return std::nullopt;
    }

    bahamut::protocol::SubPacketParseResult parsed = bahamut::protocol::ParseSubPacket(*bytes);
    if (!parsed.Succeeded())
    {
        return std::nullopt;
    }

    return std::move(parsed.packet);
}

std::optional<bahamut::protocol::SubPacket> BuildUpdatePlayerPositionPacket(
    std::uint32_t sessionId,
    std::uint64_t timestamp,
    float         x,
    float         y,
    float         z,
    float         rotation,
    std::uint16_t moveState,
    bool          includeTail = false)
{
    bahamut::protocol::ByteWriter payload(includeTail ? 0x20 : 0x1A);
    if (!payload.WriteUInt64(timestamp) || !payload.WriteFloat32(x) || !payload.WriteFloat32(y) || !payload.WriteFloat32(z) || !payload.WriteFloat32(rotation) || !payload.WriteUInt16(moveState))
    {
        return std::nullopt;
    }

    if (includeTail)
    {
        while (payload.Remaining() > 0)
        {
            if (!payload.WriteUInt8(0xCC))
            {
                return std::nullopt;
            }
        }
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::PositionUpdate),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildSetTargetPacket(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t attackTarget,
    bool          includeTail = false)
{
    bahamut::protocol::ByteWriter payload(includeTail ? 0x0C : 0x08);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(attackTarget))
    {
        return std::nullopt;
    }

    if (includeTail && !payload.WriteUInt32(0xAABBCCDD))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::SetTarget),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildLockTargetPacket(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t otherVal,
    bool          includeTail = false)
{
    bahamut::protocol::ByteWriter payload(includeTail ? 0x0C : 0x08);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(otherVal))
    {
        return std::nullopt;
    }

    if (includeTail && !payload.WriteUInt32(0xDDCCBBAA))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildCountdownRequestPacket(
    std::uint32_t    sessionId,
    std::uint8_t     countdownLength,
    std::uint64_t    syncTime,
    std::string_view text = {})
{
    bahamut::protocol::ByteWriter payload(0x30);
    if (!payload.WriteUInt8(countdownLength))
    {
        return std::nullopt;
    }

    while (payload.Size() < 0x08)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    if (!payload.WriteUInt64(syncTime))
    {
        return std::nullopt;
    }

    const auto                payloadBytes = payload.Bytes();
    std::vector<std::uint8_t> bytes(payloadBytes.begin(), payloadBytes.end());
    bytes.resize(0x30, 0);
    for (std::size_t index = 0; index < text.size() && index < 31; ++index)
    {
        bytes[0x10 + index] = static_cast<std::uint8_t>(text[index]);
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::CountdownRequest),
        sessionId,
        bytes);
}

bool PayloadRangeIsZero(const bahamut::protocol::SubPacket& packet, std::size_t start, std::size_t end)
{
    if (end > packet.payload.size())
    {
        return false;
    }

    for (std::size_t index = start; index < end; ++index)
    {
        if (packet.payload[index] != 0)
        {
            return false;
        }
    }

    return true;
}

std::optional<std::uint32_t> ReadUInt32At(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<std::uint64_t> ReadUInt64At(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt64();
}

std::optional<std::uint16_t> ReadUInt16At(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt16();
}

std::optional<std::uint8_t> ReadUInt8At(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt8();
}

std::optional<float> ReadFloat32At(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadFloat32();
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (offset + value.size() > packet.payload.size())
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

TEST_CASE("Add actor packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildAddActorPacket(
            0x100,
            bahamut::protocol::map::kAddActorSpawnValue,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "AddActorPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "AddActorPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "AddActorPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "AddActorPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::AddActor), "AddActorPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "AddActorPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "AddActorPacket should use eight-byte payload");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == bahamut::protocol::map::kAddActorSpawnValue, "AddActorPacket should preserve spawn value");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 1, roundTrip->payload.size()), "AddActorPacket should zero unused payload");
}

TEST_CASE("Remove actor packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildRemoveActorPacket(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "RemoveActorPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "RemoveActorPacket should round trip");

    std::optional<std::uint32_t> actorId = ReadUInt32At(*roundTrip, 0);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "RemoveActorPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "RemoveActorPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::RemoveActor), "RemoveActorPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "RemoveActorPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "RemoveActorPacket should use eight-byte payload");
    BAHAMUT_REQUIRE((actorId.has_value() && *actorId == 0x100), "RemoveActorPacket should write removed actor id");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 4, roundTrip->payload.size()), "RemoveActorPacket should zero unused payload");
}

TEST_CASE("Update player position packet parses its fields", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildUpdatePlayerPositionPacket(0x100, 0x1122334455667788, 1.0F, 2.0F, 3.0F, 4.0F, 2);
    BAHAMUT_REQUIRE(packet.has_value(), "UpdatePlayerPositionPacket should build");

    bahamut::protocol::map::UpdatePlayerPositionPacketParseResult parsed =
        bahamut::protocol::map::ParseUpdatePlayerPositionPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "UpdatePlayerPositionPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->timestamp == 0x1122334455667788, "UpdatePlayerPositionPacket should preserve timestamp");
    BAHAMUT_REQUIRE(parsed.packet->x == 1.0F, "UpdatePlayerPositionPacket should preserve x");
    BAHAMUT_REQUIRE(parsed.packet->y == 2.0F, "UpdatePlayerPositionPacket should preserve y");
    BAHAMUT_REQUIRE(parsed.packet->z == 3.0F, "UpdatePlayerPositionPacket should preserve z");
    BAHAMUT_REQUIRE(parsed.packet->rotation == 4.0F, "UpdatePlayerPositionPacket should preserve rotation");
    BAHAMUT_REQUIRE(parsed.packet->moveState == 2, "UpdatePlayerPositionPacket should preserve move state");
}

TEST_CASE("Update player position packet allows trailing bytes", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildUpdatePlayerPositionPacket(0x100, 0x01, 1.0F, 2.0F, 3.0F, 4.0F, 1, true);
    BAHAMUT_REQUIRE(packet.has_value(), "UpdatePlayerPositionPacket with tail should build");

    bahamut::protocol::map::UpdatePlayerPositionPacketParseResult parsed =
        bahamut::protocol::map::ParseUpdatePlayerPositionPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "UpdatePlayerPositionPacket should allow trailing bytes");
    BAHAMUT_REQUIRE(parsed.packet->moveState == 1, "UpdatePlayerPositionPacket should preserve prefix before trailing bytes");
}

TEST_CASE("Update player position packet rejects an invalid shape", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            0x100,
            {});
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::PositionUpdate),
            0x100,
            {});

    BAHAMUT_REQUIRE((wrongOpcode.has_value() && shortPayload.has_value()), "invalid UpdatePlayerPositionPacket fixtures should build");

    bahamut::protocol::map::UpdatePlayerPositionPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseUpdatePlayerPositionPacket(*wrongOpcode);
    bahamut::protocol::map::UpdatePlayerPositionPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseUpdatePlayerPositionPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "UpdatePlayerPositionPacket should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "UpdatePlayerPositionPacket should preserve wrong opcode error");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "UpdatePlayerPositionPacket should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "UpdatePlayerPositionPacket should preserve short payload error");
}

TEST_CASE("Update player position packet rejects a non-finite sample", "[common][actor-packet]")
{
    const std::array<float, 3> nonFinite = { std::numeric_limits<float>::quiet_NaN(),
                                             std::numeric_limits<float>::infinity(),
                                             -std::numeric_limits<float>::infinity() };
    for (const float value : nonFinite)
    {
        for (std::size_t field = 0; field < 4; ++field)
        {
            std::array<float, 4> sample = { 1.0F, 2.0F, 3.0F, 4.0F };
            sample[field]               = value;
            std::optional<bahamut::protocol::SubPacket> packet =
                BuildUpdatePlayerPositionPacket(0x100, 0x01, sample[0], sample[1], sample[2], sample[3], 1);
            BAHAMUT_REQUIRE(packet.has_value(), "non-finite UpdatePlayerPositionPacket fixture should build");

            bahamut::protocol::map::UpdatePlayerPositionPacketParseResult parsed =
                bahamut::protocol::map::ParseUpdatePlayerPositionPacket(*packet);
            BAHAMUT_REQUIRE((!parsed.Succeeded() && !parsed.packet.has_value()), "UpdatePlayerPositionPacket should reject a non-finite coordinate or rotation");
            BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "UpdatePlayerPositionPacket should report a non-finite sample as invalid payload");
        }
    }
}

TEST_CASE("Set target packet parses its fields", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildSetTargetPacket(0x100, 0x200, 0x300);
    BAHAMUT_REQUIRE(packet.has_value(), "SetTargetPacket should build");

    bahamut::protocol::map::SetTargetPacketParseResult parsed =
        bahamut::protocol::map::ParseSetTargetPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "SetTargetPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->actorId == 0x200, "SetTargetPacket should preserve actor id");
    BAHAMUT_REQUIRE(parsed.packet->attackTarget == 0x300, "SetTargetPacket should preserve attack target");
    BAHAMUT_REQUIRE(parsed.packet->IsAutoAttackEnabled(), "SetTargetPacket should enable auto attack for non-sentinel attack target");
}

TEST_CASE("Set target packet allows the no-attack sentinel and trailing bytes", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildSetTargetPacket(
            0x100,
            0x200,
            bahamut::protocol::map::kSetTargetNoAttackTarget,
            true);
    BAHAMUT_REQUIRE(packet.has_value(), "SetTargetPacket with tail should build");

    bahamut::protocol::map::SetTargetPacketParseResult parsed =
        bahamut::protocol::map::ParseSetTargetPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "SetTargetPacket should allow trailing bytes");
    BAHAMUT_REQUIRE(parsed.packet->actorId == 0x200, "SetTargetPacket should preserve prefix before trailing bytes");
    BAHAMUT_REQUIRE(!parsed.packet->IsAutoAttackEnabled(), "SetTargetPacket should disable auto attack for sentinel");
}

TEST_CASE("Set target packet rejects an invalid shape", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            0x100,
            {});
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::SetTarget),
            0x100,
            {});

    BAHAMUT_REQUIRE((wrongOpcode.has_value() && shortPayload.has_value()), "invalid SetTargetPacket fixtures should build");

    bahamut::protocol::map::SetTargetPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseSetTargetPacket(*wrongOpcode);
    bahamut::protocol::map::SetTargetPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseSetTargetPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "SetTargetPacket should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "SetTargetPacket should preserve wrong opcode error");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "SetTargetPacket should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "SetTargetPacket should preserve short payload error");
}

TEST_CASE("Lock target packet parses its fields", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildLockTargetPacket(0x100, 0x200, 0x300, true);
    BAHAMUT_REQUIRE(packet.has_value(), "LockTargetPacket should build");

    bahamut::protocol::map::LockTargetPacketParseResult parsed =
        bahamut::protocol::map::ParseLockTargetPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "LockTargetPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->actorId == 0x200, "LockTargetPacket should preserve actor id");
    BAHAMUT_REQUIRE(parsed.packet->otherVal == 0x300, "LockTargetPacket should preserve other value");
}

TEST_CASE("Lock target packet rejects an invalid shape", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            0x100,
            {});
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget),
            0x100,
            {});

    BAHAMUT_REQUIRE((wrongOpcode.has_value() && shortPayload.has_value()), "invalid LockTargetPacket fixtures should build");

    bahamut::protocol::map::LockTargetPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseLockTargetPacket(*wrongOpcode);
    bahamut::protocol::map::LockTargetPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseLockTargetPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "LockTargetPacket should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "LockTargetPacket should preserve wrong opcode error");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "LockTargetPacket should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "LockTargetPacket should preserve short payload error");
}

TEST_CASE("Countdown request packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildCountdownRequestPacket(0x100, 10, 0x1122334455667788);
    BAHAMUT_REQUIRE(packet.has_value(), "CountdownRequestPacket should build");

    bahamut::protocol::map::CountdownRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseCountdownRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "CountdownRequestPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->countdownLength == 10, "CountdownRequestPacket should preserve countdown length");
    BAHAMUT_REQUIRE(parsed.packet->syncTime == 0x1122334455667788, "CountdownRequestPacket should preserve sync time at offset eight");
    BAHAMUT_REQUIRE(parsed.packet->text.empty(), "CountdownRequestPacket should parse an empty text span as empty");
}

TEST_CASE("Countdown request packet parses the text span", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildCountdownRequestPacket(0x100, 5, 7, "hello world");
    BAHAMUT_REQUIRE(packet.has_value(), "CountdownRequestPacket with text should build");

    bahamut::protocol::map::CountdownRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseCountdownRequestPacket(*packet);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "CountdownRequestPacket with text should parse");
    BAHAMUT_REQUIRE(parsed.packet->text == "hello world", "CountdownRequestPacket should parse text at 0x10");
}

TEST_CASE("Countdown request packet rejects an invalid shape", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            0x100,
            {});
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::CountdownRequest),
            0x100,
            {});

    BAHAMUT_REQUIRE((wrongOpcode.has_value() && shortPayload.has_value()), "invalid CountdownRequestPacket fixtures should build");

    bahamut::protocol::map::CountdownRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseCountdownRequestPacket(*wrongOpcode);
    bahamut::protocol::map::CountdownRequestPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseCountdownRequestPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "CountdownRequestPacket should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "CountdownRequestPacket should preserve wrong opcode error");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "CountdownRequestPacket should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "CountdownRequestPacket should preserve short payload error");
}

TEST_CASE("Set actor speed packet round-trips with default speeds", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorSpeedPacket(0x100);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorSpeedPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorSpeedPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<float>          stopSpeed   = reader.ReadFloat32();
    std::optional<std::uint32_t>  stopIndex   = reader.ReadUInt32();
    std::optional<float>          walkSpeed   = reader.ReadFloat32();
    std::optional<std::uint32_t>  walkIndex   = reader.ReadUInt32();
    std::optional<float>          runSpeed    = reader.ReadFloat32();
    std::optional<std::uint32_t>  runIndex    = reader.ReadUInt32();
    std::optional<float>          activeSpeed = reader.ReadFloat32();
    std::optional<std::uint32_t>  activeIndex = reader.ReadUInt32();
    std::optional<std::uint32_t>  footer      = ReadUInt32At(*roundTrip, 0x80);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0xA8, "SetActorSpeedPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorSpeedPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorSpeed), "SetActorSpeedPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x88, "SetActorSpeedPacket should use payload size");
    BAHAMUT_REQUIRE((stopSpeed.has_value() && *stopSpeed == 0.0F), "SetActorSpeedPacket should preserve literal stop speed");
    BAHAMUT_REQUIRE((stopIndex.has_value() && *stopIndex == 0), "SetActorSpeedPacket should preserve stop index");
    BAHAMUT_REQUIRE((walkSpeed.has_value() && *walkSpeed == 2.0F), "SetActorSpeedPacket should preserve literal walk speed");
    BAHAMUT_REQUIRE((walkIndex.has_value() && *walkIndex == 1), "SetActorSpeedPacket should preserve walk index");
    BAHAMUT_REQUIRE((runSpeed.has_value() && *runSpeed == 5.0F), "SetActorSpeedPacket should preserve literal run speed");
    BAHAMUT_REQUIRE((runIndex.has_value() && *runIndex == 2), "SetActorSpeedPacket should preserve run index");
    BAHAMUT_REQUIRE((activeSpeed.has_value() && *activeSpeed == 5.0F), "SetActorSpeedPacket should preserve literal active speed");
    BAHAMUT_REQUIRE((activeIndex.has_value() && *activeIndex == 3), "SetActorSpeedPacket should preserve active index");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x20, 0x80), "SetActorSpeedPacket should zero speed table padding");
    BAHAMUT_REQUIRE((footer.has_value() && *footer == 4), "SetActorSpeedPacket should preserve footer value");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x84, roundTrip->payload.size()), "SetActorSpeedPacket should zero footer padding");
}

TEST_CASE("Set actor speed packet round-trips with custom speeds", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorSpeedPacket(0x100, 0.0F, 1.5F, 4.5F, 6.0F, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "custom SetActorSpeedPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "custom SetActorSpeedPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    (void)reader.ReadFloat32();
    (void)reader.ReadUInt32();
    std::optional<float> walkSpeed = reader.ReadFloat32();
    (void)reader.ReadUInt32();
    std::optional<float> runSpeed = reader.ReadFloat32();
    (void)reader.ReadUInt32();
    std::optional<float> activeSpeed = reader.ReadFloat32();

    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "custom SetActorSpeedPacket should preserve timestamp");
    BAHAMUT_REQUIRE((walkSpeed.has_value() && *walkSpeed == 1.5F), "custom SetActorSpeedPacket should preserve walk speed");
    BAHAMUT_REQUIRE((runSpeed.has_value() && *runSpeed == 4.5F), "custom SetActorSpeedPacket should preserve run speed");
    BAHAMUT_REQUIRE((activeSpeed.has_value() && *activeSpeed == 6.0F), "custom SetActorSpeedPacket should preserve active speed");
}

// The infernal nail's KO speeds, retail ifrit_fight row 7757: stop 0, walk 3, run 8, footer 3.
TEST_CASE("Set actor speed bands match the retail monster body", "[common][actor-packet]")
{
    const std::array<float, 3>                  bands  = { 0.0F, 3.0F, 8.0F };
    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::map::BuildSetActorSpeedBandsPacket(0x4780006BU, bands);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorSpeed bands should build");
    std::vector<std::uint8_t>          retail(0x88, 0);
    const std::array<std::uint8_t, 24> head = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x40, 0x40, 1, 0, 0, 0, 0, 0, 0, 0x41, 2, 0, 0, 0 };
    std::copy(head.begin(), head.end(), retail.begin());
    retail[0x80] = 3;
    BAHAMUT_REQUIRE(packet->payload == retail, "three bands should match the retail monster body");
}

// Every 1.23b capture sends 0x00CB with an all-zero body.
TEST_CASE("Remove actor retail body is eight zero bytes", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::map::BuildRemoveActorRetailPacket(0x4780006BU);
    BAHAMUT_REQUIRE(packet.has_value(), "retail RemoveActor should build");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x4780006BU, "retail RemoveActor should keep the source actor");
    BAHAMUT_REQUIRE(packet->payload == std::vector<std::uint8_t>(8, 0), "retail RemoveActor body should be eight zero bytes");
}

TEST_CASE("Set actor position packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorPositionPacket(
            0x100,
            0xFFFFFFFF,
            1.0F,
            2.0F,
            3.0F,
            4.0F,
            bahamut::protocol::map::kSetActorPositionSpawnTypeWarp2,
            true,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorPositionPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorPositionPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  unknown        = reader.ReadUInt32();
    std::optional<std::uint32_t>  actorId        = reader.ReadUInt32();
    std::optional<float>          x              = reader.ReadFloat32();
    std::optional<float>          y              = reader.ReadFloat32();
    std::optional<float>          z              = reader.ReadFloat32();
    std::optional<float>          rotation       = reader.ReadFloat32();
    std::optional<std::uint16_t>  spawnType      = ReadUInt16At(*roundTrip, 0x24);
    std::optional<std::uint16_t>  isZoningPlayer = ReadUInt16At(*roundTrip, 0x26);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "SetActorPositionPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorPositionPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorPosition), "SetActorPositionPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorPositionPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x28, "SetActorPositionPacket should use payload size");
    BAHAMUT_REQUIRE((unknown.has_value() && *unknown == 0), "SetActorPositionPacket should preserve leading zero");
    BAHAMUT_REQUIRE((actorId.has_value() && *actorId == 0xFFFFFFFF), "SetActorPositionPacket should preserve actor id field");
    BAHAMUT_REQUIRE((x.has_value() && *x == 1.0F), "SetActorPositionPacket should preserve x");
    BAHAMUT_REQUIRE((y.has_value() && *y == 2.0F), "SetActorPositionPacket should preserve y");
    BAHAMUT_REQUIRE((z.has_value() && *z == 3.0F), "SetActorPositionPacket should preserve z");
    BAHAMUT_REQUIRE((rotation.has_value() && *rotation == 4.0F), "SetActorPositionPacket should preserve rotation");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x18, 0x24), "SetActorPositionPacket should zero padding before flags");
    BAHAMUT_REQUIRE((spawnType.has_value() && *spawnType == bahamut::protocol::map::kSetActorPositionSpawnTypeWarp2), "SetActorPositionPacket should preserve spawn type");
    BAHAMUT_REQUIRE((isZoningPlayer.has_value() && *isZoningPlayer == 1), "SetActorPositionPacket should preserve zoning-player flag");
}

TEST_CASE("Move actor to position writes the hover height in the second vector", "[common][actor-packet]")
{
    const auto packet = bahamut::protocol::map::BuildMoveActorToPositionPacket(0x100, 1.0F, 2.0F, 3.0F, 4.0F, 2, 0, 1.5F);
    REQUIRE(packet.has_value());
    bahamut::protocol::ByteReader reader(packet->payload);
    (void)reader.ReadBytes(0x20);
    CHECK(reader.ReadFloat32() == 0.0F);
    CHECK(reader.ReadFloat32() == 1.5F);
    CHECK(reader.ReadFloat32() == 0.0F);
}

TEST_CASE("Move actor to position packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildMoveActorToPositionPacket(
            0x100,
            1.0F,
            2.0F,
            3.0F,
            4.0F,
            2,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "MoveActorToPositionPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "MoveActorToPositionPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    (void)reader.ReadBytes(0x08);
    std::optional<float>         x         = reader.ReadFloat32();
    std::optional<float>         y         = reader.ReadFloat32();
    std::optional<float>         z         = reader.ReadFloat32();
    std::optional<float>         rotation  = reader.ReadFloat32();
    std::optional<std::uint16_t> moveState = reader.ReadUInt16();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x50, "MoveActorToPositionPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "MoveActorToPositionPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::MoveActorToPosition), "MoveActorToPositionPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "MoveActorToPositionPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x30, "MoveActorToPositionPacket should use payload size");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x00, 0x08), "MoveActorToPositionPacket should zero leading payload");
    BAHAMUT_REQUIRE((x.has_value() && *x == 1.0F), "MoveActorToPositionPacket should preserve x");
    BAHAMUT_REQUIRE((y.has_value() && *y == 2.0F), "MoveActorToPositionPacket should preserve y");
    BAHAMUT_REQUIRE((z.has_value() && *z == 3.0F), "MoveActorToPositionPacket should preserve z");
    BAHAMUT_REQUIRE((rotation.has_value() && *rotation == 4.0F), "MoveActorToPositionPacket should preserve rotation");
    BAHAMUT_REQUIRE((moveState.has_value() && *moveState == 2), "MoveActorToPositionPacket should preserve move state");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x1A, roundTrip->payload.size()), "MoveActorToPositionPacket should zero payload tail");
}

TEST_CASE("Set display name packet round-trips with a display name", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetDisplayNamePacket(0x100, 0x1234, "Ignored", 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetDisplayNamePacket with display name should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetDisplayNamePacket with display name should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  displayNameId = reader.ReadUInt32();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "SetDisplayNamePacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetDisplayNamePacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetDisplayName), "SetDisplayNamePacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetDisplayNamePacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x28, "SetDisplayNamePacket should use payload size");
    BAHAMUT_REQUIRE((displayNameId.has_value() && *displayNameId == 0x1234), "SetDisplayNamePacket should preserve display name id");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 4, roundTrip->payload.size()), "SetDisplayNamePacket should ignore custom names for display ids");
}

TEST_CASE("Set display name packet round-trips with a custom name", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetDisplayNamePacket(
            0x100,
            bahamut::protocol::map::kSetDisplayNameInvalidDisplayNameId,
            "Aldric");
    BAHAMUT_REQUIRE(packet.has_value(), "SetDisplayNamePacket with custom name should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetDisplayNamePacket with custom name should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  displayNameId = reader.ReadUInt32();

    BAHAMUT_REQUIRE((displayNameId.has_value() && *displayNameId == bahamut::protocol::map::kSetDisplayNameInvalidDisplayNameId), "SetDisplayNamePacket custom name should preserve display id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 4, "Aldric"), "SetDisplayNamePacket custom name should write ASCII bytes");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 10, roundTrip->payload.size()), "SetDisplayNamePacket custom name should zero unused payload");
}

TEST_CASE("Set display name packet truncates a long custom name to 25 bytes", "[common][actor-packet]")
{
    constexpr std::string_view                  kLongName      = "12345678901234567890123456789012";
    constexpr std::string_view                  kTruncatedName = "1234567890123456789012345";
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetDisplayNamePacket(
            0x100,
            bahamut::protocol::map::kSetDisplayNameCustomNameId,
            kLongName);
    BAHAMUT_REQUIRE(packet.has_value(), "long SetDisplayNamePacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "long SetDisplayNamePacket should round trip");

    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 4, kTruncatedName), "long SetDisplayNamePacket should preserve 25-byte truncation");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 29, roundTrip->payload.size()), "long SetDisplayNamePacket should zero payload after truncated name");
}

TEST_CASE("Set actor appearance packet round-trips", "[common][actor-packet]")
{
    std::vector<std::uint32_t> appearanceIds(bahamut::protocol::map::kSetActorAppearanceIdCount, 0);
    appearanceIds[0]  = 0x10;
    appearanceIds[13] = 0x20;
    appearanceIds[27] = 0x30;
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorAppearancePacket(0x100, 0x2000, appearanceIds, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorAppearancePacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorAppearancePacket should round trip");

    std::optional<std::uint32_t> modelId    = ReadUInt32At(*roundTrip, 0);
    std::optional<std::uint32_t> firstIndex = ReadUInt32At(*roundTrip, 4);
    std::optional<std::uint32_t> firstValue = ReadUInt32At(*roundTrip, 8);
    std::optional<std::uint32_t> bodyIndex  = ReadUInt32At(*roundTrip, 4 + (13 * 8));
    std::optional<std::uint32_t> bodyValue  = ReadUInt32At(*roundTrip, 8 + (13 * 8));
    std::optional<std::uint32_t> lastIndex  = ReadUInt32At(*roundTrip, 4 + (27 * 8));
    std::optional<std::uint32_t> lastValue  = ReadUInt32At(*roundTrip, 8 + (27 * 8));
    std::optional<std::uint32_t> count      = ReadUInt32At(*roundTrip, 0x100);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x128, "SetActorAppearancePacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorAppearancePacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorAppearance), "SetActorAppearancePacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorAppearancePacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x108, "SetActorAppearancePacket should use payload size");
    BAHAMUT_REQUIRE((modelId.has_value() && *modelId == 0x2000), "SetActorAppearancePacket should write model id first");
    BAHAMUT_REQUIRE((firstIndex.has_value() && *firstIndex == 0 && firstValue.has_value() && *firstValue == 0x10), "SetActorAppearancePacket should write first index-value pair");
    BAHAMUT_REQUIRE((bodyIndex.has_value() && *bodyIndex == 13 && bodyValue.has_value() && *bodyValue == 0x20), "SetActorAppearancePacket should write body index-value pair");
    BAHAMUT_REQUIRE((lastIndex.has_value() && *lastIndex == 27 && lastValue.has_value() && *lastValue == 0x30), "SetActorAppearancePacket should write final index-value pair");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0xE4, 0x100), "SetActorAppearancePacket should zero gap before count");
    BAHAMUT_REQUIRE((count.has_value() && *count == bahamut::protocol::map::kSetActorAppearanceIdCount), "SetActorAppearancePacket should write appearance id count at offset");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x104, roundTrip->payload.size()), "SetActorAppearancePacket should zero tail after count");
}

TEST_CASE("Set actor appearance packet rejects a wrong count", "[common][actor-packet]")
{
    const std::uint32_t                         appearanceIds[] = { 1, 2, 3 };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorAppearancePacket(0x100, 0x2000, appearanceIds);

    BAHAMUT_REQUIRE(!packet.has_value(), "SetActorAppearancePacket should reject non-counts");
}

TEST_CASE("Unknown 0xF packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUnknown0xFPacket(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "Unknown0xFPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "Unknown0xFPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x38, "Unknown0xFPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "Unknown0xFPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Unknown0xF), "Unknown0xFPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "Unknown0xFPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x18, "Unknown0xFPacket should use payload size");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0, roundTrip->payload.size()), "Unknown0xFPacket should preserve empty zero payload");
}

TEST_CASE("Unknown 0x132 packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUnknown0x132Packet(
            0x100,
            0x0100,
            "commandRequest",
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "Unknown0x132Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "Unknown0x132Packet should round trip");

    std::optional<std::uint16_t> number = ReadUInt16At(*roundTrip, 0);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "Unknown0x132Packet should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "Unknown0x132Packet should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Unknown0x132), "Unknown0x132Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "Unknown0x132Packet should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x28, "Unknown0x132Packet should use payload size");
    BAHAMUT_REQUIRE((number.has_value() && *number == 0x0100), "Unknown0x132Packet should write the number field");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 2, "commandRequest"), "Unknown0x132Packet should write function string after number");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 16, roundTrip->payload.size()), "Unknown0x132Packet should zero payload tail");
}

TEST_CASE("Unknown 0x132 packet truncates its function name to 32 bytes", "[common][actor-packet]")
{
    constexpr std::string_view                  kLongFunction      = "123456789012345678901234567890123456";
    constexpr std::string_view                  kTruncatedFunction = "12345678901234567890123456789012";
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUnknown0x132Packet(0x100, 0x000B, kLongFunction);
    BAHAMUT_REQUIRE(packet.has_value(), "long Unknown0x132Packet should build");

    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 2, kTruncatedFunction), "Unknown0x132Packet should truncate function to 32 bytes");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*packet, 34, packet->payload.size()), "Unknown0x132Packet should zero payload after truncated function");
}

std::vector<bahamut::protocol::map::CommandResult> MakeCommandResults(std::size_t count)
{
    std::vector<bahamut::protocol::map::CommandResult> actions;
    actions.reserve(count);

    for (std::size_t index = 0; index < count; ++index)
    {
        actions.push_back(
            bahamut::protocol::map::CommandResult{
                static_cast<std::uint32_t>(0x2000 + index),
                static_cast<std::uint16_t>(100 + index),
                static_cast<std::uint16_t>(300 + index),
                static_cast<std::uint32_t>(0x5000 + index),
                static_cast<std::uint8_t>(0x10 + index),
                static_cast<std::uint8_t>(0x20 + index) });
    }

    return actions;
}

TEST_CASE("Command result X00 packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildCommandResultX00Packet(
            0x100,
            0x11223344,
            0x5566,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "CommandResultX00Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "CommandResultX00Packet should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "CommandResultX00Packet should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "CommandResultX00Packet should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::CommandResultX00), "CommandResultX00Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "CommandResultX00Packet should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kCommandResultX00PayloadSize, "CommandResultX00Packet should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kCommandResultSourceActorOffset) == 0x100, "CommandResultX00Packet should write source actor in payload");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x11223344, "CommandResultX00Packet should write animation id");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kCommandResultCountOffset) == 0, "CommandResultX00Packet should write zero action count");
    BAHAMUT_REQUIRE(ReadUInt16At(*roundTrip, bahamut::protocol::map::kCommandResultCommandIdOffset) == 0x5566, "CommandResultX00Packet should write command id");
    BAHAMUT_REQUIRE(ReadUInt16At(*roundTrip, bahamut::protocol::map::kCommandResultFooterOffset) == 0x0810, "CommandResultX00Packet should write footer");
}

TEST_CASE("A gathering impact carries the retail target and presentation header", "[common][actor-packet][gathering-strike]")
{
    using namespace bahamut::protocol::map;
    const auto packet = BuildGatheringStrikePacket(0x100, 0x300, GatheringStrikeMotion::Mainhand2, 0x680000CBU);
    REQUIRE(packet.has_value());
    const auto roundTrip = RoundTrip(*packet);
    REQUIRE(roundTrip.has_value());
    REQUIRE(IsGatheringStrikePacket(*roundTrip));

    // All fourteen little-endian words of the captured Logging X01 payload,
    // with fixture source and node substituted for the retail session actors.
    const std::array<std::uint32_t, 14> expected = {
        0x100U, 0x14002000U, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0x7F7FFFFFU, 0x7F7FFFFFU, 0x7F7FFFFFU, 0x7F7FFFFFU,
        1U, 0x08000000U, 0x300U, 0U, 0x680000CBU, 0x100U
    };
    REQUIRE(roundTrip->payload.size() == expected.size() * sizeof(std::uint32_t));
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        CHECK(ReadUInt32At(*roundTrip, i * sizeof(std::uint32_t)) == expected[i]);
    }
    CHECK_FALSE(BuildGatheringStrikePacket(0, 0x300, GatheringStrikeMotion::Mainhand2, 0).has_value());
    CHECK_FALSE(BuildGatheringStrikePacket(0x100, 0, GatheringStrikeMotion::Mainhand2, 0).has_value());
    const auto ordinary = BuildCommandResultX01Packet(0x100, 0x14002000U, 0, CommandResult{ .targetId = 0x300 });
    REQUIRE(ordinary.has_value());
    CHECK_FALSE(IsGatheringStrikePacket(*ordinary));
}

TEST_CASE("Command result X01 packet round-trips", "[common][actor-packet]")
{
    bahamut::protocol::map::CommandResult action;
    action.targetId          = 0x200;
    action.amount            = 77;
    action.worldMasterTextId = 32537;
    action.effectId          = 0x400;
    action.param             = 3;
    action.hitNum            = 2;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildCommandResultX01Packet(
            0x100,
            0x11223344,
            22104,
            action,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "CommandResultX01Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "CommandResultX01Packet should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x58, "CommandResultX01Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::CommandResultX01), "CommandResultX01Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kCommandResultX01PayloadSize, "CommandResultX01Packet should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kCommandResultCountOffset) == 1, "CommandResultX01Packet should write one action count");
    BAHAMUT_REQUIRE(ReadUInt16At(*roundTrip, bahamut::protocol::map::kCommandResultFooterOffset) == bahamut::protocol::map::kCommandResultX10Footer, "CommandResultX01Packet should write footer");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == action.targetId, "CommandResultX01Packet should write target id");
    BAHAMUT_REQUIRE(ReadUInt16At(*roundTrip, bahamut::protocol::map::kCommandResultX01AmountOffset) == action.amount, "CommandResultX01Packet should write amount");
    BAHAMUT_REQUIRE(ReadUInt16At(*roundTrip, bahamut::protocol::map::kCommandResultX01TextIdOffset) == action.worldMasterTextId, "CommandResultX01Packet should write world master text id");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kCommandResultX01EffectIdOffset) == action.effectId, "CommandResultX01Packet should write effect id");
    BAHAMUT_REQUIRE(ReadUInt8At(*roundTrip, bahamut::protocol::map::kCommandResultX01ParamOffset) == action.param, "CommandResultX01Packet should write param");
    BAHAMUT_REQUIRE(ReadUInt8At(*roundTrip, bahamut::protocol::map::kCommandResultX01HitNumOffset) == action.hitNum, "CommandResultX01Packet should write hit number");
}

TEST_CASE("Command result chunk packets round-trip", "[common][actor-packet]")
{
    std::vector<bahamut::protocol::map::CommandResult> actions = MakeCommandResults(22);
    std::optional<bahamut::protocol::SubPacket>        x10 =
        bahamut::protocol::map::BuildCommandResultX10Packet(
            0x100,
            0x11223344,
            22104,
            actions,
            1,
            1234);
    std::optional<bahamut::protocol::SubPacket> x18 =
        bahamut::protocol::map::BuildCommandResultX18Packet(
            0x100,
            0x11223344,
            22104,
            actions,
            2,
            1234);
    BAHAMUT_REQUIRE(x10.has_value(), "CommandResultX10Packet should build");
    BAHAMUT_REQUIRE(x18.has_value(), "CommandResultX18Packet should build");

    std::optional<bahamut::protocol::SubPacket> x10RoundTrip = RoundTrip(*x10);
    std::optional<bahamut::protocol::SubPacket> x18RoundTrip = RoundTrip(*x18);
    BAHAMUT_REQUIRE(x10RoundTrip.has_value(), "CommandResultX10Packet should round trip");
    BAHAMUT_REQUIRE(x18RoundTrip.has_value(), "CommandResultX18Packet should round trip");

    BAHAMUT_REQUIRE(x10RoundTrip->header.subpacketSize == 0xD8, "CommandResultX10Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x10RoundTrip, bahamut::protocol::MapServerOpcode::CommandResultX10), "CommandResultX10Packet should use opcode");
    BAHAMUT_REQUIRE(x10RoundTrip->payload.size() == bahamut::protocol::map::kCommandResultX10PayloadSize, "CommandResultX10Packet should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*x10RoundTrip, bahamut::protocol::map::kCommandResultCountOffset) == bahamut::protocol::map::kCommandResultX10Capacity, "CommandResultX10Packet should clamp at ten actions");
    BAHAMUT_REQUIRE(ReadUInt32At(*x10RoundTrip, bahamut::protocol::map::kCommandResultX10TargetIdsOffset) == actions[1].targetId, "CommandResultX10Packet should start from offset");
    BAHAMUT_REQUIRE(ReadUInt16At(*x10RoundTrip, bahamut::protocol::map::kCommandResultX10AmountsOffset + (9 * sizeof(std::uint16_t))) == actions[10].amount, "CommandResultX10Packet should write final amount in chunk");
    BAHAMUT_REQUIRE(ReadUInt16At(*x10RoundTrip, bahamut::protocol::map::kCommandResultX10TextIdsOffset + (9 * sizeof(std::uint16_t))) == actions[10].worldMasterTextId, "CommandResultX10Packet should write final text id in chunk");
    BAHAMUT_REQUIRE(ReadUInt32At(*x10RoundTrip, bahamut::protocol::map::kCommandResultX10EffectIdsOffset + (9 * sizeof(std::uint32_t))) == actions[10].effectId, "CommandResultX10Packet should write final effect id in chunk");
    BAHAMUT_REQUIRE(ReadUInt8At(*x10RoundTrip, bahamut::protocol::map::kCommandResultX10ParamsOffset + 9) == actions[10].param, "CommandResultX10Packet should write final param in chunk");
    BAHAMUT_REQUIRE(ReadUInt8At(*x10RoundTrip, bahamut::protocol::map::kCommandResultX10HitNumsOffset + 9) == actions[10].hitNum, "CommandResultX10Packet should write final hit number in chunk");
    BAHAMUT_REQUIRE(x18RoundTrip->header.subpacketSize == 0x148, "CommandResultX18Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x18RoundTrip, bahamut::protocol::MapServerOpcode::CommandResultX18), "CommandResultX18Packet should use opcode");
    BAHAMUT_REQUIRE(x18RoundTrip->payload.size() == bahamut::protocol::map::kCommandResultX18PayloadSize, "CommandResultX18Packet should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*x18RoundTrip, bahamut::protocol::map::kCommandResultCountOffset) == bahamut::protocol::map::kCommandResultX18Capacity, "CommandResultX18Packet should clamp at eighteen actions");
    BAHAMUT_REQUIRE(ReadUInt16At(*x18RoundTrip, bahamut::protocol::map::kCommandResultFooterOffset) == bahamut::protocol::map::kCommandResultX18Footer, "CommandResultX18Packet should write footer");
    BAHAMUT_REQUIRE(ReadUInt32At(*x18RoundTrip, bahamut::protocol::map::kCommandResultX18TargetIdsOffset) == actions[2].targetId, "CommandResultX18Packet should start from offset");
    BAHAMUT_REQUIRE(ReadUInt32At(*x18RoundTrip, bahamut::protocol::map::kCommandResultX18EffectIdsOffset + (17 * sizeof(std::uint32_t))) == actions[19].effectId, "CommandResultX18Packet should write final effect id in chunk");
    BAHAMUT_REQUIRE(ReadUInt8At(*x18RoundTrip, bahamut::protocol::map::kCommandResultX18HitNumsOffset + 17) == actions[19].hitNum, "CommandResultX18Packet should write final hit number in chunk");
}

TEST_CASE("Set actor sub-stat packet round-trips", "[common][actor-packet]")
{
    bahamut::protocol::map::ActorSubStat subStat;
    subStat.breakage   = 1;
    subStat.chantId    = 2;
    subStat.guard      = 0xAF;
    subStat.waste      = 3;
    subStat.mode       = 4;
    subStat.motionPack = 0x1234;
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorSubStatPacket(0x100, subStat, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorSubStatPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorSubStatPacket should round trip");

    std::optional<std::uint16_t> motionPack = ReadUInt16At(*roundTrip, 6);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorSubStatPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorSubStatPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorSubStat), "SetActorSubStatPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorSubStatPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorSubStatPacket should use payload size");
    BAHAMUT_REQUIRE((roundTrip->payload[0] == 1 && roundTrip->payload[1] == 2 && roundTrip->payload[2] == 0xAF && roundTrip->payload[3] == 3 && roundTrip->payload[4] == 4 && roundTrip->payload[5] == 0), "SetActorSubStatPacket should write substat fields");
    BAHAMUT_REQUIRE((motionPack.has_value() && *motionPack == 0x1234), "SetActorSubStatPacket should write motion pack");
}

TEST_CASE("Set actor sub-stat breakage is the first payload byte", "[common][actor-packet]")
{
    // Part 1 is bit 7, so the head (part 5) is bit 3 and the legs (part 4) bit 4.
    bahamut::protocol::map::ActorSubStat subStat;
    subStat.breakage = (1U << 3U) | (1U << 4U);
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorSubStatPacket(0x100, subStat, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "breakage sub-stat should build");
    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE((roundTrip.has_value() && roundTrip->payload.size() == 0x08), "breakage sub-stat should round trip");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 0x18, "breakage is the first payload byte");
    BAHAMUT_REQUIRE((roundTrip->payload[1] == 0 && roundTrip->payload[2] == 0 && roundTrip->payload[3] == 0 && roundTrip->payload[4] == 0), "breakage leaves the chant, guard, waste and mode bytes alone");
}

TEST_CASE("Set actor status all packet round-trips", "[common][actor-packet]")
{
    const std::uint16_t                         statusIds[] = { 55, 56, 57 };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorStatusAllPacket(0x100, statusIds, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorStatusAllPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorStatusAllPacket should round trip");

    std::optional<std::uint16_t> firstStatus  = ReadUInt16At(*roundTrip, 0);
    std::optional<std::uint16_t> secondStatus = ReadUInt16At(*roundTrip, 2);
    std::optional<std::uint16_t> thirdStatus  = ReadUInt16At(*roundTrip, 4);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "SetActorStatusAllPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorStatusAllPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorStatusAll), "SetActorStatusAllPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorStatusAllPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x28, "SetActorStatusAllPacket should use payload size");
    BAHAMUT_REQUIRE((firstStatus.has_value() && *firstStatus == 55), "SetActorStatusAllPacket should write first status id");
    BAHAMUT_REQUIRE((secondStatus.has_value() && *secondStatus == 56), "SetActorStatusAllPacket should write second status id");
    BAHAMUT_REQUIRE((thirdStatus.has_value() && *thirdStatus == 57), "SetActorStatusAllPacket should write third status id");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 6, roundTrip->payload.size()), "SetActorStatusAllPacket should zero unused status slots");
}

TEST_CASE("Set actor status packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorStatusPacket(0x100, 3, 23129, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorStatusPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorStatusPacket should round trip");

    std::optional<std::uint16_t> index      = ReadUInt16At(*roundTrip, 0);
    std::optional<std::uint16_t> statusCode = ReadUInt16At(*roundTrip, 2);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorStatusPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorStatusPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorStatus), "SetActorStatusPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorStatusPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorStatusPacket should use payload size");
    BAHAMUT_REQUIRE((index.has_value() && *index == 3), "SetActorStatusPacket should write status slot index");
    BAHAMUT_REQUIRE((statusCode.has_value() && *statusCode == 23129), "SetActorStatusPacket should write client status id");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 4, roundTrip->payload.size()), "SetActorStatusPacket should zero unused payload bytes");
}

TEST_CASE("Set actor status all packet keeps the first 20 status ids when truncating", "[common][actor-packet]")
{
    std::array<std::uint16_t, bahamut::protocol::map::kSetActorStatusAllCount + 2> statusIds{};
    for (std::size_t index = 0; index < statusIds.size(); ++index)
    {
        statusIds[index] = static_cast<std::uint16_t>(100 + index);
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorStatusAllPacket(0x100, statusIds);
    BAHAMUT_REQUIRE(packet.has_value(), "long SetActorStatusAllPacket should build");

    std::optional<std::uint16_t> finalStatus =
        ReadUInt16At(*packet, (bahamut::protocol::map::kSetActorStatusAllCount - 1) * 2);
    std::optional<std::uint16_t> extraStatus =
        ReadUInt16At(*packet, bahamut::protocol::map::kSetActorStatusAllCount * 2);

    BAHAMUT_REQUIRE(packet->payload.size() == 0x28, "SetActorStatusAllPacket should keep payload size when truncating");
    BAHAMUT_REQUIRE((finalStatus.has_value() && *finalStatus == 119), "SetActorStatusAllPacket should keep the first 20 status ids");
    BAHAMUT_REQUIRE(!extraStatus.has_value(), "SetActorStatusAllPacket should truncate extra status ids");
}

TEST_CASE("Set talk event condition packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetTalkEventConditionPacket(
            0x100,
            "talkEvent",
            true,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetTalkEventCondition should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetTalkEventCondition should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "SetTalkEventCondition should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetTalkEventCondition should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetTalkEventCondition), "SetTalkEventCondition should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetTalkEventCondition should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x28, "SetTalkEventCondition should use payload size");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 4, "SetTalkEventCondition should write the priority byte");
    BAHAMUT_REQUIRE(roundTrip->payload[1] == 1, "SetTalkEventCondition should write the nonBlocking leaf selector");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 2, "talkEvent"), "SetTalkEventCondition should write condition name");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 11, roundTrip->payload.size()), "SetTalkEventCondition should zero payload tail");
}

TEST_CASE("Set notice event condition packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetNoticeEventConditionPacket(
            0x200,
            "noticeEvent",
            0x0E,
            0x01,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetNoticeEventCondition should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetNoticeEventCondition should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "SetNoticeEventCondition should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x200, "SetNoticeEventCondition should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetNoticeEventCondition), "SetNoticeEventCondition should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 0x0E, "SetNoticeEventCondition should write first unknown");
    BAHAMUT_REQUIRE(roundTrip->payload[1] == 0x01, "SetNoticeEventCondition should write second unknown");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 2, "noticeEvent"), "SetNoticeEventCondition should write condition name");
}

TEST_CASE("Set emote event condition packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetEmoteEventConditionPacket(
            0x300,
            "emoteEvent",
            0x82,
            4,
            0,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetEmoteEventCondition should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetEmoteEventCondition should round trip");

    std::optional<std::uint16_t> emoteId = ReadUInt16At(*roundTrip, 2);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "SetEmoteEventCondition should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x300, "SetEmoteEventCondition should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetEmoteEventCondition), "SetEmoteEventCondition should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 4, "SetEmoteEventCondition should write unknown1");
    BAHAMUT_REQUIRE(roundTrip->payload[1] == 0, "SetEmoteEventCondition should write unknown2");
    BAHAMUT_REQUIRE((emoteId.has_value() && *emoteId == 0x82), "SetEmoteEventCondition should write emote id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 4, "emoteEvent"), "SetEmoteEventCondition should write condition name");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildSetEmoteEventConditionPacket(0x300, std::string(0x24, 'a'), 0x82, 4, 0, 1234).has_value(), "SetEmoteEventCondition should reject a name that leaves no NUL");
}

TEST_CASE("Set push event condition with circle packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetPushEventConditionWithCirclePacket(
            0x400,
            "pushCircle",
            2.5F,
            30.0F,
            true,
            true,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetPushEventConditionWithCircle should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetPushEventConditionWithCircle should round trip");

    std::optional<float>         radius  = ReadFloat32At(*roundTrip, 0);
    std::optional<std::uint32_t> unknown = ReadUInt32At(*roundTrip, 4);
    std::optional<float>         height  = ReadFloat32At(*roundTrip, 8);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x58, "SetPushEventConditionWithCircle should use packet size");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x38, "SetPushEventConditionWithCircle should use payload size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithCircle), "SetPushEventConditionWithCircle should use opcode");
    BAHAMUT_REQUIRE((radius.has_value() && *radius == 2.5F), "SetPushEventConditionWithCircle should write radius");
    BAHAMUT_REQUIRE((unknown.has_value() && *unknown == 0x44533088), "SetPushEventConditionWithCircle should write unknown");
    BAHAMUT_REQUIRE((height.has_value() && *height == 30.0F), "SetPushEventConditionWithCircle should write height");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x0C, 0x10), "SetPushEventConditionWithCircle should zero padding");
    BAHAMUT_REQUIRE(roundTrip->payload[0x10] == 0x11, "SetPushEventConditionWithCircle should write outwards flag");
    BAHAMUT_REQUIRE(roundTrip->payload[0x11] == 0, "SetPushEventConditionWithCircle should not give a non-blocking condition a block type");
    BAHAMUT_REQUIRE(roundTrip->payload[0x12] == 1, "SetPushEventConditionWithCircle should write silent flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x13, "pushCircle"), "SetPushEventConditionWithCircle should write condition name");
}

TEST_CASE("Set push event condition with fan packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetPushEventConditionWithFanPacket(
            0x500,
            "pushFan",
            3.5F,
            2.0F,
            false,
            false,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetPushEventConditionWithFan should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetPushEventConditionWithFan should round trip");

    std::optional<float>         radius        = ReadFloat32At(*roundTrip, 0);
    std::optional<std::uint32_t> headingOffset = ReadUInt32At(*roundTrip, 4);
    std::optional<std::uint32_t> halfAngle     = ReadUInt32At(*roundTrip, 8);
    std::optional<std::uint32_t> actorId       = ReadUInt32At(*roundTrip, 0x0C);
    std::optional<float>         height        = ReadFloat32At(*roundTrip, 0x10);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x60, "SetPushEventConditionWithFan should use packet size");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x40, "SetPushEventConditionWithFan should use payload size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithFan), "SetPushEventConditionWithFan should use opcode");
    BAHAMUT_REQUIRE((radius.has_value() && *radius == 3.5F), "SetPushEventConditionWithFan should write radius");
    BAHAMUT_REQUIRE((headingOffset.has_value() && *headingOffset == 0xBFC90FDB), "SetPushEventConditionWithFan should write a -pi/2 heading offset");
    BAHAMUT_REQUIRE((halfAngle.has_value() && *halfAngle == 0x3F860A92), "SetPushEventConditionWithFan should write a pi/3 half angle");
    BAHAMUT_REQUIRE((actorId.has_value() && *actorId == 0x500), "SetPushEventConditionWithFan should write source actor in payload");
    BAHAMUT_REQUIRE((height.has_value() && *height == 2.0F), "SetPushEventConditionWithFan should write height");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x14, 0x18), "SetPushEventConditionWithFan should zero padding");
    BAHAMUT_REQUIRE(roundTrip->payload[0x18] == 0x01, "SetPushEventConditionWithFan should write inwards flag");
    BAHAMUT_REQUIRE(roundTrip->payload[0x19] == 0, "SetPushEventConditionWithFan should write reserved flag");
    BAHAMUT_REQUIRE(roundTrip->payload[0x1A] == 0, "SetPushEventConditionWithFan should write silent flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x1B, "pushFan"), "SetPushEventConditionWithFan should write condition name");
}

TEST_CASE("Set push event condition with trigger box packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetPushEventConditionWithTriggerBoxPacket(
            0x600,
            "pushBox",
            0x700,
            0x800,
            true,
            true,
            "rx",
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetPushEventConditionWithTriggerBox should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetPushEventConditionWithTriggerBox should round trip");

    std::optional<std::uint32_t> bgObj      = ReadUInt32At(*roundTrip, 0);
    std::optional<std::uint32_t> layout     = ReadUInt32At(*roundTrip, 4);
    std::optional<std::uint32_t> actorValue = ReadUInt32At(*roundTrip, 8);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x60, "SetPushEventConditionWithTriggerBox should use packet size");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x40, "SetPushEventConditionWithTriggerBox should use payload size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithTriggerBox), "SetPushEventConditionWithTriggerBox should use opcode");
    BAHAMUT_REQUIRE((bgObj.has_value() && *bgObj == 0x700), "SetPushEventConditionWithTriggerBox should write bg object");
    BAHAMUT_REQUIRE((layout.has_value() && *layout == 0x800), "SetPushEventConditionWithTriggerBox should write layout");
    BAHAMUT_REQUIRE((actorValue.has_value() && *actorValue == 4), "SetPushEventConditionWithTriggerBox should write actor value");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x0C, 0x14), "SetPushEventConditionWithTriggerBox should zero unknown fields");
    BAHAMUT_REQUIRE(roundTrip->payload[0x14] == 0x11, "SetPushEventConditionWithTriggerBox should write outwards flag");
    BAHAMUT_REQUIRE(roundTrip->payload[0x15] == 3, "SetPushEventConditionWithTriggerBox should write trigger-box type");
    BAHAMUT_REQUIRE(roundTrip->payload[0x16] == 1, "SetPushEventConditionWithTriggerBox should write silent flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x17, "pushBox"), "SetPushEventConditionWithTriggerBox should write condition name");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x1E, 0x38), "SetPushEventConditionWithTriggerBox should zero condition padding");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x38, "rx"), "SetPushEventConditionWithTriggerBox should write react name");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x3A, roundTrip->payload.size()), "SetPushEventConditionWithTriggerBox should zero react padding");
}

TEST_CASE("Set event status packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetEventStatusPacket(
            0x700,
            true,
            bahamut::protocol::map::kSetEventStatusNotice,
            "noticeEvent",
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetEventStatus should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetEventStatus should round trip");

    std::optional<std::uint32_t> enabled = ReadUInt32At(*roundTrip, 0);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "SetEventStatus should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x700, "SetEventStatus should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetEventStatus), "SetEventStatus should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetEventStatus should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x28, "SetEventStatus should use payload size");
    BAHAMUT_REQUIRE((enabled.has_value() && *enabled == 1), "SetEventStatus should write enabled flag");
    BAHAMUT_REQUIRE(roundTrip->payload[4] == bahamut::protocol::map::kSetEventStatusNotice, "SetEventStatus should write event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 5, "noticeEvent"), "SetEventStatus should write condition name");
}

TEST_CASE("Set event status packet keeps its condition name terminated", "[common][actor-packet]")
{
    const auto build = [](const std::string& name)
    {
        return bahamut::protocol::map::BuildSetEventStatusPacket(
            0x700, true, bahamut::protocol::map::kSetEventStatusNotice, name, 1234);
    };

    const auto longest = build(std::string(34, 'n'));
    BAHAMUT_REQUIRE((longest.has_value() && longest->payload.size() == 0x28 && longest->payload.back() == 0),
                    "a 34-byte condition name should end in NUL");
    BAHAMUT_REQUIRE(!build(std::string(35, 'n')).has_value(), "a condition name that fills the field should be refused");
}

TEST_CASE("Set actor icon packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorIconPacket(
            0x100,
            bahamut::protocol::map::kSetActorIconAfk,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorIconPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorIconPacket should round trip");

    std::optional<std::uint32_t> iconCode = ReadUInt32At(*roundTrip, 0);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorIconPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorIconPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorIcon), "SetActorIconPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorIconPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorIconPacket should use payload size");
    BAHAMUT_REQUIRE((iconCode.has_value() && *iconCode == bahamut::protocol::map::kSetActorIconAfk), "SetActorIconPacket should write icon code");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 4, roundTrip->payload.size()), "SetActorIconPacket should zero payload tail");
}

TEST_CASE("Set actor BG properties packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorBGPropertiesPacket(0x100, 0x200, 0x300, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorBGPropertiesPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorBGPropertiesPacket should round trip");

    std::optional<std::uint32_t> value1 = ReadUInt32At(*roundTrip, 0);
    std::optional<std::uint32_t> value2 = ReadUInt32At(*roundTrip, 4);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorBGPropertiesPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorBGPropertiesPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorBGProperties), "SetActorBGPropertiesPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorBGPropertiesPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorBGPropertiesPacket should use eight-byte payload");
    BAHAMUT_REQUIRE((value1.has_value() && *value1 == 0x200), "SetActorBGPropertiesPacket should preserve first value");
    BAHAMUT_REQUIRE((value2.has_value() && *value2 == 0x300), "SetActorBGPropertiesPacket should preserve second value");
}

TEST_CASE("Set actor quest graphic packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorQuestGraphicPacket(
            0x100,
            bahamut::protocol::map::kSetActorQuestGraphicQuestImportant,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorQuestGraphicPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorQuestGraphicPacket should round trip");

    std::optional<std::uint32_t> iconCode = ReadUInt32At(*roundTrip, 0);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorQuestGraphicPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorQuestGraphicPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic), "SetActorQuestGraphicPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorQuestGraphicPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorQuestGraphicPacket should use payload size");
    BAHAMUT_REQUIRE((iconCode.has_value() && *iconCode == bahamut::protocol::map::kSetActorQuestGraphicQuestImportant), "SetActorQuestGraphicPacket should write graphic icon code");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 4, roundTrip->payload.size()), "SetActorQuestGraphicPacket should zero payload tail");
}

TEST_CASE("Unknown 0xDA packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUnknown0xDAPacket(0x100, 0x200, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "Unknown0xDAPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "Unknown0xDAPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint64_t>  value = reader.ReadUInt64();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "Unknown0xDAPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "Unknown0xDAPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Unknown0xDA), "Unknown0xDAPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "Unknown0xDAPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "Unknown0xDAPacket should use eight-byte payload");
    BAHAMUT_REQUIRE((value.has_value() && *value == 0x200), "Unknown0xDAPacket should preserve its opaque value as u64");
}

TEST_CASE("Unknown 0xE1 packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUnknown0xE1Packet(
            0x100,
            0x05001000,
            0x200,
            10100,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "Unknown0xE1Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "Unknown0xE1Packet should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x30, "Unknown0xE1Packet should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "Unknown0xE1Packet should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Unknown0xE1), "Unknown0xE1Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "Unknown0xE1Packet should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x10, "Unknown0xE1Packet should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, 0) == 0x05001000, "Unknown0xE1Packet should preserve value zero");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, 4) == 0x200, "Unknown0xE1Packet should preserve value one");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, 8) == 10100, "Unknown0xE1Packet should preserve value two");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 12, roundTrip->payload.size()), "Unknown0xE1Packet should zero payload tail");
}

TEST_CASE("Play BG animation packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildPlayBGAnimationPacket(0x100, "bg_loop", 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "PlayBGAnimation should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "PlayBGAnimation should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "PlayBGAnimation should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "PlayBGAnimation should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::PlayBGAnimation), "PlayBGAnimation should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "PlayBGAnimation should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "PlayBGAnimation should use eight-byte payload");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0, "bg_loop"), "PlayBGAnimation should write animation name");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 7, roundTrip->payload.size()), "PlayBGAnimation should zero payload tail");
}

TEST_CASE("Play BG animation packet truncates the animation name to eight bytes", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildPlayBGAnimationPacket(0x100, "animation-long-name");
    BAHAMUT_REQUIRE(packet.has_value(), "long PlayBGAnimation should build");

    BAHAMUT_REQUIRE(packet->payload.size() == 0x08, "long PlayBGAnimation should use payload size");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 0, "animatio"), "PlayBGAnimation should truncate animation name to eight bytes");
}

TEST_CASE("Set actor state packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorStatePacket(
            0x100,
            bahamut::protocol::map::kSetActorStateActive,
            bahamut::protocol::map::kSetActorSubStatePlayer,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorStatePacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorStatePacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint64_t>  combinedState = reader.ReadUInt64();
    const std::uint64_t           expectedCombinedState =
        bahamut::protocol::map::kSetActorStateActive | (bahamut::protocol::map::kSetActorSubStatePlayer << 8);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorStatePacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorStatePacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorState), "SetActorStatePacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorStatePacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorStatePacket should use eight-byte payload");
    BAHAMUT_REQUIRE((combinedState.has_value() && *combinedState == expectedCombinedState), "SetActorStatePacket should pack main and sub state");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 2, roundTrip->payload.size()), "SetActorStatePacket should zero high state bytes");
}

TEST_CASE("Set actor target animated packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorTargetAnimatedPacket(0x100, 0x200, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorTargetAnimatedPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorTargetAnimatedPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint64_t>  targetId = reader.ReadUInt64();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorTargetAnimatedPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorTargetAnimatedPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorTargetAnimated), "SetActorTargetAnimatedPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorTargetAnimatedPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorTargetAnimatedPacket should use eight-byte payload");
    BAHAMUT_REQUIRE((targetId.has_value() && *targetId == 0x200), "SetActorTargetAnimatedPacket should preserve target id as u64");
}

TEST_CASE("Set sheathed weapon hidden packet round-trips", "[common][actor-packet]")
{
    for (const bool hidden : { true, false })
    {
        const std::optional<bahamut::protocol::SubPacket> packet =
            bahamut::protocol::map::BuildSetSheathedWeaponHiddenPacket(0x100, hidden, 1234);
        REQUIRE(packet.has_value());
        const std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
        REQUIRE(roundTrip.has_value());

        CHECK(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetSheathedWeaponHidden));
        CHECK(roundTrip->header.sourceId == 0x100);
        REQUIRE(roundTrip->payload.size() == 8);
        CHECK(roundTrip->payload[0] == 2);
        CHECK(roundTrip->payload[1] == (hidden ? 1 : 0));
        CHECK(PayloadRangeIsZero(*roundTrip, 2, roundTrip->payload.size()));
    }
}

TEST_CASE("Reset head packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildResetHeadPacket(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "ResetHeadPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "ResetHeadPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "ResetHeadPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "ResetHeadPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::ResetHead), "ResetHeadPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "ResetHeadPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kResetHeadPayloadSize, "ResetHeadPacket should use eight-byte payload");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0, roundTrip->payload.size()), "ResetHeadPacket payload should be zeroed");
}

TEST_CASE("Set enmity indicator packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetEnmityIndicatorPacket(
            0x300,
            0x42424242,
            bahamut::protocol::map::kSetEnmityIndicatorAmountLocked,
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetEnmityIndicatorPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetEnmityIndicatorPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  targetActorId = reader.ReadUInt32();
    std::optional<std::uint16_t>  enmityAmount  = reader.ReadUInt16();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetEnmityIndicatorPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x300, "SetEnmityIndicatorPacket should route to the bnpc emitter actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetEnmityIndicator), "SetEnmityIndicatorPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetEnmityIndicatorPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kSetEnmityIndicatorPayloadSize, "SetEnmityIndicatorPacket should use eight-byte payload");
    BAHAMUT_REQUIRE((targetActorId.has_value() && *targetActorId == 0x42424242), "SetEnmityIndicatorPacket should preserve target actor id");
    BAHAMUT_REQUIRE((enmityAmount.has_value() && *enmityAmount == bahamut::protocol::map::kSetEnmityIndicatorAmountLocked), "SetEnmityIndicatorPacket should preserve enmity amount");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 6, roundTrip->payload.size()), "SetEnmityIndicatorPacket should zero trailing two bytes");
}

TEST_CASE("Set actor target packet round-trips", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorTargetPacket(0x100, 0x200, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorTargetPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorTargetPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  targetId = reader.ReadUInt32();
    std::optional<std::uint32_t>  weight   = reader.ReadUInt32();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorTargetPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorTargetPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetActorTarget), "SetActorTargetPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SetActorTargetPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "SetActorTargetPacket should use eight-byte payload");
    BAHAMUT_REQUIRE((targetId.has_value() && *targetId == 0x200), "SetActorTargetPacket should preserve target id");
    BAHAMUT_REQUIRE((weight.has_value() && *weight == 0x3F800000U), "SetActorTargetPacket should send a full look-at weight");
}

TEST_CASE("Actor instantiate packet round-trips with empty init params", "[common][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildActorInstantiatePacket(
            0x100,
            "player01",
            "/Chara/Player/Player",
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "ActorInstantiatePacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "ActorInstantiatePacket should round trip");

    std::optional<std::uint16_t> instanceId = ReadUInt16At(*roundTrip, 0);
    std::optional<std::uint16_t> flags      = ReadUInt16At(*roundTrip, 2);
    std::optional<std::uint8_t>  luaEnd     = ReadUInt8At(*roundTrip, 0x44);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x128, "ActorInstantiatePacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "ActorInstantiatePacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::ActorInstantiate), "ActorInstantiatePacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "ActorInstantiatePacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x108, "ActorInstantiatePacket should use payload size");
    BAHAMUT_REQUIRE((instanceId.has_value() && *instanceId == 0), "ActorInstantiatePacket should preserve instance id");
    BAHAMUT_REQUIRE((flags.has_value() && *flags == 0x3040), "ActorInstantiatePacket should preserve flags");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x04, "player01"), "ActorInstantiatePacket should write object name");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x0C, 0x24), "ActorInstantiatePacket should zero object name padding");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x24, "/Chara/Player/Player"), "ActorInstantiatePacket should write class name");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x38, 0x44), "ActorInstantiatePacket should zero class name padding");
    BAHAMUT_REQUIRE((luaEnd.has_value() && *luaEnd == bahamut::protocol::game::support::LUA_PARAM_END), "ActorInstantiatePacket should write empty Lua param terminator");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x45, roundTrip->payload.size()), "ActorInstantiatePacket should zero payload after empty Lua params");
}

TEST_CASE("Actor instantiate packet round-trips with encoded init params", "[common][actor-packet]")
{
    const std::vector<std::uint8_t> encodedInitParams = {
        0x02,
        static_cast<std::uint8_t>('a'),
        0x00,
        bahamut::protocol::game::support::LUA_PARAM_END
    };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildActorInstantiatePacket(
            0x100,
            "actor",
            "Class",
            encodedInitParams);
    BAHAMUT_REQUIRE(packet.has_value(), "ActorInstantiatePacket with init params should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "ActorInstantiatePacket with init params should round trip");

    BAHAMUT_REQUIRE(roundTrip->payload[0x44] == encodedInitParams[0], "ActorInstantiatePacket should preserve init param type");
    BAHAMUT_REQUIRE(roundTrip->payload[0x45] == encodedInitParams[1], "ActorInstantiatePacket should preserve init param value");
    BAHAMUT_REQUIRE(roundTrip->payload[0x46] == encodedInitParams[2], "ActorInstantiatePacket should preserve init param string terminator");
    BAHAMUT_REQUIRE(roundTrip->payload[0x47] == encodedInitParams[3], "ActorInstantiatePacket should preserve init param list terminator");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*roundTrip, 0x48, roundTrip->payload.size()), "ActorInstantiatePacket should zero payload after encoded init params");
}

TEST_CASE("Actor instantiate packet truncates object names to 32 bytes", "[common][actor-packet]")
{
    constexpr std::string_view                  kLongName      = "123456789012345678901234567890123456";
    constexpr std::string_view                  kTruncatedName = "12345678901234567890123456789012";
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildActorInstantiatePacket(0x100, kLongName, kLongName);
    BAHAMUT_REQUIRE(packet.has_value(), "ActorInstantiatePacket with long names should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "ActorInstantiatePacket with long names should round trip");

    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x04, kTruncatedName), "ActorInstantiatePacket should truncate object name to 32 bytes");
    BAHAMUT_REQUIRE(PayloadMatchesString(*roundTrip, 0x24, kTruncatedName), "ActorInstantiatePacket should truncate class name to 32 bytes");
    BAHAMUT_REQUIRE(roundTrip->payload[0x44] == bahamut::protocol::game::support::LUA_PARAM_END, "ActorInstantiatePacket with long names should preserve init param offset");
}

TEST_CASE("Actor instantiate packet rejects oversized init params", "[common][actor-packet]")
{
    const std::vector<std::uint8_t>             oversizedInitParams(0xC1, bahamut::protocol::game::support::LUA_PARAM_END);
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildActorInstantiatePacket(
            0x100,
            "actor",
            "Class",
            oversizedInitParams);

    BAHAMUT_REQUIRE(!packet.has_value(), "ActorInstantiatePacket should reject oversized init params");

    const std::vector<std::uint8_t> largestInitParams(0xC0, bahamut::protocol::game::support::LUA_PARAM_END);
    BAHAMUT_REQUIRE(bahamut::protocol::map::BuildActorInstantiatePacket(0x100, "actor", "Class", largestInitParams).has_value(),
                    "ActorInstantiatePacket should accept the whole 0xC0 stream area");
}

} // namespace

namespace
{

// Builds through the real serializer and parser, then checks the whole fixed
// layout: length, padding, sync, 32-byte text span and its trailing NUL.
bahamut::protocol::SubPacket BuildRoundTripCountdown(std::string_view message)
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildStartCountdownPacket(0x100, 10, 0x1122334455667788, message, 1234);
    REQUIRE(packet.has_value());
    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    REQUIRE(roundTrip.has_value());

    INFO("whole SubPacket is 0x58 and the application payload is 0x38");
    REQUIRE(roundTrip->header.subpacketSize == 0x58);
    REQUIRE(roundTrip->payload.size() == 0x38);
    REQUIRE(roundTrip->header.sourceId == 0x100);
    REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::StartCountdown));
    REQUIRE(roundTrip->gameMessage.has_value());
    REQUIRE(roundTrip->gameMessage->timestamp == 1234);
    REQUIRE(ReadUInt8At(*roundTrip, 0x00) == std::optional<std::uint8_t>{ 10 });
    REQUIRE(PayloadRangeIsZero(*roundTrip, 0x01, 0x08));
    REQUIRE(ReadUInt64At(*roundTrip, 0x08) == std::optional<std::uint64_t>{ 0x1122334455667788 });
    REQUIRE(PayloadRangeIsZero(*roundTrip, 0x10, 0x18));
    INFO("the final text byte at +0x37 is always a terminator");
    REQUIRE(roundTrip->payload[0x37] == 0);
    return *roundTrip;
}

} // namespace

TEST_CASE("StartCountdown writes explicit text in the fixed span", "[common][protocol][actor-packet]")
{
    const bahamut::protocol::SubPacket packet = BuildRoundTripCountdown("Go!");
    INFO("Go! occupies [0x18,0x1B) and zeros run to 0x38");
    REQUIRE(PayloadMatchesString(packet, 0x18, "Go!"));
    REQUIRE(PayloadRangeIsZero(packet, 0x1B, 0x38));
}

TEST_CASE("StartCountdown defaults to empty text", "[common][protocol][actor-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildStartCountdownPacket(0x100, 10, 1);
    REQUIRE(packet.has_value());
    REQUIRE(PayloadRangeIsZero(*packet, 0x18, 0x38));
}

TEST_CASE("StartCountdown keeps explicit empty text empty", "[common][protocol][actor-packet]")
{
    const bahamut::protocol::SubPacket packet = BuildRoundTripCountdown(std::string_view{});
    INFO("an explicit empty message is not replaced by the default");
    REQUIRE(PayloadRangeIsZero(packet, 0x18, 0x38));
}

TEST_CASE("StartCountdown keeps 31 text bytes before the terminator", "[common][protocol][actor-packet]")
{
    constexpr std::string_view message = "ABCDEFGHIJKLMNOPQRSTUVWXYZ01234";
    static_assert(message.size() == 31);
    const bahamut::protocol::SubPacket packet = BuildRoundTripCountdown(message);
    INFO("31 bytes fill [0x18,0x37) exactly");
    REQUIRE(PayloadMatchesString(packet, 0x18, message));
}

TEST_CASE("StartCountdown drops the 32nd raw text byte", "[common][protocol][actor-packet]")
{
    // Byte 30 is opaque high-bit data at the copy boundary; byte 31 is discarded.
    std::string message(30, 'x');
    message.push_back('\xE9');
    message.push_back('Z');
    REQUIRE(message.size() == 32);
    const bahamut::protocol::SubPacket packet = BuildRoundTripCountdown(message);
    INFO("the first 31 raw bytes are kept byte-for-byte");
    REQUIRE(PayloadMatchesString(packet, 0x18, std::string_view(message).substr(0, 31)));
    REQUIRE(packet.payload[0x36] == 0xE9);
}
