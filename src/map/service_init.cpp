#include "service_init.h"

#include "db/database.h"
#include <utility>

namespace bahamut::map
{

bool MapRuntimeInit::Succeeded() const
{
    return error == MapRuntimeInitError::None && databaseStatus.Succeeded() &&
           levelGrowth.has_value() &&
           (!options.requireEndpointZoneOwnership || zoneOwnershipLoad.Succeeded()) &&
           zoneDefinitions.Succeeded() && !zoneDefinitions.zones.empty() &&
           zoneRegistry.Succeeded() &&
           zonePrivateAreas.Succeeded() && zonePrivateAreaRegistry.Succeeded() &&
           zoneEntrances.Succeeded() && zoneEntranceRegistry.Succeeded() &&
           seamlessBoundaries.Succeeded() &&
           seamlessBoundaryRegistry.Succeeded() &&
           zoneLines.Succeeded() && zoneLineRegistry.Succeeded() &&
           scriptActors.Succeeded() && scriptActorLookup.Succeeded() &&
           staticActors.has_value() && staticActors->Succeeded();
}

MapRuntimeInit InitMapRuntime(
    ZoneEndpoint          bindEndpoint,
    std::filesystem::path staticActorsPath,
    MapRuntimeInitOptions options)
{
    MapRuntimeInit init;
    init.bindEndpoint = std::move(bindEndpoint);
    init.options      = options;
    if (!db::ValidateConnectionSettings())
    {
        init.databaseStatus = { db::DbError::InvalidConfig, "database connection settings invalid" };
        init.error          = MapRuntimeInitError::DatabaseUnavailable;
        return init;
    }

    db::CheckCharset();

    QueryLevelGrowth  levelGrowthQuery;
    LevelGrowthResult levelGrowth = levelGrowthQuery.GetLevelGrowth();
    if (!levelGrowth.Succeeded())
    {
        init.error = MapRuntimeInitError::LevelGrowthFailed;
        return init;
    }
    init.levelGrowth = std::move(levelGrowth.growth);

    init.serverVersion = db::GetDatabaseVersion();
    init.clientVersion = db::GetDriverVersion();

    if (init.options.requireEndpointZoneOwnership)
    {
        init.zoneOwnershipLoad = LoadZoneOwnership(init.bindEndpoint);
        if (!init.zoneOwnershipLoad.Succeeded())
        {
            init.error = MapRuntimeInitError::ZoneOwnershipFailed;
            return init;
        }
    }

    init.zoneDefinitions = init.options.requireEndpointZoneOwnership
                               ? QueryZoneDefinitions(init.bindEndpoint).GetZoneDefinitions()
                               : QueryZoneDefinitions().GetZoneDefinitions();
    if (!init.zoneDefinitions.Succeeded())
    {
        init.error = MapRuntimeInitError::ZoneDefinitionsFailed;
        return init;
    }

    // Private-area metadata is zone-independent and composes before the
    // concrete zone registry.
    init.zonePrivateAreas = QueryZonePrivateAreas().GetZonePrivateAreas();
    if (!init.zonePrivateAreas.Succeeded())
    {
        init.error = MapRuntimeInitError::ZonePrivateAreasFailed;
        return init;
    }

    init.zonePrivateAreaRegistry =
        BuildZonePrivateAreaRegistry(init.zonePrivateAreas.privateAreas);
    if (!init.zonePrivateAreaRegistry.Succeeded())
    {
        init.error = MapRuntimeInitError::ZonePrivateAreaRegistryFailed;
        return init;
    }

    if (init.zoneDefinitions.zones.empty())
    {
        init.error = MapRuntimeInitError::NoZoneDefinitions;
        return init;
    }

    init.zoneRegistry = BuildZoneRegistry(init.zoneDefinitions.zones);
    if (!init.zoneRegistry.Succeeded())
    {
        init.error = MapRuntimeInitError::ZoneRegistryFailed;
        return init;
    }

    init.zoneEntrances = QueryZoneEntrances().GetZoneEntrances();
    if (!init.zoneEntrances.Succeeded())
    {
        init.error = MapRuntimeInitError::ZoneEntrancesFailed;
        return init;
    }

    init.zoneEntranceRegistry =
        BuildZoneEntranceRegistry(init.zoneEntrances.entrances);
    if (!init.zoneEntranceRegistry.Succeeded())
    {
        init.error = MapRuntimeInitError::ZoneEntranceRegistryFailed;
        return init;
    }

    init.seamlessBoundaries = QuerySeamlessBoundaries().GetSeamlessBoundaries();
    if (!init.seamlessBoundaries.Succeeded())
    {
        init.error = MapRuntimeInitError::SeamlessBoundariesFailed;
        return init;
    }

    init.seamlessBoundaryRegistry =
        BuildSeamlessBoundaryRegistry(init.seamlessBoundaries.boundaries);

    init.zoneLines = QueryZoneLines().GetZoneLines();
    if (!init.zoneLines.Succeeded())
    {
        init.error = MapRuntimeInitError::ZoneLinesFailed;
        return init;
    }

    init.zoneLineRegistry = BuildZoneLineRegistry(init.zoneLines.lines);

    init.scriptActors = QueryScriptActors().GetScriptActors();
    if (!init.scriptActors.Succeeded())
    {
        init.error = MapRuntimeInitError::ScriptActorsFailed;
        return init;
    }

    init.scriptActorLookup =
        BuildScriptActorLookup(
            init.scriptActors.spawns,
            *init.zoneRegistry.registry);
    if (!init.scriptActorLookup.Succeeded())
    {
        init.error = MapRuntimeInitError::ScriptActorLookupFailed;
        return init;
    }

    if (staticActorsPath.empty())
    {
        init.error = MapRuntimeInitError::StaticActorsFailed;
        return init;
    }

    init.staticActors =
        staticActorsPath.extension() == ".json"
            ? LoadStaticActorsManifest(staticActorsPath)
            : LoadStaticActorsFile(staticActorsPath);
    if (!init.staticActors->Succeeded())
    {
        init.error = MapRuntimeInitError::StaticActorsFailed;
        return init;
    }

    init.regionWeatherPools = QueryRegionWeatherPools().GetRegionWeatherPools();
    if (!init.regionWeatherPools.Succeeded())
    {
        init.error = MapRuntimeInitError::RegionWeatherPoolsFailed;
        return init;
    }

    init.regionWeatherPoolRegistry =
        BuildRegionWeatherPoolRegistry(init.regionWeatherPools.pools);
    if (!init.regionWeatherPoolRegistry.Succeeded())
    {
        init.error = MapRuntimeInitError::RegionWeatherPoolRegistryFailed;
        return init;
    }

    init.aetheryteSpawns = QueryAetheryteSpawns().GetAetheryteSpawns();
    if (!init.aetheryteSpawns.Succeeded())
    {
        init.error = MapRuntimeInitError::AetheryteSpawnsFailed;
        return init;
    }

    init.aetheryteSpawnRegistry =
        BuildAetheryteSpawnRegistry(init.aetheryteSpawns.spawns);
    if (!init.aetheryteSpawnRegistry.Succeeded())
    {
        init.error = MapRuntimeInitError::AetheryteSpawnRegistryFailed;
        return init;
    }

    return init;
}

} // namespace bahamut::map
