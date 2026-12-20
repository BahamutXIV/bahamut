#include "map_engine.h"

#include "actor/actor_event_conditions_json.h"
#include "battle/battle_displacement.h"
#include "map_static_data.h"

#include "actor/script/open_world_coffer_actors.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actors.h"
#include "actor/static_actors.h"
#include "actor/status_effect_catalog.h"
#include "application.h"
#include "db/database.h"
#include "env.h"
#include "ipc/ipc_liveness.h"
#include "ipc_client.h"
#include "ipp.h"
#include "map_constants.h"
#include "map_runtime.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_runtime_social.h"
#include "map_settings.h"
#include "scheduler.h"
#include "service/ipc_endpoint.h"
#include "service_init.h"
#include "zmq/channel.h"
#include "zmq/zmq_service.h"
#include "zone/zone_entrance_defaults.h"
#include "zone/zone_registry.h"

#include "ability.h"
#include "command/parley_actions.h"
#include "content_module_loader.h"
#include "cpp_module.h"
#include "crafting/synthesis_actions.h"
#include "director/mob_spawn_points.h"
#include "gathering/gathering_actions.h"
#include "log/log.h"
#include "lua/activity_catalog.h"
#include "lua/battle_npc_appearances.h"
#include "lua/gathering_actor_spawn.h"
#include "lua/lua_battle_command.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "lua/lua_mob_behaviors.h"
#include "mob/ambient_mobs.h"
#include "mob/mob_behavior.h"
#include "mob/mob_skill_list.h"
#include "mob/mob_spell_list.h"
#include "mob/mob_transitions.h"
#include "mobskill.h"
#include "settings.h"
#include "spell.h"
#include "weapon_skill.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

constexpr std::uint64_t kRuntimeUpdateIntervalMs       = 1000U;
constexpr std::uint64_t kPositionPersistenceIntervalMs = 5000U;

[[nodiscard]] std::uint64_t unixMillisecondsNow()
{
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

std::filesystem::path resolveMapScriptsRoot()
{
    std::filesystem::path current = std::filesystem::current_path();
    for (int depth = 0; depth < 6; ++depth)
    {
        std::filesystem::path candidate = current / "scripts";
        std::error_code       errorCode;
        if (std::filesystem::is_directory(candidate, errorCode))
        {
            return candidate;
        }

        if (!current.has_parent_path() || current.parent_path() == current)
        {
            break;
        }

        current = current.parent_path();
    }

    return std::filesystem::current_path() / "scripts";
}

[[nodiscard]] std::vector<MapLuaZoneEntry> makeMapLuaZonesFromRegistry(
    const ZoneRegistry& zoneRegistry)
{
    std::vector<MapLuaZoneEntry> zones;
    zones.reserve(zoneRegistry.ZoneCount());
    for (const ZoneDefinition& zone : zoneRegistry.Zones())
    {
        zones.push_back({ zone.id, zone.dayMusic, zone.zoneName, zone.placeName });
    }

    return zones;
}

void logMapRuntimeInitFailure(
    const MapRuntimeInit& runtime,
    const ZoneEndpoint&   bindEndpoint)
{
    std::string detail;
    if (!runtime.databaseStatus.Succeeded())
    {
        detail = runtime.databaseStatus.message;
    }
    else if (!runtime.zoneOwnershipLoad.dbStatus.message.empty())
    {
        detail = runtime.zoneOwnershipLoad.dbStatus.message;
    }
    else if (!runtime.zoneDefinitions.dbStatus.message.empty())
    {
        detail = runtime.zoneDefinitions.dbStatus.message;
    }
    else if (runtime.error == MapRuntimeInitError::NoZoneDefinitions)
    {
        detail = "zones did not define concrete zones for " + bahamut::FormatZoneEndpoint(bindEndpoint);
    }
    else if (runtime.error == MapRuntimeInitError::ZoneRegistryFailed)
    {
        detail = "zones has duplicate concrete zone id " + std::to_string(runtime.zoneRegistry.zoneId);
    }
    else if (runtime.error == MapRuntimeInitError::ZoneEntrancesFailed)
    {
        detail = "zone_entrances could not be loaded";
    }
    else if (runtime.error == MapRuntimeInitError::ZoneEntranceRegistryFailed)
    {
        detail = "zone_entrances has duplicate entrance id " + std::to_string(runtime.zoneEntranceRegistry.entranceId);
    }
    else if (runtime.error == MapRuntimeInitError::SeamlessBoundariesFailed)
    {
        detail = "seamless_zone_change_bounds could not be loaded";
    }
    else if (runtime.error == MapRuntimeInitError::ZoneLinesFailed)
    {
        detail = "zone_lines could not be loaded";
    }
    else if (runtime.error == MapRuntimeInitError::ScriptActorsFailed)
    {
        detail = "actor_spawn_locations could not be loaded";
    }
    else if (runtime.error == MapRuntimeInitError::ScriptActorLookupFailed)
    {
        detail = "actor_spawn_locations has duplicate script actor id " + std::to_string(runtime.scriptActorLookup.actorId);
    }
    else if (runtime.error == MapRuntimeInitError::StaticActorsFailed)
    {
        detail = runtime.staticActors.has_value()
                     ? "static actor catalog could not be loaded"
                     : "static actor catalog path is required";
    }
    else if (runtime.error == MapRuntimeInitError::LevelGrowthFailed)
    {
        detail = runtime.levelGrowth.has_value()
                     ? "exp_level_growth contains invalid growth rows"
                     : "exp_level_growth could not be loaded";
    }
    else
    {
        detail = "zones did not assign zones to " + bahamut::FormatZoneEndpoint(bindEndpoint);
    }

    ShowErrorFmt("map init failed: {}", detail);
}

} // namespace

