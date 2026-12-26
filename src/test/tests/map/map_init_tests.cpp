#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "map/service_init.h"
#include "settings.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::FakeDatabase;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

bahamut::ZoneEndpoint MakeBindEndpoint()
{
    return { "127.0.0.1", 1989 };
}

void SetValidConnectionSettings()
{
    bahamut::settings::Set("network.SQL_HOST", std::string("127.0.0.1"));
    bahamut::settings::Set("network.SQL_PORT", 3306.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string("bahamut"));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string(""));
    bahamut::settings::Set("network.SQL_DATABASE", std::string("bahamutdb"));
    bahamut::settings::Set("network.SQL_QUERY_RETRY_COUNT", 1.0);
}

void SetInvalidConnectionSettings()
{
    bahamut::settings::Set("network.SQL_HOST", std::string(""));
    bahamut::settings::Set("network.SQL_PORT", 0.0);
    bahamut::settings::Set("network.SQL_LOGIN", std::string(""));
    bahamut::settings::Set("network.SQL_PASSWORD", std::string(""));
    bahamut::settings::Set("network.SQL_DATABASE", std::string(""));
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
    "id", "region_id", "zone1_id", "zone2_id", "zone1_bounding_box_x1", "zone1_bounding_box_z1", "zone1_bounding_box_x2", "zone1_bounding_box_z2", "zone2_bounding_box_x1", "zone2_bounding_box_z1", "zone2_bounding_box_x2", "zone2_bounding_box_z2", "merge_bounding_box_x1", "merge_bounding_box_z1", "merge_bounding_box_x2", "merge_bounding_box_z2", "zone1_bounding_box_height_min", "zone1_bounding_box_height_max", "zone2_bounding_box_height_min", "zone2_bounding_box_height_max", "merge_bounding_box_height_min", "merge_bounding_box_height_max"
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

Row MakeServerZoneRow(std::uint32_t id, std::string serverIp, std::uint32_t serverPort)
{
    return Row{ static_cast<std::int64_t>(id), std::move(serverIp), static_cast<std::int64_t>(serverPort) };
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

Row MakeZoneEntranceRow(std::uint32_t id, std::uint32_t zoneId, Cell privateAreaName = Cell{})
{
    return Row{
        static_cast<std::int64_t>(id), static_cast<std::int64_t>(zoneId), std::move(privateAreaName), static_cast<std::int64_t>(15), 1.0, 2.0, 3.0, 4.0
    };
}

Row MakeSeamlessBoundaryRow(
    std::uint32_t id,
    std::uint32_t regionId,
    std::uint32_t zoneId1,
    std::uint32_t zoneId2)
{
    return Row{
        static_cast<std::int64_t>(id), static_cast<std::int64_t>(regionId), static_cast<std::int64_t>(zoneId1), static_cast<std::int64_t>(zoneId2), 115.0, -1219.0, 55.0, -1217.0, 33.0, -1279.0, 95.0, -1261.0, 55.0, -1219.0, 95.0, -1261.0, Cell{}, Cell{}, Cell{}, Cell{}, Cell{}, Cell{}
    };
}

Row MakeZoneLineRow(
    std::uint32_t id,
    std::uint32_t sourceZoneId,
    std::uint32_t destinationZoneId)
{
    return Row{
        static_cast<std::int64_t>(id), static_cast<std::int64_t>(sourceZoneId), 755.0, 1795.0, 800.0, 1852.0, -25.0, 5.0, static_cast<std::int64_t>(destinationZoneId), static_cast<std::int64_t>(15), 1923.790, 280.162, -1155.275, -0.800, 4.000
    };
}

struct ZoneLineRowValues
{
    std::uint32_t id                  = 0;
    std::uint32_t sourceZoneId        = 0;
    double        x1                  = 0.0;
    double        z1                  = 0.0;
    double        x2                  = 0.0;
    double        z2                  = 0.0;
    double        heightMin           = 0.0;
    double        heightMax           = 0.0;
    std::uint32_t destinationZoneId   = 0;
    std::uint32_t spawnType           = 15;
    double        destinationX        = 0.0;
    double        destinationY        = 0.0;
    double        destinationZ        = 0.0;
    double        destinationRotation = 0.0;
    double        lateralSpread       = 0.0;
};

Row MakeZoneLineRow(const ZoneLineRowValues& values)
{
    return Row{
        static_cast<std::int64_t>(values.id), static_cast<std::int64_t>(values.sourceZoneId), values.x1, values.z1, values.x2, values.z2, values.heightMin, values.heightMax, static_cast<std::int64_t>(values.destinationZoneId), static_cast<std::int64_t>(values.spawnType), values.destinationX, values.destinationY, values.destinationZ, values.destinationRotation, values.lateralSpread
    };
}

Row MakeZonePrivateAreaRow(
    std::uint32_t id,
    std::uint32_t parentZoneId,
    std::string   privateAreaName,
    std::uint32_t privateAreaType)
{
    return Row{
        static_cast<std::int64_t>(id), static_cast<std::int64_t>(parentZoneId), std::string("/Area/PrivateArea/PrivateAreaMasterPast"), std::move(privateAreaName), static_cast<std::int64_t>(privateAreaType), static_cast<std::int64_t>(66), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0)
    };
}

Row MakeScriptActorRow(
    std::uint32_t spawnId,
    std::uint32_t actorClassId,
    std::string   uniqueId,
    std::uint32_t zoneId,
    std::string   privateAreaName = {})
{
    return Row{
        static_cast<std::int64_t>(spawnId), static_cast<std::int64_t>(actorClassId), std::move(uniqueId), static_cast<std::int64_t>(zoneId), std::move(privateAreaName), static_cast<std::int64_t>(0), 1.0, 2.0, 3.0, 4.0, static_cast<std::int64_t>(0), static_cast<std::int64_t>(1003), Cell{}, std::string("/Chara/Npc/Populace/PopulaceStandard")
    };
}

void AppendStaticActorByteRecord(
    std::vector<std::uint8_t>& bytes,
    std::uint32_t              rawActorId,
    std::string_view           path)
{
    bytes.push_back(static_cast<std::uint8_t>((rawActorId >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((rawActorId >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((rawActorId >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(rawActorId & 0xFF));

    for (char value : path)
    {
        bytes.push_back(static_cast<std::uint8_t>(value));
    }

    bytes.push_back(0);
}

void WriteBinaryFile(
    const std::filesystem::path&  path,
    std::span<const std::uint8_t> bytes)
{
    std::ofstream file(path, std::ios::binary);
    for (std::uint8_t value : bytes)
    {
        file.put(static_cast<char>(value));
    }
}

bahamut::map::MapRuntimeInit InitWithRows(
    FakeDatabase&                        db,
    std::vector<Row>                     ownershipRows,
    std::vector<Row>                     definitionRows,
    std::optional<std::filesystem::path> staticActorsPath      = std::nullopt,
    std::vector<Row>                     entranceRows          = {},
    std::vector<Row>                     scriptActorRows       = {},
    std::vector<Row>                     privateAreaRows       = {},
    std::vector<Row>                     seamlessBoundaryRows  = {},
    bahamut::map::MapRuntimeInitOptions  options               = {},
    std::vector<Row>                     regionWeatherPoolRows = {},
    std::vector<Row>                     aetheryteSpawnRows    = {},
    std::vector<Row>                     zoneLineRows          = {})
{
    SetValidConnectionSettings();
    EnqueueCharsetProbe(db);
    EnqueueLevelGrowth(db);
    if (options.requireEndpointZoneOwnership)
    {
        db.enqueueSelect(kServerZoneColumns, std::move(ownershipRows));
    }
    db.enqueueSelect(kZoneDefinitionColumns, std::move(definitionRows));
    db.enqueueSelect(kZonePrivateAreaColumns, std::move(privateAreaRows));
    db.enqueueSelect(kZoneEntranceColumns, std::move(entranceRows));
    db.enqueueSelect(kSeamlessBoundaryColumns, std::move(seamlessBoundaryRows));
    db.enqueueSelect(kZoneLineColumns, std::move(zoneLineRows));
    db.enqueueSelect(kScriptActorColumns, std::move(scriptActorRows));
    db.enqueueSelect(kRegionWeatherPoolColumns, std::move(regionWeatherPoolRows));
    db.enqueueSelect(kAetheryteSpawnColumns, std::move(aetheryteSpawnRows));

    return bahamut::map::InitMapRuntime(
        MakeBindEndpoint(),
        staticActorsPath.value_or(
            bahamut::map::ResolveDefaultStaticActorsManifestPath()),
        options);
}

TEST_CASE("Map init rejects an invalid config", "[map][map-init]")
{
    ScopedFakeDatabase fake;
    SetInvalidConnectionSettings();

    bahamut::map::MapRuntimeInit init =
        bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject invalid database config");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::DatabaseUnavailable, "invalid database config should report database unavailable");
    BAHAMUT_REQUIRE(init.databaseStatus.error == bahamut::db::DbError::InvalidConfig, "invalid database config should report invalid config");
    BAHAMUT_REQUIRE(init.zoneDefinitions.zones.empty(), "invalid database config should not load zone definitions");
    BAHAMUT_REQUIRE(init.zonePrivateAreas.privateAreas.empty(), "invalid database config should not load zone private areas");
    BAHAMUT_REQUIRE(init.zoneEntrances.entrances.empty(), "invalid database config should not load zone entrances");
    BAHAMUT_REQUIRE(init.seamlessBoundaries.boundaries.empty(), "invalid database config should not load seamless boundaries");
    BAHAMUT_REQUIRE(init.zoneLines.lines.empty(), "invalid database config should not load zone lines");
    BAHAMUT_REQUIRE(init.scriptActors.spawns.empty(), "invalid database config should not load script actors");
    BAHAMUT_REQUIRE(!init.zoneOwnershipLoad.ownership.has_value(), "invalid database config should not return zone ownership");
}

TEST_CASE("Map init loads zone ownership and definitions", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989),
          MakeServerZoneRow(166, "127.0.0.1", 1989),
          MakeServerZoneRow(184, "127.0.0.2", 1990) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0"),
          MakeZoneDefinitionRow(166, "fst0Battle03", 106, "/Area/Zone/ZoneMasterBattleFstF0") });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load zone ownership and definitions");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.ownership.has_value(), "map init should return zone ownership");

    const bahamut::map::ZoneOwnership& ownership = *init.zoneOwnershipLoad.ownership;

    BAHAMUT_REQUIRE(fake.db.calls.size() == 11, "map init should query charset, growth, ownership, zone definitions, private areas, zone entrances, seamless boundaries, zone lines, script actors, region weather pools, and aetheryte spawns");
    BAHAMUT_REQUIRE(init.zoneDefinitions.Succeeded(), "map init should load zone definitions");
    BAHAMUT_REQUIRE(init.zonePrivateAreas.Succeeded(), "map init should load zone private areas");
    BAHAMUT_REQUIRE(init.zoneEntrances.Succeeded(), "map init should load zone entrances");
    BAHAMUT_REQUIRE(init.seamlessBoundaries.Succeeded(), "map init should load seamless boundaries");
    BAHAMUT_REQUIRE(init.scriptActors.Succeeded(), "map init should load script actors");
    BAHAMUT_REQUIRE(ownership.BindEndpoint() == MakeBindEndpoint(), "map init should preserve bind endpoint");
    BAHAMUT_REQUIRE(ownership.ZoneIds().size() == 2, "map init should load only owned zones");
    BAHAMUT_REQUIRE(ownership.OwnsZone(193), "map init should own first matching zone");
    BAHAMUT_REQUIRE(ownership.OwnsZone(166), "map init should own second zone");
    BAHAMUT_REQUIRE(!ownership.OwnsZone(184), "map init should ignore other endpoints");
    BAHAMUT_REQUIRE(init.zoneDefinitions.zones.size() == 2, "map init should load concrete zone definitions");
    BAHAMUT_REQUIRE(init.zoneDefinitions.zones[0].id == 193, "map init should preserve first zone definition");
    BAHAMUT_REQUIRE(init.zoneRegistry.Succeeded(), "map init should build zone registry");
    BAHAMUT_REQUIRE(init.zoneRegistry.registry->ZoneCount() == 2, "map init zone registry should index concrete zones");
    BAHAMUT_REQUIRE(init.zoneRegistry.registry->GetZone(166) != nullptr, "map init zone registry should find indexed zone");
    BAHAMUT_REQUIRE(init.zonePrivateAreaRegistry.Succeeded(), "map init should build zone private area registry");
    BAHAMUT_REQUIRE(init.zonePrivateAreaRegistry.registry->GetPrivateArea(1) == nullptr, "map init should allow empty zone private area rows");
    BAHAMUT_REQUIRE(init.zoneEntranceRegistry.Succeeded(), "map init should build zone entrance registry");
    BAHAMUT_REQUIRE(init.zoneEntranceRegistry.registry->EntranceCount() == 0, "map init should allow empty zone entrance rows");
    BAHAMUT_REQUIRE(init.seamlessBoundaryRegistry.Succeeded(), "map init should build seamless boundary registry");
    BAHAMUT_REQUIRE(init.seamlessBoundaryRegistry.registry->BoundaryCount() == 0, "map init should allow empty seamless boundary rows");
    BAHAMUT_REQUIRE(init.scriptActorLookup.Succeeded(), "map init should build script actor lookup");
    BAHAMUT_REQUIRE(init.scriptActorLookup.lookup.ActorCount() == 0, "map init should allow empty script actor rows");
}

TEST_CASE("Map init loads the static actors file", "[map][map-init]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("map_init_tests", "TestInitLoadsStaticActorsFile");
    const std::filesystem::path                         root        = tempDirectory.Path();
    const std::filesystem::path                         catalogPath = root / "staticactors.bin";
    std::vector<std::uint8_t>                           bytes;
    AppendStaticActorByteRecord(bytes, 0x000055F7, "/Command/PlaceDrivenCommand");
    WriteBinaryFile(catalogPath, bytes);

    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") },
        catalogPath);

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load the required static actor catalog");
    BAHAMUT_REQUIRE(init.staticActors.has_value(), "map init should keep loaded static actor catalog");

    const bahamut::map::StaticActorEntry* entry =
        init.staticActors->actors.FindByName("PlaceDrivenCommand");
    BAHAMUT_REQUIRE(entry != nullptr, "map init static actor catalog should expose actor");
    BAHAMUT_REQUIRE(entry->actorId == (bahamut::map::kStaticActorIdBase | 0x000055F7), "map init static actor catalog should preserve actor id");
}

TEST_CASE("Map init loads all zone definitions when ownership is optional", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        {},
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0"),
          MakeZoneDefinitionRow(184, "wil0Battle01", 110, "/Area/Zone/ZoneMasterBattleWilW0") },
        {},
        {},
        {},
        {},
        {},
        bahamut::map::MapRuntimeInitOptions{ .requireEndpointZoneOwnership = false });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should allow optional endpoint ownership");

    const auto& query = fake.db.calls[2];
    BAHAMUT_REQUIRE(!init.zoneOwnershipLoad.ownership.has_value(), "optional ownership init should not require zone ownership");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 10, "optional ownership init should query charset, definitions, and content tables");
    BAHAMUT_REQUIRE(query.query == bahamut::map::kGetAllMapZoneDefinitionsSql, "optional ownership init should load all concrete zone definitions");
    BAHAMUT_REQUIRE(query.params.empty(), "optional ownership init should not bind an endpoint");
    BAHAMUT_REQUIRE(init.zoneDefinitions.zones.size() == 2, "optional ownership init should keep all concrete zones");
    BAHAMUT_REQUIRE(init.zoneRegistry.registry->GetZone(184) != nullptr, "optional ownership init should index an otherwise unowned zone");
}

