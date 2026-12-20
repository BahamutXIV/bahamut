#pragma once

#include "actor/script/script_actors.h"
#include "actor/static_actors.h"
#include "battle/experience_curve.h"
#include "db/database.h"
#include "environment/region_weather_pool.h"
#include "environment/region_weather_pools.h"
#include "utils/charutils.h"
#include "zone/aetheryte_spawn.h"
#include "zone/aetheryte_spawns.h"
#include "zone/seamless_boundaries.h"
#include "zone/zone_definitions.h"
#include "zone/zone_entrances.h"
#include "zone/zone_lines.h"
#include "zone/zone_ownership_loader.h"
#include "zone/zone_private_areas.h"
#include "zone/zone_record.h"
#include "zone/zone_registry.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{

enum class MapRuntimeInitError
{
    None,
    DatabaseUnavailable,
    ZoneOwnershipFailed,
    ZoneDefinitionsFailed,
    NoZoneDefinitions,
    ZoneRegistryFailed,
    ZonePrivateAreasFailed,
    ZonePrivateAreaRegistryFailed,
    ZoneEntrancesFailed,
    ZoneEntranceRegistryFailed,
    SeamlessBoundariesFailed,
    ZoneLinesFailed,
    ScriptActorsFailed,
    ScriptActorLookupFailed,
    StaticActorsFailed,
    RegionWeatherPoolsFailed,
    RegionWeatherPoolRegistryFailed,
    AetheryteSpawnsFailed,
    AetheryteSpawnRegistryFailed,
    LevelGrowthFailed
};

struct MapRuntimeInitOptions
{
    bool requireEndpointZoneOwnership = true;
};

struct MapRuntimeInit
{
    ZoneEndpoint                           bindEndpoint;
    MapRuntimeInitError                    error = MapRuntimeInitError::None;
    MapRuntimeInitOptions                  options;
    db::DbStatus                           databaseStatus;
    ZoneOwnershipLoadResult                zoneOwnershipLoad;
    ZoneDefinitionsResult                  zoneDefinitions;
    ZoneRegistryBuildResult                zoneRegistry;
    ZonePrivateAreasResult                 zonePrivateAreas;
    ZonePrivateAreaRegistryBuildResult     zonePrivateAreaRegistry;
    ZoneEntrancesResult                    zoneEntrances;
    ZoneEntranceRegistryBuildResult        zoneEntranceRegistry;
    SeamlessBoundariesResult               seamlessBoundaries;
    SeamlessBoundaryRegistryBuildResult    seamlessBoundaryRegistry;
    ZoneLinesResult                        zoneLines;
    ZoneLineRegistryBuildResult            zoneLineRegistry;
    ScriptActorsResult                     scriptActors;
    ScriptActorLookupBuildResult           scriptActorLookup;
    std::optional<StaticActorsBuildResult> staticActors;
    RegionWeatherPoolsResult               regionWeatherPools;
    RegionWeatherPoolRegistryBuildResult   regionWeatherPoolRegistry;
    AetheryteSpawnsResult                  aetheryteSpawns;
    AetheryteSpawnRegistryBuildResult      aetheryteSpawnRegistry;
    std::optional<LevelGrowth>             levelGrowth;
    std::string                            serverVersion;
    std::string                            clientVersion;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] MapRuntimeInit InitMapRuntime(
    ZoneEndpoint          bindEndpoint,
    std::filesystem::path staticActorsPath = ResolveDefaultStaticActorsManifestPath(),
    MapRuntimeInitOptions options          = {});

} // namespace bahamut::map
