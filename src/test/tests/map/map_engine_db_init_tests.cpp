#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "harness/temp_directory.h"
#include "map/lua/activity_catalog.h"
#include "mob/mob_parts.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "actor/static_actors.h"
#include "actor/status_effect_catalog.h"
#include "common/db/fake_database.h"
#include "cpp_module.h"
#include "data/enums/item.h"
#include "data/loader.h"
#include "db/libmariadb/libmariadb_database.h"
#include "director/mob_spawn_points.h"
#include "env.h"
#include "fixtures/log_capture.h"
#include "fixtures/map_engine_test_access.h"
#include "harness/test_application.h"
#include "harness/test_char.h"
#include "ipp_message.h"
#include "json.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "lua/guildleves.h"
#include "lua/lua_host.h"
#include "lua/map_lua_item_data.h"
#include "map_engine.h"
#include "map_runtime.h"
#include "map_runtime_movement.h"
#include "map_settings.h"
#include "map_static_data.h"
#include "mob/ambient_mobs.h"
#include "mob/mob_skill_list.h"
#include "mob/mob_state_machine.h"
#include "mob/monster_speeds.h"
#include "net/tcp_listener.h"
#include "protocol/sub_packet.h"
#include "service/service_descriptor.h"
#include "settings.h"
#include "zmq/zmq_service.h"
#include "zone/zone_private_area.h"
#include <cmath>

#include "map_runtime_tests_common.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::FakeDatabase;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

void SetValidConnectionSettings()
{
    bahamut::settings::Set("network.SQL_HOST", std::string("127.0.0.1"));
    bahamut::settings::Set("network.SQL_PORT", 3306.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string("bahamut"));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string(""));
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb"));
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);
}

void EnqueueCharsetProbe(FakeDatabase& db)
{
    db.enqueueSelect(
        { "character_set_database", "collation_database", "character_set_client", "character_set_connection", "character_set_results" },
        { Row{
            std::string("utf8mb4"),
            std::string("utf8mb4_general_ci"),
            std::string("utf8mb4"),
            std::string("utf8mb4"),
            std::string("utf8mb4") } });
}

const std::vector<std::string> kServerZoneColumns     = { "id", "server_ip", "server_port" };
const std::vector<std::string> kZoneDefinitionColumns = {
    "id", "zone_name", "place_name", "region_id", "class_path", "day_music", "night_music", "battle_music", "is_isolated", "is_inn", "can_ride_chocobo", "can_stealth", "is_instance_raid", "load_nav_mesh", "is_ward"
};
const std::vector<std::string> kZonePrivateAreaColumns = {
    "id", "parent_zone_id", "class_path", "private_area_name", "private_area_type", "day_music", "night_music", "battle_music"
};
const std::vector<std::string> kZoneEntranceColumns = {
    "id", "zone_id", "private_area_name", "spawn_type", "spawn_x", "spawn_y", "spawn_z", "spawn_rotation"
};
const std::vector<std::string> kSeamlessBoundaryColumns = {
    "id", "region_id", "zone1_id", "zone2_id", "zone1_bounding_box_x1", "zone1_bounding_box_z1", "zone1_bounding_box_x2", "zone1_bounding_box_z2", "zone2_bounding_box_x1", "zone2_bounding_box_z1", "zone2_bounding_box_x2", "zone2_bounding_box_z2", "merge_bounding_box_x1", "merge_bounding_box_z1", "merge_bounding_box_x2", "merge_bounding_box_z2"
};
const std::vector<std::string> kZoneLineColumns = {
    "id", "source_zone_id", "source_bounding_box_x1", "source_bounding_box_z1", "source_bounding_box_x2", "source_bounding_box_z2", "source_height_min", "source_height_max", "destination_zone_id", "spawn_type", "destination_x", "destination_y", "destination_z", "destination_rotation", "destination_lateral_spread"
};
const std::vector<std::string> kScriptActorColumns = {
    "id", "actor_class_id", "unique_id", "zone_id", "private_area_name", "private_area_level", "position_x", "position_y", "position_z", "rotation", "actor_state", "animation_id", "custom_display_name", "class_path"
};
const std::vector<std::string> kRegionWeatherPoolColumns = { "region_id", "weather_id" };
const std::vector<std::string> kAetheryteSpawnColumns    = {
    "aetheryte_id", "position_x", "position_y", "position_z", "rotation", "zone_id"
};
const std::vector<std::string> kLevelGrowthColumns = {
    "level", "exp_to_next_level", "physical_bonus_point", "physical_bonus_max_per_attribute"
};

std::vector<Row> MakeLevelGrowthRows()
{
    constexpr std::array<std::int32_t, 50> thresholds = {
        570, 700, 880, 1100, 1500, 1800, 2300, 3200, 4300, 5000, 5900, 6800, 7700, 8700, 9700, 11000, 12000, 13000, 15000, 16000, 20000, 22000, 23000, 25000, 27000, 29000, 31000, 33000, 35000, 38000, 45000, 47000, 50000, 53000, 56000, 59000, 62000, 65000, 68000, 71000, 74000, 78000, 81000, 85000, 89000, 92000, 96000, 100000, 100000, 110000
    };

    std::vector<Row> rows;
    rows.reserve(thresholds.size());
    for (std::size_t index = 0; index < thresholds.size(); ++index)
    {
        rows.push_back(Row{
            static_cast<std::int64_t>(index + 1),
            static_cast<std::int64_t>(thresholds[index]),
            index < 9 ? Cell{} : Cell{ static_cast<std::int64_t>(5 + index - 9) },
            index < 9 ? Cell{} : Cell{ static_cast<std::int64_t>(3 + (index - 9) / 2) } });
    }
    return rows;
}

void EnqueueLevelGrowth(FakeDatabase& db)
{
    db.enqueueSelect(kLevelGrowthColumns, MakeLevelGrowthRows());
}

const std::vector<std::string> kItemDataColumns = {
    "item_id", "name", "category", "max_stack", "sell_price", "is_rare", "is_exclusive", "damage_power", "damage_interval", "main_skill", "kind", "weapon_id", "equipment_id", "variant_id", "color_id", "off_hand_weapon_id", "off_hand_equipment_id", "off_hand_variant_id", "equip_point", "durability", "equipment_level", "repair_item", "repair_item_quantity", "equipment_item_id", "armor_defense", "param_bonus_type5", "param_bonus_value5", "param_bonus_type6", "param_bonus_value6", "param_bonus_type7", "param_bonus_value7", "param_bonus_type8", "param_bonus_value8", "param_bonus_type9", "param_bonus_value9", "param_bonus_type10", "param_bonus_value10", "ammo_virtual_damage_power"
};

Row MakeItemRow(const bahamut::map::MapLuaItemEntry& item)
{
    Row        row(kItemDataColumns.size());
    const auto set = [&](std::string_view name, Cell value)
    {
        const auto column = std::find(kItemDataColumns.begin(), kItemDataColumns.end(), name);
        REQUIRE(column != kItemDataColumns.end());
        row[static_cast<std::size_t>(column - kItemDataColumns.begin())] = std::move(value);
    };
    set("item_id", std::int64_t{ item.itemId });
    set("name", item.name);
    set("category", item.category);
    set("max_stack", std::int64_t{ item.maxStack });
    for (const auto name : { "sell_price", "main_skill", "kind", "durability", "equipment_level" })
    {
        set(name, std::int64_t{ 0 });
    }
    set("is_rare", std::int64_t{ item.isRare });
    set("is_exclusive", std::int64_t{ item.isExclusive });
    return row;
}

std::vector<Row> MakeItemRows(bool includeSkin = true)
{
    std::vector<Row> rows;
    for (const auto& item : bahamut::test::ProductionMapStaticData()->items)
    {
        if (includeSkin || item.itemId != static_cast<std::uint32_t>(bahamut::Item::GigantoadSkin))
        {
            rows.push_back(MakeItemRow(item));
        }
    }
    return rows;
}

const std::vector<std::string> kGuildleveColumns = {
    "id", "class_type", "location", "level", "aetheryte", "plate_id", "border_id", "objective", "party_recommended", "target_location", "authority", "time_limit", "skill", "favor_count", "aim_num1", "aim_num2", "aim_num3", "aim_num4", "item1", "item2", "item3", "item4", "mob1", "mob2", "mob3", "mob4", "faction_credit_required"
};
const std::vector<std::string> kRecipeColumns = {
    "id", "crafted_item", "crafted_quantity", "crystal0_id", "crystal0_quantity", "crystal1_id", "crystal1_quantity", "material0", "material1", "material2", "material3", "material4", "material5", "material6", "material7"
};

// Rows and column names come from the authored SQL seed, like the production catalog.
void EnqueueLocalGuildleveCatalog(FakeDatabase& db)
{
    const std::string sql      = bahamut::map::data::ReadFile("sql/passive_guildleve_craft.sql");
    const auto        ddlStart = sql.find("CREATE TABLE IF NOT EXISTS `passive_guildleve_craft` (");
    const auto        ddlEnd   = sql.find(") ENGINE=", ddlStart);
    REQUIRE(ddlStart != std::string::npos);
    REQUIRE(ddlEnd != std::string::npos);
    const std::string        ddl = sql.substr(ddlStart, ddlEnd - ddlStart);
    std::vector<std::string> columns;
    const std::regex         columnPattern(R"sql(\n  `([^`]+)` )sql");
    for (std::sregex_iterator it(ddl.begin(), ddl.end(), columnPattern), end; it != end; ++it)
    {
        columns.push_back((*it)[1].str());
    }
    std::vector<Row> rows;
    const std::regex insert(R"sql(INSERT INTO passive_guildleve_craft VALUES \(([^)]+)\);)sql");
    for (std::sregex_iterator it(sql.begin(), sql.end(), insert), end; it != end; ++it)
    {
        Row                row;
        std::istringstream values((*it)[1].str());
        for (std::string value; std::getline(values, value, ',');)
        {
            row.emplace_back(static_cast<std::uint64_t>(std::stoull(value)));
        }
        REQUIRE(row.size() == columns.size());
        rows.push_back(std::move(row));
    }
    REQUIRE_FALSE(rows.empty());
    db.enqueueSelect(std::move(columns), std::move(rows));
}

void EnqueueGatheringActorClasses(FakeDatabase& db)
{
    const std::string conditions =
        R"({"noticeEventConditions":[{"unknown1":6,"unknown2":0,"conditionName":"pushCommand"}],"pushWithCircleEventConditions":[{"radius":"4.0","outwards":"false","silent":"true","conditionName":"pushCommandIn"},{"radius":"4.0","outwards":"true","silent":"true","conditionName":"pushCommandOut"}]})";
    std::vector<Row> actorClasses;
    // Push commands follow sql/actor_push_commands.sql in actor class order.
    constexpr std::array<std::pair<std::uint32_t, std::int64_t>, 6> kClasses = { { { 1200052U, 20001 },
                                                                                   { 1200053U, 20005 },
                                                                                   { 1200054U, 20002 },
                                                                                   { 1200055U, 20006 },
                                                                                   { 1200056U, 20003 },
                                                                                   { 1200057U, 20007 } } };
    for (const auto& [id, pushCommand] : kClasses)
    {
        actorClasses.push_back(Row{
            static_cast<std::int64_t>(id),
            std::string("/Chara/Npc/Object/MiningPoint"),
            std::int64_t(3),
            std::int64_t(0),
            conditions,
            pushCommand,
            std::int64_t(0),
            std::int64_t(6) });
    }
    db.enqueueSelect(
        { "id", "class_path", "property_flags", "display_name_id", "event_conditions", "push_command", "push_command_sub", "push_command_priority" },
        std::move(actorClasses));
}

const std::vector<std::string> kMobSkillListColumns  = { "skill_list_id", "skill_id" };
const std::vector<std::string> kBattleCommandColumns = {
    "id", "class_job", "level", "tp_cost", "recast_time", "cast_time", "cast_type", "battle_animation", "animation_duration", "num_hits", "position_bonus", "aoe_type", "aoe_range", "aoe_min_range", "aoe_cone_angle", "aoe_rotate_angle", "aoe_target", "command_type", "action_type", "action_property", "base_potency", "mp_cost", "range", "min_range", "best_range", "range_height", "range_width", "is_ranged", "status_id", "status_duration", "main_target", "valid_target", "status_chance", "accuracy_mod", "combo_id1", "combo_id2", "combo_step", "proc_requirement"
};

const std::vector<std::string> kAppearanceColumns = {
    "base", "size", "hair_style", "hair_highlight_color", "hair_variation", "face_type", "characteristics", "characteristics_color", "face_eyebrows", "face_iris_size", "face_eye_shape", "face_nose", "face_features", "face_mouth", "ears", "hair_color", "skin_color", "eye_color", "voice", "main_hand", "off_hand", "sp_main_hand", "sp_off_hand", "throwing", "pack", "pouch", "head", "body", "legs", "hands", "feet", "waist", "neck", "left_ear", "right_ear", "left_index", "right_index", "left_finger", "right_finger"
};

std::vector<std::string> MakeBattleNpcAppearanceColumns()
{
    std::vector<std::string> columns = { "id" };
    columns.insert(columns.end(), kAppearanceColumns.begin(), kAppearanceColumns.end());
    return columns;
}

std::vector<std::string> MakeActorSpawnColumns()
{
    std::vector<std::string> columns = kScriptActorColumns;
    columns.insert(columns.end(), kAppearanceColumns.begin(), kAppearanceColumns.end());
    columns.push_back("property_flags");
    columns.push_back("display_name_id");
    columns.push_back("event_conditions");
    columns.push_back("replay_kind");
    columns.push_back("map_obj_layout");
    columns.push_back("map_obj_instance");
    columns.push_back("opening_active_target");
    columns.push_back("push_command");
    columns.push_back("push_command_sub");
    columns.push_back("push_command_priority");
    columns.push_back("quest_ids");
    return columns;
}