TEST_CASE("Map init loads zone private areas", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(175, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(175, "wil0Battle01", 108, "/Area/Zone/ZoneMasterWilB0") },
        {},
        {},
        {},
        { MakeZonePrivateAreaRow(8, 175, "PrivateAreaMasterPast", 3) });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load zone private areas");
    BAHAMUT_REQUIRE(init.zonePrivateAreaRegistry.Succeeded(), "map init should build loaded private area registry");

    const bahamut::map::ZonePrivateArea* privateArea =
        init.zonePrivateAreaRegistry.registry->GetPrivateArea(
            175,
            "PrivateAreaMasterPast",
            3);

    BAHAMUT_REQUIRE(fake.db.calls.size() == 11, "map init zone private area load should keep nine queries");
    BAHAMUT_REQUIRE(init.zonePrivateAreas.privateAreas.size() == 1, "map init should keep loaded zone private area rows");
    BAHAMUT_REQUIRE(privateArea != nullptr, "map init zone private area registry should find loaded private area");
    BAHAMUT_REQUIRE((privateArea != nullptr && privateArea->id == 8), "map init zone private area should preserve id");
    BAHAMUT_REQUIRE((privateArea != nullptr && privateArea->parentZoneId == 175), "map init zone private area should preserve parent zone");
    BAHAMUT_REQUIRE((privateArea != nullptr && privateArea->classPath == "/Area/PrivateArea/PrivateAreaMasterPast"), "map init zone private area should preserve class path");
}