struct MapEngine::Impl
{
    // Declared first: shutdown saves and runtime/Lua destruction retain the
    // operation connection and its lock until every service-owned object is gone.
    std::unique_ptr<db::MapWriterOwnership> writerOwnership;
    MapConfig                               config;
    std::shared_ptr<const MapStaticData>    staticData;

    std::optional<MapRuntimeInit> dbInit;

    std::unique_ptr<bahamut::lua::LuaHost> luaHost;
    std::unique_ptr<LuaHostMapRuntime>     luaRuntime;

    std::unique_ptr<MapRuntime> runtime;
    std::uint64_t               lastRuntimeUpdateMillis       = 0;
    std::uint64_t               lastPassiveRecoveryMillis     = 0;
    std::uint64_t               lastPassiveTpDecayMillis      = 0;
    std::uint64_t               lastPositionPersistenceMillis = 0;
    std::array<bool, 3>         pendingGameplayPolls{};
    std::uint64_t               luaHotReloadPollCount = 0;

    std::filesystem::path     scriptsRootOverride;
    std::filesystem::path     guildlevePlacementsRootOverride;
    std::function<bool()>     shutdownRequested;
    std::chrono::milliseconds writerRenewalInterval{ 0 };

    Impl(MapConfig configIn, std::shared_ptr<const MapStaticData> staticDataIn)
    : config(std::move(configIn))
    , staticData(std::move(staticDataIn))
    {
    }

    [[nodiscard]] std::optional<bahamut::ipc::Ipp> RoutingIdentity() const
    {
        const auto ip = bahamut::ipc::ParseIp(config.descriptor.defaultEndpoint.address);
        if (!ip || config.descriptor.defaultEndpoint.port == 0)
        {
            return std::nullopt;
        }
        return bahamut::ipc::Ipp(*ip, config.descriptor.defaultEndpoint.port);
    }

    [[nodiscard]] bool AcquireWriter()
    {
        const auto identity = RoutingIdentity();
        if (config.descriptor.kind != bahamut::ServiceKind::Map || !identity ||
            !db::ValidateConnectionSettings())
        {
            ShowErrorFmt("Map writer requires a numeric logical Map endpoint and valid database settings");
            return false;
        }
        auto&      database = db::GetDatabase();
        const auto status   = database.AcquireMapWriter(identity->ToString());
        if (!status.Succeeded())
        {
            ShowErrorFmt("Map database writer startup refused: {}", status.message);
            return false;
        }
        writerOwnership = std::make_unique<db::MapWriterOwnership>(database);
        return true;
    }

    // Trusts use ids from kTrustActorIdFirst up, so a persistent character in that
    // range would share an id with a trust. Only logs; the operator removes the row.
    void CheckTrustIdRange()
    {
        auto rows = db::PreparedStmt("SELECT MAX(id) AS max_id FROM chara");
        if (!rows || !rows->Next())
        {
            ShowErrorFmt("trust id range check: the chara query failed");
            return;
        }
        if (!rows->IsNull("max_id") && rows->Get<std::uint64_t>("max_id") >= kTrustActorIdFirst)
        {
            ShowErrorFmt(
                "trust id range check: chara id {} is inside the reserved trust id range {}-{}",
                rows->Get<std::uint64_t>("max_id"),
                kTrustActorIdFirst,
                kTrustActorIdLast);
        }
    }

    void InitializeRuntimeCadence(std::uint64_t nowMillis)
    {
        lastRuntimeUpdateMillis       = nowMillis;
        lastPassiveRecoveryMillis     = nowMillis;
        lastPassiveTpDecayMillis      = nowMillis;
        lastPositionPersistenceMillis = nowMillis;
    }

    void PollRuntime(std::uint64_t nowMillis)
    {
        const MapRuntime::OperationScope operation(*runtime);
        if (AdvanceRecoveryInterval(nowMillis, lastPassiveRecoveryMillis, kNaturalRecoveryIntervalMs))
        {
            runtime->TickPassiveRegen(nowMillis);
        }
        if (AdvanceRecoveryInterval(nowMillis, lastPassiveTpDecayMillis, kPassiveTpDecayIntervalMs))
        {
            runtime->TickPassiveTpDecay(nowMillis);
        }

        if (nowMillis < lastRuntimeUpdateMillis ||
            nowMillis - lastRuntimeUpdateMillis < kRuntimeUpdateIntervalMs)
        {
            runtime->TickEventCoroutines(nowMillis);
            return;
        }

        runtime->TickStatusEffects(nowMillis);
        runtime->TickWorld(nowMillis);
        runtime->TickRestedExperience(nowMillis);
        runtime->TickMobMaintenance(nowMillis);
        runtime->TickPlayerKO(nowMillis);
        runtime->TickGuildleveTrackerRefresh(nowMillis);
        runtime->TickTrusts(nowMillis);
        runtime->Social().TickPartyMapMarkers(nowMillis);
        runtime->TickInventoryReload();
        runtime->TickEventCoroutines(nowMillis);
        runtime->TickOnUpdate(nowMillis);
        runtime->TickContentUpdate(nowMillis);
        RunCppModuleTick(*runtime, nowMillis);

        if (nowMillis - lastPositionPersistenceMillis >=
            kPositionPersistenceIntervalMs)
        {
            const MapPositionFlushResult positionFlush =
                runtime->Movement().FlushDirtyPositions();
            if (!positionFlush.Succeeded())
            {
                ShowWarningFmt(
                    "position persistence: periodic flush failed: {}",
                    positionFlush.dbStatus.message);
            }
            lastPositionPersistenceMillis = nowMillis;
        }

        lastRuntimeUpdateMillis = nowMillis;
    }

    void PollCombat(std::uint64_t nowMillis)
    {
        const MapRuntime::OperationScope operation(*runtime);
        runtime->TickCombat(nowMillis);
    }

