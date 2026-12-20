#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x00c9_party_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x00c9_selected_group_chat.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

std::optional<bahamut::protocol::SubPacket> MakeRawPartyChatPacket(
    std::uint32_t                 sessionId,
    std::span<const std::uint8_t> payload)
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::PartyChat),
            sessionId,
            payload);
    if (packet.has_value())
    {
        packet->header.targetId        = sessionId;
        packet->gameMessage->timestamp = bahamut::protocol::world::kPartyChatSelector;
    }

    return packet;
}

std::vector<std::uint8_t> MakeObservedPartyChatPayload(
    std::uint32_t                                                                opaqueContext,
    std::span<const std::uint8_t>                                                message,
    std::array<std::uint8_t, bahamut::protocol::world::kPartyChatOpaqueTailSize> opaqueTail = { 0x80, 0xFF, 0x01, 0x02 })
{
    std::vector<std::uint8_t> messageField(
        bahamut::protocol::world::kPartyChatMessageTextSize,
        0);
    if (message.size() > messageField.size())
    {
        return {};
    }
    std::copy(message.begin(), message.end(), messageField.begin());

    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::world::kPartyChatPayloadSize);
    if (!payload.WriteUInt32(opaqueContext) ||
        !payload.WriteBytes(messageField) ||
        !payload.WriteBytes(opaqueTail))
    {
        return {};
    }

    return payload.Data();
}

std::optional<bahamut::protocol::SubPacket> MakePartyChatPacket(
    std::uint32_t    sessionId,
    std::uint32_t    opaqueContext,
    std::string_view message)
{
    const std::vector<std::uint8_t> messageBytes(message.begin(), message.end());
    const std::vector<std::uint8_t> payload =
        MakeObservedPartyChatPayload(opaqueContext, messageBytes);
    if (payload.empty())
    {
        return std::nullopt;
    }

    return MakeRawPartyChatPacket(sessionId, payload);
}

TEST_CASE("Party chat message packet parses the observed shape", "[common][party-chat-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        MakePartyChatPacket(0x4200, 0xA1B2C3D4, "hello party");
    BAHAMUT_REQUIRE(packet.has_value(), "party chat packet should build");

    const bahamut::protocol::world::PartyChatMessagePacketParseResult parsed =
        bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);
    const auto serialized = bahamut::protocol::SerializeSubPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "observed party chat shape should parse");
    BAHAMUT_REQUIRE((serialized.has_value() && serialized->size() == 0x228 && packet->payload.size() == 0x208 && packet->payload.size() + 8 == 0x210), "client selected-group chat should have exact retail subpacket and application sizes");
    BAHAMUT_REQUIRE(parsed.packet->selectedGroupEntryToken == 0xA1B2C3D4, "party chat parser should preserve the selected Group entry token");
    BAHAMUT_REQUIRE(parsed.packet->message == "hello party", "party chat parser should preserve message bytes");
    BAHAMUT_REQUIRE((parsed.packet->opaqueTail == std::array<std::uint8_t, bahamut::protocol::world::kPartyChatOpaqueTailSize>{ 0x80, 0xFF, 0x01, 0x02 }), "party chat parser should preserve the opaque tail");
}

TEST_CASE("Party chat message packet preserves UTF-8", "[common][party-chat-packet]")
{
    const std::string                           utf8 = "h\xC3\xA9llo";
    std::optional<bahamut::protocol::SubPacket> packet =
        MakePartyChatPacket(0x4200, 0x10203040, utf8);
    BAHAMUT_REQUIRE(packet.has_value(), "UTF-8 party chat packet should build");

    const bahamut::protocol::world::PartyChatMessagePacketParseResult parsed =
        bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "observed UTF-8 shape should parse");
    BAHAMUT_REQUIRE(parsed.packet->message == utf8, "party chat parser should preserve UTF-8 bytes");
}

TEST_CASE("Party chat message packet rejects the wrong opcode", "[common][party-chat-packet]")
{
    const std::vector<std::uint8_t> payload =
        MakeObservedPartyChatPayload(0x10203040, std::vector<std::uint8_t>{ 'x' });
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            0x4200,
            payload);
    BAHAMUT_REQUIRE(packet.has_value(), "wrong-opcode packet should build");

    const bahamut::protocol::world::PartyChatMessagePacketParseResult parsed =
        bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "wrong opcode should not parse as party chat");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidOpcode, "wrong opcode should report InvalidOpcode");
}

TEST_CASE("Party chat message packet rejects unobserved sizes", "[common][party-chat-packet]")
{
    std::vector<std::uint8_t> shortPayload(
        bahamut::protocol::world::kPartyChatPayloadSize - 1,
        0);
    std::vector<std::uint8_t> longPayload(
        bahamut::protocol::world::kPartyChatPayloadSize + 1,
        0);
    std::optional<bahamut::protocol::SubPacket> shortPacket =
        MakeRawPartyChatPacket(0x4200, shortPayload);
    std::optional<bahamut::protocol::SubPacket> longPacket =
        MakeRawPartyChatPacket(0x4200, longPayload);
    BAHAMUT_REQUIRE((shortPacket.has_value() && longPacket.has_value()), "unobserved-size packets should build");

    const auto shortResult =
        bahamut::protocol::world::ParsePartyChatMessagePacket(*shortPacket);
    const auto longResult =
        bahamut::protocol::world::ParsePartyChatMessagePacket(*longPacket);

    BAHAMUT_REQUIRE((!shortResult.Succeeded() && !longResult.Succeeded()), "unobserved party chat sizes should be rejected");
    BAHAMUT_REQUIRE((shortResult.error == bahamut::protocol::PacketParseError::InvalidPayload && longResult.error == bahamut::protocol::PacketParseError::InvalidPayload), "unobserved sizes should report InvalidPayload");
}

