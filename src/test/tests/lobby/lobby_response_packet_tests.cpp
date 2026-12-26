#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "packets/c2s/0x000b_character_modify.h"
#include "packets/s2c/0x0002_error.h"
#include "packets/s2c/0x000c_account_list.h"
#include "packets/s2c/0x000d_character_list.h"
#include "packets/s2c/0x000e_chara_creator.h"
#include "packets/s2c/0x000f_select_character_confirm.h"
#include "packets/s2c/0x0015_world_list.h"
#include "packets/s2c/0x0016_import_list.h"
#include "packets/s2c/0x0017_retainer_list.h"
#include "packets/support/wire_util.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace
{

bool HasLobbyRouting(const bahamut::protocol::SubPacket& packet, bahamut::protocol::LobbyOpcode opcode)
{
    return packet.header.sourceId == bahamut::protocol::lobby::kLobbyActorId && packet.header.targetId == bahamut::protocol::lobby::kLobbyActorId && packet.GameOpcode() == static_cast<std::uint16_t>(opcode);
}

std::string TrimNullPaddedString(const std::vector<std::uint8_t>& bytes)
{
    std::size_t size = 0;
    while (size < bytes.size() && bytes[size] != 0)
    {
        ++size;
    }

    return std::string(reinterpret_cast<const char*>(bytes.data()), size);
}

bahamut::protocol::ByteReader MakeReaderAt(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    return bahamut::protocol::ByteReader(
        std::span<const std::uint8_t>(packet.payload.data() + offset, packet.payload.size() - offset));
}

std::size_t ClientLobbyDecryptFloor(std::size_t encryptedBodySize)
{
    return encryptedBodySize & ~static_cast<std::size_t>(0x1F);
}

TEST_CASE("Account list packet builds the default account", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::AccountListEntry> accounts = {
        { 1, "FINAL FANTASY XIV" }
    };

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildAccountListPackets(7, accounts, 99);

    BAHAMUT_REQUIRE(packets.has_value(), "account list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 1, "single account should fit in one account list packet");

    const bahamut::protocol::SubPacket& packet = (*packets)[0];
    bahamut::protocol::ByteReader       reader(packet.payload);

    std::optional<std::uint64_t>             sequence        = reader.ReadUInt64();
    std::optional<std::uint8_t>              listTracker     = reader.ReadUInt8();
    std::optional<std::uint8_t>              accountCount    = reader.ReadUInt8();
    std::optional<std::uint8_t>              region          = reader.ReadUInt8();
    std::optional<std::uint8_t>              unknown         = reader.ReadUInt8();
    std::optional<std::uint32_t>             reserved        = reader.ReadUInt32();
    std::optional<std::uint32_t>             accountId       = reader.ReadUInt32();
    std::optional<std::uint32_t>             accountReserved = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> accountName     = reader.ReadBytes(0x40);

    std::string_view accountNameView(
        reinterpret_cast<const char*>(accountName->data()),
        std::string_view("FINAL FANTASY XIV").size());

    BAHAMUT_REQUIRE(HasLobbyRouting(packet, bahamut::protocol::LobbyOpcode::AccountList), "account list packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet.header.subpacketSize == 0x2A0, "account list wire size should include 0x280 payload");
    BAHAMUT_REQUIRE(packet.payload.size() == bahamut::protocol::lobby::kAccountListPayloadSize, "account list payload should preserve chunk size");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 99, "account list packet should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "account list should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "final single account list tracker should be 1");
    BAHAMUT_REQUIRE(accountCount == 1, "account list should write chunk account count");
    BAHAMUT_REQUIRE(region == bahamut::protocol::lobby::kAccountListRegionByte, "account list should write the region byte");
    BAHAMUT_REQUIRE(unknown == bahamut::protocol::lobby::kAccountListUnknownByte, "account list should write the unknown header byte");
    BAHAMUT_REQUIRE(reserved == 0, "account list reserved field should be zero");
    BAHAMUT_REQUIRE(accountId == 1, "account list should write account id");
    BAHAMUT_REQUIRE(accountReserved == 0, "account list account reserved field should be zero");
    BAHAMUT_REQUIRE(accountName.has_value(), "account list should include account name bytes");
    BAHAMUT_REQUIRE(accountNameView == "FINAL FANTASY XIV", "account list should write padded account name");
}

TEST_CASE("Account list packet writes the retail byte layout", "[lobby][lobby-response-packet]")
{
    const std::vector<bahamut::protocol::lobby::AccountListEntry> accounts = {
        { 0x11223344, "Account" }
    };

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildAccountListPackets(0x0102030405060708, accounts);
    BAHAMUT_REQUIRE((packets.has_value() && packets->size() == 1), "account list should build one packet");

    std::vector<std::uint8_t> expected = {
        0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, // sequence
        0x01,
        0x01,
        0x02,
        0x99, // tracker, count, region, unknown
        0x00,
        0x00,
        0x00,
        0x00,
        0x44,
        0x33,
        0x22,
        0x11,
        0x00,
        0x00,
        0x00,
        0x00, // record at 0x10
        'A',
        'c',
        'c',
        'o',
        'u',
        'n',
        't'
    };
    expected.resize(0x280, 0);
    BAHAMUT_REQUIRE((*packets)[0].payload == expected, "account list payload bytes should match the retail layout");

    std::optional<std::vector<bahamut::protocol::SubPacket>> empty =
        bahamut::protocol::lobby::BuildAccountListPackets(0x0102030405060708, {});
    BAHAMUT_REQUIRE((empty.has_value() && empty->size() == 1), "empty account list should build one packet");

    std::vector<std::uint8_t> expectedEmpty = {
        0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x01, 0x00, 0x02, 0x99, 0x00, 0x00, 0x00, 0x00
    };
    expectedEmpty.resize(0x210, 0);
    BAHAMUT_REQUIRE((*empty)[0].payload == expectedEmpty, "empty account list payload bytes should match the retail layout");
}

TEST_CASE("Account list packet chunks after eight accounts", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::AccountListEntry> accounts;
    for (std::uint32_t id = 1; id <= 9; ++id)
    {
        accounts.push_back({ id, "FINAL FANTASY XIV" });
    }

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildAccountListPackets(7, accounts);

    BAHAMUT_REQUIRE(packets.has_value(), "chunked account list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 2, "nine accounts should split into two account list packets");

    bahamut::protocol::ByteReader firstReader((*packets)[0].payload);
    bahamut::protocol::ByteReader secondReader((*packets)[1].payload);
    std::optional<std::uint64_t>  firstSequence  = firstReader.ReadUInt64();
    std::optional<std::uint8_t>   firstTracker   = firstReader.ReadUInt8();
    std::optional<std::uint8_t>   firstCount     = firstReader.ReadUInt8();
    std::optional<std::uint64_t>  secondSequence = secondReader.ReadUInt64();
    std::optional<std::uint8_t>   secondTracker  = secondReader.ReadUInt8();
    std::optional<std::uint8_t>   secondCount    = secondReader.ReadUInt8();

    BAHAMUT_REQUIRE((firstSequence == 7 && secondSequence == 7), "account list chunks should preserve sequence");
    BAHAMUT_REQUIRE(firstTracker == 0, "first non-final account list tracker should be 0");
    BAHAMUT_REQUIRE(firstCount == bahamut::protocol::lobby::kAccountListMaxPerPacket, "first account list chunk should contain max accounts");
    BAHAMUT_REQUIRE(secondTracker == 17, "second final account list tracker should preserve tracker math");
    BAHAMUT_REQUIRE(secondCount == 1, "second account list chunk should contain remaining account");
}

TEST_CASE("Account list packet rejects an overflowing page count", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::AccountListEntry> justFits;
    for (std::uint32_t id = 1; id <= 128; ++id)
    {
        justFits.push_back({ id, "FINAL FANTASY XIV" });
    }

    std::vector<bahamut::protocol::lobby::AccountListEntry> overflows = justFits;
    overflows.push_back({ 129, "FINAL FANTASY XIV" });

    std::optional<std::vector<bahamut::protocol::SubPacket>> fitting =
        bahamut::protocol::lobby::BuildAccountListPackets(7, justFits);
    std::optional<std::vector<bahamut::protocol::SubPacket>> overflowing =
        bahamut::protocol::lobby::BuildAccountListPackets(7, overflows);

    BAHAMUT_REQUIRE((fitting.has_value() && fitting->size() == 16), "128 accounts should fill 16 packets without overflowing the tracker byte");
    BAHAMUT_REQUIRE(!overflowing.has_value(), "129 accounts should fail to build rather than wrap the tracker byte");
}

TEST_CASE("An empty account list packet uses the empty payload size", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::AccountListEntry> accounts;

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildAccountListPackets(7, accounts);

    BAHAMUT_REQUIRE(packets.has_value(), "empty account list packet should build");
    BAHAMUT_REQUIRE(packets->size() == 1, "empty account list should build one packet");

    bahamut::protocol::ByteReader reader((*packets)[0].payload);
    std::optional<std::uint64_t>  sequence     = reader.ReadUInt64();
    std::optional<std::uint8_t>   listTracker  = reader.ReadUInt8();
    std::optional<std::uint8_t>   accountCount = reader.ReadUInt8();

    BAHAMUT_REQUIRE((*packets)[0].header.subpacketSize == 0x230, "empty account list wire size should include 0x210 payload");
    BAHAMUT_REQUIRE((*packets)[0].payload.size() == bahamut::protocol::lobby::kEmptyAccountListPayloadSize, "empty account list should preserve empty payload size");
    BAHAMUT_REQUIRE(sequence == 7, "empty account list should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "empty account list tracker should be final");
    BAHAMUT_REQUIRE(accountCount == 0, "empty account list should write zero count");
}

TEST_CASE("Account list packet rejects an invalid name", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::AccountListEntry> accounts = {
        { 1, std::string(0x41, 'x') }
    };

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildAccountListPackets(7, accounts);

    BAHAMUT_REQUIRE(!packets.has_value(), "account list should reject names longer than fixed field");
}

TEST_CASE("Lobby error packet builds an expired session error", "[lobby][lobby-response-packet]")
{
    bahamut::protocol::lobby::ErrorPacket error;
    error.sequence = 7;
    error.textId   = 13001;
    error.message  = "Your session has expired, please login again.";

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::lobby::BuildErrorPacket(error, 99);

    BAHAMUT_REQUIRE(packet.has_value(), "error packet should build");

    bahamut::protocol::ByteReader            reader(packet->payload);
    std::optional<std::uint64_t>             sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>             errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>             statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>             textId     = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> message    = reader.ReadBytes(error.message.size());
    std::string_view                         messageView(reinterpret_cast<const char*>(message->data()), message->size());

    BAHAMUT_REQUIRE(HasLobbyRouting(*packet, bahamut::protocol::LobbyOpcode::Error), "error packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x230, "error packet wire size should include 0x210 payload");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::lobby::kErrorPacketPayloadSize, "error packet should preserve payload size");
    BAHAMUT_REQUIRE(packet->gameMessage->timestamp == 99, "error packet should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "error packet should preserve sequence");
    BAHAMUT_REQUIRE(errorCode == 0, "expired session error should preserve error code");
    BAHAMUT_REQUIRE(statusCode == 0, "expired session error should preserve status code");
    BAHAMUT_REQUIRE(textId == 13001, "expired session error should preserve text id");
    BAHAMUT_REQUIRE(messageView == error.message, "error packet should write message bytes");
}

TEST_CASE("Lobby error packet rejects an oversized message", "[lobby][lobby-response-packet]")
{
    bahamut::protocol::lobby::ErrorPacket error;
    error.sequence = 7;
    error.message  = std::string(bahamut::protocol::lobby::kErrorPacketPayloadSize, 'x');

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::lobby::BuildErrorPacket(error);

    BAHAMUT_REQUIRE(!packet.has_value(), "error packet should reject messages that overflow fixed payload");
}

TEST_CASE("World list packet builds a world entry", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::WorldListEntry> worlds = {
        { 1, 3, 2, "Rabanastre" }
    };

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildWorldListPackets(7, worlds, 99);

    BAHAMUT_REQUIRE(packets.has_value(), "world list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 1, "single world should fit in one packet");

    const bahamut::protocol::SubPacket&      packet = (*packets)[0];
    bahamut::protocol::ByteReader            reader(packet.payload);
    std::optional<std::uint64_t>             sequence     = reader.ReadUInt64();
    std::optional<std::uint8_t>              listTracker  = reader.ReadUInt8();
    std::optional<std::uint32_t>             worldCount   = reader.ReadUInt32();
    std::optional<std::uint8_t>              reserved0    = reader.ReadUInt8();
    std::optional<std::uint16_t>             reserved1    = reader.ReadUInt16();
    std::optional<std::uint16_t>             worldId      = reader.ReadUInt16();
    std::optional<std::uint16_t>             listPosition = reader.ReadUInt16();
    std::optional<std::uint32_t>             population   = reader.ReadUInt32();
    std::optional<std::uint64_t>             reserved2    = reader.ReadUInt64();
    std::optional<std::vector<std::uint8_t>> worldName =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyWorldNameSize);

    BAHAMUT_REQUIRE(worldName.has_value(), "world list should include world name bytes");

    BAHAMUT_REQUIRE(HasLobbyRouting(packet, bahamut::protocol::LobbyOpcode::WorldList), "world list packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet.header.subpacketSize == 0x230, "world list wire size should include 0x210 payload");
    BAHAMUT_REQUIRE(packet.payload.size() == bahamut::protocol::lobby::kWorldListPayloadSize, "world list payload should preserve chunk size");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 99, "world list packet should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "world list should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "final single world list tracker should be 1");
    BAHAMUT_REQUIRE(worldCount == 1, "world list should write chunk world count");
    BAHAMUT_REQUIRE((reserved0 == 0 && reserved1 == 0 && reserved2 == 0), "world list reserved fields should be zero");
    BAHAMUT_REQUIRE(worldId == 1, "world list should write world id");
    BAHAMUT_REQUIRE(listPosition == 3, "world list should write list position");
    BAHAMUT_REQUIRE(population == 2, "world list should write population");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*worldName) == "Rabanastre", "world list should write padded world name");
}

TEST_CASE("World list packet chunks after six worlds", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::WorldListEntry> worlds;
    for (std::uint32_t id = 1; id <= 7; ++id)
    {
        worlds.push_back({ id, static_cast<std::uint16_t>(id), 2, "Rabanastre" });
    }

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildWorldListPackets(7, worlds);

    BAHAMUT_REQUIRE(packets.has_value(), "chunked world list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 2, "seven worlds should split into two world list packets");

    bahamut::protocol::ByteReader firstReader((*packets)[0].payload);
    bahamut::protocol::ByteReader secondReader((*packets)[1].payload);
    std::optional<std::uint64_t>  firstSequence  = firstReader.ReadUInt64();
    std::optional<std::uint8_t>   firstTracker   = firstReader.ReadUInt8();
    std::optional<std::uint32_t>  firstCount     = firstReader.ReadUInt32();
    std::optional<std::uint64_t>  secondSequence = secondReader.ReadUInt64();
    std::optional<std::uint8_t>   secondTracker  = secondReader.ReadUInt8();
    std::optional<std::uint32_t>  secondCount    = secondReader.ReadUInt32();

    BAHAMUT_REQUIRE((firstSequence == 7 && secondSequence == 7), "world list chunks should preserve sequence");
    BAHAMUT_REQUIRE(firstTracker == 0, "first non-final world list tracker should be 0");
    BAHAMUT_REQUIRE(firstCount == bahamut::protocol::lobby::kWorldListMaxPerPacket, "first world list chunk should contain max worlds");
    BAHAMUT_REQUIRE(secondTracker == 13, "second final world list tracker should preserve tracker math");
    BAHAMUT_REQUIRE(secondCount == 1, "second world list chunk should contain remaining world");
}

TEST_CASE("Character list packet builds an existing slot and a new slot", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::CharacterListEntry> characters;
    bahamut::protocol::lobby::CharacterListEntry              character;
    character.id             = 100;
    character.currentZoneId  = 23001;
    character.name           = "Alice";
    character.worldName      = "Rabanastre";
    character.isLegacy       = true;
    character.renameRequired = true;
    character.appearanceData = { 0xAA, 0xBB };
    characters.push_back(character);

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildCharacterListPackets(9, characters, 77);

    BAHAMUT_REQUIRE(packets.has_value(), "character list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 1, "one character plus new slot should fit in one packet");

    const bahamut::protocol::SubPacket&      packet = (*packets)[0];
    bahamut::protocol::ByteReader            reader(packet.payload);
    std::optional<std::uint64_t>             sequence      = reader.ReadUInt64();
    std::optional<std::uint8_t>              listTracker   = reader.ReadUInt8();
    std::optional<std::uint32_t>             entryCount    = reader.ReadUInt32();
    std::optional<std::uint8_t>              reserved0     = reader.ReadUInt8();
    std::optional<std::uint16_t>             reserved1     = reader.ReadUInt16();
    std::optional<std::uint32_t>             entryKey      = reader.ReadUInt32();
    std::optional<std::uint32_t>             characterId   = reader.ReadUInt32();
    std::optional<std::uint8_t>              slot          = reader.ReadUInt8();
    std::optional<std::uint8_t>              options       = reader.ReadUInt8();
    std::optional<std::uint16_t>             entryReserved = reader.ReadUInt16();
    std::optional<std::uint32_t>             zoneId        = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> characterName =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyCharacterNameSize);
    std::optional<std::vector<std::uint8_t>> worldName =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyCharacterWorldNameSize);
    std::optional<std::vector<std::uint8_t>> appearance = reader.ReadBytes(3);

    bahamut::protocol::ByteReader newSlotReader =
        MakeReaderAt(packet, 0x10 + bahamut::protocol::lobby::kCharacterListEntrySize);
    std::optional<std::uint32_t> newEntryKey    = newSlotReader.ReadUInt32();
    std::optional<std::uint32_t> newCharacterId = newSlotReader.ReadUInt32();
    std::optional<std::uint8_t>  newSlot        = newSlotReader.ReadUInt8();
    std::optional<std::uint8_t>  newOptions     = newSlotReader.ReadUInt8();

    BAHAMUT_REQUIRE(characterName.has_value(), "character list should include character name bytes");
    BAHAMUT_REQUIRE(worldName.has_value(), "character list should include world name bytes");
    BAHAMUT_REQUIRE(appearance.has_value(), "character list should include appearance bytes");

    BAHAMUT_REQUIRE(HasLobbyRouting(packet, bahamut::protocol::LobbyOpcode::CharacterList), "character list packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet.header.subpacketSize == 0x3D0, "character list wire size should include 0x3B0 payload");
    BAHAMUT_REQUIRE(packet.payload.size() == bahamut::protocol::lobby::kCharacterListPayloadSize, "character list payload should preserve chunk size");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 77, "character list packet should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 9, "character list should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "final single character list tracker should be 1");
    BAHAMUT_REQUIRE(entryCount == 2, "character list should include existing character and new slot");
    BAHAMUT_REQUIRE((reserved0 == 0 && reserved1 == 0), "character list header reserved fields should be zero");
    BAHAMUT_REQUIRE((entryKey == 1 && entryReserved == 0), "character list entry should write its slot key and a zero reserved field");
    BAHAMUT_REQUIRE(characterId == 100, "character list should write character id");
    BAHAMUT_REQUIRE(slot == 0, "character list should write character slot");
    BAHAMUT_REQUIRE(options == 0x0A, "character list should write rename and legacy option flags");
    BAHAMUT_REQUIRE(zoneId == 23001, "character list should write current zone id");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*characterName) == "Alice", "character list should write padded character name");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*worldName) == "Rabanastre", "character list should write padded world name");
    BAHAMUT_REQUIRE(((*appearance)[0] == 0xAA && (*appearance)[1] == 0xBB && (*appearance)[2] == 0), "character list should write NUL-terminated appearance bytes");
    BAHAMUT_REQUIRE((newEntryKey == 2 && newCharacterId == 0), "character list new slot should have its own key and no character id");
    BAHAMUT_REQUIRE((newSlot == 1 && newOptions == 0), "character list new slot should preserve new slot fields");
}