void EnqueueMobSkillLists(FakeDatabase& db)
{
    db.enqueueSelect(kMobSkillListColumns, {});
}

void EnqueueMobSpellLists(FakeDatabase& db)
{
    // Startup refuses a pool that names an unseeded list, so every list the pools use gets a row.
    std::map<std::uint32_t, Row> lists;
    for (const auto& [name, pool] : bahamut::map::data::LoadPopulationFiles().pools)
    {
        if (pool.spellListId != 0U && pool.spellListId != 3U)
        {
            lists.emplace(pool.spellListId, Row{ static_cast<std::int64_t>(pool.spellListId), std::int64_t{ 27355 } });
        }
    }
    std::vector<Row> rows{ Row{ std::int64_t{ 3 }, std::int64_t{ 27355 } }, Row{ std::int64_t{ 3 }, std::int64_t{ 27356 } } };
    for (auto& [id, row] : lists)
    {
        rows.push_back(std::move(row));
    }
    db.enqueueSelect({ "spell_list_id", "spell_id" }, std::move(rows));
}

const std::vector<std::string> kStatusEffectColumns = { "id", "silent_on_loss", "status_loss_text_id", "overwrite" };

void EnqueueStatusEffects(FakeDatabase& db, bool seeded = true)
{
    if (!seeded)
    {
        db.enqueueSelect(kStatusEffectColumns, {});
        return;
    }
    db.enqueueSelect(
        kStatusEffectColumns,
        { Row{ static_cast<std::int64_t>(223011), static_cast<std::int64_t>(0), static_cast<std::int64_t>(30338), static_cast<std::int64_t>(2) } });
}

TEST_CASE("Status effect catalog loads loss text", "[map][map-engine-db-init]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        kStatusEffectColumns,
        { Row{ static_cast<std::int64_t>(223011), static_cast<std::int64_t>(0), static_cast<std::int64_t>(30338), static_cast<std::int64_t>(2) },
          Row{ static_cast<std::int64_t>(223001), static_cast<std::int64_t>(0), static_cast<std::int64_t>(30331), static_cast<std::int64_t>(3) },
          Row{ static_cast<std::int64_t>(223002), static_cast<std::int64_t>(1), static_cast<std::int64_t>(30331), static_cast<std::int64_t>(0) } });

    const bahamut::map::StatusEffectCatalogResult result      = bahamut::map::LoadStatusEffectCatalog();
    const auto                                    poison      = result.catalog.FindLossText(223011);
    const auto                                    poisonShort = result.catalog.FindLossText(23011);
    const auto                                    quick       = result.catalog.FindLossText(223001);
    const auto                                    silentRow   = result.catalog.FindLossText(223002);

    BAHAMUT_REQUIRE(result.Succeeded(), "status effect query should succeed");
    BAHAMUT_REQUIRE(result.catalog.Size() == 3, "status effect query should index every row");
    BAHAMUT_REQUIRE((poison.has_value() && poison->lossTextId == 30338 && !poison->silentOnLoss), "a debuff row should carry its 30338 loss text");
    BAHAMUT_REQUIRE((poisonShort.has_value() && poisonShort->lossTextId == 30338), "the storage id without the 200000 base should resolve the same row");
    BAHAMUT_REQUIRE((quick.has_value() && quick->lossTextId == 30331), "a buff row should carry its 30331 loss text");
    BAHAMUT_REQUIRE((silentRow.has_value() && silentRow->silentOnLoss), "silent_on_loss should load from its column");
    BAHAMUT_REQUIRE((result.catalog.FindAddPolicy(223011) == bahamut::map::AddPolicy::ReplaceIfNotWeaker && result.catalog.FindAddPolicy(23011) == bahamut::map::AddPolicy::ReplaceIfNotWeaker && result.catalog.FindAddPolicy(223001) == bahamut::map::AddPolicy::ReplaceIfStronger && result.catalog.FindAddPolicy(223002) == bahamut::map::AddPolicy::KeepExisting), "overwrite should load as the add policy");
    BAHAMUT_REQUIRE(result.catalog.FindAddPolicy(223999) == bahamut::map::AddPolicy::Replace, "a status without a row should always replace");
}

TEST_CASE("Mob skill list catalog loads multiple skills", "[map][map-engine-db-init]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        kMobSkillListColumns,
        { Row{ static_cast<std::int64_t>(20), static_cast<std::int64_t>(23311) },
          Row{ static_cast<std::int64_t>(20), static_cast<std::int64_t>(23312) },
          Row{ static_cast<std::int64_t>(20), static_cast<std::int64_t>(23312) },
          Row{ static_cast<std::int64_t>(2), static_cast<std::int64_t>(23144) } });

    bahamut::map::QueryMobSkillLists        repository;
    const bahamut::map::MobSkillListsResult result =
        repository.GetMobSkillLists();
    const std::vector<std::uint32_t>* haughtpoxSkills = result.catalog.Find(20);
    const std::vector<std::uint32_t>* foulBiteSkills  = result.catalog.Find(2);

    BAHAMUT_REQUIRE(result.Succeeded(), "mob skill-list query should succeed");
    BAHAMUT_REQUIRE(result.catalog.Size() == 2, "mob skill-list query should index two lists");
    BAHAMUT_REQUIRE((haughtpoxSkills != nullptr && *haughtpoxSkills == std::vector<std::uint32_t>{ 23311, 23312 }), "mob skill-list query should preserve multiple unique skills");
    BAHAMUT_REQUIRE((foulBiteSkills != nullptr && *foulBiteSkills == std::vector<std::uint32_t>{ 23144 }), "mob skill-list query should preserve the single-command list");
}

Row MakeZoneDefinitionRow(
    std::uint32_t id,
    std::string   zoneName,
    std::uint32_t regionId,
    std::string   classPath)
{
    return Row{
        static_cast<std::int64_t>(id), std::move(zoneName), std::string(), static_cast<std::int64_t>(regionId), std::move(classPath), static_cast<std::int64_t>(60), static_cast<std::int64_t>(61), static_cast<std::int64_t>(21), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(1), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0)
    };
}

Row MakeServerZoneRow(std::uint32_t id)
{
    return Row{
        static_cast<std::int64_t>(id),
        std::string("127.0.0.1"),
        static_cast<std::int64_t>(1989)
    };
}

Row MakeScriptActorRow(
    std::uint32_t spawnId,
    std::uint32_t actorClassId,
    std::string   uniqueId,
    std::uint32_t zoneId)
{
    return Row{
        static_cast<std::int64_t>(spawnId), static_cast<std::int64_t>(actorClassId), std::move(uniqueId), static_cast<std::int64_t>(zoneId), std::string(""), static_cast<std::int64_t>(0), 1.0, 2.0, 3.0, 4.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(1003), Cell{}, std::string("/Chara/Npc/Populace/PopulaceStandard")
    };
}

Row MakeBattleNpcAppearanceRow(std::uint32_t actorClassId)
{
    Row row{ static_cast<std::int64_t>(actorClassId) };
    for (std::size_t index = 0; index < kAppearanceColumns.size(); ++index)
    {
        row.emplace_back(static_cast<std::int64_t>(0));
    }
    return row;
}

Row MakeActorSpawnRow(
    std::uint32_t spawnId,
    std::uint32_t actorClassId,
    std::string   uniqueId,
    std::uint32_t zoneId,
    std::uint16_t pushCommand         = 0,
    std::uint32_t pushCommandSub      = 0,
    std::uint8_t  pushCommandPriority = 0)
{
    Row row{
        static_cast<std::int64_t>(spawnId), static_cast<std::int64_t>(actorClassId), std::move(uniqueId), static_cast<std::int64_t>(zoneId), std::string(""), static_cast<std::int64_t>(0), 1.0, 2.0, 3.0, 4.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(1003), Cell{}, std::string("/Chara/Npc/Populace/PopulaceStandard")
    };
    for (std::size_t index = 0; index < kAppearanceColumns.size(); ++index)
    {
        row.emplace_back(static_cast<std::int64_t>(0));
    }
    row.emplace_back(static_cast<std::int64_t>(0));
    row.emplace_back(static_cast<std::int64_t>(0));
    row.emplace_back(Cell{});
    row.emplace_back(static_cast<std::int64_t>(0));
    row.emplace_back(static_cast<std::int64_t>(0));
    row.emplace_back(static_cast<std::int64_t>(0));
    row.emplace_back(static_cast<std::int64_t>(0));
    row.emplace_back(static_cast<std::int64_t>(pushCommand));
    row.emplace_back(static_cast<std::int64_t>(pushCommandSub));
    row.emplace_back(static_cast<std::int64_t>(pushCommandPriority));
    row.emplace_back(Cell{});
    return row;
}

void EnqueuePopulationReferences(FakeDatabase& database)
{
    const auto                   population = bahamut::map::data::LoadPopulationFiles();
    std::map<std::uint32_t, Row> classes;
    std::map<std::uint32_t, Row> races;
    for (const auto& [name, pool] : population.pools)
    {
        classes.emplace(pool.actorClassId, Row{ static_cast<std::int64_t>(pool.actorClassId), std::string("/Chara/Npc/Monster/Lemming/LemmingStandard"), std::int64_t(0), std::int64_t(0), std::string{} });
        if (pool.mobRaceId)
        {
            races.emplace(*pool.mobRaceId, Row{ static_cast<std::int64_t>(*pool.mobRaceId), std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 } });
        }
    }
    // Production startup requires every race in the part table to exist in mob_races.
    for (const auto& [raceId, mask] : bahamut::map::DecodeRacePartMasks(bahamut::map::data::ReadFile("data/mob_race_parts.yaml")))
    {
        races.emplace(raceId, Row{ static_cast<std::int64_t>(raceId), std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 }, std::int64_t{ 0 } });
    }
    // Startup also requires every class in the speed table to exist in actor_class.
    for (const auto& [classId, speeds] : bahamut::map::DecodeMonsterSpeeds(bahamut::map::data::ReadFile("data/monster_speeds.yaml")))
    {
        classes.emplace(classId, Row{ static_cast<std::int64_t>(classId), std::string("/Chara/Npc/Monster/Lemming/LemmingStandard"), std::int64_t(0), std::int64_t(0), std::string{} });
    }
    std::vector<Row> classRows;
    std::vector<Row> raceRows;
    for (auto& [id, row] : classes)
    {
        classRows.push_back(std::move(row));
    }
    for (auto& [id, row] : races)
    {
        raceRows.push_back(std::move(row));
    }
    database.enqueueSelect({ "id", "class_path", "property_flags", "display_name_id", "event_conditions" }, std::move(classRows));
    database.enqueueSelect({ "mob_race_id", "fire", "ice", "wind", "earth", "lightning", "water", "element" }, std::move(raceRows));
}

constexpr std::uint32_t kUnregisteredCommandId = 22114;

std::vector<bahamut::map::ZonePrivateArea> MakeContentAreaRows()
{
    const std::string classPath(bahamut::map::kBattleNpcSpawnContentAreaClassPath);
    return {
        { 15, 128, classPath, "SimpleContentMan0l101", 1, 37, 0, 0 },
        { 21, 150, classPath, "SimpleContentMan0g101", 1, 52, 52, 13 },
        { 25, 209, classPath, "SimpleContentMan0u101", 1, 66, 66, 0 },
        { 26, 170, classPath, "SimpleContentMan0u102", 1, 68, 68, 25 },
        { 31, 166, classPath, "SimpleContent30010", 1, 0, 0, 0 },
        { 32, 193, classPath, "SimpleContent30002", 1, 0, 0, 0 },
        { 33, 184, classPath, "SimpleContent30079", 1, 0, 0, 0 },
        { 64, 192, classPath, "SimpleContentMan2l001", 1, 42, 0, 0 },
        { 65, 153, classPath, "SimpleContentMan2g001", 1, 9, 0, 0 },
        { 66, 170, classPath, "SimpleContentMan2u001", 1, 68, 68, 25 },
    };
}

class PartialGuildleveRoot
{
public:
    PartialGuildleveRoot()
    {
        static std::atomic<std::uint64_t> serial{ 0 };
        root_ = std::filesystem::temp_directory_path() / ("bahamut-g01-partial-" +
                                                          std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++serial));
        if (!std::filesystem::create_directory(root_))
        {
            throw std::runtime_error("partial Guildleve fixture directory exists");
        }
        std::ofstream output(root_ / "60000.yaml", std::ios::binary);
        output << R"(guildleve_id: 60000
content_area_name: SimpleContentFixture60000
objective_mode: kill_all
target_actor_classes: [2201407]
markers:
  - {index: 0, zone_id: 155, x: 1, y: 2, z: 3, radius: 15, anchor_battle_npc_id: 930000001}
  - {index: 1, zone_id: 155, x: 2, y: 2, z: 3, radius: 15, anchor_battle_npc_id: 930000002}
  - {index: 2, zone_id: 155, x: 3, y: 2, z: 3, radius: 15, anchor_battle_npc_id: 930000003}
)";
        output.close();
        if (!output)
        {
            throw std::runtime_error("partial Guildleve fixture write failed");
        }
    }

    ~PartialGuildleveRoot()
    {
        std::error_code error;
        std::filesystem::remove(root_ / "60000.yaml", error);
        std::filesystem::remove(root_, error);
    }

    const std::filesystem::path& Path() const
    {
        return root_;
    }

private:
    std::filesystem::path root_;
};