    void PollLuaHotReload()
    {
        const MapRuntime::OperationScope operation(*runtime);
        ++luaHotReloadPollCount;
        static_cast<void>(luaHost->Tick());
    }

    MapGameplayPollResult DispatchGameplayPoll(MapGameplayPollKind kind, std::uint64_t nowMillis, IpcClient& ipcClient)
    {
        const auto index = static_cast<std::size_t>(kind);
        if (!runtime || index >= pendingGameplayPolls.size() ||
            (kind == MapGameplayPollKind::LuaHotReload && !luaHost))
        {
            return {};
        }
        switch (kind)
        {
            case MapGameplayPollKind::Combat:
                PollCombat(nowMillis);
                break;
            case MapGameplayPollKind::Runtime:
                PollRuntime(nowMillis);
                break;
            case MapGameplayPollKind::LuaHotReload:
                PollLuaHotReload();
                break;
        }
        pendingGameplayPolls[index] = false;
        if (kind != MapGameplayPollKind::LuaHotReload)
        {
            const MapRuntime::OperationScope operation(*runtime);
            ipcClient.PushPendingSends();
        }
        return { MapGameplayPollResultCode::Executed, static_cast<std::uint8_t>(1U << index) };
    }

    MapGameplayPollResult Poll(MapGameplayPollKind kind, std::uint64_t nowMillis, IpcClient& ipcClient)
    {
        const auto index = static_cast<std::size_t>(kind);
        if (index >= pendingGameplayPolls.size())
        {
            return {};
        }
        if (ipcClient.PollsHeld())
        {
            pendingGameplayPolls[index] = true;
            return { MapGameplayPollResultCode::Deferred, 0 };
        }
        return DispatchGameplayPoll(kind, nowMillis, ipcClient);
    }

    MapGameplayPollResult ResumeGameplayTurn(std::uint64_t nowMillis, IpcClient& ipcClient)
    {
        MapGameplayPollResult result;
        ipcClient.ResumeGameplayTurn([&]()
                                     {
                                         for (const auto kind : { MapGameplayPollKind::Combat, MapGameplayPollKind::Runtime, MapGameplayPollKind::LuaHotReload })
                                         {
                                             if (!ipcClient.GameplayResuming())
                                             {
                                                 break;
                                             }
                                             if (pendingGameplayPolls[static_cast<std::size_t>(kind)])
                                             {
                                                 const auto polled = DispatchGameplayPoll(kind, nowMillis, ipcClient);
                                                 result.dispatchedKinds |= polled.dispatchedKinds;
                                                 if (polled.resultCode == MapGameplayPollResultCode::Executed)
                                                 {
                                                     result.resultCode = polled.resultCode;
                                                 }
                                             }
                                         }
                                     });
        return result;
    }

    [[nodiscard]] int InitProduction()
    {
        // Runtime teardown calls its Lua adapter; preserve dependency order when
        // Run replaces an earlier simulation while holding the acquired writer.
        runtime.reset();
        luaRuntime.reset();
        luaHost.reset();
        dbInit.reset();

        ZoneEndpoint bindEndpoint{
            std::string(config.descriptor.defaultEndpoint.address),
            config.descriptor.defaultEndpoint.port
        };

        const std::filesystem::path staticActorsPath =
            config.staticActorsPath.value_or(std::filesystem::path{});

        dbInit = InitMapRuntime(
            bindEndpoint,
            staticActorsPath,
            MapRuntimeInitOptions{
                .requireEndpointZoneOwnership = true });
        MapRuntimeInit& init = *dbInit;

        if (!init.Succeeded())
        {
            logMapRuntimeInitFailure(init, bindEndpoint);
            return 1;
        }

        ShowInfoFmt("database: ready: {}", db::FormatConnectionLogTarget());

        if (!init.serverVersion.empty())
        {
            ShowInfoFmt("database: server version {}", init.serverVersion);
        }
        if (!init.clientVersion.empty())
        {
            ShowInfoFmt("database: client version {}", init.clientVersion);
        }

        if (init.zoneOwnershipLoad.ownership.has_value())
        {
            ShowInfoFmt(
                "zone registry: {} owned row(s) for {}",
                init.zoneOwnershipLoad.ownership->ZoneIds().size(),
                bahamut::FormatZoneEndpoint(init.zoneOwnershipLoad.ownership->BindEndpoint()));
        }
        ShowInfoFmt("zone registry: {} concrete zone(s)", init.zoneDefinitions.zones.size());
        ShowInfoFmt("zone registry: {} zone(s) registered", init.zoneRegistry.registry->ZoneCount());
        ShowInfoFmt("zone registry: {} zone entrance(s)", init.zoneEntranceRegistry.registry->EntranceCount());
        ShowInfoFmt("zone registry: {} seamless boundary row(s)", init.seamlessBoundaryRegistry.registry->BoundaryCount());
        ShowInfoFmt("zone registry: {} zone line row(s)", init.zoneLineRegistry.registry->LineCount());
        ShowInfoFmt("zone registry: {} script actor(s)", init.scriptActorLookup.lookup.ActorCount());
        if (init.staticActors.has_value() && init.staticActors->Succeeded())
        {
            ShowInfoFmt(
                "zone registry: static actor catalog {} actor(s)",
                init.staticActors->actors.Entries().size());
        }

        return FinalizeProduction(init, *init.zoneRegistry.registry);
    }

