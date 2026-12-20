#include <catch2/catch_test_macros.hpp>

#include "first_packet.h"
#include "harness/require.h"

#include "protocol/base_packet.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace
{

std::vector<std::uint8_t> MakeSecurityHandshakeBytes(
    std::string_view ticketPhrase = "Test Ticket Phrase",
    std::uint32_t    clientNumber = 0x12345678)
{
    std::vector<std::uint8_t> bytes(
        bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize,
        0);
    bytes[0]  = 1;
    bytes[2]  = 3;
    bytes[4]  = 0x88;
    bytes[5]  = 0x02;
    bytes[6]  = 1;
    bytes[8]  = 0x78;
    bytes[9]  = 0x02;
    bytes[10] = 0x09;

    constexpr std::size_t kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    for (std::size_t index = 0;
         index < ticketPhrase.size() && index < bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseSize;
         ++index)
    {
        bytes[kTicketOffset + index] = static_cast<std::uint8_t>(ticketPhrase[index]);
    }

    constexpr std::size_t kClientNumberOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeClientNumberOffset;
    bytes[kClientNumberOffset]                = static_cast<std::uint8_t>(clientNumber & 0xFF);
    bytes[kClientNumberOffset + 1]            = static_cast<std::uint8_t>((clientNumber >> 8) & 0xFF);
    bytes[kClientNumberOffset + 2]            = static_cast<std::uint8_t>((clientNumber >> 16) & 0xFF);
    bytes[kClientNumberOffset + 3]            = static_cast<std::uint8_t>((clientNumber >> 24) & 0xFF);
    return bytes;
}

TEST_CASE("Lobby first packet decodes a secure handshake", "[lobby][lobby-first-packet]")
{
    std::vector<std::uint8_t> bytes = MakeSecurityHandshakeBytes(
        "Test Ticket Phrase",
        0x88776655);

    bahamut::lobby::LobbyFirstPacketDecodeResult decoded =
        bahamut::lobby::DecodeLobbyFirstPacket(bytes);

    BAHAMUT_REQUIRE(decoded.Succeeded(), "first packet should decode secure handshake");
    BAHAMUT_REQUIRE(decoded.secureHandshake.has_value(), "first packet should expose secure handshake");

    const bahamut::protocol::lobby::SecurityHandshakePacket& packet =
        *decoded.secureHandshake;

    BAHAMUT_REQUIRE(decoded.status == bahamut::lobby::LobbyFirstPacketDecodeStatus::SecureHandshake, "first packet status should identify secure handshake");
    BAHAMUT_REQUIRE(decoded.bytesRead == bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize, "first packet should report consumed secure handshake size");
    BAHAMUT_REQUIRE(packet.header.isAuthenticated, "first packet should preserve header auth flag");
    BAHAMUT_REQUIRE(packet.header.connectionType == static_cast<bahamut::protocol::ConnectionType>(3), "first packet should preserve header connection type");
    BAHAMUT_REQUIRE(packet.header.numSubpackets == 1, "first packet should preserve header subpacket count");
    BAHAMUT_REQUIRE(packet.header.timestamp == 0x0000000000090278ULL, "first packet should preserve header timestamp");
    BAHAMUT_REQUIRE(packet.ticketPhrase == "Test Ticket Phrase", "first packet should expose ticket phrase");
    BAHAMUT_REQUIRE(packet.clientNumber == 0x88776655, "first packet should expose client number");
}

TEST_CASE("Lobby first packet rejects an invalid marker", "[lobby][lobby-first-packet]")
{
    std::vector<std::uint8_t> bytes         = MakeSecurityHandshakeBytes();
    constexpr std::size_t     kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    bytes[kTicketOffset]                    = 'X';

    bahamut::lobby::LobbyFirstPacketDecodeResult decoded =
        bahamut::lobby::DecodeLobbyFirstPacket(bytes);

    BAHAMUT_REQUIRE(!decoded.Succeeded(), "invalid marker should not decode");
    BAHAMUT_REQUIRE(decoded.status == bahamut::lobby::LobbyFirstPacketDecodeStatus::InvalidPacket, "invalid marker should report invalid packet");
    BAHAMUT_REQUIRE(decoded.parseError == bahamut::protocol::PacketParseError::InvalidPayload, "invalid marker should preserve parse error");
    BAHAMUT_REQUIRE(decoded.bytesRead == bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize, "invalid marker should report consumed packet size");
}

TEST_CASE("Lobby first packet reports an incomplete decode", "[lobby][lobby-first-packet]")
{
    std::vector<std::uint8_t> bytes(8, 0);

    bahamut::lobby::LobbyFirstPacketDecodeResult decoded =
        bahamut::lobby::DecodeLobbyFirstPacket(bytes);

    BAHAMUT_REQUIRE(!decoded.Succeeded(), "short first packet should not decode");
    BAHAMUT_REQUIRE(decoded.status == bahamut::lobby::LobbyFirstPacketDecodeStatus::Incomplete, "short first packet should report incomplete");
    BAHAMUT_REQUIRE(decoded.parseError == bahamut::protocol::PacketParseError::Incomplete, "short first packet should preserve incomplete parse error");
    BAHAMUT_REQUIRE(decoded.bytesRead == 0, "short first packet should report no consumed bytes");
}

TEST_CASE("Lobby first packet reports an unsupported packet", "[lobby][lobby-first-packet]")
{
    std::vector<std::uint8_t> bytes = MakeSecurityHandshakeBytes();
    bytes[4]                        = 0x20;
    bytes[5]                        = 0x00;

    bahamut::lobby::LobbyFirstPacketDecodeResult decoded =
        bahamut::lobby::DecodeLobbyFirstPacket(bytes);

    BAHAMUT_REQUIRE(!decoded.Succeeded(), "non-handshake packet should not decode as handshake");
    BAHAMUT_REQUIRE(decoded.status == bahamut::lobby::LobbyFirstPacketDecodeStatus::UnsupportedPacket, "non-handshake packet should report unsupported first packet");
    BAHAMUT_REQUIRE(decoded.parseError == bahamut::protocol::PacketParseError::InvalidSize, "non-handshake packet should preserve invalid size parse error");
}

TEST_CASE("First packet decode status and parse error have string labels", "[lobby][lobby-first-packet]")
{
    BAHAMUT_REQUIRE(bahamut::lobby::ToString(bahamut::lobby::LobbyFirstPacketDecodeStatus::SecureHandshake) == "secure-handshake", "status label should name secure handshake");
    BAHAMUT_REQUIRE(bahamut::protocol::ToString(bahamut::protocol::PacketParseError::InvalidPayload) == "invalid-payload", "parse error label should name invalid payload");
}

} // namespace
