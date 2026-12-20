#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "auth/account_session_lookup.h"
#include "client_session.h"
#include "common/db/keyed_fake_database.h"
#include "crypto/lobby_secure_crypto.h"
#include "data/lobby_data.h"
#include "data/world_session_key.h"
#include "harness/require.h"
#include "harness/session_id_frame.h"
#include "harness/starter_actions.h"
#include "harness/test_application.h"
#include "ipc.h"
#include "lobby_client_session.h"
#include "lobby_packet_processor.h"
#include "map/map_runtime_social.h"
#include "map_runtime.h"
#include "packets/c2s/0x0003_get_characters.h"
#include "packets/c2s/0x0004_select_character.h"
#include "packets/c2s/0x0005_session.h"
#include "packets/s2c/0x0002_error.h"
#include "packets/s2c/0x000c_account_list.h"
#include "packets/s2c/0x000d_character_list.h"
#include "packets/s2c/0x000f_select_character_confirm.h"
#include "packets/secure_handshake_packet.h"
#include "protocol/base_packet.h"
#include "protocol/game/c2s/0x0006_login.h"
#include "protocol/game/c2s/0x0007_zone_in_complete.h"
#include "protocol/game/s2c/0x0001_pong.h"
#include "protocol/game/s2c/0x0005_set_map.h"
#include "protocol/opcodes.h"
#include "protocol/packet_route.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "session/secure_acknowledgement.h"
#include "session/session_auth.h"
#include "world_packet_processor.h"
#include "zone/zone_record.h"

namespace
{

// A base packet with no subpackets and the handshake's fixed size.
std::vector<std::uint8_t> MakeSecurityHandshakeBytes(std::string_view ticketPhrase, std::uint32_t clientNumber)
{
    namespace lobby = bahamut::protocol::lobby;

    std::vector<std::uint8_t> bytes(lobby::kSecurityHandshakeBasePacketSize, 0);
    bytes[4] = 0x88;
    bytes[5] = 0x02;

    constexpr std::size_t kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + lobby::kSecurityHandshakeTicketPhraseOffset;
    std::copy(ticketPhrase.begin(), ticketPhrase.end(), bytes.begin() + kTicketOffset);

    constexpr std::size_t kClientNumberOffset = bahamut::protocol::kBasePacketHeaderSize + lobby::kSecurityHandshakeClientNumberOffset;
    bytes[kClientNumberOffset]                = static_cast<std::uint8_t>(clientNumber & 0xFF);
    bytes[kClientNumberOffset + 1]            = static_cast<std::uint8_t>((clientNumber >> 8) & 0xFF);
    bytes[kClientNumberOffset + 2]            = static_cast<std::uint8_t>((clientNumber >> 16) & 0xFF);
    bytes[kClientNumberOffset + 3]            = static_cast<std::uint8_t>((clientNumber >> 24) & 0xFF);
    return bytes;
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> TransformSecureEnvelope(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> payload,
    bool                          encrypt)
{
    std::vector<std::uint8_t> result(payload.begin(), payload.end());

    std::size_t offset = 0;
    while (offset < result.size())
    {
        if (offset + bahamut::protocol::kSubPacketHeaderSize > result.size())
        {
            return std::nullopt;
        }

        const std::uint16_t subPacketSize =
            static_cast<std::uint16_t>(result[offset]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(result[offset + 1]) << 8);
        if (subPacketSize < bahamut::protocol::kSubPacketHeaderSize || offset + subPacketSize > result.size())
        {
            return std::nullopt;
        }

        const std::size_t bodyOffset = offset + bahamut::protocol::kSubPacketHeaderSize;
        const std::size_t bodySize   = subPacketSize - bahamut::protocol::kSubPacketHeaderSize;

        bahamut::crypto::LobbySecureBufferResult transformed =
            encrypt
                ? bahamut::crypto::EncryptLobbySecureBlocks(
                      key,
                      std::span<const std::uint8_t>(result).subspan(bodyOffset, bodySize))
                : bahamut::crypto::DecryptLobbySecureBlocks(
                      key,
                      std::span<const std::uint8_t>(result).subspan(bodyOffset, bodySize));
        if (!transformed.Succeeded())
        {
            return std::nullopt;
        }

        std::copy(
            transformed.bytes.begin(),
            transformed.bytes.end(),
            result.begin() + static_cast<std::ptrdiff_t>(bodyOffset));
        offset += subPacketSize;
    }

    return result;
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildWorldRequestBytes(
    const std::vector<bahamut::protocol::SubPacket>& subPackets)
{
    std::optional<bahamut::protocol::BasePacket> packet = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets);
    if (!packet.has_value())
    {
        return std::nullopt;
    }

    return bahamut::protocol::SerializeBasePacket(*packet);
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildEncryptedLobbyRequestBytes(
    std::span<const std::uint8_t>                    key,
    const std::vector<bahamut::protocol::SubPacket>& subPackets)
{
    std::optional<bahamut::protocol::BasePacket> packet = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets);
    if (!packet.has_value())
    {
        return std::nullopt;
    }

    std::optional<std::vector<std::uint8_t>> encryptedPayload =
        TransformSecureEnvelope(key, packet->payload, true);
    if (!encryptedPayload.has_value())
    {
        return std::nullopt;
    }

    packet->payload = std::move(*encryptedPayload);
    return bahamut::protocol::SerializeBasePacket(*packet);
}

[[nodiscard]] std::optional<bahamut::protocol::BasePacket> DecryptEncryptedLobbyBasePacketBytes(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> rawBytes)
{
    bahamut::protocol::BasePacketParseResult parsed = bahamut::protocol::ParseBasePacket(rawBytes);
    if (!parsed.Succeeded())
    {
        return std::nullopt;
    }

    std::optional<std::vector<std::uint8_t>> decryptedPayload =
        TransformSecureEnvelope(key, parsed.packet->payload, false);
    if (!decryptedPayload.has_value())
    {
        return std::nullopt;
    }

    bahamut::protocol::BasePacket packet = std::move(*parsed.packet);
    packet.payload                       = std::move(*decryptedPayload);

    bahamut::protocol::SubPacketStreamParseResult stream =
        bahamut::protocol::ParseSubPacketStream(packet.payload);
    if (!stream.Succeeded() || stream.packets.size() != packet.header.numSubpackets)
    {
        return std::nullopt;
    }

    packet.subPackets = std::move(stream.packets);
    return packet;
}

[[nodiscard]] bool ValidateSecureConnectionAcknowledgement(
    std::span<const std::uint8_t> acknowledgementBytes,
    std::string_view              ticketPhrase,
    std::uint32_t                 clientNumber)
{
    if (acknowledgementBytes.size() != bahamut::protocol::lobby::kSecureConnectionAcknowledgementPacketSize)
    {
        return false;
    }

    bahamut::crypto::LobbySecureKeyResult secureKey =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(ticketPhrase, clientNumber);
    if (!secureKey.Succeeded())
    {
        return false;
    }

    std::optional<std::vector<std::uint8_t>> decrypted = TransformSecureEnvelope(
        secureKey.key,
        acknowledgementBytes.subspan(bahamut::protocol::kBasePacketHeaderSize),
        false);
    if (!decrypted.has_value())
    {
        return false;
    }

    constexpr std::string_view kMarker = "createCallbackObject";
    if (decrypted->size() < kMarker.size())
    {
        return false;
    }

    const std::string_view payloadText(
        reinterpret_cast<const char*>(decrypted->data()),
        decrypted->size());
    return payloadText.find(kMarker) != std::string_view::npos;
}

std::optional<std::vector<std::uint8_t>> MakeSubPacketStream(
    std::span<const bahamut::protocol::SubPacket> packets)
{
    std::vector<std::uint8_t> bytes;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> serialized = bahamut::protocol::SerializeSubPacket(packet);
        if (!serialized.has_value())
        {
            return std::nullopt;
        }

        bytes.insert(bytes.end(), serialized->begin(), serialized->end());
    }

    return bytes;
}

TEST_CASE("Client secure crypto round-trips the original bytes", "[common][client-parser]")
{
    bahamut::crypto::LobbySecureKeyResult key =
        bahamut::crypto::DeriveLobbySecureBlowfishKey("Test Ticket Phrase", 0x88776655);
    BAHAMUT_REQUIRE(key.Succeeded(), "client key derivation should succeed");

    const std::vector<std::uint8_t> plaintext = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18
    };

