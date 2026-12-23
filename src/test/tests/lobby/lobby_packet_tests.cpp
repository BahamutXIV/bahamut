#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "packets/c2s/0x0004_select_character.h"
#include "packets/c2s/0x0005_session.h"
#include "packets/c2s/0x000b_character_modify.h"
#include "packets/secure_handshake_packet.h"
#include "packets/support/chara_info.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

void WritePaddedAscii(std::span<std::uint8_t> destination, std::string_view value)
{
    for (std::size_t index = 0; index < value.size() && index < destination.size(); ++index)
    {
        destination[index] = static_cast<std::uint8_t>(value[index]);
    }
}

std::optional<std::uint8_t> DecodeBase64Value(char character)
{
    if (character >= 'A' && character <= 'Z')
    {
        return static_cast<std::uint8_t>(character - 'A');
    }

    if (character >= 'a' && character <= 'z')
    {
        return static_cast<std::uint8_t>(character - 'a' + 26);
    }

    if (character >= '0' && character <= '9')
    {
        return static_cast<std::uint8_t>(character - '0' + 52);
    }

    if (character == '+' || character == '-')
    {
        return 62;
    }

    if (character == '/' || character == '_')
    {
        return 63;
    }

    return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> DecodeUrlSafeBase64ForTest(std::string_view encoded)
{
    if (encoded.empty() || encoded.size() % 4 != 0)
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> decoded;
    decoded.reserve((encoded.size() / 4) * 3);
    for (std::size_t index = 0; index < encoded.size(); index += 4)
    {
        std::array<std::uint8_t, 4> values       = {};
        std::size_t                 paddingCount = 0;
        for (std::size_t quartetIndex = 0; quartetIndex < values.size(); ++quartetIndex)
        {
            char character = encoded[index + quartetIndex];
            if (character == '=')
            {
                ++paddingCount;
                continue;
            }

            std::optional<std::uint8_t> value = DecodeBase64Value(character);
            if (!value.has_value())
            {
                return std::nullopt;
            }

            values[quartetIndex] = *value;
        }

        std::uint32_t bits = (static_cast<std::uint32_t>(values[0]) << 18) | (static_cast<std::uint32_t>(values[1]) << 12) | (static_cast<std::uint32_t>(values[2]) << 6) | static_cast<std::uint32_t>(values[3]);

        decoded.push_back(static_cast<std::uint8_t>((bits >> 16) & 0xFF));
        if (paddingCount < 2)
        {
            decoded.push_back(static_cast<std::uint8_t>((bits >> 8) & 0xFF));
        }

        if (paddingCount == 0)
        {
            decoded.push_back(static_cast<std::uint8_t>(bits & 0xFF));
        }
    }

    return decoded;
}

std::uint32_t PackFaceInfoForTest(
    const bahamut::protocol::lobby::CharaInfoAppearance& appearance)
{
    return (static_cast<std::uint32_t>(appearance.characteristics) & 0x1F) | ((static_cast<std::uint32_t>(appearance.characteristicsColor) & 0x07) << 5) | ((static_cast<std::uint32_t>(appearance.faceType) & 0x3F) << 8) | ((static_cast<std::uint32_t>(appearance.ears) & 0x03) << 14) | ((static_cast<std::uint32_t>(appearance.faceMouth) & 0x03) << 16) | ((static_cast<std::uint32_t>(appearance.faceFeatures) & 0x03) << 18) | ((static_cast<std::uint32_t>(appearance.faceNose) & 0x07) << 20) | ((static_cast<std::uint32_t>(appearance.faceEyeShape) & 0x07) << 23) | ((static_cast<std::uint32_t>(appearance.faceIrisSize) & 0x01) << 26) | ((static_cast<std::uint32_t>(appearance.faceEyebrows) & 0x07) << 27);
}

std::uint32_t PackColorInfoForTest(
    const bahamut::protocol::lobby::CharaInfoAppearance& appearance)
{
    return (static_cast<std::uint32_t>(appearance.skinColor) & 0x3FFU) | ((static_cast<std::uint32_t>(appearance.hairColor) & 0x3FFU) << 10) | ((static_cast<std::uint32_t>(appearance.eyeColor) & 0x3FFU) << 20);
}

std::uint32_t PackHairInfoForTest(
    const bahamut::protocol::lobby::CharaInfoAppearance& appearance)
{
    return (static_cast<std::uint32_t>(appearance.hairHighlightColor) & 0x1FU) | ((static_cast<std::uint32_t>(appearance.hairVariation) & 0x1FU) << 5) | ((static_cast<std::uint32_t>(appearance.hairStyle) & 0x3FFFFFU) << 10);
}

std::optional<bahamut::protocol::SubPacket> MakeSessionSubPacket(
    std::string_view session,
    std::string_view version,
    std::uint64_t    sequence = 9)
{
    bahamut::protocol::ByteWriter writer(bahamut::protocol::lobby::kSessionPacketPayloadSize);
    if (!writer.WriteUInt64(sequence) || !writer.WriteUInt32(0) || !writer.WriteUInt32(0))
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> sessionBytes(bahamut::protocol::lobby::kSessionPacketTokenSize, 0);
    std::vector<std::uint8_t> versionBytes(bahamut::protocol::lobby::kSessionPacketVersionSize, 0);
    WritePaddedAscii(sessionBytes, session);
    WritePaddedAscii(versionBytes, version);

    if (!writer.WriteBytes(sessionBytes) || !writer.WriteBytes(versionBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Session),
        0,
        writer.Bytes());
}

std::vector<std::uint8_t> MakeSecurityHandshakeBytes(
    std::string_view ticketPhrase = "Test Ticket Phrase",
    std::uint32_t    clientNumber = 0x12345678)
{
    std::vector<std::uint8_t> bytes(
        bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize,
        0);
    bytes[4] = 0x88;
    bytes[5] = 0x02;

    constexpr std::size_t   kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    std::span<std::uint8_t> ticketBytes(
        bytes.data() + kTicketOffset,
        bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseSize);
    WritePaddedAscii(ticketBytes, ticketPhrase);

    constexpr std::size_t kClientNumberOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeClientNumberOffset;
    bytes[kClientNumberOffset]                = static_cast<std::uint8_t>(clientNumber & 0xFF);
    bytes[kClientNumberOffset + 1]            = static_cast<std::uint8_t>((clientNumber >> 8) & 0xFF);
    bytes[kClientNumberOffset + 2]            = static_cast<std::uint8_t>((clientNumber >> 16) & 0xFF);
    bytes[kClientNumberOffset + 3]            = static_cast<std::uint8_t>((clientNumber >> 24) & 0xFF);
    return bytes;
}

std::optional<bahamut::protocol::SubPacket> MakeSelectCharacterSubPacket(
    std::uint64_t sequence,
    std::uint32_t characterId,
    std::uint32_t unknownId,
    std::uint64_t ticket)
{
    bahamut::protocol::ByteWriter writer(bahamut::protocol::lobby::kSelectCharacterPacketPayloadSize);
    if (!writer.WriteUInt64(sequence) || !writer.WriteUInt32(characterId) || !writer.WriteUInt32(unknownId) || !writer.WriteUInt64(ticket))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacter),
        0,
        writer.Bytes());
}

