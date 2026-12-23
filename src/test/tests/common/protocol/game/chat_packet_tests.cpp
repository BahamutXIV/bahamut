#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x00c8_tell.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

[[nodiscard]] bool WriteString(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value)
{
    std::vector<std::uint8_t> bytes(value.begin(), value.end());
    return writer.WriteBytes(bytes);
}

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

std::uint16_t ReadUInt16At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint16_t>(payload[offset]) | (static_cast<std::uint16_t>(payload[offset + 1]) << 8);
}

std::uint32_t ReadUInt32At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint32_t>(payload[offset]) | (static_cast<std::uint32_t>(payload[offset + 1]) << 8) | (static_cast<std::uint32_t>(payload[offset + 2]) << 16) | (static_cast<std::uint32_t>(payload[offset + 3]) << 24);
}

TEST_CASE("Chat message packet parses its fields", "[common][chat-packet]")
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kChatMessagePrefixSize + bahamut::protocol::map::kChatMessageTextSize);
    REQUIRE((payload.WriteUInt64(0x1122334455667788) && payload.WriteFloat32(1.0F) && payload.WriteFloat32(2.0F) && payload.WriteFloat32(3.0F) && payload.WriteFloat32(4.0F) && payload.WriteUInt32(bahamut::protocol::map::kMessageTypeSay) && WriteString(payload, "hello") && payload.WriteUInt8(0)));

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
            0x100,
            payload.Bytes());
    BAHAMUT_REQUIRE(packet.has_value(), "ChatMessagePacket should build");

    bahamut::protocol::map::ChatMessagePacketParseResult parsed =
        bahamut::protocol::map::ParseChatMessagePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "ChatMessagePacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->unknown == 0x1122334455667788, "ChatMessagePacket should preserve unknown prefix");
    BAHAMUT_REQUIRE((parsed.packet->x == 1.0F && parsed.packet->y == 2.0F && parsed.packet->z == 3.0F && parsed.packet->rotation == 4.0F), "ChatMessagePacket should preserve position");
    BAHAMUT_REQUIRE(parsed.packet->logType == bahamut::protocol::map::kMessageTypeSay, "ChatMessagePacket should preserve log type");
    BAHAMUT_REQUIRE(parsed.packet->message == "hello", "ChatMessagePacket should read trimmed message");
}

TEST_CASE("Chat message packet drops trailing buffer garbage", "[common][chat-packet]")
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kChatMessagePrefixSize + bahamut::protocol::map::kChatMessageTextSize);
    REQUIRE((payload.WriteUInt64(0x1122334455667788) && payload.WriteFloat32(1.0F) && payload.WriteFloat32(2.0F) && payload.WriteFloat32(3.0F) && payload.WriteFloat32(4.0F) && payload.WriteUInt32(bahamut::protocol::map::kMessageTypeSay) && WriteString(payload, "!goto Limsatwo Test") && payload.WriteUInt8(0) && WriteString(payload, "stale")));

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
            0x100,
            payload.Bytes());
    BAHAMUT_REQUIRE(packet.has_value(), "ChatMessagePacket with trailing garbage should build");

    bahamut::protocol::map::ChatMessagePacketParseResult parsed =
        bahamut::protocol::map::ParseChatMessagePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "ChatMessagePacket with trailing garbage should parse");
    BAHAMUT_REQUIRE(parsed.packet->message == "!goto Limsatwo Test", "ChatMessagePacket should stop at the first NUL and drop stale bytes after it");
}

TEST_CASE("Chat message packet rejects a short payload", "[common][chat-packet]")
{
    std::vector<std::uint8_t> payload(
        bahamut::protocol::map::kChatMessagePrefixSize - 1,
        0);
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
            0x100,
            payload);
    BAHAMUT_REQUIRE(packet.has_value(), "short ChatMessagePacket should build");

    bahamut::protocol::map::ChatMessagePacketParseResult parsed =
        bahamut::protocol::map::ParseChatMessagePacket(*packet);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "short ChatMessagePacket should fail");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::Incomplete, "short ChatMessagePacket should report incomplete");
}

