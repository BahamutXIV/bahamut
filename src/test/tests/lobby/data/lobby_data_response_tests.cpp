#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "data/lobby_data_response.h"
#include "harness/require.h"
#include "packets/c2s/0x000b_character_modify.h"
#include "packets/s2c/0x000d_character_list.h"
#include "packets/s2c/0x000f_select_character_confirm.h"
#include "packets/support/chara_info.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace
{

std::string TrimNullPaddedString(const std::vector<std::uint8_t>& bytes)
{
    std::size_t size = 0;
    while (size < bytes.size() && bytes[size] != 0)
    {
        ++size;
    }

    return std::string(reinterpret_cast<const char*>(bytes.data()), size);
}

std::vector<std::uint8_t> MakeLengthPrefixedBytes(std::span<const std::uint8_t> bytes)
{
    std::vector<std::uint8_t> encoded;
    std::uint32_t             size = static_cast<std::uint32_t>(bytes.size());
    while (size >= 0x80)
    {
        encoded.push_back(static_cast<std::uint8_t>((size & 0x7F) | 0x80));
        size >>= 7;
    }

    encoded.push_back(static_cast<std::uint8_t>(size));
    encoded.insert(encoded.end(), bytes.begin(), bytes.end());
    return encoded;
}

bahamut::protocol::ByteReader MakeReaderAt(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    return bahamut::protocol::ByteReader(
        std::span<const std::uint8_t>(packet.payload.data() + offset, packet.payload.size() - offset));
}

bool HasOpcode(const bahamut::protocol::SubPacket& packet, bahamut::protocol::LobbyOpcode opcode)
{
    return packet.GameOpcode() == static_cast<std::uint16_t>(opcode);
}

TEST_CASE("Lobby world list response maps a database world", "[lobby][lobby-data-response]")
{
    bahamut::lobby::WorldListEntry world;
    world.id            = 1;
    world.name          = "Rabanastre";
    world.address       = "127.0.0.1";
    world.port          = 54994;
    world.listPosition  = 3;
    world.numCharacters = 44;
    world.maxCharacters = 200;
    world.isActive      = true;

    std::vector<bahamut::lobby::WorldListEntry> worlds = { world };

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildWorldListResponses(7, worlds, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "world list response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "single world response should build one packet");

    const bahamut::protocol::SubPacket&      packet = result.packets[0];
    bahamut::protocol::ByteReader            reader(packet.payload);
    std::optional<std::uint64_t>             sequence       = reader.ReadUInt64();
    std::optional<std::uint8_t>              listTracker    = reader.ReadUInt8();
    std::optional<std::uint32_t>             count          = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> headerReserved = reader.ReadBytes(3);
    std::optional<std::uint16_t>             worldId        = reader.ReadUInt16();
    std::optional<std::uint16_t>             listPosition   = reader.ReadUInt16();
    std::optional<std::uint32_t>             population     = reader.ReadUInt32();

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::WorldList), "world list response should use world list opcode");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 99, "world list response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "world list response should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "world list response should mark final chunk");
    BAHAMUT_REQUIRE(count == 1, "world list response should include one world");
    BAHAMUT_REQUIRE(headerReserved.has_value(), "world list response should include reserved header bytes");
    BAHAMUT_REQUIRE(worldId == 1, "world list response should map world id");
    BAHAMUT_REQUIRE(listPosition == 3, "world list response should map list position");
    BAHAMUT_REQUIRE(population == 2, "world list response should preserve lobby population value");
}