    bahamut::crypto::LobbySecureBufferResult encrypted =
        bahamut::crypto::EncryptLobbySecureBlocks(key.key, plaintext);
    BAHAMUT_REQUIRE(encrypted.Succeeded(), "client-path encrypt should succeed");

    bahamut::crypto::LobbySecureBufferResult decrypted =
        bahamut::crypto::DecryptLobbySecureBlocks(key.key, encrypted.bytes);

    BAHAMUT_REQUIRE(decrypted.Succeeded(), "client-path decrypt should succeed");
    BAHAMUT_REQUIRE(decrypted.bytes == plaintext, "client-path round trip should recover the original bytes");
    BAHAMUT_REQUIRE(encrypted.bytes != plaintext, "client-path encrypt should transform the bytes");
}

TEST_CASE("Server-built acknowledgement validates through the client path", "[common][client-parser]")
{
    bahamut::protocol::lobby::SecurityHandshakePacket handshake;
    handshake.ticketPhrase = "Test Ticket Phrase";
    handshake.clientNumber = 0x88776655;

    bahamut::lobby::LobbySecureAcknowledgementBuildResult built =
        bahamut::lobby::BuildSecureConnectionAcknowledgement(handshake);
    BAHAMUT_REQUIRE(built.Succeeded(), "server-side acknowledgement build should succeed");

    BAHAMUT_REQUIRE(ValidateSecureConnectionAcknowledgement(built.bytes, handshake.ticketPhrase, handshake.clientNumber), "client validation should decrypt the server-built acknowledgement");
}

TEST_CASE("Server-built acknowledgement is rejected with the wrong key", "[common][client-parser]")
{
    bahamut::protocol::lobby::SecurityHandshakePacket handshake;
    handshake.ticketPhrase = "Test Ticket Phrase";
    handshake.clientNumber = 0x88776655;

    bahamut::lobby::LobbySecureAcknowledgementBuildResult built =
        bahamut::lobby::BuildSecureConnectionAcknowledgement(handshake);
    BAHAMUT_REQUIRE(built.Succeeded(), "server-side acknowledgement build should succeed for the wrong-key case");

    BAHAMUT_REQUIRE(!ValidateSecureConnectionAcknowledgement(built.bytes, "Different Ticket Phrase", handshake.clientNumber), "client validation should reject an acknowledgement decrypted with the wrong key");
}