TEST_CASE("Send message packet builds its shape", "[common][chat-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSendMessagePacket(
            0x100,
            bahamut::protocol::map::kMessageTypeGeneralInfo,
            "Aldric",
            "hello",
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SendMessagePacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SendMessagePacket should round trip");

    bahamut::protocol::ByteReader            reader(roundTrip->payload);
    std::optional<std::vector<std::uint8_t>> senderBytes =
        reader.ReadBytes(bahamut::protocol::map::kSendMessageSenderSize);
    std::optional<std::uint32_t>             messageType = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> messageBytes =
        reader.ReadBytes(5);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x248, "SendMessagePacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SendMessagePacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SendMessage), "SendMessagePacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "SendMessagePacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kSendMessagePayloadSize, "SendMessagePacket should use payload size");
    BAHAMUT_REQUIRE((senderBytes.has_value() && (*senderBytes)[0] == 'A'), "SendMessagePacket should write sender at offset zero");
    BAHAMUT_REQUIRE((messageType.has_value() && *messageType == bahamut::protocol::map::kMessageTypeGeneralInfo), "SendMessagePacket should write message type at offset 0x20");
    BAHAMUT_REQUIRE((messageBytes.has_value() && (*messageBytes)[0] == 'h'), "SendMessagePacket should write message text at offset 0x24");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 0x29), "SendMessagePacket should zero unused payload tail");
}

TEST_CASE("Send message packet cuts long text on a character boundary", "[common][chat-packet]")
{
    const std::string senderHead(31, 's');
    const std::string messageHead(511, 'm');
    const auto        packet = bahamut::protocol::map::BuildSendMessagePacket(
        0x100,
        bahamut::protocol::map::kMessageTypeGeneralInfo,
        senderHead + "\xC3\xA9",
        messageHead + "\xC3\xA9",
        1234);
    BAHAMUT_REQUIRE(packet.has_value(), "SendMessagePacket with long text should build");

    BAHAMUT_REQUIRE((packet->payload[30] == 's' && packet->payload[31] == 0),
                    "a sender character straddling byte 32 should be omitted whole");
    BAHAMUT_REQUIRE((packet->payload[0x24 + 510] == 'm' && packet->payload[0x24 + 511] == 0),
                    "a message character straddling byte 512 should be omitted whole");
}

TEST_CASE("Game message without actor packet builds its shape", "[common][chat-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageWithoutActorPacket(
            0x100,
            0x200,
            25061,
            29,
            {},
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "GameMessageWithoutActorPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "GameMessageWithoutActorPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "GameMessageWithoutActorPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "GameMessageWithoutActorPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1), "GameMessageWithoutActorPacket should use no-param opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "GameMessageWithoutActorPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kGameMessageWithoutActor1PayloadSize, "GameMessageWithoutActorPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(roundTrip->payload, bahamut::protocol::map::kGameMessageWithoutActorTextOwnerOffset) == 0x200, "GameMessageWithoutActorPacket should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset) == 25061, "GameMessageWithoutActorPacket should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageWithoutActorLogOffset) == 29, "GameMessageWithoutActorPacket should write log id");
}

TEST_CASE("Game message with actor packet builds its shape", "[common][chat-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageWithActorPacket(
            0x300,
            0x100,
            0x200,
            25061,
            29,
            {},
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "GameMessageWithActorPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "GameMessageWithActorPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x30, "GameMessageWithActorPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x300, "GameMessageWithActorPacket should preserve packet source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::GameMessageWithActor1), "GameMessageWithActorPacket should use no-param opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "GameMessageWithActorPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kGameMessageWithActor1PayloadSize, "GameMessageWithActorPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(roundTrip->payload, bahamut::protocol::map::kGameMessageWithActorActorOffset) == 0x100, "GameMessageWithActorPacket should write message actor");
    BAHAMUT_REQUIRE(ReadUInt32At(roundTrip->payload, bahamut::protocol::map::kGameMessageWithActorTextOwnerOffset) == 0x200, "GameMessageWithActorPacket should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 25061, "GameMessageWithActorPacket should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageWithActorLogOffset) == 29, "GameMessageWithActorPacket should write log id");
}

