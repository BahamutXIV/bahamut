#include "map_static_data.h"

#include "actor/actor_event_conditions_json.h"
#include "actor/script/open_world_coffer_actors.h"
#include "director/mob_spawn_points.h"
#include "log/log.h"
#include "lua/guildleves.h"
#include "lua/items.h"
#include "lua/recipes.h"

#include <algorithm>
#include <exception>
#include <optional>
#include <stdexcept>
#include <utility>

namespace bahamut::map
{

std::shared_ptr<const MapStaticData> LoadMapStaticData(
    const ZoneRegistry&              zones,
    std::span<const ZonePrivateArea> privateAreas,
    const AetheryteSpawnRegistry&    aetherytes,
    const std::filesystem::path&     placementsRoot)
{
    QueryItems  itemsRepository;
    ItemsResult itemResult = itemsRepository.GetItems();
    if (!itemResult.Succeeded())
    {
        ShowErrorFmt("gamedata: item query failed: {}", itemResult.dbStatus.message);
        return nullptr;
    }
    std::vector<MapLuaItemEntry> items = std::move(itemResult.entries);
    ShowInfoFmt("gamedata: item loaded: items={}", items.size());

    std::vector<MapLuaGuildleveEntry> guildleves;
    std::vector<MapLuaRecipeEntry>    recipes;
    QueryGuildleves                   guildleveQuery;
    GuildlevesResult                  guildleveResult = guildleveQuery.GetGuildleves();
    if (!guildleveResult.Succeeded())
    {
        ShowErrorFmt("gamedata: guildleve query failed: {}", guildleveResult.dbStatus.message);
        return nullptr;
    }
    guildleves = std::move(guildleveResult.entries);
    ShowInfoFmt("gamedata: guildleve loaded: rows={}", guildleves.size());

    LocalGuildlevesResult localGuildleveResult = guildleveQuery.GetLocalGuildleves(guildleves);
    if (!localGuildleveResult.Succeeded())
    {
        ShowErrorFmt("gamedata: local guildleve query failed: {}", localGuildleveResult.dbStatus.message);
        return nullptr;
    }
    std::vector<MapLuaLocalGuildleveEntry> localGuildleves = std::move(localGuildleveResult.entries);
    ShowInfoFmt("gamedata: local guildleve loaded: rows={}", localGuildleves.size());

    QueryRecipes  recipesQuery;
    RecipesResult recipesResult = recipesQuery.GetRecipes();
    if (!recipesResult.Succeeded())
    {
        ShowErrorFmt("gamedata: recipe query failed: {}", recipesResult.dbStatus.message);
        return nullptr;
    }
    recipes = std::move(recipesResult.entries);
    ShowInfoFmt("gamedata: recipe loaded: rows={}", recipes.size());

    data::Population                   population;
    std::vector<data::OpenWorldCoffer> openWorldCoffers;
    try
    {
        population = data::LoadMobPopulation(items);
    }
    catch (const std::exception& error)
    {
        ShowErrorFmt("gamedata: population load failed: {}", error.what());
        return nullptr;
    }
    try
    {
        openWorldCoffers       = data::LoadOpenWorldCoffers(items);
        const auto cofferClass = population.actorClasses.find(data::kOpenWorldCofferActorClassId);
        const bool ownsCoffers = std::any_of(openWorldCoffers.begin(), openWorldCoffers.end(), [&](const auto& coffer)
                                             {
                                                 return zones.GetZone(coffer.zoneId) != nullptr;
                                             });
        // Coffers borrow this row's talkDefault condition; without it they cannot be opened.
        const auto conditions = cofferClass == population.actorClasses.end()
                                    ? std::optional<ActorEventConditions>()
                                    : ParseActorEventConditions(cofferClass->second.eventConditions);
        const bool hasTalk    = conditions && std::any_of(conditions->talkEventConditions.begin(), conditions->talkEventConditions.end(), [](const auto& condition)
                                                          {
                                                           return condition.conditionName == "talkDefault";
                                                          });
        if (ownsCoffers && !hasTalk)
        {
            throw std::runtime_error("missing open-world coffer actor class");
        }
    }
    catch (const std::exception& error)
    {
        ShowErrorFmt("gamedata: open-world coffer load failed: {}", error.what());
        return nullptr;
    }
    QueryMobSpawnPoints  catalogRepository{ population };
    MobSpawnPointsResult catalogResult =
        catalogRepository.GetMobSpawnPoints(privateAreas);
    if (!catalogResult.Succeeded())
    {
        ShowErrorFmt(
            "gamedata: scripted population failed: {}",
            catalogResult.dbStatus.message);
        return nullptr;
    }
    std::vector<MapContentBattleSpawnPoint> mobSpawnPointsRows =
        std::move(catalogResult.spawnPoints);
    ShowInfoFmt(
        "gamedata: scripted population loaded: spawns={}",
        mobSpawnPointsRows.size());

    try
    {
        const data::guildleves::ValidationContext validation{ guildleves, items, population.actorClasses, aetherytes };
        data::guildleves::ValidateBonusChestRules(data::guildleves::LoadBonusChestRules(), validation);
        data::guildleves::ValidateRewardTable(data::guildleves::LoadRewardTable(), validation);
        const auto snapshot = data::guildleves::Freeze(
            data::LoadGuildlevePlacementFiles(placementsRoot),
            validation);
        for (const auto& placement : snapshot->placements)
        {
            const auto found = std::find_if(guildleves.begin(), guildleves.end(), [&](const MapLuaGuildleveEntry& entry)
                                            {
                                                return entry.guildleveId == placement.guildleveId;
                                            });
            found->placement = std::shared_ptr<const data::guildleves::Placement>(snapshot, &placement);
            data::guildleves::ApplyAimCredits(*found);
        }
    }
    catch (const std::exception& error)
    {
        ShowErrorFmt("gamedata: Guildleve data load failed: {}", error.what());
        return nullptr;
    }

    ActivityCatalogResult activityCatalogs = LoadActivityCatalogs();

    return std::make_shared<const MapStaticData>(MapStaticData{
        zones,
        MobSpawnPoints(std::move(mobSpawnPointsRows)),
        std::move(items),
        std::move(guildleves),
        std::move(localGuildleves),
        std::move(recipes),
        std::move(population),
        std::move(openWorldCoffers),
        std::move(activityCatalogs.gathering),
        std::move(activityCatalogs.fishing) });
}

} // namespace bahamut::map