TEST_CASE("Map init loads zone entrances", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(230, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(230, "fst0Town01a", 105, "/Area/Zone/ZoneMasterFstF1") },
        {},
        { MakeZoneEntranceRow(8, 230, std::string("PrivateAreaMasterPast")) });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load zone entrances");
    BAHAMUT_REQUIRE(init.zoneEntranceRegistry.Succeeded(), "map init should build loaded zone entrance registry");

    const bahamut::map::ZoneEntrance* entrance =
        init.zoneEntranceRegistry.registry->GetEntrance(8);

    BAHAMUT_REQUIRE(fake.db.calls.size() == 11, "map init zone entrance load should keep nine queries");
    BAHAMUT_REQUIRE(init.zoneEntrances.entrances.size() == 1, "map init should keep loaded zone entrance rows");
    BAHAMUT_REQUIRE(entrance != nullptr, "map init zone entrance registry should find loaded entrance");
    BAHAMUT_REQUIRE((entrance != nullptr && entrance->zoneId == 230), "map init zone entrance should preserve zone id");
    BAHAMUT_REQUIRE((entrance != nullptr && entrance->privateAreaName.has_value() && *entrance->privateAreaName == "PrivateAreaMasterPast"), "map init zone entrance should preserve private area");
    BAHAMUT_REQUIRE((entrance != nullptr && entrance->privateAreaType == 1), "map init zone entrance should preserve private area type");
}