TEST_CASE("Game message with actor packet selects its parameter opcodes", "[common][chat-packet]")
{
    const std::vector<std::uint8_t> smallParams = {
        0x03,
        bahamut::protocol::game::support::LUA_PARAM_END
    };
    std::vector<std::uint8_t> mediumParams(9, 0x05);
    mediumParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largeParams(17, 0x05);
    largeParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largestParams(64, 0x05);
    largestParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> small =
        bahamut::protocol::map::BuildGameMessageWithActorPacket(
            0x300,
            0x100,
            0x200,
            25061,
            29,
            smallParams);
    std::optional<bahamut::protocol::SubPacket> medium =
        bahamut::protocol::map::BuildGameMessageWithActorPacket(
            0x300,
            0x100,
            0x200,
            25061,
            29,
            mediumParams);
    std::optional<bahamut::protocol::SubPacket> large =
        bahamut::protocol::map::BuildGameMessageWithActorPacket(
            0x300,
            0x100,
            0x200,
            25061,
            29,
            largeParams);
    std::optional<bahamut::protocol::SubPacket> largest =
        bahamut::protocol::map::BuildGameMessageWithActorPacket(
            0x300,
            0x100,
            0x200,
            25061,
            29,
            largestParams);

    BAHAMUT_REQUIRE(small.has_value(), "small GameMessageWithActorPacket should build");
    BAHAMUT_REQUIRE(medium.has_value(), "medium GameMessageWithActorPacket should build");
    BAHAMUT_REQUIRE(large.has_value(), "large GameMessageWithActorPacket should build");
    BAHAMUT_REQUIRE(largest.has_value(), "largest GameMessageWithActorPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*small, bahamut::protocol::MapServerOpcode::GameMessageWithActor2), "small GameMessageWithActorPacket should use second opcode");
    BAHAMUT_REQUIRE(small->payload.size() == bahamut::protocol::map::kGameMessageWithActor2PayloadSize, "small GameMessageWithActorPacket should use payload size");
    BAHAMUT_REQUIRE(small->payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset] == 0x03, "small GameMessageWithActorPacket should write params");
    BAHAMUT_REQUIRE(ReadUInt32At(small->payload, bahamut::protocol::map::kGameMessageWithActorSmallParamFooterOffset) == bahamut::protocol::map::kGameMessageWithActorSmallParamFooterValue, "small GameMessageWithActorPacket should write footer");
    BAHAMUT_REQUIRE(HasOpcode(*medium, bahamut::protocol::MapServerOpcode::GameMessageWithActor3), "medium GameMessageWithActorPacket should use third opcode");
    BAHAMUT_REQUIRE(medium->payload.size() == bahamut::protocol::map::kGameMessageWithActor3PayloadSize, "medium GameMessageWithActorPacket should use payload size");
    BAHAMUT_REQUIRE(medium->payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 8] == bahamut::protocol::game::support::LUA_PARAM_END, "medium GameMessageWithActorPacket should preserve Lua params");
    BAHAMUT_REQUIRE(HasOpcode(*large, bahamut::protocol::MapServerOpcode::GameMessageWithActor4), "large GameMessageWithActorPacket should use fourth opcode");
    BAHAMUT_REQUIRE(large->payload.size() == bahamut::protocol::map::kGameMessageWithActor4PayloadSize, "large GameMessageWithActorPacket should use payload size");
    BAHAMUT_REQUIRE(large->payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 16] == bahamut::protocol::game::support::LUA_PARAM_END, "large GameMessageWithActorPacket should preserve Lua params");
    BAHAMUT_REQUIRE(HasOpcode(*largest, bahamut::protocol::MapServerOpcode::GameMessageWithActor5), "largest GameMessageWithActorPacket should use fifth opcode");
    BAHAMUT_REQUIRE(largest->payload.size() == bahamut::protocol::map::kGameMessageWithActor5PayloadSize, "largest GameMessageWithActorPacket should use payload size");
    BAHAMUT_REQUIRE(largest->payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 63] == bahamut::protocol::game::support::LUA_PARAM_END, "largest GameMessageWithActorPacket should preserve Lua params");
}

TEST_CASE("Game message with actor packet rejects oversized params", "[common][chat-packet]")
{
    std::vector<std::uint8_t> params(65, 0x05);
    params.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageWithActorPacket(
            0x300,
            0x100,
            0x200,
            25061,
            29,
            params);

    BAHAMUT_REQUIRE(!packet.has_value(), "GameMessageWithActorPacket should reject oversized params");
}

