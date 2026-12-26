#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "hash/murmur2.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x012f_actor_work_update.h"
#include "protocol/game/c2s/0x0135_achievement_rate_request.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

void ExpectSetActorPropertyWireShape(const bahamut::protocol::SubPacket& packet)
{
    BAHAMUT_REQUIRE(packet.payload.size() == 136, "SetActorProperty should carry 136 application bytes");
    BAHAMUT_REQUIRE(packet.header.subpacketSize == 168, "SetActorProperty should declare 168 complete subpacket bytes");

    const std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(packet);
    BAHAMUT_REQUIRE(bytes.has_value(), "SetActorProperty should serialize");
    BAHAMUT_REQUIRE(bytes->size() == 168, "SetActorProperty should serialize to 168 complete subpacket bytes");

    const bahamut::protocol::SubPacketParseResult parsed = bahamut::protocol::ParseSubPacket(*bytes);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "serialized SetActorProperty should parse");

    BAHAMUT_REQUIRE(parsed.bytesRead == 168, "SetActorProperty round-trip should consume 168 subpacket bytes");
    BAHAMUT_REQUIRE(parsed.packet->payload.size() == 136, "SetActorProperty round-trip should carry 136 application bytes");
    BAHAMUT_REQUIRE(parsed.packet->payload == packet.payload, "SetActorProperty round-trip should preserve application bytes");
    BAHAMUT_REQUIRE((parsed.packet->header.sourceId == packet.header.sourceId && parsed.packet->header.targetId == packet.header.targetId && parsed.packet->GameOpcode() == packet.GameOpcode()), "SetActorProperty round-trip should preserve actor ids and opcode");
}

[[nodiscard]] bool WriteString(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value)
{
    std::vector<std::uint8_t> bytes(value.begin(), value.end());
    return writer.WriteBytes(bytes);
}

std::optional<bahamut::protocol::SubPacket> BuildActorWorkUpdatePacket(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view paramName,
    bool             includeTerminator = true)
{
    bahamut::protocol::ByteWriter payload(4 + paramName.size() + (includeTerminator ? 1 : 0));
    if (!payload.WriteUInt32(actorId) || !WriteString(payload, paramName))
    {
        return std::nullopt;
    }

    if (includeTerminator && !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ActorWorkUpdate),
        sessionId,
        payload.Bytes());
}

TEST_CASE("Actor work update packet parses its fields", "[common][parameter-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildActorWorkUpdatePacket(0x100, 0x200, "charaWork/exp");
    std::optional<bahamut::protocol::SubPacket> requestedDataPacket =
        BuildActorWorkUpdatePacket(0x100, 0x200, "requestedData");

    BAHAMUT_REQUIRE((packet.has_value() && requestedDataPacket.has_value()), "parameter data request packets should build");

    bahamut::protocol::map::ActorWorkUpdatePacketParseResult parsed =
        bahamut::protocol::map::ParseActorWorkUpdatePacket(*packet);
    bahamut::protocol::map::ActorWorkUpdatePacketParseResult requestedDataParsed =
        bahamut::protocol::map::ParseActorWorkUpdatePacket(*requestedDataPacket);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "parameter data request packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->actorId == 0x200, "parameter data request should preserve actor id");
    BAHAMUT_REQUIRE(parsed.packet->paramName == "charaWork/exp", "parameter data request should preserve param name");
    BAHAMUT_REQUIRE(requestedDataParsed.Succeeded(), "requestedData parameter request packet should parse");
    BAHAMUT_REQUIRE(requestedDataParsed.packet->actorId == 0x200, "requestedData parameter request should preserve actor id");
    BAHAMUT_REQUIRE(requestedDataParsed.packet->paramName == "requestedData", "requestedData parameter request should preserve command name");
}

std::optional<bahamut::protocol::SubPacket> BuildActorWorkUpdateBitfieldPacket(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::uint16_t    bitFrom,
    std::uint16_t    bitTo,
    std::string_view paramName)
{
    bahamut::protocol::ByteWriter payload(9 + paramName.size() + 1);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt8(bahamut::protocol::map::kActorWorkUpdateBitfieldMarker) || !payload.WriteUInt16(bitFrom) || !payload.WriteUInt16(bitTo) || !WriteString(payload, paramName) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ActorWorkUpdate),
        sessionId,
        payload.Bytes());
}

