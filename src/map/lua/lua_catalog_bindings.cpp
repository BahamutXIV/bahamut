#include "lua_catalog_bindings.h"

#include "data/datasets/guildleves/dataset.h"
#include "guildleve_publisher_data.h"
#include "inventory/repair.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

inline constexpr std::string_view kGetItemDataFunction          = "getItemData";
inline constexpr std::string_view kGetGuildleveDataFunction     = "getGuildleveData";
inline constexpr std::string_view kGetShopItemFunction          = "getShopItem";
inline constexpr std::string_view kGetGcSealShopItemFunction    = "getGcSealShopItem";
inline constexpr std::string_view kGetRecipeResolverFunction    = "getRecipeResolver";
inline constexpr std::string_view kGetRecipeFromMatsFunction    = "getRecipeFromMats";
inline constexpr std::string_view kRecipesToItemIdTableFunction = "recipesToItemIdTable";
inline constexpr std::string_view kRecipeToMatIdTableFunction   = "recipeToMatIdTable";

[[nodiscard]] std::vector<lua::LuaCallbackItemEntry> makeItemEntries(
    const std::vector<MapLuaItemEntry>& entries)
{
    std::vector<lua::LuaCallbackItemEntry> lookupEntries;
    lookupEntries.reserve(entries.size());
    for (const MapLuaItemEntry& entry : entries)
    {
        lua::LuaCallbackItemEntry lookupEntry;
        lookupEntry.itemId             = entry.itemId;
        lookupEntry.name               = entry.name;
        lookupEntry.category           = entry.category;
        lookupEntry.maxStack           = entry.maxStack;
        lookupEntry.sellPrice          = entry.sellPrice;
        lookupEntry.isRare             = entry.isRare;
        lookupEntry.isExclusive        = entry.isExclusive;
        lookupEntry.mainSkill          = entry.mainSkill;
        lookupEntry.durability         = entry.durability;
        lookupEntry.equipmentLevel     = entry.equipmentLevel;
        lookupEntry.isRepairable       = entry.isRepairable;
        lookupEntry.npcRepairPrice     = entry.isRepairable ? NpcRepairPrice(entry.equipmentLevel) : 0U;
        lookupEntry.repairItem         = entry.repairItem;
        lookupEntry.repairItemQuantity = entry.repairItemQuantity;
        lookupEntry.repairSkill        = entry.repairSkill;
        lookupEntry.repairLevel        = entry.repairLevel;
        lookupEntries.push_back(std::move(lookupEntry));
    }

    return lookupEntries;
}