TEST_CASE("Game message custom sender packet builds its shape", "[common][chat-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageCustomSenderPacket(
            0x300,
            0x200,
            25075,
            "custom",
            32,
            {},
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "GameMessageCustomSenderPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "GameMessageCustomSenderPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x48, "GameMessageCustomSenderPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x300, "GameMessageCustomSenderPacket should preserve packet source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::GameMessageCustomSender1), "GameMessageCustomSenderPacket should use no-param opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "GameMessageCustomSenderPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kGameMessageCustomSender1PayloadSize, "GameMessageCustomSenderPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(roundTrip->payload, bahamut::protocol::map::kGameMessageCustomSenderTextOwnerOffset) == 0x200, "GameMessageCustomSenderPacket should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageCustomSenderTextIdOffset) == 25075, "GameMessageCustomSenderPacket should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageCustomSenderLogOffset) == 32, "GameMessageCustomSenderPacket should write log id");
    BAHAMUT_REQUIRE(roundTrip->payload[bahamut::protocol::map::kGameMessageCustomSenderSenderOffset] == 'c', "GameMessageCustomSenderPacket should write sender");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, bahamut::protocol::map::kGameMessageCustomSenderSenderOffset + 6), "GameMessageCustomSenderPacket should zero unused sender tail");
}

TEST_CASE("Game message custom sender packet selects its parameter opcodes", "[common][chat-packet]")
{
    constexpr std::string_view maxSender = "12345678901234567890123456789012";
    const std::size_t          luaParamsOffset =
        bahamut::protocol::map::kGameMessageCustomSenderSenderOffset + bahamut::protocol::map::kGameMessageCustomSenderSize;
    const std::vector<std::uint8_t> smallParams = {
        0x03,
        bahamut::protocol::game::support::LUA_PARAM_END
    };
    std::vector<std::uint8_t> mediumParams(9, 0x05);
    mediumParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largeParams(17, 0x05);
    largeParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largestParams(64, 0x05);
    largestParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> small =
        bahamut::protocol::map::BuildGameMessageCustomSenderPacket(
            0x300,
            0x200,
            25075,
            maxSender,
            32,
            smallParams);
    std::optional<bahamut::protocol::SubPacket> medium =
        bahamut::protocol::map::BuildGameMessageCustomSenderPacket(
            0x300,
            0x200,
            25075,
            maxSender,
            32,
            mediumParams);
    std::optional<bahamut::protocol::SubPacket> large =
        bahamut::protocol::map::BuildGameMessageCustomSenderPacket(
            0x300,
            0x200,
            25075,
            maxSender,
            32,
            largeParams);
    std::optional<bahamut::protocol::SubPacket> largest =
        bahamut::protocol::map::BuildGameMessageCustomSenderPacket(
            0x300,
            0x200,
            25075,
            maxSender,
            32,
            largestParams);

    BAHAMUT_REQUIRE(small.has_value(), "small GameMessageCustomSenderPacket should build");
    BAHAMUT_REQUIRE(medium.has_value(), "medium GameMessageCustomSenderPacket should build");
    BAHAMUT_REQUIRE(large.has_value(), "large GameMessageCustomSenderPacket should build");
    BAHAMUT_REQUIRE(largest.has_value(), "largest GameMessageCustomSenderPacket should build");

    // The client reads the sender to its NUL, so a long name is cut to 31 bytes.
    BAHAMUT_REQUIRE(small->payload[luaParamsOffset - 2] == '1', "GameMessageCustomSenderPacket should keep 31 sender bytes");
    BAHAMUT_REQUIRE(small->payload[luaParamsOffset - 1] == 0, "GameMessageCustomSenderPacket should terminate the sender");
    BAHAMUT_REQUIRE(HasOpcode(*small, bahamut::protocol::MapServerOpcode::GameMessageCustomSender2), "small GameMessageCustomSenderPacket should use second opcode");
    BAHAMUT_REQUIRE(small->payload.size() == bahamut::protocol::map::kGameMessageCustomSender2PayloadSize, "small GameMessageCustomSenderPacket should use payload size");
    BAHAMUT_REQUIRE(small->payload[luaParamsOffset] == 0x03, "small GameMessageCustomSenderPacket should write params after sender");
    BAHAMUT_REQUIRE(ReadUInt32At(small->payload, bahamut::protocol::map::kGameMessageCustomSenderSmallParamFooterOffset) == bahamut::protocol::map::kGameMessageCustomSenderSmallParamFooterValue, "small GameMessageCustomSenderPacket should write footer");
    BAHAMUT_REQUIRE(HasOpcode(*medium, bahamut::protocol::MapServerOpcode::GameMessageCustomSender3), "medium GameMessageCustomSenderPacket should use third opcode");
    BAHAMUT_REQUIRE(medium->payload.size() == bahamut::protocol::map::kGameMessageCustomSender3PayloadSize, "medium GameMessageCustomSenderPacket should use payload size");
    BAHAMUT_REQUIRE(medium->payload[luaParamsOffset + 8] == bahamut::protocol::game::support::LUA_PARAM_END, "medium GameMessageCustomSenderPacket should preserve Lua params");
    BAHAMUT_REQUIRE(HasOpcode(*large, bahamut::protocol::MapServerOpcode::GameMessageCustomSender4), "large GameMessageCustomSenderPacket should use fourth opcode");
    BAHAMUT_REQUIRE(large->payload.size() == bahamut::protocol::map::kGameMessageCustomSender4PayloadSize, "large GameMessageCustomSenderPacket should use payload size");
    BAHAMUT_REQUIRE(large->payload[luaParamsOffset + 16] == bahamut::protocol::game::support::LUA_PARAM_END, "large GameMessageCustomSenderPacket should preserve Lua params");
    BAHAMUT_REQUIRE(HasOpcode(*largest, bahamut::protocol::MapServerOpcode::GameMessageCustomSender5), "largest GameMessageCustomSenderPacket should use fifth opcode");
    BAHAMUT_REQUIRE(largest->payload.size() == bahamut::protocol::map::kGameMessageCustomSender5PayloadSize, "largest GameMessageCustomSenderPacket should use payload size");
    BAHAMUT_REQUIRE(largest->payload[luaParamsOffset + 63] == bahamut::protocol::game::support::LUA_PARAM_END, "largest GameMessageCustomSenderPacket should preserve Lua params");
}