std::optional<bahamut::protocol::SubPacket> MakeCharacterModifySubPacket(
    std::uint8_t     command,
    std::string_view name          = "Aldric Prime",
    std::string_view characterInfo = "encoded-appearance")
{
    bahamut::protocol::ByteWriter writer(
        bahamut::protocol::lobby::kCharacterModifyPacketPayloadSize);
    if (!writer.WriteUInt64(0x0102030405060708ULL) || !writer.WriteUInt32(0x100) || !writer.WriteUInt32(2) || !writer.WriteUInt8(3) || !writer.WriteUInt8(command) || !writer.WriteUInt16(9))
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> nameBytes(
        bahamut::protocol::lobby::kCharacterModifyPacketNameSize,
        0);
    std::vector<std::uint8_t> characterInfoBytes(
        bahamut::protocol::lobby::kCharacterModifyPacketInfoSize,
        0);
    WritePaddedAscii(nameBytes, name);
    WritePaddedAscii(characterInfoBytes, characterInfo);

    if (!writer.WriteBytes(nameBytes) || !writer.WriteBytes(characterInfoBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterModify),
        0,
        writer.Bytes());
}

TEST_CASE("Session packet parses its payload", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeSessionSubPacket("session-token", "1.23b", 0x1122334455667788);

    BAHAMUT_REQUIRE(subPacket.has_value(), "lobby session subpacket should build");

    bahamut::protocol::lobby::SessionPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSessionPacket(*subPacket);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "lobby session packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 0x1122334455667788, "lobby session packet should preserve sequence");
    BAHAMUT_REQUIRE(parsed.packet->session == "session-token", "lobby session packet should parse session token");
    BAHAMUT_REQUIRE(parsed.packet->version == "1.23b", "lobby session packet should parse client version");
}

