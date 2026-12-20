#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0001_ping.h"
#include "protocol/game/c2s/0x0002_unknown_0x02.h"
#include "protocol/game/c2s/0x00ce_unknown_0xce.h"
#include "protocol/game/s2c/0x0001_pong.h"
#include "protocol/game/s2c/0x0002_unknown_0x02.h"
#include "protocol/game/s2c/0x000e_logout.h"
#include "protocol/game/s2c/0x0011_quit.h"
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

bool PayloadTailIsZero(const bahamut::protocol::SubPacket& packet, std::size_t start)
{
    for (std::size_t index = start; index < packet.payload.size(); ++index)
    {
        if (packet.payload[index] != 0)
        {
            return false;
        }
    }

    return true;
}

bool BytesAreZero(const std::vector<std::uint8_t>& bytes)
{
    for (std::uint8_t byte : bytes)
    {
        if (byte != 0)
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Ping packet parse reads the first time field", "[common][session-packet]")
{
    bahamut::protocol::ByteWriter payload(8);
    REQUIRE((payload.WriteUInt32(0x11223344) && payload.WriteUInt32(0xAABBCCDD)));

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
            0x100,
            payload.Bytes());
    BAHAMUT_REQUIRE(packet.has_value(), "PingPacket should build");

    bahamut::protocol::map::PingPacketParseResult parsed =
        bahamut::protocol::map::ParsePingPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "PingPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->time == 0x11223344, "PingPacket should read the first UInt32 as the ping time");
}

TEST_CASE("Ping packet parse rejects a short payload", "[common][session-packet]")
{
    std::vector<std::uint8_t>                   payload = { 0x11, 0x22, 0x33 };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
            0x100,
            payload);
    BAHAMUT_REQUIRE(packet.has_value(), "short PingPacket should build");

    bahamut::protocol::map::PingPacketParseResult parsed =
        bahamut::protocol::map::ParsePingPacket(*packet);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "short PingPacket should fail");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::Incomplete, "short PingPacket should report incomplete");
}

TEST_CASE("Pong packet builds its shape", "[common][session-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildPongPacket(0x100, 0x11223344, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "PongPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "PongPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  pingTime   = reader.ReadUInt32();
    std::optional<std::uint32_t>  fixedValue = reader.ReadUInt32();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x40, "PongPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "PongPacket should preserve player actor source");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Pong), "PongPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "PongPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kPongPacketPayloadSize, "PongPacket should use payload size");
    BAHAMUT_REQUIRE((pingTime.has_value() && *pingTime == 0x11223344), "PongPacket should echo client ping time");
    BAHAMUT_REQUIRE((fixedValue.has_value() && *fixedValue == bahamut::protocol::map::kPongPacketFixedValue), "PongPacket should write fixed value");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 8), "PongPacket should zero unused payload");
}

TEST_CASE("Unknown 0x02 receive packet parse reads the unknown field at its offset", "[common][session-packet]")
{
    std::vector<std::uint8_t> payload(
        bahamut::protocol::map::kUnknown0x02ReceivePayloadSize,
        0);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset]     = 0x44;
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 1] = 0x33;
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 2] = 0x22;
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 3] = 0x11;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02),
            0x100,
            payload);
    BAHAMUT_REQUIRE(packet.has_value(), "_0x02ReceivePacket should build");

    bahamut::protocol::map::Unknown0x02ReceivePacketParseResult parsed =
        bahamut::protocol::map::ParseUnknown0x02ReceivePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "_0x02ReceivePacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->unknown == 0x11223344, "_0x02ReceivePacket should read unknown at offset 0x14");
}

TEST_CASE("Unknown 0x02 receive packet parse rejects a short payload", "[common][session-packet]")
{
    std::vector<std::uint8_t> payload(
        bahamut::protocol::map::kUnknown0x02ReceivePayloadSize - 1,
        0);
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02),
            0x100,
            payload);
    BAHAMUT_REQUIRE(packet.has_value(), "short _0x02ReceivePacket should build");

    bahamut::protocol::map::Unknown0x02ReceivePacketParseResult parsed =
        bahamut::protocol::map::ParseUnknown0x02ReceivePacket(*packet);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "short _0x02ReceivePacket should fail");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::Incomplete, "short _0x02ReceivePacket should report incomplete");
}

TEST_CASE("Unknown 0x02 packet builds its shape", "[common][session-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUnknown0x02Packet(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "_0x02Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "_0x02Packet should round trip");

    bahamut::protocol::ByteReader            reader(roundTrip->payload);
    std::optional<std::vector<std::uint8_t>> prefix =
        reader.ReadBytes(bahamut::protocol::map::kUnknown0x02PlayerActorIdOffset);
    std::optional<std::uint32_t> playerActorId = reader.ReadUInt32();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x30, "_0x02Packet should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "_0x02Packet should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Unknown0x02), "_0x02Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "_0x02Packet should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kUnknown0x02PacketPayloadSize, "_0x02Packet should use payload size");
    BAHAMUT_REQUIRE((prefix.has_value() && prefix->size() == bahamut::protocol::map::kUnknown0x02PlayerActorIdOffset && BytesAreZero(*prefix)), "_0x02Packet should zero payload prefix");
    BAHAMUT_REQUIRE((playerActorId.has_value() && *playerActorId == 0x100), "_0x02Packet should write player actor id at offset 0x8");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 12), "_0x02Packet should zero unused payload tail");
}