TEST_CASE("Game message custom sender packet starts params after the sender field", "[common][chat-packet]")
{
    const std::vector<std::uint8_t> params = { 0x03, bahamut::protocol::game::support::LUA_PARAM_END };

    const std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageCustomSenderPacket(0x300, 0x200, 25075, "custom", 32, params);

    BAHAMUT_REQUIRE(packet.has_value(), "short-sender GameMessageCustomSenderPacket should build");
    constexpr std::size_t kSenderEnd = 0x08 + 6;
    constexpr std::size_t kParams    = 0x28;
    BAHAMUT_REQUIRE(std::all_of(packet->payload.begin() + kSenderEnd, packet->payload.begin() + kParams, [](std::uint8_t value)
                                {
                                    return value == 0;
                                }),
                    "GameMessageCustomSenderPacket should zero-fill the sender field");
    BAHAMUT_REQUIRE(packet->payload[kParams] == 0x03, "GameMessageCustomSenderPacket should start params at 0x28");
    BAHAMUT_REQUIRE(packet->payload[kParams + 1] == bahamut::protocol::game::support::LUA_PARAM_END, "GameMessageCustomSenderPacket should end params after the value");
}

TEST_CASE("Game message custom sender packet rejects oversized params", "[common][chat-packet]")
{
    constexpr std::string_view maxSender = "12345678901234567890123456789012";
    std::vector<std::uint8_t>  params(65, 0x05);
    params.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageCustomSenderPacket(
            0x300,
            0x200,
            25075,
            maxSender,
            32,
            params);

    BAHAMUT_REQUIRE(!packet.has_value(), "GameMessageCustomSenderPacket should reject oversized params");
}

TEST_CASE("Game message display-id sender packet builds its shape", "[common][chat-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageDisplayIdSenderPacket(
            0x300,
            0x200,
            25071,
            12345,
            32,
            {},
            1234);
    BAHAMUT_REQUIRE(packet.has_value(), "GameMessageDisplayIdSenderPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "GameMessageDisplayIdSenderPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x30, "GameMessageDisplayIdSenderPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x300, "GameMessageDisplayIdSenderPacket should preserve packet source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender1), "GameMessageDisplayIdSenderPacket should use no-param opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "GameMessageDisplayIdSenderPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kGameMessageDisplayIdSender1PayloadSize, "GameMessageDisplayIdSenderPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(roundTrip->payload, bahamut::protocol::map::kGameMessageDisplayIdSenderDisplayIdOffset) == 12345, "GameMessageDisplayIdSenderPacket should write sender display id");
    BAHAMUT_REQUIRE(ReadUInt32At(roundTrip->payload, bahamut::protocol::map::kGameMessageDisplayIdSenderTextOwnerOffset) == 0x200, "GameMessageDisplayIdSenderPacket should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageDisplayIdSenderTextIdOffset) == 25071, "GameMessageDisplayIdSenderPacket should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(roundTrip->payload, bahamut::protocol::map::kGameMessageDisplayIdSenderLogOffset) == 32, "GameMessageDisplayIdSenderPacket should write log id");
}

