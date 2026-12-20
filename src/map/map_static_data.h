#pragma once

#include "data/loader.h"
#include "data/open_world_coffers.h"
#include "director/mob_spawn_points.h"
#include "lua/activity_catalog.h"
#include "lua/map_lua_guildleve_data.h"
#include "lua/map_lua_item_data.h"
#include "lua/map_lua_recipe.h"
#include "zone/aetheryte_spawn.h"
#include "zone/zone_private_area.h"
#include "zone/zone_registry.h"

#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace bahamut::map
{

struct MapStaticData
{
    ZoneRegistry                           zones;
    MobSpawnPoints                         mobSpawnPoints;
    std::vector<MapLuaItemEntry>           items;
    std::vector<MapLuaGuildleveEntry>      guildleves;
    std::vector<MapLuaLocalGuildleveEntry> localGuildleves;
    std::vector<MapLuaRecipeEntry>         recipes;
    data::Population                       population;
    std::vector<data::OpenWorldCoffer>     openWorldCoffers;
    // Both null when their load failed; startup then reloads and reports it.
    std::shared_ptr<const GatheringCatalog> gathering;
    std::shared_ptr<const FishingCatalog>   fishing;
};

// Uses the production validators; a failure never publishes partial data.
[[nodiscard]] std::shared_ptr<const MapStaticData> LoadMapStaticData(
    const ZoneRegistry&              zones,
    std::span<const ZonePrivateArea> privateAreas,
    const AetheryteSpawnRegistry&    aetherytes,
    const std::filesystem::path&     placementsRoot);

} // namespace bahamut::map