TEST_CASE("Map init loads seamless boundaries", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(155, "127.0.0.1", 1989),
          MakeServerZoneRow(206, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(155, "fst0Town01", 103, "/Area/Zone/ZoneMasterFstF0"),
          MakeZoneDefinitionRow(206, "fst0Field03", 103, "/Area/Zone/ZoneMasterFstF2") },
        {},
        {},
        {},
        {},
        { MakeSeamlessBoundaryRow(1, 103, 155, 206) });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load seamless boundaries");
    BAHAMUT_REQUIRE(init.seamlessBoundaryRegistry.Succeeded(), "map init should build seamless boundary registry");

    bahamut::map::SeamlessBoundaryAction action =
        init.seamlessBoundaryRegistry.registry->Evaluate(
            103,
            155,
            50.0,
            -1270.0,
            0.0);

    BAHAMUT_REQUIRE(fake.db.calls.size() == 11, "map init seamless boundary load should keep nine queries");
    BAHAMUT_REQUIRE(init.seamlessBoundaries.boundaries.size() == 1, "map init should keep loaded seamless boundary rows");
    BAHAMUT_REQUIRE(init.seamlessBoundaryRegistry.registry->BoundaryCount() == 1, "map init seamless boundary registry should retain loaded row");
    BAHAMUT_REQUIRE(action.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange, "map init seamless boundary registry should evaluate loaded row");
    BAHAMUT_REQUIRE(action.zoneId == 206, "map init seamless boundary action should preserve destination zone");
}

