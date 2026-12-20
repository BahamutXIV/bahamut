#include <catch2/catch_test_macros.hpp>

#include "crypto/lobby_secure_crypto.h"
#include "harness/require.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace
{

TEST_CASE("Lobby secure crypto derives the key material", "[common][lobby-secure-crypto]")
{
    bahamut::crypto::LobbySecureKeyResult result =
        bahamut::crypto::DeriveLobbySecureBlowfishKey("Test Ticket Phrase", 0x88776655);

    constexpr std::array<std::uint8_t, bahamut::crypto::kLobbySecureKeySize> kExpectedKey = {
        0xF9, 0x26, 0x69, 0x1B, 0x3A, 0x25, 0x70, 0xF1, 0xA8, 0x2E, 0x02, 0x09, 0xA7, 0xBB, 0x4D, 0xC0
    };

    BAHAMUT_REQUIRE(result.Succeeded(), "lobby secure key derivation should succeed");
    BAHAMUT_REQUIRE(result.status == bahamut::crypto::LobbyCryptoStatus::Ok, "lobby secure key derivation should report ok");
    BAHAMUT_REQUIRE(result.key == kExpectedKey, "lobby secure key derivation should match MD5 material");
}

// Both login.pcapng connections provide the confirmed retail key vectors.
// xivl-captures:studies/lobby-handshake-triage/derived/decrypt-recipe.md
TEST_CASE("Lobby secure crypto derives the confirmed retail key for the first connection vector", "[common][lobby-secure-crypto]")
{
    bahamut::crypto::LobbySecureKeyResult result =
        bahamut::crypto::DeriveLobbySecureBlowfishKey("Test Ticket Data", 1356916754u);

    constexpr std::array<std::uint8_t, bahamut::crypto::kLobbySecureKeySize> kExpectedKey = {
        0xb4, 0xee, 0x3f, 0x6c, 0x01, 0x6f, 0x5b, 0xd9, 0x71, 0x50, 0x0d, 0xb1, 0x85, 0xa2, 0xab, 0x43
    };

    BAHAMUT_REQUIRE(result.Succeeded(), "retail vector 1 key derivation should succeed");
    BAHAMUT_REQUIRE(result.key == kExpectedKey, "retail vector 1 key should match the confirmed decrypt recipe");
}

TEST_CASE("Lobby secure crypto derives the confirmed retail key for the second connection vector", "[common][lobby-secure-crypto]")
{
    bahamut::crypto::LobbySecureKeyResult result =
        bahamut::crypto::DeriveLobbySecureBlowfishKey("Test Ticket Data", 1356916763u);

    constexpr std::array<std::uint8_t, bahamut::crypto::kLobbySecureKeySize> kExpectedKey = {
        0x17, 0xa6, 0x6d, 0xfb, 0x75, 0xf3, 0xd3, 0x66, 0x3d, 0x9d, 0xeb, 0x1e, 0x06, 0xc4, 0x27, 0x91
    };

    BAHAMUT_REQUIRE(result.Succeeded(), "retail vector 2 key derivation should succeed");
    BAHAMUT_REQUIRE(result.key == kExpectedKey, "retail vector 2 key should match the confirmed decrypt recipe");
}

TEST_CASE("Lobby secure crypto truncates a long ticket phrase at the limit", "[common][lobby-secure-crypto]")
{
    std::string longTicket(40, 'A');
    std::string truncatedTicket(32, 'A');

    bahamut::crypto::LobbySecureKeyResult longKey =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(longTicket, 0x88776655);
    bahamut::crypto::LobbySecureKeyResult truncatedKey =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(truncatedTicket, 0x88776655);

    BAHAMUT_REQUIRE(longKey.Succeeded(), "long ticket key derivation should succeed");
    BAHAMUT_REQUIRE(truncatedKey.Succeeded(), "truncated ticket key derivation should succeed");
    BAHAMUT_REQUIRE(longKey.key == truncatedKey.key, "lobby secure key derivation should match 32 byte ticket truncation");
}

TEST_CASE("Lobby secure crypto rejects a non-ASCII ticket phrase", "[common][lobby-secure-crypto]")
{
    std::string ticketPhrase = "Ticket";
    ticketPhrase.push_back(static_cast<char>(0x80));

    bahamut::crypto::LobbySecureKeyResult result =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(ticketPhrase, 0x12345678);

    BAHAMUT_REQUIRE(!result.Succeeded(), "non-ASCII ticket derivation should fail");
    BAHAMUT_REQUIRE(result.status == bahamut::crypto::LobbyCryptoStatus::InvalidTicketPhrase, "non-ASCII ticket derivation should report invalid ticket phrase");
}

TEST_CASE("Lobby secure crypto encrypts a Blowfish block with little-endian words", "[common][lobby-secure-crypto]")
{
    constexpr std::array<std::uint8_t, bahamut::crypto::kLobbySecureKeySize>   kKey{};
    constexpr std::array<std::uint8_t, bahamut::crypto::kLobbySecureBlockSize> kPlaintext{};
    const std::vector<std::uint8_t>                                            expectedCiphertext = {
        0x45, 0x97, 0xF9, 0x4E, 0x78, 0xDD, 0x98, 0x61
    };

    bahamut::crypto::LobbySecureBufferResult encrypted =
        bahamut::crypto::EncryptLobbySecureBlocks(kKey, kPlaintext);
    bahamut::crypto::LobbySecureBufferResult decrypted =
        bahamut::crypto::DecryptLobbySecureBlocks(kKey, encrypted.bytes);

    BAHAMUT_REQUIRE(encrypted.Succeeded(), "lobby secure block encryption should succeed");
    BAHAMUT_REQUIRE(encrypted.bytes == expectedCiphertext, "lobby secure block encryption should use little-endian block words");
    BAHAMUT_REQUIRE(decrypted.Succeeded(), "lobby secure block decryption should succeed");
    BAHAMUT_REQUIRE(decrypted.bytes.size() == kPlaintext.size(), "lobby secure block decryption should preserve byte count");
    BAHAMUT_REQUIRE(std::equal(decrypted.bytes.begin(), decrypted.bytes.end(), kPlaintext.begin()), "lobby secure block decryption should round trip plaintext");
}

TEST_CASE("Lobby secure crypto rejects invalid key and block sizes", "[common][lobby-secure-crypto]")
{
    constexpr std::array<std::uint8_t, bahamut::crypto::kLobbySecureKeySize> kKey{};
    const std::vector<std::uint8_t>                                          shortKey(15, 0);
    const std::vector<std::uint8_t>                                          invalidBlock(7, 0);

    bahamut::crypto::LobbySecureBufferResult badKey =
        bahamut::crypto::EncryptLobbySecureBlocks(shortKey, invalidBlock);
    bahamut::crypto::LobbySecureBufferResult badBlock =
        bahamut::crypto::EncryptLobbySecureBlocks(kKey, invalidBlock);

    BAHAMUT_REQUIRE(!badKey.Succeeded(), "short lobby secure key should fail");
    BAHAMUT_REQUIRE(badKey.status == bahamut::crypto::LobbyCryptoStatus::InvalidKeySize, "short lobby secure key should report invalid key size");
    BAHAMUT_REQUIRE(!badBlock.Succeeded(), "invalid lobby secure block should fail");
    BAHAMUT_REQUIRE(badBlock.status == bahamut::crypto::LobbyCryptoStatus::InvalidBlockSize, "invalid lobby secure block should report invalid block size");
}

TEST_CASE("Lobby secure crypto status labels are stable", "[common][lobby-secure-crypto]")
{
    BAHAMUT_REQUIRE(bahamut::crypto::ToString(bahamut::crypto::LobbyCryptoStatus::Ok) == "ok", "crypto status label should name ok");
    BAHAMUT_REQUIRE(bahamut::crypto::ToString(bahamut::crypto::LobbyCryptoStatus::OpenSslError) == "openssl-error", "crypto status label should name OpenSSL errors");
}

} // namespace