TEST_CASE("Game message display-id sender packet selects its parameter opcodes", "[common][chat-packet]")
{
    const std::vector<std::uint8_t> smallParams = {
        0x03,
        bahamut::protocol::game::support::LUA_PARAM_END
    };
    std::vector<std::uint8_t> mediumParams(9, 0x05);
    mediumParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largeParams(17, 0x05);
    largeParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largestParams(52, 0x05);
    largestParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> small =
        bahamut::protocol::map::BuildGameMessageDisplayIdSenderPacket(
            0x300,
            0x200,
            25071,
            12345,
            32,
            smallParams);
    std::optional<bahamut::protocol::SubPacket> medium =
        bahamut::protocol::map::BuildGameMessageDisplayIdSenderPacket(
            0x300,
            0x200,
            25071,
            12345,
            32,
            mediumParams);
    std::optional<bahamut::protocol::SubPacket> large =
        bahamut::protocol::map::BuildGameMessageDisplayIdSenderPacket(
            0x300,
            0x200,
            25071,
            12345,
            32,
            largeParams);
    std::optional<bahamut::protocol::SubPacket> largest =
        bahamut::protocol::map::BuildGameMessageDisplayIdSenderPacket(
            0x300,
            0x200,
            25071,
            12345,
            32,
            largestParams);

    BAHAMUT_REQUIRE(small.has_value(), "small GameMessageDisplayIdSenderPacket should build");
    BAHAMUT_REQUIRE(medium.has_value(), "medium GameMessageDisplayIdSenderPacket should build");
    BAHAMUT_REQUIRE(large.has_value(), "large GameMessageDisplayIdSenderPacket should build");
    BAHAMUT_REQUIRE(largest.has_value(), "largest GameMessageDisplayIdSenderPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*small, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender2), "small GameMessageDisplayIdSenderPacket should use second opcode");
    BAHAMUT_REQUIRE(small->payload.size() == bahamut::protocol::map::kGameMessageDisplayIdSender2PayloadSize, "small GameMessageDisplayIdSenderPacket should use payload size");
    BAHAMUT_REQUIRE(small->payload[bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset] == 0x03, "small GameMessageDisplayIdSenderPacket should write params");
    BAHAMUT_REQUIRE(ReadUInt32At(small->payload, bahamut::protocol::map::kGameMessageDisplayIdSenderSmallParamFooterOffset) == bahamut::protocol::map::kGameMessageDisplayIdSenderSmallParamFooterValue, "small GameMessageDisplayIdSenderPacket should write footer");
    BAHAMUT_REQUIRE(HasOpcode(*medium, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender3), "medium GameMessageDisplayIdSenderPacket should use third opcode");
    BAHAMUT_REQUIRE(medium->payload.size() == bahamut::protocol::map::kGameMessageDisplayIdSender3PayloadSize, "medium GameMessageDisplayIdSenderPacket should use payload size");
    BAHAMUT_REQUIRE(medium->payload[bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset + 8] == bahamut::protocol::game::support::LUA_PARAM_END, "medium GameMessageDisplayIdSenderPacket should preserve Lua params");
    BAHAMUT_REQUIRE(HasOpcode(*large, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender4), "large GameMessageDisplayIdSenderPacket should use fourth opcode");
    BAHAMUT_REQUIRE(large->payload.size() == bahamut::protocol::map::kGameMessageDisplayIdSender4PayloadSize, "large GameMessageDisplayIdSenderPacket should use payload size");
    BAHAMUT_REQUIRE(large->payload[bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset + 16] == bahamut::protocol::game::support::LUA_PARAM_END, "large GameMessageDisplayIdSenderPacket should preserve Lua params");
    BAHAMUT_REQUIRE(HasOpcode(*largest, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender5), "largest GameMessageDisplayIdSenderPacket should use fifth opcode");
    BAHAMUT_REQUIRE(largest->payload.size() == bahamut::protocol::map::kGameMessageDisplayIdSender5PayloadSize, "largest GameMessageDisplayIdSenderPacket should use payload size");
    BAHAMUT_REQUIRE(largest->payload[bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset + 51] == bahamut::protocol::game::support::LUA_PARAM_END, "largest GameMessageDisplayIdSenderPacket should preserve Lua params");
}

TEST_CASE("Game message display-id sender packet holds a 0x40-byte parameter list", "[common][chat-packet]")
{
    std::vector<std::uint8_t> params(0x40, 0x05);
    params.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    const std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageDisplayIdSenderPacket(0x300, 0x200, 25071, 12345, 32, params);

    BAHAMUT_REQUIRE(packet.has_value(), "a 0x40-byte GameMessageDisplayIdSenderPacket list should build");
    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender5), "a 0x40-byte list should use the fifth opcode");
    // The client copies 0x40 bytes from 0x0C.
    BAHAMUT_REQUIRE(packet->payload.size() == 0x50, "GameMessageDisplayIdSender5 should cover the copied span");
    BAHAMUT_REQUIRE(packet->payload[0x0C + 0x3F] == bahamut::protocol::game::support::LUA_PARAM_END, "GameMessageDisplayIdSender5 should keep the whole list");
}