TEST_CASE("Session packet trims leading and trailing nulls", "[lobby][lobby-packet]")
{
    bahamut::protocol::ByteWriter writer(bahamut::protocol::lobby::kSessionPacketPayloadSize);
    REQUIRE((writer.WriteUInt64(1) && writer.WriteUInt32(0) && writer.WriteUInt32(0)));

    std::vector<std::uint8_t> sessionBytes(bahamut::protocol::lobby::kSessionPacketTokenSize, 0);
    std::vector<std::uint8_t> versionBytes(bahamut::protocol::lobby::kSessionPacketVersionSize, 0);
    sessionBytes[1] = static_cast<std::uint8_t>('a');
    sessionBytes[2] = static_cast<std::uint8_t>('b');
    versionBytes[1] = static_cast<std::uint8_t>('v');

    REQUIRE((writer.WriteBytes(sessionBytes) && writer.WriteBytes(versionBytes)));

    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Session),
        0,
        writer.Bytes());

    BAHAMUT_REQUIRE(subPacket.has_value(), "null-trimmed lobby session subpacket should build");

    bahamut::protocol::lobby::SessionPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSessionPacket(*subPacket);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "null-trimmed lobby session packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->session == "ab", "lobby session packet should trim session nulls like");
    BAHAMUT_REQUIRE(parsed.packet->version == "v", "lobby session packet should trim version nulls like");
}

TEST_CASE("Session packet rejects the wrong opcode", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::GetCharacters),
        0,
        {});

    BAHAMUT_REQUIRE(subPacket.has_value(), "wrong lobby opcode subpacket should build");

    bahamut::protocol::lobby::SessionPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSessionPacket(*subPacket);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "lobby session parser should reject wrong opcode");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidOpcode, "lobby session parser should report invalid opcode");
}

TEST_CASE("Session packet rejects a short payload", "[lobby][lobby-packet]")
{
    std::vector<std::uint8_t>                   shortPayload(bahamut::protocol::lobby::kSessionPacketPayloadSize - 1, 0);
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Session),
        0,
        shortPayload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "short lobby session subpacket should build");

    bahamut::protocol::lobby::SessionPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSessionPacket(*subPacket);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "lobby session parser should reject short payload");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::Incomplete, "lobby session parser should report incomplete payload");
}

TEST_CASE("Session packet rejects non-ASCII strings", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeSessionSubPacket("session-token", "1.23b");

    BAHAMUT_REQUIRE(subPacket.has_value(), "non-ascii lobby session subpacket should build");

    subPacket->payload[0x10] = 0xFF;

    bahamut::protocol::lobby::SessionPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSessionPacket(*subPacket);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "lobby session parser should reject non-ascii string bytes");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "lobby session parser should report invalid payload for non-ascii");
}

TEST_CASE("Security handshake packet parses its envelope", "[lobby][lobby-packet]")
{
    std::vector<std::uint8_t> bytes =
        MakeSecurityHandshakeBytes("Ticket Phrase", 0x88776655);

    BAHAMUT_REQUIRE(bahamut::protocol::lobby::HasSecurityHandshakePacketSize(bytes), "security handshake should be detected by its size");

    bahamut::protocol::lobby::SecurityHandshakePacketParseResult parsed =
        bahamut::protocol::lobby::ParseSecurityHandshakePacket(bytes);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "security handshake should parse envelope");
    BAHAMUT_REQUIRE(parsed.bytesRead == bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize, "security handshake should consume the base packet size");
    BAHAMUT_REQUIRE(parsed.packet->header.packetSize == bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize, "security handshake should preserve base packet size");
    BAHAMUT_REQUIRE(parsed.packet->ticketPhrase == "Ticket Phrase", "security handshake should parse ticket phrase");
    BAHAMUT_REQUIRE(parsed.packet->clientNumber == 0x88776655, "security handshake should parse client number");
}

