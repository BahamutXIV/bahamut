#pragma once

#include "actor/quest_enpc_registry.h"
#include "director/mob_spawn_points.h"
#include "fishing_catalog.h"
#include "gathering_catalog.h"
#include "lua_command.h"
#include "lua_runtime.h"
#include "map_lua_guildleve_data.h"
#include "map_lua_item_data.h"
#include "map_lua_recipe.h"
#include "map_lua_static_actor.h"

#include "lua/lua_cache.h"
#include "lua/lua_host.h"

#include <map>
#include <span>
#include <utility>
#include <vector>

namespace bahamut::map
{

class MapEngine;
class StaticActors;
class ScriptActorLookup;
class MapLuaHandleResolver;

struct MapLuaZoneEntry
{
    std::uint32_t zoneId   = 0;
    std::uint16_t dayMusic = 0;
    // Child-script layout folder.
    std::string zoneName;
    // Place-name alias for getZoneIdByName.
    std::string placeName;
};

[[nodiscard]] lua::LuaHostStatus ValidateShopStock(lua::LuaHost& host);
[[nodiscard]] lua::LuaHostStatus ValidateGcSealShopStock(lua::LuaHost& host);

class LuaHostMapRuntime final : public IMapLuaRuntime
{
public:
    [[nodiscard]] std::optional<AllSaintsWakeDefinition> AllSaintsWakePolicy() override;
    [[nodiscard]] AllSaintsWakeState                     EvaluateAllSaintsWake(
        std::string_view mode, const AllSaintsWakeClockSample& clock) override;
    void SetAllSaintsWakeHandler(MapLuaAllSaintsWakeHandler     handler,
                                 MapLuaAllSaintsWakeStateSource stateSource) override;
    void PublishAllSaintsWakeState(const AllSaintsWakeState& state) override;
    void SetAllSaintsWakeActors(std::vector<MapLuaStaticActorEntry> actors) override;
    void SetBehestWarpPoints(std::vector<MapLuaStaticActorEntry> points) override;
    explicit LuaHostMapRuntime(lua::LuaHost& host);
    LuaHostMapRuntime(
        lua::LuaHost&       host,
        const StaticActors& staticActors);
    LuaHostMapRuntime(
        lua::LuaHost&            host,
        const StaticActors&      staticActors,
        const ScriptActorLookup& scriptActorLookup);
    LuaHostMapRuntime(
        lua::LuaHost&                       host,
        std::vector<MapLuaStaticActorEntry> staticActors);
    LuaHostMapRuntime(
        lua::LuaHost&                       host,
        std::vector<MapLuaStaticActorEntry> staticActors,
        std::vector<MapLuaStaticActorEntry> scriptActors);
    LuaHostMapRuntime(
        lua::LuaHost&                       host,
        std::vector<MapLuaStaticActorEntry> staticActors,
        std::vector<MapLuaStaticActorEntry> scriptActors,
        std::vector<MapLuaItemEntry>        items);
    LuaHostMapRuntime(
        lua::LuaHost&                       host,
        std::vector<MapLuaStaticActorEntry> staticActors,
        std::vector<MapLuaStaticActorEntry> scriptActors,
        std::vector<MapLuaItemEntry>        items,
        std::vector<MapLuaZoneEntry>        zones);
    // Lowest entrance id by zone id. Zero means no entrance.
    LuaHostMapRuntime(
        lua::LuaHost&                       host,
        std::vector<MapLuaStaticActorEntry> staticActors,
        std::vector<MapLuaStaticActorEntry> scriptActors,
        std::vector<MapLuaItemEntry>        items,
        std::vector<MapLuaZoneEntry>        zones,
        std::vector<std::int32_t>           zoneEntranceDefaults);
    LuaHostMapRuntime(
        lua::LuaHost&                                 host,
        std::vector<MapLuaStaticActorEntry>           staticActors,
        std::vector<MapLuaStaticActorEntry>           scriptActors,
        std::vector<MapLuaItemEntry>                  items,
        std::vector<MapLuaZoneEntry>                  zones,
        std::vector<std::int32_t>                     zoneEntranceDefaults,
        std::vector<MapContentBattleSpawnPoint>       mobSpawnPoints,
        std::vector<MapLuaGuildleveEntry>             guildleves                  = {},
        std::vector<MapLuaRecipeEntry>                recipes                     = {},
        std::shared_ptr<const GatheringCatalog>       gatheringCatalog            = {},
        std::shared_ptr<const FishingCatalog>         fishingCatalog              = {},
        std::vector<MapLuaGatheringPointActorBinding> gatheringPointActorBindings = {},
        std::vector<MapLuaLocalGuildleveEntry>        localGuildleves             = {});