Row MakePartialGuildleveRow()
{
    return Row{ 60000, 1, 2, 1, 1280001, 20021, 20005, 10011, 0, 0, 40038, 30, 0, 10, 1, 0, 0, 0, 0, 0, 0, 0, 3204001, 0, 0, 0, 0 };
}

// The production chest and reward lists must name catalog leves, so the partial catalog also
// holds a bare row for each.
std::vector<Row> MakePartialGuildleveRows()
{
    const auto&                rules = bahamut::map::data::guildleves::LoadBonusChestRules();
    std::vector<std::uint32_t> ids;
    for (const auto& row : rules.gilOverrides)
    {
        ids.push_back(row.guildleveId);
    }
    for (const auto& row : rules.factionPools)
    {
        ids.push_back(row.guildleveId);
    }
    for (const auto& row : rules.positions)
    {
        ids.push_back(row.guildleveId);
    }
    for (const auto& row : bahamut::map::data::guildleves::LoadRewardTable().rows)
    {
        ids.push_back(row.guildleveId);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    std::vector<Row> rows{ MakePartialGuildleveRow() };
    for (const auto id : ids)
    {
        auto row = MakePartialGuildleveRow();
        row[0]   = Cell{ static_cast<std::int64_t>(id) };
        rows.push_back(std::move(row));
    }
    return rows;
}

bahamut::map::MapConfig MakeProductionConfig()
{
    bahamut::map::MapConfig config;
    config.descriptor.kind            = bahamut::ServiceKind::Map;
    config.descriptor.defaultEndpoint = { "127.0.0.1", 1989 };
    config.staticActorsPath           = bahamut::map::ResolveDefaultStaticActorsManifestPath();
    return config;
}

class InvalidAoeScriptsRoot
{
public:
    InvalidAoeScriptsRoot()
    {
        static std::atomic<std::uint64_t> serial{ 0 };
        root = std::filesystem::temp_directory_path() / ("bahamut-invalid-aoe-" +
                                                         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++serial));
        if (!std::filesystem::create_directory(root))
        {
            throw std::runtime_error("invalid AoE fixture directory exists");
        }
        for (const auto path : { "globals", "actions", "actions/abilities" })
        {
            REQUIRE(std::filesystem::create_directory(root / path));
        }
        std::ofstream catalogs(root / "globals/catalogs.lua");
        catalogs << "dofile('src/test/tests/fixtures/lua/production_catalogs.lua')\n";
        catalogs.close();
        REQUIRE(catalogs);
        // The startup behavior check needs a well-formed declaration; this one has a single cohort and no commands.
        std::ofstream behaviors(root / "globals/mob_behaviors.lua");
        behaviors << "bahamut = bahamut or {}\n"
                     "bahamut.mobBehaviors = {ordinarySelection = {checkMs = 1000, minTp = 1000, chance = 0.35},"
                     " behaviors = {pugilist = {cohort = {pool = 101043, class = 2162022, job = 2, skillList = 86, zone = 172, levels = {27, 29}}, commands = {}}},"
                     " companions = {listBase = 7000, presets = {}}}\n";
        behaviors.close();
        REQUIRE(behaviors);
        std::ofstream action(root / "actions/abilities/provoke.lua");
        action << "return {aoeOverride = {trait = 27162, shape = 4, origin = 0}}\n";
        action.close();
        REQUIRE(action);
    }

    ~InvalidAoeScriptsRoot()
    {
        std::error_code error;
        for (const auto path : { "actions/abilities/provoke.lua", "globals/mob_behaviors.lua", "globals/catalogs.lua", "actions/abilities", "actions", "globals" })
        {
            std::filesystem::remove(root / path, error);
        }
        std::filesystem::remove(root, error);
    }

    std::filesystem::path root;
};

std::size_t ScriptedPlacementCount(const bahamut::map::data::Population& population)
{
    std::size_t count = 0U;
    for (const auto& zone : population.zones)
    {
        count += std::count_if(zone.spawns.begin(), zone.spawns.end(), [&](const auto& spawn)
                               {
                                   return !zone.templates.at(spawn.templateName).attributes.isAmbient;
                               });
    }
    return count;
}

// Startup refusals are observed through the log. The capture sink only sees
// output while logging is initialized, so this opens a private log with the
// default gates. Drain shuts the asynchronous logger down to flush it before
// the captured text is read.
class StartupLogCapture
{
public:
    StartupLogCapture()
    : previousSettings_(bahamut::common::ActiveLogSettings())
    , directory_("bahamut_map_engine_db_init_tests", "StartupLogCapture")
    {
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
        bahamut::common::InitializeLog("mapenginetests", (directory_.Path() / "startup.log").string());
        capture_.emplace();
    }

    ~StartupLogCapture()
    {
        bahamut::common::ShutdownLog();
        bahamut::common::SetActiveLogSettings(previousSettings_);
    }

    StartupLogCapture(const StartupLogCapture&)            = delete;
    StartupLogCapture& operator=(const StartupLogCapture&) = delete;

    [[nodiscard]] std::string Drain()
    {
        bahamut::common::ShutdownLog();
        return capture_->Text();
    }

private:
    bahamut::common::LogSettings                  previousSettings_;
    bahamut::tests::harness::ProcessTempDirectory directory_;
    std::optional<bahamut::test::LogCapture>      capture_;
};

void TestEngineComposesDbRuntime(bool includeSkin = true, const std::filesystem::path& scriptsRoot = {}, bool seedStatusEffects = true)
{
    const auto                               items             = MakeItemRows(includeSkin);
    constexpr std::uint32_t                  kProvokeCommandId = 27180U;
    bahamut::db::testing::ScopedFakeDatabase fake;
    SetValidConnectionSettings();
    bahamut::settings::Set("network.ZMQ_PORT", std::string("not-a-port"));

    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(155) });
    fake.db.enqueueSelect(kZoneDefinitionColumns, { MakeZoneDefinitionRow(155, "fst0Town01", 103, "/Area/Zone/ZoneMasterFstF0") });
    fake.db.enqueueSelect(kZonePrivateAreaColumns, {});
    fake.db.enqueueSelect(kZoneEntranceColumns, {});
    fake.db.enqueueSelect(kSeamlessBoundaryColumns, {});
    fake.db.enqueueSelect(kZoneLineColumns, {});
    fake.db.enqueueSelect(kScriptActorColumns, { MakeScriptActorRow(599, 1001707, "Pfarahr", 155) });
    fake.db.enqueueSelect(kRegionWeatherPoolColumns, { Row{ static_cast<std::int64_t>(103), static_cast<std::int64_t>(2) } });
    fake.db.enqueueSelect(kAetheryteSpawnColumns, { Row{ static_cast<std::int64_t>(1280001), 1.0, 2.0, 3.0, 4.0, static_cast<std::int64_t>(155) } });
    fake.db.enqueueSelect(kItemDataColumns, items);
    fake.db.enqueueSelect(kGuildleveColumns, MakePartialGuildleveRows());
    EnqueueLocalGuildleveCatalog(fake.db);
    fake.db.enqueueSelect(kRecipeColumns, {});
    EnqueuePopulationReferences(fake.db);
    EnqueueGatheringActorClasses(fake.db);
    fake.db.enqueueSelect(MakeBattleNpcAppearanceColumns(), { MakeBattleNpcAppearanceRow(1001707) });
    fake.db.enqueueSelect({ "count" }, { Row{ std::int64_t{ 0 } } });
    EnqueueMobSkillLists(fake.db);
    EnqueueMobSpellLists(fake.db);
    EnqueueStatusEffects(fake.db, seedStatusEffects);
    fake.db.enqueueSelect(
        kBattleCommandColumns,
        { Row{ static_cast<std::int64_t>(kProvokeCommandId), static_cast<std::int64_t>(4), static_cast<std::int64_t>(14), static_cast<std::int64_t>(0), static_cast<std::int64_t>(30), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(234889816), static_cast<std::int64_t>(0), static_cast<std::int64_t>(1), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), 0.0, 0.0, 0.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(3), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(100), static_cast<std::int64_t>(0), static_cast<std::int64_t>(15), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(10), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(223034), static_cast<std::int64_t>(30), static_cast<std::int64_t>(768), static_cast<std::int64_t>(0), 0.0, 0.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0) },
          Row{ static_cast<std::int64_t>(kUnregisteredCommandId), static_cast<std::int64_t>(1), static_cast<std::int64_t>(1), static_cast<std::int64_t>(100), static_cast<std::int64_t>(5), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(4096), static_cast<std::int64_t>(0), static_cast<std::int64_t>(1), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), 0.0, 0.0, 0.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(3), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(100), static_cast<std::int64_t>(0), static_cast<std::int64_t>(5), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(768), static_cast<std::int64_t>(0), 0.0, 0.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0) } });
    for (int owner = 0; owner < 3; ++owner)
    {
        fake.db.enqueueSelect(kBattleCommandColumns, {});
    }
    fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time", "status_id", "status_duration", "status_chance" }, {});
    for (int owner = 0; owner < 3; ++owner)
    {
        fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time" }, {});
    }
    fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time", "requirements" },
                          { Row{ std::int64_t(kUnregisteredCommandId), std::int64_t(1), std::int64_t(1), std::int64_t(5), std::int64_t(0) },
                            Row{ std::int64_t(kProvokeCommandId), std::int64_t(4), std::int64_t(14), std::int64_t(30), std::int64_t(0) } });

    fake.db.enqueueSelect({ "id", "class_job", "level", "modifier", "bonus" }, {});
    fake.db.enqueueSelect(MakeActorSpawnColumns(), { MakeActorSpawnRow(599, 1001707, "Pfarahr", 155) });

    PartialGuildleveRoot    placementRoot;
    auto                    config = MakeProductionConfig();
    bahamut::map::MapEngine engine(std::move(config));
    bahamut::map::MapEngineTestAccess::SetGuildlevePlacementsRoot(engine, placementRoot.Path());
    bahamut::map::MapEngineTestAccess::SetScriptsRoot(engine, scriptsRoot);
    StartupLogCapture startupLog;
    const int         result = engine.Initialize();

    if (!scriptsRoot.empty())
    {
        BAHAMUT_REQUIRE(result != 0, "invalid script AoE metadata must refuse startup");
        BAHAMUT_REQUIRE(startupLog.Drain().find("actions/abilities/provoke.lua: aoeOverride shape is out of range") != std::string::npos, "startup failure must name the action script and invalid field");
        return;
    }

    if (!seedStatusEffects)
    {
        BAHAMUT_REQUIRE(result != 0, "an empty status_effects table must refuse startup");
        BAHAMUT_REQUIRE(startupLog.Drain().find("status_effects is empty") != std::string::npos, "startup failure must name the empty table");
        return;
    }

    if (!includeSkin)
    {
        BAHAMUT_REQUIRE(result != 0, "population startup should reject a catalog missing the selected skin");
        BAHAMUT_REQUIRE(engine.Runtime() == nullptr, "unknown loot must not publish a runtime");
        BAHAMUT_REQUIRE(std::none_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                     {
                                         return call.query.find("FROM actor_class") != std::string::npos;
                                     }),
                        "loot resolution failure must precede population reference queries");
        BAHAMUT_REQUIRE(startupLog.Drain().find("central_shroud/mobs.yaml: template toxic_toad_1003 loot.drops[10].item GIGANTOAD_SKIN id 10007005 absent from item catalog") != std::string::npos, "startup failure should retain the exact selected loot locator");
        return;
    }

    BAHAMUT_REQUIRE(result == 0, "production engine test initialization should compose without entering RunIpc");
    BAHAMUT_REQUIRE(engine.Runtime() != nullptr, "production engine test initialization should compose a runtime");

    BAHAMUT_REQUIRE(std::none_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                 {
                                     return call.query.find("FROM shop_items") != std::string::npos || call.query.find("FROM gc_seal_shop_items") != std::string::npos;
                                 }),
                    "production startup must acquire normal and GC stock from Lua");

    BAHAMUT_REQUIRE(std::none_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                 {
                                     return call.query.find("FROM gathering_") != std::string::npos || call.query.find("FROM fishing_") != std::string::npos;
                                 }),
                    "production startup must load activity catalogs from YAML");

    bahamut::map::MapRuntime* runtime = engine.Runtime();

    BAHAMUT_REQUIRE(std::count_if(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                  {
                                      return call.query == bahamut::map::kGetLocalGuildlevesSql;
                                  }) == 1,
                    "production startup should load the exact local projection once");
    const auto partialCatalog = bahamut::map::MapEngineTestAccess::Guildleves(engine);
    BAHAMUT_REQUIRE((partialCatalog.size() == MakePartialGuildleveRows().size() && partialCatalog[0].guildleveId == 60000 && partialCatalog[0].placement && partialCatalog[0].placement->guildleveId == 60000), "explicit partial fixture should publish its matching immutable definition");
    const auto* spells = runtime->MobSpellLists().Find(3U);
    BAHAMUT_REQUIRE((spells != nullptr && *spells == std::vector<std::uint32_t>{ 27355U, 27356U }), "production engine should install the typed mob spell list");
    const std::optional<bahamut::map::BattleCommandSpec> provoke =
        runtime->BattleCommands().Lookup(kProvokeCommandId);

    BAHAMUT_REQUIRE(fake.db.calls.size() == 34, "production engine run should consume all init queries");

    const auto zoneLinesCall = std::find_if(
        fake.db.calls.begin(), fake.db.calls.end(), [](const FakeDatabase::RecordedCall& call)
        {
            return call.query.find("FROM zone_lines") != std::string::npos;
        });
    BAHAMUT_REQUIRE(zoneLinesCall != fake.db.calls.end(), "production engine should load zone-line definitions");

    const FakeDatabase::RecordedCall& spawnCall = fake.db.calls[33];

    BAHAMUT_REQUIRE(runtime->HasRetainerScriptActorLookup(), "production engine run should wire the retainer script actor lookup");
    BAHAMUT_REQUIRE(runtime->RegionWeatherPools().Size() == 1, "production engine run should load one region weather pool");
    BAHAMUT_REQUIRE(runtime->AetheryteSpawns().Size() == 1, "production engine run should load one aetheryte spawn");
    BAHAMUT_REQUIRE(runtime->BattleNpcSpawns().Size() == ScriptedPlacementCount(bahamut::map::data::LoadPopulationFiles()), "production engine run should load all scripted YAML battle definitions");
    BAHAMUT_REQUIRE((runtime->BattleNpcSpawns().FindByBattleNpcId(166000) != nullptr && runtime->BattleNpcSpawns().FindByBattleNpcId(166000)->actorClassId == 2201407), "production engine run should index the loaded battlenpc spawn catalog");
    BAHAMUT_REQUIRE(runtime->LookupBattleNpcAppearance(1001707) != nullptr, "production engine run should index the loaded battlenpc appearance");
    BAHAMUT_REQUIRE(runtime->MobSkillLists().Size() == 0, "production engine run should load the empty mob skill-list catalog");
    BAHAMUT_REQUIRE((provoke.has_value() && provoke->recastSeconds == 30U && provoke->range == 15U && provoke->basePotency == 100U), "production engine run should keep SQL authoritative for Provoke metadata");
    BAHAMUT_REQUIRE((provoke.has_value() && provoke->scriptName == "actions/abilities/provoke"), "production engine run should retain Provoke's supported script mapping");
    BAHAMUT_REQUIRE(runtime->BattleCommands().IsRegistered(kUnregisteredCommandId), "production engine run should register an SQL-only battle command");
    BAHAMUT_REQUIRE(runtime->ForcedInstanceActorSpawnCount() == 1, "production engine should compose one forced-instance spawn actor");
    BAHAMUT_REQUIRE(spawnCall.params.size() == 1, "actor spawn query should bind exactly the zone id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(spawnCall.params[0]) == 155, "actor spawn query should bind zone 155");
}