TEST_CASE("Client session packet round-trips through the server parser", "[common][client-parser]")
{
    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::lobby::BuildSessionPacket(7, "active-session-token", "1.23b");
    BAHAMUT_REQUIRE(built.has_value(), "session packet build should succeed");

    bahamut::protocol::lobby::SessionPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSessionPacket(*built);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built session packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 7, "built session packet should round-trip the sequence");
    BAHAMUT_REQUIRE(parsed.packet->session == "active-session-token", "built session packet should round-trip the session token");
    BAHAMUT_REQUIRE(parsed.packet->version == "1.23b", "built session packet should round-trip the version");
}

TEST_CASE("Client get-characters packet carries the get characters opcode", "[common][client-parser]")
{
    std::optional<bahamut::protocol::SubPacket> built = bahamut::protocol::lobby::BuildGetCharactersPacket();
    BAHAMUT_REQUIRE(built.has_value(), "get characters packet build should succeed");

    BAHAMUT_REQUIRE(built->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::GetCharacters), "built get characters packet should carry the get characters opcode");
}

TEST_CASE("Client select-character packet round-trips through the server parser", "[common][client-parser]")
{
    bahamut::protocol::lobby::SelectCharacterPacket request;
    request.sequence    = 17;
    request.characterId = 100;
    request.unknownId   = 0;
    request.ticket      = 123456789;

    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::lobby::BuildSelectCharacterPacket(request);
    BAHAMUT_REQUIRE(built.has_value(), "select character packet build should succeed");

    bahamut::protocol::lobby::SelectCharacterPacketParseResult parsed =
        bahamut::protocol::lobby::ParseSelectCharacterPacket(*built);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built select character packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 17, "built select character packet should round-trip the sequence");
    BAHAMUT_REQUIRE(parsed.packet->characterId == 100, "built select character packet should round-trip the character id");
    BAHAMUT_REQUIRE(parsed.packet->ticket == 123456789, "built select character packet should round-trip the ticket");
}

TEST_CASE("Client parses an account list built by the server", "[common][client-parser]")
{
    const std::vector<bahamut::protocol::lobby::AccountListEntry> accounts{
        { 1, "FINAL FANTASY XIV" }
    };

    std::optional<std::vector<bahamut::protocol::SubPacket>> built =
        bahamut::protocol::lobby::BuildAccountListPackets(9, accounts);
    BAHAMUT_REQUIRE((built.has_value() && built->size() == 1), "account list build should produce one subpacket for one account");

    bahamut::protocol::lobby::AccountListPageParseResult parsed =
        bahamut::protocol::lobby::ParseAccountListPacket((*built)[0]);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built account list packet should parse");
    BAHAMUT_REQUIRE(parsed.page->sequence == 9, "parsed account list page should round-trip the sequence");
    BAHAMUT_REQUIRE(parsed.page->accounts.size() == 1, "parsed account list page should contain one account");
    BAHAMUT_REQUIRE(parsed.page->accounts[0].id == 1, "parsed account list page should round-trip the account id");
    BAHAMUT_REQUIRE(parsed.page->accounts[0].name == "FINAL FANTASY XIV", "parsed account list page should round-trip the account name");
}

TEST_CASE("Client parses an empty account list built by the server", "[common][client-parser]")
{
    std::optional<std::vector<bahamut::protocol::SubPacket>> built =
        bahamut::protocol::lobby::BuildAccountListPackets(3, {});
    BAHAMUT_REQUIRE((built.has_value() && built->size() == 1), "empty account list build should still produce one subpacket");

    bahamut::protocol::lobby::AccountListPageParseResult parsed =
        bahamut::protocol::lobby::ParseAccountListPacket((*built)[0]);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built empty account list packet should parse");
    BAHAMUT_REQUIRE(parsed.page->accounts.empty(), "parsed empty account list page should have no accounts");
}

TEST_CASE("Client parses a character list built by the server", "[common][client-parser]")
{
    bahamut::protocol::lobby::CharacterListEntry character;
    character.id             = 100;
    character.currentZoneId  = 23001;
    character.name           = "Aldric";
    character.worldName      = "Rabanastre";
    character.isLegacy       = true;
    character.renameRequired = false;
    character.appearanceData = { 1, 2, 3, 4, 5, 6, 7, 8 };

    const std::vector<bahamut::protocol::lobby::CharacterListEntry> characters{ character };
    std::optional<std::vector<bahamut::protocol::SubPacket>>        built =
        bahamut::protocol::lobby::BuildCharacterListPackets(5, characters);
    BAHAMUT_REQUIRE((built.has_value() && !built->empty()), "character list build should produce at least one subpacket");

    std::vector<bahamut::protocol::lobby::CharacterListEntry> parsedCharacters;
    for (const bahamut::protocol::SubPacket& subPacket : *built)
    {
        bahamut::protocol::lobby::CharacterListPageParseResult page =
            bahamut::protocol::lobby::ParseCharacterListPacket(subPacket);
        BAHAMUT_REQUIRE(page.Succeeded(), "built character list packet should parse");

        for (bahamut::protocol::lobby::CharacterListEntry& entry : page.page->characters)
        {
            parsedCharacters.push_back(std::move(entry));
        }
    }

    BAHAMUT_REQUIRE(parsedCharacters.size() == 1, "parsed character list should skip the empty filler slot and keep one real character");

    const bahamut::protocol::lobby::CharacterListEntry& parsed = parsedCharacters[0];
    BAHAMUT_REQUIRE(parsed.id == 100, "parsed character should round-trip the character id");
    BAHAMUT_REQUIRE(parsed.currentZoneId == 23001, "parsed character should round-trip the current zone id");
    BAHAMUT_REQUIRE(parsed.name == "Aldric", "parsed character should round-trip the name");
    BAHAMUT_REQUIRE(parsed.worldName == "Rabanastre", "parsed character should round-trip the world name");
    BAHAMUT_REQUIRE(parsed.isLegacy, "parsed character should round-trip the legacy flag");
    BAHAMUT_REQUIRE(!parsed.renameRequired, "parsed character should round-trip the rename flag");
    BAHAMUT_REQUIRE(parsed.appearanceData == character.appearanceData, "parsed character should round-trip the appearance bytes");
}