TEST_CASE("Security handshake packet preserves the fixed trim of the ticket", "[lobby][lobby-packet]")
{
    std::vector<std::uint8_t> bytes =
        MakeSecurityHandshakeBytes("Ticket", 0x01);
    constexpr std::size_t kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    bytes[kTicketOffset + 2]            = 0;
    bytes[kTicketOffset + 3]            = 'x';
    bytes[kTicketOffset + 4]            = 0;
    bytes[kTicketOffset + 5]            = 0;

    bahamut::protocol::lobby::SecurityHandshakePacketParseResult parsed =
        bahamut::protocol::lobby::ParseSecurityHandshakePacket(bytes);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "padded security handshake should parse");
    BAHAMUT_REQUIRE(parsed.packet->ticketPhrase.size() == 4, "security handshake should preserve embedded nulls after fixed trim");
    BAHAMUT_REQUIRE(parsed.packet->ticketPhrase[0] == 'T', "security handshake should preserve ticket marker");
    BAHAMUT_REQUIRE(parsed.packet->ticketPhrase[1] == 'i', "security handshake should preserve first ticket byte");
    BAHAMUT_REQUIRE(parsed.packet->ticketPhrase[2] == '\0', "security handshake should preserve embedded null");
    BAHAMUT_REQUIRE(parsed.packet->ticketPhrase[3] == 'x', "security handshake should preserve ticket tail");
}

TEST_CASE("Security handshake packet rejects a wrong base packet size", "[lobby][lobby-packet]")
{
    std::vector<std::uint8_t> bytes = MakeSecurityHandshakeBytes();
    bytes[4]                        = 0x87;
    bytes[5]                        = 0x02;

    bahamut::protocol::lobby::SecurityHandshakePacketParseResult parsed =
        bahamut::protocol::lobby::ParseSecurityHandshakePacket(bytes);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "security handshake should reject wrong packet size");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidSize, "security handshake should report invalid packet size");
}

TEST_CASE("Security handshake packet rejects a wrong ticket marker", "[lobby][lobby-packet]")
{
    std::vector<std::uint8_t> bytes         = MakeSecurityHandshakeBytes();
    constexpr std::size_t     kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    bytes[kTicketOffset]                    = 'X';

    bahamut::protocol::lobby::SecurityHandshakePacketParseResult parsed =
        bahamut::protocol::lobby::ParseSecurityHandshakePacket(bytes);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "security handshake should reject wrong marker");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "security handshake should report invalid payload for wrong marker");
}

TEST_CASE("Select character packet parses its payload", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeSelectCharacterSubPacket(0x1122334455667788, 100, 55, 0x8877665544332211);

    BAHAMUT_REQUIRE(subPacket.has_value(), "select character subpacket should build");

    bahamut::protocol::lobby::SelectCharacterPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSelectCharacterPacket(*subPacket);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "select character packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 0x1122334455667788, "select character packet should preserve sequence");
    BAHAMUT_REQUIRE(parsed.packet->characterId == 100, "select character packet should parse character id");
    BAHAMUT_REQUIRE(parsed.packet->unknownId == 55, "select character packet should preserve unknown id");
    BAHAMUT_REQUIRE(parsed.packet->ticket == 0x8877665544332211, "select character packet should parse ticket");
}

TEST_CASE("Select character packet rejects the wrong opcode", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Session),
        0,
        {});

    BAHAMUT_REQUIRE(subPacket.has_value(), "wrong select character opcode subpacket should build");

    bahamut::protocol::lobby::SelectCharacterPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSelectCharacterPacket(*subPacket);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "select character parser should reject wrong opcode");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidOpcode, "select character parser should report invalid opcode");
}

TEST_CASE("Select character packet rejects a short payload", "[lobby][lobby-packet]")
{
    std::vector<std::uint8_t> shortPayload(
        bahamut::protocol::lobby::kSelectCharacterPacketPayloadSize - 1,
        0);
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacter),
        0,
        shortPayload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "short select character subpacket should build");

    bahamut::protocol::lobby::SelectCharacterPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSelectCharacterPacket(*subPacket);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "select character parser should reject short payload");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::Incomplete, "select character parser should report incomplete payload");
}