TEST_CASE("Actor work update packet parses a bitfield window", "[common][parameter-packet]")
{
    std::optional<bahamut::protocol::SubPacket> bitfield =
        BuildActorWorkUpdateBitfieldPacket(
            0x100,
            0x200,
            0,
            511,
            bahamut::protocol::map::kCompletedQuestBitfieldTarget);
    std::optional<bahamut::protocol::SubPacket> plain =
        BuildActorWorkUpdatePacket(0x100, 0x200, "charaWork/exp");

    BAHAMUT_REQUIRE((bitfield.has_value() && plain.has_value()), "bitfield work-sync packets should build");

    bahamut::protocol::map::ActorWorkUpdatePacketParseResult parsed =
        bahamut::protocol::map::ParseActorWorkUpdatePacket(*bitfield);
    bahamut::protocol::map::ActorWorkUpdatePacketParseResult plainParsed =
        bahamut::protocol::map::ParseActorWorkUpdatePacket(*plain);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "bitfield work-sync request should parse");
    BAHAMUT_REQUIRE(parsed.packet->actorId == 0x200, "bitfield work-sync request should preserve actor id");
    BAHAMUT_REQUIRE(parsed.packet->isBitfield, "bitfield work-sync request should set the bitfield flag");
    BAHAMUT_REQUIRE(parsed.packet->bitFrom == 0, "bitfield work-sync request should preserve the window start");
    BAHAMUT_REQUIRE(parsed.packet->bitTo == 511, "bitfield work-sync request should preserve the window end");
    BAHAMUT_REQUIRE(parsed.packet->paramName == bahamut::protocol::map::kCompletedQuestBitfieldTarget, "bitfield work-sync request should read the path past the window");
    BAHAMUT_REQUIRE((plainParsed.Succeeded() && !plainParsed.packet->isBitfield), "plain work-sync request should stay a plain path");
    BAHAMUT_REQUIRE(plainParsed.packet->paramName == "charaWork/exp", "plain work-sync request should keep its path");
}

TEST_CASE("Set actor property bitfield packet lays out its bytes", "[common][parameter-packet]")
{
    // Byte-pin of the C# SetActorPropetyPacket bitfield mode: AddBitfield's
    // length byte counts the trailing page byte, and AddTarget's marker carries
    // the 5-byte window block ahead of the name.
    constexpr std::size_t kSliceBytes  = 64;
    constexpr std::size_t kTargetStart = 77;

    const std::string_view          target = bahamut::protocol::map::kAchievedAetheryteBitfieldTarget;
    const std::vector<std::uint8_t> slice(kSliceBytes, 0xFF);

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorPropertyBitfieldPacket(
            0x100,
            target,
            0x759AAC1A,
            slice,
            bahamut::protocol::map::kSetActorPropertyPageFinal,
            0,
            511);

    BAHAMUT_REQUIRE(packet.has_value(), "bitfield property packet should build");
    ExpectSetActorPropertyWireShape(*packet);

    const std::vector<std::uint8_t>& payload = packet->payload;

    BAHAMUT_REQUIRE(payload[0] == 0x61, "bitfield property packet should carry the running byte total");
    BAHAMUT_REQUIRE(payload[1] == 0x41, "bitfield property packet length byte should count the page byte");
    BAHAMUT_REQUIRE((payload[2] == 0x1A && payload[3] == 0xAC && payload[4] == 0x9A && payload[5] == 0x75), "bitfield property packet should carry the little-endian property id");
    BAHAMUT_REQUIRE(payload[70] == bahamut::protocol::map::kSetActorPropertyPageFinal, "bitfield property packet should close the slice with the page byte");
    BAHAMUT_REQUIRE(payload[71] == 0x9C, "bitfield property packet should offset the target marker by the window block");
    BAHAMUT_REQUIRE(payload[72] == 0x09, "bitfield property packet should mark the window");
    BAHAMUT_REQUIRE((payload[73] == 0x00 && payload[74] == 0x00), "bitfield property packet should echo the window start");
    BAHAMUT_REQUIRE((payload[75] == 0xFF && payload[76] == 0x01), "bitfield property packet should echo the window end");

    for (std::size_t index = 6; index < 70; ++index)
    {
        BAHAMUT_REQUIRE(payload[index] == 0xFF, "bitfield property packet should carry the slice bytes");
    }

    for (std::size_t index = 0; index < target.size(); ++index)
    {
        BAHAMUT_REQUIRE(payload[kTargetStart + index] == static_cast<std::uint8_t>(target[index]), "bitfield property packet should carry the ASCII target");
    }

    for (std::size_t index = kTargetStart + target.size(); index < payload.size(); ++index)
    {
        BAHAMUT_REQUIRE(payload[index] == 0, "bitfield property packet should zero-pad the tail");
    }

    BAHAMUT_REQUIRE(bahamut::hash::MurmurHash2(bahamut::protocol::map::kAchievedAetheryteBitfieldPropertyName) == 0x759AAC1A, "aetheryte bitfield property name should hash to its retail id");
    BAHAMUT_REQUIRE(bahamut::hash::MurmurHash2(bahamut::protocol::map::kCompletedQuestBitfieldPropertyName) == 0xB2A3A7CB, "completed-quest bitfield property name should hash to its retail id");
}