TEST_CASE("Engine composes the DB runtime", "[map][map-engine-db-init]")
{
    TestEngineComposesDbRuntime();
}

TEST_CASE("Engine fails when status_effects is empty", "[map][map-engine-db-init]")
{
    TestEngineComposesDbRuntime(true, {}, false);
}

TEST_CASE("Engine spawns actors for every owned zone", "[map][map-engine-db-init]")
{
    const auto                               items = MakeItemRows();
    bahamut::db::testing::ScopedFakeDatabase fake;
    SetValidConnectionSettings();
    bahamut::settings::Set("network.ZMQ_PORT", std::string("not-a-port"));

    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(155), MakeServerZoneRow(206) });
    fake.db.enqueueSelect(
        kZoneDefinitionColumns,
        { MakeZoneDefinitionRow(155, "fst0Town01", 103, "/Area/Zone/ZoneMasterFstF0"),
          MakeZoneDefinitionRow(206, "fst0Town01a", 103, "/Area/Zone/ZoneMasterFstF0") });
    fake.db.enqueueSelect(kZonePrivateAreaColumns, {});
    fake.db.enqueueSelect(kZoneEntranceColumns, {});
    fake.db.enqueueSelect(kSeamlessBoundaryColumns, {});
    fake.db.enqueueSelect(kZoneLineColumns, {});
    fake.db.enqueueSelect(kScriptActorColumns, { MakeScriptActorRow(599, 1001707, "Pfarahr", 155) });
    fake.db.enqueueSelect(kRegionWeatherPoolColumns, { Row{ static_cast<std::int64_t>(103), static_cast<std::int64_t>(2) } });
    fake.db.enqueueSelect(kAetheryteSpawnColumns, { Row{ static_cast<std::int64_t>(1280001), 1.0, 2.0, 3.0, 4.0, static_cast<std::int64_t>(155) } });
    fake.db.enqueueSelect(kItemDataColumns, items);
    fake.db.enqueueSelect(kGuildleveColumns, MakePartialGuildleveRows());
    EnqueueLocalGuildleveCatalog(fake.db);
    fake.db.enqueueSelect(kRecipeColumns, {});
    EnqueuePopulationReferences(fake.db);
    EnqueueGatheringActorClasses(fake.db);
    fake.db.enqueueSelect(MakeBattleNpcAppearanceColumns(), { MakeBattleNpcAppearanceRow(1001707) });
    fake.db.enqueueSelect({ "count" }, { Row{ std::int64_t{ 0 } } });
    EnqueueMobSkillLists(fake.db);
    EnqueueMobSpellLists(fake.db);
    EnqueueStatusEffects(fake.db);
    fake.db.enqueueSelect(
        kBattleCommandColumns,
        { Row{ static_cast<std::int64_t>(kUnregisteredCommandId), static_cast<std::int64_t>(1), static_cast<std::int64_t>(1), static_cast<std::int64_t>(100), static_cast<std::int64_t>(5), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(4096), static_cast<std::int64_t>(0), static_cast<std::int64_t>(1), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), 0.0, 0.0, 0.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(3), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(100), static_cast<std::int64_t>(0), static_cast<std::int64_t>(5), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(768), static_cast<std::int64_t>(0), 0.0, 0.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0) } });
    for (int owner = 0; owner < 3; ++owner)
    {
        fake.db.enqueueSelect(kBattleCommandColumns, {});
    }
    fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time", "status_id", "status_duration", "status_chance" }, {});
    for (int owner = 0; owner < 3; ++owner)
    {
        fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time" }, {});
    }
    fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time", "requirements" },
                          { Row{ std::int64_t(kUnregisteredCommandId), std::int64_t(1), std::int64_t(1), std::int64_t(5), std::int64_t(0) } });

    fake.db.enqueueSelect({ "id", "class_job", "level", "modifier", "bonus" }, {});
    fake.db.enqueueSelect(MakeActorSpawnColumns(), { MakeActorSpawnRow(599, 1001707, "Pfarahr", 155) });
    fake.db.enqueueSelect(MakeActorSpawnColumns(), { MakeActorSpawnRow(600, 1001708, "Bertienne", 206) });

    PartialGuildleveRoot    placementRoot;
    auto                    config = MakeProductionConfig();
    bahamut::map::MapEngine engine(std::move(config));
    bahamut::map::MapEngineTestAccess::SetGuildlevePlacementsRoot(engine, placementRoot.Path());
    const int result = engine.Initialize();

    BAHAMUT_REQUIRE(result == 0, "initialization should compose the production runtime");
    BAHAMUT_REQUIRE(engine.Runtime() != nullptr, "initialization should compose a runtime");

    BAHAMUT_REQUIRE(std::none_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                 {
                                     return call.query.find("FROM shop_items") != std::string::npos || call.query.find("FROM gc_seal_shop_items") != std::string::npos;
                                 }),
                    "production startup must acquire normal and GC stock from Lua");

    BAHAMUT_REQUIRE(std::none_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                 {
                                     return call.query.find("FROM gathering_") != std::string::npos || call.query.find("FROM fishing_") != std::string::npos;
                                 }),
                    "production startup must load activity catalogs from YAML");

    bahamut::map::MapRuntime* runtime = engine.Runtime();

    BAHAMUT_REQUIRE(std::count_if(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                  {
                                      return call.query == bahamut::map::kGetLocalGuildlevesSql;
                                  }) == 1,
                    "production startup should load the exact local projection once");
    const auto partialCatalog = bahamut::map::MapEngineTestAccess::Guildleves(engine);
    BAHAMUT_REQUIRE((partialCatalog.size() == MakePartialGuildleveRows().size() && partialCatalog[0].guildleveId == 60000 && partialCatalog[0].placement && partialCatalog[0].placement->guildleveId == 60000), "explicit partial fixture should publish its matching immutable definition");

    BAHAMUT_REQUIRE(fake.db.calls.size() == 35, "production engine should issue one spawn query per owned zone");

    const FakeDatabase::RecordedCall& firstSpawnCall  = fake.db.calls[33];
    const FakeDatabase::RecordedCall& secondSpawnCall = fake.db.calls[34];

    BAHAMUT_REQUIRE(runtime->ForcedInstanceActorSpawnCount() == 2, "production engine should compose one spawn actor per owned zone");
    BAHAMUT_REQUIRE(firstSpawnCall.params.size() == 1, "first actor spawn query should bind exactly the zone id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(firstSpawnCall.params[0]) == 155, "first actor spawn query should bind zone 155");
    BAHAMUT_REQUIRE(secondSpawnCall.params.size() == 1, "second actor spawn query should bind exactly the zone id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(secondSpawnCall.params[0]) == 206, "second actor spawn query should bind zone 206");
}

TEST_CASE("Selected mob rows load with level bounds", "[map][map-engine-db-init]")
{
    const bahamut::map::data::Population population = bahamut::map::data::LoadMobPopulation(bahamut::test::ProductionMapStaticData()->items);
    const auto                           loaded     = bahamut::map::QueryAmbientMobs{ population }.GetAmbientMobRows();
    BAHAMUT_REQUIRE((loaded.Succeeded() && loaded.rows.size() == 7171U), "the selected ambient mob set should load without row loss");
    const auto spawns = bahamut::map::BuildAmbientMobSpawns(
        loaded.rows, {}, bahamut::test::ProductionZoneRegistry());
    BAHAMUT_REQUIRE(spawns.size() == loaded.rows.size(), "every selected ambient row should project to a runtime spawn");
    const auto hasBounds = [&loaded, &spawns](std::uint32_t battleNpcId,
                                              std::uint16_t minimum,
                                              std::uint16_t maximum)
    {
        return std::any_of(loaded.rows.begin(), loaded.rows.end(), [=](const auto& row)
                           {
                               return row.bnpcId == battleNpcId && row.level == minimum &&
                                      row.maxLevel == maximum;
                           }) &&
               std::any_of(spawns.begin(), spawns.end(), [=](const auto& spawn)
                           {
                               return spawn.bnpcId == battleNpcId &&
                                      spawn.spawn.level == minimum && spawn.maxLevel == maximum;
                           });
    };

    BAHAMUT_REQUIRE(hasBounds(128232, 4, 5), "zone 128 source level range should survive");
    BAHAMUT_REQUIRE(hasBounds(152128, 14, 17), "zone 152 source level range should survive");
    BAHAMUT_REQUIRE(hasBounds(170128, 2, 3), "zone 170 source level range should survive");
    BAHAMUT_REQUIRE(hasBounds(190175, 49, 51), "zone 190 source level range should survive");
}

TEST_CASE("Scene battle rows load outside world placement", "[map][map-engine-db-init]")
{
    const bahamut::map::data::Population population = bahamut::map::data::LoadMobPopulation(bahamut::test::ProductionMapStaticData()->items);
    bahamut::map::QueryMobSpawnPoints    repository{ population };
    auto                                 result = repository.GetMobSpawnPoints(MakeContentAreaRows());
    BAHAMUT_REQUIRE((result.Succeeded() && result.spawnPoints.size() == ScriptedPlacementCount(population)), "the separate quest scene catalog should load all scripted battle rows");
    bahamut::map::MobSpawnPoints catalog(std::move(result.spawnPoints));
    const auto*                  chinchilla     = catalog.Find(170U, "SimpleContentMan0u102", 170001U);
    const auto*                  minemite       = catalog.Find(170U, "SimpleContentMan2u001", 170011U);
    const auto*                  wolf           = catalog.Find(166U, "SimpleContent30010", 166000U);
    const auto*                  companion      = catalog.Find(151U, "SimpleContentMan20601", 151008U);
    const auto*                  ixali          = catalog.Find(171U, "SimpleContentMan30001", 171000U);
    const auto*                  bowlAlly       = catalog.Find(240U, "SimpleContentMan30803", 240000U);
    const auto*                  nineIviesAlly  = catalog.Find(151U, "SimpleContentMan40201", 151009U);
    const auto*                  fieldCenturion = catalog.Find(190U, "SimpleContentMan40602", 190530U);
    const auto*                  echoRing       = catalog.Find(190U, "SimpleContentMan40603", 190535U);
    const auto*                  familiar       = catalog.Find(154U, "SimpleContentCom0g101", 154000U);
    const auto*                  peiste         = catalog.Find(130U, "SimpleContentCom0l101", 130000U);
    const auto*                  anole          = catalog.Find(172U, "SimpleContentCom0u101", 172000U);
    BAHAMUT_REQUIRE((chinchilla != nullptr && minemite != nullptr && wolf != nullptr && companion != nullptr && ixali != nullptr && bowlAlly != nullptr && nineIviesAlly != nullptr && fieldCenturion != nullptr && echoRing != nullptr && familiar != nullptr && peiste != nullptr && anole != nullptr), "scripted quest spawn IDs should resolve through their own scene keys");
    BAHAMUT_REQUIRE((catalog.Find(170U, "SimpleContentMan2u001", 170001U) == nullptr && catalog.Find(170U, "SimpleContentMan0u102", 170011U) == nullptr && catalog.Find(151U, "SimpleContentMan20601", 151009U) == nullptr && catalog.Find(151U, "SimpleContentMan40201", 151008U) == nullptr && catalog.Find(190U, "SimpleContentMan40603", 190530U) == nullptr && catalog.Find(190U, "SimpleContentMan40602", 190535U) == nullptr), "two quest areas in one zone must not exchange battle definitions");
    BAHAMUT_REQUIRE((chinchilla->poolOverrides.hp == std::nullopt && chinchilla->combatDelayMs > 0U), "scene combat inputs should load without a pool resource override");
    BAHAMUT_REQUIRE((familiar->classPath == "/Chara/Npc/Monster/Scalelizard/ScalelizardFireQuestCom0g1" && familiar->displayNameId == 3202206U && familiar->propertyFlags == 23U && familiar->eventConditions.has_value() && familiar->eventConditions->noticeEventConditions.size() == 1U), "the familiar should carry actor class 2202206's path, name, flags and notice condition");
    BAHAMUT_REQUIRE((peiste->classPath == "/Chara/Npc/Monster/Basilisk/BasiliskLesserQuestCom0l1" && peiste->displayNameId == 3200708U), "the peiste should carry actor class 2200708's path and name");
    BAHAMUT_REQUIRE((anole->classPath == "/Chara/Npc/Monster/Raptor/RaptorForestQuestCom0u1" && anole->displayNameId == 3200205U), "the anole should carry actor class 2200205's path and name");
}

TEST_CASE("Engine fails when the database has no zones", "[map][map-engine-db-init]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    SetValidConnectionSettings();

    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, {});

    bahamut::map::MapEngine engine(MakeProductionConfig());
    const int               result = engine.Initialize();

    BAHAMUT_REQUIRE(result != 0, "production should reject an empty zone ownership catalog");
    BAHAMUT_REQUIRE(engine.Runtime() == nullptr, "an empty zone catalog should not compose a runtime");
}