TEST_CASE("Character modify packet parses its payload", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandRename);

    BAHAMUT_REQUIRE(subPacket.has_value(), "character modify subpacket should build");

    bahamut::protocol::lobby::CharacterModifyPacketParseResult parsed =
        bahamut::protocol::lobby::ParseCharacterModifyPacket(*subPacket);

    BAHAMUT_REQUIRE(subPacket->payload.size() == bahamut::protocol::lobby::kCharacterModifyPacketPayloadSize, "character modify should use payload size");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "character modify packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 0x0102030405060708ULL, "character modify should preserve sequence");
    BAHAMUT_REQUIRE(parsed.packet->characterId == 0x100, "character modify should preserve character id");
    BAHAMUT_REQUIRE(parsed.packet->personType == 2, "character modify should preserve person type");
    BAHAMUT_REQUIRE(parsed.packet->slot == 3, "character modify should preserve slot");
    BAHAMUT_REQUIRE(parsed.packet->command == bahamut::protocol::lobby::kCharacterModifyCommandRename, "character modify should preserve command");
    BAHAMUT_REQUIRE(parsed.packet->worldId == 9, "character modify should preserve world id");
    BAHAMUT_REQUIRE(parsed.packet->characterName == "Aldric Prime", "character modify should trim fixed character name");
    BAHAMUT_REQUIRE(parsed.packet->characterInfoEncoded == "encoded-appearance", "character modify should trim fixed character info");
}

TEST_CASE("Character modify packet rejects a short payload", "[lobby][lobby-packet]")
{
    std::vector<std::uint8_t> shortPayload(
        bahamut::protocol::lobby::kCharacterModifyPacketPayloadSize - 1,
        0);
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterModify),
        0,
        shortPayload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "short character modify subpacket should build");

    bahamut::protocol::lobby::CharacterModifyPacketParseResult parsed =
        bahamut::protocol::lobby::ParseCharacterModifyPacket(*subPacket);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "character modify parser should reject short payload");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::Incomplete, "character modify parser should report incomplete payload");
}

TEST_CASE("Character modify packet rejects a non-ASCII name", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    BAHAMUT_REQUIRE(subPacket.has_value(), "non-ascii character modify subpacket should build");

    constexpr std::size_t nameOffset = sizeof(std::uint64_t) + sizeof(std::uint32_t) + sizeof(std::uint32_t) + sizeof(std::uint8_t) + sizeof(std::uint8_t) + sizeof(std::uint16_t);
    subPacket->payload[nameOffset]   = 0xFF;

    bahamut::protocol::lobby::CharacterModifyPacketParseResult parsed =
        bahamut::protocol::lobby::ParseCharacterModifyPacket(*subPacket);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "character modify parser should reject non-ascii names");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "character modify parser should report invalid payload for non-ascii names");
}

TEST_CASE("Character modify packet preserves the fixed string trim", "[lobby][lobby-packet]")
{
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    BAHAMUT_REQUIRE(subPacket.has_value(), "fixed-trim character modify subpacket should build");

    std::size_t nameOffset = sizeof(std::uint64_t) + sizeof(std::uint32_t) + sizeof(std::uint32_t) + sizeof(std::uint8_t) + sizeof(std::uint8_t) + sizeof(std::uint16_t);
    std::fill(
        subPacket->payload.begin() + static_cast<std::ptrdiff_t>(nameOffset),
        subPacket->payload.begin() + static_cast<std::ptrdiff_t>(
                                         nameOffset + bahamut::protocol::lobby::kCharacterModifyPacketNameSize),
        0);
    subPacket->payload[nameOffset + 1] = static_cast<std::uint8_t>('A');
    subPacket->payload[nameOffset + 2] = 0;
    subPacket->payload[nameOffset + 3] = static_cast<std::uint8_t>('B');

    bahamut::protocol::lobby::CharacterModifyPacketParseResult parsed =
        bahamut::protocol::lobby::ParseCharacterModifyPacket(*subPacket);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "fixed-trim character modify packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->characterName.size() == 3, "character modify should keep embedded nulls after trimming fixed padding");
    BAHAMUT_REQUIRE(parsed.packet->characterName[0] == 'A', "character modify should trim leading null padding");
    BAHAMUT_REQUIRE(parsed.packet->characterName[1] == '\0', "character modify should preserve embedded nulls");
    BAHAMUT_REQUIRE(parsed.packet->characterName[2] == 'B', "character modify should trim trailing null padding");
}