TEST_CASE("Actor work update packet rejects an invalid shape", "[common][parameter-packet]")
{
    std::optional<bahamut::protocol::SubPacket> good =
        BuildActorWorkUpdatePacket(0x100, 0x200, "charaWork/exp");
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ActorWorkUpdate),
            0x100,
            std::vector<std::uint8_t>(4, 0));
    std::optional<bahamut::protocol::SubPacket> missingTerminator =
        BuildActorWorkUpdatePacket(0x100, 0x200, "charaWork/exp", false);

    BAHAMUT_REQUIRE((good.has_value() && shortPayload.has_value() && missingTerminator.has_value()), "invalid parameter data request packets should build");

    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventUpdate),
            0x100,
            good->payload);

    BAHAMUT_REQUIRE(wrongOpcode.has_value(), "wrong opcode parameter data request should build");

    bahamut::protocol::map::ActorWorkUpdatePacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseActorWorkUpdatePacket(*wrongOpcode);
    bahamut::protocol::map::ActorWorkUpdatePacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseActorWorkUpdatePacket(*shortPayload);
    bahamut::protocol::map::ActorWorkUpdatePacketParseResult missingTerminatorResult =
        bahamut::protocol::map::ParseActorWorkUpdatePacket(*missingTerminator);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "parameter data request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "parameter data request should report wrong opcode");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "parameter data request should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "parameter data request should report short payload as incomplete");
    BAHAMUT_REQUIRE(!missingTerminatorResult.Succeeded(), "parameter data request should reject missing terminator");
    BAHAMUT_REQUIRE(missingTerminatorResult.error == bahamut::protocol::PacketParseError::Incomplete, "parameter data request should report missing terminator as incomplete");
}

std::optional<bahamut::protocol::SubPacket> BuildAchievementRateRequestPacket(
    std::uint32_t             sessionId,
    std::uint32_t             achievementId,
    std::vector<std::uint8_t> trailingBytes = {})
{
    bahamut::protocol::ByteWriter payload(4 + trailingBytes.size());
    if (!payload.WriteUInt32(achievementId) || !payload.WriteBytes(trailingBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::AchievementRateRequest),
        sessionId,
        payload.Bytes());
}