TEST_CASE("Map init loads script actors", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(155, "127.0.0.1", 1989),
          MakeServerZoneRow(999, "127.0.0.2", 1990) },
        { MakeZoneDefinitionRow(155, "fst0Town01", 105, "/Area/Zone/ZoneMasterFstF0") },
        {},
        {},
        { MakeScriptActorRow(599, 1001707, "Pfarahr", 155),
          MakeScriptActorRow(900, 1000458, "Nonlocal", 999),
          MakeScriptActorRow(870, 1000458, "Vkorolon", 155, "PrivateAreaMasterPast") });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load script actors");
    BAHAMUT_REQUIRE(init.scriptActorLookup.Succeeded(), "map init should build loaded script actor lookup");

    const bahamut::map::ScriptActorLookupEntry* Pfarahr =
        init.scriptActorLookup.lookup.FindByUniqueId("Pfarahr");
    const bahamut::map::ScriptActorLookupEntry* Vkorolon =
        init.scriptActorLookup.lookup.FindByUniqueId("Vkorolon");

    BAHAMUT_REQUIRE(fake.db.calls.size() == 11, "map init script actor load should keep nine queries");
    BAHAMUT_REQUIRE(init.scriptActors.Succeeded(), "map init should load script actors");
    BAHAMUT_REQUIRE(init.scriptActors.spawns.size() == 3, "map init should keep loaded script actor rows");
    BAHAMUT_REQUIRE(init.scriptActorLookup.lookup.ActorCount() == 2, "map init should index local public and private-area script actors");
    BAHAMUT_REQUIRE(Pfarahr != nullptr, "map init script actor lookup should find loaded unique id");
    BAHAMUT_REQUIRE((Pfarahr != nullptr && Pfarahr->actorId == bahamut::map::MakeNpcActorId(155, 2)), "map init script actor should preserve npc actor id");
    BAHAMUT_REQUIRE(init.scriptActorLookup.lookup.FindByUniqueId("Nonlocal") == nullptr, "map init script actor lookup should skip Nonlocal actors");
    BAHAMUT_REQUIRE((Vkorolon != nullptr && Vkorolon->actorId == bahamut::map::MakeNpcActorId(155, 3)), "map init private-area actor should follow the public zone roster");
    BAHAMUT_REQUIRE((Vkorolon != nullptr && Vkorolon->spawn.privateAreaName == "PrivateAreaMasterPast"), "map init script actor lookup should preserve private-area scope");
}

TEST_CASE("Map init rejects a static actors failure", "[map][map-init]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("map_init_tests", "TestInitRejectsStaticActorsFailure");
    const std::filesystem::path                         root        = tempDirectory.Path();
    const std::filesystem::path                         catalogPath = root / "missing.bin";

    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") },
        catalogPath);

    BAHAMUT_REQUIRE(!init.Succeeded(), "a missing static actor catalog should fail map init");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::StaticActorsFailed, "missing static actor catalog should report static actors failure");
    BAHAMUT_REQUIRE(init.zoneRegistry.Succeeded(), "missing static actor catalog should preserve loaded zone registry");
    BAHAMUT_REQUIRE(init.staticActors.has_value(), "missing static actor catalog should keep catalog load result");
    BAHAMUT_REQUIRE(init.staticActors->error == bahamut::map::StaticActorsError::FileReadFailed, "missing static actor catalog should preserve file read failure");
}

TEST_CASE("Map init requires a static actors path", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") },
        std::filesystem::path{});

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should require a static actor catalog path");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::StaticActorsFailed, "an empty static actor path should report static actors failure");
    BAHAMUT_REQUIRE(!init.staticActors.has_value(), "an empty static actor path should not attempt a catalog load");
}

TEST_CASE("Map init loads the static actors manifest", "[map][map-init]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("map_init_tests", "TestInitLoadsStaticActorsManifest");
    const std::filesystem::path                         root        = tempDirectory.Path();
    const std::filesystem::path                         catalogPath = root / "staticactors.json";
    std::ofstream(catalogPath) << R"JSON({
        "recordCount": 2,
        "records": [
            { "id": 24219, "classPath": "/Command/System/LogoutCommand" },
            { "id": 12345, "classPath": "/Status/ShieldDefenceStatus" }
        ]
    })JSON";

    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") },
        catalogPath);

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load the json static actor manifest");
    BAHAMUT_REQUIRE((init.staticActors.has_value() && init.staticActors->Succeeded()), "map init should keep the loaded manifest catalog");

    const bahamut::map::StaticActorEntry* entry =
        init.staticActors->actors.FindByName("LogoutCommand");
    BAHAMUT_REQUIRE(entry != nullptr, "manifest catalog should expose LogoutCommand");
    BAHAMUT_REQUIRE((entry != nullptr && entry->actorId == (bahamut::map::kStaticActorIdBase | 24219)), "manifest catalog should preserve LogoutCommand's actor id");
    BAHAMUT_REQUIRE(init.staticActors->actors.Entries().size() == 1, "manifest catalog should skip the unsupported /Status record without error");
}