TEST_CASE("Character list packet gives every record its own key", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::CharacterListEntry> characters(2);
    characters[0].id   = 100;
    characters[0].name = "Alice";
    characters[1].id   = 101;
    characters[1].name = "Aldric";

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildCharacterListPackets(9, characters, 77);

    BAHAMUT_REQUIRE((packets.has_value() && packets->size() == 2), "two characters plus new slot should build two packets");

    bahamut::protocol::ByteReader firstReader  = MakeReaderAt((*packets)[0], 0x10);
    bahamut::protocol::ByteReader secondReader = MakeReaderAt((*packets)[0], 0x10 + bahamut::protocol::lobby::kCharacterListEntrySize);
    bahamut::protocol::ByteReader newReader    = MakeReaderAt((*packets)[1], 0x10);

    BAHAMUT_REQUIRE(firstReader.ReadUInt32() == 1U, "first character should carry key 1");
    BAHAMUT_REQUIRE(secondReader.ReadUInt32() == 2U, "second character should carry key 2");
    BAHAMUT_REQUIRE(newReader.ReadUInt32() == 3U, "new slot in the second packet should carry key 3");
}

TEST_CASE("Character list packet terminates the world name inside its field", "[lobby][lobby-response-packet]")
{
    for (const std::string_view worldName : { std::string_view("FifteenLetterWd"), std::string_view("TwentyLetterWorldNam") })
    {
        bahamut::protocol::lobby::CharacterListEntry character;
        character.id             = 100;
        character.name           = "Alice";
        character.worldName      = worldName;
        character.appearanceData = { 'w', 'A', 'Q', 'A' };

        const std::vector<bahamut::protocol::lobby::CharacterListEntry> characters{ character };
        std::optional<std::vector<bahamut::protocol::SubPacket>>        packets =
            bahamut::protocol::lobby::BuildCharacterListPackets(9, characters, 77);
        BAHAMUT_REQUIRE((packets.has_value() && packets->size() == 1), "a long world name should not fail the character list");

        const std::vector<std::uint8_t>& payload = packets->front().payload;
        BAHAMUT_REQUIRE((payload[0x10 + 0x3E] == static_cast<std::uint8_t>(worldName[14]) && payload[0x10 + 0x3F] == 0), "world name should keep 15 characters and a NUL");
        BAHAMUT_REQUIRE((payload[0x10 + 0x40] == 'w' && payload[0x10 + 0x43] == 'A' && payload[0x10 + 0x44] == 0), "appearance string should start right after the world name");

        bahamut::protocol::lobby::CharacterListPageParseResult parsed =
            bahamut::protocol::lobby::ParseCharacterListPacket(packets->front());
        BAHAMUT_REQUIRE((parsed.Succeeded() && parsed.page->characters.size() == 1), "character list should parse");
        BAHAMUT_REQUIRE(parsed.page->characters[0].worldName == worldName.substr(0, 15), "parsed world name should keep 15 characters");
        BAHAMUT_REQUIRE(parsed.page->characters[0].appearanceData == character.appearanceData, "parsed appearance should round-trip");
    }
}