TEST_CASE("Client parses a select-character confirm built by the server", "[common][client-parser]")
{
    bahamut::protocol::lobby::SelectCharacterConfirmPacket confirm;
    confirm.sequence              = 42;
    confirm.admissionCredential   = 777;
    confirm.characterId           = 100;
    confirm.sessionToken          = "confirmed-session-token";
    confirm.worldAddress          = "127.0.0.1";
    confirm.worldPort             = 54992;
    confirm.selectCharacterTicket = 123456789;

    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::lobby::BuildSelectCharacterConfirmPacket(confirm);
    BAHAMUT_REQUIRE(built.has_value(), "select character confirm build should succeed");

    bahamut::protocol::lobby::SelectCharacterConfirmParseResult parsed =
        bahamut::protocol::lobby::ParseSelectCharacterConfirmPacket(*built);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built select character confirm packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 42, "parsed confirm should round-trip the sequence");
    BAHAMUT_REQUIRE(parsed.packet->admissionCredential == 777, "parsed confirm should round-trip the admission credential");
    BAHAMUT_REQUIRE(parsed.packet->characterId == 100, "parsed confirm should round-trip the character id");
    BAHAMUT_REQUIRE(parsed.packet->sessionToken == "confirmed-session-token", "parsed confirm should round-trip the session token");
    BAHAMUT_REQUIRE(parsed.packet->worldAddress == "127.0.0.1", "parsed confirm should round-trip the world address");
    BAHAMUT_REQUIRE(parsed.packet->worldPort == 54992, "parsed confirm should round-trip the world port");
    BAHAMUT_REQUIRE(parsed.packet->selectCharacterTicket == 123456789, "parsed confirm should round-trip the select character ticket");
}

TEST_CASE("Client parses an error packet built by the server", "[common][client-parser]")
{
    bahamut::protocol::lobby::ErrorPacket errorPacket;
    errorPacket.sequence   = 11;
    errorPacket.errorCode  = 0;
    errorPacket.statusCode = 0;
    errorPacket.textId     = 13001;
    errorPacket.message    = "World Does not exist or is inactive.";

    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::lobby::BuildErrorPacket(errorPacket);
    BAHAMUT_REQUIRE(built.has_value(), "error packet build should succeed");

    bahamut::protocol::lobby::ErrorPacketParseResult parsed =
        bahamut::protocol::lobby::ParseErrorPacket(*built);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built error packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 11, "parsed error packet should round-trip the sequence");
    BAHAMUT_REQUIRE(parsed.packet->textId == 13001, "parsed error packet should round-trip the text id");
    BAHAMUT_REQUIRE(parsed.packet->message == "World Does not exist or is inactive.", "parsed error packet should round-trip the message");
}

TEST_CASE("Client login packet round-trips through the server parser", "[common][client-parser]")
{
    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::map::BuildLoginPacket(0x100, 1);
    BAHAMUT_REQUIRE(built.has_value(), "login packet build should succeed");

    bahamut::protocol::map::LanguageCodePacketParseResult parsed =
        bahamut::protocol::map::ParseLanguageCodePacket(*built);

    BAHAMUT_REQUIRE(built->GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login), "built login packet should carry the login opcode");
    BAHAMUT_REQUIRE(built->header.targetId == 0x100, "built login packet should target its own session id");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "built login packet should parse as a language code packet");
    BAHAMUT_REQUIRE(parsed.packet->languageCode == 1, "built login packet should round-trip the language code");
}

TEST_CASE("Client zone-in-complete packet round-trips through the server parser", "[common][client-parser]")
{
    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::map::BuildZoneInCompletePacket(0x100, 0x6A0565BB, 0x0000010A);
    BAHAMUT_REQUIRE(built.has_value(), "zone-in-complete packet build should succeed");

    bahamut::protocol::map::ZoneInCompletePacketParseResult parsed =
        bahamut::protocol::map::ParseZoneInCompletePacket(*built);

    BAHAMUT_REQUIRE(built->header.targetId == 0x100, "built zone-in-complete packet should target its own session id");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "built zone-in-complete packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->timestamp == 0x6A0565BB, "built zone-in-complete packet should round-trip the timestamp");
    BAHAMUT_REQUIRE(parsed.packet->unknown == 0x0000010A, "built zone-in-complete packet should round-trip the unknown field");
}