    [[nodiscard]] int FinalizeProduction(
        MapRuntimeInit&     init,
        const ZoneRegistry& zoneRegistry)
    {
        const std::filesystem::path scriptsRoot = scriptsRootOverride.empty()
                                                      ? resolveMapScriptsRoot()
                                                      : scriptsRootOverride;

        const bool reuseStaticData = staticData && scriptsRootOverride.empty() &&
                                     guildlevePlacementsRootOverride.empty();
        const auto data            = reuseStaticData
                                         ? staticData
                                         : LoadMapStaticData(
                                               zoneRegistry,
                                               init.zonePrivateAreas.privateAreas,
                                               *init.aetheryteSpawnRegistry.registry,
                                               guildlevePlacementsRootOverride.empty()
                                                   ? std::filesystem::path("data/guildleves")
                                                   : guildlevePlacementsRootOverride);
        if (!data)
        {
            return 1;
        }

        std::vector<MapContentBattleSpawnPoint> mobSpawnPointsRows;
        if (reuseStaticData)
        {
            // Resolve current private-area mapping and growth validation per runtime.
            QueryMobSpawnPoints catalogRepository{ data->population };
            auto                catalogResult = catalogRepository.GetMobSpawnPoints(init.zonePrivateAreas.privateAreas);
            if (!catalogResult.Succeeded())
            {
                ShowErrorFmt("gamedata: scripted population failed: {}", catalogResult.dbStatus.message);
                return 1;
            }
            mobSpawnPointsRows = std::move(catalogResult.spawnPoints);
        }
        else
        {
            const auto spawnPoints = data->mobSpawnPoints.SpawnPoints();
            mobSpawnPointsRows.assign(spawnPoints.begin(), spawnPoints.end());
        }
        auto        items           = data->items;
        auto        guildleves      = data->guildleves;
        auto        localGuildleves = data->localGuildleves;
        auto        recipes         = data->recipes;
        const auto& population      = data->population;

        luaHost = std::make_unique<bahamut::lua::LuaHost>(scriptsRoot);
        bahamut::settings::Publish(luaHost->RawState());
        const ContentModuleLoadOutcome modules = LoadMapContentModules(*luaHost, scriptsRoot);
        if (!modules.failed.empty())
        {
            ShowErrorFmt("content modules: startup refused: {}", modules.failed.front());
            return 1;
        }
        const lua::LuaHostStatus shopStock = ValidateShopStock(*luaHost);
        if (!luaHost->StartupSucceeded() || !shopStock.Succeeded())
        {
            ShowErrorFmt("gamedata: normal Lua stock startup failed: {}", shopStock.message);
            return 1;
        }
        const lua::LuaHostStatus gcStock = ValidateGcSealShopStock(*luaHost);
        if (!luaHost->StartupSucceeded() || !gcStock.Succeeded())
        {
            ShowErrorFmt("gamedata: GC Lua stock startup failed: {}", gcStock.message);
            return 1;
        }
        const lua::LuaHostStatus mobBehaviors = ValidateMobBehaviors(*luaHost, population.pools);
        if (!luaHost->StartupSucceeded() || !mobBehaviors.Succeeded())
        {
            ShowErrorFmt("gamedata: mob behavior startup failed: {}", mobBehaviors.message);
            return 1;
        }

        const ActivityCatalogResult activityCatalogs = data->gathering && data->fishing
                                                           ? ActivityCatalogResult{ data->gathering, data->fishing, {} }
                                                           : LoadActivityCatalogs();
        if (!activityCatalogs.Succeeded())
        {
            ShowErrorFmt("gamedata: activity catalog load failed: {}", activityCatalogs.message);
            return 1;
        }
        ShowInfoFmt(
            "gamedata: gathering catalog loaded: points={}, usable={}",
            activityCatalogs.gathering->Points().size(),
            activityCatalogs.gathering->UsablePoints(*activityCatalogs.fishing).size());
        ShowInfoFmt(
            "gamedata: fishing catalog loaded: areas={}, pools={}, entries={}",
            activityCatalogs.fishing->Areas().size(),
            activityCatalogs.fishing->Pools().size(),
            activityCatalogs.fishing->Entries().size());

        QueryGatheringActorClasses  gatheringActorClassesQuery;
        GatheringActorClassesResult gatheringActorClasses =
            gatheringActorClassesQuery.GetActorClasses();
        if (!gatheringActorClasses.Succeeded())
        {
            ShowErrorFmt(
                "gamedata: gathering actor class query failed: {}",
                gatheringActorClasses.dbStatus.message);
            return 1;
        }

        QueryBattleNpcAppearances  appearanceRepository;
        BattleNpcAppearancesResult appearanceResult =
            appearanceRepository.GetBattleNpcAppearances();
        if (!appearanceResult.Succeeded())
        {
            ShowErrorFmt(
                "gamedata: actor_class_graphic query failed: {}",
                appearanceResult.dbStatus.message);
            return 1;
        }
        GatheringActorSpawnResult gatheringActorSpawn = BuildGatheringActorSpawn(
            *activityCatalogs.gathering,
            *activityCatalogs.fishing,
            zoneRegistry,
            init.scriptActorLookup.lookup,
            gatheringActorClasses,
            appearanceResult.entries);
        if (!gatheringActorSpawn.Succeeded())
        {
            ShowErrorFmt(
                "gamedata: gathering actor spawn projection failed for point {}: {}",
                gatheringActorSpawn.pointId,
                GatheringActorSpawnErrorName(gatheringActorSpawn.error));
            return 1;
        }

        // The startup lookup already owns every public script actor id.
        std::vector<ScriptActorSpawnDefinition> occupiedActors = gatheringActorSpawn.spawnDefinitions;
        for (const auto& entry : init.scriptActorLookup.lookup.Entries())
        {
            ScriptActorSpawnDefinition actor;
            actor.actorId = entry.actorId;
            occupiedActors.push_back(std::move(actor));
        }
        const auto cofferAppearance = std::find_if(appearanceResult.entries.begin(), appearanceResult.entries.end(), [](const auto& entry)
                                                   {
                                                       return entry.actorClassId == data::kOpenWorldCofferActorClassId;
                                                   });

        std::vector<ScriptActorSpawnDefinition> cofferActors;
        if (std::any_of(data->openWorldCoffers.begin(), data->openWorldCoffers.end(), [&](const auto& coffer)
                        {
                            return zoneRegistry.GetZone(coffer.zoneId) != nullptr;
                        }))
        {
            if (cofferAppearance == appearanceResult.entries.end())
            {
                ShowErrorFmt("gamedata: missing coffer appearance");
                return 1;
            }
            try
            {
                const auto conditions = ParseActorEventConditions(data->population.actorClasses.at(data::kOpenWorldCofferActorClassId).eventConditions);
                if (!conditions)
                {
                    ShowErrorFmt("gamedata: invalid coffer event conditions");
                    return 1;
                }
                cofferActors = data::BuildOpenWorldCofferActors(data->openWorldCoffers, zoneRegistry, occupiedActors, cofferAppearance->appearance, *conditions);
            }
            catch (const std::exception& error)
            {
                ShowErrorFmt("gamedata: coffer projection failed: {}", error.what());
                return 1;
            }
        }

        // Missing actors after EventStart leave the client event-locked.
        std::vector<MapLuaStaticActorEntry> scriptActorEntries =
            BuildMapLuaScriptActorEntries(init.scriptActorLookup.lookup);
        for (const auto& actor : cofferActors)
        {
            MapLuaStaticActorEntry entry;
            entry.isOpenWorldCoffer = true;
            entry.actorId           = actor.actorId;
            entry.actorName         = actor.uniqueId;
            entry.actorClassId      = actor.actorClassId;
            entry.classPath         = actor.classPath;
            entry.className         = actor.className;
            const auto coffer       = std::find_if(
                data->openWorldCoffers.begin(),
                data->openWorldCoffers.end(),
                [&](const auto& definition)
                {
                    return actor.uniqueId == "coffer_" + definition.id;
                });
            if (coffer == data->openWorldCoffers.end())
            {
                ShowErrorFmt("gamedata: coffer {} has no definition", actor.uniqueId);
                return 1;
            }
            entry.openWorldCofferKeyItemId = coffer->keyItemId;
            scriptActorEntries.push_back(std::move(entry));
        }
        scriptActorEntries.insert(
            scriptActorEntries.end(),
            std::make_move_iterator(gatheringActorSpawn.scriptActors.begin()),
            std::make_move_iterator(gatheringActorSpawn.scriptActors.end()));

        std::vector<MapLuaStaticActorEntry> privateAreaHandoffs =
            MakePrivateAreaHandoffScriptActors();
        scriptActorEntries.insert(
            scriptActorEntries.end(),
            std::make_move_iterator(privateAreaHandoffs.begin()),
            std::make_move_iterator(privateAreaHandoffs.end()));

        std::vector<MapLuaStaticActorEntry> staticActorEntries =
            BuildMapLuaStaticActorEntries(init.staticActors->actors);

        std::vector<std::int32_t> zoneEntranceDefaults = MakeZoneEntranceDefaultsFromRegistry(
            *init.zoneEntranceRegistry.registry);

        try
        {
            luaRuntime = std::make_unique<LuaHostMapRuntime>(
                *luaHost,
                std::move(staticActorEntries),
                std::move(scriptActorEntries),
                std::move(items),
                makeMapLuaZonesFromRegistry(zoneRegistry),
                std::move(zoneEntranceDefaults),
                mobSpawnPointsRows,
                std::move(guildleves),
                std::move(recipes),
                activityCatalogs.gathering,
                activityCatalogs.fishing,
                std::move(gatheringActorSpawn.bindings),
                std::move(localGuildleves));
        }
        catch (const std::exception& error)
        {
            // Rethrow so callers that recover from a refused script root keep their contract.
            ShowErrorFmt("gamedata: Lua runtime startup failed: {}", error.what());
            throw;
        }
        runtime = std::make_unique<MapRuntime>(
            zoneRegistry,
            *luaRuntime,
            *init.zoneEntranceRegistry.registry);
        // Initialize-only init is a simulation without service input.
        // Run acquires the writer and reconstructs this runtime before opening IPC.
        if (writerOwnership != nullptr)
        {
            // The 5 s renewal tick refreshes this flag; egress reads it without a query.
            runtime->ConfigureAdmissionBarrier([]
                                               {
                                                   return db::GetDatabase().MapWriterOwned();
                                               });
            runtime->EnableCharacterSessionOwnership();
        }
        if (init.levelGrowth.has_value())
        {
            runtime->SetLevelGrowth(*init.levelGrowth);
        }
        runtime->SetMobSpawnPoints(MobSpawnPoints(std::move(mobSpawnPointsRows)));
        runtime->EnableAchievementLookup();
        ShowInfoFmt("lua: production runtime enabled: scriptsRoot={}", scriptsRoot.string());

        GmCommandRegistryLoadResult gmCommandsLoad = runtime->LoadGmCommands(*luaHost);
        if (!gmCommandsLoad.succeeded)
        {
            ShowErrorFmt("gm commands: load failed: {}", gmCommandsLoad.error);
            return 1;
        }
        runtime->Movement().SetSeamlessBoundaryRegistry(*init.seamlessBoundaryRegistry.registry);
        runtime->SetBattleObjectCollisions(LoadBattleObjectCollisions());
        runtime->Movement().SetZoneLineRegistry(*init.zoneLineRegistry.registry);
        // Retainer bells require the successfully built script-actor lookup.
        if (init.scriptActorLookup.Succeeded())
        {
            runtime->SetRetainerRuntime(init.scriptActorLookup.lookup);
            ShowInfoFmt(
                "retainer: bell lookup wired: actors={}",
                init.scriptActorLookup.lookup.ActorCount());
        }
        if (init.zonePrivateAreaRegistry.registry.has_value())
        {
            runtime->SetZonePrivateAreaRegistry(*init.zonePrivateAreaRegistry.registry);
        }
        if (init.regionWeatherPoolRegistry.registry.has_value())
        {
            runtime->SetRegionWeatherPools(
                std::move(*init.regionWeatherPoolRegistry.registry));
            ShowInfoFmt("gamedata: region_weather_pool loaded: regions={}", runtime->RegionWeatherPools().Size());
        }
        if (init.aetheryteSpawnRegistry.registry.has_value())
        {
            runtime->SetAetheryteSpawns(
                std::move(*init.aetheryteSpawnRegistry.registry));
            ShowInfoFmt("gamedata: aetheryte_spawns loaded: spawns={}", runtime->AetheryteSpawns().Size());
        }
        std::unordered_map<std::uint32_t, CharacterAppearance> appearances;
        appearances.reserve(appearanceResult.entries.size());
        for (MapBattleNpcAppearanceEntry& entry : appearanceResult.entries)
        {
            appearances.insert_or_assign(
                entry.actorClassId, std::move(entry.appearance));
        }
        ShowInfoFmt("gamedata: actor_class_graphic loaded: actors={}", appearances.size());

        QueryAmbientMobs  ambientRepository{ population };
        AmbientMobsResult ambientRows = ambientRepository.GetAmbientMobRows();
        if (!ambientRows.Succeeded())
        {
            ShowErrorFmt("gamedata: ambient mob query failed: {}", ambientRows.dbStatus.message);
            return 1;
        }
        std::vector<AmbientMobSpawn> ambientSpawns =
            BuildAmbientMobSpawns(ambientRows.rows, appearances, zoneRegistry);
        ShowInfoFmt(
            "gamedata: ambient mobs loaded: rows={}, spawned={}",
            ambientRows.rows.size(),
            ambientSpawns.size());
        AmbientMobsResult speciesRows = ambientRepository.GetSpeciesRows();
        if (!speciesRows.Succeeded())
        {
            ShowErrorFmt("gamedata: mob species query failed: {}", speciesRows.dbStatus.message);
            return 1;
        }
        runtime->SetMobSpeciesTemplates(BuildMobSpeciesTemplates(speciesRows.rows, appearances));
        runtime->SetContentMobDrops(population.contentMobDrops);
        QueryMobSkillLists  skillListRepository;
        MobSkillListsResult skillLists =
            skillListRepository.GetMobSkillLists();
        if (!skillLists.Succeeded())
        {
            ShowErrorFmt(
                "gamedata: mob skill-list query failed: {}",
                skillLists.dbStatus.message);
            return 1;
        }
        runtime->SetMobSkillLists(std::move(skillLists.catalog));
        QueryMobSpellLists  spellListRepository;
        MobSpellListsResult spellLists = spellListRepository.GetMobSpellLists();
        if (!spellLists.Succeeded())
        {
            ShowErrorFmt("gamedata: mob spell-list query failed: {}", spellLists.dbStatus.message);
            return 1;
        }
        runtime->SetMobSpellLists(std::move(spellLists.catalog));
        for (const auto& [poolName, pool] : population.pools)
        {
            if (pool.spellListId != 0U && runtime->MobSpellLists().Find(pool.spellListId) == nullptr)
            {
                ShowErrorFmt("gamedata: mob pool {} names unseeded spell list {}", poolName, pool.spellListId);
                return 1;
            }
        }
        if (const std::shared_ptr<const MobBehaviorCatalog> behaviorCatalog = luaRuntime->GetMobBehaviorCatalog(); behaviorCatalog != nullptr)
        {
            const std::string behaviorListError = ValidateMobBehaviorLists(*behaviorCatalog, runtime->MobSkillLists(), runtime->MobSpellLists());
            if (!behaviorListError.empty())
            {
                ShowErrorFmt("gamedata: mob behavior list check failed: {}", behaviorListError);
                return 1;
            }
            ShowInfoFmt("gamedata: mob behaviors loaded: behaviors={}", behaviorCatalog->Behaviors().size());
        }
        StatusEffectCatalogResult statusEffects = LoadStatusEffectCatalog();
        if (!statusEffects.Succeeded())
        {
            ShowErrorFmt(
                "gamedata: status effect query failed: {}",
                statusEffects.dbStatus.message);
            return 1;
        }
        // An empty catalog silently disables every status flag rule.
        if (statusEffects.catalog.Size() == 0U)
        {
            ShowErrorFmt("gamedata: status_effects is empty; refresh the seeded content");
            return 1;
        }
        runtime->SetStatusEffectCatalog(std::move(statusEffects.catalog));
        runtime->SetAmbientMobSlotSelector(
            [generator = std::mt19937(std::random_device{}())](
                std::string_view,
                std::span<const std::uint32_t> candidates) mutable
                -> std::optional<std::uint32_t>
            {
                if (candidates.empty())
                {
                    return std::nullopt;
                }
                std::uniform_int_distribution<std::size_t> pick(0, candidates.size() - 1U);
                return candidates[pick(generator)];
            });
        runtime->SetAmbientMobSpawns(std::move(ambientSpawns));

        runtime->SetBattleNpcAppearances(std::move(appearances));

        try
        {
            const auto loadBattle = [this](auto definitions)
            {
                for (auto& definition : definitions)
                {
                    LoadBattleCommandAoeOverride(*luaHost, definition.battle);
                    runtime->BattleCommands().Register(definition.id, std::move(definition.battle));
                }
            };
            loadBattle(LoadAbilitiesList());
            loadBattle(LoadSpellList());
            loadBattle(LoadWeaponSkillsList());
            loadBattle(LoadMobSkillsList());
            runtime->Inventory().SetGatheringActions(LoadGatheringActionsList());
            runtime->Inventory().SetSynthesisActions(LoadSynthesisActionsList());
            static_cast<void>(LoadParleyActionsList());
            ValidateMobTransitionRows();
            runtime->SetCommandAcquisition(LoadCommandAcquisition());
        }
        catch (const std::exception& error)
        {
            ShowErrorFmt("gamedata: action definitions failed: {}", error.what());
            return 1;
        }
        ShowInfoFmt("gamedata: typed actions loaded: battle={}, identities={}",
                    runtime->BattleCommands().Size(),
                    runtime->Commands().Size());
        runtime->EnableSupportTicketPersistence();

        // Zone-in spawns every owned zone's script actors from this spawn set.
        QueryScriptActors                       scriptActorsQuery;
        std::vector<ScriptActorSpawnDefinition> actorSpawns;
        for (const ZoneDefinition& ownedZone : zoneRegistry.Zones())
        {
            ActorSpawnDefinitionsResult spawnResult =
                scriptActorsQuery.GetActorSpawnDefinitions(zoneRegistry, ownedZone.id);
            if (!spawnResult.Succeeded())
            {
                ShowErrorFmt(
                    "gamedata: actor spawn query failed for zone {}: {}",
                    ownedZone.id,
                    spawnResult.dbStatus.message);
                return 1;
            }

            for (ScriptActorSpawnDefinition& definition : spawnResult.definitions)
            {
                actorSpawns.push_back(std::move(definition));
            }
            for (const ScriptActorSpawnDefinition& definition :
                 gatheringActorSpawn.spawnDefinitions)
            {
                if (definition.zoneId == ownedZone.id)
                {
                    actorSpawns.push_back(definition);
                }
            }
        }
        ShowInfoFmt(
            "gamedata: actor spawn loaded: event_actors={}, gathering_nodes={}, total={}",
            actorSpawns.size() - gatheringActorSpawn.spawnDefinitions.size(),
            gatheringActorSpawn.spawnDefinitions.size(),
            actorSpawns.size());
        runtime->SetForcedInstanceActorSpawn(std::move(actorSpawns));
        runtime->SetOpenWorldCoffers(data->openWorldCoffers, std::move(cofferActors));

        ShowInfoFmt("listener: production runtime composed");
        ShowInfoFmt("zone registry: source database, {} zone(s)", zoneRegistry.ZoneCount());
        return 0;
    }

