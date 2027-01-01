#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "common/db/fake_database.h"
#include "data/enums/item.h"
#include "director/mob_spawn_points.h"
#include "lua/items.h"
#include "lua/map_lua_item_data.h"
#include "mob/ambient_mobs.h"
#include "spawn_handler.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{

struct ExpectedSpawn
{
    std::uint32_t                   battleNpcId;
    bahamut::map::CharacterPosition position;
    std::uint16_t                   minLevel;
    std::uint16_t                   maxLevel;
    std::string_view                alias;
};

bool SamePosition(
    const bahamut::map::CharacterPosition& left,
    const bahamut::map::CharacterPosition& right)
{
    return std::abs(left.x - right.x) < 0.0001 &&
           std::abs(left.y - right.y) < 0.0001 &&
           std::abs(left.z - right.z) < 0.0001 &&
           std::abs(left.rotation - right.rotation) < 0.0001;
}

} // namespace

namespace
{

constexpr std::string_view kPopulationFixture = R"yaml(
templates:
  wolf:
    id: 166000
    pool: wolf
    attributes: {is_ambient: true, spawn_start_hour: 20, spawn_end_hour: 8, spawn_weather: 8017, despawn_on_condition_loss: false}
spawns:
  166001:
    template: wolf
    at: [1711.058, 156.984, 1509.372, 2.123]
    level: [1, 3]
    unique_id: Wolf
    hp_override: 100
    link_group: pack
    roams: false
)yaml";

constexpr std::string_view kProfileFixture = R"yaml(
pools:
  wolf:
    id: 2
    actor_class_id: 2201407
    combat_delay: 4200
    skill_list_id: 2
    spell_list_id: 3
    attack_override: 40
    detection_type: 2
    detection_range: 12
)yaml";

std::string Replace(std::string_view source, std::string_view from, std::string_view to)
{
    std::string result(source);
    const auto  offset = result.find(from);
    REQUIRE(offset != std::string::npos);
    result.replace(offset, from.size(), to);
    return result;
}

// Own only these copied population inputs; never recursively remove a shared root.
class LootPopulationFiles
{
public:
    LootPopulationFiles()
    {
        static std::uint64_t sequence{};
        const auto           stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 64; ++attempt)
        {
            root = std::filesystem::temp_directory_path() /
                   ("bahamut-loot-population-" + std::to_string(stamp) + '-' + std::to_string(sequence++));
            if (std::filesystem::create_directory(root))
            {
                directories.push_back(root);
                return;
            }
        }
        throw std::runtime_error("cannot allocate isolated loot population fixture");
    }

    ~LootPopulationFiles()
    {
        std::error_code error;
        for (auto path = files.rbegin(); path != files.rend(); ++path)
        {
            std::filesystem::remove(*path, error);
        }
        for (auto path = directories.rbegin(); path != directories.rend(); ++path)
        {
            std::filesystem::remove(*path, error);
        }
    }

    LootPopulationFiles(const LootPopulationFiles&)            = delete;
    LootPopulationFiles& operator=(const LootPopulationFiles&) = delete;

    void Write(const std::filesystem::path& relative, std::string_view contents)
    {
        auto parent = root;
        for (const auto& part : relative.parent_path())
        {
            parent /= part;
            if (std::filesystem::create_directory(parent))
            {
                directories.push_back(parent);
            }
        }
        const auto path = root / relative;
        if (std::find(files.begin(), files.end(), path) == files.end())
        {
            files.push_back(path);
        }
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        if (!output)
        {
            throw std::runtime_error("cannot write loot population fixture " + path.generic_string());
        }
    }

    std::filesystem::path root;

private:
    std::vector<std::filesystem::path> files;
    std::vector<std::filesystem::path> directories;
};

const std::array kSkinCatalog = {
    bahamut::map::MapLuaItemEntry{ .itemId = static_cast<std::uint32_t>(bahamut::Item::GigantoadSkin) }
};

std::string PopulationWithDrops(std::string_view rows)
{
    return Replace(kPopulationFixture, "    attributes:", "    loot:\n      drops:\n" + std::string(rows) + "    attributes:");
}

void WriteLootPopulation(LootPopulationFiles& files, std::string_view population, std::string_view pins)
{
    files.Write("mob_pools.yaml", kProfileFixture);
    files.Write("zones/fixture/mobs.yaml", population);
    files.Write("enums/item.yaml", pins);
    files.Write("mob_race_parts.yaml", "races: {}\n");
    files.Write("mob_part_rules.yaml", bahamut::map::data::ReadFile("data/mob_part_rules.yaml"));
    files.Write("content_mob_drops.yaml", "classes: {}\n");
    files.Write("monster_speeds.yaml", "classes: {}\n");
}

void EnqueueWolfReferences(bahamut::db::testing::FakeDatabase& db)
{
    db.enqueueSelect(
        { "id", "class_path", "property_flags", "display_name_id", "event_conditions" },
        { bahamut::db::testing::Row{ std::int64_t{ 2201407 }, std::string("/Chara/Npc/Monster/Wolf/WolfStandard"), std::int64_t{ 23 }, std::int64_t{ 0 }, std::string{} } });
    db.enqueueSelect({ "mob_race_id" }, {});
}

} // namespace

