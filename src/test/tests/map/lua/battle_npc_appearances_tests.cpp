#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "actor/character_state.h"
#include "common/db/fake_database.h"
#include "harness/require.h"
#include "lua/battle_npc_appearances.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "base", "size", "hair_style", "hair_highlight_color", "hair_variation", "face_type", "characteristics", "characteristics_color", "face_eyebrows", "face_iris_size", "face_eye_shape", "face_nose", "face_features", "face_mouth", "ears", "hair_color", "skin_color", "eye_color", "voice", "main_hand", "off_hand", "sp_main_hand", "sp_off_hand", "throwing", "pack", "pouch", "head", "body", "legs", "hands", "feet", "waist", "neck", "left_ear", "right_ear", "left_index", "right_index", "left_finger", "right_finger"
};

Row MakeAppearanceRow(std::uint32_t actorClassId, std::uint32_t base, std::uint32_t size)
{
    Row row{ static_cast<std::int64_t>(actorClassId), static_cast<std::int64_t>(base), static_cast<std::int64_t>(size) };
    for (std::size_t column = 3; column < kColumns.size(); ++column)
    {
        row.push_back(static_cast<std::int64_t>(0));
    }
    return row;
}

TEST_CASE("Battle NPC appearances load keyed by actor class", "[map][battle-npc-appearances]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeAppearanceRow(2201407, 10023, 5), MakeAppearanceRow(2290006, 2, 2) });
    bahamut::map::QueryBattleNpcAppearances  repository;
    bahamut::map::BattleNpcAppearancesResult result =
        repository.GetBattleNpcAppearances();

    const bool queriedAppearance = fake.db.calls.size() == 1 && fake.db.calls[0].query.find("FROM actor_class_graphic") != std::string::npos;

    BAHAMUT_REQUIRE(result.Succeeded(), "appearance load should succeed");
    BAHAMUT_REQUIRE(queriedAppearance, "appearance load should query actor_class_graphic once");
    BAHAMUT_REQUIRE(result.entries.size() == 2, "appearance load should keep both rows");
    BAHAMUT_REQUIRE(result.entries[0].actorClassId == 2201407, "first entry should carry the wolf actor-class id");
    BAHAMUT_REQUIRE((result.entries[0].appearance.baseId == 10023 && result.entries[0].appearance.modelId == 10023), "wolf appearance base/model should come from the base column");
    BAHAMUT_REQUIRE(result.entries[0].appearance.GetId(bahamut::map::CharacterAppearanceSlot::Size) == 5, "wolf appearance Size slot should come from the size column");
    BAHAMUT_REQUIRE((result.entries[1].actorClassId == 2290006 && result.entries[1].appearance.baseId == 2), "second entry should carry the Yda actor-class id + base");
}

TEST_CASE("Battle NPC appearances report a query failure", "[map][battle-npc-appearances]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    bahamut::map::QueryBattleNpcAppearances  repository;
    bahamut::map::BattleNpcAppearancesResult result =
        repository.GetBattleNpcAppearances();

    BAHAMUT_REQUIRE(!result.Succeeded(), "appearance query failure should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::BattleNpcAppearancesError::QueryFailed, "appearance query failure should report QueryFailed");
    BAHAMUT_REQUIRE(result.entries.empty(), "appearance query failure should yield no entries");
}

TEST_CASE("Battle NPC appearances reject a short row", "[map][battle-npc-appearances]")
{
    ScopedFakeDatabase             fake;
    const std::vector<std::string> shortColumns = { "id", "base" };
    fake.db.enqueueSelect(shortColumns, { Row{ static_cast<std::int64_t>(2201407), static_cast<std::int64_t>(10023) } });
    bahamut::map::QueryBattleNpcAppearances  repository;
    bahamut::map::BattleNpcAppearancesResult result =
        repository.GetBattleNpcAppearances();

    BAHAMUT_REQUIRE(!result.Succeeded(), "appearance short row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::BattleNpcAppearancesError::InvalidRow, "appearance short row should report InvalidRow");
}

} // namespace