TEST_CASE("Unknown 0xCE command packet parse decodes the scene name", "[common][session-packet]")
{
    std::vector<std::uint8_t> payload = { 0x01, 0x00, 0x00, 0x00 };
    const std::string         scene   = "man0l110";
    payload.insert(payload.end(), scene.begin(), scene.end());
    payload.push_back(0x00);
    payload.insert(payload.end(), { 0xDE, 0xAD, 0xBE, 0xEF });

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0xCE),
            0x100,
            payload);
    BAHAMUT_REQUIRE(packet.has_value(), "Unknown0xCECommandPacket should build");

    bahamut::protocol::map::Unknown0xCECommandPacketParseResult parsed =
        bahamut::protocol::map::ParseUnknown0xCECommandPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "Unknown0xCECommandPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->sceneName == "man0l110", "Unknown0xCECommandPacket should extract the scene name up to the first NUL");
    BAHAMUT_REQUIRE(parsed.packet->lifecycleSelector == 1U, "Unknown0xCECommandPacket should retain the lifecycle selector");
    BAHAMUT_REQUIRE(parsed.packet->operands == payload, "Unknown0xCECommandPacket should retain all opaque operands");
}

TEST_CASE("Unknown 0xCE command packet parse rejects the wrong opcode", "[common][session-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
            0x100,
            {});
    BAHAMUT_REQUIRE(packet.has_value(), "wrong-opcode Unknown0xCECommandPacket fixture should build");

    bahamut::protocol::map::Unknown0xCECommandPacketParseResult parsed =
        bahamut::protocol::map::ParseUnknown0xCECommandPacket(*packet);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "Unknown0xCECommandPacket should reject wrong opcode");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidOpcode, "Unknown0xCECommandPacket should report invalid opcode");
}

TEST_CASE("Unknown 0xCE command packet parse tolerates a short payload", "[common][session-packet]")
{
    std::vector<std::uint8_t> payload = { 0xAA, 0xBB, 0xCC, 0xDD };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0xCE),
            0x100,
            payload);
    BAHAMUT_REQUIRE(packet.has_value(), "short-payload Unknown0xCECommandPacket fixture should build");

    bahamut::protocol::map::Unknown0xCECommandPacketParseResult parsed =
        bahamut::protocol::map::ParseUnknown0xCECommandPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "short-payload Unknown0xCECommandPacket should still succeed");
    BAHAMUT_REQUIRE(parsed.packet->sceneName.empty(), "short-payload Unknown0xCECommandPacket should decode an empty scene name");
    BAHAMUT_REQUIRE(parsed.packet->lifecycleSelector == 0xDDCCBBAAU, "short scene notice should retain its complete selector");
    BAHAMUT_REQUIRE(parsed.packet->operands == payload, "short scene notice should retain its bytes");

    std::vector<std::uint8_t>                   tinyPayload = { 0xAA, 0xBB };
    std::optional<bahamut::protocol::SubPacket> tinyPacket =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0xCE),
            0x100,
            tinyPayload);
    BAHAMUT_REQUIRE(tinyPacket.has_value(), "tiny-payload Unknown0xCECommandPacket fixture should build");

    bahamut::protocol::map::Unknown0xCECommandPacketParseResult tinyParsed =
        bahamut::protocol::map::ParseUnknown0xCECommandPacket(*tinyPacket);

    BAHAMUT_REQUIRE(tinyParsed.Succeeded(), "tiny-payload Unknown0xCECommandPacket should still succeed");
    BAHAMUT_REQUIRE(tinyParsed.packet->sceneName.empty(), "tiny-payload Unknown0xCECommandPacket should decode an empty scene name");
    BAHAMUT_REQUIRE(!tinyParsed.packet->lifecycleSelector, "partial selector should remain absent");
    BAHAMUT_REQUIRE(tinyParsed.packet->operands == tinyPayload, "partial selector bytes should remain opaque");
}

TEST_CASE("Logout packet builds its shape", "[common][session-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildLogoutPacket(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "LogoutPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "LogoutPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "LogoutPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "LogoutPacket should preserve player actor source");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Logout), "LogoutPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "LogoutPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kLogoutPacketPayloadSize, "LogoutPacket should use payload size");
    BAHAMUT_REQUIRE(BytesAreZero(roundTrip->payload), "LogoutPacket payload should be zeroed");
}

TEST_CASE("Quit packet builds its shape", "[common][session-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildQuitPacket(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "QuitPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "QuitPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "QuitPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "QuitPacket should preserve player actor source");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Quit), "QuitPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "QuitPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kQuitPacketPayloadSize, "QuitPacket should use payload size");
    BAHAMUT_REQUIRE(BytesAreZero(roundTrip->payload), "QuitPacket payload should be zeroed");
}

} // namespace