TEST_CASE("Population typed adapters map mob rows and spawn points", "[map][data][mobs]")
{
    using namespace bahamut::map;
    data::Population population;
    population.pools = data::pools::Dataset::Decode(kProfileFixture);
    population.zones.push_back(data::mobs::Dataset::Decode(kPopulationFixture));
    population.actorClasses.emplace(2201407, data::ActorClass{ "/Chara/Npc/Monster/Wolf/WolfStandard" });

    auto ambient = QueryAmbientMobs{ population }.GetAmbientMobRows();
    REQUIRE(ambient.Succeeded());
    REQUIRE(ambient.rows.size() == 1);
    const auto& row = ambient.rows.front();
    CHECK(row.bnpcId == 166001);
    CHECK(row.skillListId == 2);
    CHECK(row.spellListId == 3);
    CHECK(row.level == 1);
    CHECK(row.maxLevel == 3);
    CHECK(row.position.x == 1711.058F);
    CHECK(row.position.rotation == 2.123F);
    CHECK(row.poolOverrides.attack == 40U);
    CHECK(row.placementHpOverride == 100);
    CHECK(row.spawnStartHour == 20);
    CHECK(row.spawnEndHour == 8);
    CHECK(row.spawnWeather == 8017);
    CHECK_FALSE(row.despawnOnConditionLoss);
    CHECK_FALSE(row.roams);
    CHECK(row.linkGroup == "pack");
    CHECK_FALSE(row.hpPerMille);
    CHECK(HasMobBehaviorFlag(row.behaviorFlags, MobBehaviorFlags::Scent));
    CHECK(QueryMobSpawnPoints{ population }.GetMobSpawnPoints({}).spawnPoints.empty());

    SECTION("scripted rows use the same profile and per-spawn range")
    {
        auto& definition                      = population.zones.front().templates.at("wolf");
        definition.attributes.isAmbient       = false;
        definition.attributes.privateAreaName = "PrivateArea";
        definition.attributes.noExperience    = false;
        const auto scripted                   = QueryMobSpawnPoints{ population }.GetMobSpawnPoints({});
        REQUIRE(scripted.Succeeded());
        REQUIRE(scripted.spawnPoints.size() == 1);
        const auto& spawnPoint = scripted.spawnPoints.front();
        CHECK(spawnPoint.battleNpcPoolId == 2);
        CHECK(spawnPoint.skillListId == 2);
        CHECK(spawnPoint.spellListId == 3);
        CHECK(spawnPoint.isCaster);
        CHECK(spawnPoint.mobRaceId == 0);
        CHECK(spawnPoint.level == 1);
        CHECK(spawnPoint.maxLevel == 3);
        CHECK(spawnPoint.poolOverrides.attack == 40U);
        CHECK(spawnPoint.placementHpOverride == 100);
        CHECK(spawnPoint.contentAreaName == "PrivateArea");
        CHECK_FALSE(spawnPoint.noExperience);
        CHECK(QueryAmbientMobs{ population }.GetAmbientMobRows().rows.empty());
    }
    SECTION("race identity and explicit overrides coexist")
    {
        population.pools.at("wolf").mobRaceId                              = 1014;
        population.zones.front().templates.at("wolf").attributes.isAmbient = false;
        const auto scripted                                                = QueryMobSpawnPoints{ population }.GetMobSpawnPoints({});
        REQUIRE(scripted.Succeeded());
        CHECK(scripted.spawnPoints.front().mobRaceId == 1014);
        CHECK(scripted.spawnPoints.front().poolOverrides.attack == 40U);
    }
    SECTION("per-mille HP follows the profile to both spawn kinds")
    {
        population.pools = data::pools::Dataset::Decode(
            Replace(kProfileFixture, "detection_range: 12", "detection_range: 12\n    hp_per_mille: true"));
        CHECK(population.pools.at("wolf").hpPerMille);
        ambient = QueryAmbientMobs{ population }.GetAmbientMobRows();
        REQUIRE(ambient.Succeeded());
        CHECK(ambient.rows.front().hpPerMille);
        population.zones.front().templates.at("wolf").attributes.isAmbient = false;
        const auto scripted                                                = QueryMobSpawnPoints{ population }.GetMobSpawnPoints({});
        REQUIRE(scripted.Succeeded());
        CHECK(scripted.spawnPoints.front().poolHpPerMille);
    }
    SECTION("potencial follows the profile to scripted spawns")
    {
        CHECK_FALSE(population.pools.at("wolf").potencial.has_value());
        population.pools = data::pools::Dataset::Decode(
            Replace(kProfileFixture, "detection_range: 12", "detection_range: 12\n    potencial: -1.0"));
        REQUIRE(population.pools.at("wolf").potencial.has_value());
        CHECK(*population.pools.at("wolf").potencial == -1.0F);
        population.zones.front().templates.at("wolf").attributes.isAmbient = false;
        const auto scripted                                                = QueryMobSpawnPoints{ population }.GetMobSpawnPoints({});
        REQUIRE(scripted.Succeeded());
        REQUIRE(scripted.spawnPoints.front().poolPotencial.has_value());
        CHECK(*scripted.spawnPoints.front().poolPotencial == -1.0F);
    }
    SECTION("passive profiles retain their authored behavior")
    {
        auto& profile          = population.pools.at("wolf");
        profile.detectionType  = 0;
        profile.detectionRange = 0;
        ambient                = QueryAmbientMobs{ population }.GetAmbientMobRows();
        REQUIRE(ambient.Succeeded());
        CHECK(ambient.rows.front().isHostile);
        CHECK(ambient.rows.front().behaviorFlags == MobBehaviorFlags::None);
    }
}

TEST_CASE("Population decode rejects invalid authoring", "[map][data][mobs]")
{
    using bahamut::map::data::mobs::Dataset;
    const std::array<std::pair<std::string_view, std::string_view>, 9> invalid = { {
        { "id: 166000", "id: 166000\n    id: 166002" },
        { "template: wolf", "template: missing" },
        { "[1, 3]", "[3, 1]" },
        { "[1, 3]", "[0, 3]" },
        { "[1, 3]", "[1, 256]" },
        { "[1711.058, 156.984, 1509.372, 2.123]", "[.nan, 0, 0, 0]" },
        { "id: 166000", "id: 170000" },
        { "hp_override: 100", "hp_override: 65536" },
        { "roams: false", "unknown_field: false" },
    } };
    for (const auto& [from, to] : invalid)
    {
        INFO(from << " -> " << to);
        CHECK_THROWS(Dataset::Decode(Replace(kPopulationFixture, from, to)));
    }
    CHECK_THROWS(Dataset::Decode(Replace(
        Replace(kPopulationFixture, "is_ambient: true", "is_ambient: false"), "166001:", "166128:")));
    CHECK_THROWS(Dataset::Decode(Replace(
        Replace(kPopulationFixture, "is_ambient: true", "is_ambient: true, private_area_name: PrivateArea"), "166001:", "166128:")));
    const std::string privateFixture = Replace(kPopulationFixture, "is_ambient: true", "is_ambient: false");
    CHECK_THROWS(Dataset::Decode(Replace(
        Replace(privateFixture, "166001:", "166128:"), "roams: false", "roams: false\n    member: 128")));
    CHECK_THROWS(Dataset::Decode(Replace(kPopulationFixture, "roams: false", "roams: false\n    member: 5")));
    CHECK_THROWS(Dataset::Decode(Replace(
        Replace(kPopulationFixture, "is_ambient: true", "is_ambient: true, private_area_name: PrivateArea"),
        "roams: false",
        "roams: false\n    member: 5")));
    CHECK_THROWS(Dataset::Decode(Replace(
        privateFixture,
        "roams: false",
        "roams: false\n  166129:\n    template: wolf\n    at: [1712.058, 156.984, 1509.372, 2.123]\n    level: [1, 3]\n    unique_id: Wolf\n    member: 1")));
    bahamut::map::data::mobs::Records named;
    CHECK_NOTHROW(named = Dataset::Decode(Replace(
                      Replace(privateFixture, "166001:", "166128:"), "roams: false", "roams: false\n    member: 5")));
    REQUIRE(named.spawns.size() == 1);
    CHECK(named.spawns.front().id == 166128U);
    CHECK(named.spawns.front().member == std::optional<std::uint32_t>(5U));
    CHECK_THROWS(Dataset::Decode(std::string(kPopulationFixture) + "---\n{}\n"));
    CHECK_THROWS(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "4200", "0")));
    CHECK_THROWS(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "spell_list_id: 3", "spell_list_id: -1")));
    CHECK_THROWS(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "spell_list_id: 3", "spell_list_id: 4294967296")));
    CHECK_THROWS(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "attack_override: 40", "attack_override: 65536")));
    CHECK_THROWS(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "id: 2", "id: 2\n    id: 3")));
}

