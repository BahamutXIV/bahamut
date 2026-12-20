#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "character/chara_make_handler.h"
#include "common/db/fake_database.h"
#include "data/lobby_data.h"
#include "harness/require.h"
#include "settings.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kWorldColumns = {
    "id", "name", "address", "port", "list_position", "character_count", "max_characters", "is_active"
};

const std::vector<std::string> kCharacterColumns = {
    "id", "slot", "server_id", "name", "is_legacy", "rename_required", "current_zone_id", "guardian", "birth_month", "birth_day", "initial_town", "tribe", "main_skill", "main_skill_level", "size", "voice", "skin_color", "hair_style", "hair_color", "hair_highlight_color", "hair_variation", "eye_color", "face_type", "face_eyebrows", "face_eye_shape", "face_iris_size", "face_nose", "face_mouth", "face_features", "ears", "characteristics", "characteristics_color", "main_hand", "off_hand", "head", "body", "hands", "legs", "feet", "waist", "neck", "left_index", "right_index", "left_finger", "right_finger", "left_ear", "right_ear"
};

const std::vector<std::string> kEndpointColumns = { "id", "server_id", "name", "address", "port" };

const std::vector<std::string> kRetainerColumns = { "character_id", "id", "name", "rename_required" };

Row MakeWorldRow(
    std::uint32_t id,
    std::string   name,
    std::string   address,
    std::uint32_t port,
    std::uint32_t listPosition,
    std::uint32_t numCharacters,
    std::uint32_t maxCharacters,
    std::uint32_t isActive)
{
    return Row{
        static_cast<std::int64_t>(id),
        std::move(name),
        std::move(address),
        static_cast<std::int64_t>(port),
        static_cast<std::int64_t>(listPosition),
        static_cast<std::int64_t>(numCharacters),
        static_cast<std::int64_t>(maxCharacters),
        static_cast<std::int64_t>(isActive)
    };
}

Row MakeCharacterRow(
    std::uint32_t id,
    std::uint32_t slot,
    std::uint32_t serverId,
    std::string   name)
{
    return Row{
        static_cast<std::int64_t>(id),
        static_cast<std::int64_t>(slot),
        static_cast<std::int64_t>(serverId),
        std::move(name),
        static_cast<std::int64_t>(1),         // is_legacy
        static_cast<std::int64_t>(0),         // rename_required
        static_cast<std::int64_t>(230),       // current_zone_id
        static_cast<std::int64_t>(2),         // guardian
        static_cast<std::int64_t>(5),         // birth_month
        static_cast<std::int64_t>(8),         // birth_day
        static_cast<std::int64_t>(3),         // initial_town
        static_cast<std::int64_t>(4),         // tribe
        static_cast<std::int64_t>(22),        // main_skill
        static_cast<std::int64_t>(17),        // main_skill_level
        static_cast<std::int64_t>(2),         // size
        static_cast<std::int64_t>(16),        // voice
        static_cast<std::int64_t>(10),        // skin_color
        static_cast<std::int64_t>(8),         // hair_style
        static_cast<std::int64_t>(32),        // hair_color
        static_cast<std::int64_t>(0),         // hair_highlight_color
        static_cast<std::int64_t>(1),         // hair_variation
        static_cast<std::int64_t>(8),         // eye_color
        static_cast<std::int64_t>(2),         // face_type
        static_cast<std::int64_t>(2),         // face_eyebrows
        static_cast<std::int64_t>(5),         // face_eye_shape
        static_cast<std::int64_t>(0),         // face_iris_size
        static_cast<std::int64_t>(1),         // face_nose
        static_cast<std::int64_t>(0),         // face_mouth
        static_cast<std::int64_t>(3),         // face_features
        static_cast<std::int64_t>(1),         // ears
        static_cast<std::int64_t>(4),         // characteristics
        static_cast<std::int64_t>(0),         // characteristics_color
        static_cast<std::int64_t>(147850310), // main_hand
        static_cast<std::int64_t>(0),         // off_hand
        static_cast<std::int64_t>(23713),     // head
        static_cast<std::int64_t>(1216),      // body
        static_cast<std::int64_t>(5472),      // hands
        static_cast<std::int64_t>(10016),     // legs
        static_cast<std::int64_t>(1152),      // feet
        static_cast<std::int64_t>(6144),      // waist
        static_cast<std::int64_t>(0),         // neck
        static_cast<std::int64_t>(0),         // left_index
        static_cast<std::int64_t>(0),         // right_index
        static_cast<std::int64_t>(0),         // left_finger
        static_cast<std::int64_t>(0),         // right_finger
        static_cast<std::int64_t>(0),         // left_ear
        static_cast<std::int64_t>(0)          // right_ear
    };
}