[[nodiscard]] std::vector<lua::LuaCallbackGuildleveEntry> makeGuildleveEntries(
    const std::vector<MapLuaGuildleveEntry>& entries)
{
    std::vector<lua::LuaCallbackGuildleveEntry> lookupEntries;
    lookupEntries.reserve(entries.size());
    for (const MapLuaGuildleveEntry& entry : entries)
    {
        lua::LuaCallbackGuildleveEntry lookupEntry;
        lookupEntry.guildleveId      = entry.guildleveId;
        lookupEntry.classType        = entry.classType;
        lookupEntry.location         = entry.location;
        lookupEntry.level            = entry.level;
        lookupEntry.aetheryte        = entry.aetheryte;
        lookupEntry.plateId          = entry.plateId;
        lookupEntry.borderId         = entry.borderId;
        lookupEntry.objective        = entry.objective;
        lookupEntry.partyRecommended = entry.partyRecommended;
        lookupEntry.targetLocation   = entry.targetLocation;
        lookupEntry.authority        = entry.authority;
        lookupEntry.timeLimit        = entry.timeLimit;
        lookupEntry.skill            = entry.skill;
        lookupEntry.favorCount       = entry.favorCount;
        lookupEntry.aim1             = entry.aim1;
        lookupEntry.aim2             = entry.aim2;
        lookupEntry.aim3             = entry.aim3;
        lookupEntry.aim4             = entry.aim4;
        lookupEntry.item1            = entry.item1;
        lookupEntry.item2            = entry.item2;
        lookupEntry.item3            = entry.item3;
        lookupEntry.item4            = entry.item4;
        lookupEntry.mob1             = entry.mob1;
        lookupEntry.mob2             = entry.mob2;
        lookupEntry.mob3             = entry.mob3;
        lookupEntry.mob4             = entry.mob4;
        if (entry.placement)
        {
            lookupEntry.markerZoneId = entry.placement->markers[0].zoneId;
        }
        if (entry.placement)
        {
            const auto& placement = *entry.placement;
            using data::guildleves::ObjectiveMode;
            const bool stages = placement.objectiveMode == ObjectiveMode::Collect ||
                                placement.objectiveMode == ObjectiveMode::Interact ||
                                placement.objectiveMode == ObjectiveMode::Tutorial;
            if (!stages)
            {
                for (const auto& marker : placement.markers)
                {
                    lookupEntry.markerIds.push_back(marker.anchorBattleNpcId);
                }
            }
            if (placement.objectiveMode == ObjectiveMode::KillAll ||
                placement.objectiveMode == ObjectiveMode::KillForItems ||
                placement.objectiveMode == ObjectiveMode::KillAndCollect)
            {
                if (placement.stages)
                {
                    // Later stages and revealed members are released by the content script.
                    lookupEntry.spawnIds = placement.stages->front();
                }
                else if (placement.targetBattleNpcIdsByAim)
                {
                    for (const auto& group : *placement.targetBattleNpcIdsByAim)
                    {
                        for (const auto id : group)
                        {
                            // Add rules, points, the defense and the ally list spawn their own members.
                            const bool later = (placement.adds && std::any_of(placement.adds->begin(), placement.adds->end(), [id](const auto& add)
                                                                              {
                                                                                  return std::find(add.ids.begin(), add.ids.end(), id) != add.ids.end();
                                                                              })) ||
                                               (placement.points && std::any_of(placement.points->begin(), placement.points->end(), [id](const auto& point)
                                                                                {
                                                                                    return std::find(point.ids.begin(), point.ids.end(), id) != point.ids.end();
                                                                                })) ||
                                               (placement.survive && std::find(placement.survive->finalIds.begin(), placement.survive->finalIds.end(), id) != placement.survive->finalIds.end()) || (placement.allies && std::any_of(placement.allies->begin(), placement.allies->end(), [id](const auto& ally)
                                                                                                                                                                                                                                     {
                                                                                                                                                                                                                                         return ally.battleNpcId == id;
                                                                                                                                                                                                                                     }));
                            if (!later && (!placement.reveal ||
                                           std::none_of(placement.reveal->pairs.begin(), placement.reveal->pairs.end(), [id](const auto& pair)
                                                        {
                                                            return std::find(pair.revealed.begin(), pair.revealed.end(), id) != pair.revealed.end();
                                                        })))
                            {
                                lookupEntry.spawnIds.push_back(id);
                            }
                        }
                    }
                }
                else
                {
                    // Private target ids run contiguously up to the first circle anchor.
                    const std::uint32_t firstMarker = placement.markers[0].anchorBattleNpcId;
                    for (std::uint32_t id = firstMarker - firstMarker % 1000U; id < firstMarker; ++id)
                    {
                        lookupEntry.spawnIds.push_back(id);
                    }
                }
            }
        }
        if (entry.placement)
        {
            const auto& placement          = *entry.placement;
            lookupEntry.aimIncludesEarlier = placement.aimIncludesEarlier;
            if (placement.stages)
            {
                lookupEntry.stages = *placement.stages;
            }
            const auto toLua = [](const data::guildleves::RunnerRule& runner)
            {
                lua::LuaCallbackGuildleveRunner value;
                value.battleNpcId     = runner.battleNpcId;
                value.fleeAt          = runner.fleeAt;
                value.hpAtMost        = runner.hpAtMost.value_or(0);
                value.speedMultiplier = runner.speedMultiplier;
                value.stage           = runner.stage;
                value.marker          = runner.marker;
                for (const auto& point : runner.path)
                {
                    value.path.push_back({ point.x, point.y, point.z });
                }
                return value;
            };
            if (placement.runner)
            {
                lookupEntry.runner = toLua(*placement.runner);
            }
            if (placement.runners)
            {
                for (const auto& runner : *placement.runners)
                {
                    lookupEntry.runners.push_back(toLua(runner));
                }
            }
            if (placement.stageMarkers)
            {
                lookupEntry.stageMarkers = *placement.stageMarkers;
            }
            if (placement.adds)
            {
                for (const auto& add : *placement.adds)
                {
                    std::vector<std::uint32_t> countIds;
                    if (add.trigger == data::guildleves::AddTrigger::Kills && placement.targetBattleNpcIdsByAim)
                    {
                        countIds = (*placement.targetBattleNpcIdsByAim)[add.aimSlot];
                    }
                    lookupEntry.adds.push_back({ add.ids, add.repeatIds, std::move(countIds), static_cast<std::uint8_t>(add.trigger), add.watch, add.hpAtMost, add.aimSlot, add.atLeast, add.cooldown, add.onDeath, add.holdsCompletion, add.point, add.creditAim.value_or(255) });
                }
            }
            if (placement.points)
            {
                for (const auto& point : *placement.points)
                {
                    lua::LuaCallbackGuildlevePoint value;
                    value.position    = { point.x, point.y, point.z };
                    value.proximity   = point.proximity;
                    value.radius      = point.radius;
                    value.chance      = point.chance;
                    value.credit      = point.credit.value_or(255);
                    value.ids         = point.ids;
                    value.trapIds     = point.trapIds;
                    value.after       = point.after.value_or(255);
                    value.needsSupply = point.needsSupply;
                    value.protect     = point.protect;
                    lookupEntry.points.push_back(std::move(value));
                }
            }
            if (placement.supply)
            {
                lookupEntry.supply = lua::LuaCallbackGuildleveSupply{ placement.supply->ids, placement.supply->maximum, placement.supply->command.value_or(0) };
            }
            if (placement.survive)
            {
                lua::LuaCallbackGuildleveSurvive value;
                value.seconds  = placement.survive->seconds;
                value.radius   = placement.survive->radius;
                value.position = { placement.survive->x, placement.survive->y, placement.survive->z };
                for (const auto& wave : placement.survive->waves)
                {
                    value.waves.push_back({ wave.at, wave.choices });
                }
                value.finalIds      = placement.survive->finalIds;
                lookupEntry.survive = std::move(value);
            }
            if (placement.allies)
            {
                for (const auto& ally : *placement.allies)
                {
                    lua::LuaCallbackGuildleveAlly value{ ally.battleNpcId, ally.failOnDeath, 255, {} };
                    for (std::uint8_t aim = 0; placement.targetBattleNpcIdsByAim && aim < 4; ++aim)
                    {
                        const auto& ids = (*placement.targetBattleNpcIdsByAim)[aim];
                        if (std::find(ids.begin(), ids.end(), ally.battleNpcId) != ids.end())
                        {
                            value.aimSlot = aim;
                        }
                        else if (!data::guildleves::IsAllyAim(placement, aim))
                        {
                            value.creditAfter.insert(value.creditAfter.end(), ids.begin(), ids.end());
                        }
                    }
                    lookupEntry.allies.push_back(value);
                }
            }
            if (placement.reveal)
            {
                lookupEntry.realPairs = placement.reveal->realPairs;
                for (const auto& pair : placement.reveal->pairs)
                {
                    lookupEntry.revealPairs.push_back({ pair.decoys, pair.revealed });
                    // Decoys spawn with the start roster and belong to no aim.
                    lookupEntry.spawnIds.insert(lookupEntry.spawnIds.end(), pair.decoys.begin(), pair.decoys.end());
                }
            }
            if (placement.drops)
            {
                for (const auto& drop : *placement.drops)
                {
                    lookupEntry.drops.push_back({ drop.aimSlot, drop.chancePercent, drop.minimum, drop.maximum });
                }
            }
            if (placement.faction)
            {
                lookupEntry.factionId           = placement.faction->id;
                lookupEntry.factionCreditReward = placement.faction->creditReward;
                lookupEntry.factionCreditCost   = data::guildleves::FactionCreditCost(*placement.faction, entry);
            }
        }
        if (entry.placement && entry.placement->gatheringSources)
        {
            for (const auto& source : *entry.placement->gatheringSources)
            {
                lookupEntry.gatheringSources.push_back({ source.catalogPointId, source.actorClassId, source.aimSlot, source.x, source.y, source.z, source.radius, source.gradeByDifficulty });
            }
        }
        if (lookupEntry.factionId == 0)
        {
            // A regional leve matched to a faction pays that faction.
            // The claim awards the same value.
            const auto award                = data::guildleves::FactionCreditAward(entry);
            lookupEntry.factionId           = award.id;
            lookupEntry.factionCreditReward = award.creditReward;
        }
        lookupEntry.fixedDifficulty = data::guildleves::HasFixedDifficulty(entry);
        lookupEntry.heldBack        = entry.placement && entry.placement->heldBack;
        lookupEntry.levequestGil    = data::guildleves::OfferGil(entry, data::guildleves::FindRewardRow(data::guildleves::LoadRewardTable(), entry.guildleveId));
        if (const auto* offer = FindGuildlevePublisherReward(static_cast<std::uint16_t>(entry.guildleveId)))
        {
            lookupEntry.rewardItem1     = offer->item1;
            lookupEntry.rewardQuantity1 = offer->quantity1;
            lookupEntry.rewardItem2     = offer->item2;
            lookupEntry.rewardQuantity2 = offer->quantity2;
        }
        lookupEntries.push_back(std::move(lookupEntry));
    }
    return lookupEntries;
}