TEST_CASE("Character modify packet preserves command ids", "[lobby][lobby-packet]")
{
    constexpr std::uint8_t kCommands[] = {
        bahamut::protocol::lobby::kCharacterModifyCommandReserve,
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        bahamut::protocol::lobby::kCharacterModifyCommandRename,
        bahamut::protocol::lobby::kCharacterModifyCommandDelete,
        bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer
    };

    for (std::uint8_t command : kCommands)
    {
        std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(command);
        BAHAMUT_REQUIRE(subPacket.has_value(), "character modify command subpacket should build");

        bahamut::protocol::lobby::CharacterModifyPacketParseResult parsed =
            bahamut::protocol::lobby::ParseCharacterModifyPacket(*subPacket);
        BAHAMUT_REQUIRE(parsed.Succeeded(), "character modify command packet should parse");
        BAHAMUT_REQUIRE(parsed.packet->command == command, "character modify parser should preserve command id");
    }
}

TEST_CASE("Chara info parses the new character request fixture", "[lobby][lobby-packet]")
{
    constexpr std::string_view kEncoded =
        "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==";

    bahamut::protocol::lobby::CharaInfoParseResult parsed =
        bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest(kEncoded);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "CharaInfo make-character fixture should parse");

    const bahamut::protocol::lobby::CharaInfo& charaInfo = *parsed.charaInfo;
    BAHAMUT_REQUIRE(charaInfo.tribe == 12, "CharaInfo should parse tribe");
    BAHAMUT_REQUIRE(charaInfo.appearance.size == 80, "CharaInfo should parse size");
    BAHAMUT_REQUIRE(charaInfo.appearance.hairStyle == 0x1234, "CharaInfo should parse hair style");
    BAHAMUT_REQUIRE(charaInfo.appearance.hairHighlightColor == 5, "CharaInfo should parse hair highlight color");
    BAHAMUT_REQUIRE(charaInfo.appearance.hairVariation == 6, "CharaInfo should parse hair variation");
    BAHAMUT_REQUIRE(charaInfo.appearance.faceType == 7, "CharaInfo should parse face type");
    BAHAMUT_REQUIRE(charaInfo.appearance.characteristics == 8, "CharaInfo should parse characteristics");
    BAHAMUT_REQUIRE(charaInfo.appearance.characteristicsColor == 9, "CharaInfo should parse characteristics color");
    BAHAMUT_REQUIRE(charaInfo.appearance.faceEyebrows == 10, "CharaInfo should parse eyebrows");
    BAHAMUT_REQUIRE(charaInfo.appearance.faceIrisSize == 1, "CharaInfo should parse iris size");
    BAHAMUT_REQUIRE(charaInfo.appearance.faceEyeShape == 11, "CharaInfo should parse eye shape");
    BAHAMUT_REQUIRE(charaInfo.appearance.faceNose == 12, "CharaInfo should parse nose");
    BAHAMUT_REQUIRE(charaInfo.appearance.faceFeatures == 13, "CharaInfo should parse face features");
    BAHAMUT_REQUIRE(charaInfo.appearance.faceMouth == 2, "CharaInfo should parse mouth");
    BAHAMUT_REQUIRE(charaInfo.appearance.ears == 3, "CharaInfo should parse ears");
    BAHAMUT_REQUIRE(charaInfo.appearance.hairColor == 0x0456, "CharaInfo should parse hair color");
    BAHAMUT_REQUIRE(charaInfo.appearance.skinColor == 0x0678, "CharaInfo should parse skin color");
    BAHAMUT_REQUIRE(charaInfo.appearance.eyeColor == 0x09AB, "CharaInfo should parse eye color");
    BAHAMUT_REQUIRE(charaInfo.appearance.voice == 14, "CharaInfo should parse voice");
    BAHAMUT_REQUIRE(charaInfo.guardian == 12, "CharaInfo should parse guardian");
    BAHAMUT_REQUIRE(charaInfo.birthMonth == 6, "CharaInfo should parse birth month");
    BAHAMUT_REQUIRE(charaInfo.birthDay == 21, "CharaInfo should parse birth day");
    BAHAMUT_REQUIRE(charaInfo.currentClass == 23, "CharaInfo should parse current class");
    BAHAMUT_REQUIRE(charaInfo.currentJob == 0, "CharaInfo current job should keep default");
    BAHAMUT_REQUIRE(charaInfo.currentLevel == 1, "CharaInfo current level should keep default");
    BAHAMUT_REQUIRE(charaInfo.initialTown == 2, "CharaInfo should parse initial town");
}