TEST_CASE("Map init maps empty zone rows", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, {});

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject empty zones");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneOwnershipFailed, "empty zone ownership should report ownership failure");
    BAHAMUT_REQUIRE(init.databaseStatus.Succeeded(), "empty zone ownership should preserve successful database connection status");
    BAHAMUT_REQUIRE(init.zoneDefinitions.zones.empty(), "empty zone ownership should not load zone definitions");
    BAHAMUT_REQUIRE(init.zonePrivateAreas.privateAreas.empty(), "empty zone ownership should not load zone private areas");
    BAHAMUT_REQUIRE(init.zoneEntrances.entrances.empty(), "empty zone ownership should not load zone entrances");
    BAHAMUT_REQUIRE(init.seamlessBoundaries.boundaries.empty(), "empty zone ownership should not load seamless boundaries");
    BAHAMUT_REQUIRE(init.scriptActors.spawns.empty(), "empty zone ownership should not load script actors");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.error == bahamut::map::ZoneOwnershipLoadError::NoZones, "empty zone ownership should report no zones");
    BAHAMUT_REQUIRE(!init.zoneOwnershipLoad.ownership.has_value(), "empty zone ownership should not return ownership");
}

TEST_CASE("Map init maps a level growth failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    fake.db.enqueueFailure(0);

    const bahamut::map::MapRuntimeInit init =
        bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject level growth query failure");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::LevelGrowthFailed, "level growth query failure should report the growth startup error");
    BAHAMUT_REQUIRE(init.zoneDefinitions.zones.empty(), "level growth failure should stop init before zone loading");
}

TEST_CASE("Map init maps no zones for the endpoint", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(184, "127.0.0.2", 1990) });

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject unassigned bind endpoint");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneOwnershipFailed, "unassigned bind endpoint should report ownership failure");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.error == bahamut::map::ZoneOwnershipLoadError::NoZonesForEndpoint, "unassigned bind endpoint should report no zones for endpoint");
    BAHAMUT_REQUIRE(!init.zoneOwnershipLoad.ownership.has_value(), "unassigned bind endpoint should not return ownership");
}

TEST_CASE("Map init maps a zone query failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueFailure(0);

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject zone query failure");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneOwnershipFailed, "zone query failure should report ownership failure");
    BAHAMUT_REQUIRE(init.databaseStatus.Succeeded(), "zone query failure should preserve successful connection status");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.error == bahamut::map::ZoneOwnershipLoadError::QueryFailed, "zone query failure should report query failed");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.dbStatus.error == bahamut::db::DbError::QueryFailed, "zone query failure should preserve db status");
}

TEST_CASE("Map init rejects empty zone definitions", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        {});

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject empty zone definitions");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::NoZoneDefinitions, "empty zone definitions should report no zone definitions");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.Succeeded(), "empty zone definitions should still load ownership");
    BAHAMUT_REQUIRE(init.zoneDefinitions.Succeeded(), "empty zone definitions query should preserve repository success");
}

TEST_CASE("Map init maps a zone definition query failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989) });
    fake.db.enqueueFailure(0);

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject zone definition query failure");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneDefinitionsFailed, "zone definition query failure should report definition failure");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.Succeeded(), "zone definition query failure should preserve ownership success");
    BAHAMUT_REQUIRE(init.zoneDefinitions.error == bahamut::map::ZoneDefinitionsError::QueryFailed, "zone definition query failure should preserve repository error");
}

TEST_CASE("Map init rejects duplicate zone definitions", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0"),
          MakeZoneDefinitionRow(193, "ocn0Battle02Duplicate", 111, "/Area/Zone/ZoneMasterBattleOcnO0") });

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject duplicate zone definitions");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneRegistryFailed, "duplicate zone definitions should report registry failure");
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.Succeeded(), "duplicate zone definitions should preserve ownership success");
    BAHAMUT_REQUIRE(init.zoneDefinitions.Succeeded(), "duplicate zone definitions should preserve definition query success");
    BAHAMUT_REQUIRE(init.zoneRegistry.error == bahamut::map::ZoneRegistryError::DuplicateZoneId, "duplicate zone definitions should preserve registry error");
    BAHAMUT_REQUIRE(init.zoneRegistry.zoneId == 193, "duplicate zone definitions should preserve duplicate id");
}

