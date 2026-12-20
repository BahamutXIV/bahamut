#include <catch2/catch_test_macros.hpp>

#include "crypto/lobby_secure_crypto.h"
#include "harness/require.h"
#include "protocol/base_packet.h"
#include "protocol/sub_packet.h"
#include "session/secure_acknowledgement.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace
{

[[nodiscard]] bahamut::protocol::lobby::SecurityHandshakePacket MakeHandshake()
{
    bahamut::protocol::lobby::SecurityHandshakePacket handshake;
    handshake.ticketPhrase = "Test Ticket Phrase";
    handshake.clientNumber = 0x88776655;
    return handshake;
}

[[nodiscard]] std::uint16_t ReadUInt16LittleEndian(std::span<const std::uint8_t> bytes, std::size_t offset)
{
    return static_cast<std::uint16_t>(bytes[offset]) | static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
}

TEST_CASE("Secure acknowledgement template carries its packet size and subpacket header", "[lobby][lobby-secure-acknowledgement]")
{
    std::span<const std::uint8_t> bytes =
        bahamut::lobby::SecureConnectionAcknowledgementTemplateBytes();

    BAHAMUT_REQUIRE(bytes.size() == bahamut::protocol::lobby::kSecureConnectionAcknowledgementPacketSize, "secure acknowledgement template should preserve packet size");
    BAHAMUT_REQUIRE(ReadUInt16LittleEndian(bytes, 4) == bytes.size(), "secure acknowledgement template should carry its packet size");
    BAHAMUT_REQUIRE(ReadUInt16LittleEndian(bytes, 6) == bahamut::protocol::lobby::kSecureConnectionAcknowledgementSubpacketCount, "secure acknowledgement template should carry one subpacket");
    BAHAMUT_REQUIRE(ReadUInt16LittleEndian(bytes, bahamut::protocol::kBasePacketHeaderSize) == 0x0290, "secure acknowledgement template should carry subpacket size");
    BAHAMUT_REQUIRE(ReadUInt16LittleEndian(bytes, bahamut::protocol::kBasePacketHeaderSize + 2) == 0x000A, "secure acknowledgement template should carry subpacket type");
}

TEST_CASE("Secure acknowledgement build encrypts only the subpacket payload", "[lobby][lobby-secure-acknowledgement]")
{
    bahamut::protocol::lobby::SecurityHandshakePacket     handshake = MakeHandshake();
    bahamut::lobby::LobbySecureAcknowledgementBuildResult built =
        bahamut::lobby::BuildSecureConnectionAcknowledgement(handshake);
    std::span<const std::uint8_t> templateBytes =
        bahamut::lobby::SecureConnectionAcknowledgementTemplateBytes();

    BAHAMUT_REQUIRE(built.Succeeded(), "secure acknowledgement build should succeed");
    BAHAMUT_REQUIRE(built.bytes.size() == templateBytes.size(), "secure acknowledgement build should preserve packet size");

    constexpr std::size_t kSubpacketOffset = bahamut::protocol::kBasePacketHeaderSize;
    constexpr std::size_t kPayloadOffset   = kSubpacketOffset + bahamut::protocol::kSubPacketHeaderSize;
    constexpr std::size_t kPayloadSize =
        bahamut::protocol::lobby::kSecureConnectionAcknowledgementPacketSize - kPayloadOffset;

    bahamut::crypto::LobbySecureKeyResult key =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(handshake.ticketPhrase, handshake.clientNumber);
    bahamut::crypto::LobbySecureBufferResult decrypted =
        bahamut::crypto::DecryptLobbySecureBlocks(
            key.key,
            std::span<const std::uint8_t>(built.bytes).subspan(kPayloadOffset, kPayloadSize));

    BAHAMUT_REQUIRE(built.status == bahamut::lobby::LobbySecureAcknowledgementStatus::Ok, "secure acknowledgement build should report ok");
    BAHAMUT_REQUIRE(built.cryptoStatus == bahamut::crypto::LobbyCryptoStatus::Ok, "secure acknowledgement build should report crypto ok");
    BAHAMUT_REQUIRE(built.cryptoKeySize == bahamut::crypto::kLobbySecureKeySize, "secure acknowledgement build should report key size");
    BAHAMUT_REQUIRE(built.encryptedPayloadBytes == kPayloadSize, "secure acknowledgement build should report encrypted payload size");
    BAHAMUT_REQUIRE(std::equal(built.bytes.begin(), built.bytes.begin() + static_cast<std::ptrdiff_t>(kPayloadOffset), templateBytes.begin()), "secure acknowledgement build should leave base and subpacket headers plain");
    BAHAMUT_REQUIRE(!std::equal(built.bytes.begin() + static_cast<std::ptrdiff_t>(kPayloadOffset), built.bytes.end(), templateBytes.begin() + static_cast<std::ptrdiff_t>(kPayloadOffset)), "secure acknowledgement build should encrypt the subpacket payload");
    BAHAMUT_REQUIRE(decrypted.Succeeded(), "secure acknowledgement payload should decrypt");
    BAHAMUT_REQUIRE(std::equal(decrypted.bytes.begin(), decrypted.bytes.end(), templateBytes.begin() + static_cast<std::ptrdiff_t>(kPayloadOffset)), "secure acknowledgement payload should decrypt to the template body");
}

TEST_CASE("Secure acknowledgement build rejects an invalid ticket phrase", "[lobby][lobby-secure-acknowledgement]")
{
    bahamut::protocol::lobby::SecurityHandshakePacket handshake = MakeHandshake();
    handshake.ticketPhrase.push_back(static_cast<char>(0x80));

    bahamut::lobby::LobbySecureAcknowledgementBuildResult built =
        bahamut::lobby::BuildSecureConnectionAcknowledgement(handshake);

    BAHAMUT_REQUIRE(!built.Succeeded(), "invalid ticket secure acknowledgement should fail");
    BAHAMUT_REQUIRE(built.status == bahamut::lobby::LobbySecureAcknowledgementStatus::CryptoError, "invalid ticket secure acknowledgement should report crypto error");
    BAHAMUT_REQUIRE(built.cryptoStatus == bahamut::crypto::LobbyCryptoStatus::InvalidTicketPhrase, "invalid ticket secure acknowledgement should preserve crypto status");
}

TEST_CASE("Secure acknowledgement status has string labels", "[lobby][lobby-secure-acknowledgement]")
{
    BAHAMUT_REQUIRE(bahamut::lobby::ToString(bahamut::lobby::LobbySecureAcknowledgementStatus::Ok) == "ok", "secure acknowledgement status label should name ok");
    BAHAMUT_REQUIRE(bahamut::lobby::ToString(bahamut::lobby::LobbySecureAcknowledgementStatus::CryptoError) == "crypto-error", "secure acknowledgement status label should name crypto error");
}

} // namespace