namespace
{

using ModifierRow = std::tuple<int, int, bool>;

std::vector<ModifierRow> ModifierRows(const std::vector<bahamut::map::data::pools::Modifier>& modifiers)
{
    std::vector<ModifierRow> rows;
    for (const auto& modifier : modifiers)
    {
        rows.emplace_back(modifier.id, modifier.value, modifier.isMobModifier);
    }
    return rows;
}

constexpr std::string_view kPoolModifierRows =
    "detection_range: 12\n    modifiers:\n"
    "      - {id: 2, value: 3, is_mob_mod: true}\n"
    "      - {id: 49, value: 1}\n"
    "      - {id: 24, value: -5, is_mob_mod: true}";

constexpr std::string_view kSpawnModifierRows =
    "roams: false\n    modifiers:\n"
    "      - {id: 24, value: 0, is_mob_mod: true}\n"
    "      - {id: 25, value: 30, is_mob_mod: true}\n"
    "      - {id: 49, value: 2, is_mob_mod: true}";

} // namespace

TEST_CASE("Mob modifier rows decode and merge pool and spawn rows", "[map][data][mobs]")
{
    using namespace bahamut::map;
    data::Population population;
    population.pools = data::pools::Dataset::Decode(Replace(kProfileFixture, "detection_range: 12", kPoolModifierRows));
    population.zones.push_back(data::mobs::Dataset::Decode(Replace(kPopulationFixture, "roams: false", kSpawnModifierRows)));
    population.actorClasses.emplace(2201407, data::ActorClass{ "/Chara/Npc/Monster/Wolf/WolfStandard" });

    const auto& pool = population.pools.at("wolf");
    CHECK(ModifierRows(pool.modifiers) == std::vector<ModifierRow>{ { 2, 3, true }, { 49, 1, false }, { 24, -5, true } });
    const auto& spawn = population.zones.front().spawns.front();
    CHECK(ModifierRows(spawn.modifiers) == std::vector<ModifierRow>{ { 24, 0, true }, { 25, 30, true }, { 49, 2, true } });
    // A spawn row replaces only the pool row of its own id and kind.
    const std::vector<ModifierRow> expected = { { 2, 3, true }, { 49, 1, false }, { 24, 0, true }, { 25, 30, true }, { 49, 2, true } };
    CHECK(ModifierRows(data::EffectiveModifiers(pool, spawn)) == expected);

    const auto ambient = QueryAmbientMobs{ population }.GetAmbientMobRows();
    REQUIRE(ambient.Succeeded());
    REQUIRE(ambient.rows.size() == 1U);
    CHECK(ModifierRows(ambient.rows.front().modifiers) == expected);
    population.zones.front().templates.at("wolf").attributes.isAmbient = false;
    const auto scripted                                                = QueryMobSpawnPoints{ population }.GetMobSpawnPoints({});
    REQUIRE(scripted.Succeeded());
    REQUIRE(scripted.spawnPoints.size() == 1U);
    CHECK(ModifierRows(scripted.spawnPoints.front().modifiers) == expected);

    const auto bare = data::mobs::Dataset::Decode(kPopulationFixture);
    CHECK(bare.spawns.front().modifiers.empty());
    CHECK(data::pools::Dataset::Decode(kProfileFixture).at("wolf").modifiers.empty());
    CHECK(data::pools::Dataset::Decode(Replace(kProfileFixture, "detection_range: 12", "detection_range: 12\n    modifiers: []")).at("wolf").modifiers.empty());
}

TEST_CASE("Mob modifier rows reject invalid authoring", "[map][data][mobs]")
{
    using Catch::Matchers::ContainsSubstring;
    const std::array<std::string_view, 10> invalidPoolRows = {
        "{id: 0, value: 1}",
        "{id: 65536, value: 1}",
        "{id: -1, value: 1}",
        "{id: 5, value: 2147483648}",
        "{id: 5}",
        "{value: 1}",
        "{id: 5, value: 1, extra: 1}",
        "{id: 5, value: 1, is_mob_mod: maybe}",
        "3",
        "[5, 1]",
    };
    for (const std::string_view row : invalidPoolRows)
    {
        INFO(row);
        CHECK_THROWS_WITH(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "detection_range: 12", "detection_range: 12\n    modifiers:\n      - " + std::string(row))),
                          ContainsSubstring("pool wolf: modifiers[0]"));
    }
    CHECK_THROWS_WITH(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "detection_range: 12", "detection_range: 12\n    modifiers: {id: 5, value: 1}")),
                      ContainsSubstring("pool wolf: modifiers"));
    CHECK_THROWS_WITH(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "detection_range: 12", "detection_range: 12\n    modifiers:\n      - {id: 5, value: 1}\n      - {id: 5, value: 2}")),
                      ContainsSubstring("pool wolf: modifiers[1]"));
    // The same id may carry a normal and a mob-modifier row.
    CHECK_NOTHROW(bahamut::map::data::pools::Dataset::Decode(Replace(kProfileFixture, "detection_range: 12", "detection_range: 12\n    modifiers:\n      - {id: 5, value: 1}\n      - {id: 5, value: 2, is_mob_mod: true}")));

    CHECK_THROWS_WITH(bahamut::map::data::mobs::Dataset::Decode(Replace(kPopulationFixture, "roams: false", "roams: false\n    modifiers:\n      - {id: 25, value: 30, is_mob_mod: true}\n      - {id: 25, value: 31, is_mob_mod: true}")),
                      ContainsSubstring("spawn 166001: modifiers[1]"));
    CHECK_THROWS_WITH(bahamut::map::data::mobs::Dataset::Decode(Replace(kPopulationFixture, "roams: false", "roams: false\n    modifiers: 7")),
                      ContainsSubstring("spawn 166001: modifiers"));
}