TEST_CASE("Achievement rate request packet parses its fields", "[common][parameter-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildAchievementRateRequestPacket(0x100, 0x3F2);
    std::optional<bahamut::protocol::SubPacket> trailing =
        BuildAchievementRateRequestPacket(0x100, 0x3F2, { 0xAA, 0xBB });

    BAHAMUT_REQUIRE((packet.has_value() && trailing.has_value()), "achievement rate request packets should build");

    bahamut::protocol::map::AchievementRateRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseAchievementRateRequestPacket(*packet);
    bahamut::protocol::map::AchievementRateRequestPacketParseResult trailingParsed =
        bahamut::protocol::map::ParseAchievementRateRequestPacket(*trailing);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "achievement rate request should parse");
    BAHAMUT_REQUIRE(parsed.packet->achievementId == 0x3F2, "achievement rate request should preserve achievement id");
    BAHAMUT_REQUIRE(trailingParsed.Succeeded(), "achievement rate request should allow trailing bytes");
    BAHAMUT_REQUIRE(trailingParsed.packet->achievementId == 0x3F2, "achievement rate request trailing bytes should preserve achievement id");
}

TEST_CASE("Achievement rate request packet rejects an invalid shape", "[common][parameter-packet]")
{
    std::optional<bahamut::protocol::SubPacket> good =
        BuildAchievementRateRequestPacket(0x100, 0x3F2);
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::AchievementRateRequest),
            0x100,
            std::vector<std::uint8_t>(3, 0));

    BAHAMUT_REQUIRE((good.has_value() && shortPayload.has_value()), "invalid achievement rate request packets should build");

    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventUpdate),
            0x100,
            good->payload);

    BAHAMUT_REQUIRE(wrongOpcode.has_value(), "wrong opcode achievement rate request should build");

    bahamut::protocol::map::AchievementRateRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseAchievementRateRequestPacket(*wrongOpcode);
    bahamut::protocol::map::AchievementRateRequestPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseAchievementRateRequestPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "achievement rate request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "achievement rate request should report wrong opcode");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "achievement rate request should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "achievement rate request should report short payload as incomplete");
}

TEST_CASE("MurmurHash2 matches the known property name hashes", "[common][parameter-packet]")
{
    BAHAMUT_REQUIRE(bahamut::hash::MurmurHash2("charaWork.battleSave.skillLevel") == 0x2F394338, "MurmurHash2 should match skill level hash");
    BAHAMUT_REQUIRE(bahamut::hash::MurmurHash2("charaWork.battleSave.skillLevelCap") == 0x0AD1CE80, "MurmurHash2 should match skill level cap hash");
    BAHAMUT_REQUIRE(bahamut::hash::MurmurHash2("charaWork/exp") == 0xE3BEE741, "MurmurHash2 should match charaWork exp hash");
}

TEST_CASE("Set actor property buffer packet builds its shape", "[common][parameter-packet]")
{
    const std::vector<std::uint8_t>             buffer = { 0x10, 0x20, 0x30 };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorPropertyBufferPacket(
            0x100,
            "charaWork/exp",
            0x11223344,
            buffer,
            bahamut::protocol::map::kSetActorPropertyPageFinal);

    BAHAMUT_REQUIRE(packet.has_value(), "SetActorProperty buffer packet should build");

    std::optional<std::uint16_t> opcode = packet->GameOpcode();

    BAHAMUT_REQUIRE((opcode.has_value() && *opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetActorProperty)), "SetActorProperty should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "SetActorProperty should preserve source actor id");
    BAHAMUT_REQUIRE(packet->header.targetId == 0, "SetActorProperty should leave destination actor id unused");
    ExpectSetActorPropertyWireShape(*packet);
    BAHAMUT_REQUIRE(packet->payload[0] == 0x17, "SetActorProperty should write running byte total");
    BAHAMUT_REQUIRE(packet->payload[1] == 0x04, "SetActorProperty should encode buffer length plus page");
    BAHAMUT_REQUIRE((packet->payload[2] == 0x44 && packet->payload[3] == 0x33 && packet->payload[4] == 0x22 && packet->payload[5] == 0x11), "SetActorProperty should write property id little-endian");
    BAHAMUT_REQUIRE((packet->payload[6] == 0x10 && packet->payload[7] == 0x20 && packet->payload[8] == 0x30), "SetActorProperty should write buffer bytes");
    BAHAMUT_REQUIRE(packet->payload[9] == bahamut::protocol::map::kSetActorPropertyPageFinal, "SetActorProperty should write page byte");
    BAHAMUT_REQUIRE(packet->payload[10] == 0xB1, "SetActorProperty should write array target marker");
    BAHAMUT_REQUIRE(std::string_view(reinterpret_cast<const char*>(&packet->payload[11]), bahamut::protocol::map::kCharaExperienceParameterName.size()) == bahamut::protocol::map::kCharaExperienceParameterName, "SetActorProperty should write target name");
}