// Golden wire vector, verbatim from a retail c2s 0x0007 sample
// (retail derived/payload_samples.json, samples/c2s/0x0007,
// gridania_to_coerthas.pcapng): bytes this codebase did not produce.
TEST_CASE("Client zone-in-complete packet matches the retail bytes", "[common][client-parser]")
{
    constexpr std::uint32_t kRetailTimestamp = 0x50e0f4a1;

    const std::array<std::uint8_t, 24> expected{
        0x14, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa1, 0xf4, 0xe0, 0x50, 0x00, 0x00, 0x00, 0x00, 0xa1, 0xf4, 0xe0, 0x50, 0xff, 0xff, 0xff, 0xff
    };

    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::map::BuildZoneInCompletePacket(
            0x100,
            kRetailTimestamp,
            bahamut::protocol::map::kZoneInCompleteRetailUnknown,
            kRetailTimestamp);
    BAHAMUT_REQUIRE(built.has_value(), "zone-in-complete retail vector should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        bahamut::protocol::SerializeSubPacket(*built);
    BAHAMUT_REQUIRE((bytes.has_value() && bytes->size() == 0x28), "zone-in-complete retail vector should serialize to 40 bytes");

    BAHAMUT_REQUIRE(std::equal(expected.begin(), expected.end(), bytes->begin() + bahamut::protocol::kSubPacketHeaderSize), "zone-in-complete packet should match the retail wire bytes");
}

TEST_CASE("Client parses set-map evidence built by the server", "[common][client-parser]")
{
    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::protocol::map::BuildSetMapPacket(0x100, 42, 166);
    BAHAMUT_REQUIRE(built.has_value(), "set map packet build should succeed");

    bahamut::protocol::map::SetMapEvidenceParseResult parsed =
        bahamut::protocol::map::ParseSetMapEvidence(*built);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built set map packet should parse as zone-in evidence");
    BAHAMUT_REQUIRE(parsed.packet->regionValue == 42, "parsed set map evidence should round-trip the first field");
    BAHAMUT_REQUIRE(parsed.packet->zoneId == 166, "parsed set map evidence should round-trip the second field");
}

TEST_CASE("Client set-map evidence parse rejects other opcodes", "[common][client-parser]")
{
    std::optional<bahamut::protocol::SubPacket> pong =
        bahamut::protocol::map::BuildPongPacket(0x100, 0x1234);
    BAHAMUT_REQUIRE(pong.has_value(), "pong packet build should succeed");

    BAHAMUT_REQUIRE(!bahamut::protocol::map::ParseSetMapEvidence(*pong).Succeeded(), "set map evidence parse should reject a differently-opcoded packet");
}

TEST_CASE("Client drives the real lobby processor through an encrypted conversation", "[common][client-parser]")
{
    constexpr std::string_view kTicketPhrase = "Test Ticket Phrase";
    constexpr std::uint32_t    kClientNumber = 0x12345678;

    bahamut::db::testing::ScopedKeyedFakeDatabase fakeDb;

    fakeDb.db.onSelect(
        std::string(bahamut::auth::kSelectAccountIdFromSessionSql),
        { "account_id" },
        { bahamut::db::testing::Row{ static_cast<std::int64_t>(42) } });

    fakeDb.db.onSelect(
        std::string(bahamut::lobby::kGetActiveWorldsSql),
        { "id", "name", "address", "port", "list_position", "character_count", "max_characters", "is_active" },
        { bahamut::db::testing::Row{
            static_cast<std::int64_t>(1),
            std::string("Rabanastre"),
            std::string("127.0.0.1"),
            static_cast<std::int64_t>(54992),
            static_cast<std::int64_t>(1),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(1) } });

    fakeDb.db.onSelect(
        std::string(bahamut::lobby::kGetCharactersForUserSql),
        { "id", "slot", "server_id", "name", "is_legacy", "rename_required", "current_zone_id", "guardian", "birth_month", "birth_day", "initial_town", "tribe", "main_skill", "main_skill_level", "size" },
        { bahamut::db::testing::Row{
            static_cast<std::int64_t>(100),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(1),
            std::string("Aldric"),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(23001),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            bahamut::db::testing::Cell{} } });

    fakeDb.db.onSelect(std::string(bahamut::lobby::kGetReservedNamesForUserSql), { "name" }, {});
    fakeDb.db.onSelect(
        std::string(bahamut::lobby::kGetRetainersForUserSql),
        { "character_id", "id", "name", "rename_required" },
        {});

    fakeDb.db.onSelect(
        std::string(bahamut::lobby::kGetSelectedWorldEndpointSql),
        { "id", "server_id", "name", "address", "port" },
        { bahamut::db::testing::Row{
            static_cast<std::int64_t>(100),
            static_cast<std::int64_t>(1),
            std::string("Rabanastre"),
            std::string("127.0.0.1"),
            static_cast<std::int64_t>(54992) } });
    fakeDb.db.onUpdate(std::string(bahamut::lobby::kDeletePendingWorldSessionKeysSql), 0);
    fakeDb.db.onUpdate(std::string(bahamut::lobby::kInsertWorldSessionKeysSql), 2);

    bahamut::lobby::LobbyClientSession session;

    const std::vector<std::uint8_t> handshakeBytes = MakeSecurityHandshakeBytes(kTicketPhrase, kClientNumber);

    bahamut::lobby::LobbyPacketProcessorResult handshakeResult =
        bahamut::lobby::ProcessLobbyBasePacket(handshakeBytes, session);
    BAHAMUT_REQUIRE(handshakeResult.Succeeded(), "conversation test handshake should process");

    bahamut::crypto::LobbySecureKeyResult key =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(kTicketPhrase, kClientNumber);
    BAHAMUT_REQUIRE(key.Succeeded(), "conversation test key derivation should succeed");

    auto sendAndDecrypt = [&](const bahamut::protocol::SubPacket& subPacket, std::size_t expectedPacketCount)
        -> std::optional<std::vector<bahamut::protocol::BasePacket>>
    {
        std::optional<std::vector<std::uint8_t>> requestBytes =
            BuildEncryptedLobbyRequestBytes(key.key, { subPacket });
        BAHAMUT_REQUIRE(requestBytes.has_value(), "conversation test request should build");

        bahamut::lobby::LobbyPacketProcessorResult processed =
            bahamut::lobby::ProcessLobbyBasePacket(*requestBytes, session);
        BAHAMUT_REQUIRE(processed.Succeeded(), "conversation test request should process");
        BAHAMUT_REQUIRE(processed.packets.size() == expectedPacketCount, "conversation test response should have the expected packet count");

        std::vector<bahamut::protocol::BasePacket> decrypted;
        for (const bahamut::protocol::BasePacket& packet : processed.packets)
        {
            std::optional<std::vector<std::uint8_t>> rawBytes = bahamut::protocol::SerializeBasePacket(packet);
            BAHAMUT_REQUIRE(rawBytes.has_value(), "conversation test response should serialize");

            std::optional<bahamut::protocol::BasePacket> result =
                DecryptEncryptedLobbyBasePacketBytes(key.key, *rawBytes);
            BAHAMUT_REQUIRE(result.has_value(), "conversation test response should decrypt through the client-side decoder");

            decrypted.push_back(std::move(*result));
        }

        return decrypted;
    };

    std::optional<bahamut::protocol::SubPacket> sessionSubPacket =
        bahamut::protocol::lobby::BuildSessionPacket(1, "active-session-token", "1.23b");
    BAHAMUT_REQUIRE(sessionSubPacket.has_value(), "conversation test session subpacket should build");

    std::optional<std::vector<bahamut::protocol::BasePacket>> sessionDecrypted =
        sendAndDecrypt(*sessionSubPacket, 1);
    REQUIRE(sessionDecrypted.has_value());

    BAHAMUT_REQUIRE((*sessionDecrypted)[0].subPackets.size() == 1, "decrypted session response should contain one subpacket");
    BAHAMUT_REQUIRE((*sessionDecrypted)[0].subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::AccountList), "decrypted session response should be an account list");

    std::optional<bahamut::protocol::SubPacket> getCharactersSubPacket =
        bahamut::protocol::lobby::BuildGetCharactersPacket();
    BAHAMUT_REQUIRE(getCharactersSubPacket.has_value(), "conversation test get characters subpacket should build");

    std::optional<std::vector<bahamut::protocol::BasePacket>> getCharactersDecrypted =
        sendAndDecrypt(*getCharactersSubPacket, 4);
    REQUIRE(getCharactersDecrypted.has_value());

    static constexpr std::array<bahamut::protocol::LobbyOpcode, 4> kExpectedOpcodes{
        bahamut::protocol::LobbyOpcode::WorldList,
        bahamut::protocol::LobbyOpcode::ImportList,
        bahamut::protocol::LobbyOpcode::RetainerList,
        bahamut::protocol::LobbyOpcode::CharacterList
    };

    std::vector<bahamut::protocol::lobby::CharacterListEntry> parsedCharacters;
    for (std::size_t index = 0; index < kExpectedOpcodes.size(); ++index)
    {
        const bahamut::protocol::BasePacket& decrypted = (*getCharactersDecrypted)[index];
        BAHAMUT_REQUIRE((!decrypted.subPackets.empty() && decrypted.subPackets.front().GameOpcode() == static_cast<std::uint16_t>(kExpectedOpcodes[index])), "decrypted get characters response should preserve list opcode ordering");

        if (kExpectedOpcodes[index] == bahamut::protocol::LobbyOpcode::CharacterList)
        {
            for (const bahamut::protocol::SubPacket& subPacket : decrypted.subPackets)
            {
                bahamut::protocol::lobby::CharacterListPageParseResult page =
                    bahamut::protocol::lobby::ParseCharacterListPacket(subPacket);
                BAHAMUT_REQUIRE(page.Succeeded(), "decrypted character list subpacket should parse");

                for (bahamut::protocol::lobby::CharacterListEntry& entry : page.page->characters)
                {
                    parsedCharacters.push_back(std::move(entry));
                }
            }
        }
    }

    BAHAMUT_REQUIRE((parsedCharacters.size() == 1 && parsedCharacters[0].id == 100), "decrypted character list should contain the fake repository's one character");

    bahamut::protocol::lobby::SelectCharacterPacket selectRequest;
    selectRequest.sequence    = 1;
    selectRequest.characterId = parsedCharacters[0].id;
    selectRequest.unknownId   = 0;
    selectRequest.ticket      = 1;

    std::optional<bahamut::protocol::SubPacket> selectSubPacket =
        bahamut::protocol::lobby::BuildSelectCharacterPacket(selectRequest);
    BAHAMUT_REQUIRE(selectSubPacket.has_value(), "conversation test select character subpacket should build");

    std::optional<std::vector<bahamut::protocol::BasePacket>> selectDecrypted =
        sendAndDecrypt(*selectSubPacket, 1);
    REQUIRE(selectDecrypted.has_value());

    const bahamut::protocol::BasePacket& selectResponsePacket = (*selectDecrypted)[0];
    BAHAMUT_REQUIRE(selectResponsePacket.subPackets.size() == 1, "decrypted select character response should contain one subpacket");
    BAHAMUT_REQUIRE(selectResponsePacket.subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacterConfirm), "decrypted select character response should be a select character confirm");

    bahamut::protocol::lobby::SelectCharacterConfirmParseResult confirm =
        bahamut::protocol::lobby::ParseSelectCharacterConfirmPacket(selectResponsePacket.subPackets[0]);

    BAHAMUT_REQUIRE(confirm.Succeeded(), "decrypted select character confirm should parse");
    BAHAMUT_REQUIRE(confirm.packet->characterId == 100, "decrypted select character confirm should report the selected character id");
    BAHAMUT_REQUIRE(confirm.packet->worldAddress == "127.0.0.1", "decrypted select character confirm should report the world address");
    BAHAMUT_REQUIRE(confirm.packet->worldPort == 54992, "decrypted select character confirm should report the world port");
}