TEST_CASE("production mob modifier rows carry the removed table rows", "[map][data][mobs]")
{
    using namespace bahamut::map;
    const auto  population = data::LoadPopulationFiles();
    const auto& pools      = population.pools;
    CHECK(ModifierRows(pools.at("bloodthirsty_wolf").modifiers) == std::vector<ModifierRow>{ { 2, 3, true }, { 3, 3, true }, { 24, 0, true } });
    CHECK(ModifierRows(pools.at("yda").modifiers) == std::vector<ModifierRow>{ { 24, 0, true }, { 49, 1, false } });
    CHECK(ModifierRows(pools.at("papalymo").modifiers) == std::vector<ModifierRow>{ { 24, 0, true }, { 49, 1, false } });
    CHECK(ModifierRows(pools.at("bomb_baron").modifiers) == std::vector<ModifierRow>{ { 102, 100, false } });
    std::size_t poolRows{};
    for (const auto& entry : pools)
    {
        poolRows += entry.second.modifiers.size();
    }
    CHECK(poolRows == 23U);

    std::map<std::uint32_t, std::vector<ModifierRow>> spawnRows;
    for (const auto& zone : population.zones)
    {
        for (const auto& spawn : zone.spawns)
        {
            if (!spawn.modifiers.empty())
            {
                spawnRows[spawn.id] = ModifierRows(spawn.modifiers);
            }
        }
    }
    CHECK(spawnRows == std::map<std::uint32_t, std::vector<ModifierRow>>{ { 166000U, { { 25, 30, true } } }, { 166001U, { { 25, 35, true } } }, { 166002U, { { 25, 40, true } } }, { 64020000U, { { 137, 50, false } } }, { 64020001U, { { 151, 50, false } } } });
}

TEST_CASE("Production ambient mob rows carry visible actor class flags and pinned spawns", "[map][database][data][mobs]")
{
    const auto items = bahamut::map::QueryItems{}.GetItems();
    REQUIRE(items.Succeeded());
    const bahamut::map::data::Population population             = bahamut::map::data::LoadMobPopulation(items.entries);
    const std::array<std::uint32_t, 11>  visibleMobActorClasses = {
        2105601U, // ChigoeStandard
        2105605U, // ChigoeStandard
        2106001U, // SheepLesserStandard
        2106022U, // SheepLesserStandard
        2180202U, // FighterEnemyGladiatorStandard
        2280157U, // FighterAllyOpeningAttacker
        2290008U, // FighterAllyOpeningAttacker
        2290009U, // FighterAllyOpeningAttacker
        2290010U, // FighterAllyOpeningAttacker
        2290011U, // FighterAllyOpeningAttacker
        2290012U  // FighterAllyOpeningAttacker
    };
    for (const std::uint32_t actorClassId : visibleMobActorClasses)
    {
        const auto actorClass = population.actorClasses.find(actorClassId);
        REQUIRE(actorClass != population.actorClasses.end());
        CHECK(actorClass->second.propertyFlags == 23);
    }

    constexpr std::array<ExpectedSpawn, 3> expected = { {
        { 128232, { 91.262, 44.324, -47.474, 3.090 }, 4, 5, "Chigoe_128_1" },
        { 128611, { 601.105, 44.735, 261.248, 0.000 }, 42, 42, "Nm_Gluttonous_Gertrude_128_1" },
        { 132344, { 1205.730, -70.500, -1153.130, 0.000 }, 42, 42, "Bomb_Baron" },
    } };

    const auto loaded = bahamut::map::QueryAmbientMobs{ population }.GetAmbientMobRows();
    REQUIRE(loaded.Succeeded());
    CHECK(loaded.rows.size() == 7171U);
    for (const ExpectedSpawn& value : expected)
    {
        const auto found = std::find_if(
            loaded.rows.begin(), loaded.rows.end(), [&value](const auto& row)
            {
                return row.bnpcId == value.battleNpcId;
            });
        REQUIRE(found != loaded.rows.end());
        CHECK(SamePosition(found->position, value.position));
        CHECK(found->level == value.minLevel);
        CHECK(found->maxLevel == value.maxLevel);
        CHECK(found->runtimeUniqueId == value.alias);
        CHECK(found->poolOverrides.attack == 40U);
    }
}

TEST_CASE("production mob templates pin native kill EXP exceptions", "[map][data][experience][mobs]")
{
    // The four caravan routes each author an escort and an attacker with no_exp.
    const auto                 population = bahamut::map::data::LoadPopulationFiles();
    std::map<std::string, int> suppressed;
    for (const auto& zone : population.zones)
    {
        for (const auto& [name, definition] : zone.templates)
        {
            if (definition.attributes.noExperience)
            {
                ++suppressed[name];
            }
        }
    }
    CHECK(suppressed == std::map<std::string, int>{ { "caravan_attacker", 4 }, { "caravan_escort", 4 } });
}

TEST_CASE("Cnj306 protected child is young Morys not the adult escort", "[map][data][mobs]")
{
    using namespace bahamut::map;
    const auto zone  = data::mobs::Dataset::Decode(data::ReadFile("data/zones/central_shroud/mobs.yaml"));
    const auto pools = data::pools::Dataset::Decode(data::ReadFile("data/mob_pools.yaml"));
    const auto child = zone.templates.find("cnj306_morys_child");
    REQUIRE(child != zone.templates.end());
    const auto pool = pools.find(child->second.pool);
    REQUIRE(pool != pools.end());
    CHECK(pool->second.actorClassId == 1000506U);
}

TEST_CASE("mob EXP defaults enable ambient and scripted templates", "[map][data][experience][mobs]")
{
    using namespace bahamut::map;
    const auto ambient = data::mobs::Dataset::Decode(kPopulationFixture);
    CHECK_FALSE(ambient.templates.at("wolf").attributes.noExperience);
    const auto scripted = data::mobs::Dataset::Decode(Replace(kPopulationFixture, "is_ambient: true", "is_ambient: false"));
    CHECK_FALSE(scripted.templates.at("wolf").attributes.noExperience);
    const auto scriptedSuppressed = data::mobs::Dataset::Decode(Replace(kPopulationFixture, "is_ambient: true", "is_ambient: false, no_exp: true"));
    CHECK(scriptedSuppressed.templates.at("wolf").attributes.noExperience);
    const auto suppressed = data::mobs::Dataset::Decode(Replace(kPopulationFixture, "is_ambient: true", "is_ambient: true, no_exp: true"));
    CHECK(suppressed.templates.at("wolf").attributes.noExperience);
    const auto enabled = data::mobs::Dataset::Decode(Replace(kPopulationFixture, "is_ambient: true", "is_ambient: false, no_exp: false"));
    CHECK_FALSE(enabled.templates.at("wolf").attributes.noExperience);
    data::Population population;
    population.pools                            = data::pools::Dataset::Decode(kProfileFixture);
    population.actorClasses[2201407U].classPath = "/Monster/Wolf";
    population.zones.push_back(suppressed);
    const auto rows = QueryAmbientMobs{ population }.GetAmbientMobRows();
    REQUIRE(rows.Succeeded());
    REQUIRE(rows.rows.size() == 1U);
    CHECK(rows.rows.front().noExperience);
}