TEST_CASE("Character list packet keeps a NUL after the appearance string", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::CharacterListEntry> characters(1);
    characters[0].id   = 100;
    characters[0].name = "Alice";

    constexpr std::size_t kAppearanceCapacity = bahamut::protocol::lobby::kCharacterListEntrySize - 0x40;
    characters[0].appearanceData.assign(kAppearanceCapacity - 1, 'A');
    BAHAMUT_REQUIRE(bahamut::protocol::lobby::BuildCharacterListPackets(9, characters).has_value(), "an appearance string with room for its NUL should build");

    characters[0].appearanceData.push_back('A');
    BAHAMUT_REQUIRE(!bahamut::protocol::lobby::BuildCharacterListPackets(9, characters).has_value(), "an appearance string without room for its NUL should fail");
}

TEST_CASE("Character list packet preserves the service login entry stride", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::CharacterListEntry> characters;
    for (std::uint32_t index = 0; index < 9; ++index)
    {
        bahamut::protocol::lobby::CharacterListEntry character;
        character.id             = 100 + index;
        character.currentZoneId  = 23001 + index;
        character.name           = "Alice";
        character.worldName      = "Rabanastre";
        character.appearanceData = { static_cast<std::uint8_t>(index) };
        characters.push_back(character);
    }

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildCharacterListPackets(9, characters, 77);

    BAHAMUT_REQUIRE(packets.has_value(), "max character list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 4, "eight visible characters should build four two-entry packets");

    constexpr std::size_t                 kCharacterListHeaderSize = 0x10;
    constexpr std::size_t                 kSlotOffsetInEntry       = 0x08;
    constexpr std::size_t                 kZoneOffsetInEntry       = 0x0C;
    constexpr std::array<std::uint8_t, 4> kExpectedTrackers        = { 0, 4, 8, 13 };

    for (std::size_t packetIndex = 0; packetIndex < packets->size(); ++packetIndex)
    {
        const bahamut::protocol::SubPacket& packet = (*packets)[packetIndex];
        bahamut::protocol::ByteReader       headerReader(packet.payload);
        std::optional<std::uint64_t>        sequence    = headerReader.ReadUInt64();
        std::optional<std::uint8_t>         listTracker = headerReader.ReadUInt8();
        std::optional<std::uint32_t>        entryCount  = headerReader.ReadUInt32();

        BAHAMUT_REQUIRE(HasLobbyRouting(packet, bahamut::protocol::LobbyOpcode::CharacterList), "max character list chunk should use character list opcode");
        BAHAMUT_REQUIRE(sequence == 9, "max character list chunk should preserve sequence");
        BAHAMUT_REQUIRE(listTracker == kExpectedTrackers[packetIndex], "max character list chunk should preserve tracker");
        BAHAMUT_REQUIRE(entryCount == 2, "max character list chunk should contain two entries");

        for (std::size_t localIndex = 0; localIndex < 2; ++localIndex)
        {
            const std::size_t visibleIndex = (packetIndex * 2) + localIndex;
            const std::size_t entryOffset =
                kCharacterListHeaderSize + (localIndex * bahamut::protocol::lobby::kCharacterListEntrySize);
            bahamut::protocol::ByteReader entryReader = MakeReaderAt(packet, entryOffset);
            std::optional<std::uint32_t>  key         = entryReader.ReadUInt32();
            std::optional<std::uint32_t>  characterId = entryReader.ReadUInt32();
            std::optional<std::uint8_t>   slot        = entryReader.ReadUInt8();
            std::optional<std::uint8_t>   options     = entryReader.ReadUInt8();
            bahamut::protocol::ByteReader zoneReader  = MakeReaderAt(packet, entryOffset + kZoneOffsetInEntry);
            std::optional<std::uint32_t>  zoneId      = zoneReader.ReadUInt32();

            BAHAMUT_REQUIRE(key == visibleIndex + 1, "max character list entry should write a key unique across chunks");
            BAHAMUT_REQUIRE(characterId == 100 + visibleIndex, "max character list entry should preserve capped character id");
            BAHAMUT_REQUIRE(slot == visibleIndex, "max character list entry should write slot at ServiceLogin match-key offset");
            BAHAMUT_REQUIRE(options == 0, "max character list entry should not invent option flags");
            BAHAMUT_REQUIRE(zoneId == 23001 + visibleIndex, "max character list entry should preserve zone at stride-relative offset");
            BAHAMUT_REQUIRE(packet.payload[entryOffset + kSlotOffsetInEntry] == visibleIndex, "max character list raw slot byte should sit at entry-relative 0x08");
        }
    }
}

TEST_CASE("Import list packet builds an import name", "[lobby][lobby-response-packet]")
{
    std::vector<std::string> names = { "Alice" };

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildImportListPackets(11, names, 33);

    BAHAMUT_REQUIRE(packets.has_value(), "import list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 1, "single import name should fit in one packet");

    const bahamut::protocol::SubPacket&      packet = (*packets)[0];
    bahamut::protocol::ByteReader            reader(packet.payload);
    std::optional<std::uint64_t>             sequence     = reader.ReadUInt64();
    std::optional<std::uint8_t>              listTracker  = reader.ReadUInt8();
    std::optional<std::uint32_t>             nameCount    = reader.ReadUInt32();
    std::optional<std::uint8_t>              reserved0    = reader.ReadUInt8();
    std::optional<std::uint16_t>             reserved1    = reader.ReadUInt16();
    std::optional<std::uint32_t>             entryUnknown = reader.ReadUInt32();
    std::optional<std::uint32_t>             entryIndex   = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> importName =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyImportNameSize);

    BAHAMUT_REQUIRE(importName.has_value(), "import list should include import name bytes");

    BAHAMUT_REQUIRE(HasLobbyRouting(packet, bahamut::protocol::LobbyOpcode::ImportList), "import list packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet.header.subpacketSize == 0x230, "import list wire size should include 0x210 payload");
    BAHAMUT_REQUIRE(packet.payload.size() == bahamut::protocol::lobby::kImportListPayloadSize, "import list payload should preserve chunk size");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 33, "import list packet should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 11, "import list should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "final single import list tracker should be 1");
    BAHAMUT_REQUIRE(nameCount == 1, "import list should write chunk name count");
    BAHAMUT_REQUIRE((reserved0 == 0 && reserved1 == 0), "import list reserved fields should be zero");
    BAHAMUT_REQUIRE((entryUnknown == 0 && entryIndex == 0), "import list entry metadata should match");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*importName) == "Alice Last", "import list should append Last to one-part import names");
}