TEST_CASE("Set actor property buffer packet terminates array mode", "[common][parameter-packet]")
{
    // The target marker is the array-mode switch the exp group ends on:
    // 0xA4 + name length while the array is open, 0x82 + name length once it
    // closes (C# SetActorPropetyPacket AddTarget).
    const std::string_view          target = bahamut::protocol::map::kCharaExperienceParameterName;
    const std::vector<std::uint8_t> buffer = { 0x10, 0x20, 0x30 };

    std::optional<bahamut::protocol::SubPacket> arrayPacket =
        bahamut::protocol::map::BuildSetActorPropertyBufferPacket(
            0x100,
            target,
            0x11223344,
            buffer,
            bahamut::protocol::map::kSetActorPropertyPageArrayMore,
            true);
    std::optional<bahamut::protocol::SubPacket> finalPacket =
        bahamut::protocol::map::BuildSetActorPropertyBufferPacket(
            0x100,
            target,
            0x11223344,
            buffer,
            bahamut::protocol::map::kSetActorPropertyPageFinal,
            false);

    BAHAMUT_REQUIRE((arrayPacket.has_value() && finalPacket.has_value()), "array and terminating buffer packets should build");

    const std::uint8_t arrayMarker = static_cast<std::uint8_t>(0xA4 + target.size());
    const std::uint8_t finalMarker = static_cast<std::uint8_t>(0x82 + target.size());

    BAHAMUT_REQUIRE(arrayPacket->payload[9] == bahamut::protocol::map::kSetActorPropertyPageArrayMore, "array-mode buffer packet should carry the continuation page");
    BAHAMUT_REQUIRE((arrayPacket->payload[10] == arrayMarker && arrayMarker == 0xB1), "array-mode buffer packet should mark the target 0xA4 plus name length");
    BAHAMUT_REQUIRE(finalPacket->payload[9] == bahamut::protocol::map::kSetActorPropertyPageFinal, "terminating buffer packet should carry the final page");
    BAHAMUT_REQUIRE((finalPacket->payload[10] == finalMarker && finalMarker == 0x8F), "terminating buffer packet should mark the target 0x82 plus name length");
}

TEST_CASE("Set actor property values packet builds its shape", "[common][parameter-packet]")
{
    const bahamut::protocol::map::SetActorPropertyValue values[] = {
        bahamut::protocol::map::MakeSetActorPropertyByte(0x11223344, 0x55),
        bahamut::protocol::map::MakeSetActorPropertyUInt16(0x66778899, 0xAABB),
        bahamut::protocol::map::MakeSetActorPropertyUInt32(0xCCDDEEFF, 0x10203040),
        bahamut::protocol::map::MakeSetActorPropertyFloat32(0x01020304, 1.5F)
    };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetActorPropertyValuesPacket(0x100, "/_init", values);

    BAHAMUT_REQUIRE(packet.has_value(), "SetActorProperty values packet should build");

    std::optional<std::uint16_t> opcode = packet->GameOpcode();

    BAHAMUT_REQUIRE((opcode.has_value() && *opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetActorProperty)), "SetActorProperty values should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "SetActorProperty values should preserve source actor id");
    BAHAMUT_REQUIRE(packet->header.targetId == 0, "SetActorProperty values should leave destination actor id unused");
    ExpectSetActorPropertyWireShape(*packet);
    BAHAMUT_REQUIRE(packet->payload[0] == 0x26, "SetActorProperty values should write running byte total");
    BAHAMUT_REQUIRE(packet->payload[1] == 0x01, "SetActorProperty values should encode byte value size");
    BAHAMUT_REQUIRE((packet->payload[2] == 0x44 && packet->payload[3] == 0x33 && packet->payload[4] == 0x22 && packet->payload[5] == 0x11), "SetActorProperty values should write first property id");
    BAHAMUT_REQUIRE(packet->payload[6] == 0x55, "SetActorProperty values should write byte value");
    BAHAMUT_REQUIRE(packet->payload[7] == 0x02, "SetActorProperty values should encode short value size");
    BAHAMUT_REQUIRE((packet->payload[12] == 0xBB && packet->payload[13] == 0xAA), "SetActorProperty values should write short value");
    BAHAMUT_REQUIRE(packet->payload[14] == 0x04, "SetActorProperty values should encode int value size");
    BAHAMUT_REQUIRE((packet->payload[19] == 0x40 && packet->payload[20] == 0x30 && packet->payload[21] == 0x20 && packet->payload[22] == 0x10), "SetActorProperty values should write int value");
    BAHAMUT_REQUIRE(packet->payload[32] == 0x88, "SetActorProperty values should write final target marker");
    BAHAMUT_REQUIRE(std::string_view(reinterpret_cast<const char*>(&packet->payload[33]), 6) == "/_init", "SetActorProperty values should write target name");
}