[[nodiscard]] std::vector<lua::LuaCallbackRecipeEntry> makeRecipeEntries(
    const std::vector<MapLuaRecipeEntry>& entries)
{
    std::vector<lua::LuaCallbackRecipeEntry> lookupEntries;
    lookupEntries.reserve(entries.size());
    for (const MapLuaRecipeEntry& entry : entries)
    {
        lua::LuaCallbackRecipeEntry lookupEntry;
        lookupEntry.id               = entry.id;
        lookupEntry.resultItemId     = entry.resultItemId;
        lookupEntry.resultQuantity   = entry.resultQuantity;
        lookupEntry.crystalId1       = entry.crystalId1;
        lookupEntry.crystalQuantity1 = entry.crystalQuantity1;
        lookupEntry.crystalId2       = entry.crystalId2;
        lookupEntry.crystalQuantity2 = entry.crystalQuantity2;
        lookupEntry.materials        = entry.materials;
        lookupEntry.job              = entry.job;
        lookupEntry.level            = entry.level;
        lookupEntries.push_back(std::move(lookupEntry));
    }

    return lookupEntries;
}

// Keep LuaJIT's existing argument coercion and signed-int lookup key.
int returnShopView(lua_State* state)
{
    const int argumentIndex = lua_istable(state, 1) != 0 && lua_gettop(state) >= 2 ? 2 : 1;
    if (lua_isnumber(state, argumentIndex) == 0)
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer shopRowId = lua_tointeger(state, argumentIndex);
    lua_pushvalue(state, lua_upvalueindex(1));
    lua_pushinteger(state, static_cast<int>(shopRowId));
    lua_call(state, 1, 1);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }
    return 1;
}