TEST_CASE("typed loot decoder preserves omission and endpoints and independent rows", "[map][data][loot][mobs]")
{
    using namespace bahamut::map;
    const auto absent = data::mobs::Dataset::Decode(kPopulationFixture);
    CHECK(absent.templates.at("wolf").authoredDrops.empty());
    CHECK_FALSE(absent.templates.at("wolf").loot);
    const auto  decoded = data::mobs::Dataset::Decode(PopulationWithDrops(
        "        - {item: GIGANTOAD_SKIN, quantity: 1, chance: 0}\n"
        "        - {item: GIGANTOAD_SKIN, quantity: 2, chance: 100}\n"
        "        - {item: GIGANTOAD_SKIN, quantity: 3, chance: 0.25}\n"
        "        - {item: GIGANTOAD_SKIN, quantity: 4, chance: 0.0625}\n"));
    const auto& drops   = decoded.templates.at("wolf").authoredDrops;
    REQUIRE(drops.size() == 4U);
    for (std::size_t index = 0; index < drops.size(); ++index)
    {
        CHECK(drops[index].item == "GIGANTOAD_SKIN");
        CHECK(drops[index].quantity == index + 1U);
    }
    CHECK(drops[0].chancePercent == 0.0);
    CHECK(drops[1].chancePercent == 100.0);
    CHECK(drops[2].chancePercent == 0.25);
    CHECK(drops[3].chancePercent == 0.0625);
    for (const auto& drop : drops)
    {
        CHECK(drop.requiredPart == 0U);
    }
    CHECK_FALSE(decoded.templates.at("wolf").loot);
    const auto empty = data::mobs::Dataset::Decode(Replace(kPopulationFixture, "    attributes:", "    loot: {drops: []}\n    attributes:"));
    CHECK(empty.templates.at("wolf").authoredDrops.empty());
}

TEST_CASE("typed loot decoder reads the required part across its range", "[map][data][loot][mobs]")
{
    using namespace bahamut::map;
    const auto  decoded = data::mobs::Dataset::Decode(PopulationWithDrops(
        "        - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5, required_part: 0}\n"
        "        - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5, required_part: 1}\n"
        "        - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5, required_part: 8}\n"));
    const auto& drops   = decoded.templates.at("wolf").authoredDrops;
    REQUIRE(drops.size() == 3U);
    CHECK(drops[0].requiredPart == 0U);
    CHECK(drops[1].requiredPart == 1U);
    CHECK(drops[2].requiredPart == 8U);
}

TEST_CASE("shipped Gigantoad template preserves its full calibrated drop list", "[map][data][loot][mobs]")
{
    using namespace bahamut::map;
    const auto  zone       = data::mobs::Dataset::Decode(data::ReadFile("data/zones/upper_la_noscea/mobs.yaml"));
    const auto& definition = zone.templates.at("gigantoad_39008");
    CHECK(definition.pool == "gigantoad_39008");
    const std::array expected = {
        std::pair{ "ICE_SHARD", 3.5 },
        std::pair{ "WIND_SHARD", 1.75 },
        std::pair{ "WATER_SHARD", 7.0 },
        std::pair{ "ICE_CRYSTAL", 1.0 },
        std::pair{ "WIND_CRYSTAL", 0.5 },
        std::pair{ "WATER_CRYSTAL", 2.0 },
        std::pair{ "ICE_CLUSTER", 0.5 },
        std::pair{ "WIND_CLUSTER", 0.25 },
        std::pair{ "WATER_CLUSTER", 1.0 },
        std::pair{ "GIGANTOAD_SKIN", 5.0 }
    };
    REQUIRE(definition.authoredDrops.size() == expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        const auto& row = definition.authoredDrops[index];
        INFO(index);
        CHECK(row.item == expected[index].first);
        CHECK(row.quantity == 1U);
        CHECK(row.chancePercent == expected[index].second);
    }
}

TEST_CASE("typed loot resolves mixed imported symbols without rounding or merging rows", "[map][data][loot][mobs]")
{
    using namespace bahamut::map;
    using Catch::Matchers::ContainsSubstring;
    LootPopulationFiles files;
    WriteLootPopulation(files, PopulationWithDrops("        - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5}\n"
                                                   "        - {item: ICE_CLUSTER, quantity: 2, chance: 0.0625}\n"
                                                   "        - {item: MUTTON_LOIN, quantity: 3, chance: 5}\n"),
                        data::ReadFile("data/enums/item.yaml"));
    const std::array catalog = {
        MapLuaItemEntry{ .itemId = static_cast<std::uint32_t>(bahamut::Item::GigantoadSkin) },
        MapLuaItemEntry{ .itemId = static_cast<std::uint32_t>(bahamut::Item::IceCluster) },
        MapLuaItemEntry{ .itemId = static_cast<std::uint32_t>(bahamut::Item::MuttonLoin) }
    };
    bahamut::db::testing::ScopedFakeDatabase fake;
    CHECK_THROWS_WITH(data::LoadMobPopulation(kSkinCatalog, files.root),
                      ContainsSubstring("template wolf loot.drops[1].item ICE_CLUSTER id 1000016 absent from item catalog"));
    CHECK(fake.db.calls.empty());
    const auto missingLast = std::span<const MapLuaItemEntry>{ catalog }.first(2);
    CHECK_THROWS_WITH(data::LoadMobPopulation(missingLast, files.root),
                      ContainsSubstring("template wolf loot.drops[2].item MUTTON_LOIN id 3011005 absent from item catalog"));
    CHECK(fake.db.calls.empty());
    EnqueueWolfReferences(fake.db);
    const auto population = data::LoadMobPopulation(catalog, files.root);
    const auto loot       = population.zones.front().templates.at("wolf").loot;
    REQUIRE(loot);
    REQUIRE(loot->drops.size() == 3U);
    for (std::size_t index = 0; index < catalog.size(); ++index)
    {
        INFO(index);
        CHECK(loot->drops[index].itemId == catalog[index].itemId);
        CHECK(loot->drops[index].quantity == index + 1U);
    }
    CHECK(loot->drops[0].chancePercent == 5.0);
    CHECK(loot->drops[1].chancePercent == 0.0625);
    CHECK(loot->drops[2].chancePercent == 5.0);
}