    [[nodiscard]] std::optional<MapLuaResourceMedicineDefinition>  FindResourceMedicineData(std::uint32_t itemId) const override;
    [[nodiscard]] std::optional<MapLuaTonicMedicineDefinition>     FindTonicMedicineData(std::uint32_t itemId) const override;
    [[nodiscard]] std::optional<MapLuaHarmfulMedicineDefinition>   FindHarmfulMedicineData(std::uint32_t itemId) const override;
    [[nodiscard]] std::optional<MapLuaCleanseMedicineDefinition>   FindCleanseMedicineData(std::uint32_t itemId) const override;
    [[nodiscard]] std::optional<MapLuaProtectMedicineDefinition>   FindProtectMedicineData(std::uint32_t itemId) const override;
    [[nodiscard]] std::optional<MapLuaAttributeMedicineDefinition> FindAttributeMedicineData(std::uint32_t itemId) const override;
    [[nodiscard]] std::optional<MapLuaFoodDefinition>              FindFoodData(std::uint32_t itemId) const override;

    [[nodiscard]] MapLuaRuntimeStatus CallPlayerHook(
        MapLuaHookKind   hook,
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName) override;

    [[nodiscard]] MapLuaRuntimeStatus CallEventStartedHook(
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName) override;

    [[nodiscard]] MapLuaRuntimeStatus CallEventUpdateHook(
        MapSession&                                  session,
        std::uint32_t                                zoneId,
        std::string_view                             zoneName,
        std::span<const MapLuaRuntimeActionArgument> arguments) override;

    void                                                     SetPlayersInWorld(std::vector<MapLuaPlayerInWorldEntry> players) override;
    void                                                     SetPlayerReadinessSources(const MapSessionContainer* sessions, const PlayerRegistry* players) override;
    void                                                     ReleasePlayerReadinessSources(const MapSessionContainer* sessions, const PlayerRegistry* players) override;
    void                                                     SetStatusEffectCatalogSource(const StatusEffectCatalog* catalog) override;
    void                                                     SetCraftInventoryBatchHandler(MapLuaCraftInventoryBatchHandler handler) override;
    void                                                     SetSynthesisSessionHandler(MapLuaSynthesisSessionHandler handler) override;
    void                                                     SetResourceMedicineHandler(MapLuaResourceMedicineHandler handler) override;
    void                                                     SetMateriaConversionHandler(MapLuaMateriaConversionHandler handler) override;
    void                                                     SetMateriaMeldHandler(MapLuaMateriaMeldHandler handler) override;
    void                                                     SetArmoireHandler(MapLuaArmoireHandler handler) override;
    void                                                     SetBazaarPurchaseHandler(MapLuaBazaarPurchaseHandler handler) override;
    void                                                     SetChocoboIssuanceHandler(MapLuaChocoboIssuanceHandler handler) override;
    void                                                     SetGrandCompanyPromotionHandler(MapLuaGrandCompanyPromotionHandler handler) override;
    void                                                     SetGrandCompanySupplyHandler(MapLuaGrandCompanySupplyHandler handler) override;
    void                                                     SetGrandCompanyEnlistmentHandler(MapLuaGrandCompanyEnlistmentHandler handler) override;
    void                                                     SetDolMethodHandler(MapLuaDolMethodHandler handler) override;
    void                                                     SetGuildleveRewardHandler(MapLuaGuildleveRewardHandler handler) override;
    void                                                     SetGuildleveInteractionHandler(MapLuaGuildleveInteractionHandler handler) override;
    void                                                     SetBehestHandler(MapLuaBehestHandler handler) override;
    [[nodiscard]] std::shared_ptr<const GatheringCatalog>    GetGatheringCatalog() const override;
    [[nodiscard]] std::shared_ptr<const FishingCatalog>      GetFishingCatalog() const override;
    void                                                     SetAirshipHandler(MapLuaAirshipHandler handler) override;
    [[nodiscard]] std::uint32_t                              AirshipSceneDirectorActorId() const override;
    [[nodiscard]] std::shared_ptr<const AirshipCatalog>      GetAirshipCatalog() const override;
    [[nodiscard]] std::shared_ptr<const FerryCatalog>        GetFerryCatalog() const override;
    [[nodiscard]] std::shared_ptr<const ApproachDoorCatalog> GetApproachDoorCatalog() const override;
    [[nodiscard]] std::shared_ptr<const MobBehaviorCatalog>  GetMobBehaviorCatalog() const override;
    [[nodiscard]] std::span<const MapLuaGatheringPointActorBinding>
    GatheringPointActorBindings() const override;