TEST_CASE("An empty retainer list packet builds a placeholder", "[lobby][lobby-response-packet]")
{
    std::vector<bahamut::protocol::lobby::RetainerListEntry> retainers;

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::lobby::BuildRetainerListPackets(0, retainers, 33);

    BAHAMUT_REQUIRE(packets.has_value(), "empty retainer list packets should build");
    BAHAMUT_REQUIRE(packets->size() == 1, "empty retainer list should build one packet");

    const bahamut::protocol::SubPacket& packet = (*packets)[0];
    bahamut::protocol::ByteReader       reader(packet.payload);
    std::optional<std::uint64_t>        sequence      = reader.ReadUInt64();
    std::optional<std::uint8_t>         listTracker   = reader.ReadUInt8();
    std::optional<std::uint32_t>        retainerCount = reader.ReadUInt32();
    std::optional<std::uint8_t>         reserved0     = reader.ReadUInt8();
    std::optional<std::uint16_t>        reserved1     = reader.ReadUInt16();

    BAHAMUT_REQUIRE(HasLobbyRouting(packet, bahamut::protocol::LobbyOpcode::RetainerList), "retainer list packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet.header.subpacketSize == 0x230, "retainer list wire size should include 0x210 payload");
    BAHAMUT_REQUIRE(packet.payload.size() == bahamut::protocol::lobby::kRetainerListPayloadSize, "retainer list payload should preserve chunk size");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 33, "retainer list packet should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 0, "retainer list should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "empty retainer list tracker should be final");
    BAHAMUT_REQUIRE(retainerCount == 0, "empty retainer list should write zero count");
    BAHAMUT_REQUIRE((reserved0 == 0 && reserved1 == 0), "retainer list reserved fields should be zero");
}