TEST_CASE("Map init maps a zone private area query failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989) });
    fake.db.enqueueSelect(kZoneDefinitionColumns, { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") });
    fake.db.enqueueFailure(0);

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject failed private area query");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZonePrivateAreasFailed, "failed private area query should report private areas failure");
    BAHAMUT_REQUIRE(init.zoneDefinitions.Succeeded(), "failed private area query should preserve loaded zone definitions");
    BAHAMUT_REQUIRE(!init.zoneRegistry.Succeeded(), "private areas load before zone registry build, so a failed query stops before it");
    BAHAMUT_REQUIRE(!init.zonePrivateAreaRegistry.Succeeded(), "failed private area query should not build private area registry");
}

TEST_CASE("Map init rejects duplicate zone private areas", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") },
        {},
        {},
        {},
        { MakeZonePrivateAreaRow(1, 193, "PrivateAreaMasterPast", 1),
          MakeZonePrivateAreaRow(2, 193, "PrivateAreaMasterPast", 1) });

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject duplicate private areas");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZonePrivateAreaRegistryFailed, "duplicate private areas should report registry failure");
    BAHAMUT_REQUIRE(init.zonePrivateAreaRegistry.error == bahamut::map::ZonePrivateAreaRegistryError::DuplicatePrivateAreaKey, "duplicate private areas should preserve registry error");
    BAHAMUT_REQUIRE(init.zonePrivateAreaRegistry.parentZoneId == 193, "duplicate private areas should preserve parent zone");
    BAHAMUT_REQUIRE(init.zonePrivateAreaRegistry.privateAreaName == "PrivateAreaMasterPast", "duplicate private areas should preserve private area name");
}

TEST_CASE("Map init maps a zone entrance query failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989) });
    fake.db.enqueueSelect(kZoneDefinitionColumns, { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") });
    fake.db.enqueueSelect(kZonePrivateAreaColumns, {});
    fake.db.enqueueFailure(0);

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject failed zone entrance query");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneEntrancesFailed, "failed zone entrance query should report zone entrances failure");
    BAHAMUT_REQUIRE(init.zoneRegistry.Succeeded(), "failed zone entrance query should preserve zone registry");
    BAHAMUT_REQUIRE(!init.zoneEntranceRegistry.Succeeded(), "failed zone entrance query should not build entrance registry");
}

TEST_CASE("Map init maps a seamless boundary query failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989) });
    fake.db.enqueueSelect(kZoneDefinitionColumns, { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") });
    fake.db.enqueueSelect(kZonePrivateAreaColumns, {});
    fake.db.enqueueSelect(kZoneEntranceColumns, {});
    fake.db.enqueueFailure(0);

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject failed seamless boundary query");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::SeamlessBoundariesFailed, "failed seamless boundary query should report seamless boundaries failure");
    BAHAMUT_REQUIRE(init.zoneEntranceRegistry.Succeeded(), "failed seamless boundary query should preserve zone entrance registry");
    BAHAMUT_REQUIRE(!init.seamlessBoundaries.Succeeded(), "failed seamless boundary query should preserve boundary query failure");
    BAHAMUT_REQUIRE(!init.seamlessBoundaryRegistry.Succeeded(), "failed seamless boundary query should not build boundary registry");
}

TEST_CASE("Map init maps a script actor query failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989) });
    fake.db.enqueueSelect(kZoneDefinitionColumns, { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") });
    fake.db.enqueueSelect(kZonePrivateAreaColumns, {});
    fake.db.enqueueSelect(kZoneEntranceColumns, {});
    fake.db.enqueueSelect(kSeamlessBoundaryColumns, {});
    fake.db.enqueueSelect(kZoneLineColumns, {});
    fake.db.enqueueFailure(0);

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject failed script actor query");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ScriptActorsFailed, "failed script actor query should report script actors failure");
    BAHAMUT_REQUIRE(init.zoneEntranceRegistry.Succeeded(), "failed script actor query should preserve zone entrance registry");
    BAHAMUT_REQUIRE(init.seamlessBoundaryRegistry.Succeeded(), "failed script actor query should preserve seamless boundary registry");
    BAHAMUT_REQUIRE(!init.scriptActorLookup.Succeeded(), "failed script actor query should not build script actor lookup");
}

TEST_CASE("Map init rejects duplicate zone entrances", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(193, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") },
        {},
        { MakeZoneEntranceRow(1, 193),
          MakeZoneEntranceRow(1, 193) });

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject duplicate zone entrances");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneEntranceRegistryFailed, "duplicate zone entrances should report registry failure");
    BAHAMUT_REQUIRE(init.zoneEntranceRegistry.error == bahamut::map::ZoneEntranceRegistryError::DuplicateEntranceId, "duplicate zone entrances should preserve registry error");
    BAHAMUT_REQUIRE(init.zoneEntranceRegistry.entranceId == 1, "duplicate zone entrances should preserve duplicate id");
}

TEST_CASE("Map init loads zone lines", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(154, "127.0.0.1", 1989),
          MakeServerZoneRow(171, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(154, "fst0Field02", 103, "/Area/Zone/ZoneMasterFstF1"),
          MakeZoneDefinitionRow(171, "wil0Field02", 104, "/Area/Zone/ZoneMasterWilW1") },
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        { MakeZoneLineRow(1, 154, 171) });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load zone lines");
    BAHAMUT_REQUIRE(init.zoneLineRegistry.Succeeded(), "map init should build zone line registry");

    bahamut::map::ZoneLineAction action =
        init.zoneLineRegistry.registry->Evaluate(154, 777.0, 1820.0, 0.0);

    BAHAMUT_REQUIRE(fake.db.calls.size() == 11, "map init zone line load should keep the query order");
    BAHAMUT_REQUIRE(init.zoneLines.lines.size() == 1, "map init should keep loaded zone line rows");
    BAHAMUT_REQUIRE(init.zoneLineRegistry.registry->LineCount() == 1, "map init zone line registry should retain loaded row");
    BAHAMUT_REQUIRE(action.kind == bahamut::map::ZoneLineActionKind::ZoneChange, "map init zone line registry should evaluate loaded row");
    BAHAMUT_REQUIRE(action.destinationZoneId == 171, "map init zone line action should preserve destination zone");
}

// Copies of the sql/zone_lines.sql rows 3 and 4 between the West Shroud and Mor Dhona;
// TestDatabaseZoneLinesServeMorDhona evaluates the seeded rows themselves.
TEST_CASE("Map init evaluates Mor Dhona zone lines", "[map][map-init]")
{
    ScopedFakeDatabase           fake;
    bahamut::map::MapRuntimeInit init = InitWithRows(
        fake.db,
        { MakeServerZoneRow(153, "127.0.0.1", 1989),
          MakeServerZoneRow(190, "127.0.0.1", 1989) },
        { MakeZoneDefinitionRow(153, "fst0Field04", 103, "/Area/Zone/ZoneMasterFstF0"),
          MakeZoneDefinitionRow(190, "lak0Field01", 105, "/Area/Zone/ZoneMasterLakL0") },
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        { MakeZoneLineRow({ 3, 153, -2840.0, -420.0, -2784.0, -364.0, -45.0, 15.0, 190, 15, 870.000, 32.600, -220.000, -1.571, 1.500 }),
          MakeZoneLineRow({ 4, 190, 906.0, -248.0, 962.0, -192.0, 20.0, 55.0, 153, 15, -2743.016, -36.478, -388.268, 2.203, 1.500 }) });

    BAHAMUT_REQUIRE(init.Succeeded(), "map init should load the Mor Dhona zone lines");
    BAHAMUT_REQUIRE(init.zoneLineRegistry.Succeeded(), "map init should build the Mor Dhona zone line registry");

    const bahamut::map::ZoneLineRegistry& registry   = *init.zoneLineRegistry.registry;
    const bahamut::map::ZoneLineAction    toMorDhona = registry.Evaluate(153, -2800.0, -392.0, -30.0);
    const bahamut::map::ZoneLineAction    toShroud   = registry.Evaluate(190, 930.0, -220.0, 33.5);
    const bahamut::map::ZoneLineAction    rockTop    = registry.Evaluate(190, 930.0, -220.0, 82.7);
    const bahamut::map::ZoneLineAction    morDhonaLanding =
        registry.Evaluate(190, 870.0, -220.0, 32.6);
    const bahamut::map::ZoneLineAction shroudLanding =
        registry.Evaluate(153, -2743.016, -388.268, -36.478);

    BAHAMUT_REQUIRE(registry.LineCount() == 2, "the Mor Dhona zone line registry should hold both rows");
    BAHAMUT_REQUIRE((toMorDhona.kind == bahamut::map::ZoneLineActionKind::ZoneChange && toMorDhona.destinationZoneId == 190), "the West Shroud border box should send the player to Mor Dhona");
    BAHAMUT_REQUIRE((toMorDhona.destinationX == 870.0 && toMorDhona.destinationY == 32.6 && toMorDhona.destinationZ == -220.0 && toMorDhona.destinationRotation == -1.571), "the Mor Dhona landing should be (870, 32.6, -220) facing -1.571");
    BAHAMUT_REQUIRE((toShroud.kind == bahamut::map::ZoneLineActionKind::ZoneChange && toShroud.destinationZoneId == 153), "the Mor Dhona border box should send the player to the West Shroud");
    BAHAMUT_REQUIRE((toShroud.destinationX == -2743.016 && toShroud.destinationY == -36.478 && toShroud.destinationZ == -388.268 && toShroud.destinationRotation == 2.203), "the West Shroud landing should be (-2743.016, -36.478, -388.268) facing 2.203");
    BAHAMUT_REQUIRE(rockTop.kind == bahamut::map::ZoneLineActionKind::None, "the rock top above the Mor Dhona border should sit outside the height band");
    BAHAMUT_REQUIRE(morDhonaLanding.kind == bahamut::map::ZoneLineActionKind::None, "the Mor Dhona landing should not re-fire the return line");
    BAHAMUT_REQUIRE(shroudLanding.kind == bahamut::map::ZoneLineActionKind::None, "the West Shroud landing should not re-fire the outbound line");
}

TEST_CASE("Map init maps a zone line query failure", "[map][map-init]")
{
    SetValidConnectionSettings();
    ScopedFakeDatabase fake;
    EnqueueCharsetProbe(fake.db);
    EnqueueLevelGrowth(fake.db);
    fake.db.enqueueSelect(kServerZoneColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989) });
    fake.db.enqueueSelect(kZoneDefinitionColumns, { MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") });
    fake.db.enqueueSelect(kZonePrivateAreaColumns, {});
    fake.db.enqueueSelect(kZoneEntranceColumns, {});
    fake.db.enqueueSelect(kSeamlessBoundaryColumns, {});
    fake.db.enqueueFailure(0);

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(MakeBindEndpoint());

    BAHAMUT_REQUIRE(!init.Succeeded(), "map init should reject failed zone line query");
    BAHAMUT_REQUIRE(init.error == bahamut::map::MapRuntimeInitError::ZoneLinesFailed, "failed zone line query should report zone lines failure");
    BAHAMUT_REQUIRE(init.seamlessBoundaryRegistry.Succeeded(), "failed zone line query should preserve seamless boundary registry");
    BAHAMUT_REQUIRE(!init.zoneLines.Succeeded(), "failed zone line query should preserve zone line query failure");
    BAHAMUT_REQUIRE(!init.zoneLineRegistry.Succeeded(), "failed zone line query should not build zone line registry");
}

} // namespace