TEST_CASE("Engine fails when init fails", "[map][map-engine-db-init]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    SetValidConnectionSettings();
    bahamut::settings::Set("network.ZMQ_PORT", std::string("not-a-port"));

    EnqueueCharsetProbe(fake.db);
    fake.db.enqueueFailure(0);

    bahamut::map::MapEngine engine(MakeProductionConfig());
    const int               result = engine.Initialize();

    BAHAMUT_REQUIRE(result != 0, "production engine run should fail when init fails");
    BAHAMUT_REQUIRE(engine.Runtime() == nullptr, "production engine run should not compose a runtime when init fails");
}

TEST_CASE("Run refuses unsupported writer before startup input", "[map][database][map-engine-db-init]")
{
    ScopedFakeDatabase fake;
    SetValidConnectionSettings();
    bahamut::map::MapEngine engine(MakeProductionConfig());
    CHECK(engine.Run() != 0);
    CHECK_FALSE(engine.Runtime());
    CHECK(fake.db.calls.empty());
}

} // namespace

namespace
{

class GuildleveProductionSettingsScope
{
public:
    GuildleveProductionSettingsScope()
    : previous_(bahamut::settings::settingsMap)
    , mapPrevious_(bahamut::map::ActiveMapSettings())
    {
    }

    ~GuildleveProductionSettingsScope()
    {
        bahamut::map::SetActiveMapSettings(mapPrevious_);
        bahamut::settings::settingsMap = std::move(previous_);
        bahamut::settings::detail::generation.fetch_add(1, std::memory_order_release);
    }

private:
    bahamut::settings::SettingsMap previous_;
    bahamut::map::MapSettings      mapPrevious_;
};

auto CatalogFields(const bahamut::map::MapLuaGuildleveEntry& entry)
{
    return std::tuple{ entry.guildleveId, entry.classType, entry.location, entry.level, entry.aetheryte, entry.plateId, entry.borderId, entry.objective, entry.partyRecommended, entry.targetLocation, entry.authority, entry.timeLimit, entry.skill, entry.favorCount, entry.aim1, entry.aim2, entry.aim3, entry.aim4, entry.item1, entry.item2, entry.item3, entry.item4, entry.mob1, entry.mob2, entry.mob3, entry.mob4, entry.factionCreditRequired };
}

bahamut::map::MapConfig ActualProductionConfig()
{
    const auto descriptor = bahamut::GetServiceDescriptor(bahamut::ServiceKind::Map);
    REQUIRE(descriptor);
    bahamut::map::MapConfig config;
    config.descriptor       = *descriptor;
    config.staticActorsPath = bahamut::map::ResolveDefaultStaticActorsManifestPath();
    return config;
}

class WriterInitProbeModule final : public bahamut::map::CppModule
{
public:
    static inline bool                              enabled           = false;
    static inline bool                              duplicateDenied   = false;
    static inline int                               initCalls         = 0;
    static inline bool                              admissionEnabled  = false;
    static inline bool                              currentWriterHeld = false;
    static inline bahamut::ipc::AdmissionId         serviceIncarnation{};
    static inline std::uint32_t                     characterId = 0x100;
    static inline bahamut::ipc::MapAdmissionConfirm serviceConfirm{};

    void OnInit(bahamut::map::MapRuntime& runtime) override
    {
        if (enabled)
        {
            ++initCalls;
            bahamut::db::LibMariaDbDatabase duplicate;
            duplicateDenied      = !duplicate.AcquireMapWriter("127.0.0.1:1989").Succeeded();
            admissionEnabled     = runtime.AdmissionBarrierEnabled();
            const auto challenge = runtime.QueryAdmission({ characterId, { 910001, 1 } });
            if (challenge)
            {
                serviceIncarnation = challenge->incarnation;
                serviceConfirm     = { characterId, challenge->barrier, challenge->incarnation, challenge->challenge };
                const auto held    = runtime.ConfirmAdmission(serviceConfirm);
                currentWriterHeld  = held && held->accepted && !held->ready;
            }
        }
    }
};

struct WriterProbeScope
{
    explicit WriterProbeScope(std::uint32_t characterId = 0x100)
    {
        WriterInitProbeModule::characterId        = characterId;
        WriterInitProbeModule::enabled            = true;
        WriterInitProbeModule::duplicateDenied    = false;
        WriterInitProbeModule::initCalls          = 0;
        WriterInitProbeModule::admissionEnabled   = false;
        WriterInitProbeModule::currentWriterHeld  = false;
        WriterInitProbeModule::serviceIncarnation = {};
        WriterInitProbeModule::serviceConfirm     = {};
    }

    ~WriterProbeScope()
    {
        WriterInitProbeModule::enabled = false;
    }
};

struct WriterBindOverride
{
    std::optional<std::string> previous = bahamut::common::GetEnv("BAHAMUT_BIND_HOST");

    WriterBindOverride()
    {
#ifdef _WIN32
        _putenv_s("BAHAMUT_BIND_HOST", "192.0.2.1");
#else
        setenv("BAHAMUT_BIND_HOST", "192.0.2.1", 1);
#endif
    }

    ~WriterBindOverride()
    {
#ifdef _WIN32
        _putenv_s("BAHAMUT_BIND_HOST", previous ? previous->c_str() : "");
#else
        if (previous)
        {
            setenv("BAHAMUT_BIND_HOST", previous->c_str(), 1);
        }
        else
        {
            unsetenv("BAHAMUT_BIND_HOST");
        }
#endif
    }
};

} // namespace

BAHAMUT_REGISTER_CPP_MODULE(WriterInitProbeModule)