TEST_CASE("Chara creator packet builds its payload", "[lobby][lobby-response-packet]")
{
    bahamut::protocol::lobby::CharaCreatorPacket creator;
    creator.sequence      = 0x0102030405060708ULL;
    creator.command       = bahamut::protocol::lobby::kCharacterModifyCommandReserve;
    creator.pid           = 4;
    creator.cid           = 0x200;
    creator.slot          = 3;
    creator.flags         = 0x02;
    creator.ticket        = 1;
    creator.characterName = "Aldric Prime";
    creator.worldName     = "Rabanastre";

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::lobby::BuildCharaCreatorPacket(creator, 44);

    BAHAMUT_REQUIRE(packet.has_value(), "chara creator packet should build");

    bahamut::protocol::ByteReader            reader(packet->payload);
    std::optional<std::uint64_t>             sequence = reader.ReadUInt64();
    std::optional<std::uint8_t>              status0  = reader.ReadUInt8();
    std::optional<std::uint8_t>              status1  = reader.ReadUInt8();
    std::optional<std::uint16_t>             command  = reader.ReadUInt16();
    std::optional<std::uint32_t>             reserved = reader.ReadUInt32();
    std::optional<std::uint32_t>             pid      = reader.ReadUInt32();
    std::optional<std::uint32_t>             cid      = reader.ReadUInt32();
    std::optional<std::uint8_t>              slot     = reader.ReadUInt8();
    std::optional<std::uint8_t>              flags    = reader.ReadUInt8();
    std::optional<std::uint16_t>             slotPad  = reader.ReadUInt16();
    std::optional<std::uint32_t>             ticket   = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> characterName =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyCharaCreatorNameSize);
    std::optional<std::vector<std::uint8_t>> worldName =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyCharaCreatorWorldNameSize);

    BAHAMUT_REQUIRE(characterName.has_value(), "chara creator should include character name bytes");
    BAHAMUT_REQUIRE(worldName.has_value(), "chara creator should include world name bytes");

    BAHAMUT_REQUIRE(HasLobbyRouting(*packet, bahamut::protocol::LobbyOpcode::CharaCreator), "chara creator packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x210, "chara creator wire size should include 0x1F0 payload");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::lobby::kCharaCreatorPayloadSize, "chara creator payload should preserve payload size");
    BAHAMUT_REQUIRE(packet->gameMessage->timestamp == 44, "chara creator should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "chara creator should preserve sequence");
    BAHAMUT_REQUIRE((status0 == 1 && status1 == 1), "chara creator should write status bytes");
    BAHAMUT_REQUIRE(command == bahamut::protocol::lobby::kCharacterModifyCommandReserve, "chara creator should write command");
    BAHAMUT_REQUIRE(reserved == 0, "chara creator reserved field should be zero");
    BAHAMUT_REQUIRE(pid == 4, "chara creator should write pid");
    BAHAMUT_REQUIRE(cid == 0x200, "chara creator should write cid");
    BAHAMUT_REQUIRE((slot == 3 && flags == 0x02 && slotPad == 0), "chara creator should write the slot and its flags");
    BAHAMUT_REQUIRE(ticket == 1, "chara creator should write ticket");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*characterName) == "Aldric Prime", "chara creator should write padded character name");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*worldName) == "Rabanastre", "chara creator should write padded world name");
}