    [[nodiscard]] int RunIpc()
    {
        if (runtime == nullptr || writerOwnership == nullptr || !runtime->AdmissionBarrierEnabled())
        {
            ShowErrorFmt("listener: requested without a composed runtime, database writer and admission enforcement");
            return 1;
        }

        const std::optional<bahamut::common::IpcEndpointConfig> ipcEndpoint =
            bahamut::common::ReadIpcEndpointConfig();
        if (!ipcEndpoint.has_value())
        {
            return 1;
        }
        const std::string zmqEndpoint = ipcEndpoint->EndpointString();

        // This is the logical zones owner and dealer id, including in Docker.
        // A transport bind override does not change the advertised identity.
        const auto routingIdentity = RoutingIdentity();
        if (!routingIdentity)
        {
            ShowErrorFmt("ipc: invalid logical Map endpoint");
            return 1;
        }
        const bahamut::ipc::Ipp routingIpp = *routingIdentity;

        MapRuntime* runtimePtr = runtime.get();

        const bahamut::common::IpcPolicy policy;
        const auto                       worldIp = bahamut::common::ResolveIpcHostIp(ipcEndpoint->ip);
        if (!worldIp)
        {
            ShowErrorFmt("ipc: World host '{}' does not resolve to an IPv4 address", ipcEndpoint->ip);
            return 1;
        }
        const bahamut::ipc::Ipp  worldIpp(*worldIp, ipcEndpoint->port);
        bahamut::ipc::ZmqService zmqService(policy, "map-ipc-io");
        bahamut::ipc::Channel    channel =
            zmqService.RegisterDealer(zmqEndpoint, routingIpp.RawIpp(), worldIpp);
        if (!zmqService.WaitForOpenEndpoints(std::chrono::milliseconds(2000)))
        {
            ShowErrorFmt("ipc: dealer endpoint unavailable: {}", zmqEndpoint);
            return 1;
        }
        IpcClient ipcClient(*runtimePtr, channel);

        if (luaHost != nullptr)
        {
            // Dispatch caches resolved hooks in every run, so an explicit
            // reload must clear that cache whether or not the watcher runs.
            if (luaRuntime != nullptr)
            {
                luaHost->SetLuaCache(&luaRuntime->Cache());
            }
            if (std::optional<std::string> value = bahamut::common::GetEnv("BAHAMUT_LUA_HOT_RELOAD");
                value.has_value() && *value == "1")
            {
                luaHost->SetSettingsReloadedCallback(&bahamut::map::RefreshProcessSettingsViews);
                luaHost->EnableHotReload(true);
                ShowInfoFmt("lua: hot-reload enabled");
            }
        }

        {
            const MapRuntime::OperationScope operation(*runtimePtr);
            RunCppModuleInit(*runtimePtr);
        }

        InitializeRuntimeCadence(unixMillisecondsNow());

        // MapRuntime stays scheduler-free, and one tick covers every zone owned by this process.
        bahamut::common::Scheduler scheduler;

        bahamut::common::Scheduler::Token pumpIpcToken =
            scheduler.IntervalOnMainThread(kIpcPumpInterval, [this, &ipcClient]()
                                           {
                                               ipcClient.PumpIncoming();
                                               ResumeGameplayTurn(unixMillisecondsNow(), ipcClient);
                                           });

        bahamut::common::Scheduler::Token combatTickToken =
            scheduler.IntervalOnMainThread(kCombatTickInterval, [this, &ipcClient]()
                                           {
                                               static_cast<void>(Poll(MapGameplayPollKind::Combat, unixMillisecondsNow(), ipcClient));
                                           });

        bahamut::common::Scheduler::Token runtimeTickToken =
            scheduler.IntervalOnMainThread(
                kRuntimeTickPollInterval,
                [this, &ipcClient]()
                {
                    static_cast<void>(Poll(MapGameplayPollKind::Runtime, unixMillisecondsNow(), ipcClient));
                });

        bahamut::common::Scheduler::Token luaHotReloadToken;
        if (luaHost != nullptr && luaHost->IsHotReloadEnabled())
        {
            luaHotReloadToken = scheduler.IntervalOnMainThread(
                kLuaHotReloadPollInterval,
                [this, &ipcClient]()
                {
                    static_cast<void>(Poll(MapGameplayPollKind::LuaHotReload, unixMillisecondsNow(), ipcClient));
                });
        }

        // The owner revalidates its database claim on a coarse cadence instead
        // of per statement. A fenced writer cannot save anything, so stop the
        // loop and leave through the normal shutdown path.
        bool       writerFenced = false;
        const auto renewalInterval =
            writerRenewalInterval > std::chrono::milliseconds::zero()
                ? writerRenewalInterval
                : std::chrono::duration_cast<std::chrono::milliseconds>(db::kMapWriterRenewalInterval);
        bahamut::common::Scheduler::Token writerRenewalToken =
            scheduler.IntervalOnMainThread(renewalInterval, [&scheduler, &writerFenced]()
                                           {
                                               if (db::GetDatabase().RenewMapWriter() == db::MapWriterRenewal::Fenced)
                                               {
                                                   ShowErrorFmt("map database writer is fenced, shutting down");
                                                   writerFenced = true;
                                                   scheduler.Stop();
                                               }
                                           });

        bahamut::common::Scheduler::Token shutdownToken =
            scheduler.IntervalOnMainThread(kShutdownPollInterval, [this, &scheduler]()
                                           {
                                               if (bahamut::common::Application::CloseRequested() ||
                                                   (shutdownRequested && shutdownRequested()))
                                               {
                                                   scheduler.Stop();
                                               }
                                           });

        ShowInfoFmt("The map-server is ready to work after {:.2f} seconds...", bahamut::common::Application::SecondsSinceStart());
        scheduler.Run();
        ipcClient.PauseGameplay();

        // A query reconnect can fence the backend between renewal ticks; read
        // its cached fence state rather than issuing SQL during shutdown.
        writerFenced = writerFenced || db::GetDatabase().MapWriterFenced();
        if (writerFenced)
        {
            // Every statement is refused once fenced, so a flush cannot succeed.
            ShowErrorFmt("map database writer was fenced; unsaved runtime state is discarded");
            return 1;
        }

        const MapPositionFlushResult positionFlush = runtime->Movement().FlushDirtyPositions();
        if (!positionFlush.Succeeded())
        {
            ShowErrorFmt(
                "position persistence: shutdown flush failed: {}",
                positionFlush.dbStatus.message);
            return 1;
        }

        return 0;
    }
};