TEST_CASE("Run duplicate refuses before init or module input", "[map][database][map-engine-db-init]")
{
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::db::LibMariaDbDatabase incumbent;
    REQUIRE(incumbent.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    WriterProbeScope        probe;
    bahamut::map::MapEngine duplicate(ActualProductionConfig());
    CHECK(duplicate.Run() != 0);
    CHECK_FALSE(duplicate.Runtime());
    CHECK(WriterInitProbeModule::initCalls == 0);
    // The failed scope belongs to the global backend; release it so other
    // independently composed test engines can use the installed backend.
    bahamut::db::GetDatabase().ReleaseMapWriter();
}

TEST_CASE("Run holds writer before dealer modules and through destruction", "[map][database][map-engine-db-init]")
{
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    auto character                        = bahamut::test::MakeTestCharacter({});
    character.id                          = 0;
    auto               persistedCharacter = bahamut::test::TestChar::Create(std::move(character));
    WriterBindOverride bindOverride;
    WriterProbeScope   probe(persistedCharacter.CharacterId());
    std::uint16_t      port = 0;
    {
        bahamut::net::TcpListener candidate({});
        const auto                started = candidate.Start();
        REQUIRE(started.Succeeded());
        port = started.localEndpoint.port;
    }
    bahamut::settings::Set("network.ZMQ_IP", std::string("127.0.0.1"));
    bahamut::settings::Set("network.ZMQ_PORT", std::to_string(port));
    bahamut::ipc::ZmqService router("map-writer-test-router");
    const bahamut::ipc::Ipp  logicalMap(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    auto                     messages = router.RegisterRouter("tcp://127.0.0.1:" + std::to_string(port), { logicalMap });
    REQUIRE(router.WaitForOpenEndpoints(std::chrono::seconds(3)));
    bool                                                 received = false;
    bahamut::ipc::IpcEnvelope                            message;
    bahamut::ipc::Ipp                                    sender;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    auto                                                 config            = ActualProductionConfig();
    const auto                                           shutdownRequested = [&]()
    {
        if (!deadline)
        {
            deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        }
        if (messages.TryReceive(sender, message))
        {
            received = true;
            return true;
        }
        return std::chrono::steady_clock::now() >= *deadline;
    };
    auto engine = std::make_unique<bahamut::map::MapEngine>(std::move(config), bahamut::test::ProductionMapStaticData());
    bahamut::map::MapEngineTestAccess::SetShutdownRequested(*engine, shutdownRequested);

    // A prior simulation and its permissive validator must never become service input.
    REQUIRE(engine->Initialize() == 0);
    REQUIRE(engine->Runtime());
    CHECK_FALSE(engine->Runtime()->AdmissionBarrierEnabled());
    engine->Runtime()->ConfigureAdmissionBarrier([]
                                                 {
                                                     return true;
                                                 });
    const auto simulationChallenge = engine->Runtime()->QueryAdmission({ persistedCharacter.CharacterId(), { 910000, 1 } });
    REQUIRE(simulationChallenge);
    const auto simulationIncarnation       = simulationChallenge->incarnation;
    bool       simulationTeardownHadWriter = false;
    {
        sol::state_view state(bahamut::map::MapEngineTestAccess::LuaHost(*engine)->RawState());
        state.set_function("simulationTeardownCheck", [&]()
                           {
                               auto                            result = bahamut::db::PreparedStmt("SELECT 1 AS alive");
                               bahamut::db::LibMariaDbDatabase contender;
                               simulationTeardownHadWriter = result != nullptr && !contender.AcquireMapWriter("127.0.0.1:1989").Succeeded();
                           });
        REQUIRE(state.safe_script("simulationTeardown = newproxy(true); getmetatable(simulationTeardown).__gc = simulationTeardownCheck", sol::script_pass_on_error).valid());
    }
    REQUIRE(engine->Run() == 0);
    CHECK(simulationTeardownHadWriter);
    CHECK(WriterInitProbeModule::admissionEnabled);
    CHECK(WriterInitProbeModule::currentWriterHeld);
    CHECK(WriterInitProbeModule::serviceIncarnation != simulationIncarnation);
    const auto serviceReady = engine->Runtime()->ConfirmAdmission(WriterInitProbeModule::serviceConfirm);
    REQUIRE(serviceReady);
    CHECK(serviceReady->ready);
    CHECK(received);
    CHECK(sender.ToString() == "127.0.0.1:1989");
    CHECK(message.scope.kind == bahamut::ipc::MessageScope::Bootstrap);
    CHECK(std::holds_alternative<bahamut::ipc::PeerHello>(message.message));
    CHECK(WriterInitProbeModule::initCalls == 1);
    CHECK(WriterInitProbeModule::duplicateDenied);
    bahamut::db::LibMariaDbDatabase duplicate;
    CHECK_FALSE(duplicate.AcquireMapWriter("127.0.0.1:1989").Succeeded());
    duplicate.ReleaseMapWriter();
    bool teardownHadWriter = false;
    {
        sol::state_view state(bahamut::map::MapEngineTestAccess::LuaHost(*engine)->RawState());
        state.set_function("writerTeardownCheck", [&]()
                           {
                               auto                            result = bahamut::db::PreparedStmt("SELECT 1 AS alive");
                               bahamut::db::LibMariaDbDatabase contender;
                               teardownHadWriter = result != nullptr && !contender.AcquireMapWriter("127.0.0.1:1989").Succeeded();
                           });
        REQUIRE(state.safe_script("writerTeardown = newproxy(true); getmetatable(writerTeardown).__gc = writerTeardownCheck", sol::script_pass_on_error).valid());
    }
    engine.reset();
    CHECK(teardownHadWriter);
    REQUIRE(duplicate.AcquireMapWriter("127.0.0.1:1989").Succeeded());
}

TEST_CASE("Run exits nonzero when periodic validation fences the writer", "[map][database][map-engine-db-init]")
{
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    std::uint16_t port = 0;
    {
        bahamut::net::TcpListener candidate({});
        const auto                started = candidate.Start();
        REQUIRE(started.Succeeded());
        port = started.localEndpoint.port;
    }
    bahamut::settings::Set("network.ZMQ_IP", std::string("127.0.0.1"));
    bahamut::settings::Set("network.ZMQ_PORT", std::to_string(port));
    bahamut::db::LibMariaDbDatabase                      admin;
    bool                                                 rowRemoved = false;
    bool                                                 timedOut   = false;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    auto                                                 config = ActualProductionConfig();
    // Removing the saved token supersedes the running writer. The engine must
    // leave on its own; the deadline only keeps a regression from hanging.
    const auto shutdownRequested = [&]()
    {
        if (!deadline)
        {
            deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        }
        if (!rowRemoved)
        {
            rowRemoved = admin.Execute("DELETE FROM map_writer_ownership WHERE endpoint = '127.0.0.1:1989'", {}) != nullptr;
            return false;
        }
        timedOut = std::chrono::steady_clock::now() >= *deadline;
        return timedOut;
    };
    bahamut::map::MapEngine engine(std::move(config), bahamut::test::ProductionMapStaticData());
    bahamut::map::MapEngineTestAccess::SetWriterRenewalInterval(engine, std::chrono::milliseconds(50));
    bahamut::map::MapEngineTestAccess::SetShutdownRequested(engine, shutdownRequested);
    CHECK(engine.Run() == 1);
    CHECK(rowRemoved);
    CHECK_FALSE(timedOut);
    CHECK_FALSE(bahamut::db::GetDatabase().MapWriterOwned());
}

TEST_CASE("Run reports a writer fenced between renewal ticks", "[map][database][map-engine-db-init]")
{
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    std::uint16_t port = 0;
    {
        bahamut::net::TcpListener candidate({});
        const auto                started = candidate.Start();
        REQUIRE(started.Succeeded());
        port = started.localEndpoint.port;
    }
    bahamut::settings::Set("network.ZMQ_IP", std::string("127.0.0.1"));
    bahamut::settings::Set("network.ZMQ_PORT", std::to_string(port));
    bahamut::db::LibMariaDbDatabase admin;
    bool                            fencedByBackend = false;
    auto                            config          = ActualProductionConfig();
    // The engine's own tick must not run first; the backend fences itself and
    // shutdown follows before any tick.
    const auto shutdownRequested = [&]()
    {
        if (admin.Execute("DELETE FROM map_writer_ownership WHERE endpoint = '127.0.0.1:1989'", {}) != nullptr)
        {
            fencedByBackend = bahamut::db::GetDatabase().RenewMapWriter() == bahamut::db::MapWriterRenewal::Fenced;
        }
        return true;
    };
    bahamut::map::MapEngine engine(std::move(config), bahamut::test::ProductionMapStaticData());
    bahamut::map::MapEngineTestAccess::SetWriterRenewalInterval(engine, std::chrono::hours(1));
    bahamut::map::MapEngineTestAccess::SetShutdownRequested(engine, shutdownRequested);
    // With nothing dirty, an attempted flush would succeed and exit 0.
    CHECK(engine.Run() == 1);
    CHECK(fencedByBackend);
}

TEST_CASE("Guildleve production startup publishes the full immutable definition set", "[map][guildleve][database][map-engine-db-init]")
{
    using namespace bahamut::map;
    using namespace bahamut::map::data::guildleves;
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    const auto sql = QueryGuildleves{}.GetGuildleves();
    REQUIRE(sql.Succeeded());
    const auto records = data::LoadGuildlevePlacementFiles();
    REQUIRE(records.size() == 482);
    std::shared_ptr<const Placement> retained;
    std::weak_ptr<const Placement>   lifetime;
    {
        MapEngine engine(ActualProductionConfig());
        REQUIRE(engine.Initialize() == 0);
        REQUIRE(engine.Runtime());
        REQUIRE(bahamut::map::MapEngineTestAccess::LuaHost(engine));
        const auto published = bahamut::map::MapEngineTestAccess::Guildleves(engine);
        REQUIRE(published.size() == sql.entries.size());
        std::size_t count = 0;
        for (std::size_t index = 0; index < published.size(); ++index)
        {
            INFO(published[index].guildleveId);
            auto expected = sql.entries[index];
            // 12487 stores no page-book count, so its add rules supply the fourth one.
            if (expected.guildleveId == 12487)
            {
                expected.aim4 = 2;
            }
            CHECK(CatalogFields(published[index]) == CatalogFields(expected));
            const auto record = std::find_if(records.begin(), records.end(), [&](const auto& row)
                                             {
                                                 return row.placement.guildleveId == published[index].guildleveId;
                                             });
            if (record == records.end())
            {
                CHECK_FALSE(published[index].placement);
                continue;
            }
            REQUIRE(published[index].placement);
            CHECK(*published[index].placement == record->placement);
            ++count;
            if (!retained)
            {
                retained = published[index].placement;
                lifetime = retained;
            }
            CHECK_FALSE(retained.owner_before(published[index].placement));
            CHECK_FALSE(published[index].placement.owner_before(retained));
        }
        CHECK(count == 482);
    }
    REQUIRE(retained);
    CHECK_FALSE(lifetime.expired());
    const auto id     = retained->guildleveId;
    const auto record = std::find_if(records.begin(), records.end(), [id](const auto& row)
                                     {
                                         return row.placement.guildleveId == id;
                                     });
    REQUIRE(record != records.end());
    CHECK(*retained == record->placement);
    retained.reset();
    CHECK(lifetime.expired());
}

TEST_CASE("Guildleve startup refuses missing or invalid definitions before publishing a host", "[map][guildleve][database][map-engine-db-init]")
{
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    PartialGuildleveRoot  isolated;
    auto                  config = ActualProductionConfig();
    std::filesystem::path placementsRoot;
    SECTION("missing explicit root")
    {
        placementsRoot = isolated.Path() / "missing";
    }
    SECTION("empty explicit root")
    {
        REQUIRE(std::filesystem::remove(isolated.Path() / "60000.yaml"));
        placementsRoot = isolated.Path();
    }
    SECTION("invalid applied file")
    {
        std::ofstream output(isolated.Path() / "60000.yaml", std::ios::binary | std::ios::trunc);
        output << "guildleve_id: 60000\nsource: unknown\n";
        output.close();
        REQUIRE(output);
        placementsRoot = isolated.Path();
    }
    bahamut::map::MapEngine engine(std::move(config), bahamut::test::ProductionMapStaticData());
    bahamut::map::MapEngineTestAccess::SetGuildlevePlacementsRoot(engine, placementsRoot);
    CHECK(engine.Initialize() != 0);
    CHECK_FALSE(engine.Runtime());
    CHECK_FALSE(bahamut::map::MapEngineTestAccess::LuaHost(engine));
    CHECK(bahamut::map::MapEngineTestAccess::Guildleves(engine).empty());
}

TEST_CASE("production startup refuses unknown typed loot before runtime init", "[map][data][loot][map-engine-db-init]")
{
    TestEngineComposesDbRuntime(false);
}

TEST_CASE("production startup refuses an invalid action script AoE override", "[map][lua][commands][map-engine-db-init]")
{
    InvalidAoeScriptsRoot scripts;
    TestEngineComposesDbRuntime(true, scripts.root);
}

TEST_CASE("default production startup carries full Gigantoad loot into all native ambient placements", "[map][database][loot][map-engine-db-init]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app;
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Zones().GetZone(135U) != nullptr);
    const auto  authored   = data::mobs::Dataset::Decode(data::ReadFile("data/zones/upper_la_noscea/mobs.yaml"));
    const auto& definition = authored.templates.at("gigantoad_39008");
    CHECK(definition.id == 135008U);
    CHECK(definition.pool == "gigantoad_39008");
    CHECK(definition.script == "bnpc_39008");
    REQUIRE(definition.authoredDrops.size() == 10U);
    CHECK(definition.authoredDrops.back().item == "GIGANTOAD_SKIN");
    CHECK(definition.authoredDrops.back().quantity == 1U);
    CHECK(definition.authoredDrops.back().chancePercent == 5.0);
    const std::array<data::mobs::LootDrop, 10>        expected = { { { 1000004U, 1U, 3.5 }, { 1000005U, 1U, 1.75 }, { 1000008U, 1U, 7.0 }, { 1000010U, 1U, 1.0 }, { 1000011U, 1U, 0.5 }, { 1000014U, 1U, 2.0 }, { 1000016U, 1U, 0.5 }, { 1000017U, 1U, 0.25 }, { 1000020U, 1U, 1.0 }, { 10007005U, 1U, 5.0 } } };
    std::shared_ptr<const data::mobs::LootDefinition> shared;
    std::size_t                                       selected{};
    for (const auto& placement : authored.spawns)
    {
        if (placement.templateName != "gigantoad_39008")
        {
            continue;
        }
        ++selected;
        INFO(placement.id);
        std::size_t matching{};
        for (const auto actorId : runtime.Mobs().MobIds())
        {
            const auto* mob = runtime.Mobs().Get(actorId);
            if (mob == nullptr || mob->zoneId != 135U || mob->classId != 2103103U ||
                std::abs(mob->homePosition.x - placement.position.x) > 0.0001 ||
                std::abs(mob->homePosition.y - placement.position.y) > 0.0001 ||
                std::abs(mob->homePosition.z - placement.position.z) > 0.0001 ||
                std::abs(mob->homePosition.rotation - placement.position.rotation) > 0.0001)
            {
                continue;
            }
            ++matching;
            REQUIRE(mob->loot);
            REQUIRE(mob->loot->drops.size() == expected.size());
            for (std::size_t index = 0; index < expected.size(); ++index)
            {
                CHECK(mob->loot->drops[index].itemId == expected[index].itemId);
                CHECK(mob->loot->drops[index].quantity == expected[index].quantity);
                CHECK(mob->loot->drops[index].chancePercent == expected[index].chancePercent);
            }
            if (!shared)
            {
                shared = mob->loot;
            }
            CHECK(mob->loot == shared);
        }
        CHECK(matching == 1U);
    }
    CHECK(selected == 10U);
    REQUIRE(shared);
    const auto rows = QueryAmbientMobs{ bahamut::test::ProductionMapStaticData()->population }.GetAmbientMobRows();
    REQUIRE(rows.Succeeded());
    const auto expectedSpawns = BuildAmbientMobSpawns(rows.rows, {}, runtime.Zones());
    for (const auto actorId : runtime.Mobs().MobIds())
    {
        const auto* mob = runtime.Mobs().Get(actorId);
        REQUIRE(mob != nullptr);
        const auto expectedSpawn = std::find_if(expectedSpawns.begin(), expectedSpawns.end(), [actorId](const auto& spawn)
                                                {
                                                    return spawn.spawn.actorId == actorId;
                                                });
        REQUIRE(expectedSpawn != expectedSpawns.end());
        CHECK(static_cast<bool>(mob->loot) == static_cast<bool>(expectedSpawn->loot));
        if (mob->zoneId == 135U && mob->classId == 2103103U)
        {
            CHECK(mob->loot == shared);
        }
    }
}

TEST_CASE("Shared native definitions keep hosts and mob state fresh", "[map][database][map-engine-db-init]")
{
    using namespace bahamut::map;
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    const auto data = bahamut::test::ProductionMapStaticData();
    REQUIRE(data);
    const auto placement = std::find_if(data->guildleves.begin(), data->guildleves.end(), [](const auto& entry)
                                        {
                                            return entry.placement != nullptr;
                                        });
    REQUIRE(placement != data->guildleves.end());

    auto mapSettings      = ActiveMapSettings();
    mapSettings.mobHpMult = 1.0;
    mapSettings.nmHpMult  = 1.0;
    SetActiveMapSettings(mapSettings);
    auto first = std::make_unique<MapEngine>(ActualProductionConfig(), data);
    REQUIRE(first->Initialize() == 0);
    REQUIRE(first->Runtime());
    REQUIRE(bahamut::map::MapEngineTestAccess::LuaHost(*first));
    const auto firstDefinitions = bahamut::map::MapEngineTestAccess::Guildleves(*first);
    const auto firstPlacement   = std::find_if(firstDefinitions.begin(), firstDefinitions.end(), [&](const auto& entry)
                                               {
                                                 return entry.guildleveId == placement->guildleveId;
                                               });
    REQUIRE(firstPlacement != firstDefinitions.end());
    CHECK(firstPlacement->placement == placement->placement);
    {
        sol::state_view firstState(bahamut::map::MapEngineTestAccess::LuaHost(*first)->RawState());
        firstState["nativeReuseIsolation"] = 73;
    }

    // Authored spawn 135278 has no shared slot or time/weather restrictions.
    std::uint32_t actorId = 0;
    for (const auto id : first->Runtime()->Mobs().MobIds())
    {
        const auto* mob = first->Runtime()->Mobs().Get(id);
        if (mob && mob->battleNpcId == 135278U)
        {
            actorId = id;
            break;
        }
    }
    REQUIRE(actorId != 0);
    REQUIRE(first->Runtime()->Mobs().Get(actorId));
    auto&      firstMob      = first->Runtime()->Mobs().GetOrCreate(actorId);
    const auto originalMaxHp = firstMob.hpMax;
    REQUIRE(originalMaxHp > 1U);
    firstMob.hp = 1U;

    mapSettings.mobHpMult = 2.0;
    mapSettings.nmHpMult  = 2.0;
    SetActiveMapSettings(mapSettings);
    MapEngine second(ActualProductionConfig(), data);
    REQUIRE(second.Initialize() == 0);
    REQUIRE(second.Runtime());
    REQUIRE(bahamut::map::MapEngineTestAccess::LuaHost(second));
    CHECK(bahamut::map::MapEngineTestAccess::LuaHost(second)->RawState() != bahamut::map::MapEngineTestAccess::LuaHost(*first)->RawState());
    sol::state_view   secondState(bahamut::map::MapEngineTestAccess::LuaHost(second)->RawState());
    const sol::object secondGlobal = secondState["nativeReuseIsolation"];
    CHECK(secondGlobal.get_type() == sol::type::nil);
    {
        sol::state_view firstState(bahamut::map::MapEngineTestAccess::LuaHost(*first)->RawState());
        CHECK(firstState["nativeReuseIsolation"].get<int>() == 73);
    }
    const auto* secondMob = second.Runtime()->Mobs().Get(actorId);
    REQUIRE(secondMob);
    CHECK(secondMob->hpMax > originalMaxHp);
    CHECK(secondMob->hp == secondMob->hpMax);
    CHECK(firstMob.hp == 1U);
    CHECK(firstMob.hpMax == originalMaxHp);
    const auto secondDefinitions = bahamut::map::MapEngineTestAccess::Guildleves(second);
    const auto secondPlacement   = std::find_if(secondDefinitions.begin(), secondDefinitions.end(), [&](const auto& entry)
                                                {
                                                  return entry.guildleveId == placement->guildleveId;
                                                });
    REQUIRE(secondPlacement != secondDefinitions.end());
    CHECK(secondPlacement->placement == placement->placement);

    first.reset();
    const auto executed = secondState.safe_script("nativeReuseIsolation = 74", sol::script_pass_on_error);
    REQUIRE(executed.valid());
    CHECK(secondState["nativeReuseIsolation"].get<int>() == 74);
    CHECK(secondPlacement->placement->guildleveId == placement->guildleveId);
    CHECK(second.Runtime()->BattleNpcSpawns().Size() == data->mobSpawnPoints.Size());
    second.Runtime()->Mobs().Remove(actorId);
    CHECK_FALSE(second.Runtime()->Mobs().Get(actorId));
}

namespace
{

// Observe-only: records full-runtime callbacks for exactly one runtime.
class RuntimeClockProbeModule final : public bahamut::map::CppModule
{
public:
    static inline const bahamut::map::MapRuntime* target = nullptr;
    static inline std::vector<std::uint64_t>      ticks;

    void OnMapTick(bahamut::map::MapRuntime& runtime, std::uint64_t nowMillis) override
    {
        if (&runtime == target)
        {
            ticks.push_back(nowMillis);
        }
    }
};

struct RuntimeClockProbeScope
{
    explicit RuntimeClockProbeScope(const bahamut::map::MapRuntime* runtime)
    {
        RuntimeClockProbeModule::ticks.clear();
        RuntimeClockProbeModule::target = runtime;
    }

    ~RuntimeClockProbeScope()
    {
        RuntimeClockProbeModule::target = nullptr;
        RuntimeClockProbeModule::ticks.clear();
    }

    RuntimeClockProbeScope(const RuntimeClockProbeScope&)            = delete;
    RuntimeClockProbeScope& operator=(const RuntimeClockProbeScope&) = delete;
};

} // namespace

BAHAMUT_REGISTER_CPP_MODULE(RuntimeClockProbeModule)

TEST_CASE("Map runtime clock boundaries preserve waits and position cadence", "[map][runtime][clock][database][map-engine-db-init]")
{
    using namespace bahamut::map;
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());

    bahamut::test::PlayerSpec spec;
    spec.sessionId   = 0x100;
    spec.zoneId      = 166;
    spec.initialTown = 0;
    spec.mainSkill   = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    spec.quests      = { { 110005, 5, 0 } };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(bahamut::test::MakeTestCharacter(spec));

    MapEngine engine(ActualProductionConfig(), bahamut::test::ProductionMapStaticData());
    REQUIRE(engine.Initialize() == 0);
    MapRuntime* const runtime = engine.Runtime();
    REQUIRE(runtime != nullptr);
    REQUIRE(bahamut::map::MapEngineTestAccess::LuaHost(engine) != nullptr);
    RuntimeClockProbeScope probe(runtime);

    const std::uint32_t directorActorId = MakeDirectorActorId(166, 0);
    const auto          eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    const auto tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail(1));
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value()), "clock boundary event packets should build");

    static_cast<void>(runtime->ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));
    MapSession* session = runtime->Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "clock boundary setup should load the session");
    BAHAMUT_REQUIRE(session->character->currentZoneId == 166, "clock boundary character should stay in zone 166");

    MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    for (const auto* packet : { &*eventStart, &*tutorialUpdate })
    {
        const auto bytes = bahamut::protocol::SerializeSubPacket(*packet);
        BAHAMUT_REQUIRE(bytes.has_value(), "clock boundary event packet should serialize");
        static_cast<void>(runtime->ProcessClientPacketStream(*bytes));
    }
    static_cast<void>(runtime->ResumeLuaSignal(0x100, "playerActive"));

    const auto waitOf = [&]() -> const MapEventCoroutineWait*
    {
        const MapSession* current = runtime->Sessions().GetSession(0x100);
        return current != nullptr && current->backgroundCoroutineWait.has_value() ? &*current->backgroundCoroutineWait : nullptr;
    };
    const auto resumedWaitOf = [&]() -> const MapEventCoroutineWait*
    {
        const MapSession* current = runtime->Sessions().GetSession(0x100);
        return current != nullptr && current->eventCoroutineWait.has_value() ? &*current->eventCoroutineWait : nullptr;
    };
    const auto timeWaitHeld = [&](std::uint64_t coroutineId, std::uint64_t stamp)
    {
        const MapEventCoroutineWait* wait = waitOf();
        return wait != nullptr && wait->waitKind == MapCoroutineWaitKind::Time && wait->waitSeconds == 1.0 && wait->coroutineId == coroutineId && wait->parkedAtMillis == stamp;
    };
    const auto positionCalls = [&]()
    {
        std::vector<SavedPositionCall> calls;
        for (const SavedPositionCall& call : SavedPositionCalls(characterInterface.db))
        {
            if (call.characterId == 0x100)
            {
                calls.push_back(call);
            }
        }
        return calls;
    };

    const MapEventCoroutineWait* parked = waitOf();
    BAHAMUT_REQUIRE((parked != nullptr && parked->waitKind == MapCoroutineWaitKind::Time && parked->waitSeconds == 1.0 && parked->parkedAtMillis == 0), "the tutorial should park on the unstamped wait(1) Time wait");
    const std::uint64_t timeWaitId = parked->coroutineId;
    static_cast<void>(runtime->DrainPendingSessionSends(0x100));

    bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, 10000);
    BAHAMUT_REQUIRE((runtime->Movement().MovePlayerWithinZone(0x100, CharacterPosition{ 10.000, 0.000, 0.000, 0.000 }).Succeeded() && runtime->Movement().MovePlayerWithinZone(0x100, CharacterPosition{ 20.000, 0.000, 0.000, 0.000 }).Succeeded()), "clock boundary setup moves should succeed");
    const std::size_t savesBefore = positionCalls().size();
    const auto        savesSince  = [&]()
    {
        return positionCalls().size() - savesBefore;
    };
    const auto& ticks = RuntimeClockProbeModule::ticks;

    // A sample before the baseline is neither a full update nor a wait elapse.
    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 9999);
    BAHAMUT_REQUIRE(ticks.empty(), "a backward poll should not run the full runtime");
    BAHAMUT_REQUIRE(savesSince() == 0, "a backward poll should not flush positions");
    BAHAMUT_REQUIRE(timeWaitHeld(timeWaitId, 9999), "a backward poll should only stamp the Time wait");

    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 10000);
    BAHAMUT_REQUIRE((ticks.empty() && savesSince() == 0), "the baseline sample should not run the full runtime");
    BAHAMUT_REQUIRE(timeWaitHeld(timeWaitId, 9999), "the baseline sample should keep the Time wait parked");

    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 10999);
    BAHAMUT_REQUIRE((ticks.empty() && savesSince() == 0), "999 ms after the baseline should not run the full runtime");
    const MapEventCoroutineWait* resumed = resumedWaitOf();
    BAHAMUT_REQUIRE((resumed != nullptr && resumed->waitKind != MapCoroutineWaitKind::Time), "the fast poll should resume the Time wait to its next wait");
    BAHAMUT_REQUIRE(runtime->HasPendingSessionSends(0x100), "the resumed wait should yield its sends");
    BAHAMUT_REQUIRE(!runtime->DrainPendingSessionSends(0x100).empty(), "the resumed sends should drain");

    for (const std::uint64_t now : { 11000ULL, 12000ULL, 13000ULL, 14000ULL })
    {
        bahamut::map::MapEngineTestAccess::PollRuntime(engine, now);
    }
    BAHAMUT_REQUIRE((ticks == std::vector<std::uint64_t>{ 11000, 12000, 13000, 14000 }), "each elapsed second should run one full runtime update");
    BAHAMUT_REQUIRE(savesSince() == 0, "positions should not flush before five seconds");

    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 15000);
    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 15000);
    BAHAMUT_REQUIRE((ticks == std::vector<std::uint64_t>{ 11000, 12000, 13000, 14000, 15000 }), "a duplicate sample should not repeat the full runtime");
    {
        const std::vector<SavedPositionCall> calls = positionCalls();
        BAHAMUT_REQUIRE(calls.size() == savesBefore + 1, "the five-second interval should save once");
        BAHAMUT_REQUIRE((calls.back().positionX == 20.000 && calls.back().positionY == 0.000 && calls.back().positionZ == 0.000 && calls.back().currentZoneId == 166), "the save should carry the latest pose and zone");
    }

    BAHAMUT_REQUIRE(runtime->Movement().MovePlayerWithinZone(0x100, CharacterPosition{ 30.000, 0.000, 0.000, 0.000 }).Succeeded(), "the late move should succeed");
    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 50000);
    BAHAMUT_REQUIRE((ticks.size() == 6 && ticks.back() == 50000), "a long stall should coalesce into one full update");
    {
        const std::vector<SavedPositionCall> calls = positionCalls();
        BAHAMUT_REQUIRE(calls.size() == savesBefore + 2, "a long stall should save once more");
        BAHAMUT_REQUIRE(calls.back().positionX == 30.000, "the stalled save should carry the latest pose");
    }

    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 50000);
    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 50999);
    BAHAMUT_REQUIRE((ticks.size() == 6 && savesSince() == 2), "samples inside the next second should not repeat full work");

    bahamut::map::MapEngineTestAccess::PollRuntime(engine, 51000);
    BAHAMUT_REQUIRE((ticks.size() == 7 && ticks.back() == 51000), "the baseline should sit at the stalled update");
    BAHAMUT_REQUIRE(savesSince() == 2, "the next second should not repeat the position save");
}