TEST_CASE("typed loot authoring errors name the template and row and field", "[map][data][loot][mobs]")
{
    using bahamut::map::data::mobs::Dataset;
    using Catch::Matchers::ContainsSubstring;
    const std::array invalid = {
        std::pair{ "{quantity: 1, chance: 5.0}", "item" },
        std::pair{ "{item: '', quantity: 1, chance: 5.0}", "item" },
        std::pair{ "{item: GIGANTOAD_SKIN, chance: 5.0}", "quantity" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 0, chance: 5.0}", "quantity" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: -1, chance: 5.0}", "quantity" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1.25, chance: 5.0}", "quantity" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 4294967296, chance: 5.0}", "quantity" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1}", "chance" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1, chance: .nan}", "chance" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1, chance: .inf}", "chance" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1, chance: -0.25}", "chance" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1, chance: 100.25}", "chance" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1, chance: 5, required_part: 9}", "required_part" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1, chance: 5, required_part: -1}", "required_part" },
        std::pair{ "{item: GIGANTOAD_SKIN, quantity: 1, chance: 5, required_part: 1.5}", "required_part" },
    };
    for (const auto& [row, field] : invalid)
    {
        INFO(row);
        CHECK_THROWS_WITH(Dataset::Decode(PopulationWithDrops("        - " + std::string(row) + '\n')),
                          ContainsSubstring("template wolf: loot.drops[0]." + std::string(field)));
    }
    for (const std::string_view loot : { "null", "[]", "{}", "{drops: {}}" })
    {
        INFO(loot);
        CHECK_THROWS_WITH(Dataset::Decode(Replace(kPopulationFixture, "    attributes:", "    loot: " + std::string(loot) + "\n    attributes:")),
                          ContainsSubstring("template wolf: loot"));
    }
    CHECK_THROWS_WITH(Dataset::Decode(PopulationWithDrops("        - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5, extra: 1}\n")),
                      ContainsSubstring("template wolf: loot.drops[0]"));
    CHECK_THROWS_WITH(Dataset::Decode(PopulationWithDrops("        - []\n")), ContainsSubstring("template wolf: loot.drops[0]"));
}

TEST_CASE("typed loot resolution uses native pin forms and the supplied item catalog", "[map][data][loot][mobs]")
{
    using namespace bahamut::map;
    const auto pins = data::ReadFile("data/enums/item.yaml");
    for (const auto& [symbol, itemId] : std::array{
             std::pair{ "GIGANTOAD_SKIN", static_cast<std::uint32_t>(bahamut::Item::GigantoadSkin) },
             std::pair{ "MUTTON_LOIN", static_cast<std::uint32_t>(bahamut::Item::MuttonLoin) } })
    {
        LootPopulationFiles files;
        WriteLootPopulation(files, PopulationWithDrops("        - {item: " + std::string(symbol) + ", quantity: 1, chance: 5.0, required_part: 5}\n"), pins);
        const std::array                         itemCatalog = { MapLuaItemEntry{ .itemId = itemId } };
        bahamut::db::testing::ScopedFakeDatabase fake;
        const auto                               raw = data::LoadPopulationFiles(files.root);
        CHECK(fake.db.calls.empty());
        CHECK_FALSE(raw.zones.front().templates.at("wolf").loot);
        REQUIRE(raw.zones.front().templates.at("wolf").authoredDrops.size() == 1U);
        const auto rawAmbient  = QueryAmbientMobs{ raw }.GetAmbientMobRows();
        const auto rawScripted = QueryMobSpawnPoints{ raw }.GetMobSpawnPoints({});
        CHECK_FALSE(rawAmbient.Succeeded());
        CHECK_FALSE(rawScripted.Succeeded());
        CHECK(rawAmbient.dbStatus.message == "unknown loot in template wolf");
        CHECK(rawScripted.dbStatus.message == "unknown loot in template wolf");
        EnqueueWolfReferences(fake.db);
        auto resolved = data::LoadMobPopulation(itemCatalog, files.root);
        REQUIRE(fake.db.calls.size() == 2U);
        const auto loot = resolved.zones.front().templates.at("wolf").loot;
        static_assert(std::is_const_v<typename decltype(loot)::element_type>);
        REQUIRE(loot);
        REQUIRE(loot->drops.size() == 1U);
        CHECK(loot->drops.front().itemId == itemId);
        CHECK(loot->drops.front().quantity == 1U);
        CHECK(loot->drops.front().chancePercent == 5.0);
        CHECK(loot->drops.front().requiredPart == 5U);
        const auto ambient = QueryAmbientMobs{ resolved }.GetAmbientMobRows();
        REQUIRE(ambient.Succeeded());
        REQUIRE(ambient.rows.size() == 1U);
        CHECK(ambient.rows.front().loot == loot);
        ZoneRegistry zones;
        REQUIRE(zones.AddZone(ZoneDefinition{ .id = 166U, .zoneName = "fixture" }) == ZoneRegistryError::None);
        const auto spawns = BuildAmbientMobSpawns(ambient.rows, {}, zones);
        REQUIRE(spawns.size() == 1U);
        CHECK(spawns.front().loot == loot);
        resolved.zones.front().templates.at("wolf").attributes.isAmbient = false;
        const auto scripted                                              = QueryMobSpawnPoints{ resolved }.GetMobSpawnPoints({});
        REQUIRE(scripted.Succeeded());
        REQUIRE(scripted.spawnPoints.size() == 1U);
        CHECK(scripted.spawnPoints.front().loot == loot);
        auto unknown                                                    = raw;
        unknown.zones.front().templates.at("wolf").attributes.isAmbient = false;
        const auto unresolvedAmbient                                    = QueryAmbientMobs{ unknown }.GetAmbientMobRows();
        const auto unresolvedScripted                                   = QueryMobSpawnPoints{ unknown }.GetMobSpawnPoints({});
        CHECK_FALSE(unresolvedAmbient.Succeeded());
        CHECK_FALSE(unresolvedScripted.Succeeded());
        CHECK(unresolvedAmbient.dbStatus.message == "unknown loot in template wolf");
        CHECK(unresolvedScripted.dbStatus.message == "unknown loot in template wolf");
    }
}