TEST_CASE("Lobby character list response maps world names", "[lobby][lobby-data-response]")
{
    bahamut::lobby::WorldListEntry world;
    world.id   = 2;
    world.name = "Rabanastre";

    bahamut::lobby::CharacterListEntry firstCharacter;
    firstCharacter.id                      = 100;
    firstCharacter.slot                    = 0;
    firstCharacter.serverId                = 2;
    firstCharacter.name                    = "Alice";
    firstCharacter.currentZoneId           = 23001;
    firstCharacter.guardian                = 1;
    firstCharacter.birthMonth              = 1;
    firstCharacter.birthDay                = 1;
    firstCharacter.initialTown             = 1;
    firstCharacter.tribe                   = 1;
    firstCharacter.currentClass            = bahamut::ClassId::Gla;
    firstCharacter.currentLevel            = 1;
    firstCharacter.hasAppearance           = true;
    firstCharacter.appearance.size         = 2;
    firstCharacter.appearance.voice        = 16;
    firstCharacter.appearance.skinColor    = 10;
    firstCharacter.appearance.hairStyle    = 8;
    firstCharacter.appearance.hairColor    = 32;
    firstCharacter.appearance.eyeColor     = 8;
    firstCharacter.appearance.faceType     = 2;
    firstCharacter.appearance.faceEyebrows = 2;
    firstCharacter.appearance.faceEyeShape = 5;
    firstCharacter.appearance.ears         = 1;
    firstCharacter.appearance.mainHand     = 147850310;
    firstCharacter.appearance.head         = 23713;
    firstCharacter.appearance.body         = 1216;
    firstCharacter.appearance.hands        = 5472;
    firstCharacter.appearance.legs         = 10016;
    firstCharacter.appearance.feet         = 1152;
    firstCharacter.appearance.waist        = 6144;

    bahamut::lobby::CharacterListEntry secondCharacter;
    secondCharacter.id            = 101;
    secondCharacter.slot          = 1;
    secondCharacter.serverId      = 9;
    secondCharacter.name          = "Bahamut";
    secondCharacter.currentZoneId = 23002;

    std::vector<bahamut::lobby::WorldListEntry>     worlds     = { world };
    std::vector<bahamut::lobby::CharacterListEntry> characters = { firstCharacter, secondCharacter };

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildCharacterListResponses(9, characters, worlds, 77);

    BAHAMUT_REQUIRE(result.Succeeded(), "character list response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 2, "two characters plus new slot should build two packets");

    const bahamut::protocol::SubPacket& packet = result.packets[0];
    bahamut::protocol::ByteReader       headerReader(packet.payload);
    std::optional<std::uint64_t>        sequence    = headerReader.ReadUInt64();
    std::optional<std::uint8_t>         listTracker = headerReader.ReadUInt8();
    std::optional<std::uint32_t>        count       = headerReader.ReadUInt32();

    constexpr std::size_t kWorldNameOffsetInEntry =
        sizeof(std::uint32_t) + sizeof(std::uint32_t) + sizeof(std::uint8_t) + sizeof(std::uint8_t) + sizeof(std::uint16_t) + sizeof(std::uint32_t) + bahamut::protocol::lobby::kLobbyCharacterNameSize;
    constexpr std::size_t kAppearanceOffsetInEntry =
        kWorldNameOffsetInEntry + bahamut::protocol::lobby::kLobbyCharacterWorldNameSize;

    bahamut::protocol::ByteReader firstWorldReader =
        MakeReaderAt(packet, 0x10 + kWorldNameOffsetInEntry);
    std::optional<std::vector<std::uint8_t>> firstWorldName =
        firstWorldReader.ReadBytes(bahamut::protocol::lobby::kLobbyCharacterWorldNameSize);

    bahamut::protocol::ByteReader secondWorldReader =
        MakeReaderAt(
            packet,
            0x10 + bahamut::protocol::lobby::kCharacterListEntrySize + kWorldNameOffsetInEntry);
    std::optional<std::vector<std::uint8_t>> secondWorldName =
        secondWorldReader.ReadBytes(bahamut::protocol::lobby::kLobbyCharacterWorldNameSize);

    bahamut::protocol::ByteReader firstAppearanceReader =
        MakeReaderAt(packet, 0x10 + kAppearanceOffsetInEntry);
    std::optional<std::vector<std::uint8_t>> firstAppearance =
        firstAppearanceReader.ReadBytes(346);

    bahamut::protocol::ByteReader secondAppearanceReader =
        MakeReaderAt(
            packet,
            0x10 + bahamut::protocol::lobby::kCharacterListEntrySize + kAppearanceOffsetInEntry);
    std::optional<std::vector<std::uint8_t>> secondAppearanceSignature =
        secondAppearanceReader.ReadBytes(6);

    BAHAMUT_REQUIRE(firstWorldName.has_value(), "first character should include world name bytes");
    BAHAMUT_REQUIRE(secondWorldName.has_value(), "second character should include world name bytes");
    BAHAMUT_REQUIRE(firstAppearance.has_value(), "first character should include CharaInfo appearance bytes");
    BAHAMUT_REQUIRE(secondAppearanceSignature.has_value(), "second character should include fallback CharaInfo appearance bytes");

    bahamut::protocol::lobby::CharaInfo expectedCharaInfo;
    expectedCharaInfo.guardian     = firstCharacter.guardian;
    expectedCharaInfo.birthMonth   = firstCharacter.birthMonth;
    expectedCharaInfo.birthDay     = firstCharacter.birthDay;
    expectedCharaInfo.initialTown  = firstCharacter.initialTown;
    expectedCharaInfo.tribe        = firstCharacter.tribe;
    expectedCharaInfo.currentClass = bahamut::ClassIdValue(firstCharacter.currentClass);
    expectedCharaInfo.currentLevel = firstCharacter.currentLevel;
    expectedCharaInfo.appearance   = firstCharacter.appearance;
    std::optional<std::string> expectedAppearance =
        bahamut::protocol::lobby::BuildCharaInfoForCharaList(firstCharacter.name, expectedCharaInfo);
    BAHAMUT_REQUIRE(expectedAppearance.has_value(), "test should build expected persisted appearance data");

    std::vector<std::uint8_t> expectedAppearanceBytes(
        expectedAppearance->begin(),
        expectedAppearance->end());
    expectedAppearanceBytes                                     = MakeLengthPrefixedBytes(expectedAppearanceBytes);
    const std::vector<std::uint8_t> expectedAppearanceSignature = { 0xD8, 0x02, 'w', 'A', 'Q', 'A' };

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::CharacterList), "character list response should use character list opcode");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 77, "character list response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 9, "character list response should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 0, "first character list chunk should not be final");
    BAHAMUT_REQUIRE(count == 2, "first character list response should contain two entries");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*firstWorldName) == "Rabanastre", "character list response should map known world name");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*secondWorldName) == "Unknown", "character list response should use Unknown fallback for missing world");
    BAHAMUT_REQUIRE(*firstAppearance == expectedAppearanceBytes, "character list response should preserve persisted length-prefixed appearance row");
    BAHAMUT_REQUIRE(*secondAppearanceSignature == expectedAppearanceSignature, "character list response should write fallback length-prefixed CharaInfo payload");
}