TEST_CASE("Map recruitment barrier gates every production gameplay poll", "[map][runtime][ipc][database][map-engine-db-init]")
{
    using namespace bahamut;
    using namespace bahamut::map;
    using namespace bahamut::ipc;
    GuildleveProductionSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    test::PlayerSpec spec;
    spec.sessionId   = 0x100;
    spec.zoneId      = 166;
    spec.initialTown = 0;
    spec.mainSkill   = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    spec.quests      = { { 110005, 5, 0 } };
    tests::harness::ScopedCharacterInterfaceDatabase dbInterface(test::MakeTestCharacter(spec));
    MapEngine                                        engine(ActualProductionConfig(), test::ProductionMapStaticData());
    REQUIRE(engine.Initialize() == 0);
    auto* runtime = engine.Runtime();
    REQUIRE(runtime);
    REQUIRE(bahamut::map::MapEngineTestAccess::LuaHost(engine));
    RuntimeClockProbeScope probe(runtime);

    world::WorldClientSessionRegistry registry;
    const auto                        routes = world::BuildRouteTable(std::vector<ServerZoneRecord>{ { 166, ZoneEndpoint{ "127.0.0.1", 1989 } } });
    REQUIRE(routes.table);
    std::unordered_map<std::string, std::uint32_t>                        sessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    world::WorldIpcContext                                                context{ registry, *routes.table, sessions, channels, pending };
    tests::harness::ScopedIpcFixture                                      fixture(*runtime);
    fixture.Establish(context);
    std::vector<std::uint8_t> sessionFramePayload(0x20, 0);
    const std::string         digits = "000000000256";
    std::copy(digits.begin(), digits.end(), sessionFramePayload.begin() + 4);
    const auto sessionFrame = protocol::MakeDirectSubPacket(static_cast<std::uint16_t>(protocol::ClientSubPacketType::SessionId), 0, sessionFramePayload);
    REQUIRE(sessionFrame);
    const auto admitted = registry.ApplySessionId(*sessionFrame, protocol::ConnectionType::Zone, 166, *routes.table);
    REQUIRE(admitted.backendSend);
    const auto scope = registry.CaptureIpcScope(0x100);
    REQUIRE(scope.kind == MessageScope::Session);
    const auto send = [&](const IpcScope& target, AnyMessage message)
    {
        REQUIRE(fixture.worldChannel.Publish(fixture.mapPeer, { target, std::move(message) }) == PublicationResult::Queued);
        fixture.FlushWorld();
        fixture.client.PumpIncoming(fixture.now);
    };
    send(scope, admitted.backendSend->message);
    fixture.FlushMap();
    fixture.accepted.clear();
    auto* session = runtime->Sessions().GetSession(0x100);
    REQUIRE(session);
    REQUIRE(session->character);
    REQUIRE(session->ipcScope == scope);
    const IpcScope peerScope{ MessageScope::Peer, 0, 0, 0, scope.peerIncarnation };
    const auto     acquire = [&]()
    {
        RecruitmentStatusCommand command{ 1, kRecruitmentStatusAcceptance, 7, kRecruitmentStatusPoster, { 0x100, scope.worldRegistrationGeneration, scope.attachmentGeneration }, { 0x200, scope.worldRegistrationGeneration, scope.attachmentGeneration }, kRecruitmentStatusAcquire };
        send(peerScope, command);
        fixture.FlushMap();
        bool held = false;
        for (const auto& bytes : fixture.accepted)
        {
            const auto result = tests::harness::EnvelopeBody<RecruitmentStatusResult>(bytes);
            held              = held || (result && result->status == kRecruitmentStatusHeld);
        }
        REQUIRE(held);
        REQUIRE(fixture.client.GameplayHeld());
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).messages == 0);
        fixture.accepted.clear();
        send(scope, MapDrainPendingSends{ 0x100 });
        REQUIRE(fixture.mapTransport->Usage(fixture.worldPeer, true).messages == 1);
        REQUIRE(fixture.mapTransport->Usage(fixture.worldPeer, true).bytes > 0);
        fixture.FlushMap();
        CHECK(fixture.accepted.empty());
        return command;
    };
    const auto checkReleased = [&]()
    {
        fixture.FlushMap();
        REQUIRE_FALSE(fixture.accepted.empty());
        const auto released = tests::harness::EnvelopeBody<RecruitmentStatusResult>(fixture.accepted.back());
        REQUIRE(released);
        CHECK(released->status == kRecruitmentStatusReleased);
        CHECK(std::count_if(fixture.accepted.begin(), fixture.accepted.end(), [](const auto& bytes)
                            {
                                const auto packets = tests::harness::EnvelopeBody<ClientBoundPackets>(bytes);
                                return packets && !packets->unsolicited;
                            }) == 1);
        fixture.accepted.clear();
    };

    SECTION("a fenced World association discards the hold but keeps the Map's own polls running")
    {
        static_cast<void>(acquire());
        REQUIRE(fixture.client.PollsHeld());
        fixture.client.PauseGameplay();
        CHECK(fixture.client.GameplayHeld());
        CHECK_FALSE(fixture.client.PollsHeld());
        bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, 10000);
        for (const auto kind : { MapGameplayPollKind::Combat, MapGameplayPollKind::Runtime, MapGameplayPollKind::LuaHotReload })
        {
            CHECK(bahamut::map::MapEngineTestAccess::Poll(engine, kind, 60000, fixture.client).resultCode == MapGameplayPollResultCode::Executed);
        }
    }

    SECTION("combat runtime coroutine recovery persistence and reload share the barrier")
    {
        const auto       directorId = MakeDirectorActorId(166, 0);
        MapDirectorState director;
        director.actorId    = directorId;
        director.zoneId     = 166;
        director.scriptPath = "Quest/QuestDirectorMan0g001";
        director.isOwned    = true;
        session->directors.push_back(std::move(director));
        const auto start  = BuildEventStartPacket(0x100, directorId, directorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
        const auto update = BuildEventUpdatePacket(0x100, directorId, 0x411, 0x511, 0x611, 5, LuaNumberTail(1));
        REQUIRE(start);
        REQUIRE(update);
        for (const auto* packet : { &*start, &*update })
        {
            const auto bytes = protocol::SerializeSubPacket(*packet);
            REQUIRE(bytes);
            static_cast<void>(runtime->ProcessClientPacketStream(*bytes));
        }
        static_cast<void>(runtime->ResumeLuaSignal(0x100, "playerActive"));
        REQUIRE(session->backgroundCoroutineWait);
        REQUIRE(session->backgroundCoroutineWait->waitKind == MapCoroutineWaitKind::Time);
        REQUIRE(session->backgroundCoroutineWait->parkedAtMillis == 0);
        const auto           coroutine = session->backgroundCoroutineWait->coroutineId;
        BattleCommandRequest cast;
        cast.sourceActorId = session->ActorId();
        cast.commandType   = BattleCommandType::Magic;
        cast.commandId     = 27324;
        REQUIRE(session->activeBattleCommand.QueueWithTimings(cast, 10000, 2000, 1000, 1250) == BattleCommandQueueResult::Accepted);
        session->SetHp(1);
        const auto hp = session->Hp();
        REQUIRE(runtime->Movement().MovePlayerWithinZone(0x100, { 20.0, 0.0, 0.0, 0.0 }).Succeeded());
        bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, 10000);
        auto       command       = acquire();
        const auto retainedUsage = fixture.mapTransport->Usage(fixture.worldPeer, true);
        const auto calls         = dbInterface.db.calls().size();
        const auto saves         = SavedPositionCalls(dbInterface.db).size();
        const auto reloads       = bahamut::map::MapEngineTestAccess::LuaHotReloadPollCount(engine);
        for (const auto now : { 10999ULL, 60000ULL })
        {
            for (const auto kind : { MapGameplayPollKind::Combat, MapGameplayPollKind::Runtime, MapGameplayPollKind::LuaHotReload })
            {
                const auto result = bahamut::map::MapEngineTestAccess::Poll(engine, kind, now, fixture.client);
                CHECK(result.resultCode == MapGameplayPollResultCode::Deferred);
                CHECK(result.dispatchedKinds == 0);
            }
        }
        CHECK(RuntimeClockProbeModule::ticks.empty());
        CHECK(session->Hp() == hp);
        CHECK(session->activeBattleCommand.CurrentState() == BattleCommandState::Casting);
        REQUIRE(session->backgroundCoroutineWait);
        CHECK(session->backgroundCoroutineWait->coroutineId == coroutine);
        CHECK(session->backgroundCoroutineWait->parkedAtMillis == 0);
        CHECK(session->directors.size() == 1);
        CHECK(dbInterface.db.calls().size() == calls);
        CHECK(bahamut::map::MapEngineTestAccess::LuaHotReloadPollCount(engine) == reloads);
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).messages == 1);
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).bytes == retainedUsage.bytes);
        command.phase = kRecruitmentStatusRelease;
        send(peerScope, command);
        REQUIRE(fixture.client.GameplayResuming());
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).bytes == retainedUsage.bytes);
        const auto resumed = engine.ResumeGameplayTurn(60000, fixture.client);
        CHECK(resumed.dispatchedKinds == 7);
        CHECK_FALSE(fixture.client.GameplayHeld());
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).messages == 0);
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).bytes == 0);
        CHECK(bahamut::map::MapEngineTestAccess::LuaHotReloadPollCount(engine) == reloads + 1);
        checkReleased();
        CHECK(session->activeBattleCommand.CurrentState() != BattleCommandState::Casting);
        CHECK((RuntimeClockProbeModule::ticks == std::vector<std::uint64_t>{ 60000 }));
        CHECK(SavedPositionCalls(dbInterface.db).size() == saves + 1);
        REQUIRE(session->backgroundCoroutineWait);
        CHECK(session->backgroundCoroutineWait->parkedAtMillis == 60000);
        CHECK(engine.ResumeGameplayTurn(60000, fixture.client).dispatchedKinds == 0);
        CHECK(bahamut::map::MapEngineTestAccess::LuaHotReloadPollCount(engine) == reloads + 1);
        const auto fast = bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, 60999, fixture.client);
        CHECK(fast.resultCode == MapGameplayPollResultCode::Executed);
        REQUIRE(session->backgroundCoroutineWait);
        CHECK(session->backgroundCoroutineWait->coroutineId == coroutine);
        CHECK(RuntimeClockProbeModule::ticks.size() == 1);
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, 61000, fixture.client));
        REQUIRE(session->eventCoroutineWait);
        CHECK(session->eventCoroutineWait->waitKind != MapCoroutineWaitKind::Time);
        CHECK(RuntimeClockProbeModule::ticks.size() == 2);
    }

    SECTION("new trip begins at the resumed combat selection")
    {
        const auto initialState = GENERATE(MobAIState::Idle, MobAIState::Roam);
        const auto definitions  = test::ProductionActorSpawnDefinitions(166);
        REQUIRE_FALSE(definitions.empty());
        AmbientMobSpawn spawn;
        spawn.bnpcId             = 973;
        spawn.spawn              = definitions.front();
        spawn.spawn.actorId      = 0x700;
        spawn.spawn.actorNumber  = 0x700;
        spawn.spawn.zoneId       = 166;
        spawn.spawn.zoneName     = "sea0Field01a";
        spawn.spawn.position     = { 2.0, 7.0, 1.0, 0.0 };
        spawn.spawn.battleKind   = ScriptActorBattleKind::HostileBattleNpc;
        spawn.poolOverrides.hp   = 100;
        spawn.poolOverrides.mp   = 4;
        spawn.respawnTimeSeconds = 1;
        runtime->SetAmbientMobSpawns({ std::move(spawn) });
        REQUIRE(runtime->Mobs().Get(0x700));
        auto* mob           = &runtime->Mobs().GetOrCreate(0x700);
        mob->currentAIState = initialState;
        mob->roamDestination.reset();
        mob->movementStepCount = 0;
        mob->lastTickMillis    = 1000;
        mob->roamSelectionStep = MobRoamStepIndex(1000);
        mob->nextRoamMillis    = 1000 + MobRoamWaitMs(0x700, 1000);
        REQUIRE(runtime->Movement().MovePlayerWithinZone(0x100, { 100.0, 7.0, 100.0, 0.0 }).Succeeded());
        const auto origin = mob->position;
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Combat, 1000, fixture.client));
        REQUIRE(mob->lastTickMillis == 1000);
        REQUIRE(mob->nextRoamMillis == 21326);
        auto       command       = acquire();
        const auto retainedUsage = fixture.mapTransport->Usage(fixture.worldPeer, true);
        CHECK(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Combat, 60000, fixture.client).resultCode == MapGameplayPollResultCode::Deferred);
        CHECK(mob->lastTickMillis == 1000);
        CHECK_FALSE(mob->roamDestination);
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).messages == 1);
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).bytes == retainedUsage.bytes);
        command.phase = kRecruitmentStatusRelease;
        send(peerScope, command);
        REQUIRE(fixture.client.GameplayResuming());
        CHECK(engine.ResumeGameplayTurn(60000, fixture.client).dispatchedKinds == 1);
        CHECK_FALSE(fixture.client.GameplayHeld());
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).messages == 0);
        CHECK(fixture.mapTransport->Usage(fixture.worldPeer, true).bytes == 0);
        checkReleased();
        REQUIRE(mob->roamDestination);
        CHECK(mob->currentAIState == MobAIState::Roam);
        CHECK(mob->lastTickMillis == 60000);
        CHECK(mob->position.x == origin.x);
        CHECK(mob->position.z == origin.z);
        CHECK(mob->movementStepCount == 0);
        const auto destination = *mob->roamDestination;
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Combat, 60100, fixture.client));
        const auto distance = std::hypot(destination.x - origin.x, destination.z - origin.z);
        REQUIRE(distance > 0.2);
        CHECK(std::abs(mob->position.x - (origin.x + (destination.x - origin.x) * 0.2 / distance)) < 0.001);
        CHECK(std::abs(mob->position.z - (origin.z + (destination.z - origin.z) * 0.2 / distance)) < 0.001);
        CHECK(mob->lastTickMillis == 60100);
        CHECK(RuntimeClockProbeModule::ticks.empty());
    }
}