void AppendMapRuntimeResult(
    bahamut::map::MapRuntimeResult& result,
    bahamut::map::MapRuntimeResult  next)
{
    result.events.insert(
        result.events.end(),
        std::make_move_iterator(next.events.begin()),
        std::make_move_iterator(next.events.end()));
    result.backendSends.insert(
        result.backendSends.end(),
        std::make_move_iterator(next.backendSends.begin()),
        std::make_move_iterator(next.backendSends.end()));

    const std::size_t clientSendOffset       = result.clientSends.size();
    const std::size_t zoneInClientSendOffset = result.zoneInClientSends.size();

    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(next.clientSends.begin()),
        std::make_move_iterator(next.clientSends.end()));
    result.eventStates.insert(
        result.eventStates.end(),
        std::make_move_iterator(next.eventStates.begin()),
        std::make_move_iterator(next.eventStates.end()));
    for (bahamut::map::ZoneInClientSendSegment segment : next.zoneInClientSendSegments)
    {
        segment.clientSendInsertIndex += clientSendOffset;
        segment.zoneInClientSendOffset += zoneInClientSendOffset;
        result.zoneInClientSendSegments.push_back(segment);
    }
    result.zoneInClientSends.insert(
        result.zoneInClientSends.end(),
        std::make_move_iterator(next.zoneInClientSends.begin()),
        std::make_move_iterator(next.zoneInClientSends.end()));
    result.zoneInPlans.insert(
        result.zoneInPlans.end(),
        std::make_move_iterator(next.zoneInPlans.begin()),
        std::make_move_iterator(next.zoneInPlans.end()));
    result.zoneInDispatchIntents.insert(
        result.zoneInDispatchIntents.end(),
        std::make_move_iterator(next.zoneInDispatchIntents.begin()),
        std::make_move_iterator(next.zoneInDispatchIntents.end()));
    result.zoneInRuntimeActions.insert(
        result.zoneInRuntimeActions.end(),
        std::make_move_iterator(next.zoneInRuntimeActions.begin()),
        std::make_move_iterator(next.zoneInRuntimeActions.end()));
    result.deferredZoneInDispatchIntents.insert(
        result.deferredZoneInDispatchIntents.end(),
        std::make_move_iterator(next.deferredZoneInDispatchIntents.begin()),
        std::make_move_iterator(next.deferredZoneInDispatchIntents.end()));

    if (next.error != bahamut::map::MapRuntimeError::None)
    {
        result.error                      = next.error;
        result.packetError                = next.packetError;
        result.parseError                 = next.parseError;
        result.zoneInError                = next.zoneInError;
        result.playerRegistryError        = next.playerRegistryError;
        result.zoneInDispatchError        = next.zoneInDispatchError;
        result.zoneInApplyError           = next.zoneInApplyError;
        result.characterRepositoryError   = next.characterRepositoryError;
        result.achievementRepositoryError = next.achievementRepositoryError;
        result.luaRuntimeStatus           = std::move(next.luaRuntimeStatus);
    }

    result.bytesRead += next.bytesRead;
}