Row MakeEndpointRow(
    std::uint32_t characterId,
    std::uint32_t serverId,
    std::string   worldName,
    std::string   address,
    std::uint32_t port)
{
    return Row{
        static_cast<std::int64_t>(characterId),
        static_cast<std::int64_t>(serverId),
        std::move(worldName),
        std::move(address),
        static_cast<std::int64_t>(port)
    };
}

Row MakeReservedNameRow(std::string name)
{
    return Row{ std::move(name) };
}

Row MakeRetainerRow(
    std::uint32_t characterId,
    std::uint32_t retainerId,
    std::string   name,
    std::uint32_t renameRequired)
{
    return Row{
        static_cast<std::int64_t>(characterId),
        static_cast<std::int64_t>(retainerId),
        std::move(name),
        static_cast<std::int64_t>(renameRequired)
    };
}

TEST_CASE("Lobby active worlds query maps rows", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kWorldColumns, { MakeWorldRow(9, "Rabanastre", "127.0.0.1", 54994, 0, 12, 5000, 1) });

    bahamut::lobby::WorldListResult result = bahamut::lobby::GetActiveWorlds();

    BAHAMUT_REQUIRE(result.Succeeded(), "active worlds query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "active worlds should execute one row query");
    BAHAMUT_REQUIRE(result.worlds.size() == 1, "active worlds should map one world");

    const bahamut::lobby::WorldListEntry& world = result.worlds[0];

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::lobby::kGetActiveWorldsSql, "active worlds should use servers query");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "active worlds should not bind parameters");
    BAHAMUT_REQUIRE(world.id == 9, "active worlds should map id");
    BAHAMUT_REQUIRE(world.name == "Rabanastre", "active worlds should map name");
    BAHAMUT_REQUIRE(world.address == "127.0.0.1", "active worlds should map address");
    BAHAMUT_REQUIRE(world.port == 54994, "active worlds should map port");
    BAHAMUT_REQUIRE(world.listPosition == 0, "active worlds should map list position");
    BAHAMUT_REQUIRE(world.numCharacters == 12, "active worlds should map character_count");
    BAHAMUT_REQUIRE(world.maxCharacters == 5000, "active worlds should map max_characters");
    BAHAMUT_REQUIRE(world.isActive, "active worlds should map isActive");
}

TEST_CASE("Lobby characters-for-user query binds the user id and maps rows", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kCharacterColumns, { MakeCharacterRow(100, 2, 1, "Aldric") });

    bahamut::lobby::CharacterListResult result = bahamut::lobby::GetCharactersForUser(42);

    BAHAMUT_REQUIRE(result.Succeeded(), "characters query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "characters should execute one row query");
    BAHAMUT_REQUIRE(result.characters.size() == 1, "characters should map one character");

    const bahamut::db::testing::FakeDatabase::RecordedCall& query     = fake.db.calls[0];
    const std::uint32_t*                                    userId    = std::get_if<std::uint32_t>(&query.params[0]);
    const bahamut::lobby::CharacterListEntry&               character = result.characters[0];

    BAHAMUT_REQUIRE(query.query == bahamut::lobby::kGetCharactersForUserSql, "characters should use character list SQL");
    BAHAMUT_REQUIRE(query.params.size() == 1, "characters should bind one parameter");
    BAHAMUT_REQUIRE((userId != nullptr && *userId == 42), "characters should bind user id");
    BAHAMUT_REQUIRE(character.id == 100, "characters should map id");
    BAHAMUT_REQUIRE(character.slot == 2, "characters should map slot");
    BAHAMUT_REQUIRE(character.serverId == 1, "characters should map server id");
    BAHAMUT_REQUIRE(character.name == "Aldric", "characters should map name");
    BAHAMUT_REQUIRE(character.isLegacy, "characters should map isLegacy");
    BAHAMUT_REQUIRE(!character.renameRequired, "characters should map renameRequired");
    BAHAMUT_REQUIRE(character.currentZoneId == 230, "characters should map currentZoneId");
    BAHAMUT_REQUIRE(character.guardian == 2, "characters should map guardian");
    BAHAMUT_REQUIRE(character.birthMonth == 5, "characters should map birthMonth");
    BAHAMUT_REQUIRE(character.birthDay == 8, "characters should map birthDay");
    BAHAMUT_REQUIRE(character.initialTown == 3, "characters should map initialTown");
    BAHAMUT_REQUIRE(character.tribe == 4, "characters should map tribe");
    BAHAMUT_REQUIRE(character.currentClass == bahamut::ClassId::Thm, "characters should map mainSkill");
    BAHAMUT_REQUIRE(character.currentLevel == 17, "characters should map mainSkillLevel");
    BAHAMUT_REQUIRE(character.hasAppearance, "characters should map optional appearance row");
    BAHAMUT_REQUIRE(character.appearance.size == 2, "characters should map appearance size");
    BAHAMUT_REQUIRE(character.appearance.voice == 16, "characters should map appearance voice");
    BAHAMUT_REQUIRE(character.appearance.skinColor == 10, "characters should map appearance skin color");
    BAHAMUT_REQUIRE(character.appearance.hairStyle == 8, "characters should map appearance hair style");
    BAHAMUT_REQUIRE(character.appearance.mainHand == 147850310, "characters should map appearance main hand");
    BAHAMUT_REQUIRE(character.appearance.head == 23713, "characters should map appearance head");
    BAHAMUT_REQUIRE(character.appearance.body == 1216, "characters should map appearance body");
    BAHAMUT_REQUIRE(character.appearance.legs == 10016, "characters should map appearance legs");
    BAHAMUT_REQUIRE(character.appearance.hands == 5472, "characters should map appearance hands");
    BAHAMUT_REQUIRE(character.appearance.feet == 1152, "characters should map appearance feet");
    BAHAMUT_REQUIRE(character.appearance.waist == 6144, "characters should map appearance waist");
}