TEST_CASE("Lobby character list sends a displayable guardian and nameday", "[lobby][lobby-data-response]")
{
    bahamut::lobby::CharacterListEntry character;
    character.id            = 100;
    character.name          = "Alice";
    character.initialTown   = 1;
    character.tribe         = 1;
    character.currentClass  = bahamut::ClassId::Gla;
    character.currentLevel  = 1;
    character.hasAppearance = true;

    // The entry's nameday stays zeroed for both guardians.
    for (std::uint8_t guardian : { std::uint8_t{ 0 }, std::uint8_t{ 13 } })
    {
        character.guardian = guardian;

        std::vector<bahamut::lobby::CharacterListEntry> characters = { character };

        bahamut::lobby::LobbyDataResponseBuildResult result =
            bahamut::lobby::BuildCharacterListResponses(9, characters, {}, 77);
        BAHAMUT_REQUIRE(result.Succeeded(), "character list response should build");

        bahamut::protocol::lobby::CharaInfo expectedCharaInfo;
        expectedCharaInfo.guardian     = 1;
        expectedCharaInfo.birthMonth   = 1;
        expectedCharaInfo.birthDay     = 1;
        expectedCharaInfo.initialTown  = 1;
        expectedCharaInfo.tribe        = 1;
        expectedCharaInfo.currentClass = bahamut::ClassIdValue(bahamut::ClassId::Gla);
        expectedCharaInfo.currentLevel = 1;
        std::optional<std::string> expected =
            bahamut::protocol::lobby::BuildCharaInfoForCharaList("Alice", expectedCharaInfo);
        BAHAMUT_REQUIRE(expected.has_value(), "test should build the expected appearance data");

        const std::vector<std::uint8_t> expectedBytes =
            MakeLengthPrefixedBytes(std::vector<std::uint8_t>(expected->begin(), expected->end()));

        constexpr std::size_t kAppearanceOffsetInEntry =
            sizeof(std::uint32_t) + sizeof(std::uint32_t) + sizeof(std::uint8_t) + sizeof(std::uint8_t) + sizeof(std::uint16_t) + sizeof(std::uint32_t) + bahamut::protocol::lobby::kLobbyCharacterNameSize + bahamut::protocol::lobby::kLobbyCharacterWorldNameSize;
        bahamut::protocol::ByteReader            reader = MakeReaderAt(result.packets[0], 0x10 + kAppearanceOffsetInEntry);
        std::optional<std::vector<std::uint8_t>> sent   = reader.ReadBytes(expectedBytes.size());

        BAHAMUT_REQUIRE(sent == expectedBytes, "an out-of-range guardian and nameday should be sent as 1");
    }
}