    [[nodiscard]] MapLuaRuntimeStatus RefreshQuestEnpcs(
        MapSession& session) override;

    [[nodiscard]] MapLuaRuntimeStatus CallActorSpawnHooks(
        MapSession&                    session,
        std::uint32_t                  zoneId,
        std::string_view               zoneName,
        std::span<const std::uint32_t> actorIds) override;

    void SettleDeferredCommands(MapSession& session, bool actionsApplied) override;

    [[nodiscard]] std::uint64_t CompanyShopActorSource(
        const MapSession& session,
        std::uint32_t     eventOwner) const override;

    [[nodiscard]] std::uint32_t FindWorldScriptActorId(
        std::uint32_t    zoneId,
        std::string_view uniqueId,
        std::string_view privateAreaName = {},
        std::uint32_t    privateAreaType = 0) const override;

    [[nodiscard]] std::vector<std::uint32_t> FindStreamedScriptActorIds(
        std::span<const std::uint32_t> streamedActorIds,
        std::string_view               uniqueId,
        std::string_view               privateAreaName = {},
        std::uint32_t                  privateAreaType = 0) const override;

    [[nodiscard]] std::optional<PlayerEquipmentBonuses> CalculateEquipmentBonuses(
        const CharacterCore& character) override;

    [[nodiscard]] std::optional<MapLuaItemEntry> FindItemData(
        std::uint32_t itemId) const override;

    [[nodiscard]] MapLuaContentDeclaration ContentDeclaration(std::string_view areaName) const override;

    [[nodiscard]] std::vector<MapLuaLocalGuildleveEntry> LocalGuildleveDefinitions() const override;

    [[nodiscard]] std::optional<MapLuaGuildleveDefinition> FindGuildleveDefinition(
        std::uint16_t guildleveId) const override;

    [[nodiscard]] MapLuaRuntimeStatus CallContentHook(
        const MapSession& session,
        std::uint32_t     zoneId,
        std::string_view  zoneName,
        std::uint32_t     contentAreaId,
        std::string_view  functionName) override;

    [[nodiscard]] MapLuaRuntimeStatus ResumeEventCoroutine(
        MapSession&                                  session,
        std::uint32_t                                zoneId,
        std::string_view                             zoneName,
        std::uint64_t                                coroutineId,
        std::span<const MapLuaRuntimeActionArgument> arguments) override;

    void ReleaseCoroutine(std::uint64_t coroutineId) override;

    [[nodiscard]] MapLuaRuntimeStatus ReloadScriptFile(
        std::string_view scriptPath) override;

    [[nodiscard]] MapLuaRuntimeStatus CallQuestHookById(
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName,
        std::uint32_t    questId,
        std::string_view functionName,
        bool             optional = true,
        bool             settled  = false) override;

    [[nodiscard]] MapLuaRuntimeStatus CallQuestKillHookById(
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName,
        std::uint32_t    questId,
        std::uint32_t    bnpcClassId) override;

    [[nodiscard]] MapLuaRuntimeStatus CallActorHook(
        const MapSession&             session,
        std::uint32_t                 zoneId,
        std::string_view              zoneName,
        const MapLuaStaticActorEntry& actor,
        std::string_view              functionName,
        bool                          optional = false);

    [[nodiscard]] MapLuaRuntimeStatus CallDirectorHook(
        const MapSession& session,
        std::uint32_t     zoneId,
        std::string_view  zoneName,
        std::uint32_t     directorActorId,
        std::string_view  functionName = "main",
        bool              optional     = true) override;