TEST_CASE("Game message display-id sender packet rejects oversized params", "[common][chat-packet]")
{
    std::vector<std::uint8_t> params(0x41, 0x05);
    params.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageDisplayIdSenderPacket(
            0x300,
            0x200,
            25071,
            12345,
            32,
            params);

    BAHAMUT_REQUIRE(!packet.has_value(), "GameMessageDisplayIdSenderPacket should reject oversized params");
}

TEST_CASE("Game message without actor packet selects its parameter opcodes", "[common][chat-packet]")
{
    const std::vector<std::uint8_t> smallParams = {
        0x03,
        bahamut::protocol::game::support::LUA_PARAM_END
    };
    std::vector<std::uint8_t> mediumParams(9, 0x05);
    mediumParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largeParams(17, 0x05);
    largeParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;
    std::vector<std::uint8_t> largestParams(33, 0x05);
    largestParams.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> small =
        bahamut::protocol::map::BuildGameMessageWithoutActorPacket(
            0x100,
            0x200,
            25061,
            29,
            smallParams);
    std::optional<bahamut::protocol::SubPacket> medium =
        bahamut::protocol::map::BuildGameMessageWithoutActorPacket(
            0x100,
            0x200,
            25061,
            29,
            mediumParams);
    std::optional<bahamut::protocol::SubPacket> large =
        bahamut::protocol::map::BuildGameMessageWithoutActorPacket(
            0x100,
            0x200,
            25061,
            29,
            largeParams);
    std::optional<bahamut::protocol::SubPacket> largest =
        bahamut::protocol::map::BuildGameMessageWithoutActorPacket(
            0x100,
            0x200,
            25061,
            29,
            largestParams);

    BAHAMUT_REQUIRE(small.has_value(), "small GameMessageWithoutActorPacket should build");
    BAHAMUT_REQUIRE(medium.has_value(), "medium GameMessageWithoutActorPacket should build");
    BAHAMUT_REQUIRE(large.has_value(), "large GameMessageWithoutActorPacket should build");
    BAHAMUT_REQUIRE(largest.has_value(), "largest GameMessageWithoutActorPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*small, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2), "small GameMessageWithoutActorPacket should use second opcode");
    BAHAMUT_REQUIRE(small->payload.size() == bahamut::protocol::map::kGameMessageWithoutActor2PayloadSize, "small GameMessageWithoutActorPacket should use payload size");
    BAHAMUT_REQUIRE(small->payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset] == 0x03, "small GameMessageWithoutActorPacket should write params");
    BAHAMUT_REQUIRE(ReadUInt32At(small->payload, bahamut::protocol::map::kGameMessageWithoutActorSmallParamFooterOffset) == bahamut::protocol::map::kGameMessageWithoutActorSmallParamFooterValue, "small GameMessageWithoutActorPacket should write footer");
    BAHAMUT_REQUIRE(HasOpcode(*medium, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor3), "medium GameMessageWithoutActorPacket should use third opcode");
    BAHAMUT_REQUIRE(medium->payload.size() == bahamut::protocol::map::kGameMessageWithoutActor3PayloadSize, "medium GameMessageWithoutActorPacket should use payload size");
    BAHAMUT_REQUIRE(medium->payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset + 8] == bahamut::protocol::game::support::LUA_PARAM_END, "medium GameMessageWithoutActorPacket should not overwrite Lua params with footer");
    BAHAMUT_REQUIRE(HasOpcode(*large, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor4), "large GameMessageWithoutActorPacket should use fourth opcode");
    BAHAMUT_REQUIRE(large->payload.size() == bahamut::protocol::map::kGameMessageWithoutActor4PayloadSize, "large GameMessageWithoutActorPacket should use payload size");
    BAHAMUT_REQUIRE(large->payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset + 16] == bahamut::protocol::game::support::LUA_PARAM_END, "large GameMessageWithoutActorPacket should preserve Lua params");
    BAHAMUT_REQUIRE(HasOpcode(*largest, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor5), "largest GameMessageWithoutActorPacket should use fifth opcode");
    BAHAMUT_REQUIRE(largest->payload.size() == bahamut::protocol::map::kGameMessageWithoutActor5PayloadSize, "largest GameMessageWithoutActorPacket should use payload size");
    BAHAMUT_REQUIRE(largest->payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset + 32] == bahamut::protocol::game::support::LUA_PARAM_END, "largest GameMessageWithoutActorPacket should preserve Lua params");
}