TEST_CASE("Party chat message packet accepts a full field", "[common][party-chat-packet]")
{
    std::vector<std::uint8_t> payload =
        MakeObservedPartyChatPayload(0x10203040, {});
    std::fill_n(
        payload.begin() + sizeof(std::uint32_t),
        bahamut::protocol::world::kPartyChatMessageTextSize,
        static_cast<std::uint8_t>('a'));
    std::optional<bahamut::protocol::SubPacket> packet =
        MakeRawPartyChatPacket(0x4200, payload);
    BAHAMUT_REQUIRE(packet.has_value(), "unterminated packet should build");

    const auto parsed = bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "full party chat field without NUL should parse");
    BAHAMUT_REQUIRE(parsed.packet->message == std::string(512, 'a'), "full party chat should preserve all 512 content bytes");
    BAHAMUT_REQUIRE(parsed.packet->opaqueTail[0] == 0x80, "the opaque tail must stay outside the message");
}

TEST_CASE("Party chat message packet accepts the observed length", "[common][party-chat-packet]")
{
    const std::string message(
        92,
        'a');
    std::optional<bahamut::protocol::SubPacket> packet =
        MakePartyChatPacket(0x4200, 0x10203040, message);
    BAHAMUT_REQUIRE(packet.has_value(), "observed-length packet should build");

    const auto parsed = bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "observed c2s message length should parse");
    BAHAMUT_REQUIRE(parsed.packet->message == message, "observed-length field should preserve its bytes");
}

TEST_CASE("Party chat message packet stops at the first NUL", "[common][party-chat-packet]")
{
    std::vector<std::uint8_t> payload =
        MakeObservedPartyChatPayload(0x10203040, std::vector<std::uint8_t>{ 'x' });
    payload[sizeof(std::uint32_t) + 2] = static_cast<std::uint8_t>('y');
    std::optional<bahamut::protocol::SubPacket> packet =
        MakeRawPartyChatPacket(0x4200, payload);
    BAHAMUT_REQUIRE(packet.has_value(), "nonzero-padding packet should build");

    const auto parsed = bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "bytes beyond NUL are outside the message");
    BAHAMUT_REQUIRE(parsed.packet->message == "x", "message should stop at its first NUL");
}

TEST_CASE("Party chat message packet requires the observed constants", "[common][party-chat-packet]")
{
    const std::vector<std::uint8_t> payload =
        MakeObservedPartyChatPayload(0x10203040, std::vector<std::uint8_t>{ 'x' });
    std::optional<bahamut::protocol::SubPacket> packet =
        MakeRawPartyChatPacket(0x4200, payload);
    BAHAMUT_REQUIRE(packet.has_value(), "constant-mismatch packet should build");

    packet->gameMessage->timestamp = bahamut::protocol::world::kPartyChatSelector + 1;
    const auto selectorResult =
        bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);
    packet->gameMessage->timestamp = bahamut::protocol::world::kPartyChatSelector;
    packet->gameMessage->unknown5  = 1;
    const auto reservedResult =
        bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);

    BAHAMUT_REQUIRE((!selectorResult.Succeeded() && !reservedResult.Succeeded()), "unexpected party chat constants should be rejected");
    BAHAMUT_REQUIRE((selectorResult.error == bahamut::protocol::PacketParseError::InvalidPayload && reservedResult.error == bahamut::protocol::PacketParseError::InvalidPayload), "constant mismatches should report InvalidPayload");
}

TEST_CASE("Party chat message packet accepts empty and maximum text", "[common][party-chat-packet]")
{
    const auto emptyPacket   = MakePartyChatPacket(0x4200, 0x10203040, "");
    const auto maximumPacket = MakePartyChatPacket(
        0x4200,
        0x10203040,
        std::string(bahamut::protocol::world::kPartyChatMessageTextSize - 1, 'm'));
    BAHAMUT_REQUIRE((emptyPacket.has_value() && maximumPacket.has_value()), "empty and maximum party chat fixtures should build");

    const auto empty   = bahamut::protocol::world::ParsePartyChatMessagePacket(*emptyPacket);
    const auto maximum = bahamut::protocol::world::ParsePartyChatMessagePacket(*maximumPacket);
    BAHAMUT_REQUIRE((empty.Succeeded() && empty.packet->message.empty()), "empty selected-group chat should be accepted");
    BAHAMUT_REQUIRE((maximum.Succeeded() && maximum.packet->message.size() == 511), "selected-group chat should accept 511 bytes plus NUL");
}