    [[nodiscard]] MapLuaRuntimeStatus FireEffectTick(
        const MapSession&   session,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect) override;

    [[nodiscard]] MapLuaRuntimeStatus FireEffectTick(
        const MobState&     mob,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect) override;

    [[nodiscard]] DamageTakenOutcome RunDamageTakenHook(
        std::uint32_t fullStatusId, const StatusEffect& effect, const DamageTakenHit& hit) override;

    [[nodiscard]] MobModifierOutcome RunMobModifierHook(
        std::uint32_t fullStatusId, const MobState& mob, const StatusEffect& effect, bool gain) override;

    [[nodiscard]] MapLuaRuntimeStatus FireEffectLose(
        const MapSession&   session,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect) override;

    [[nodiscard]] MapLuaRuntimeStatus FireEffectHook(
        const MapSession&   session,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect,
        std::string_view    hookName) override;

    void SetSynthesisActions(std::vector<SynthesisAction> definitions) override
    {
        synthesisActions_ = std::move(definitions);
    }

    [[nodiscard]] MapLuaRuntimeStatus FireGatheringAction(
        const MapSession& session, std::uint32_t zoneId, std::string_view zoneName, const GatheringAction& action) override;

    [[nodiscard]] MapLuaRuntimeStatus FireBattleCommand(
        const MapSession&                 session,
        std::uint32_t                     zoneId,
        std::string_view                  zoneName,
        const BattleCommandRequest&       request,
        const BattleCommandDispatchStats& dispatchStats) override;

    [[nodiscard]] MapLuaRuntimeStatus FireMobBattleCommand(
        const MobState&                   mob,
        std::uint32_t                     zoneId,
        std::string_view                  zoneName,
        const BattleCommandRequest&       request,
        const BattleCommandDispatchStats& dispatchStats) override;

    [[nodiscard]] MapLuaRuntimeStatus FireUpdate(
        std::uint32_t            actorId,
        std::uint32_t            classId,
        std::uint32_t            zoneId,
        std::string_view         zoneName,
        std::string_view         scriptPath,
        const CharacterPosition& position,
        double                   elapsedSeconds) override;

    [[nodiscard]] MapLuaRuntimeStatus CallGmCommand(
        MapSession&                                    session,
        std::uint32_t                                  zoneId,
        std::string_view                               zoneName,
        std::string_view                               scriptPath,
        std::span<const GmCommandArg>                  args,
        const std::optional<MapLuaCurrentTargetEntry>& currentTarget) override;

    [[nodiscard]] LuaCommandQueue& Commands()
    {
        return commands_;
    }

    [[nodiscard]] const QuestEnpcRegistry* QuestEnpcs() const override
    {
        return &enpcRegistry_;
    }

    // Constructor-injected at startup from DB (production) or a fixture
    // (tests); this setter covers callers built with a narrower constructor.
    void SetMobSpawnPoints(MobSpawnPoints catalog)
    {
        mobSpawnPoints_ = std::move(catalog);
    }

    // LuaHost may clear this map-owned hook cache during reload.
    [[nodiscard]] lua::LuaCache& Cache()
    {
        return luaCache_;
    }

    void AddRecipeHistory(std::uint32_t characterId, std::uint32_t recipeId, bool awarded) const;

private:
    friend class MapEngine;

    [[nodiscard]] std::span<const MapLuaGuildleveEntry> Guildleves() const noexcept;

    [[nodiscard]] MapLuaRuntimeStatus CallEventHook(
        MapSession&                                  session,
        std::uint32_t                                zoneId,
        std::string_view                             zoneName,
        std::string_view                             functionName,
        std::span<const MapLuaRuntimeActionArgument> arguments);

    void DrainCommands(MapSession& session);

    [[nodiscard]] std::shared_ptr<MapLuaHandleResolver> MakeHandleResolver(
        const MapSession&                              session,
        std::uint32_t                                  zoneId,
        const std::optional<MapLuaCurrentTargetEntry>& currentTarget   = std::nullopt,
        std::span<const std::int32_t>                  derivedTraitIds = {}) const;
    [[nodiscard]] std::vector<std::uint32_t> ReadRecipeHistory(
        std::uint32_t characterId,
        bool          awarded) const;