bahamut::map::MapRuntimeResult DispatchWorldBackendSendToMap(
    bahamut::map::MapRuntime&       mapRuntime,
    const bahamut::ipc::AnyMessage& message)
{
    if (std::holds_alternative<bahamut::ipc::SessionBegin>(message))
    {
        return mapRuntime.ProcessSessionBegin(std::get<bahamut::ipc::SessionBegin>(message));
    }
    if (std::holds_alternative<bahamut::ipc::SessionEnd>(message))
    {
        return mapRuntime.ProcessSessionEnd(std::get<bahamut::ipc::SessionEnd>(message));
    }
    if (std::holds_alternative<bahamut::ipc::PartySync>(message))
    {
        return mapRuntime.Social().ProcessPartySync(std::get<bahamut::ipc::PartySync>(message));
    }
    if (std::holds_alternative<bahamut::ipc::MapDrainPendingSends>(message))
    {
        return mapRuntime.ProcessDrainPendingSends(std::get<bahamut::ipc::MapDrainPendingSends>(message).sessionId);
    }
    if (std::holds_alternative<bahamut::ipc::ClientPacketRelay>(message))
    {
        return mapRuntime.ProcessClientPacketStream(std::get<bahamut::ipc::ClientPacketRelay>(message).stream);
    }

    return bahamut::map::MapRuntimeResult{};
}