MapEngine::MapEngine(MapConfig config)
: MapEngine(std::move(config), nullptr)
{
}

MapEngine::MapEngine(MapConfig config, std::shared_ptr<const MapStaticData> staticData)
: impl_(std::make_unique<Impl>(std::move(config), std::move(staticData)))
{
}

MapEngine::~MapEngine() = default;

MapRuntime* MapEngine::Runtime() noexcept
{
    return impl_->runtime.get();
}

bahamut::lua::LuaHost* MapEngine::ComposedLuaHost() noexcept
{
    return impl_->luaHost.get();
}

std::span<const MapLuaGuildleveEntry> MapEngine::Guildleves() const noexcept
{
    return impl_->luaRuntime ? impl_->luaRuntime->Guildleves() : std::span<const MapLuaGuildleveEntry>{};
}

void MapEngine::InitializeRuntimeCadence(std::uint64_t nowMillis)
{
    impl_->InitializeRuntimeCadence(nowMillis);
}

void MapEngine::PollRuntime(std::uint64_t nowMillis)
{
    impl_->PollRuntime(nowMillis);
}

MapGameplayPollResult MapEngine::Poll(MapGameplayPollKind kind, std::uint64_t nowMillis, IpcClient& ipcClient)
{
    return impl_->Poll(kind, nowMillis, ipcClient);
}