// Keep LuaJIT's existing argument coercion and signed-int lookup key.
int returnGcSealShopView(lua_State* state)
{
    const int argumentIndex = lua_istable(state, 1) != 0 && lua_gettop(state) >= 2 ? 2 : 1;
    if (lua_isnumber(state, argumentIndex) == 0)
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer shopRowId = lua_tointeger(state, argumentIndex);
    lua_pushvalue(state, lua_upvalueindex(1));
    lua_pushinteger(state, static_cast<int>(shopRowId));
    lua_call(state, 1, 1);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }
    return 1;
}

} // namespace

lua::LuaCallbackTableFunction MakeGetItemDataFunction(
    const std::vector<MapLuaItemEntry>& entries)
{
    return lua::LuaCallbackTableFunction::ItemLookupById(
        std::string(kGetItemDataFunction),
        makeItemEntries(entries));
}

lua::LuaCallbackTableFunction MakeGetGuildleveDataFunction(
    const std::vector<MapLuaGuildleveEntry>& entries)
{
    return lua::LuaCallbackTableFunction::GuildleveLookupById(
        std::string(kGetGuildleveDataFunction),
        makeGuildleveEntries(entries));
}

lua::LuaCallbackTableFunction MakeRecipeResolverFunction(
    const std::vector<MapLuaRecipeEntry>& entries)
{
    const std::vector<lua::LuaCallbackRecipeEntry> lookupEntries = makeRecipeEntries(entries);
    return lua::LuaCallbackTableFunction::Table(
        std::string(kGetRecipeResolverFunction),
        { lua::LuaCallbackTableFunction::RecipeLookupById(
              "getRecipeById",
              lookupEntries),
          lua::LuaCallbackTableFunction::RecipeLookupByMats(
              std::string(kGetRecipeFromMatsFunction),
              lookupEntries),
          lua::LuaCallbackTableFunction::RecipesToItemIdTable(
              std::string(kRecipesToItemIdTableFunction)),
          lua::LuaCallbackTableFunction::RecipeToMatIdTable(
              std::string(kRecipeToMatIdTableFunction)),
          lua::LuaCallbackTableFunction::HandleResolverCall(
              "getRecipeIdsForCrafter") });
}