TEST_CASE("typed loot resolution refuses bad symbols and pins and catalog references with file locators", "[map][data][loot][mobs]")
{
    using namespace bahamut::map;
    using Catch::Matchers::ContainsSubstring;
    const auto          population = PopulationWithDrops("        - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5.0}\n");
    const auto          actualPins = data::ReadFile("data/enums/item.yaml");
    LootPopulationFiles files;
    WriteLootPopulation(files, population, actualPins);
    bahamut::db::testing::ScopedFakeDatabase fake;
    const auto                               locator = (files.root / "zones/fixture/mobs.yaml").generic_string() + ": template wolf loot.drops[0].item ";
    CHECK_THROWS_WITH(data::LoadMobPopulation(std::span<const MapLuaItemEntry>{}, files.root),
                      ContainsSubstring(locator + "GIGANTOAD_SKIN id 10007005 absent from item catalog"));
    files.Write("zones/fixture/mobs.yaml", Replace(population, "GIGANTOAD_SKIN", "NO_SUCH_NATIVE_ITEM"));
    CHECK_THROWS_WITH(data::LoadMobPopulation(kSkinCatalog, files.root), ContainsSubstring(locator + "NO_SUCH_NATIVE_ITEM"));
    files.Write("zones/fixture/mobs.yaml", population);
    for (const std::string_view pin : { "0", "-1", "1.25", "4294967296", "{}", "{id: 0}", "{id: 1.25}", "{id: 4294967296}" })
    {
        INFO(pin);
        files.Write("enums/item.yaml", "values: {GIGANTOAD_SKIN: " + std::string(pin) + "}\n");
        CHECK_THROWS_WITH(data::LoadMobPopulation(kSkinCatalog, files.root), ContainsSubstring(locator + "GIGANTOAD_SKIN"));
        CHECK_THROWS_WITH(data::LoadMobPopulation(kSkinCatalog, files.root), ContainsSubstring("enums/item.yaml"));
    }
    files.Write("enums/item.yaml", "values: []\n");
    CHECK_THROWS_WITH(data::LoadMobPopulation(kSkinCatalog, files.root), ContainsSubstring("enums/item.yaml: values"));
    files.Write("enums/item.yaml", actualPins);
    files.Write("zones/fixture/mobs.yaml", Replace(population, "quantity: 1", "quantity: 0"));
    CHECK_THROWS_WITH(data::LoadPopulationFiles(files.root), ContainsSubstring("mobs.yaml: template wolf: loot.drops[0].quantity"));
    CHECK(fake.db.calls.empty());
}

TEST_CASE("content mob drops resolve by actor class and refuse bad rows with file locators", "[map][data][loot][mobs]")
{
    using namespace bahamut::map;
    using Catch::Matchers::ContainsSubstring;
    LootPopulationFiles files;
    WriteLootPopulation(files, kPopulationFixture, data::ReadFile("data/enums/item.yaml"));
    files.Write("content_mob_drops.yaml", "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 2, chance: 12.5}\n");
    bahamut::db::testing::ScopedFakeDatabase fake;
    EnqueueWolfReferences(fake.db);
    const auto population = data::LoadMobPopulation(kSkinCatalog, files.root);
    REQUIRE(population.contentMobDrops.size() == 1U);
    const auto loot = population.contentMobDrops.at(2201407U);
    REQUIRE(loot);
    REQUIRE(loot->drops.size() == 1U);
    CHECK(loot->drops.front().itemId == static_cast<std::uint32_t>(bahamut::Item::GigantoadSkin));
    CHECK(loot->drops.front().quantity == 2U);
    CHECK(loot->drops.front().chancePercent == 12.5);
    CHECK(loot->drops.front().requiredPart == 0U);

    const std::string path    = (files.root / "content_mob_drops.yaml").generic_string() + ": ";
    const std::array  invalid = {
        std::pair{ "classes: []\n", "classes: expected YAML mapping" },
        std::pair{ "classes:\n  2201408:\n    - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5}\n", "classes.2201408: unknown actor class" },
        std::pair{ "classes:\n  2201407: []\n", "classes.2201407: expected a nonempty drop list" },
        std::pair{ "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 0, chance: 5}\n", "classes.2201407[0]: expected a positive quantity" },
        std::pair{ "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 1, chance: 0}\n", "classes.2201407[0]: expected a positive quantity" },
        std::pair{ "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 1, chance: 100.5}\n", "classes.2201407[0]: expected a positive quantity" },
        std::pair{ "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 1, chance: .nan}\n", "classes.2201407[0]: expected a positive quantity" },
        std::pair{ "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 1}\n", "classes.2201407[0]: missing YAML field: chance" },
        std::pair{ "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5, required_part: 1}\n", "classes.2201407[0]: " },
        std::pair{ "classes:\n  2201407:\n    - {item: NO_SUCH_NATIVE_ITEM, quantity: 1, chance: 5}\n", "classes.2201407[0].item NO_SUCH_NATIVE_ITEM" },
        std::pair{ "classes:\n  2201407:\n    - {item: MUTTON_LOIN, quantity: 1, chance: 5}\n", "classes.2201407[0].item MUTTON_LOIN id 3011005 absent from item catalog" },
        std::pair{ "classes:\n  2201407:\n    - {item: GIGANTOAD_SKIN, quantity: 1, chance: 5}\n    - {item: GIGANTOAD_SKIN, quantity: 2, chance: 1}\n", "classes.2201407[1]: duplicate item GIGANTOAD_SKIN" },
    };
    for (const auto& [text, message] : invalid)
    {
        INFO(text);
        files.Write("content_mob_drops.yaml", text);
        EnqueueWolfReferences(fake.db);
        CHECK_THROWS_WITH(data::LoadMobPopulation(kSkinCatalog, files.root), ContainsSubstring(path + message));
    }
}