TEST_CASE("Retainer rename chara creator packet builds a no-mutation payload", "[lobby][lobby-response-packet]")
{
    bahamut::protocol::lobby::CharaCreatorPacket creator;
    creator.sequence      = 0x0102030405060708ULL;
    creator.command       = bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer;
    creator.pid           = 0;
    creator.cid           = 0;
    creator.ticket        = 1;
    creator.characterName = "Aldric Prime";
    creator.worldName     = "Rabanastre";

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::lobby::BuildCharaCreatorPacket(creator, 44);

    BAHAMUT_REQUIRE(packet.has_value(), "retainer rename chara creator packet should build");

    bahamut::protocol::ByteReader reader(packet->payload);
    std::optional<std::uint64_t>  sequence = reader.ReadUInt64();
    std::optional<std::uint8_t>   status0  = reader.ReadUInt8();
    std::optional<std::uint8_t>   status1  = reader.ReadUInt8();
    std::optional<std::uint16_t>  command  = reader.ReadUInt16();
    std::optional<std::uint32_t>  reserved = reader.ReadUInt32();
    std::optional<std::uint32_t>  pid      = reader.ReadUInt32();
    std::optional<std::uint32_t>  cid      = reader.ReadUInt32();

    BAHAMUT_REQUIRE(HasLobbyRouting(*packet, bahamut::protocol::LobbyOpcode::CharaCreator), "retainer rename response should use lobby routing actor");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "retainer rename response should preserve sequence");
    BAHAMUT_REQUIRE((status0 == 1 && status1 == 1), "retainer rename response should write status bytes");
    BAHAMUT_REQUIRE(command == bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer, "retainer rename response should write command 0x06");
    BAHAMUT_REQUIRE((reserved == 0 && pid == 0 && cid == 0), "retainer rename response should write zero ids for the log-only branch");
}