TEST_CASE("Lobby import list response builds its packet", "[lobby][lobby-data-response]")
{
    std::vector<std::string> names = { "Alice" };

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildImportListResponses(11, names, 33);

    BAHAMUT_REQUIRE(result.Succeeded(), "import list response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "single import response should build one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.packets[0], bahamut::protocol::LobbyOpcode::ImportList), "import list response should use import list opcode");
    BAHAMUT_REQUIRE(result.packets[0].gameMessage->timestamp == 33, "import list response should preserve timestamp");
}

TEST_CASE("Lobby empty retainer list response builds its packet", "[lobby][lobby-data-response]")
{
    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildRetainerListResponses(0, {}, 33);

    BAHAMUT_REQUIRE(result.Succeeded(), "empty retainer list response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "empty retainer response should build one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.packets[0], bahamut::protocol::LobbyOpcode::RetainerList), "empty retainer response should use retainer list opcode");
    BAHAMUT_REQUIRE(result.packets[0].gameMessage->timestamp == 33, "empty retainer response should preserve timestamp");
}

TEST_CASE("Lobby retainer list response maps a database retainer", "[lobby][lobby-data-response]")
{
    bahamut::lobby::RetainerListEntry retainer;
    retainer.characterId    = 100;
    retainer.id             = 0x200;
    retainer.name           = "Bellkeep";
    retainer.renameRequired = true;

    std::vector<bahamut::lobby::RetainerListEntry> retainers = { retainer };

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildRetainerListResponses(13, retainers, 33);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainer list response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "single retainer response should build one packet");

    const bahamut::protocol::SubPacket& packet = result.packets[0];
    bahamut::protocol::ByteReader       headerReader(packet.payload);
    std::optional<std::uint64_t>        sequence    = headerReader.ReadUInt64();
    std::optional<std::uint8_t>         listTracker = headerReader.ReadUInt8();
    std::optional<std::uint32_t>        count       = headerReader.ReadUInt32();

    bahamut::protocol::ByteReader            entryReader = MakeReaderAt(packet, 0x1C);
    std::optional<std::uint32_t>             retainerId  = entryReader.ReadUInt32();
    std::optional<std::uint32_t>             characterId = entryReader.ReadUInt32();
    std::optional<std::uint16_t>             ownerNumber = entryReader.ReadUInt16();
    std::optional<std::uint16_t>             renameFlags = entryReader.ReadUInt16();
    std::optional<std::uint32_t>             reserved    = entryReader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> name =
        entryReader.ReadBytes(bahamut::protocol::lobby::kLobbyCharacterNameSize);

    BAHAMUT_REQUIRE(name.has_value(), "retainer response should include name bytes");

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::RetainerList), "retainer response should use retainer list opcode");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 33, "retainer response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 13, "retainer response should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "single retainer response should mark final chunk");
    BAHAMUT_REQUIRE(count == 1, "retainer response should include one retainer");
    BAHAMUT_REQUIRE(retainerId == 0x200, "retainer response should map retainer id");
    BAHAMUT_REQUIRE(characterId == 100, "retainer response should map character id");
    BAHAMUT_REQUIRE(ownerNumber == 1, "first retainer of an owner should be number 1");
    BAHAMUT_REQUIRE(renameFlags == 0x04, "retainer response should map renameRequired flag");
    BAHAMUT_REQUIRE(reserved == 0, "retainer response reserved field should be zero");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*name) == "Bellkeep", "retainer response should map name");
}