TEST_CASE("Client drives the real world and map processors to login ready", "[common][client-parser]")
{
    constexpr std::uint32_t kSessionId = 0x100;
    constexpr std::uint32_t kZoneId    = 166;

    bahamut::world::RouteTable routeTable;
    {
        std::vector<bahamut::ServerZoneRecord> records = {
            { kZoneId, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } }
        };
        bahamut::world::RouteTableBuildResult routeResult = bahamut::world::BuildRouteTable(records);
        BAHAMUT_REQUIRE(routeResult.Succeeded(), "login conversation route table should build");
        routeTable = std::move(*routeResult.table);
    }

    bahamut::world::WorldClientSessionRegistry worldRegistry;

    std::optional<bahamut::protocol::SubPacket> sessionFrame =
        bahamut::tests::harness::BuildSessionIdFrame(kSessionId);
    std::optional<std::vector<std::uint8_t>> sessionFrameBytes =
        sessionFrame.has_value() ? BuildWorldRequestBytes({ *sessionFrame }) : std::nullopt;
    BAHAMUT_REQUIRE(sessionFrameBytes.has_value(), "login conversation client session-ID frame bytes should build");

    bahamut::world::WorldPacketProcessorResult sessionFrameResult = bahamut::world::ProcessWorldClientBasePacket(
        *sessionFrameBytes,
        worldRegistry,
        routeTable,
        kZoneId,
        std::nullopt);
    BAHAMUT_REQUIRE(sessionFrameResult.Succeeded(), "login conversation world should accept the client session-ID frame");

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::map::BuildLoginPacket(kSessionId, 1);
    std::optional<std::vector<std::uint8_t>> loginBytes =
        login.has_value() ? BuildWorldRequestBytes({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "login conversation client login bytes should build");

    bahamut::world::WorldPacketProcessorResult loginResult = bahamut::world::ProcessWorldClientBasePacket(
        *loginBytes,
        worldRegistry,
        routeTable,
        kZoneId,
        bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId });
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "login conversation world should forward the client login");
    BAHAMUT_REQUIRE(!loginResult.backendSends.empty(), "login conversation world login should produce backend sends for map");

    bahamut::test::TestChar characterFixture = bahamut::test::TestChar::Create(
        bahamut::test::MakeTestCharacter(2, kSessionId, "Test Player"));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime mapRuntime(zoneRegistry);

    bahamut::map::MapRuntimeResult mapResult =
        mapRuntime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kSessionId, true });
    for (const bahamut::world::BackendSend& send : loginResult.backendSends)
    {
        AppendMapRuntimeResult(mapResult, DispatchWorldBackendSendToMap(mapRuntime, send.message));
    }

    BAHAMUT_REQUIRE(mapResult.Succeeded(), "login conversation map should process the client's login to LoginReady");

    const bool sawLoginReady = std::any_of(
        mapResult.events.begin(),
        mapResult.events.end(),
        [](const bahamut::map::MapPacketProcessorEvent& event)
        {
            return event.action == bahamut::map::MapSessionAction::LoginReady;
        });

    std::optional<bahamut::protocol::map::SetMapEvidence> zoneInEvidence;
    for (const bahamut::protocol::SubPacket& subPacket : mapResult.zoneInClientSends)
    {
        bahamut::protocol::map::SetMapEvidenceParseResult parsed =
            bahamut::protocol::map::ParseSetMapEvidence(subPacket);
        if (parsed.Succeeded())
        {
            zoneInEvidence = *parsed.packet;
            break;
        }
    }

    BAHAMUT_REQUIRE(sawLoginReady, "login conversation map should surface a LoginReady event");
    BAHAMUT_REQUIRE(zoneInEvidence.has_value(), "login conversation map zone-in should include the client-parseable SetMap evidence");
    BAHAMUT_REQUIRE(zoneInEvidence->zoneId == kZoneId, "login conversation SetMap evidence should report the session's zone");

    std::optional<bahamut::protocol::SubPacket> zoneInComplete =
        bahamut::protocol::map::BuildZoneInCompletePacket(kSessionId, 0x6A0565BB, 0x0000010A);
    std::vector<bahamut::protocol::SubPacket> zoneInCompletePackets;
    if (zoneInComplete.has_value())
    {
        zoneInCompletePackets.push_back(*zoneInComplete);
    }
    std::optional<std::vector<std::uint8_t>> zoneInCompleteBytes =
        zoneInComplete.has_value() ? MakeSubPacketStream(zoneInCompletePackets) : std::nullopt;
    BAHAMUT_REQUIRE(zoneInCompleteBytes.has_value(), "login conversation client zone-in-complete bytes should build");

    bahamut::map::MapRuntimeResult zoneInCompleteResult =
        mapRuntime.ProcessClientPacketStream(*zoneInCompleteBytes);

    BAHAMUT_REQUIRE(zoneInCompleteResult.Succeeded(), "login conversation map should accept the client's zone-in-complete ack");
}

} // namespace