    lua::LuaHost&                                               host_;
    MapLuaAllSaintsWakeHandler                                  allSaintsWakeHandler_;
    MapLuaAllSaintsWakeStateSource                              allSaintsWakeStateSource_;
    std::vector<MapLuaStaticActorEntry>                         allSaintsWakeActors_;
    std::vector<MapLuaStaticActorEntry>                         behestWarpPoints_;
    std::vector<MapLuaStaticActorEntry>                         staticActors_;
    std::vector<MapLuaStaticActorEntry>                         scriptActors_;
    std::vector<MapLuaItemEntry>                                items_;
    std::vector<MapLuaZoneEntry>                                zones_;
    std::vector<std::int32_t>                                   zoneEntranceDefaults_;
    MobSpawnPoints                                              mobSpawnPoints_;
    bool                                                        shopRequired_       = false;
    bool                                                        gcSealShopRequired_ = false;
    std::vector<MapLuaGuildleveEntry>                           guildleves_;
    std::vector<MapLuaLocalGuildleveEntry>                      localGuildleves_;
    std::vector<MapLuaRecipeEntry>                              recipes_;
    std::vector<SynthesisAction>                                synthesisActions_{ GetSynthesisActions().begin(), GetSynthesisActions().end() };
    std::shared_ptr<const GatheringCatalog>                     gatheringCatalog_;
    std::shared_ptr<const FishingCatalog>                       fishingCatalog_;
    std::shared_ptr<const AirshipCatalog>                       airshipCatalog_;
    std::shared_ptr<const FerryCatalog>                         ferryCatalog_;
    std::shared_ptr<const ApproachDoorCatalog>                  approachDoorCatalog_;
    std::shared_ptr<const MobBehaviorCatalog>                   mobBehaviors_;
    std::vector<MapLuaGatheringPointActorBinding>               gatheringPointActorBindings_;
    MapLuaCraftInventoryBatchHandler                            craftInventoryBatchHandler_;
    MapLuaSynthesisSessionHandler                               synthesisSessionHandler_;
    MapLuaResourceMedicineHandler                               resourceMedicineHandler_;
    MapLuaMateriaConversionHandler                              materiaConversionHandler_;
    MapLuaMateriaMeldHandler                                    materiaMeldHandler_;
    MapLuaArmoireHandler                                        armoireHandler_;
    MapLuaBazaarPurchaseHandler                                 bazaarPurchaseHandler_;
    MapLuaChocoboIssuanceHandler                                chocoboIssuanceHandler_;
    MapLuaAirshipHandler                                        airshipHandler_;
    MapLuaGrandCompanyPromotionHandler                          grandCompanyPromotionHandler_;
    MapLuaGrandCompanySupplyHandler                             grandCompanySupplyHandler_;
    MapLuaGrandCompanyEnlistmentHandler                         grandCompanyEnlistmentHandler_;
    MapLuaDolMethodHandler                                      dolMethodHandler_;
    MapLuaGuildleveRewardHandler                                guildleveRewardHandler_;
    MapLuaGuildleveInteractionHandler                           guildleveInteractionHandler_;
    MapLuaBehestHandler                                         behestHandler_;
    const MapSessionContainer*                                  readinessSessions_   = nullptr;
    const PlayerRegistry*                                       readinessPlayers_    = nullptr;
    const StatusEffectCatalog*                                  statusEffectCatalog_ = nullptr;
    mutable std::map<std::uint32_t, std::vector<std::uint32_t>> recentRecipes_;
    mutable std::map<std::uint32_t, std::vector<std::uint32_t>> awardedRecipes_;
    // Immutable actor lookup projections.
    std::vector<MapLuaStaticActorEntry>           worldActorEntries_;
    std::vector<lua::LuaCallbackActorLookupEntry> staticActorLookupEntries_;
    std::vector<lua::LuaCallbackActorLookupEntry> worldActorLookupEntries_;
    // SetPlayersInWorld replaces the getPCInWorld snapshot wholesale.
    std::vector<lua::LuaCallbackActorLookupEntry> playerLookupEntries_;
    LuaCommandQueue                               commands_;
    QuestEnpcRegistry                             enpcRegistry_{ MakeStarterQuestEnpcRegistry() };
    lua::LuaCache                                 luaCache_;
};

} // namespace bahamut::map