TEST_CASE("Lobby retainer list numbers retainers from one for each owner", "[lobby][lobby-data-response]")
{
    // Owner 100 spills into the second packet so numbering has to span chunks.
    std::vector<bahamut::lobby::RetainerListEntry> retainers;
    for (std::uint32_t index = 0; index < 11; ++index)
    {
        bahamut::lobby::RetainerListEntry retainer;
        retainer.id          = 0x200 + index;
        retainer.characterId = index < 2 ? 99 : 100;
        retainer.name        = "Bellkeep";
        retainers.push_back(retainer);
    }

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildRetainerListResponses(13, retainers, 33);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainer list response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 2, "eleven retainers should use two packets");

    std::vector<std::uint16_t> numbers;
    for (std::size_t index = 0; index < retainers.size(); ++index)
    {
        bahamut::protocol::ByteReader reader = MakeReaderAt(result.packets[index / 9], 0x1C + (index % 9) * 0x30 + 8);
        std::optional<std::uint16_t>  number = reader.ReadUInt16();
        BAHAMUT_REQUIRE(number.has_value(), "retainer record should carry its number");
        numbers.push_back(*number);
    }

    BAHAMUT_REQUIRE((numbers == std::vector<std::uint16_t>{ 1, 2, 1, 2, 3, 4, 5, 6, 7, 8, 9 }), "retainers should be numbered from one for each owner");
}

TEST_CASE("Lobby world unavailable error response builds an error", "[lobby][lobby-data-response]")
{
    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildWorldUnavailableErrorResponse(17, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "world unavailable response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "world unavailable response should build one packet");

    const bahamut::protocol::SubPacket&      packet = result.packets[0];
    bahamut::protocol::ByteReader            reader(packet.payload);
    std::optional<std::uint64_t>             sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>             errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>             statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>             textId     = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> message =
        reader.ReadBytes(std::string_view(bahamut::lobby::kWorldUnavailableErrorMessage).size());

    BAHAMUT_REQUIRE(message.has_value(), "world unavailable response should include message bytes");

    std::string_view messageView(reinterpret_cast<const char*>(message->data()), message->size());

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::Error), "world unavailable response should use error opcode");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 44, "world unavailable response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 17, "world unavailable response should preserve sequence");
    BAHAMUT_REQUIRE((errorCode == 0 && statusCode == 0), "world unavailable response should preserve zero error codes");
    BAHAMUT_REQUIRE(textId == bahamut::lobby::kWorldUnavailableErrorCode, "world unavailable response should preserve text id");
    BAHAMUT_REQUIRE(messageView == bahamut::lobby::kWorldUnavailableErrorMessage, "world unavailable response should preserve message");
}

bahamut::lobby::LobbyCharaMakeCommand MakeCharacterModifyCommand(std::uint8_t commandId)
{
    bahamut::lobby::LobbyCharaMakeCommand command;
    command.action               = bahamut::lobby::LobbyCharaMakeAction::Reserve;
    command.packet.sequence      = 0x0102030405060708ULL;
    command.packet.command       = commandId;
    command.packet.characterName = "Aldric Prime";
    return command;
}

TEST_CASE("Lobby character modify response builds the chara creator on success", "[lobby][lobby-data-response]")
{
    bahamut::lobby::LobbyCharaMakeCommand command =
        MakeCharacterModifyCommand(bahamut::protocol::lobby::kCharacterModifyCommandReserve);

    bahamut::lobby::LobbyCharaMakeMutationResult mutation;
    mutation.cid       = 0x200;
    mutation.name      = "Aldric Prime";
    mutation.worldName = "Rabanastre";

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildCharaMakeMutationResponse(command, mutation, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "character modify success response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "character modify success should build one packet");

    const bahamut::protocol::SubPacket& packet = result.packets[0];
    bahamut::protocol::ByteReader       reader(packet.payload);
    std::optional<std::uint64_t>        sequence  = reader.ReadUInt64();
    std::optional<std::uint8_t>         status0   = reader.ReadUInt8();
    std::optional<std::uint8_t>         status1   = reader.ReadUInt8();
    std::optional<std::uint16_t>        commandId = reader.ReadUInt16();
    std::optional<std::uint32_t>        reserved  = reader.ReadUInt32();
    std::optional<std::uint32_t>        pid       = reader.ReadUInt32();
    std::optional<std::uint32_t>        cid       = reader.ReadUInt32();

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::CharaCreator), "character modify success should use CharaCreator opcode");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 44, "character modify success should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "character modify success should preserve sequence");
    BAHAMUT_REQUIRE((status0 == 1 && status1 == 1), "character modify success should write status bytes");
    BAHAMUT_REQUIRE(commandId == bahamut::protocol::lobby::kCharacterModifyCommandReserve, "character modify success should preserve command id");
    BAHAMUT_REQUIRE(reserved == 0, "character modify success reserved field should be zero");
    BAHAMUT_REQUIRE(pid == 0, "character modify success should map pid");
    BAHAMUT_REQUIRE(cid == 0x200, "character modify success should map cid");
}