TEST_CASE("Select character confirm packet builds its payload", "[lobby][lobby-response-packet]")
{
    bahamut::protocol::lobby::SelectCharacterConfirmPacket confirm;
    confirm.sequence              = 17;
    confirm.admissionCredential   = 777;
    confirm.characterId           = 100;
    confirm.sessionToken          = "token";
    confirm.worldAddress          = "127.0.0.1";
    confirm.worldPort             = 54994;
    confirm.selectCharacterTicket = 123456789;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::lobby::BuildSelectCharacterConfirmPacket(confirm, 44);

    BAHAMUT_REQUIRE(packet.has_value(), "select character confirm packet should build");

    bahamut::protocol::ByteReader            reader(packet->payload);
    std::optional<std::uint64_t>             sequence    = reader.ReadUInt64();
    std::optional<std::uint32_t>             credential  = reader.ReadUInt32();
    std::optional<std::uint32_t>             characterId = reader.ReadUInt32();
    std::optional<std::uint32_t>             reserved    = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> sessionToken =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbySessionTokenConfirmSize);
    std::optional<std::uint16_t>             worldPort = reader.ReadUInt16();
    std::optional<std::vector<std::uint8_t>> worldAddress =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyWorldAddressSize);
    std::optional<std::vector<std::uint8_t>> addressReserved =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbyWorldAddressReservedSize);
    std::optional<std::uint64_t> ticket = reader.ReadUInt64();

    BAHAMUT_REQUIRE(sessionToken.has_value(), "select confirm should include session token bytes");
    BAHAMUT_REQUIRE(worldAddress.has_value(), "select confirm should include world address bytes");

    BAHAMUT_REQUIRE(HasLobbyRouting(*packet, bahamut::protocol::LobbyOpcode::SelectCharacterConfirm), "select confirm packet should use lobby routing actor");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0xB8, "select confirm wire size should include 0x98 payload");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::lobby::kSelectCharacterConfirmPayloadSize, "select confirm payload should preserve payload size");
    BAHAMUT_REQUIRE(packet->gameMessage->timestamp == 44, "select confirm packet should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 17, "select confirm should preserve sequence");
    BAHAMUT_REQUIRE(credential == 777, "select confirm should write admission credential");
    BAHAMUT_REQUIRE(characterId == 100, "select confirm should write character id");
    BAHAMUT_REQUIRE(reserved == 0, "select confirm reserved field should be zero");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*sessionToken) == "token", "select confirm should write padded session token");
    BAHAMUT_REQUIRE(worldPort == 54994, "select confirm should write world port");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*worldAddress) == "127.0.0.1", "select confirm should write padded world address");
    BAHAMUT_REQUIRE(ticket == 123456789, "select confirm should write select character ticket");
}