bool HasShopStock(lua::LuaHost& host)
{
    sol::state_view   state(host.RawState());
    const sol::object source = state["package"]["loaded"]["data/shops"];
    return source.valid() && source != sol::nil;
}

lua::LuaHostStatus PrepareShopStock(lua::LuaHost& host, bool required, bool publish)
{
    sol::state_view   viewState(host.RawState());
    const sol::object factoryObject = viewState["package"]["loaded"]["globals/shop"];
    if (factoryObject.get_type() != sol::type::table)
    {
        if (required || HasShopStock(host))
        {
            return { lua::LuaHostError::MissingGlobal, lua::LuaScriptResolveError::None, "normal stock requires the startup globals/shop factory" };
        }
        return publish ? host.ClearGlobal(kGetShopItemFunction) : lua::LuaHostStatus{};
    }
    const sol::table  factory    = factoryObject.as<sol::table>();
    const sol::object viewObject = factory.raw_get<sol::object>("shopView");
    if (viewObject.get_type() != sol::type::function)
    {
        return { lua::LuaHostError::MissingGlobal, lua::LuaScriptResolveError::None, "normal stock factory shopView is missing" };
    }
    sol::protected_function        viewFactory = viewObject.as<sol::protected_function>();
    sol::protected_function_result result      = viewFactory(required);
    if (!result.valid())
    {
        const sol::error error = result;
        return { lua::LuaHostError::ScriptCallFailed, lua::LuaScriptResolveError::None, error.what() };
    }
    const sol::object view = result.get<sol::object>();
    if (view == sol::nil && !required)
    {
        return publish ? host.ClearGlobal(kGetShopItemFunction) : lua::LuaHostStatus{};
    }
    if (view.get_type() != sol::type::function)
    {
        return { lua::LuaHostError::ScriptCallFailed, lua::LuaScriptResolveError::None, "normal stock factory did not return a lookup view" };
    }
    if (publish)
    {
        lua_State* state = host.RawState();
        sol::stack::push(state, view);
        lua_pushcclosure(state, returnShopView, 1);
        lua_setfield(state, LUA_GLOBALSINDEX, kGetShopItemFunction.data());
    }
    return {};
}

bool HasGcSealShopStock(lua::LuaHost& host)
{
    sol::state_view   state(host.RawState());
    const sol::object source = state["package"]["loaded"]["data/gc_seal_shop_items"];
    return source.valid() && source != sol::nil;
}

lua::LuaHostStatus PrepareGcSealShopStock(lua::LuaHost& host, bool required, bool publish)
{
    sol::state_view   viewState(host.RawState());
    const sol::object factoryObject = viewState["package"]["loaded"]["globals/shop"];
    if (factoryObject.get_type() != sol::type::table)
    {
        if (required || HasGcSealShopStock(host))
        {
            return { lua::LuaHostError::MissingGlobal, lua::LuaScriptResolveError::None, "GC stock requires the startup globals/shop factory" };
        }
        return publish ? host.ClearGlobal(kGetGcSealShopItemFunction) : lua::LuaHostStatus{};
    }
    const sol::table  factory    = factoryObject.as<sol::table>();
    const sol::object viewObject = factory.raw_get<sol::object>("gcSealShopView");
    if (viewObject.get_type() != sol::type::function)
    {
        return { lua::LuaHostError::MissingGlobal, lua::LuaScriptResolveError::None, "GC stock factory gcSealShopView is missing" };
    }
    sol::protected_function        viewFactory = viewObject.as<sol::protected_function>();
    sol::protected_function_result result      = viewFactory(required);
    if (!result.valid())
    {
        const sol::error error = result;
        return { lua::LuaHostError::ScriptCallFailed, lua::LuaScriptResolveError::None, error.what() };
    }
    const sol::object view = result.get<sol::object>();
    if (view == sol::nil && !required)
    {
        return publish ? host.ClearGlobal(kGetGcSealShopItemFunction) : lua::LuaHostStatus{};
    }
    if (view.get_type() != sol::type::function)
    {
        return { lua::LuaHostError::ScriptCallFailed, lua::LuaScriptResolveError::None, "GC stock factory did not return a lookup view" };
    }
    if (publish)
    {
        lua_State* state = host.RawState();
        sol::stack::push(state, view);
        lua_pushcclosure(state, returnGcSealShopView, 1);
        lua_setfield(state, LUA_GLOBALSINDEX, kGetGcSealShopItemFunction.data());
    }
    return {};
}

} // namespace bahamut::map