TEST_CASE("Set actor property groups share one byte budget", "[common][parameter-packet]")
{
    using namespace bahamut::protocol::map;
    const std::vector<SetActorPropertyValue>   values(9, MakeSetActorPropertyByte(0x11223344, 0x55));
    const std::array<SetActorPropertyGroup, 2> fits   = { { { "ab", values }, { "cd", values } } };
    const auto                                 packet = BuildSetActorPropertyGroupsPacket(0x100, fits);
    REQUIRE(packet.has_value());
    CHECK(packet->payload[0] == 114U);
    CHECK(packet->payload[55] == 0x84U);
    CHECK(packet->payload[58] == 0x01U);
    CHECK(packet->payload[112] == 0x84U);

    const std::array<SetActorPropertyGroup, 2> over = { { { "ab", values }, { "0123456789abcd", values } } };
    CHECK_FALSE(BuildSetActorPropertyGroupsPacket(0x100, over).has_value());
    CHECK_FALSE(BuildSetActorPropertyGroupsPacket(0x100, {}).has_value());
}

TEST_CASE("Guildleve property catalog matches the wire names", "[common][parameter-packet]")
{
    for (std::size_t index = 0; index < 4; ++index)
    {
        const std::string suffix = "[" + std::to_string(index) + "]";
        BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveAimNumProperties[index] == bahamut::hash::MurmurHash2("guildleveWork.aimNum" + suffix), "guildleve aimNum property should match its wire name");
        BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveAimNumNowProperties[index] == bahamut::hash::MurmurHash2("guildleveWork.aimNumNow" + suffix), "guildleve aimNumNow property should match its wire name");
        BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveUiStateProperties[index] == bahamut::hash::MurmurHash2("guildleveWork.uiState" + suffix), "guildleve uiState property should match its wire name");
    }

    for (std::size_t index = 0; index < 3; ++index)
    {
        const std::string suffix = "[" + std::to_string(index) + "]";
        BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveMarkerProperties[index][0] == bahamut::hash::MurmurHash2("guildleveWork.markerX" + suffix), "guildleve markerX property should match its wire name");
        BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveMarkerProperties[index][1] == bahamut::hash::MurmurHash2("guildleveWork.markerY" + suffix), "guildleve markerY property should match its wire name");
        BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveMarkerProperties[index][2] == bahamut::hash::MurmurHash2("guildleveWork.markerZ" + suffix), "guildleve markerZ property should match its wire name");
    }

    BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveSignalProperty == bahamut::hash::MurmurHash2("guildleveWork.signal"), "guildleve signal property should match its wire name");
    BAHAMUT_REQUIRE(bahamut::protocol::map::kGuildleveStartTimeProperty == bahamut::hash::MurmurHash2("guildleveWork.startTime"), "guildleve startTime property should match its wire name");
}

} // namespace