TEST_CASE("Map init preserves scope through pump and closure", "[map][ipc][map-engine-db-init]")
{
    using namespace bahamut;
    tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                             zones = MakeZoneRegistry();
    map::SeededMapRuntime                            runtime(zones);
    world::WorldClientSessionRegistry                registry;
    const auto                                       routes = world::BuildRouteTable(std::vector<ServerZoneRecord>{ { 23001, ZoneEndpoint{ "127.0.0.1", 1989 } } });
    REQUIRE(routes.table);
    std::unordered_map<std::string, std::uint32_t>                        sessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    world::WorldIpcContext                                                context{ registry, *routes.table, sessions, channels, pending };
    tests::harness::ScopedIpcFixture                                      fixture(runtime);
    fixture.Establish(context);
    const ipc::IpcScope scope{ ipc::MessageScope::Session, 0x100, 77, 2, fixture.Nonce(3) };
    REQUIRE(fixture.worldChannel.Publish(fixture.mapPeer, { scope, ipc::SessionBegin{ 0x100, true, 0, 77 } }) == ipc::PublicationResult::Queued);
    fixture.FlushWorld();
    fixture.client.PumpIncoming(fixture.now);
    REQUIRE(runtime.Sessions().GetSession(0x100));
    CHECK(runtime.Sessions().GetSession(0x100)->ipcScope == scope);
    fixture.FlushMap();
    REQUIRE(fixture.accepted.size() == 2);
    for (const auto& bytes : fixture.accepted)
    {
        const auto envelope = ipc::DecodeEnvelope(bytes);
        REQUIRE(envelope);
        CHECK(envelope->scope == scope);
    }
    fixture.accepted.clear();
    const auto marker = protocol::MakeGameMessageSubPacket(0x0150, 0x100);
    REQUIRE(marker);
    runtime.AppendPendingSessionSends(0x100, { *marker });
    REQUIRE(fixture.worldChannel.Publish(fixture.mapPeer, { scope, ipc::MapDrainPendingSends{ 0x100 } }) == ipc::PublicationResult::Queued);
    fixture.FlushWorld();
    fixture.client.PumpIncoming(fixture.now);
    CHECK_FALSE(runtime.HasPendingSessionSends(0x100));
    fixture.send = [](auto)
    {
        return ipc::SendResult::WouldBlock;
    };
    fixture.FlushMap();
    REQUIRE(fixture.mapTransport->Usage(fixture.worldPeer).messages == 1);
    database.db.onFailure(std::string(map::kSavePlayerPositionSql), 2013);
    fixture.mapChannel.Close(fixture.worldPeer, scope.peerIncarnation, ipc::IpcFaultReason::Stall);
    fixture.client.PumpIncoming(fixture.now);
    CHECK_FALSE(fixture.mapTransport->RequestReopen());
    CHECK(fixture.accepted.empty());
    const auto old = ipc::EncodeEnvelope(scope, ipc::MapDrainPendingSends{ 0x100 });
    REQUIRE(old);
    CHECK_FALSE(fixture.mapTransport->Receive(fixture.worldPeer, *old));
    database.db.onUpdate(std::string(map::kSavePlayerPositionSql), 1);
    ++fixture.now;
    fixture.client.PumpIncoming(fixture.now);
    CHECK(runtime.Sessions().Count() == 0);
    const auto attempts = fixture.attempts.size();
    fixture.dealer.Close();
    CHECK(fixture.mapTransport->Usage(fixture.worldPeer).messages == 0);
    CHECK(fixture.attempts.size() == attempts);
}