TEST_CASE("Select character confirm limits the world address to the client copy", "[lobby][lobby-response-packet]")
{
    bahamut::protocol::lobby::SelectCharacterConfirmPacket confirm;
    confirm.sessionToken = "token";
    confirm.worldAddress = std::string(32, 'a');

    BAHAMUT_REQUIRE(bahamut::protocol::lobby::BuildSelectCharacterConfirmPacket(confirm, 44).has_value(), "a 32 character address should fit");

    confirm.worldAddress.push_back('a');
    BAHAMUT_REQUIRE(!bahamut::protocol::lobby::BuildSelectCharacterConfirmPacket(confirm, 44).has_value(), "a longer address would be truncated by the client");
}

TEST_CASE("Select character confirm endpoint fits the client decrypt floor", "[lobby][lobby-response-packet]")
{
    bahamut::protocol::lobby::SelectCharacterConfirmPacket confirm;
    confirm.admissionCredential   = 777;
    confirm.sequence              = 17;
    confirm.characterId           = 100;
    confirm.sessionToken          = "token";
    confirm.worldAddress          = "127.0.0.1";
    confirm.worldPort             = 54994;
    confirm.selectCharacterTicket = 0x0102030405060708ULL;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::lobby::BuildSelectCharacterConfirmPacket(confirm, 44);
    BAHAMUT_REQUIRE(packet.has_value(), "select confirm decrypt-floor packet should build");

    std::optional<std::vector<std::uint8_t>> serialized =
        bahamut::protocol::SerializeSubPacket(*packet);
    BAHAMUT_REQUIRE(serialized.has_value(), "select confirm should serialize for decrypt-floor check");

    constexpr std::size_t kPayloadEndpointEnd =
        sizeof(std::uint64_t) + (sizeof(std::uint32_t) * 3) + bahamut::protocol::lobby::kLobbySessionTokenConfirmSize + sizeof(std::uint16_t) + bahamut::protocol::lobby::kLobbyWorldAddressSize + bahamut::protocol::lobby::kLobbyWorldAddressReservedSize;
    constexpr std::size_t kPayloadTicketOffset = kPayloadEndpointEnd;

    const std::size_t encryptedBodySize =
        packet->header.subpacketSize - bahamut::protocol::kSubPacketHeaderSize;
    const std::size_t clientDecryptFloor = ClientLobbyDecryptFloor(encryptedBodySize);
    const std::size_t endpointEndInEncryptedBody =
        bahamut::protocol::kGameMessageHeaderSize + kPayloadEndpointEnd;
    const std::size_t ticketOffsetInEncryptedBody =
        bahamut::protocol::kGameMessageHeaderSize + kPayloadTicketOffset;
    const std::size_t serializedTicketOffset =
        bahamut::protocol::kSubPacketHeaderSize + ticketOffsetInEncryptedBody;

    bahamut::protocol::ByteReader ticketReader(std::span<const std::uint8_t>(
        serialized->data() + serializedTicketOffset,
        sizeof(std::uint64_t)));
    std::optional<std::uint64_t>  ticket = ticketReader.ReadUInt64();

    BAHAMUT_REQUIRE(encryptedBodySize == 0xA8, "select confirm encrypted body should match 0xA8 continuation body");
    BAHAMUT_REQUIRE(clientDecryptFloor == 0xA0, "client decrypt floor should cover the first 0xA0 encrypted body bytes");
    BAHAMUT_REQUIRE(endpointEndInEncryptedBody == clientDecryptFloor, "select confirm endpoint fields should end at the client decrypt floor");
    BAHAMUT_REQUIRE(ticketOffsetInEncryptedBody == clientDecryptFloor, "select confirm trailing decrypt remainder should begin with echoed select ticket");
    BAHAMUT_REQUIRE(ticket == confirm.selectCharacterTicket, "select confirm trailing remainder should contain only the echoed select ticket field");
}

} // namespace