TEST_CASE("normal mob additions load their pools and ranges and typed drops", "[map][data][database][loot][mobs]")
{
    using namespace bahamut::map;
    const auto items = QueryItems{}.GetItems();
    REQUIRE(items.Succeeded());
    const auto population = data::LoadMobPopulation(items.entries);
    const auto ambient    = QueryAmbientMobs{ population }.GetAmbientMobRows();
    REQUIRE(ambient.Succeeded());

    struct Expected
    {
        std::string_view name;
        std::uint32_t    firstSpawn;
        std::uint32_t    count;
        std::uint32_t    actorClassId;
        std::uint16_t    minimum;
        std::uint16_t    maximum;
        std::size_t      drops;
    };

    const std::array<Expected, 36> expected = { {
        { "fire_elemental_44603", 128615U, 4U, 2104601U, 30U, 54U, 6U },
        { "wind_elemental_44606", 128619U, 4U, 2104801U, 60U, 69U, 4U },
        { "flamedrake_44611", 129418U, 4U, 2102203U, 70U, 72U, 11U },
        { "goddess_girdle_44614", 129422U, 3U, 2105408U, 42U, 45U, 8U },
        { "earth_elemental_44620", 130348U, 4U, 2104901U, 70U, 75U, 9U },
        { "emperor_apkallu_44621", 130352U, 4U, 2102904U, 60U, 69U, 14U },
        { "ice_elemental_44626", 130356U, 4U, 2104701U, 50U, 59U, 2U },
        { "kobold_pickman_44627", 130360U, 4U, 2106628U, 20U, 29U, 2U },
        { "lightning_beetle_44628", 130364U, 4U, 2105803U, 16U, 17U, 2U },
        { "vodyanoi_44634", 130368U, 4U, 2103107U, 80U, 80U, 9U },
        { "wild_ewe_44636", 130372U, 4U, 2106003U, 18U, 18U, 2U },
        { "skeleton_swordbearer_44649", 143476U, 1U, 2101903U, 40U, 44U, 15U },
        { "arbor_squirrel_44651", 145317U, 4U, 2104005U, 19U, 19U, 11U },
        { "goblin_bouncer_44655", 145321U, 4U, 2110305U, 49U, 54U, 14U },
        { "wild_hog_44662", 145325U, 1U, 2101501U, 44U, 44U, 12U },
        { "cave_bat_44664", 150391U, 1U, 2104102U, 5U, 9U, 14U },
        { "ice_elemental_44671", 150392U, 4U, 2104701U, 30U, 39U, 2U },
        { "fire_elemental_44682", 151533U, 3U, 2104601U, 41U, 43U, 6U },
        { "screaming_kalong_44684", 152545U, 4U, 2104107U, 40U, 44U, 13U },
        { "goblin_mugger_44687", 154421U, 4U, 2110309U, 71U, 76U, 9U },
        { "snurble_44688", 154425U, 1U, 2104403U, 65U, 69U, 13U },
        { "will_o_the_wisp_44689", 154426U, 1U, 2109901U, 17U, 17U, 2U },
        { "giant_bat_44737", 157271U, 1U, 2104105U, 25U, 29U, 5U },
        { "fallen_soldier_44694", 170309U, 1U, 2101803U, 55U, 64U, 13U },
        { "ked_44695", 170310U, 1U, 2100605U, 56U, 56U, 11U },
        { "roadrunner_44697", 170311U, 4U, 2102007U, 53U, 56U, 14U },
        { "fire_elemental_44704", 171448U, 4U, 2104601U, 40U, 49U, 6U },
        { "inferno_drake_44705", 171452U, 4U, 2102204U, 75U, 79U, 12U },
        { "amalj_aa_javelineer_44708", 172406U, 1U, 2162010U, 27U, 29U, 1U },
        { "cockatrice_44711", 172407U, 4U, 2102005U, 50U, 54U, 15U },
        { "goblin_bouncer_44713", 172411U, 4U, 2110305U, 49U, 54U, 14U },
        { "megalocrab_44715", 172415U, 4U, 2207603U, 54U, 56U, 16U },
        { "sphene_doblyn_44723", 172419U, 4U, 2102109U, 50U, 54U, 11U },
        { "spinesnap_ogre_44724", 172423U, 4U, 2102503U, 48U, 53U, 5U },
        { "wight_warrior_44727", 172427U, 4U, 2101905U, 27U, 29U, 15U },
        { "ravenous_billygoat_44736", 174435U, 3U, 2102303U, 40U, 44U, 16U },
    } };
    std::size_t                    checkedSpawns{};
    std::size_t                    checkedDrops{};
    for (const auto& value : expected)
    {
        INFO(value.name);
        const auto zone = std::find_if(population.zones.begin(), population.zones.end(), [&value](const auto& entry)
                                       {
                                           return entry.zoneId == value.firstSpawn / 1000U;
                                       });
        REQUIRE(zone != population.zones.end());
        const auto& definition = zone->templates.at(std::string(value.name));
        CHECK(population.pools.at(definition.pool).actorClassId == value.actorClassId);
        CHECK(definition.attributes.isAmbient);
        CHECK(definition.attributes.respawnTime == 60U);
        REQUIRE(definition.loot);
        REQUIRE(definition.loot->drops.size() == value.drops);
        REQUIRE(definition.authoredDrops.size() == value.drops);
        if (value.name == "fallen_soldier_44694")
        {
            REQUIRE(definition.authoredDrops[7].item == "EARTH_CLUSTER");
            CHECK(definition.loot->drops[7].chancePercent == 0.125);
        }
        for (std::size_t index = 0; index < value.drops; ++index)
        {
            const auto& drop = definition.loot->drops[index];
            CHECK(std::any_of(items.entries.begin(), items.entries.end(), [&drop](const auto& item)
                              {
                                  return item.itemId == drop.itemId;
                              }));
            CHECK(drop.quantity == 1U);
            ++checkedDrops;
        }
        for (std::uint32_t index = 0; index < value.count; ++index)
        {
            const auto row = std::find_if(ambient.rows.begin(), ambient.rows.end(), [&value, index](const auto& entry)
                                          {
                                              return entry.bnpcId == value.firstSpawn + index;
                                          });
            REQUIRE(row != ambient.rows.end());
            CHECK(row->zoneId == zone->zoneId);
            CHECK(row->actorClassId == value.actorClassId);
            CHECK(row->level == value.minimum);
            CHECK(row->maxLevel == value.maximum);
            CHECK(row->loot == definition.loot);
            CHECK(row->respawnTimeSeconds == 60U);
            CHECK(row->roams);
            CHECK(row->despawnOnConditionLoss);
            CHECK(row->spawnStartHour == definition.attributes.spawnStartHour);
            CHECK(row->spawnEndHour == definition.attributes.spawnEndHour);
            ++checkedSpawns;
        }
    }
    CHECK(checkedSpawns == 114U);
    CHECK(checkedDrops == 334U);
}

TEST_CASE("normal mob night spawns honor their authored time window", "[map][data][mobs]")
{
    using namespace bahamut::map;
    const auto                         population = data::LoadPopulationFiles();
    const std::array<std::uint32_t, 5> expected   = { 170309U, 172427U, 172428U, 172429U, 172430U };
    std::size_t                        checked{};
    for (const auto& zone : population.zones)
    {
        for (const auto& spawn : zone.spawns)
        {
            if (std::find(expected.begin(), expected.end(), spawn.id) == expected.end())
            {
                continue;
            }
            INFO(spawn.id);
            const auto& attributes = zone.templates.at(spawn.templateName).attributes;
            CHECK(attributes.spawnStartHour == 18U);
            CHECK(attributes.spawnEndHour == 6U);
            CHECK(attributes.despawnOnConditionLoss);
            const AmbientSpawnConditions conditions{ attributes.spawnStartHour, attributes.spawnEndHour, attributes.spawnWeather };
            CHECK_FALSE(IsAmbientSpawnEligible(conditions, EorzeaTime{ 17, 59, 59 }, 0U));
            CHECK(IsAmbientSpawnEligible(conditions, EorzeaTime{ 18, 0, 0 }, 0U));
            CHECK(IsAmbientSpawnEligible(conditions, EorzeaTime{ 0, 0, 0 }, 0U));
            CHECK(IsAmbientSpawnEligible(conditions, EorzeaTime{ 5, 59, 59 }, 0U));
            CHECK_FALSE(IsAmbientSpawnEligible(conditions, EorzeaTime{ 6, 0, 0 }, 0U));
            ++checked;
        }
    }
    CHECK(checked == expected.size());
}