TEST_CASE("Game message without actor packet rejects oversized params", "[common][chat-packet]")
{
    std::vector<std::uint8_t> params(65, 0x05);
    params.back() = bahamut::protocol::game::support::LUA_PARAM_END;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGameMessageWithoutActorPacket(
            0x100,
            0x200,
            25061,
            29,
            params);

    BAHAMUT_REQUIRE(!packet.has_value(), "GameMessageWithoutActorPacket should reject oversized params");
}

} // namespace

TEST_CASE("Map chat preserves full control-bearing fields", "[common][chat][chat-packet]")
{
    // AT-COMP-007 and AT-CHAT-002: a static example, without external row meaning.
    const std::string         message = std::string(505, 'a') + "\x02\x2E\x04\x02\xF0\xCF\x03";
    std::vector<std::uint8_t> payload(bahamut::protocol::map::kChatMessagePrefixSize, 0);
    payload.insert(payload.end(), message.begin(), message.end());
    payload.push_back('z');
    const auto packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat), 0x100, payload);
    REQUIRE(packet.has_value());
    const auto parsed = bahamut::protocol::map::ParseChatMessagePacket(*packet);
    REQUIRE(parsed.Succeeded());
    CHECK(parsed.packet->message == message);
}

TEST_CASE("Tell fields stop at NUL or their fixed bounds", "[common][tell][chat-packet]")
{
    using namespace bahamut::protocol;
    const std::string         target(32, 'n');
    const std::string         message = std::string(505, 'a') + "\x02\x2E\x04\x02\xF0\xCF\x03";
    std::vector<std::uint8_t> payload(target.begin(), target.end());
    payload.insert(payload.end(), message.begin(), message.end());
    payload.push_back('z');
    auto packet = MakeGameMessageSubPacket(static_cast<std::uint16_t>(WorldClientOpcode::Tell), 0x100, payload);
    REQUIRE(packet.has_value());
    auto parsed = world::ParseTellMessagePacket(*packet);
    REQUIRE(parsed.Succeeded());
    CHECK(parsed.packet->targetName == target);
    CHECK(parsed.packet->message == message);

    packet->payload[1]                          = 0;
    packet->payload[world::kTellTargetNameSize] = 0;
    parsed                                      = world::ParseTellMessagePacket(*packet);
    REQUIRE(parsed.Succeeded());
    CHECK(parsed.packet->targetName == "n");
    CHECK(parsed.packet->message.empty());

    packet->payload[0] = 0;
    CHECK(world::ParseTellMessagePacket(*packet).error == PacketParseError::InvalidPayload);
    packet->payload.resize(world::kTellTargetNameSize);
    CHECK(world::ParseTellMessagePacket(*packet).error == PacketParseError::Incomplete);
}