TEST_CASE("Chara info reads the class apart from the equip set", "[lobby][lobby-packet]")
{
    bahamut::protocol::lobby::CharaInfoParseResult parsed =
        bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest("wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVFwdAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==");

    BAHAMUT_REQUIRE(parsed.Succeeded(), "a nonzero equip set should not change the class id");
    BAHAMUT_REQUIRE(parsed.charaInfo->currentClass == 23, "CharaInfo should parse current class from one byte");
}

TEST_CASE("Chara info rejects a short decoded payload", "[lobby][lobby-packet]")
{
    bahamut::protocol::lobby::CharaInfoParseResult parsed =
        bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest("AAAA");

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "CharaInfo parser should reject short decoded data");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::Incomplete, "CharaInfo parser should report incomplete decoded data");
}

TEST_CASE("Chara info rejects malformed base64", "[lobby][lobby-packet]")
{
    bahamut::protocol::lobby::CharaInfoParseResult parsed =
        bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest("!!!!");

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "CharaInfo parser should reject malformed base64");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "CharaInfo parser should report invalid payload for malformed base64");
}

TEST_CASE("Chara info rejects malformed numeric fields", "[lobby][lobby-packet]")
{
    constexpr std::string_view kEncodedWithUnknownClass =
        "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVAABAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==";

    bahamut::protocol::lobby::CharaInfoParseResult parsed =
        bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest(kEncodedWithUnknownClass);

    BAHAMUT_REQUIRE(!parsed.Succeeded(), "CharaInfo parser should reject unknown starter class");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "CharaInfo parser should report invalid payload for unknown starter class");
}

TEST_CASE("Chara info rejects a guardian or nameday the client cannot display", "[lobby][lobby-packet]")
{
    constexpr std::array kRejected = {
        std::string_view{ "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkOAAYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==" }, // a guardian of 0
        std::string_view{ "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODQYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==" }, // a guardian of 13
        std::string_view{ "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAAVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==" }, // a birth month of 0
        std::string_view{ "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODA0VFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==" }, // a birth month of 13
        std::string_view{ "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYAFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==" }, // a birth day of 0
        std::string_view{ "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYhFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==" }, // a birth day of 33
    };

    for (std::string_view encoded : kRejected)
    {
        bahamut::protocol::lobby::CharaInfoParseResult parsed =
            bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest(encoded);

        BAHAMUT_REQUIRE(!parsed.Succeeded(), "CharaInfo parser should reject an out-of-range guardian or nameday");
        BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "CharaInfo parser should report invalid payload for guardian or nameday");
    }

    // Day 32 is the last day of a month.
    BAHAMUT_REQUIRE(bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest("wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYgFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==").Succeeded(), "CharaInfo parser should accept birth day 32");
}