TEST_CASE("Party chat message packet preserves fixed controls", "[common][party-chat-packet]")
{
    // Static literal examples from xivl-client-structs:
    // manifests/autotranslate_wire_format_study.json:AT-COMP-007, AT-CHAT-002.
    const std::vector<std::uint8_t> message = {
        'a', 0x02, 0x2E, 0x04, 0x02, 0xF0, 0xCF, 0x03, 'b', 0x02, 0x2E, 0x04, 0x02, 0xF1, 0x01, 0x03, 'c'
    };
    const auto packet = MakeRawPartyChatPacket(
        0x4200,
        MakeObservedPartyChatPayload(0x10203040, message));
    BAHAMUT_REQUIRE(packet.has_value(), "fixed-control fixture should build");
    const auto parsed = bahamut::protocol::world::ParsePartyChatMessagePacket(*packet);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "control payloads need not be UTF-8");
    BAHAMUT_REQUIRE(parsed.packet->message == std::string(message.begin(), message.end()), "fixed controls and surrounding literals should remain unchanged");
}

TEST_CASE("Selected group chat server packet uses retail framing", "[common][party-chat-packet]")
{
    constexpr std::uint32_t kEntryToken = 0xA1B2C3D4;
    const auto              packet      = bahamut::protocol::world::BuildSelectedGroupChatMessagePacket(
        kEntryToken, "Sender", "hello party");
    BAHAMUT_REQUIRE(packet.has_value(), "selected-group server packet should build");

    const auto bytes     = bahamut::protocol::SerializeSubPacket(*packet);
    const auto reference = bahamut::protocol::map::BuildSendMessagePacket(
        0x4200, 3, "Sender", "hello party");
    BAHAMUT_REQUIRE((bytes.has_value() && reference.has_value()), "retail and generic-message packets should serialize");

    const auto read32 = [&bytes](std::size_t offset)
    {
        return static_cast<std::uint32_t>((*bytes)[offset]) |
               (static_cast<std::uint32_t>((*bytes)[offset + 1]) << 8) |
               (static_cast<std::uint32_t>((*bytes)[offset + 2]) << 16) |
               (static_cast<std::uint32_t>((*bytes)[offset + 3]) << 24);
    };

    BAHAMUT_REQUIRE((bytes->size() == 0x248 && packet->payload.size() == 0x228 && packet->payload.size() + 8 == 0x230), "server selected-group chat should have exact retail sizes");
    BAHAMUT_REQUIRE((packet->gameMessage->timestamp == 10 && packet->gameMessage->unknown6 == 0), "server selected-group chat should preserve selector and reserved words");
    BAHAMUT_REQUIRE(read32(0x20) == kEntryToken, "server selected-group chat should place the recipient token at application +0x08");
    BAHAMUT_REQUIRE((packet->payload[0x04] == 'S' && packet->payload[0x24] == 'h'), "server selected-group chat should use the retail sender and message offsets");
    BAHAMUT_REQUIRE(std::all_of(packet->payload.end() - 4, packet->payload.end(), [](std::uint8_t byte)
                                {
                                    return byte == 0;
                                }),
                    "server selected-group chat should preserve the observed zero tail");
    BAHAMUT_REQUIRE((packet->gameMessage->opcode == 0x00C9 && reference->gameMessage->opcode == 0x0003), "retail selected-group chat must remain distinct from the 0x0003 message relay");
}

TEST_CASE("Selected group chat server packet preserves bounded bytes", "[common][party-chat-packet]")
{
    const std::string message       = std::string(505, 'a') + "\x02\x2E\x04\x02\xF0\xCF\x03";
    const auto        maximumPacket = bahamut::protocol::world::BuildSelectedGroupChatMessagePacket(
        0x10203040, "Sender", std::string(512, 'm'));
    const auto packet = bahamut::protocol::world::BuildSelectedGroupChatMessagePacket(
        0x10203040, "Sender", message);
    BAHAMUT_REQUIRE((packet.has_value() && maximumPacket.has_value()), "full fields and extended controls should build");

    const auto messageBegin = packet->payload.begin() + 0x24;
    BAHAMUT_REQUIRE(std::equal(message.begin(), message.end(), messageBegin, [](char expected, std::uint8_t actual)
                               {
                                   return static_cast<std::uint8_t>(expected) == actual;
                               }),
                    "a complete control at the 512-byte boundary should survive");
    BAHAMUT_REQUIRE(maximumPacket->payload[0x24 + 511] == 'm', "all 512 content bytes should survive");
    BAHAMUT_REQUIRE(packet->payload[0x224] == 0, "message bytes must not overwrite the tail");
    BAHAMUT_REQUIRE(!bahamut::protocol::world::BuildSelectedGroupChatMessagePacket(0x10203040, "Sender", std::string(513, 'm')).has_value(), "oversized opaque messages should be refused without splitting controls");
    BAHAMUT_REQUIRE(!bahamut::protocol::world::BuildSelectedGroupChatMessagePacket(0x10203040, "Sender", std::string("a\0b", 3)).has_value(), "relay input should contain only the prefix before NUL");
}

} // namespace