TEST_CASE("Lobby selected endpoint query binds the user and character", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kEndpointColumns, { MakeEndpointRow(100, 9, "Rabanastre", "127.0.0.1", 54994) });

    bahamut::lobby::SelectedWorldEndpointResult result = bahamut::lobby::GetSelectedWorldEndpoint(42, 100);

    BAHAMUT_REQUIRE(result.Succeeded(), "selected endpoint query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "selected endpoint should execute one row query");

    const bahamut::db::testing::FakeDatabase::RecordedCall& query       = fake.db.calls[0];
    const std::uint32_t*                                    userId      = std::get_if<std::uint32_t>(&query.params[0]);
    const std::uint32_t*                                    characterId = std::get_if<std::uint32_t>(&query.params[1]);

    BAHAMUT_REQUIRE(query.query == bahamut::lobby::kGetSelectedWorldEndpointSql, "selected endpoint should use joined character to server query");
    BAHAMUT_REQUIRE(query.params.size() == 2, "selected endpoint should bind two parameters");
    BAHAMUT_REQUIRE((userId != nullptr && *userId == 42), "selected endpoint should bind user id");
    BAHAMUT_REQUIRE((characterId != nullptr && *characterId == 100), "selected endpoint should bind character id");
    BAHAMUT_REQUIRE(result.endpoint.characterId == 100, "selected endpoint should map character id");
    BAHAMUT_REQUIRE(result.endpoint.serverId == 9, "selected endpoint should map server id");
    BAHAMUT_REQUIRE(result.endpoint.worldName == "Rabanastre", "selected endpoint should map world name");
    BAHAMUT_REQUIRE(result.endpoint.address == "127.0.0.1", "selected endpoint should map address");
    BAHAMUT_REQUIRE(result.endpoint.port == 54994, "selected endpoint should map port");
}

TEST_CASE("Lobby reserved names query binds the user id and maps rows", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "name" }, { MakeReservedNameRow("Aldric") });

    bahamut::lobby::ReservedNamesResult result = bahamut::lobby::GetReservedNamesForUser(42);

    BAHAMUT_REQUIRE(result.Succeeded(), "reserved names query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "reserved names should execute one row query");
    BAHAMUT_REQUIRE(result.names.size() == 1, "reserved names should map one name");

    const bahamut::db::testing::FakeDatabase::RecordedCall& query  = fake.db.calls[0];
    const std::uint32_t*                                    userId = std::get_if<std::uint32_t>(&query.params[0]);

    BAHAMUT_REQUIRE(bahamut::lobby::kReservedNamesTableName == "reserved_names", "reserved names should preserve table name");
    BAHAMUT_REQUIRE(query.query == bahamut::lobby::kGetReservedNamesForUserSql, "reserved names should use reserved names SQL");
    BAHAMUT_REQUIRE(query.params.size() == 1, "reserved names should bind one parameter");
    BAHAMUT_REQUIRE((userId != nullptr && *userId == 42), "reserved names should bind user id");
    BAHAMUT_REQUIRE(result.names[0] == "Aldric", "reserved names should map name");
}