TEST_CASE("Lobby character modify response builds a name-taken error", "[lobby][lobby-data-response]")
{
    bahamut::lobby::LobbyCharaMakeCommand command =
        MakeCharacterModifyCommand(bahamut::protocol::lobby::kCharacterModifyCommandReserve);

    bahamut::lobby::LobbyCharaMakeMutationResult mutation;
    mutation.error = bahamut::lobby::LobbyCharaMakeMutationError::NameTaken;

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildCharaMakeMutationResponse(command, mutation, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "character modify name-taken response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "character modify name-taken should build one packet");

    const bahamut::protocol::SubPacket& packet = result.packets[0];
    bahamut::protocol::ByteReader       reader(packet.payload);
    std::optional<std::uint64_t>        sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>        errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>        statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>        textId     = reader.ReadUInt32();

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::Error), "character modify name-taken should use error opcode");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "character modify name-taken should preserve sequence");
    BAHAMUT_REQUIRE(errorCode == bahamut::lobby::kCharacterNameTakenErrorCode, "character modify name-taken should preserve error code");
    BAHAMUT_REQUIRE(statusCode == 0, "character modify name-taken should preserve zero status code");
    BAHAMUT_REQUIRE(textId == bahamut::lobby::kCharacterNameTakenTextId, "character modify name-taken should preserve text id");
}

TEST_CASE("Lobby character modify response builds an invalid-name error", "[lobby][lobby-data-response]")
{
    bahamut::lobby::LobbyCharaMakeCommand command =
        MakeCharacterModifyCommand(bahamut::protocol::lobby::kCharacterModifyCommandRename);

    bahamut::lobby::LobbyCharaMakeMutationResult mutation;
    mutation.error = bahamut::lobby::LobbyCharaMakeMutationError::InvalidName;

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildCharaMakeMutationResponse(command, mutation, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "character modify invalid-name response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "character modify invalid-name should build one packet");

    const bahamut::protocol::SubPacket& packet = result.packets[0];
    bahamut::protocol::ByteReader       reader(packet.payload);
    std::optional<std::uint64_t>        sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>        errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>        statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>        textId     = reader.ReadUInt32();

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::Error), "character modify invalid-name should use error opcode");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "character modify invalid-name should preserve sequence");
    BAHAMUT_REQUIRE(errorCode == 1003, "character modify invalid-name should use a code the client answers with its own name refusal");
    BAHAMUT_REQUIRE(statusCode == 0, "character modify invalid-name should preserve zero status code");
    BAHAMUT_REQUIRE(textId == 13004, "character modify invalid-name should name text row 13004");
}

TEST_CASE("Lobby select-character confirm response maps the endpoint", "[lobby][lobby-data-response]")
{
    bahamut::lobby::SelectedWorldEndpoint endpoint;
    endpoint.characterId = 100;
    endpoint.serverId    = 2;
    endpoint.worldName   = "Rabanastre";
    endpoint.address     = "127.0.0.1";
    endpoint.port        = 54994;

    bahamut::lobby::LobbyDataResponseBuildResult result =
        bahamut::lobby::BuildSelectCharacterConfirmResponse(17, 777, "token", endpoint, 123456789, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "select character confirm response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "select character confirm response should build one packet");

    const bahamut::protocol::SubPacket&      packet = result.packets[0];
    bahamut::protocol::ByteReader            reader(packet.payload);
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

    BAHAMUT_REQUIRE(sessionToken.has_value(), "select response should include session token bytes");
    BAHAMUT_REQUIRE(worldAddress.has_value(), "select response should include world address bytes");

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::LobbyOpcode::SelectCharacterConfirm), "select response should use select character confirm opcode");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 44, "select response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 17, "select response should preserve sequence");
    BAHAMUT_REQUIRE(credential == 777, "select response should map admission credential");
    BAHAMUT_REQUIRE(characterId == 100, "select response should map selected character id");
    BAHAMUT_REQUIRE(reserved == 0, "select response reserved field should be zero");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*sessionToken) == "token", "select response should map session token");
    BAHAMUT_REQUIRE(worldPort == 54994, "select response should map world port");
    BAHAMUT_REQUIRE(TrimNullPaddedString(*worldAddress) == "127.0.0.1", "select response should map world address");
    BAHAMUT_REQUIRE(ticket == 123456789, "select response should map select character ticket");
}

} // namespace