TEST_CASE("Chara info character list encode round-trips the decoded appearance fields", "[lobby][lobby-packet]")
{
    constexpr std::string_view kEncoded =
        "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==";

    bahamut::protocol::lobby::CharaInfoParseResult parsed =
        bahamut::protocol::lobby::ParseCharaInfoFromNewCharRequest(kEncoded);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "CharaInfo fixture should parse for character-list round trip");

    bahamut::protocol::lobby::CharaInfo charaInfo = *parsed.charaInfo;
    charaInfo.appearance.mainHand                 = 60818432;
    charaInfo.appearance.offHand                  = 236979210;
    charaInfo.appearance.head                     = 23713;
    charaInfo.appearance.body                     = 10656;
    charaInfo.appearance.legs                     = 10560;
    charaInfo.appearance.hands                    = 1024;
    charaInfo.appearance.feet                     = 25824;
    charaInfo.appearance.waist                    = 6144;
    charaInfo.appearance.neck                     = 9001;
    charaInfo.appearance.rightEar                 = 9002;
    charaInfo.appearance.leftEar                  = 9003;
    charaInfo.appearance.rightIndex               = 9004;
    charaInfo.appearance.leftIndex                = 9005;
    charaInfo.appearance.rightFinger              = 9006;
    charaInfo.appearance.leftFinger               = 9007;

    std::optional<std::string> encodedForList =
        bahamut::protocol::lobby::BuildCharaInfoForCharaList("Aldric Prime", charaInfo);
    BAHAMUT_REQUIRE(encodedForList.has_value(), "character-list CharaInfo should encode");

    std::optional<std::vector<std::uint8_t>> decoded =
        DecodeUrlSafeBase64ForTest(*encodedForList);
    BAHAMUT_REQUIRE(decoded.has_value(), "character-list CharaInfo should decode in test");

    bahamut::protocol::ByteReader            reader(*decoded);
    std::optional<std::uint32_t>             version          = reader.ReadUInt32();
    std::optional<std::uint32_t>             magic            = reader.ReadUInt32();
    std::optional<std::uint32_t>             nameSize         = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> nameBytes        = reader.ReadBytes(*nameSize);
    std::optional<std::uint32_t>             faceBlockSize    = reader.ReadUInt32();
    std::optional<std::uint32_t>             faceBlockVersion = reader.ReadUInt32();
    std::optional<std::uint32_t>             tribeModel       = reader.ReadUInt32();
    std::optional<std::uint32_t>             size             = reader.ReadUInt32();
    std::optional<std::uint32_t>             colorInfo        = reader.ReadUInt32();
    std::optional<std::uint32_t>             faceInfo         = reader.ReadUInt32();
    std::optional<std::uint32_t>             hairInfo         = reader.ReadUInt32();
    std::optional<std::uint32_t>             voice            = reader.ReadUInt32();
    std::optional<std::uint32_t>             mainHand         = reader.ReadUInt32();
    std::optional<std::uint32_t>             offHand          = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> reserved         = reader.ReadBytes(5 * sizeof(std::uint32_t));
    std::optional<std::uint32_t>             head             = reader.ReadUInt32();
    std::optional<std::uint32_t>             body             = reader.ReadUInt32();
    std::optional<std::uint32_t>             legs             = reader.ReadUInt32();
    std::optional<std::uint32_t>             hands            = reader.ReadUInt32();
    std::optional<std::uint32_t>             feet             = reader.ReadUInt32();
    std::optional<std::uint32_t>             waist            = reader.ReadUInt32();

    BAHAMUT_REQUIRE(version == 0x000004C0, "character-list CharaInfo should write version");
    BAHAMUT_REQUIRE(magic == 0x232327EA, "character-list CharaInfo should write magic");
    BAHAMUT_REQUIRE(nameBytes.has_value(), "character-list CharaInfo should include character name");
    BAHAMUT_REQUIRE(faceBlockSize == 0x1C, "character-list CharaInfo should write face block size");
    BAHAMUT_REQUIRE(faceBlockVersion == 0x04, "character-list CharaInfo should write face block version");
    BAHAMUT_REQUIRE(tribeModel == bahamut::protocol::lobby::GetTribeModel(12), "character-list CharaInfo should derive tribe model from decoded tribe");
    BAHAMUT_REQUIRE(size == charaInfo.appearance.size, "character-list CharaInfo should preserve decoded size");
    BAHAMUT_REQUIRE(colorInfo == PackColorInfoForTest(charaInfo.appearance), "character-list CharaInfo should pack decoded colors");
    BAHAMUT_REQUIRE(faceInfo == PackFaceInfoForTest(charaInfo.appearance), "character-list CharaInfo should pack decoded face fields");
    BAHAMUT_REQUIRE(hairInfo == PackHairInfoForTest(charaInfo.appearance), "character-list CharaInfo should pack decoded hair fields");
    BAHAMUT_REQUIRE(voice == charaInfo.appearance.voice, "character-list CharaInfo should preserve decoded voice");
    BAHAMUT_REQUIRE((mainHand == 60818432 && offHand == 236979210), "character-list CharaInfo should preserve equipment hand slots");
    BAHAMUT_REQUIRE(reserved.has_value(), "character-list CharaInfo should include reserved equipment gap");
    BAHAMUT_REQUIRE((head == 23713 && body == 10656 && legs == 10560), "character-list CharaInfo should preserve armor slots");
    BAHAMUT_REQUIRE((hands == 1024 && feet == 25824 && waist == 6144), "character-list CharaInfo should preserve remaining armor slots");
}

} // namespace