TEST_CASE("Lobby retainers-for-user query binds the user id and maps rows", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kRetainerColumns, { MakeRetainerRow(100, 0x200, "Bellkeep", 1) });

    bahamut::lobby::RetainerListResult result = bahamut::lobby::GetRetainersForUser(42);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainers query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "retainers should execute one row query");
    BAHAMUT_REQUIRE(result.retainers.size() == 1, "retainers should map one retainer");

    const bahamut::db::testing::FakeDatabase::RecordedCall& query    = fake.db.calls[0];
    const std::uint32_t*                                    userId   = std::get_if<std::uint32_t>(&query.params[0]);
    const bahamut::lobby::RetainerListEntry&                retainer = result.retainers[0];

    BAHAMUT_REQUIRE(bahamut::lobby::kCharaRetainersTableName == "chara_retainers", "retainers should preserve character-retainer table name");
    BAHAMUT_REQUIRE(bahamut::lobby::kServerRetainersTableName == "retainers", "retainers should preserve server retainer table name");
    BAHAMUT_REQUIRE(query.query == bahamut::lobby::kGetRetainersForUserSql, "retainers should use joined chara_retainers to retainers SQL");
    BAHAMUT_REQUIRE(query.params.size() == 1, "retainers should bind one parameter");
    BAHAMUT_REQUIRE((userId != nullptr && *userId == 42), "retainers should bind user id");
    BAHAMUT_REQUIRE(retainer.characterId == 100, "retainers should map character id");
    BAHAMUT_REQUIRE(retainer.id == 0x200, "retainers should map retainer id");
    BAHAMUT_REQUIRE(retainer.name == "Bellkeep", "retainers should map name");
    BAHAMUT_REQUIRE(retainer.renameRequired, "retainers should map renameRequired");
}

TEST_CASE("Lobby selected endpoint query maps no rows to not found", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kEndpointColumns, {});

    bahamut::lobby::SelectedWorldEndpointResult result = bahamut::lobby::GetSelectedWorldEndpoint(42, 100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing selected endpoint should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyDataError::NotFound, "missing selected endpoint should report not found");
    BAHAMUT_REQUIRE(result.dbStatus.Succeeded(), "missing selected endpoint should preserve query success");
}

TEST_CASE("Lobby query failure maps to query failed", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::lobby::WorldListResult result = bahamut::lobby::GetActiveWorlds();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed world list query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyDataError::QueryFailed, "failed world list query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed world list query should preserve db status");
}

TEST_CASE("Lobby invalid row maps to invalid row", "[lobby][lobby-data]")
{
    ScopedFakeDatabase fake;
    Row                invalidRow = MakeWorldRow(9, "Rabanastre", "127.0.0.1", 54994, 0, 12, 5000, 1);
    invalidRow[1]                 = Cell{}; // null name: a required column missing from the row
    fake.db.enqueueSelect(kWorldColumns, { invalidRow });

    bahamut::lobby::WorldListResult result = bahamut::lobby::GetActiveWorlds();

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid world row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyDataError::InvalidRow, "invalid world row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid world row should report db query failed status");
}

} // namespace

TEST_CASE("Configured world name reaches every lobby lookup", "[lobby][settings][lobby-data]")
{
    ScopedFakeDatabase fake;
    const auto         originalId   = bahamut::settings::Get<double>("network.WORLD_SERVER_ID");
    const auto         originalName = bahamut::settings::Get<std::string>("main.SERVER_NAME");
    bahamut::settings::Set("network.WORLD_SERVER_ID", 7.0);
    bahamut::settings::Set("main.SERVER_NAME", std::string("Test World"));

    fake.db.enqueueSelect(kWorldColumns, { MakeWorldRow(7, "Database Name", "127.0.0.1", 54992, 0, 12, 5000, 1), MakeWorldRow(8, "Other World", "127.0.0.2", 54992, 1, 4, 5000, 1) });
    const auto worlds = bahamut::lobby::GetActiveWorlds();
    fake.db.enqueueSelect(kEndpointColumns, { MakeEndpointRow(100, 7, "Database Name", "127.0.0.1", 54992) });
    const auto endpoint = bahamut::lobby::GetSelectedWorldEndpoint(42, 100);
    fake.db.enqueueSelect({ "id", "name", "is_active" }, { Row{ std::int64_t{ 7 }, std::string("Database Name"), std::int64_t{ 1 } } });
    const auto creationWorld = bahamut::lobby::GetWorld(7);

    bahamut::settings::Set("network.WORLD_SERVER_ID", originalId);
    bahamut::settings::Set("main.SERVER_NAME", originalName);

    REQUIRE(worlds.Succeeded());
    REQUIRE(worlds.worlds.size() == 2);
    CHECK(worlds.worlds[0].name == "Test World");
    CHECK(worlds.worlds[1].name == "Other World");
    CHECK(worlds.worlds[0].address == "127.0.0.1");
    REQUIRE(endpoint.Succeeded());
    CHECK(endpoint.endpoint.worldName == "Test World");
    CHECK(endpoint.endpoint.serverId == 7);
    REQUIRE(creationWorld.Succeeded());
    CHECK(creationWorld.world.name == "Test World");
    CHECK(creationWorld.world.id == 7);
}