std::uint64_t MapEngine::LuaHotReloadPollCount() const noexcept
{
    return impl_->luaHotReloadPollCount;
}

void MapEngine::SetScriptsRoot(std::filesystem::path root)
{
    impl_->scriptsRootOverride = std::move(root);
}

void MapEngine::SetGuildlevePlacementsRoot(std::filesystem::path root)
{
    impl_->guildlevePlacementsRootOverride = std::move(root);
}

void MapEngine::SetShutdownRequested(std::function<bool()> requested)
{
    impl_->shutdownRequested = std::move(requested);
}

void MapEngine::SetWriterRenewalInterval(std::chrono::milliseconds interval)
{
    impl_->writerRenewalInterval = interval;
}

MapGameplayPollResult MapEngine::ResumeGameplayTurn(std::uint64_t nowMillis, IpcClient& ipcClient)
{
    return impl_->ResumeGameplayTurn(nowMillis, ipcClient);
}

int MapEngine::Initialize()
{
    return impl_->InitProduction();
}

int MapEngine::Run()
{
    // Initialization loads Lua and constructs runtime objects with callbacks.
    // Acquire before any of them can reach a database operation.
    if (!impl_->AcquireWriter())
    {
        return 1;
    }
    const int initResult = Initialize();
    if (initResult != 0)
    {
        return initResult;
    }
    impl_->CheckTrustIdRange();

    return impl_->RunIpc();
}

} // namespace bahamut::map
