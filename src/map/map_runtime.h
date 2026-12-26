#pragma once

#include "actor/actor_status_update.h"
#include "actor/character_session_owner.h"
#include "actor/player_registry.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "actor/status_effect_catalog.h"
#include "actor/updatable_registry.h"
#include "ai/trust/trust_brain.h"
#include "ai/trust/trust_formation.h"
#include "battle/battle_command_registry.h"
#include "battle/battle_displacement.h"
#include "battle/experience_curve.h"
#include "battle/experience_points.h"
#include "battle/melee_spread.h"
#include "battle/raise.h"
#include "data/datasets/zones/mobs/dataset.h"
#include "data/enums/weather.h"
#include "data/open_world_coffers.h"
#include "director/behest.h"
#include "director/mob_spawn_points.h"
#include "environment/region_weather_pool.h"
#include "environment/weather_rotation.h"
#include "gm_command_registry.h"
#include "inventory/item_persistence.h"
#include "inventory/item_use.h"
#include "ipc.h"
#include "lua/lua_runtime.h"
#include "map_packet_processor.h"
#include "map_runtime_inventory_types.h"
#include "map_runtime_results.h"
#include "map_session_container.h"
#include "map_settings.h"
#include "mob/ambient_mob_spawn.h"
#include "mob/loot.h"
#include "mob/mob_behavior.h"
#include "mob/mob_registry.h"
#include "mob/mob_skill_list.h"
#include "mob/mob_spell_list.h"
#include "mob/mob_state_machine.h"
#include "mob/party_loot.h"
#include "navigation/navmesh_loader.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/command_results.h"
#include "protocol/game/s2c/packet_defaults.h"
#include "retainer_meeting.h"
#include "spawn_handler.h"
#include "zone/aetheryte_spawn.h"
#include "zone/zone_entrance.h"
#include "zone/zone_in.h"
#include "zone/zone_in_dispatch.h"
#include "zone/zone_private_area.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

struct ActorSubStat;

} // namespace bahamut::protocol::map

namespace bahamut::map
{

// Bounded visibility retention after a public boundary crossing.
inline constexpr std::uint64_t kSeamlessPeerRetentionMillis = 2000;

struct InventoryOperation;
struct PendingPlayerExperience;
struct MapRuntimeAirshipTestAccess;
struct MapRuntimeMobModifierTestAccess;
struct MapRuntimeTrustEncounterTestAccess;
class MapRuntimeFacades;
class MapRuntimeInventory;
class MapRuntimeMovement;
class MapRuntimeSocial;

// Live content instance slots keyed by parent zone. The slot is packed into
// every actor id the instance spawns. See MakeContentBattleNpcActorId.
using ContentInstanceSlotSet  = std::set<std::uint32_t>;
using ContentInstanceSlotPool = std::unordered_map<std::uint32_t, ContentInstanceSlotSet>;

// See docs/server/player-visibility.md for broadcast scope rules.
struct MapBroadcastScope
{
    std::optional<std::string>   privateArea;
    std::uint32_t                privateAreaType   = 0;
    std::uint64_t                contentInstanceId = 0;
    std::optional<std::uint64_t> contentGroupId;
};

// The scope for traffic visible to every receiver in the public zone.
[[nodiscard]] inline MapBroadcastScope PublicBroadcastScope()
{
    return MapBroadcastScope{};
}

// The scope naming one content instance. Its members carry these stamps from
// the content warp onward.
[[nodiscard]] inline MapBroadcastScope ContentBroadcastScope(
    const MapContentAreaState& area,
    const std::uint64_t        contentGroupId)
{
    // An in-place area shares the public zone: its actors reach every public viewer, not
    // only the duty group.
    if (area.inPlace)
    {
        return PublicBroadcastScope();
    }
    return MapBroadcastScope{ area.areaName,
                              area.privateAreaType,
                              ContentInstanceIdOf(area),
                              contentGroupId };
}

[[nodiscard]] std::uint32_t CurrentSecondsUtc();

void SetLuaActionFailure(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::string                message);

[[nodiscard]] bool FailLuaAction(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::string_view           actionName);

// Class, job, level and gear a trust is built with, applied entirely in memory.
struct TrustLoadout
{
    std::uint8_t               classId = 0; // base class id (the main skill)
    std::uint8_t               jobId   = 0; // 0 = none; otherwise the job of that class
    std::uint8_t               level   = 1; // 1-50
    std::vector<std::uint32_t> gearItemIds; // each item goes to the slot its catalog equip point names
};

// An EXP award saved with an item outcome. save writes both in one transaction.
struct ExperienceItemOutcome
{
    std::span<const InventoryOperation>                                                                        operations;
    bool                                                                                                       crafting        = false;
    bool                                                                                                       guildleveReward = false;
    std::function<CharacterTransactionResult(std::span<const ItemChange>, const CharacterExperienceProgress&)> save;
    // Set by save when the rows already hold this award: nothing is applied or published.
    const bool* replayed = nullptr;
};

class MapRuntime
{
public:
    class OperationScope
    {
    public:
        explicit OperationScope(MapRuntime& runtime)
        : runtime_(runtime)
        , sessionKeys_(runtime.characterSessionOwnershipEnabled_ ? &runtime.characterSessionKeys_ : nullptr)
        {
            ++runtime_.operationDepth_;
        }

        ~OperationScope()
        {
            --runtime_.operationDepth_;
        }

        OperationScope(const OperationScope&)            = delete;
        OperationScope& operator=(const OperationScope&) = delete;

    private:
        MapRuntime&                runtime_;
        ActiveCharacterSessionKeys sessionKeys_;
    };

    // writerOwned reports the cached outcome of the latest Map writer
    // validation. It must not touch the database.
    void ConfigureAdmissionBarrier(std::function<bool()> writerOwned);
    // Writes then check each character's session key against the one this runtime loaded.
    void               EnableCharacterSessionOwnership();
    [[nodiscard]] bool AdmissionBarrierEnabled() const;
    [[nodiscard]] bool AdmissionWriterOwned() const;
    // A session admitted without the barrier holds no grant and exchanges none.
    // A granted session accepts only its current grant.
    [[nodiscard]] bool                                               AuthorizeAdmissionTraffic(std::uint32_t sessionId, const bahamut::ipc::AdmissionStatus& admissionStatus) const;
    [[nodiscard]] std::optional<bahamut::ipc::MapAdmissionChallenge> QueryAdmission(const bahamut::ipc::MapAdmissionQuery& query);
    [[nodiscard]] std::optional<bahamut::ipc::MapAdmissionState>     ConfirmAdmission(const bahamut::ipc::MapAdmissionConfirm& confirm);
    void                                                             ClosePublishedAdmission(const bahamut::ipc::MapAdmissionClosePublished& message);
    // World ended the barrier without admitting: an unused grant is revoked.
    void ReleaseAdmission(const bahamut::ipc::MapAdmissionRelease& message);
    // One state per accepted hold that no session or retained End backs. World
    // answers a hold it no longer backs with a release, so a lost release lapses.
    [[nodiscard]] std::vector<bahamut::ipc::MapAdmissionState> IdleAdmissionHolds() const;

    // This boot's identity, sent in heartbeats so World can drop stale grants.
    [[nodiscard]] const bahamut::ipc::AdmissionId& AdmissionIncarnation() const
    {
        return mapIncarnation_;
    }

    // Grants issued by a World process other than this one are ended: the
    // sessions they backed become normal sessions, and unused grants lapse.
    void ObserveWorldIncarnation(const bahamut::ipc::AdmissionId& incarnation);

    using AmbientMobSlotSelector = std::function<std::optional<std::uint32_t>(
        std::string_view,
        std::span<const std::uint32_t>)>;
    explicit MapRuntime(const ZoneRegistry& zoneRegistry);
    MapRuntime(
        const ZoneRegistry& zoneRegistry,
        IMapLuaRuntime&     luaRuntime);
    MapRuntime(const ZoneRegistry& zoneRegistry, IMapLuaRuntime& luaRuntime, AllSaintsWakeClock clock);
    MapRuntime(
        const ZoneRegistry&         zoneRegistry,
        const ZoneEntranceRegistry& zoneEntranceRegistry);
    MapRuntime(
        const ZoneRegistry&         zoneRegistry,
        IMapLuaRuntime&             luaRuntime,
        const ZoneEntranceRegistry& zoneEntranceRegistry);
    MapRuntime(
        const ZoneRegistry&            zoneRegistry,
        std::unique_ptr<NavmeshLoader> navmeshLoader);
    ~MapRuntime();

    [[nodiscard]] const AllSaintsWakeState&      AllSaintsWake() const noexcept;
    [[nodiscard]] const AllSaintsWakeDefinition& AllSaintsWakePolicy() const noexcept;
    void                                         SetAllSaintsWakeClock(AllSaintsWakeClock clock);
    // The injected draw returns an integer below its exclusive upper bound.
    void SetAllSaintsWakeRandom(std::function<std::uint32_t(std::uint32_t)> random);
    void ReconcileAllSaintsWake();
    void StopAllSaintsWake();

    // Sends the special-event work to online players when the active setting has changed.
    bool ReconcileSpecialEventWork();
    // Overrides CALAMITY_MODE until restart or the next settings reload.
    bool SetCalamityMode(bool enabled);

    // Seasonal presentation is below content/personal owners and never overwrites normal weather.
    [[nodiscard]] bool          IsNormalWeatherZone(std::uint32_t zoneId) const noexcept;
    [[nodiscard]] std::uint16_t NormalZoneWeather(std::uint32_t zoneId) const noexcept;
    // An explicit time resolves an arrival independently of the last world tick.
    [[nodiscard]] std::uint16_t        PublicZoneWeather(std::uint32_t zoneId, std::optional<std::uint64_t> unixMillis = std::nullopt) const noexcept;
    [[nodiscard]] std::uint16_t        PublicZoneMusic(std::uint32_t zoneId, bool night) const noexcept;
    [[nodiscard]] static std::uint16_t CurrentContextMusic(
        const CharacterCore* character, const ZonePrivateArea* privateArea, std::uint16_t fallback) noexcept;
    [[nodiscard]] std::uint16_t CurrentContextMusic(
        const MapSession& session, std::uint32_t zoneId, bool includeMount = true) const;
    [[nodiscard]] std::uint16_t       SessionZoneWeather(const MapSession& session, std::uint32_t zoneId) const noexcept;
    void                              SetNormalZoneWeather(std::uint32_t zoneId, std::uint16_t weatherId);
    void                              ClearZoneWeatherOverride(std::uint32_t zoneId);
    void                              ReconcileAllSaintsWakePresentation();
    void                              ReconcileAllSaintsWakePopulation(std::uint64_t nowMillis);
    [[nodiscard]] AllSaintsWakeResult ApplyAllSaintsWakeOperation(const AllSaintsWakeRequest& request);
    [[nodiscard]] bool                IsCurrentAllSaintsWakeActor(const AllSaintsWakeRequest& request, std::optional<std::uint32_t> actorClassId = std::nullopt) const;

    [[nodiscard]] const ZoneRegistry& Zones() const noexcept;

    void               SetRetainerRuntime(const ScriptActorLookup& scriptActorLookup);
    void               SetZonePrivateAreaRegistry(const ZonePrivateAreaRegistry& zonePrivateAreaRegistry);
    void               SetLevelGrowth(LevelGrowth growth);
    [[nodiscard]] bool HasRetainerScriptActorLookup() const noexcept;
    void               SetForcedInstanceActorSpawn(std::vector<ScriptActorSpawnDefinition> actors);
    void               SetOpenWorldCoffers(std::vector<data::OpenWorldCoffer>      coffers,
                                           std::vector<ScriptActorSpawnDefinition> actors);
    // Requires the map writer lock; zero uses the current UTC milliseconds.
    [[nodiscard]] EventRuntimeResult OpenWorldCoffer(std::uint32_t sessionId, std::uint32_t actorId, std::uint64_t nowMillis = 0);
    [[nodiscard]] std::size_t        ForcedInstanceActorSpawnCount() const noexcept;

    // Fills a roster actor's class path, class name and event conditions from
    // the spawn metadata of its area, or a battle NPC's catalog row when the
    // area has no record for it. The spawn paths write the same record, so a
    // roster built outside them can still resolve its actor template.
    void AttachContentSpawnMetadata(
        const MapContentAreaState& contentArea,
        MapContentActorState&      actor) const;

    // Loads GM command modules at boot.
    [[nodiscard]] GmCommandRegistryLoadResult LoadGmCommands(bahamut::lua::LuaHost& host);

    [[nodiscard]] const GmCommandRegistry& GmCommands() const
    {
        return gmCommands_;
    }

    void SetAmbientMobSpawns(std::vector<AmbientMobSpawn> spawns);
    // Per-class templates that Behest waves spawn when the zone places no such species.
    void SetMobSpeciesTemplates(std::unordered_map<std::uint32_t, AmbientMobSpawn> templates);

    // Per-class drops for Behest and guildleve mobs whose own template has none.
    void SetContentMobDrops(std::map<std::uint32_t, std::shared_ptr<const data::mobs::LootDefinition>> drops)
    {
        contentMobDrops_ = std::move(drops);
    }

    // Selects one eligible candidate for each shared spawn slot.
    void SetAmbientMobSlotSelector(AmbientMobSlotSelector selector);

    void SetMobSkillLists(MobSkillListCatalog catalog)
    {
        mobSkillLists_ = std::move(catalog);
    }

    [[nodiscard]] const MobSkillListCatalog& MobSkillLists() const noexcept
    {
        return mobSkillLists_;
    }

    void SetMobSpellLists(MobSpellListCatalog catalog)
    {
        mobSpellLists_ = std::move(catalog);
    }

    [[nodiscard]] const MobSpellListCatalog& MobSpellLists() const noexcept
    {
        return mobSpellLists_;
    }

    // Behavior declarations come from the Lua runtime at construction; a runtime
    // that declares none has no behavior mobs.
    void SetMobBehaviorCatalog(std::shared_ptr<const MobBehaviorCatalog> catalog)
    {
        mobBehaviors_ = std::move(catalog);
    }

    [[nodiscard]] const MobBehaviorCatalog& MobBehaviors() const noexcept
    {
        return MobBehaviorsOrNone(mobBehaviors_);
    }

    void SetStatusEffectCatalog(StatusEffectCatalog catalog)
    {
        statusEffectCatalog_ = std::move(catalog);
    }

    void SetBattleObjectCollisions(std::vector<BattleObjectCollision> collisions)
    {
        battleObjectCollisions_ = std::move(collisions);
    }

    // These opt-ins directly access the database and stay disabled for database-free callers.
    void EnableSupportTicketPersistence();
    void EnableAchievementLookup();

    [[nodiscard]] MapRuntimeResult ProcessSessionBegin(const bahamut::ipc::SessionBegin& message, bahamut::ipc::IpcScope scope = {});
    [[nodiscard]] MapRuntimeResult ProcessSessionEnd(const bahamut::ipc::SessionEnd& message, bahamut::ipc::IpcScope scope = {});
    [[nodiscard]] MapRuntimeResult ProcessSessionLinkDead(const bahamut::ipc::SessionLinkDead& message);
    // Drains tick-produced sends in append order and clears the session bucket.
    [[nodiscard]] MapRuntimeResult ProcessDrainPendingSends(std::uint32_t sessionId);

    // The result must outlive its scope; scopes on one runtime nest in stack order.
    class QueuedZoneRequestScope final
    {
    public:
        QueuedZoneRequestScope(MapRuntime& runtime, MapRuntimeResult& result);
        ~QueuedZoneRequestScope();
        QueuedZoneRequestScope(const QueuedZoneRequestScope&)            = delete;
        QueuedZoneRequestScope& operator=(const QueuedZoneRequestScope&) = delete;

    private:
        friend class MapRuntime;
        friend class MapRuntimeMovement;
        MapRuntime&                            runtime_;
        std::vector<bahamut::ipc::AnyMessage>& sends_;
        const QueuedZoneRequestScope*          previous_;
    };

    // Peer loss uses the normal logout teardown for every live session.
    void EndAllSessionsForPeerLoss();
    // Heartbeat-cadence retry of every peer-loss End that is still owed.
    void                           RetryOwedSessionEnds();
    [[nodiscard]] bool             HasOwedSessionEnds() const;
    [[nodiscard]] MapRuntimeResult ProcessClientPacketStream(std::span<const std::uint8_t> bytes);

    [[nodiscard]] EventRuntimeResult RunCurrentEventFunction(
        std::uint32_t                 sessionId,
        std::string_view              functionName,
        std::span<const std::uint8_t> encodedLuaParams = {});
    [[nodiscard]] EventRuntimeResult KickEvent(
        std::uint32_t                 sessionId,
        std::uint32_t                 ownerActorId,
        std::string_view              eventName,
        std::uint8_t                  eventType,
        std::span<const std::uint8_t> encodedLuaParams = {});
    [[nodiscard]] EventRuntimeResult KickCommandEvent(
        std::uint32_t                 sessionId,
        std::uint32_t                 ownerActorId,
        std::string_view              eventName,
        std::span<const std::uint8_t> encodedLuaParams = {});
    [[nodiscard]] EventRuntimeResult SetEventStatus(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view conditionName,
        bool             enabled,
        std::uint8_t     type);
    [[nodiscard]] EventRuntimeResult SetTalkEventCondition(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view conditionName,
        bool             nonBlocking = false);
    [[nodiscard]] EventRuntimeResult SetEmoteEventCondition(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view conditionName,
        std::uint16_t    emoteId,
        std::uint8_t     unknown1 = 4,
        std::uint8_t     unknown2 = 0);
    [[nodiscard]] EventRuntimeResult SetPushEventConditionWithCircle(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view conditionName,
        float            radius,
        bool             outwards,
        bool             silent);
    [[nodiscard]] EventRuntimeResult SetPushEventConditionWithFan(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view conditionName,
        float            radius,
        bool             outwards,
        bool             silent);
    [[nodiscard]] EventRuntimeResult SetPushEventConditionWithTriggerBox(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view conditionName,
        std::uint32_t    bgObj,
        std::uint32_t    layout,
        bool             outwards,
        bool             silent,
        std::string_view reactName = {});
    [[nodiscard]] EventRuntimeResult SetActorQuestGraphic(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::int32_t  graphicNum);
    [[nodiscard]] EventRuntimeResult ChangeActorExtraStat(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t iconCode);
    [[nodiscard]] EventRuntimeResult SetDisplayName(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::uint32_t    displayNameId,
        std::string_view customName = {});
    [[nodiscard]] EventRuntimeResult SetActorAppearance(
        std::uint32_t                  sessionId,
        std::uint32_t                  actorId,
        std::uint32_t                  modelId,
        std::span<const std::uint32_t> appearanceIds);
    [[nodiscard]] EventRuntimeResult SetActorBGProperties(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t value1,
        std::uint32_t value2);
    [[nodiscard]] EventRuntimeResult SetActorPropertyValues(
        std::uint32_t                                         sessionId,
        std::uint32_t                                         actorId,
        std::string_view                                      targetName,
        std::span<const protocol::map::SetActorPropertyValue> values,
        bool                                                  isMore      = false,
        bool                                                  isArrayMode = false);
    [[nodiscard]] EventRuntimeResult SetActorPropertyBuffer(
        std::uint32_t                 sessionId,
        std::uint32_t                 actorId,
        std::string_view              targetName,
        std::uint32_t                 propertyId,
        std::span<const std::uint8_t> buffer,
        std::uint8_t                  page,
        bool                          isArrayMode = true);
    [[nodiscard]] EventRuntimeResult SetGrandCompany(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  currentAllegiance,
        std::uint8_t  rankLimsa,
        std::uint8_t  rankGridania,
        std::uint8_t  rankUldah);
    [[nodiscard]] EventRuntimeResult SetPlayerTitle(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t titleId);
    [[nodiscard]] EventRuntimeResult SetSpecialEventWork(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult SetAchievementPoints(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t achievementPoints);
    [[nodiscard]] EventRuntimeResult SetLatestAchievements(
        std::uint32_t                  sessionId,
        std::uint32_t                  actorId,
        std::span<const std::uint32_t> latestAchievementIds);
    [[nodiscard]] EventRuntimeResult SetCompletedAchievements(
        std::uint32_t                  sessionId,
        std::uint32_t                  actorId,
        std::span<const std::uint32_t> completedPacketOffsets);
    [[nodiscard]] EventRuntimeResult AchievementEarned(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t achievementId);
    [[nodiscard]] EventRuntimeResult SetChocoboName(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view name);
    [[nodiscard]] EventRuntimeResult SetHasChocobo(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          hasChocobo);
    [[nodiscard]] EventRuntimeResult SetHasGoobbue(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          hasGoobbue);
    [[nodiscard]] EventRuntimeResult SetCurrentMountChocobo(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  chocoboAppearance,
        std::uint32_t rentalExpireTime,
        std::uint8_t  rentalMinutesLeft);
    [[nodiscard]] EventRuntimeResult SetCurrentMountGoobbue(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  appearanceId);
    [[nodiscard]] EventRuntimeResult GrantChocobo(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::uint8_t     appearanceId,
        std::string_view name);
    // Settles one personal chocobo issuance: the lender's issuance is consumed,
    // the whistle granted and ownership recorded in one character transaction.
    // Live state and packets change only after the save. A lost save reply
    // holds inventory writes until TickInventoryReload applies the saved rows.
    [[nodiscard]] ChocoboIssuanceResult IssueChocobo(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::uint32_t    issuanceItemId,
        std::uint8_t     appearanceId,
        std::string_view name);
    // The handler installed around a Lua event dispatch for player:claimChocoboIssuance.
    // Sends from a saved issuance are appended to result.
    [[nodiscard]] MapLuaChocoboIssuanceHandler MakeChocoboIssuanceHandlerForSession(
        MapRuntimeResult& result, const MapSession& session, std::uint32_t eventOwner);
    [[nodiscard]] MapLuaGrandCompanySupplyHandler MakeGrandCompanySupplyHandlerForSession(
        MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner);
    [[nodiscard]] MapLuaGrandCompanyPromotionHandler MakeGrandCompanyPromotionHandlerForSession(
        MapRuntimeResult& result, const MapSession& session, std::uint32_t eventOwner);
    [[nodiscard]] MapLuaGrandCompanyEnlistmentHandler MakeGrandCompanyEnlistmentHandlerForSession(
        MapRuntimeResult& result, const MapSession& session, std::uint32_t eventOwner);
    [[nodiscard]] EventRuntimeResult StartChocoboRental(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  rentalMinutes);
    [[nodiscard]] EventRuntimeResult SetChocoboAppearance(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  appearanceId);
    // Personality is derived from the preset's actor_class_graphic row, never
    // taken from the caller.
    [[nodiscard]] EventRuntimeResult SetCompanion(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t actorClassId);
    [[nodiscard]] EventRuntimeResult SetCompanionNickname(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view nickname);
    // Quest-rewarded command grant; re-granting a held command is a no-op.
    [[nodiscard]] EventRuntimeResult LearnCommand(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t commandId);
    // keepRental leaves a paid rental running through a dismount.
    [[nodiscard]] EventRuntimeResult SetPlayerMountState(
        std::uint32_t sessionId,
        std::uint8_t  mountState,
        bool          keepRental = false);
    [[nodiscard]] EventRuntimeResult SetPlayerDream(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  dreamId,
        std::uint8_t  innId);
    [[nodiscard]] EventRuntimeResult SetPlayerItemStorage(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult SetCutsceneBook(
        std::uint32_t         sessionId,
        std::uint32_t         actorId,
        std::span<const bool> cutsceneFlags,
        std::string_view      companionNpcName,
        std::int16_t          companionSkin,
        std::uint8_t          companionPersonality,
        std::uint8_t          companionCoordinate);
    [[nodiscard]] EventRuntimeResult SendMessage(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::uint32_t    messageType,
        std::string_view sender,
        std::string_view message);
    [[nodiscard]] EventRuntimeResult SendUserData(
        std::uint32_t                 sessionId,
        std::span<const std::uint8_t> encodedLuaParams);
    [[nodiscard]] EventRuntimeResult SendGameMessage(
        std::uint32_t                 sessionId,
        std::uint32_t                 sourceActorId,
        std::uint32_t                 textOwnerActorId,
        std::uint16_t                 textId,
        std::uint8_t                  log,
        std::span<const std::uint8_t> encodedLuaParams = {});
    [[nodiscard]] EventRuntimeResult SendGameMessageWithActor(
        std::uint32_t                 sessionId,
        std::uint32_t                 sourceActorId,
        std::uint32_t                 actorId,
        std::uint32_t                 textOwnerActorId,
        std::uint16_t                 textId,
        std::uint8_t                  log,
        std::span<const std::uint8_t> encodedLuaParams = {});
    [[nodiscard]] EventRuntimeResult SendGameMessageCustomSender(
        std::uint32_t                 sessionId,
        std::uint32_t                 sourceActorId,
        std::uint32_t                 textOwnerActorId,
        std::uint16_t                 textId,
        std::string_view              customSender,
        std::uint8_t                  log,
        std::span<const std::uint8_t> encodedLuaParams = {});
    [[nodiscard]] EventRuntimeResult SendGameMessageDisplayIdSender(
        std::uint32_t                 sessionId,
        std::uint32_t                 sourceActorId,
        std::uint32_t                 textOwnerActorId,
        std::uint16_t                 textId,
        std::uint32_t                 displayId,
        std::uint8_t                  log,
        std::span<const std::uint8_t> encodedLuaParams = {});
    [[nodiscard]] EventRuntimeResult Pong(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t pingTime);
    [[nodiscard]] EventRuntimeResult Unknown0x02(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult Logout(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult Quit(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult DeleteAllActors(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult Unknown0xE2(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  value);
    [[nodiscard]] EventRuntimeResult SetDalamud(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  dalamudLevel);
    [[nodiscard]] EventRuntimeResult SetMusic(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t musicId,
        std::uint16_t musicTrackMode = protocol::map::kSetMusicEffectImmediate);
    // The client refuses journal information requests until the server clock
    // passes playerWork.requestBurstBlocker.
    [[nodiscard]] EventRuntimeResult BlockInformationRequests(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t seconds);
    [[nodiscard]] EventRuntimeResult SetWeather(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t weatherId      = protocol::map::kSetWeatherClear,
        std::uint16_t transitionTime = protocol::map::kSetWeatherTransitionImmediate);
    [[nodiscard]] EventRuntimeResult SetWeatherZoneWide(
        std::uint32_t sessionId,
        std::uint16_t weatherId      = protocol::map::kSetWeatherClear,
        std::uint16_t transitionTime = protocol::map::kSetWeatherTransitionImmediate);
    [[nodiscard]] EventRuntimeResult SetMap(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t regionId,
        std::uint32_t zoneId);
    [[nodiscard]] EventRuntimeResult SetNpcLinkshellChat(
        std::uint32_t sessionId,
        std::uint16_t npcLinkshellId,
        std::uint32_t state);
    [[nodiscard]] EventRuntimeResult SpawnRetainer(
        std::uint32_t                 sessionId,
        const ScriptActorLookupEntry& bellActor,
        std::uint32_t                 retainerIndex);
    [[nodiscard]] EventRuntimeResult DespawnRetainer(std::uint32_t sessionId);
    // Ends an event or wait the summoned retainer owns, optionally despawns it,
    // and forgets the binding and every reference to the actor.
    [[nodiscard]] EventRuntimeResult DespawnSummonedRetainer(MapSession& session, bool sendDespawn);
    [[nodiscard]] EventRuntimeResult AddActor(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint8_t  value = protocol::map::kAddActorSpawnValue);
    [[nodiscard]] EventRuntimeResult RemoveActor(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult ActorInstantiate(
        std::uint32_t                 sessionId,
        std::uint32_t                 actorId,
        std::string_view              objectName,
        std::string_view              className,
        std::span<const std::uint8_t> encodedInitParams = {});
    [[nodiscard]] EventRuntimeResult Unknown0xF(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult Unknown0x132(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::uint16_t    number,
        std::string_view function);
    [[nodiscard]] EventRuntimeResult SetActorIsZoning(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          isDimmed);
    [[nodiscard]] EventRuntimeResult SetActorPosition(
        std::uint32_t     sessionId,
        std::uint32_t     actorId,
        std::uint32_t     positionActorId,
        CharacterPosition position,
        std::uint16_t     spawnType,
        bool              isZoningPlayer);
    [[nodiscard]] EventRuntimeResult MoveActorToPosition(
        std::uint32_t     sessionId,
        std::uint32_t     actorId,
        CharacterPosition position,
        std::uint16_t     moveState);
    [[nodiscard]] EventRuntimeResult StartCountdown(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::uint8_t     countdownLength,
        std::uint64_t    syncTime,
        std::string_view message = {});
    [[nodiscard]] EventRuntimeResult SendBattleActionResult(
        std::uint32_t                                 sessionId,
        std::uint32_t                                 sourceActorId,
        std::uint16_t                                 commandId,
        std::uint32_t                                 animationId,
        std::span<const protocol::map::CommandResult> actions = {});
    [[nodiscard]] EventRuntimeResult DoActorEmote(
        std::uint32_t sessionId,
        std::uint32_t sourceActorId,
        std::uint32_t targetedActorId,
        std::uint32_t animationId,
        std::uint32_t descriptionId);
    [[nodiscard]] EventRuntimeResult PlayAnimationOnActor(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t animationId);
    // An offset, zero included, replaces the plain animation with the client's scheduler call that
    // starts the clip that many seconds in. plainFirst sends the plain animation before it.
    [[nodiscard]] EventRuntimeResult PlayBGAnimation(
        std::uint32_t                sessionId,
        std::uint32_t                actorId,
        std::string_view             animationName,
        std::optional<std::uint32_t> offsetSeconds = std::nullopt,
        bool                         plainFirst    = false);
    [[nodiscard]] EventRuntimeResult SetActorTarget(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t targetId);
    [[nodiscard]] EventRuntimeResult SetActorTargetAnimated(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t targetId);
    [[nodiscard]] EventRuntimeResult SetActorState(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t mainState,
        std::uint32_t subState);
    [[nodiscard]] EventRuntimeResult ChangePlayerState(
        std::uint32_t sessionId,
        std::uint32_t mainState);
    [[nodiscard]] EventRuntimeResult EngagePlayer(
        std::uint32_t sessionId,
        std::uint32_t targetActorId);
    [[nodiscard]] bool IsFriendlyAttackTarget(
        MapSession&   session,
        std::uint32_t targetActorId);
    [[nodiscard]] bool IsUnattackableTarget(
        std::uint32_t targetActorId) const;
    [[nodiscard]] EventRuntimeResult DisengagePlayer(std::uint32_t sessionId);
    [[nodiscard]] EventRuntimeResult SetPlayerBattleMode(
        std::uint32_t sessionId,
        std::uint16_t commandId);
    [[nodiscard]] EventRuntimeResult SetActorSubStat(
        std::uint32_t               sessionId,
        std::uint32_t               actorId,
        protocol::map::ActorSubStat subStat);
    [[nodiscard]] EventRuntimeResult SetActorStatus(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t statusSlot,
        std::uint16_t clientStatusId,
        std::uint32_t shownTime);
    [[nodiscard]] EventRuntimeResult ClearActorStatus(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t statusSlot);
    [[nodiscard]] EventRuntimeResult ReplaceActorStatus(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t statusSlot,
        std::uint16_t clientStatusId,
        std::uint32_t shownTime);
    [[nodiscard]] EventRuntimeResult SetActorStatusAll(
        std::uint32_t                          sessionId,
        std::uint32_t                          actorId,
        std::span<const CharacterStatusEffect> statusEffects);
    [[nodiscard]] EventRuntimeResult AddActorStatusEffect(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t statusEffectId,
        std::uint8_t  tier,
        std::uint64_t magnitude,
        std::uint32_t duration,
        std::uint32_t tick,
        std::uint32_t sourceActorId        = 0,
        bool          diminishControlGroup = false,
        std::uint32_t fanSkipSessionId     = 0);
    [[nodiscard]] EventRuntimeResult RemoveActorStatusEffect(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t statusEffectId,
        std::uint64_t expectedInstanceGeneration = 0,
        bool          dropIfStale                = false,
        std::uint64_t expectedSessionGeneration  = 0,
        std::uint32_t fanSkipSessionId           = 0);
    [[nodiscard]] EventRuntimeResult ReplaceActorStatusEffect(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t statusEffectId,
        std::uint32_t replacementStatusEffectId,
        std::uint8_t  tier,
        std::uint64_t magnitude,
        std::uint32_t duration,
        std::uint64_t expectedInstanceGeneration = 0,
        bool          dropIfStale                = false,
        std::uint64_t expectedSessionGeneration  = 0);
    [[nodiscard]] EventRuntimeResult UpdateActorStatusEffect(
        std::uint32_t           sessionId,
        std::uint32_t           actorId,
        std::uint32_t           statusEffectId,
        MapLuaStatusUpdateField field,
        std::uint64_t           value,
        std::uint64_t           expectedInstanceGeneration = 0,
        bool                    dropIfStale                = false,
        std::uint64_t           expectedSessionGeneration  = 0);
    [[nodiscard]] EventRuntimeResult SetActorHp(
        std::uint32_t sessionId,
        std::uint32_t hpValue);
    [[nodiscard]] EventRuntimeResult SetActorMaxHp(
        std::uint32_t sessionId,
        std::uint32_t hpValue);
    [[nodiscard]] EventRuntimeResult SetActorMp(
        std::uint32_t sessionId,
        std::uint32_t mpValue);
    [[nodiscard]] EventRuntimeResult SetActorMaxMp(
        std::uint32_t sessionId,
        std::uint32_t mpValue);
    [[nodiscard]] EventRuntimeResult SetActorTp(
        std::uint32_t sessionId,
        std::uint32_t tpValue);
    [[nodiscard]] EventRuntimeResult EndCurrentEvent(
        std::uint32_t sessionId,
        std::uint8_t  teardownSelector = 0);
    [[nodiscard]] bool ApplyLuaSendSignal(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] MapRuntimeResult ResumeLuaSignal(
        std::uint32_t    sessionId,
        std::string_view signalName);
    // waitForSignal returns resumeArguments instead of the signal name. A
    // deferred numeric payload stays attached to its parked waiter.
    [[nodiscard]] MapRuntimeResult ResumeLuaSignal(
        std::uint32_t                                sessionId,
        std::string_view                             signalName,
        std::span<const MapLuaRuntimeActionArgument> resumeArguments);
    // onlySlot pins the resume to the slot whose own clock produced
    // elapsedSeconds; without it the slot is inferred from the elapsed time.
    [[nodiscard]] MapRuntimeResult ResumeLuaTime(
        std::uint32_t                       sessionId,
        double                              elapsedSeconds,
        std::optional<MapCoroutineWaitSlot> onlySlot = std::nullopt);
    [[nodiscard]] MapRuntimeResult AddTP(
        std::uint32_t sessionId,
        std::int32_t  delta);
    [[nodiscard]] MapRuntimeResult AddMP(
        std::uint32_t sessionId,
        std::int32_t  delta);

    [[nodiscard]] bool AppendActorStateAtQuicklyForAll(
        std::vector<protocol::SubPacket>& sends,
        std::uint32_t                     actorId);
    [[nodiscard]] bool RecalculatePlayerStats(MapSession& session);
    [[nodiscard]] bool RecalculateCharacterStats(CharacterCore& character);
    [[nodiscard]] bool RecalculateCharacterStats(CharacterCore& character, std::uint64_t nowMillis);
    [[nodiscard]] bool RefreshAttributeMedicineProjection(MapSession& session, std::uint64_t nowMillis, std::vector<protocol::SubPacket>& sends);
    void               CleanupAttributeMedicineExpiry(MapSession& session, std::uint64_t nowMillis);
    [[nodiscard]] bool AppendPlayerStatProperties(
        std::vector<protocol::SubPacket>& sends,
        std::uint32_t                     actorId);

    [[nodiscard]] MapSessionContainer&       Sessions();
    [[nodiscard]] const MapSessionContainer& Sessions() const;
    [[nodiscard]] PlayerRegistry&            Players();
    [[nodiscard]] const PlayerRegistry&      Players() const;

    [[nodiscard]] MapRuntimeSocial& Social() noexcept;

    [[nodiscard]] MapRuntimeInventory&       Inventory() noexcept;
    [[nodiscard]] const MapRuntimeInventory& Inventory() const noexcept;

    [[nodiscard]] MapRuntimeMovement&       Movement() noexcept;
    [[nodiscard]] const MapRuntimeMovement& Movement() const noexcept;

    void TickStatusEffects(std::uint64_t nowMillis);

    [[nodiscard]] MapStatusTickResult TickStatusEffectsAt(
        std::uint32_t sessionId,
        std::uint64_t nowMillis);

    void TickBattleCommands(std::uint64_t nowMillis);
    // Points a drawn player's auto-attack at a live enemy. False when the
    // target is not one.
    bool EngageSelectedTarget(MapSession& session, std::uint32_t targetActorId);
    // Timing commands (Phalanx, Fracture, Haymaker, Feint, ...) need their
    // trigger within the last few seconds.
    void SetTimingCommandFlag(MapSession& session, TimingCommandFlag flag, std::uint64_t nowMillis);
    void ExpireTimingCommandFlags(MapSession& session, std::uint64_t nowMillis);

    [[nodiscard]] MapBattleCommandTickResult TickBattleCommandsAt(
        std::uint32_t sessionId,
        std::uint64_t nowMillis);

    void TickWorld(std::uint64_t nowMillis);
    // An empty clock uses UTC; world ticks remain a lower bound.
    void SetSeamlessPeerRetentionClock(std::function<std::uint64_t()> clock);

    void TickRestedExperience(std::uint64_t nowMillis);
    // Retries the fenced inventory resync for sessions held by a lost save
    // reply, once per runtime update, until the saved rows are applied.
    void TickInventoryReload();

    [[nodiscard]] MapZoneTickResult TickZoneAt(
        std::uint32_t zoneId,
        std::uint64_t nowMillis);

    // Native controls share the production path; Lua and clients cannot set
    // receipt identity or manufacture a missing retained transaction.
    void                      SetNormalLootDraw(std::function<double()> draw);
    void                      SetRaiseItemDraw(std::function<double()> draw);
    [[nodiscard]] std::string NormalLootReceiptName(std::uint32_t mobActorId, std::uint64_t generation) const;
    void                      RetryNormalLoot();
    [[nodiscard]] std::size_t PendingNormalLootCount() const noexcept;
    void                      SetPartyLootLotDraw(std::function<std::uint16_t()> draw);
    void                      TickPartyLoot(std::uint64_t nowMillis);
    [[nodiscard]] std::size_t PendingPartyLootCount() const noexcept;
    // Picks the index of an expired loot-list item's recipient among count candidates.
    void                      SetLootListRecipientDraw(std::function<std::size_t(std::size_t)> draw);
    void                      TickLootList(std::uint64_t nowMillis);
    [[nodiscard]] std::size_t PendingLootListCount() const noexcept;

    // leadEvent holds the timer packets to precede the event's next client function request.
    // ClaimBehestReward and EndBehest take the reward amounts the content script chose.
    [[nodiscard]] BehestVisit VisitBehest(std::uint32_t sessionId, std::uint32_t wardenActorId, std::uint64_t nowSeconds, bool leadEvent = false);
    [[nodiscard]] bool        JoinBehest(std::uint32_t sessionId, std::uint32_t wardenActorId, std::uint64_t cycle, std::uint64_t nowSeconds);
    [[nodiscard]] bool        LeaveBehest(std::uint32_t sessionId, std::uint32_t wardenActorId, std::uint64_t cycle, std::optional<BehestPhase> expectedPhase = std::nullopt);
    [[nodiscard]] bool        ClaimBehestReward(std::uint32_t sessionId, std::uint32_t wardenActorId, std::uint64_t cycle, std::uint64_t nowSeconds, BehestReward reward);
    // From the completion warp point, choice 1 also returns a member with nothing left to claim.
    [[nodiscard]] BehestEndResult EndBehest(std::uint32_t sessionId, std::uint32_t wardenActorId, std::uint64_t cycle, std::uint64_t nowSeconds, std::uint32_t choice, BehestReward reward, bool fromWarpPoint = false);
    void                          TickBehests(std::uint64_t nowSeconds);
    void                          SetBehestClock(std::function<std::uint64_t()> clock);

    void TickMobs(std::uint64_t nowMillis);
    // Combat excludes periodic effects and lifecycle work; maintenance never advances AI.
    void TickCombat(std::uint64_t nowMillis);
    void TickMobMaintenance(std::uint64_t nowMillis);

    [[nodiscard]] MapMobTickResult TickMobAt(
        std::uint32_t mobActorId,
        std::uint64_t nowMillis);

    [[nodiscard]] MapMobDamageResult DamageMob(
        std::uint32_t    mobActorId,
        std::uint32_t    attackerActorId,
        std::uint32_t    amount,
        DamageActionType actionType                      = DamageActionType::AutoAttack,
        bool             isRanged                        = false,
        std::uint8_t     hitDirection                    = 1U,
        bool             allowRetaliation                = true,
        bool             wasCrit                         = false,
        std::uint32_t    deferBattleCompleteForSessionId = 0U,
        bool             suppressGeneratedEnmity         = false,
        bool             suppressGeneratedTp             = false,
        double           enmityModifier                  = 1.0);

    // Disable carried event conditions before removing each content actor.
    void AppendContentAreaActorDespawns(
        const MapContentAreaState&        contentArea,
        std::vector<protocol::SubPacket>& clientSends);
    // Remove the area's actors from every other session that streamed them,
    // including a participant detached in place. The owner's despawn rides its
    // own result.
    void RemoveContentAreaActorsFromOtherStreams(
        const MapContentAreaState& contentArea,
        std::uint32_t              ownerSessionId);

    [[nodiscard]] MapPlayerDamageResult DamagePlayer(
        std::uint32_t    sessionId,
        std::uint32_t    attackerActorId,
        std::uint32_t    amount,
        std::uint64_t    nowMillis,
        DamageActionType actionType          = DamageActionType::AutoAttack,
        bool             isRanged            = false,
        std::uint8_t     hitDirection        = 1U,
        bool             wasCrit             = false,
        bool             allowRetaliation    = true,
        bool             mergeVengeance      = false,
        bool             applyLevelDelta     = true,
        bool             suppressGeneratedTp = false,
        bool             stackRampage        = true,
        bool             absorbedHit         = false);

    void TickPlayerKO(std::uint64_t nowMillis);
    void TickGuildleveTrackerRefresh(std::uint64_t nowMillis);

    [[nodiscard]] bool             OfferRaise(std::uint32_t targetSessionId, std::uint32_t senderActorId, bool suppressPenalty);
    [[nodiscard]] std::uint32_t    OfferPartyTeleport(std::uint32_t senderSessionId, std::uint32_t aetheryteId);
    [[nodiscard]] MapRuntimeResult ResolveConfirmationOffer(
        std::uint32_t sessionId, bool warp, std::uint32_t variation, std::uint32_t answer);

    [[nodiscard]] MapPlayerKOTickResult TickPlayerKOAt(
        std::uint32_t sessionId,
        std::uint64_t nowMillis);

    // Tick and pending-send methods require the map engine's single-writer lock.
    void TickEventCoroutines(std::uint64_t nowMillis);

    // Warns once for a zone-in bundle the client never acknowledges.
    void CheckZoneInStall(MapSession& session, std::uint64_t nowMillis);

    void TickOnUpdate(std::uint64_t nowMillis);

    void               TickContentUpdate(std::uint64_t nowMillis);
    [[nodiscard]] bool TryAdvanceGuildleveRosterClear(
        MapSession& session, MapContentAreaState& area, MapContentActorState& member, std::vector<protocol::SubPacket>& clientSends);
    [[nodiscard]] bool TryAcquireGuildleveRosterItem(
        MapSession& session, MapContentAreaState& area, MapContentActorState& member, std::vector<protocol::SubPacket>& clientSends);

    void TickPassiveRegen(std::uint64_t nowMillis);
    void TickPassiveTpDecay(std::uint64_t nowMillis);

    void AppendPendingSessionSends(
        std::uint32_t                      sessionId,
        std::vector<protocol::SubPacket>&& sends);
    void AppendPendingSessionSends(std::uint32_t sessionId, std::vector<protocol::SubPacket>&& sends, const bahamut::ipc::IpcScope& scope);
    void QueuePendingBackendSends(std::uint32_t sessionId, const MapRuntimeResult& result, bool terminalOnly = false);

    // Fans player status packets to party members so ally buffs/debuffs
    // render for the whole party. Roster members receive them regardless of distance.
    // skipSessionId is an acting session that already gets the sends in its reply.
    void FanStatusToParty(
        std::uint32_t                           actorId,
        const std::vector<protocol::SubPacket>& sends,
        std::uint32_t                           skipSessionId = 0);

    // Holds Comradery or Strength in Numbers for the local sessions of the
    // roster World last confirmed. wholeParty reconciles every local member;
    // excludedSessionId is a session leaving, neither counted nor reconciled.
    void ReconcilePartyBonus(MapSession& session, bool wholeParty = false, std::uint32_t excludedSessionId = 0);

    [[nodiscard]] std::vector<protocol::SubPacket> DrainPendingSessionSends(
        std::uint32_t sessionId);

    [[nodiscard]] bool HasPendingSessionSends(std::uint32_t sessionId) const;

    // Copies the packets in a session's own result that every viewer sees (state, command
    // results, animations, ForAll properties of the player or a mob) to the peers in its scope.
    void MirrorPeerVisibleSends(
        std::uint32_t                        sessionId,
        std::span<const protocol::SubPacket> sends);

    // Unaddressed packets fan out. Addressed packets route only to their target in the zone.
    // senderScope confines the fan-out to one instance. Use PublicBroadcastScope()
    // for traffic in the public zone.
    void BroadcastToZone(
        std::uint32_t                    zoneId,
        std::vector<protocol::SubPacket> packets,
        std::uint32_t                    excludeSessionId,
        std::optional<CharacterPosition> sourcePosition,
        const MapBroadcastScope&         senderScope);

    // Sends the player's whole status word to the players who can see them.
    [[nodiscard]] bool BroadcastPlayerNetStatus(const MapSession& session);

    // AoI uses horizontal x/z distance. A session without a player position is out of range.
    [[nodiscard]] bool IsWithinAreaOfInterest(
        const CharacterPosition& source,
        std::uint32_t            sessionId) const;

    [[nodiscard]] MapPlayerReviveResult RevivePlayer(std::uint32_t sessionId);

    [[nodiscard]] MapCastBattleCommandResult CastBattleCommand(
        std::uint32_t sessionId,
        std::uint16_t commandId,
        std::uint32_t targetActorId,
        std::uint64_t nowMillis);

    [[nodiscard]] MapCastBattleCommandResult ProcessCommandRequest(
        std::uint32_t sessionId,
        std::uint16_t commandId,
        std::uint32_t targetActorId,
        std::uint64_t nowMillis);

    [[nodiscard]] BattleCommandRegistry& BattleCommands() noexcept
    {
        return battleCommandRegistry_;
    }

    [[nodiscard]] const BattleCommandRegistry& BattleCommands() const noexcept
    {
        return battleCommandRegistry_;
    }

    [[nodiscard]] CommandAcquisition& Commands() noexcept
    {
        return commandAcquisition_;
    }

    [[nodiscard]] const CommandAcquisition& Commands() const noexcept
    {
        return commandAcquisition_;
    }

    void SetCommandAcquisition(CommandAcquisition catalog)
    {
        commandAcquisition_ = std::move(catalog);
    }

    void SetCommandLevelIndex(CommandLevelIndex index)
    {
        commandAcquisition_.levelIndex = std::move(index);
    }

    [[nodiscard]] std::vector<std::uint32_t> CommandsUnlockedAt(
        ClassId       classId,
        std::uint16_t level) const
    {
        return commandAcquisition_.levelIndex.CommandsUnlockedAt(classId, level);
    }

    [[nodiscard]] std::vector<std::uint32_t> CommandsUnlockedThrough(
        ClassId       classId,
        std::uint16_t level) const
    {
        return commandAcquisition_.levelIndex.CommandsUnlockedThrough(classId, level);
    }

    void SetCommandAvailabilityIndex(CommandAvailabilityIndex index)
    {
        commandAcquisition_.availabilityIndex = std::move(index);
    }

    [[nodiscard]] MobRegistry&       Mobs();
    [[nodiscard]] const MobRegistry& Mobs() const;

    [[nodiscard]] UpdatableRegistry&       Updatables();
    [[nodiscard]] const UpdatableRegistry& Updatables() const;

    void                                           SetRegionWeatherPools(RegionWeatherPoolRegistry pools, const std::filesystem::path& normalWeatherDirectory = "data");
    [[nodiscard]] const RegionWeatherPoolRegistry& RegionWeatherPools() const;

    void                                        SetAetheryteSpawns(AetheryteSpawnRegistry spawns);
    [[nodiscard]] const AetheryteSpawnRegistry& AetheryteSpawns() const;

    void                                SetMobSpawnPoints(MobSpawnPoints catalog);
    [[nodiscard]] const MobSpawnPoints& BattleNpcSpawns() const;

    void SetBattleNpcAppearances(
        std::unordered_map<std::uint32_t, CharacterAppearance> appearances);
    [[nodiscard]] const CharacterAppearance* LookupBattleNpcAppearance(
        std::uint32_t actorClassId) const;
    // Body radius of a player or mob (battle/body_radius.h); the default
    // radius for an unknown actor.
    [[nodiscard]] double ActorBodyRadius(std::uint32_t actorId) const;
    [[nodiscard]] bool   ItemUseTargetInRange(const MapSession& source, const MapSession& target) const;
    // Edge-to-edge XZ gap a battle command's range is checked against.
    [[nodiscard]] double BattleCommandRangeGap(
        std::uint32_t            sourceActorId,
        const CharacterPosition& sourcePosition,
        std::uint32_t            targetActorId,
        const CharacterPosition& targetPosition) const;

    // Pushes the current connected-player snapshot behind getPCInWorld. Public
    // because callers outside the session and action drains (GM dispatch, test
    // seeding) mutate session state the snapshot copies and need it on demand.
    void RefreshLuaPlayersInWorld();

    // Trusts are client-less player sessions loaded read-only from a template
    // character. See docs/server/session-flow.md and docs/server/player-visibility.md.
    //
    // Adds a trust for a ready leader under a synthetic id in the trust range and queues
    // TrustAdd under the leader's scope. Nullopt when the leader is not ready or leads
    // no party, the trust or party cap is reached, or the template does not load.
    // A loadout replaces the template's class, level, gear and appearance before the trust can
    // become visible; the trust is not spawned when it cannot be applied.
    [[nodiscard]] std::optional<std::uint32_t> SpawnTrust(
        std::uint32_t       leaderSessionId,
        std::uint32_t       templateCharacterId,
        std::uint64_t       nowMillis,
        const TrustLoadout* loadout = nullptr);
    // Read-only lookup of a state-2 character by account username and character name.
    [[nodiscard]] std::optional<std::uint32_t> FindTrustTemplate(
        std::string_view accountName,
        std::string_view characterName);
    // Re-applies a loadout to a live trust and tells the viewers that know it. HP and MP refill
    // when the class or job changes and keep their fraction on a level or gear change. Nothing
    // is saved. False, with the trust unchanged, when trustSessionId is not a trust or the
    // loadout cannot be applied.
    bool SetTrustLoadout(std::uint32_t trustSessionId, const TrustLoadout& loadout, std::uint64_t nowMillis);
    // Sets or clears an owner order or the guard post on a live trust. Attack needs a target
    // actor id and Guard takes a radius in yalms (0 for the default). False, with the trust
    // unchanged, when trustSessionId is not a trust or the arguments do not fit the kind.
    bool OrderTrust(std::uint32_t trustSessionId, TrustOrderKind kind, std::uint32_t targetActorId, float radius);
    // Removes a trust and queues TrustRemove under its leader's scope. False when
    // trustSessionId is not a trust.
    bool DespawnTrust(std::uint32_t trustSessionId, std::uint64_t nowMillis);
    // Despawns every trust of the leader as a no-trust content area opens and queues a notice.
    // Returns how many were dismissed.
    std::size_t DismissTrustsForContent(const MapSession& leader, MapRuntimeResult& result);
    // The leader's trusts in summon order.
    [[nodiscard]] std::vector<std::uint32_t> TrustsOf(std::uint32_t leaderSessionId) const;
    // Server-driven step: moves the trust and broadcasts the move to viewers that know it.
    // Nothing is persisted. False when trustSessionId is not a placed trust.
    bool MoveTrust(
        std::uint32_t            trustSessionId,
        const CharacterPosition& position,
        float                    rotation,
        std::uint16_t            moveState);
    // Opens the visibility gate for trusts, announces visible ones to their leader, follows
    // the leader into another zone and drops trusts World never confirmed. Runs once a second.
    void TickTrusts(std::uint64_t nowMillis);
    // A removed trust's id the leader may not reuse until World's removal is observed.
    [[nodiscard]] std::vector<std::uint32_t> RetiredTrustIdsOf(std::uint32_t leaderSessionId) const;
    // Admits commandId on targetActorId for a trust as a hotbar use would, mirrors the
    // visible sends to viewers and resolves an instant action at once. False when it is refused.
    bool UseTrustAction(
        std::uint32_t trustSessionId,
        std::uint32_t commandId,
        std::uint32_t targetActorId,
        std::uint64_t nowMillis);
    // Side-effect-free admission check for the same call.
    [[nodiscard]] bool ProbeTrustAction(
        std::uint32_t trustSessionId,
        std::uint32_t commandId,
        std::uint32_t targetActorId,
        std::uint64_t nowMillis);

private:
    friend struct MapRuntimeAirshipTestAccess;
    friend struct MapRuntimeMobModifierTestAccess;
    friend struct MapRuntimeTrustEncounterTestAccess;
    friend class MapRuntimeSocial;
    friend class MapRuntimeInventory;
    friend class MapRuntimeMovement;

    [[nodiscard]] bool UpdateAchievements(
        MapSession&                                session,
        std::span<const AchievementProgressChange> changes,
        std::vector<protocol::SubPacket>&          sends);
    // True when this call unlocked the category, false when it already was.
    [[nodiscard]] std::optional<bool> UnlockAchievementCategory(
        MapSession&                       session,
        std::uint32_t                     categoryId,
        std::vector<protocol::SubPacket>& sends);
    // A table of achievementId and itemId once granted, false when the bag
    // cannot take the item, nil when there is nothing to grant.
    [[nodiscard]] lua::LuaHandleValue ClaimAchievementReward(
        MapSession&                       session,
        std::uint32_t                     categoryId,
        std::vector<protocol::SubPacket>& sends);
    // Appends the saved points and lists, then one notice per earned id, all
    // addressed to the session. False when a packet could not be built.
    [[nodiscard]] bool PublishEarnedAchievements(
        const MapSession&                 session,
        const AchievementSaveResult&      saved,
        const AchievementSummary&         summary,
        std::vector<protocol::SubPacket>& sends);
    void                                   StartAllSaintsWake();
    void                                   ApplyAllSaintsWakeState(AllSaintsWakeState state, std::uint64_t nowMillis);
    [[nodiscard]] bool                     IsAllSaintsWakeZone(std::uint32_t zoneId) const noexcept;
    [[nodiscard]] const WeatherRotation*   NormalWeatherGroupForZone(std::uint32_t zoneId) const noexcept;
    [[nodiscard]] std::uint16_t            SelectNormalWeather(std::uint32_t zoneId, std::uint64_t unixMillis) const noexcept;
    [[nodiscard]] AllSaintsWakeClockSample AllSaintsWakeNow() const;
    [[nodiscard]] AllSaintsWakeResult      SettleAllSaintsWakeImp(const AllSaintsWakeRequest& request);
    [[nodiscard]] AllSaintsWakeResult      SettleAllSaintsWakeBasket(const AllSaintsWakeRequest& request);
    [[nodiscard]] AllSaintsWakeResult      SettleAllSaintsWakePrize(const AllSaintsWakeRequest& request);
    [[nodiscard]] bool                     RecoverAllSaintsWakeClaim(std::uint64_t claimId);
    [[nodiscard]] bool                     PublishAllSaintsWakeBasket(std::uint64_t claimId);
    void                                   RemoveAllSaintsWakeActor(std::uint32_t actorId, bool refreshLookup = true);
    void                                   RefreshAllSaintsWakeActorLookup();

    // Population uses the existing spawn/stream/removal owners. Claims outlive
    // a successful grant until publication succeeds, without granting again.
    struct AllSaintsWakeActor
    {
        ScriptActorSpawnDefinition        definition;
        std::uint64_t                     eventGeneration = 0;
        std::uint64_t                     expiresAtMillis = 0;
        bool                              basket          = false;
        std::size_t                       homeIndex       = 0;
        std::optional<std::size_t>        previousHomeIndex;
        std::size_t                       cityIndex        = 0;
        std::uint32_t                     slot             = 0;
        std::uint32_t                     privateViewerId  = 0;
        std::uint64_t                     nextMoveAtMillis = 0;
        std::uint64_t                     respawnAtMillis  = 0;
        std::unordered_set<std::uint32_t> claimedCharacters;
    };

    struct AllSaintsWakeClaim
    {
        AllSaintsWakeRequest             request;
        std::uint64_t                    expiresAtMillis  = 0;
        std::uint32_t                    expectedChoice   = 0;
        std::uint32_t                    basketActorId    = 0;
        std::uint64_t                    basketGeneration = 0;
        std::size_t                      homeIndex        = 0;
        std::uint64_t                    endAtMillis      = 0;
        bool                             retiring         = false;
        bool                             granted          = false;
        bool                             published        = false;
        InventorySaveResult              resultCode       = InventorySaveResult::NotSaved;
        std::optional<CharacterCore>     before;
        std::optional<CharacterCore>     after;
        std::vector<ItemChange>          itemChanges;
        std::vector<protocol::SubPacket> clientSends;
    };

    AllSaintsWakeDefinition                               allSaintsWakeDefinition_;
    AllSaintsWakeState                                    allSaintsWakeState_;
    AllSaintsWakeClock                                    allSaintsWakeClock_;
    std::function<std::uint32_t(std::uint32_t)>           allSaintsWakeRandom_;
    bool                                                  allSaintsWakeStarted_      = false;
    std::uint16_t                                         publishedSpecialEventWork_ = ActiveSpecialEventWork();
    std::optional<std::uint64_t>                          allSaintsWakeClassesRetryAtMillis_;
    std::vector<ScriptActorSpawnDefinition>               allSaintsWakeClasses_;
    std::unordered_set<std::uint32_t>                     allSaintsWakeFailedClasses_;
    std::unordered_set<std::size_t>                       allSaintsWakeFailedCities_;
    std::unordered_map<std::uint32_t, AllSaintsWakeActor> allSaintsWakeActors_;
    std::unordered_map<std::uint64_t, AllSaintsWakeClaim> allSaintsWakeClaims_;
    std::uint64_t                                         nextAllSaintsWakeClaim_           = 1;
    std::uint64_t                                         nextAllSaintsWakeActorGeneration_ = 1;
    std::unordered_map<std::uint32_t, std::uint16_t>      allSaintsWakeWeather_;
    std::unordered_map<std::uint32_t, std::uint16_t>      allSaintsWakeMusic_;

    [[nodiscard]] bool InitializeLoginResources(MapSession& session);

    // Runs the declared onDamageTaken effect hooks around the damage-taken
    // percentages and performs the requests they record. Returns the
    // adjusted damage. The mob variant runs the hooks declared for mob
    // holders.
    [[nodiscard]] std::uint32_t ApplyPlayerDamageTakenReactions(
        MapSession&                       defender,
        std::uint32_t                     attackerActorId,
        DamageActionType                  actionType,
        bool                              isRanged,
        std::uint8_t                      hitDirection,
        std::uint32_t                     amount,
        std::uint64_t                     nowMillis,
        std::vector<protocol::SubPacket>& sends,
        bool                              allowRetaliation,
        std::uint32_t*                    vengeanceCounterOut = nullptr);
    [[nodiscard]] std::uint32_t ApplyMobDamageTakenReactions(
        MobState&                         defender,
        std::uint32_t                     attackerActorId,
        DamageActionType                  actionType,
        bool                              isRanged,
        std::uint8_t                      hitDirection,
        std::uint32_t                     amount,
        std::uint64_t                     nowMillis,
        std::vector<protocol::SubPacket>& sends,
        bool                              allowRetaliation);
    // Logs a failed damage-taken hook once per status until a reload.
    void NoteDamageTakenFailure(
        std::uint32_t      statusId,
        std::uint32_t      actorId,
        std::uint64_t      scriptGeneration,
        const std::string& message);
    void AppendMobStatusSnapshot(
        std::vector<protocol::SubPacket>& sends,
        std::uint32_t                     actorId);

    void RefreshBonusPointPolicy(MapSession& session);

    static void StampClientPacketTargets(
        std::vector<protocol::SubPacket>& packets,
        std::uint32_t                     sessionId);

    [[nodiscard]] static MapSession* ResolveSessionCharacter(
        MapSessionContainer& sessions,
        std::uint32_t        sessionId,
        EventRuntimeResult&  result);

    [[nodiscard]] static MapSession* ResolveEventTargetSession(
        MapSessionContainer& sessions,
        std::uint32_t        sessionId,
        std::uint32_t        actorId,
        EventRuntimeResult&  result);

    static constexpr std::uint16_t kQuestMessagePhaseTextId = 25116;

    [[nodiscard]] static CharacterScenarioQuest* FindCharacterScenarioQuest(
        CharacterCore& character,
        std::uint32_t  actorId);

    [[nodiscard]] static CharacterVar* FindCharacterVar(
        CharacterCore&   character,
        std::string_view name);

    [[nodiscard]] static bool AppendQuestGameMessage(
        MapRuntime&                runtime,
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        std::uint16_t              textId,
        std::uint32_t              numberParam,
        std::string_view           actionName);

    [[nodiscard]] static bool AppendQuestObtainMessage(
        MapRuntime&                runtime,
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        std::uint32_t              itemId,
        std::uint32_t              amount,
        std::string_view           actionName);

    // The scope a session's own zone traffic carries: public outside content.
    [[nodiscard]] MapBroadcastScope SessionBroadcastScope(const MapSession& session) const;

    // The content group that partitions player visibility and broadcasts. A member of an
    // in-place duty stands in the public zone, so it keeps the public (zero) partition.
    [[nodiscard]] std::uint64_t PeerContentGroupId(const MapSession& session) const;

    // The scope an actor's tick output carries. Public unless a live content
    // instance owns its mob row.
    [[nodiscard]] MapBroadcastScope ActorBroadcastScope(std::uint32_t actorId) const;

    // Audience gate for unaddressed zone traffic. Addressed packets bypass it.
    [[nodiscard]] bool ReceivesBroadcastScope(
        std::uint32_t            sessionId,
        const MapBroadcastScope& senderScope) const;

    // The unaddressed-traffic audience for a scope, as of now. Callers whose
    // packets are produced by a hook resolve this first: the hook can move a
    // receiver out of the scope that its own output belongs to.
    [[nodiscard]] std::vector<std::uint32_t> ResolveBroadcastAudience(
        std::uint32_t                    zoneId,
        const MapBroadcastScope&         senderScope,
        std::uint32_t                    excludeSessionId,
        std::optional<CharacterPosition> sourcePosition,
        std::uint32_t                    sourceActorId = 0) const;

    // Delivers to an audience resolved earlier. Addressed packets still route
    // by targetId.
    void BroadcastToZoneAudience(
        std::uint32_t                    zoneId,
        std::vector<protocol::SubPacket> packets,
        std::vector<std::uint32_t>       audience);

    void DispatchZoneBatch(
        const std::vector<std::uint32_t>& zoneSessionIds,
        const std::vector<std::uint32_t>& broadcastAudience,
        std::uint32_t                     excludeSessionId,
        std::vector<protocol::SubPacket>  packets);

    // A tick has no packet cycle to splice a zone-in burst into, so a hook that
    // warps its owner leaves the arrival packets stranded on the local result.
    // Queue them for that owner's next drain, after the beat's own sends.
    void QueueZoneInSendsForSession(MapRuntimeResult& result, std::uint32_t sessionId);

    void BroadcastEmoteToPrivateAreaPeers(
        std::uint32_t              sourceSessionId,
        const CharacterCore&       sourceCharacter,
        const protocol::SubPacket& packet);

    [[nodiscard]] EventRuntimeResult EraseStatusEffectAndResyncTail(
        std::uint32_t  sessionId,
        std::uint32_t  actorId,
        CharacterCore& character,
        std::size_t    packedIndex);

    [[nodiscard]] static InPlaceRaisePreparation PrepareInPlaceRaise(
        const MapSession& session, bool suppressPenalty, std::uint64_t nowMillis);
    [[nodiscard]] InPlaceRaisePreparation PrepareInPlaceTonicRaise(
        const MapSession& session, std::uint64_t nowMillis);
    [[nodiscard]] bool ProjectInPlaceTonicRaiseStats(
        CharacterCore& character, const MapSession& recipient, const InPlaceRaisePreparation& pending, std::uint64_t nowMillis);

    [[nodiscard]] bool                                  TonicStatusCapacityAllows(const MapSession&                      recipient,
                                                                                  std::span<const CharacterStatusEffect> proposedRows) const;
    [[nodiscard]] std::optional<TonicRaisePresentation> PrepareTonicRaisePresentation(
        const MapSession& recipient, const InPlaceRaisePreparation& pending) const;

    [[nodiscard]] static bool TonicRaiseOwnedStateMatches(
        const MapSession& recipient, const InPlaceRaisePreparation& pending, bool applied, std::uint64_t weaknessGeneration, std::uint64_t brinkGeneration);
    [[nodiscard]] bool ApplyInPlaceTonicRaise(MapSession& recipient, const InPlaceRaisePreparation& pending, std::uint64_t nowMillis);
    [[nodiscard]] bool ApplyInPlaceTonicRaiseData(MapSession& recipient, const InPlaceRaisePreparation& pending, std::uint64_t nowMillis);

    [[nodiscard]] MapPlayerReviveResult ReviveSession(
        MapSession& session,
        bool        suppressPenalty,
        bool        warpHome);

    // Every KO release path shares this: the session leaves KO and no mob keeps the player hated.
    void ReleaseKnockout(MapSession& session);
    // Puts a player at zero HP into KO. False once gear wear loses the session.
    [[nodiscard]] bool KnockOutPlayer(MapSession*& session, std::uint64_t nowMillis, bool applyWear, bool mirrorToPeers, std::vector<protocol::SubPacket>& sends);
    // The deferred half of a KO'd Return: refill, release the KO and play the get-up.
    void CompleteReturnRevive(MapSession& session);

    [[nodiscard]] MapRuntimeResult ProcessClientSubPacket(const protocol::SubPacket& subPacket);

    [[nodiscard]] MapRuntimeResult RunPacketResult(
        MapPacketProcessorResult packetResult,
        std::uint32_t            sourceSessionId);

    [[nodiscard]] bool AppendPacketResult(
        MapRuntimeResult&        result,
        MapPacketProcessorResult packetResult);

    // GM chat-command dispatch: permission gate, Lua onTrigger, audit_gm.
    [[nodiscard]] bool ApplyGmCommandDispatch(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    // Normal map chat is authenticated from the live session and routed only
    // after command dispatch has consumed any GM-prefixed input.
    [[nodiscard]] bool ApplyPlayerChatDispatch(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    [[nodiscard]] std::optional<MapLuaCurrentTargetEntry> ResolveLuaCurrentTarget(
        const MapSession& session) const;

    [[nodiscard]] bool ApplyRuntimeIntents(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    [[nodiscard]] bool ApplySessionStarted(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    [[nodiscard]] bool ApplySessionEnd(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);
    [[nodiscard]] bool OwnsAirshipSessionEnd(const MapPacketProcessorEvent& event) const;

    // Streamed ids roll back on failure so unsent actors can be retried.
    [[nodiscard]] bool StreamNearbyZoneActors(
        MapRuntimeResult& result,
        MapSession&       session);

    // Removes candidates now past the removal radius. Public areas only.
    [[nodiscard]] bool PruneOutOfRangeStreamedActors(
        MapRuntimeResult&              result,
        MapSession&                    session,
        std::span<const std::uint32_t> candidateActorIds);

    // Removes streamed placements whose quest gate has closed. Deferred while an
    // event, parked coroutine or content group may still name the actor.
    [[nodiscard]] bool DespawnQuestGatedActors(
        MapRuntimeResult& result,
        MapSession&       session);

    // Streams placements whose quest gate has opened since the last pass.
    [[nodiscard]] bool StreamQuestGatedActors(
        MapRuntimeResult& result,
        MapSession&       session);

    void RebuildQuestGateIndex();

    // True when the actor is quest-gated and the session does not hold its quest.
    [[nodiscard]] bool IsQuestGateClosed(
        const MapSession& session,
        std::uint32_t     actorId) const;

    // Runs actor onSpawn hooks and appends their marker packets. Callers run it
    // after the actors' own packets so an offer marker lands after the
    // owned-quest ENpc overlay for the same actor.
    [[nodiscard]] bool DispatchActorSpawnHooks(
        MapRuntimeResult&              result,
        MapSession&                    session,
        std::span<const std::uint32_t> actorIds);

    // Re-runs the whole streamed roster's spawn hooks once a state change has
    // flipped offer eligibility, after re-deriving the owned-quest ENpcs when
    // the active class or its level changed. Deferred to the end of the request
    // so no Lua call is nested inside an action drain.
    void ConsumePendingActorSpawnHookRefresh(
        MapRuntimeResult& result,
        std::uint32_t     sessionId);

    [[nodiscard]] bool IsReadyPlayerVisibilitySession(const MapSession& session) const;

    void                        CaptureSeamlessPeerRetention(const MapSession& session, std::uint32_t destinationZoneId);
    [[nodiscard]] std::uint64_t SeamlessPeerRetentionNowMillis() const;
    [[nodiscard]] bool          HasSeamlessPeerRetentionForActor(std::uint32_t actorId) const;
    [[nodiscard]] bool          HasRetainedSeamlessPeer(const MapSession& first, const MapSession& second) const;

    // Ready peers in the same area, or mutually known public peers retained
    // after a boundary crossing, within the public AoI radius.
    [[nodiscard]] std::vector<std::uint32_t> CollectPlayerVisibilityPeers(
        const MapSession& session) const;

    // Peers that already know the player show the level they spawned with
    // until stateForAll carries the new one.
    void PublishPlayerLevelToPeers(const MapSession& session);

    [[nodiscard]] EventRuntimeResult PublishPlayerTitle(MapSession& session, std::uint32_t titleId);
    [[nodiscard]] bool               ApplyPlayerTitlePublication(MapRuntimeResult& result, const MapPacketProcessorEvent& event);

    [[nodiscard]] bool AppendPeerPlayerSpawn(
        std::vector<protocol::SubPacket>& sends,
        const MapSession&                 peerSession);

    // See docs/server/player-visibility.md for visibility diff and pending-send rules.
    [[nodiscard]] bool SyncPlayerVisibility(MapSession& session);

    void RemovePlayerFromAllKnowers(std::uint32_t actorId);

    // A trust and a viewer may know each other only a delay after the viewer's
    // ZoneInComplete, one second apart per trust in summon order.
    [[nodiscard]] bool IsTrustPairVisible(const MapSession& first, const MapSession& second) const;
    [[nodiscard]] bool PlaceTrust(MapSession& trust, const MapSession& leader);
    // Moves every trust of the leader to the leader's current area, hidden until the gate opens.
    void CarryTrusts(const MapSession& leader);
    // Erases every trace of a trust without messaging World.
    // worldRemovalObserved is true when World already dropped the trust, so its id is free at once.
    void RemoveTrustSession(std::uint32_t trustSessionId, bool worldRemovalObserved = false);
    // Frees retired trust ids a just-applied PartySync shows World dropped, and expired ones.
    void ReleaseRetiredTrustIds(const bahamut::ipc::PartySync& applied);
    // Despawns the leader's trusts when its session ends and returns the removals World is owed.
    [[nodiscard]] std::vector<bahamut::ipc::TrustRemove> DespawnTrustsOfEndingLeader(std::uint32_t leaderSessionId);
    // Despawns trusts that World's party no longer holds, after a PartySync.
    void DespawnDetachedTrusts(const std::vector<std::uint32_t>& trustsInParty);
    // The trusts whose currentParty is set.
    [[nodiscard]] std::vector<std::uint32_t> TrustsInParty() const;
    void                                     RefreshTrustVisibility(MapSession& trust);
    // Builds the loadout on a copy of the trust's character and installs it only when the stats
    // recalculate. Sends nothing. refill sets HP and MP to their new maximum.
    [[nodiscard]] bool ApplyTrustLoadout(MapSession& trust, const TrustLoadout& loadout, bool refill);
    // Sends the trust's appearance to the viewers that already know it.
    void BroadcastTrustAppearance(const MapSession& trust);

    // Walker bookkeeping per trust; the walker owns the step and stuck fields, the brain tick
    // owns the leader motion fields.
    struct TrustWalkState
    {
        std::uint64_t lastStepMillis = 0U;
        trust::Vec3   stuckAnchor;
        std::uint64_t stuckSinceMillis  = 0U;
        std::uint64_t pathRetryAtMillis = 0U;
    };

    // Brains run every 500 ms, the walker on every call. First step of TickCombat.
    void                      TickTrustBrains(std::uint64_t nowMillis);
    [[nodiscard]] trust::View BuildTrustView(const MapSession& trust, std::uint64_t nowMillis) const;
    void                      ApplyTrustIntent(
        MapSession&          trust,
        const trust::Intent& intent,
        std::uint64_t        nowMillis);
    // Walks toward memory.goal along the navmesh and faces goal.faceActorId on arrival; holds still
    // while casting; warps when stuck for 3 s.
    void StepTrust(MapSession& trust, const trust::Memory& memory, std::uint64_t nowMillis);
    // Warps the trust next to its leader and broadcasts the move. False when it cannot.
    bool WarpTrustToLeader(MapSession& trust, std::uint64_t nowMillis);
    // Runs once per tick before the trusts think; drops formations of leaders without trusts.
    void TickTrustFormations(std::uint64_t nowMillis);
    // Formation rank, formation goal and other trusts' melee slots for the trust's view.
    void FillTrustFormation(const MapSession& trust, trust::View& view, std::uint64_t nowMillis) const;
    // Navmesh queries for the trust's brain on its zone.
    [[nodiscard]] trust::Terrain TrustTerrain(const MapSession& trust) const;
    // Hazards (script hints and mob casts in progress) and the encounter state of the trust's area.
    void FillTrustEncounter(const MapSession& trust, trust::View& view, std::uint64_t nowMillis) const;
    // Fires onClassLevelChanged for a ready player whose class, level or job differs from the
    // last poll; the first poll after a zone-in only records.
    void               PollClassLevelChanges();
    [[nodiscard]] bool ApplyLuaPlayerSpawnTrust(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaPlayerDespawnTrust(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaPlayerSetTrustLoadout(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaPlayerOrderTrust(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] const QuestEnpcRegistry* SessionQuestEnpcRegistry() const;

    // Deletes client actors the session no longer records after a crossing.
    // Runs once the crossing's population is in clientSends.
    [[nodiscard]] bool AppendSeamlessKeepListMassDelete(
        MapRuntimeResult& result,
        MapSession&       session,
        std::size_t       crossingSendBaseOffset);

    [[nodiscard]] bool ApplyTargetState(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    [[nodiscard]] bool ApplyPlayerAwayStatus(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    [[nodiscard]] bool ApplyCountdown(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    [[nodiscard]] bool ApplyEventState(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    // Replays quest ENpc state after loading because the client drops early icon packets.
    [[nodiscard]] bool ApplyZoneInCompleteReestablish(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    [[nodiscard]] bool ApplyZoneInIntent(
        MapRuntimeResult& result,
        std::uint32_t     sessionId,
        MapRuntimeIntent  intent,
        bool              suppressCurrentContentGroupProjection = false);

    struct PrivateAreaWeather
    {
        std::uint32_t     zoneId = 0;
        MapBroadcastScope scope;
        std::uint16_t     weatherId = 0;
    };

    [[nodiscard]] bool                         HasPrivateAreaWeatherMembers(const PrivateAreaWeather& weather) const;
    [[nodiscard]] std::optional<std::uint16_t> PrivateAreaWeatherForSession(const MapSession& session, std::uint32_t zoneId) const;
    void                                       ReconcilePrivateAreaWeather(std::uint32_t zoneId);
    void                                       ReconcileZoneWeather(std::uint32_t zoneId, std::uint64_t nowMillis);
    [[nodiscard]] bool                         ApplyZoneInWeatherOverride(
        ZoneInDispatchPacketPlan& packetPlan,
        std::uint32_t             zoneId,
        MapSession&               session);

    [[nodiscard]] bool ApplyLuaIntent(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event,
        MapRuntimeIntent               intent);

    [[nodiscard]] bool ApplyLuaHook(
        MapRuntimeResult& result,
        MapLuaHookKind    hook,
        std::uint32_t     sessionId,
        std::uint32_t     zoneId);

    [[nodiscard]] bool ApplyKickRefusal(MapRuntimeResult& result, std::uint32_t sessionId);
    [[nodiscard]] bool ApplyPushAdmission(MapRuntimeResult& result, std::uint32_t sessionId);
    [[nodiscard]] bool ApplyEventEndRequest(MapRuntimeResult& result, std::uint32_t sessionId);
    [[nodiscard]] bool ArmRefusedGuildleveNotice(
        MapRuntimeResult& result,
        MapSession&       session,
        std::uint8_t      kind,
        std::string_view  eventName);
    [[nodiscard]] bool ApplyLuaEventStarted(
        MapRuntimeResult& result,
        std::uint32_t     sessionId,
        std::uint32_t     zoneId);

    [[nodiscard]] bool ApplyCommandRequest(
        MapRuntimeResult& result,
        std::uint32_t     sessionId);

    [[nodiscard]] MapCastBattleCommandResult AdmitBattleCommand(
        std::uint32_t sessionId, std::uint16_t commandId, std::uint32_t targetActorId, std::uint64_t nowMillis, bool playerInput, bool allowBuffer, bool probe = false);
    // probe runs every admission check and returns before the first mutation (trust dry run).
    [[nodiscard]] MapCastBattleCommandResult ProcessPlayerCommandRequest(
        std::uint32_t sessionId, std::uint16_t commandId, std::uint32_t targetActorId, std::uint64_t nowMillis, bool allowBuffer, bool probe = false);
    [[nodiscard]] MapBattleCommandTickResult ResolvePlayerBattleCommand(
        std::uint32_t sessionId, const BattleCommandRequest& request, std::uint64_t executionEpoch, std::uint64_t nowMillis);
    [[nodiscard]] MapBattleCommandTickResult DrainPendingPlayerBattleCommand(
        std::uint32_t sessionId, std::uint64_t nowMillis);
    void AppendBattleCommandRefusal(
        std::vector<protocol::SubPacket>& sends, std::uint32_t sessionId, std::uint16_t commandId, std::uint32_t targetActorId, MapCastBattleCommandError error);

    [[nodiscard]] MapBattleCommandTickResult ResolveWeaponSkillOrAbility(
        std::uint32_t               sessionId,
        const BattleCommandRequest& prevRequest);

    // Clears the target's recasts in the save, memory and client, after the save.
    [[nodiscard]] bool ApplyLuaPlayerResetRecasts(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Range, minimum range and height of a valid command, measured now.
    [[nodiscard]] bool FinalizeInRange(
        const BattleCommandRequest& request, const BattleCommandSpec& spec, const CharacterCore& caster) const;
    [[nodiscard]] bool CanFinalizeBattleCommand(
        std::uint32_t sessionId, const BattleCommandRequest& request) const;

    void                        PublishConfirmationOffer(MapSession& session, bool warp);
    void                        ApplyConfirmationAnswer(MapRuntimeResult& result, std::uint32_t sessionId, bool warp, std::uint32_t variation, std::uint32_t answer);
    void                        ClearConfirmationOffer(MapSession& session, bool warp);
    void                        ReconcileConfirmationOffers(MapSession& session, std::uint64_t nowMillis);
    [[nodiscard]] bool          ConfirmationOfferValid(const MapSession& session, const MapConfirmationOffer& offer, bool warp) const;
    [[nodiscard]] bool          CanReceivePartyTeleport(const MapSession& session, std::uint32_t aetheryteId) const;
    [[nodiscard]] std::uint32_t PublishPartyTeleportOffers(const MapSession& origin, std::uint32_t aetheryteId);

    [[nodiscard]] bool ApplyLuaEventUpdate(
        MapRuntimeResult& result,
        std::uint32_t     sessionId,
        std::uint32_t     zoneId);

    enum class CompanyShopDispatch
    {
        // Not a CompanyShop owner, or its held outcome is settled and inventory is ready.
        Proceed,
        // The same interaction stays unknown: skip dispatch and keep its hold and wait.
        Held,
        // The registration, event, wait or actor source changed during reload.
        Superseded
    };

    // Settles a held quest outcome before a CompanyShop dispatch, fresh or
    // resumed, builds its resolver and snapshot. Other owners proceed untouched.
    [[nodiscard]] CompanyShopDispatch PrepareCompanyShopDispatch(
        MapRuntimeResult& result,
        std::uint32_t     sessionId,
        std::uint32_t     zoneId,
        std::uint32_t     eventOwner);

    [[nodiscard]] bool ApplyLuaRuntimeStatus(
        MapRuntimeResult&    result,
        MapSession&          session,
        MapLuaRuntimeStatus& status);

    // Runs onGain or onLose for a player status whose catalog row declares
    // `script: modifier`; call it while the status is still live.
    void FireStatusModifierHook(
        MapSession&                       session,
        const StatusEffect&               effect,
        std::string_view                  hookName,
        std::vector<protocol::SubPacket>& sends);

    // The mob twin of FireStatusModifierHook: sign > 0 runs the holder's onGain,
    // sign < 0 its onLose, for a status whose row declares the mob holder. The
    // modifier changes and the enmity lock go to the mob, never to a session.
    void FireMobStatusModifierHook(
        MobState&           mob,
        const StatusEffect& effect,
        std::uint32_t       fullStatusId,
        int                 sign);
    // Settles the record of a status removed from a mob without its loss hook,
    // so the mob keeps no modifier or enmity lock the status gave it.
    void FinalizeMobStatusRecord(MobState& mob, std::uint32_t fullStatusId);
    // Logs a failed mob modifier hook once per status until a reload.
    void NoteMobModifierFailure(
        std::uint32_t      statusId,
        std::uint32_t      actorId,
        std::string_view   hookName,
        std::uint64_t      scriptGeneration,
        const std::string& message);

    // Applies one damage-over-time pulse from the holder's REGEN_DOWN modifier
    // when the 3 s clock is due, posting the damage rows to sends.
    void AppendPlayerDotPulse(
        MapSession&                       session,
        std::uint64_t                     nowMillis,
        std::vector<protocol::SubPacket>& sends);

    // Parks a yielded coroutine in the slot its wait kind names. A second
    // background waiter is refused: the parked one keeps the slot and the
    // refused coroutine is released with its client event. An event wait
    // records the expected Kick owner, type and name that may resume it.
    void StoreLuaEventCoroutineWait(
        MapSession&                session,
        const MapLuaRuntimeStatus& status);

    // Ends the EventStart the session just stamped without dispatching it,
    // then restores the foreground park's event as the current event.
    [[nodiscard]] bool EndStrayEventStartUnderPark(
        MapRuntimeResult&            result,
        MapSession&                  session,
        const MapEventCoroutineWait& wait);

    // Drops the background park of a waiter whose resume ran to completion.
    void ClearCompletedBackgroundPark(
        MapSession&                session,
        std::uint64_t              resumedCoroutineId,
        const MapLuaRuntimeStatus& status);

    // Clears one park slot. A background clear for any reason but
    // resume-complete also drops the stashed signals, because the waiter that
    // could have consumed them is gone. A teardown drops them from either slot.
    void ClearLuaEventCoroutineWait(
        MapSession&          session,
        MapCoroutineWaitSlot slot,
        std::string_view     reason,
        bool                 releaseCoroutine = true);

    // Suspension or replacement that keeps the duty waiter: the foreground and
    // timed waits belong to the client events being torn down, so both are
    // released and only the background waiter stays.
    void ClearLuaEventCoroutineWaitsForSuspension(
        MapSession&      session,
        std::string_view reason);

    // Teardown: all slots plus any stashed signals.
    void ClearLuaEventCoroutineWaits(
        MapSession&      session,
        std::string_view reason,
        bool             releaseCoroutine = true);

    // Clears the parks of a content area's run as the area ends: both slots
    // while its owner stands in that instance, otherwise only the parks last
    // made inside it.
    void ClearContentAreaRunWaits(
        MapSession&                session,
        const MapContentAreaState& contentArea,
        std::string_view           reason);

    void StashPendingLuaSignal(
        MapSession&      session,
        std::string_view signalName);

    void DeliverPendingLuaSignals(
        MapSession&       session,
        MapRuntimeResult& result);

    [[nodiscard]] bool ApplyLuaRuntimeActions(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        NpcRepairEventContext*     npcRepair = nullptr);

    [[nodiscard]] bool PreflightLuaRuntimeActions(
        MapRuntimeResult& result, const MapLuaRuntimeStatus& status, bool normalSpell = false);

    [[nodiscard]] bool ApplyLuaRuntimeAction(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action,
        NpcRepairEventContext*     npcRepair = nullptr);

    [[nodiscard]] bool ApplyLuaSetEventStatus(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaRunEventFunction(
        MapRuntimeResult&                result,
        const MapLuaRuntimeStatus&       status,
        const MapLuaRuntimeAction&       action,
        const std::vector<std::uint8_t>& encodedLuaParams);

    [[nodiscard]] bool ApplyLuaKickEvent(
        MapRuntimeResult&                result,
        const MapLuaRuntimeStatus&       status,
        const MapLuaRuntimeAction&       action,
        const std::vector<std::uint8_t>& encodedLuaParams);

    [[nodiscard]] bool ApplyLuaKickCommandEvent(
        MapRuntimeResult&                result,
        const MapLuaRuntimeStatus&       status,
        const MapLuaRuntimeAction&       action,
        const std::vector<std::uint8_t>& encodedLuaParams);

    [[nodiscard]] bool ApplyLuaEndEvent(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status);

    [[nodiscard]] bool ApplyLuaPlayerDoEmote(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerChangeMusic(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerChangeSpeed(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaZoneChangeWeather(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaContentActorSetTargetable(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaContentActorRefreshMapMarker(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaContentActorPlayAnimation(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaContentAreaBattleBoundary(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Records one trust hint on the owner's live area.
    [[nodiscard]] bool ApplyLuaContentAreaTrustHint(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaBattleCommandSetRecast(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaSendGameMessage(
        MapRuntimeResult&                result,
        const MapLuaRuntimeStatus&       status,
        const MapLuaRuntimeAction&       action,
        const std::vector<std::uint8_t>& encodedLuaParams);

    [[nodiscard]] bool ApplyLuaSendGameMessageCustomSender(
        MapRuntimeResult&                result,
        const MapLuaRuntimeStatus&       status,
        const MapLuaRuntimeAction&       action,
        const std::vector<std::uint8_t>& encodedLuaParams);

    [[nodiscard]] bool ApplyLuaSendGameMessageDisplayIdSender(
        MapRuntimeResult&                result,
        const MapLuaRuntimeStatus&       status,
        const MapLuaRuntimeAction&       action,
        const std::vector<std::uint8_t>& encodedLuaParams);

    [[nodiscard]] bool ApplyLuaSendMessage(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaItemPackageRemoveItemAtSlot(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaItemPackageRepairItem(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaItemPackageRepairItemNpc(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action,
        NpcRepairEventContext*     npcRepair);

    [[nodiscard]] bool ApplyLuaItemPackagePurchaseItem(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaItemPackageRemoveItem(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaItemPackageAddItem(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaEquipmentSet(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    void RouteStatusToHolder(
        std::uint32_t       holderSessionId,
        std::uint32_t       actingSessionId,
        EventRuntimeResult& statusResult);

    [[nodiscard]] bool ApplyLuaStatusEffectAdd(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaStatusEffectRemove(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaStatusEffectReplace(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaStatusEffectUpdate(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetHp(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetMaxHp(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetMp(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetMaxMp(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetTp(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetClassJobEffects(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerGrandCompany(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerRaise(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerReturnHome(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerRequestLinkshellOperation(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const MapLuaRuntimeAction&    action,
        const bahamut::ipc::IpcScope& actionScope);

    [[nodiscard]] bool ApplyLuaWorldManagerRequestTradeOffer(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const MapLuaRuntimeAction&    action,
        const bahamut::ipc::IpcScope& actionScope);

    [[nodiscard]] bool ApplyLuaWorldManagerRequestTradeCancel(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const bahamut::ipc::IpcScope& actionScope);
    [[nodiscard]] bool ApplyLuaWorldManagerRequestTradeAccept(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const MapLuaRuntimeAction&    action,
        const bahamut::ipc::IpcScope& actionScope);

    [[nodiscard]] bool ApplyLuaTradeAddItem(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaTradeCloseTransaction(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const bahamut::ipc::IpcScope& actionScope);

    [[nodiscard]] bool ApplyLuaCraftingStepResult(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaCraftingCompletion(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaSavedLocalGuildlevePresentation(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaSavedGuildlevePresentation(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaClearedGuildlevePresentation(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaCraftingFacilityPurchase(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaSynthesisExperiencePresentation(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaSpawnRetainer(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerSetPlayerLevel(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetClassJob(
        MapRuntimeResult&                   result,
        const MapLuaRuntimeStatus&          status,
        const MapLuaRuntimeAction&          action,
        bool                                persist            = true,
        const CharacterAttributeAllocation* pendingAllocation  = nullptr,
        bool                                updateStats        = true,
        const CharacterHotbar*              pendingHotbar      = nullptr,
        std::vector<protocol::SubPacket>*   pendingHotbarSends = nullptr);

    [[nodiscard]] bool ApplyLuaPlayerChangeJob(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Strips the buffs that fall off on a class or job change; each removal
    // reaches the owner and the party like any other status loss.
    void RemoveClassChangeStatuses(MapSession& session, std::vector<protocol::SubPacket>& sends);

    // Strips a player's LOSE_ON_AGGRO statuses when the mob newly gains enmity on them.
    void RemoveAggroStatuses(const MobState& mob, std::uint32_t holderActorId);

    // Plays the job-change effect for the owner and every visible peer.
    // kNoClassId plays the release effect.
    void PlayJobChangeEffect(MapSession& session, ClassId jobId, std::vector<protocol::SubPacket>& ownerSends);

    // Tells visible peers the class and job the owner now holds.
    void BroadcastClassJobToPeers(MapSession& session);

    [[nodiscard]] bool ApplyLuaPlayerSetBonusPointAllocation(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Spends one Keeper's Hymn to clear the current class's allocation. A
    // refusal changes nothing and still succeeds, so the calling event continues.
    [[nodiscard]] bool ApplyLuaPlayerResetBonusPointAllocation(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status);

    [[nodiscard]] bool ApplyLuaWorldManagerToggleImmortal(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerToggleGmBadge(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // The GM Behest verbs act on a site through the same internals the warden
    // uses and skip only the event-owner gate.
    [[nodiscard]] bool ApplyLuaWorldManagerGmBehest(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // GM accept charges the allowance like the publisher; the reset restore gives one back.
    [[nodiscard]] bool ApplyLuaWorldManagerGmAcceptGuildleve(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerGmRestoreGuildleveAllowance(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Saves a running Guildleve area's abandonment and finishes it before a warp leaves it.
    [[nodiscard]] bool FinishGuildleveAreaBeforeExit(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        MapSession&                session);

    // Numeric results are returned to the GuildleveBonusTreasureBox Lua template.
    enum class GuildleveBonusChestOpenResult
    {
        Opened        = 0,
        Full          = 1,
        AlreadyOpened = 2,
        NotEligible   = 3,
        Busy          = 4
    };
    [[nodiscard]] bool                          SpawnGuildleveBonusChest(MapRuntimeResult& result, const MapLuaRuntimeStatus& status, MapSession& session, MapContentAreaState& area, const MapDirectorState& director, std::uint64_t nowMillis);
    [[nodiscard]] GuildleveBonusChestOpenResult OpenGuildleveBonusChest(MapSession& session, std::uint32_t actorId);
    void                                        TickGuildleveBonusChest(MapSession& session, MapContentAreaState& area, std::uint64_t nowMillis);
    void                                        RescaleGuildleveEnemies(MapContentAreaState& area, std::uint16_t levelDrop);
    [[nodiscard]] bool                          JoinLeaderGuildleve(MapSession& member, bool checkOnly = false);
    [[nodiscard]] bool                          LinkLeaderGuildleve(MapSession& member, bool checkOnly = false);
    void                                        PayGuildleveHelperShare(MapContentAreaState& area, const MapDirectorState& master, const CharacterRegionalGuildleve& source, MapSession& member);
    [[nodiscard]] bool                          SyncGuildleveParticipants(MapSession& owner, MapContentAreaState& area, std::uint32_t memberSessionId = 0);
    [[nodiscard]] bool                          RemoveGuildleveParticipant(MapSession& member);
    // False while a failed run still has member saves to settle.
    bool               TickGuildleveParticipants(MapSession& owner, MapContentAreaState& area, std::uint64_t nowMillis);
    [[nodiscard]] bool HasGuildleveReservation(const MapSession& session, std::uint64_t nowMillis) const;
    void               RebindGuildleveReservation(MapSession& session);
    void               ReleaseSuspendedGuildleveSessions(std::uint64_t nowMillis);
    [[nodiscard]] bool ReconcileGuildleveHelperGather(MapSession& session);

    [[nodiscard]] bool ApplyLuaWorldManagerSpawnActor(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerDespawnActor(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Removes a battle NPC the caller's own unfinished content area spawned,
    // without a kill: the roster member counts as defeated, but no kill hook,
    // signal, dead state or corpse follows.
    [[nodiscard]] bool DespawnContentMob(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        std::uint32_t              actorId);

    void ReleaseMobPeerEnmityOn(
        std::uint32_t                     mobActorId,
        std::vector<protocol::SubPacket>& clientSends);

    // Spends the attacker's Collusion on a landed damaging hit and returns the
    // actor that takes that hit's enmity: a live source, else the attacker.
    [[nodiscard]] std::uint32_t SpendCollusion(
        std::uint32_t                     attackerActorId,
        MobState&                         mob,
        std::vector<protocol::SubPacket>& clientSends);

    // Returns one hold scope's unclaimed weaponskill flat enmity to its holder.
    void FlushHeldCollusionEnmity(std::uint64_t holdId);

    void CallMobForHelp(
        MobState&                         state,
        std::uint32_t                     targetActorId,
        std::vector<protocol::SubPacket>& clientSends,
        std::uint32_t                     inlineSessionId);

    // Combat entry for a mob that was not fighting: enmity gem on the
    // target, Active state trio, engaged nameplate, and a turn to face it.
    // `inlineSessionId` names the one session whose result carries clientSends;
    // zero means a broadcast that delivers packets addressed to each viewer.
    void AppendMobCombatEntry(
        MobState&                         state,
        std::optional<std::uint32_t>      targetActorId,
        std::vector<protocol::SubPacket>& clientSends,
        std::uint32_t                     inlineSessionId = 0);

    // Mob claim (map_runtime_claim.cpp). The first player to engage a mob holds
    // it for their party. Packets are addressed to each viewer's session.
    [[nodiscard]] bool                       IsMobClaimable(const MobState& state) const;
    [[nodiscard]] bool                       TryEstablishMobClaim(MobState& state, std::uint32_t claimantActorId);
    [[nodiscard]] std::vector<std::uint32_t> MobClaimAudience(const MobState& state);
    // Sends the monster group and the occupancy pair to viewers that lack the
    // claim. Returns the viewers it reached.
    [[nodiscard]] std::vector<std::uint32_t> AppendMobClaimOccupancy(
        MobState&                         state,
        std::span<const std::uint32_t>    sessionIds,
        std::vector<protocol::SubPacket>& sends);
    void AppendMobClaimHateType(
        const MobState&                   state,
        std::span<const std::uint32_t>    sessionIds,
        std::uint8_t                      hateType,
        std::vector<protocol::SubPacket>& sends);
    void ReleaseMobClaim(
        MobState&                         state,
        std::uint8_t                      hateType,
        std::vector<protocol::SubPacket>& sends);
    void ReconcileMobClaim(MobState& state, std::vector<protocol::SubPacket>& sends);
    // A retail KO corpse's fade burst; it also releases the claim the KO kept.
    void AppendRetailCorpseFade(MobState& state, std::vector<protocol::SubPacket>& sends);
    // This mob's own stop around a standing target that other mobs fight too;
    // empty when it fights the target alone or no stop near its bearing is usable.
    [[nodiscard]] std::optional<CharacterPosition> MeleeSpreadStop(
        MobState&                state,
        std::uint32_t            targetActorId,
        const CharacterPosition& targetPosition,
        double                   targetRadius,
        std::uint64_t            nowMillis);
    // Gives every viewer of a live unclaimed mob its monster group, so the
    // client has finished the group's /_init before any claim arrives.
    void SyncMonsterGroupAudience(MobState& state, std::vector<protocol::SubPacket>& sends);
    // Monster groups (map_runtime_claim.cpp): one per pack, kept across kills
    // and resets until the last member despawns.
    [[nodiscard]] MonsterGroup* FindMonsterGroup(std::uint64_t groupId);
    MonsterGroup&               EnsureMonsterGroup(MobState& state);
    // A mob linking to a claimed leader joins the leader's group.
    void JoinMonsterGroup(MobState& helper, const MobState& leader);
    // Brings the viewer's copy of the group (header, occupancy) up to date.
    // False when the viewer has none of its members spawned.
    [[nodiscard]] bool SyncMonsterGroupViewer(
        MonsterGroup&                     group,
        const MapSession&                 session,
        std::uint32_t                     mobActorId,
        std::vector<protocol::SubPacket>& sends);
    // Call after the mob's 0x00CB: drops it from its group and deletes the
    // group with its last member. Null sends queue per viewer.
    void ReleaseMonsterGroupMember(
        std::uint32_t                     mobActorId,
        std::vector<protocol::SubPacket>* sends);
    // Field battle music follows the claim: the zone's battle track when a
    // claimed mob first fights the player, its field track after the last one.
    // Null when the session's zone has no battle track or content owns the music.
    [[nodiscard]] const ZoneDefinition* FieldBattleMusicZone(const MapSession& session) const;
    void                                AppendBattleMusicStart(
        const MobState&                   state,
        std::uint32_t                     characterId,
        std::vector<protocol::SubPacket>& sends);
    void TickBattleMusic(std::uint64_t nowMillis);
    // The holder when present, else a present holder party member, else zero.
    [[nodiscard]] std::uint32_t ClaimCreditActorId(const MobState& state) const;
    [[nodiscard]] bool          AppendMonsterGroupInit(
        MapSession&                       session,
        std::uint64_t                     echoedGroupId,
        std::vector<protocol::SubPacket>& sends);
    enum class MobTickPhase
    {
        All,
        Combat,
        Maintenance
    };
    void                           TickMobs(std::uint64_t nowMillis, MobTickPhase phase);
    [[nodiscard]] MapMobTickResult TickMobAt(
        std::uint32_t mobActorId,
        std::uint64_t nowMillis,
        MobTickPhase  phase);
    // ALLY_ASSIST allies: join the fight a player started and drop foes no party player hates.
    void StepAllyAssist(MobState& state);
    // An assisting ally's home follows it, so a won fight never walks it back.
    void                           RehomeAlly(MobState& state, bool fought);
    [[nodiscard]] MapMobTickResult TickMobAtBody(
        std::uint32_t mobActorId,
        std::uint64_t nowMillis,
        MobTickPhase  phase);
    std::uint64_t                                   monsterGroupSequence_ = 0;
    std::uint32_t                                   monsterGroupCounter_  = 0;
    std::unordered_map<std::uint64_t, MonsterGroup> monsterGroups_;

    // One melee spread solution per target per tick, shared by every mob on it,
    // so none chases another's old stop.
    struct MeleeSpreadSolution
    {
        std::uint64_t                                              solvedAtMillis = 0;
        std::unordered_map<std::uint32_t, battle::MeleeSpreadStop> stops;
    };

    std::unordered_map<std::uint32_t, MeleeSpreadSolution> meleeSpreads_;

    // The actor member in the caller-owned unfinished contentAreaId, or null.
    [[nodiscard]] MapContentActorState* FindCallerContentMember(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint32_t contentAreaId);

    [[nodiscard]] bool ApplyLuaWorldManagerSetActorState(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetNpcLinkshellState(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] std::uint64_t PartyMarkKey(const MapSession& session) const;
    [[nodiscard]] std::uint32_t PartySignValue(std::uint64_t partyKey, std::uint32_t actorId) const;
    // Drops the marks a despawned actor held.
    void               ForgetPartyTargetMarks(std::uint32_t actorId);
    void               PruneOrphanedPartyTargetMarks();
    [[nodiscard]] bool ApplyLuaPlayerSetAway(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool RefreshAwayStatus(std::vector<protocol::SubPacket>& sends, MapSession& session);
    [[nodiscard]] bool ApplyLuaPlayerSetPartySign(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSimulateBattleNpcKill(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerSpawnAmbientMob(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerDespawnAmbientMob(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaDirectorCreate(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const MapLuaRuntimeAction&    action,
        std::span<const std::uint8_t> encodedLuaParams);

    [[nodiscard]] bool ApplyLuaContentAreaCreate(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const MapLuaRuntimeAction&    action,
        std::span<const std::uint8_t> encodedLuaParams);

    [[nodiscard]] bool ApplyLuaContentAreaSpawnActor(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaCaravan(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Pays every pending caravan part the player can take now. A part that
    // cannot be paid or saved stays pending.
    void SettleCaravanPayment(MapSession& session, bool greensOnly, std::vector<protocol::SubPacket>& sends);

    // Presents an in-place area's battle NPC to the public zone. Duty members
    // receive its spawn at any distance; everyone else streams it by range.
    [[nodiscard]] bool PresentInPlaceContentActor(
        MapContentAreaState&        contentArea,
        const MapContentActorState& actor);

    // Removes the live actors of the session's unfinished in-place areas from
    // the public zone while leaving the area records in place.
    void DespawnInPlaceContentActors(const MapSession& session);

    [[nodiscard]] bool ApplyLuaContentAreaSpawnBattleNpc(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaContentAreaEngageBattleNpc(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorSetHp(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorMoveTo(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorAddBaseEnmity(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorEnmityCut(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorSetMobMod(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaContentActorSetMod(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorUseSkillAt(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorEngage(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorClearEnmity(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorSetAttackable(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorSetSubStatMode(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorSetSubStatGuard(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorSetChant(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorAddAutoAttack(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorClearAutoAttacks(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorRemoveEnmity(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentActorPlayAction(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentAreaContentFinished(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaContentAreaContentFailed(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool AppendContentBattleCompleteOnRosterCleared(
        std::uint32_t                     deadActorId,
        std::vector<protocol::SubPacket>& clientSends,
        std::uint32_t                     deferForSessionId);
    [[nodiscard]] std::uint32_t FindContentAreaOwnerSessionId(
        std::uint32_t contentActorId) const;

    // Packets for the member whose session is inlineSessionId go into `sends`.
    // Other members' packets are queued for their own sessions.
    [[nodiscard]] bool DistributeExperiencePoints(
        const MobState&                   mob,
        MapSession&                       killer,
        std::uint64_t                     nowMillis,
        std::vector<protocol::SubPacket>& sends,
        std::uint32_t                     inlineSessionId);
    void RefreshRestedExperienceRate(CharacterCore& character) const;
    void AccrueRestedExperience(
        MapSession&   session,
        std::uint64_t nowMillis,
        bool          queueClientUpdate);

    // Lowest free slot in the zone's pool. No value once the pool is full.
    [[nodiscard]] std::optional<std::uint32_t> AllocateContentInstanceSlot(
        std::uint32_t zoneId);
    void ReleaseContentInstanceSlot(std::uint32_t zoneId, std::uint32_t instanceSlot);
    // Fires the area's optional onDestroy once, while it is still live. A hook
    // failure is logged and never blocks the teardown.
    void FireContentDestroy(const MapSession& session, const MapContentAreaState& area);
    // Accepted session disposal: fires each unfinished area's onDestroy, removes the session's owned
    // mob rows, then frees its unfinished normal slots.
    // Returns the retry timers its abandoned raids saved.
    std::vector<std::pair<std::uint8_t, std::uint32_t>> CloseNormalSessionContent(const MapSession& session);

    [[nodiscard]] bool TickSelectedThaumaturgeCast(
        MobState& state, std::uint32_t observerSessionId, std::uint32_t targetActorId, std::uint64_t nowMillis, std::vector<protocol::SubPacket>& sends);

    [[nodiscard]] bool HasAffordableListSpell(const MobState& state) const;

    [[nodiscard]] bool TickCasterCast(
        MobState&                         state,
        std::uint32_t                     observerSessionId,
        std::uint32_t                     targetSessionId,
        std::uint32_t                     targetActorId,
        double                            rangeGap,
        std::uint64_t                     nowMillis,
        std::vector<protocol::SubPacket>& sends);
    [[nodiscard]] bool ApplyLuaActorChangeState(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetMod(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestNextPhase(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestSetFlag(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestIncCounter(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestSetCounter(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestClearData(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestClearFlags(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestNewNpcLsMsg(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestReadNpcLsMsg(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestEndNpcLsMsgs(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerAddQuest(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerCompleteQuest(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerAbandonQuest(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerRemoveCompletedQuest(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool DispatchBNpcKillToSession(
        MapSession&       session,
        std::uint32_t     zoneId,
        std::string_view  zoneName,
        std::uint32_t     bnpcClassId,
        MapRuntimeResult& result);

    [[nodiscard]] bool ApplyLuaPlayerAddExp(
        MapRuntimeResult&                   result,
        const MapLuaRuntimeStatus&          status,
        const MapLuaRuntimeAction&          action,
        std::span<const InventoryOperation> inventoryOperations = {},
        InventorySaveResult*                outcome             = nullptr);

    [[nodiscard]] bool PrepareLeveledCharacter(
        const CharacterCore&           character,
        const PendingPlayerExperience& pending,
        std::optional<CharacterCore>&  leveledCharacter);

    // Live application and client packets for an EXP award that already saved.
    [[nodiscard]] bool PublishPlayerExperience(
        MapRuntimeResult&                   result,
        const MapLuaRuntimeStatus&          status,
        MapSession&                         ownerSession,
        const PendingPlayerExperience&      pending,
        const std::optional<CharacterCore>& nextCharacter);

    [[nodiscard]] bool ApplyPlayerExperience(
        MapRuntimeResult& result, const MapLuaRuntimeStatus& status, const MapLuaRuntimeAction& action, MapSession& ownerSession);

    [[nodiscard]] bool ApplyPlayerExperienceWithItems(
        MapRuntimeResult& result, const MapLuaRuntimeStatus& status, const MapLuaRuntimeAction& action, MapSession& ownerSession, const ExperienceItemOutcome& outcome, std::vector<protocol::SubPacket>& inventoryClientSends, InventorySaveResult& resultCode);

    [[nodiscard]] bool                         RecoverGuildleveReward(MapRuntimeResult& result, std::uint32_t sessionId);
    [[nodiscard]] MapLuaGuildleveRewardHandler MakeGuildleveRewardHandlerForSession(
        MapRuntimeResult& result, const MapSession& session, std::uint32_t eventOwner);

    [[nodiscard]] bool AppendPlayerStatProperties(
        std::vector<protocol::SubPacket>& sends, const MapSession& ownerSession);

    // Berserk gains a stack per landed physical hit; a Rampage critical heals the
    // holder and returns the row that shows it. A false addBerserkStack skips the stack.
    [[nodiscard]] std::optional<protocol::map::CommandResult> ApplyPlayerHitStances(
        MapSession& session, const ActionResult& row, BattleCommandType type, std::uint32_t hitAmount, bool addBerserkStack, std::vector<protocol::SubPacket>& sends);

    [[nodiscard]] bool ReconcileGuildleveGatherAction(MapSession& session);

    [[nodiscard]] bool ApplyLuaPlayerEquipAbility(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerAbilityPlacement(
        MapRuntimeResult&          result,
        MapSession&                session,
        ClassId                    classId,
        std::uint16_t              widgetSlot,
        std::uint32_t              commandId,
        bool                       automatic,
        const MapLuaRuntimeStatus* status);

    // False once the session ended during a placement's hotbar save.
    bool EquipUnlockedCommandsAtLevel(
        MapRuntimeResult& result,
        MapSession&       session,
        ClassId           classId,
        std::uint16_t     atLevel);

    // Every command the character's class levels (and the worn job) have unlocked.
    [[nodiscard]] std::vector<std::uint32_t> LearnedCommandIds(
        const CharacterCore& character) const;

    [[nodiscard]] bool ApplyLuaPlayerSetVar(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerIncrementVar(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetVarExpiration(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerClearVarsWithPrefix(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSetLocalVar(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerGraphicChange(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerSendAppearance(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaPlayerSetGearHidden(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestCompletionCheck(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        MapSession&                   session,
        const CharacterScenarioQuest& quest);

    [[nodiscard]] bool ApplyLuaQuestTransition(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaQuestOutcome(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Shared tail of a saved settlement: completion message, ENpc clears,
    // live quest removal, the settled onCompleteQuest hook and the journal clear.
    void PublishQuestOutcomeCompletion(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        MapSession&                session,
        std::uint32_t              questId,
        std::uint16_t              slot,
        bool                       invokeHook = true);

    // False once the session ended during the level-up's command placement.
    [[nodiscard]] bool AppendRecoveredLevelUp(
        MapRuntimeResult& result,
        MapSession&       session,
        ClassId           classId,
        std::uint16_t     priorLevel,
        std::uint16_t     newLevel);
    // A CharVar write that reaches the quest under an unknown settlement.
    [[nodiscard]] static bool WritesHeldQuestVar(const MapSession& session, const MapLuaRuntimeAction& action);
    // The inventory and EXP holds a settlement must respect before it writes.
    [[nodiscard]] bool QuestOutcomeAdmissible(const MapSession& session, const CharacterCore& copy) const;

    // Settles a held Unknown quest save from the saved rows. Returns
    // true when the hold is released; a saved outcome is published once.
    [[nodiscard]] bool ResolveQuestOutcomeReload(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        MapSession&                session);

    [[nodiscard]] bool PersistLuaScenarioQuest(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        std::uint32_t                 characterId,
        const CharacterScenarioQuest& quest,
        std::string_view              actionName);

    [[nodiscard]] bool ApplyLuaDirectorAdd(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaDirectorSetLogin(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaDirectorStart(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const MapLuaRuntimeAction&    action,
        std::span<const std::uint8_t> encodedLuaParams);

    [[nodiscard]] bool ApplyLuaDirectorAddMember(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaDirectorStartContentGroup(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);
    [[nodiscard]] bool ApplyLuaGuildleveContentAreaCreate(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] MapLuaGuildleveInteractionHandler MakeGuildleveInteractionHandlerForSession(
        MapRuntimeResult& result, const MapSession& owner, std::uint32_t eventOwner);

    [[nodiscard]] bool ApplyLuaGuildleveDirectorCreate(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaGuildleveStart(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaGuildleveSync(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaGuildleveUpdateAim(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaGuildleveUpdateMarkers(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaGuildleveUpdateWork(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool SaveGuildleveTerminal(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        MapSession&                session,
        MapDirectorState&          director);

    [[nodiscard]] bool ApplyLuaGuildleveEnd(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaGuildleveAbandon(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaGuildleveLowerDifficulty(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaDirectorEnd(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyZoneInRuntimeActions(
        MapRuntimeResult&                            result,
        std::span<const ZoneInDispatchRuntimeAction> actions,
        bool                                         suppressCurrentContentGroupProjection,
        std::size_t                                  zoneInClientSendBaseOffset,
        bool&                                        replanRequested);

    [[nodiscard]] bool AppendForcedInstanceActorSpawn(
        MapRuntimeResult&                  result,
        MapSession&                        session,
        const ZoneInDispatchRuntimeAction& action);

    [[nodiscard]] bool AppendAmbientMobSpawn(
        MapRuntimeResult&                  result,
        MapSession&                        session,
        const ZoneInDispatchRuntimeAction& action);

    [[nodiscard]] const AmbientMobSpawn* FindAmbientMobDefinitionByActorId(
        std::uint32_t actorId) const;
    [[nodiscard]] const AmbientMobSpawn* ResolveAmbientMobDefinitionForSession(
        std::uint32_t bnpcId,
        std::uint32_t sessionId);
    [[nodiscard]] const MapContentAreaState* FindLiveAmbientContentArea(
        std::uint64_t contentInstanceId) const;
    [[nodiscard]] AmbientMobSpawn MakeAmbientMobInstanceSpawn(
        const AmbientMobSpawn&     definition,
        const MapContentAreaState& area) const;
    [[nodiscard]] MapBroadcastScope AmbientMobBroadcastScope(
        const AmbientMobSpawn& definition) const;
    [[nodiscard]] std::uint16_t AmbientMobWeather(std::uint32_t zoneId) const noexcept;
    [[nodiscard]] bool          AmbientMobConditionsEligible(
        const AmbientMobSpawn& definition,
        std::uint64_t          nowMillis) const noexcept;
    [[nodiscard]] bool SpawnAmbientMobDefinition(
        const AmbientMobSpawn& definition,
        std::uint64_t          nowMillis,
        bool                   ignoreConditions);
    [[nodiscard]] bool DespawnAmbientMobDefinition(
        const AmbientMobSpawn& definition,
        bool                   conditionEnded,
        bool                   broadcastToZone);
    void RemoveAmbientMobSpawn(std::uint32_t actorId);
    // Sessions in broadcastAudience take the remove from the caller's zone
    // broadcast. Every other session that streamed the actor gets it directly.
    void RemoveActorFromStreams(
        std::uint32_t                     actorId,
        const protocol::SubPacket*        removePacket       = nullptr,
        std::uint32_t                     immediateSessionId = 0,
        std::vector<protocol::SubPacket>* immediateSends     = nullptr,
        const std::vector<std::uint32_t>* broadcastAudience  = nullptr);
    void ReconcileAmbientMobSpawns(std::uint64_t nowMillis);
    void ReconcileAmbientMobInstances(std::uint64_t nowMillis);
    void ReconcileAmbientMobSlots(std::uint64_t nowMillis);
    void ScheduleAmbientMobRespawn(
        const AmbientMobSpawn& definition,
        std::uint64_t          nowMillis,
        std::uint64_t          registrationGeneration);

    [[nodiscard]] bool AppendCurrentContentAreaActorSpawn(
        MapRuntimeResult&                  result,
        MapSession&                        session,
        const ZoneInDispatchRuntimeAction& action);

    // Late-spawns content actors a session never received at zone-in.
    [[nodiscard]] bool StreamCurrentContentAreaActors(
        MapRuntimeResult& result,
        MapSession&       session);

    [[nodiscard]] const MapContentAreaState* FindActiveStarterContentArea(
        const MapSession& session,
        std::uint32_t     zoneId) const;

    // The content area whose actors a session in zoneId is shown: an area with
    // spawn data, its owned guildleve area, or else the live area its instance
    // stamps name.
    [[nodiscard]] const MapContentAreaState* FindCurrentContentArea(
        const MapSession& session,
        std::uint32_t     zoneId) const;

    // The owner's live area a party participant was admitted into. With
    // requireArrival the participant must also carry the area's instance stamps.
    [[nodiscard]] const MapContentAreaState* ResolveParticipantArea(
        const MapSession& session,
        bool              requireArrival = true) const;
    // The session's current content group, a participant's being its owner's.
    [[nodiscard]] const MapContentGroupState* ResolveSessionContentGroup(
        const MapSession& session) const;
    // Party admission for a party content create; nothing changes on refusal.
    // sourceZoneId is the zone the owner and party stand in, not the content zone.
    [[nodiscard]] bool AdmitContentParticipants(
        const MapSession&           owner,
        const MapLuaRuntimeAction&  action,
        std::uint32_t               sourceZoneId,
        std::uint32_t               directorActorId,
        std::vector<std::uint32_t>& admittedSessionIds,
        std::string&                refusal) const;
    void RegisterContentParticipants(
        MapSession&                       owner,
        std::uint32_t                     contentAreaId,
        std::uint8_t                      maxPartySize,
        const std::vector<std::uint32_t>& admittedSessionIds);
    // Moves the owner's admitted participants into the area the owner just entered.
    // A pre-warp kick the owner got is repeated for each participant.
    void WarpContentParticipants(
        std::uint32_t              ownerSessionId,
        std::uint32_t              contentAreaId,
        const MapLuaRuntimeAction& action,
        const protocol::SubPacket* ownerKick = nullptr);
    void DetachContentParticipation(
        MapSession&      session,
        std::string_view reason);
    // Sends each living listed participant still linked to the area back to where
    // it joined, and detaches the rest. A failed return is recorded for a retry.
    void ReturnContentParticipants(
        std::uint32_t                      ownerSessionId,
        std::uint64_t                      ownerRegistrationGeneration,
        std::uint32_t                      contentAreaId,
        std::vector<MapContentParticipant> participants,
        std::string_view                   reason);
    // The zone change detaches the participant, and may fail after that detach.
    [[nodiscard]] bool TryReturnContentParticipant(
        MapSession&              member,
        std::uint32_t            zoneId,
        const CharacterPosition& position);
    void RetryPendingParticipantReturns();

    // Kept apart from the participation link, which a failing zone change may already have dropped.
    struct PendingParticipantReturn
    {
        std::uint64_t     registrationGeneration = 0;
        std::uint32_t     zoneId                 = 0;
        CharacterPosition position;
    };

    std::unordered_map<std::uint32_t, PendingParticipantReturn> pendingParticipantReturns_;
    // Moves the packets a call appended after the given offsets to another session.
    void RouteResultTailToSession(
        MapRuntimeResult& result,
        std::size_t       clientSendStart,
        std::size_t       zoneSendStart,
        std::uint32_t     targetSessionId);

    struct GenericVarCache
    {
        std::uint32_t                                                characterId     = 0;
        std::uint64_t                                                mapGeneration   = 0;
        std::uint64_t                                                worldGeneration = 0;
        std::vector<CharacterVar>                                    vars;
        std::set<std::string>                                        names;
        std::set<std::string>                                        nativeWrites;
        std::unordered_map<std::string, std::optional<CharacterVar>> previous;
    };

    struct OuterGenericVars
    {
        GenericVarTransactionContext                       transaction{ true, false };
        std::unordered_map<std::uint32_t, GenericVarCache> caches;
    };

    std::optional<OuterGenericVars> outerGenericVars_;

    [[nodiscard]] std::vector<CharacterVar>& GenericVarView(MapSession& session);
    [[nodiscard]] bool                       RecoverGenericVars(MapSession& session);
    [[nodiscard]] bool                       ApplyGenericVarChange(
        MapRuntimeResult& result, const MapLuaRuntimeStatus& status, const MapLuaRuntimeAction& action, GenericVarOperation operation, std::int32_t value, std::uint32_t expiry, const std::function<void(std::vector<CharacterVar>&)>& change);
    [[nodiscard]] std::function<void()> OverlayGenericVarsForHook(std::uint32_t sessionId);
    void                                FinishOuterGenericVars(bool committed, bool unknown);
    void                                RecordNativeVarWrite(MapSession& session, const std::string& name);

    struct WorldPartySnapshot
    {
        std::uint64_t mapGeneration   = 0;
        std::uint64_t worldGeneration = 0;
        MapPartyState party;
    };

    // Where a loot-list release happened: its party members must still be here to receive.
    struct LootListArea
    {
        std::uint32_t              zoneId = 0;
        std::optional<std::string> privateArea;
        std::uint32_t              privateAreaType   = 0;
        std::uint64_t              contentInstanceId = 0;
    };

    struct NormalLootRecord
    {
        std::uint32_t                                     sessionId       = 0;
        std::uint32_t                                     characterId     = 0;
        std::uint64_t                                     mapGeneration   = 0;
        std::uint64_t                                     worldGeneration = 0;
        std::shared_ptr<const data::mobs::LootDefinition> loot;
        std::uint64_t                                     partyGroupId = 0U;
        std::vector<std::uint32_t>                        partyCandidates;
        std::unordered_set<std::uint32_t>                 crystalCandidates;
        bool                                              selected        = false;
        bool                                              won             = false;
        bool                                              planPending     = false;
        bool                                              refusePartial   = false;
        bool                                              capacityRefused = false;
        bool                                              partyAward      = false;
        bool                                              lootListAward   = false;
        std::uint8_t                                      quality         = 1U;
        LootListArea                                      lootListArea;
        std::vector<std::uint32_t>                        lootListCandidates;
        // A raid coffer fills the opener's loot list (package 4), held items included.
        bool                                   toLootList  = false;
        std::uint8_t                           brokenParts = 0U;
        std::shared_ptr<NormalLootTransaction> transaction = std::make_shared<NormalLootTransaction>();
    };

    [[nodiscard]] static std::array<std::uint32_t, 4> NewNormalLootNonce();
    void                                              CapturePartyCrystalEligibility(const MobState& mob, std::uint32_t attacker);
    // killer, the kill's credited player, takes a Behest or leve drop the attacker cannot.
    [[nodiscard]] std::shared_ptr<NormalLootRecord> CaptureNormalLoot(
        MobState& mob, std::uint32_t attacker, bool crystalEligible, std::uint32_t killer, bool killerCrystalEligible);
    // The live guildleve area that owns mob; its run shares the mob's drops. Null for any other mob.
    [[nodiscard]] const MapContentAreaState* GuildleveLootArea(const MobState& mob) const;
    // The party world last confirmed for session, or null while the live party differs from it.
    [[nodiscard]] const MapPartyState* ConfirmedLootParty(const MapSession& session) const;
    // The members of party admitted to a drop at origin: those in source's area and range, and source.
    [[nodiscard]] std::vector<std::uint32_t>              PartyLootCandidates(const MapSession& source, const MapPartyState& party, const CharacterPosition& origin, const std::function<bool(std::uint32_t)>& admits) const;
    [[nodiscard]] bool                                    ApplyLuaReleaseCofferLoot(MapRuntimeResult& result, const MapLuaRuntimeStatus& status, const MapLuaRuntimeAction& action);
    void                                                  SelectNormalLoot(const std::shared_ptr<NormalLootRecord>& record);
    [[nodiscard]] bool                                    RetryNormalLootRecord(const std::shared_ptr<NormalLootRecord>& record);
    [[nodiscard]] bool                                    SettleNormalLootForAdmission(std::uint32_t characterId);
    void                                                  RefreshNormalLootHold(std::uint32_t characterId);
    const std::array<std::uint32_t, 4>                    normalLootNonce_ = NewNormalLootNonce();
    std::mt19937_64                                       normalLootRandom_{ std::random_device{}() };
    std::function<double()>                               normalLootDraw_;
    std::mt19937_64                                       raiseItemRandom_{ std::random_device{}() };
    std::function<double()>                               raiseItemDraw_;
    std::uint64_t                                         guildleveChestReceiptGeneration_ = 0;
    std::unordered_map<std::uint32_t, WorldPartySnapshot> worldPartySnapshots_;
    // Target mark holders keyed by party group, indexed from mark id 100.
    static constexpr std::uint32_t                                  kFirstTargetMarkId = 100;
    std::unordered_map<std::uint64_t, std::array<std::uint32_t, 8>> partyTargetMarks_;
    // Each leader's trusts in summon order.
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> trustsByLeader_;

    // Trusts removed after reaching a party whose World removal is not yet observed, per leader.
    struct RetiredTrustId
    {
        std::uint32_t trustId         = 0U;
        std::uint64_t groupId         = 0U;
        std::uint64_t expiresAtMillis = 0U;
    };

    std::unordered_map<std::uint32_t, std::vector<RetiredTrustId>> retiredTrustIds_;
    // Last clock a trust call supplied; stamps retirements made without one.
    std::uint64_t                                     trustClockMillis_ = 0U;
    std::unordered_map<std::uint32_t, trust::Memory>  trustBrains_;
    std::unordered_map<std::uint32_t, TrustWalkState> trustWalk_;
    // Keyed by leader session id.
    std::unordered_map<std::uint32_t, trust::Formation> trustFormations_;
    // Sessions whose party bonus found no free status slot; retried on the status tick.
    std::unordered_set<std::uint32_t>                                  partyBonusRetry_;
    std::unordered_map<std::string, std::shared_ptr<NormalLootRecord>> normalLoot_;

    struct PartyCrystalEligibility
    {
        std::uint64_t                     mobGeneration = 0U;
        std::unordered_set<std::uint32_t> eligibleMembers;
    };

    // Pre-EXP predicates survive reward callbacks until loot capture consumes them.
    std::unordered_map<std::uint32_t, PartyCrystalEligibility> partyCrystalEligibility_;

    struct PartyLootRecord
    {
        struct Presentation
        {
            std::uint32_t sessionId       = 0U;
            std::uint64_t mapGeneration   = 0U;
            std::uint64_t worldGeneration = 0U;
            std::uint64_t identity        = 0U;
        };

        std::uint64_t                                   groupId = 0U;
        data::mobs::LootDrop                            drop;
        std::string                                     itemName;
        PartyLootResponses                              responses{ {}, 0U };
        std::size_t                                     nextCandidate = 0U;
        bool                                            settling      = false;
        std::shared_ptr<NormalLootRecord>               award;
        std::unordered_map<std::uint32_t, Presentation> presentations;
    };

    void                                                                                  CreatePartyLoot(const NormalLootRecord& source);
    [[nodiscard]] static bool                                                             HoldsPartyLootSlot(const PartyLootRecord& record, const PartyLootParticipant& member);
    [[nodiscard]] bool                                                                    HasPartyLootView(std::uint32_t characterId) const;
    [[nodiscard]] std::size_t                                                             PartyLootListedCount(const MapSession& session) const;
    [[nodiscard]] std::vector<std::pair<std::uint64_t, std::shared_ptr<PartyLootRecord>>> HeldPartyLootOffers(std::uint32_t characterId) const;
    [[nodiscard]] std::optional<std::uint16_t>                                            PartyLootOfferSlot(const MapSession& session, std::uint64_t recordKey) const;
    [[nodiscard]] bool                                                                    PartyLootListExceedsCapacity(const CharacterCore& character, std::uint32_t characterId) const;
    void                                                                                  ReconcilePartyLootViews();
    void                                                                                  PublishPartyLoot(std::uint32_t characterId, bool replayResponse = false);
    void                                                                                  AnnouncePartyLoot(const PartyLootRecord& record, const std::string& message);
    void                                                                                  ReconcilePartyLootMembership(const bahamut::ipc::PartySync& message);
    [[nodiscard]] bool                                                                    ApplyPartyLootCommand(MapRuntimeResult& result, MapSession& session, const MapLuaRuntimeParamDecodeResult& input);
    [[nodiscard]] bool                                                                    ApplyLootListTransfer(MapRuntimeResult& result, MapSession& session, const MapLuaRuntimeParamDecodeResult& input);
    [[nodiscard]] std::optional<MapRuntimeResult>                                         ProcessPartyLootPackageRequest(const protocol::SubPacket& packet);
    [[nodiscard]] std::vector<protocol::SubPacket>                                        PartyLootPackets(const MapSession& session);
    [[nodiscard]] bool                                                                    PartyLootExclusiveBlocked(std::uint32_t characterId, std::uint32_t itemId) const;
    std::unordered_map<std::uint64_t, std::shared_ptr<PartyLootRecord>>                   partyLoot_;
    std::function<std::uint16_t()>                                                        partyLootLotDraw_;
    // Rows the client last received in the loot package: listed ids, then offer identities.
    std::unordered_map<std::uint32_t, std::vector<std::uint64_t>> partyLootPublished_;
    std::uint64_t                                                 partyLootSequence_             = 0U;
    std::uint64_t                                                 partyLootPresentationSequence_ = 0U;

    struct LootListEntry
    {
        std::uint32_t                     ownerCharacterId = 0U;
        std::uint64_t                     serverItemId     = 0U;
        std::uint64_t                     deadlineMillis   = 0U;
        LootListArea                      area;
        std::vector<std::uint32_t>        candidates;
        std::uint32_t                     recipientId = 0U;
        std::uint32_t                     itemId      = 0U;
        std::uint32_t                     quantity    = 0U;
        std::uint8_t                      quality     = 1U;
        std::shared_ptr<NormalLootRecord> award;
    };

    [[nodiscard]] bool                          InLootListArea(const MapSession& session, const LootListArea& area) const;
    void                                        TrackLootListGrant(const NormalLootRecord& record, const MapSession& owner);
    [[nodiscard]] bool                          ClearLootList(std::uint32_t characterId);
    [[nodiscard]] bool                          ObtainLootList(MapSession& owner);
    void                                        StartLootListAward(const std::shared_ptr<LootListEntry>& entry, const MapSession& recipient);
    void                                        AnnounceLootListAward(const LootListEntry& entry);
    void                                        AnnounceLootListLoss(const LootListEntry& entry);
    std::vector<std::shared_ptr<LootListEntry>> lootList_;
    // Characters whose loot list a zone-in must still empty.
    std::unordered_set<std::uint32_t> lootListClearPending_;
    // Characters who left a content instance: their loot list is obtained, not dropped.
    std::unordered_set<std::uint32_t>       lootListObtainPending_;
    std::function<std::size_t(std::size_t)> lootListRecipientDraw_;

    // Sessions whose chocobo issuance lost its save reply, by character id.
    // The value is the registration generation that owes the ownership resync.
    std::unordered_map<std::uint32_t, std::uint64_t> chocoboIssuanceRecoveries_;
    std::unordered_map<std::uint32_t, std::uint64_t> grandCompanyPromotionRecoveries_;

    void               ClearDeathLostStatusEffects(MapSession& session, std::vector<protocol::SubPacket>& sends);
    [[nodiscard]] bool ClearsOnDeath(std::uint32_t statusId) const;
    [[nodiscard]] bool HasHeldDeathLostStatusEffect(const MapSession& session) const;

    struct AttributeMedicineExpiryRecord
    {
        std::uint32_t                      sessionId        = 0U;
        std::uint64_t                      generation       = 0U;
        std::uint64_t                      worldGeneration  = 0U;
        std::uint64_t                      effectGeneration = 0U;
        AttributeMedicineExpiryTransaction transaction;
    };

    std::unordered_map<std::uint32_t, AttributeMedicineExpiryRecord> attributeMedicineExpiries_;

    std::uint64_t activeCraftCoroutineId_ = 0;
    // The time-wait coroutine whose resume is applying actions, so an event
    // function call outside any open event addresses that coroutine's event.
    std::uint64_t resumingTimeCoroutineId_ = 0;

    [[nodiscard]] bool BehestEntrantReady(const MapSession& session, const BehestSite& site) const;
    [[nodiscard]] bool StartBehest(BehestSite& site, std::uint64_t nowSeconds);
    // The only native Behest spawner.
    // The content script rolls each wave's species, points and levels.
    [[nodiscard]] bool SpawnBehestWave(BehestSite& site, std::uint64_t nowSeconds, const lua::LuaHandleTable& wave);
    // Credits damage to a live Behest target toward its attacker's payout share.
    void RecordBehestDamage(std::uint32_t mobActorId, std::uint32_t attackerActorId, std::uint64_t amount);
    // Splits a DoT pulse on a live Behest target among the appliers of its damage-over-time statuses.
    void               RecordBehestPulseDamage(const MobState& mob, std::uint64_t amount, std::uint64_t pulse);
    [[nodiscard]] bool BehestContributed(const BehestSite& site, const MapSession& session) const;
    // The camp aetheryte for a member of a running Behest in its zone, or 0 otherwise.
    [[nodiscard]] std::uint32_t BehestReturnAetheryte(const MapSession& session) const;
    // Saves the Behest timer slot. False leaves the character unchanged.
    [[nodiscard]] bool SetBehestCooldown(MapSession& session, std::uint32_t endpoint);
    // Restores a saved timer. One that did not save stays pending until a later tick saves it.
    void RestoreBehestCooldown(MapSession& session, std::uint32_t endpoint);
    // A sign-up the server dropped before any battle gives each entrant back the timer it had before.
    void RestoreBehestCooldowns(const std::vector<BehestParticipant>& roster);
    void RetryBehestCooldowns(std::uint64_t nowSeconds);
    // Saves a completion credit and its region metas. False keeps it pending.
    [[nodiscard]] bool SaveBehestCredit(PendingBehestCredit& credit);
    // Raises the guildleve warp point at the cleared encounter.
    void SpawnBehestWarpPoint(BehestSite& site, const CharacterPosition& at);
    void DespawnBehestWarpPoint(BehestSite& site);
    // Hands the standing points to the Lua host, which dispatches their talk.
    void RefreshBehestWarpPointLookup();
    // The next runtime-spawned actor number: one a despawn gave back first, then the counter.
    [[nodiscard]] std::optional<std::uint32_t> NextGmActorNumber();
    // Runs a content hook on the site's owner; false when it failed or did not run.
    [[nodiscard]] bool RunBehestHook(const BehestSite& site, std::string_view hook);
    [[nodiscard]] bool BehestWaveCleared(const BehestSite& site, const MapContentAreaState& area) const;
    // Content-hook methods act on the site the calling session owns.
    [[nodiscard]] std::optional<lua::LuaHandleValue> HandleBehestContentMethod(MapSession& session, std::string_view method, std::span<const lua::LuaHandleValue> arguments, std::uint64_t nowSeconds);
    // Skirmish content-hook methods act on the isle run the calling session owns.
    [[nodiscard]] std::optional<lua::LuaHandleValue> HandleSkirmishMethod(MapSession& session, std::string_view method, std::span<const lua::LuaHandleValue> arguments, std::uint64_t nowSeconds);
    // A Skirmish isle's enemy detects and leashes as a field mob does.
    [[nodiscard]] bool IsSkirmishEnemy(const MobState& mob) const;
    // A hostile of a live guildleve area; it detects, leashes and resets as a field mob does.
    [[nodiscard]] bool IsGuildleveEnemy(const MobState& mob) const;
    // Sends the client's Skirmish retry timer (0x0193 subop 0x16) while a lockout runs.
    void PublishSkirmishTimer(MapSession& session, std::uint64_t nowSeconds);
    // Locks the raid owner and every admitted member out of one raid's retry timer slot.
    [[nodiscard]] std::optional<lua::LuaHandleValue> HandleRaidLockoutMethod(MapSession& session, std::string_view method, std::span<const lua::LuaHandleValue> arguments, std::uint64_t nowSeconds);
    // Saves one retry timer for the owner and every member admitted to the area.
    bool SaveRaidLockout(std::uint32_t ownerId, const MapContentAreaState& area, std::uint8_t slot, std::uint32_t endpoint, std::uint64_t nowSeconds);
    // An unfinished raid without an outcome saves its retry timer. Returns the slot and endpoint saved.
    std::optional<std::pair<std::uint8_t, std::uint32_t>> SettleAbandonedRaid(std::uint32_t ownerId, const MapContentAreaState& area);
    // Settles and closes each raid its owner has just warped out of.
    void FinishAbandonedRaids(MapRuntimeResult& result, const MapSession& session);
    // Sends each running content retry timer (0x0193 sub-op = timer slot).
    void PublishContentTimers(MapSession& session, std::uint64_t nowSeconds);
    // Sends the client's remaining Return recast (0x0193 subop 0x12) while one runs.
    void PublishReturnRecast(MapSession& session, std::uint64_t nowSeconds);
    // Moves the encounter storage to the earliest remaining participant; false leaves it untouched.
    [[nodiscard]] bool TransferBehestHost(BehestSite& site);
    void               CloseBehest(BehestSite& site);
    // Encounter teardown preserves the roster and reward deadline.
    void                                          TearDownBehestEncounter(BehestSite& site);
    void                                          RemoveBehestParticipant(MapSession& session);
    void                                          InstallBehestLuaHandler();
    void                                          PublishBehestTimers(MapSession& session, std::uint64_t nowSeconds, bool leadEvent = false);
    [[nodiscard]] bool                            ProjectBehestDirector(MapSession& session, const MapDirectorState& director);
    void                                          SyncBehestUi(BehestSite& site);
    void                                          DetachBehestUi(const BehestSite& site, const BehestParticipant& participant);
    std::function<std::uint64_t()>                behestClock_;
    std::unordered_map<std::uint32_t, BehestSite> behestSites_;
    bool                                          inBehestWardenHandler_ = false;
    // Set while a warp point call stands in for its warden; reach is measured from the point.
    std::optional<CharacterPosition> behestWarpOrigin_;
    // Encounters carried past their cycle's rollover until their own deadline.
    std::vector<BehestSite>          previousBehests_;
    std::vector<PendingBehestCredit> pendingBehestCredits_;
    // Character ID to the timer endpoint a failed restore still owes and the sign-up endpoint it replaces.
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> pendingBehestCooldowns_;
    // The camp's current cycle, or an earlier cycle whose encounter still runs beside it.
    [[nodiscard]] BehestSite* FindBehestSite(std::uint32_t wardenActorId, std::uint64_t cycle);

    struct CharacterSessionEnd
    {
        bahamut::ipc::AdmissionId                 challenge;
        bahamut::ipc::AdmissionId                 barrier;
        bahamut::ipc::AdmissionId                 consumedChallenge;
        bahamut::ipc::AdmissionId                 grant;
        std::vector<bahamut::ipc::AdmissionId>    supersededBarriers;
        bool                                      accepted      = false;
        bool                                      ready         = false;
        bool                                      loginConsumed = false;
        bool                                      loginEnded    = false;
        std::optional<bahamut::ipc::SessionBegin> initialLogin;
        bool                                      draining = false;
        // A Begin carrying the grant has been accepted.
        bool                      grantUsed = false;
        bahamut::ipc::AdmissionId worldIncarnation;
        std::uint64_t             registrationGeneration      = 0;
        std::uint64_t             worldRegistrationGeneration = 0;
    };

    // An accepted confirm holds the character against a normal Begin until a
    // Begin carrying its grant is accepted, World releases it, or a different
    // World process is heard. Time never ends the hold.
    [[nodiscard]] static bool BarrierHoldsCharacter(const CharacterSessionEnd& sessionEnd);

    [[nodiscard]] bool                                     DrainAdmissionCharacter(std::uint32_t sessionId, CharacterSessionEnd& sessionEnd);
    std::function<bool()>                                  admissionWriterOwned_;
    bool                                                   admissionBarrierEnabled_ = false;
    std::size_t                                            operationDepth_          = 0;
    bahamut::ipc::AdmissionId                              mapIncarnation_;
    std::unordered_map<std::uint32_t, CharacterSessionEnd> characterEnds_;

    std::uint64_t nextAirshipJourneyTickMillis_ = 0;

    struct RetainedAirshipSessionEnd
    {
        bahamut::ipc::SessionEnd             message;
        std::uint64_t                        registrationGeneration = 0;
        bahamut::ipc::AirshipTransferContext fenceOwner{};
        std::optional<MapSessionPlan>        plan;
        std::optional<std::uint32_t>         playTime;
        bool                                 saving        = true;
        bool                                 requiresFence = true;
        bool                                 playTimeSaved = false;
        bool                                 positionSaved = false;
        bool                                 restSaved     = false;
        bool                                 statusSaved   = false;
        bahamut::ipc::IpcScope               scope;
    };

    // After World peer loss, Map owns the retry of an End World can no longer resend.
    struct PeerLossSessionEnd
    {
        bahamut::ipc::SessionEnd message;
        std::uint64_t            registrationGeneration = 0;
        bool                     retryAirship           = false;
        std::uint32_t            retryPasses            = 0;
        bahamut::ipc::IpcScope   scope;
    };

    // One record per session that still owes a SessionEnd: the retained airship
    // save, the peer-loss capture, or both. The record is erased when neither remains.
    struct OwedSessionEnd
    {
        std::optional<RetainedAirshipSessionEnd> retained;
        std::optional<PeerLossSessionEnd>        peerLoss;
    };

    std::unordered_map<std::uint32_t, OwedSessionEnd> owedSessionEnds_;
    CharacterSessionKeys                              characterSessionKeys_;
    bool                                              characterSessionOwnershipEnabled_ = false;
    // Drops retained saves and the dirty position of a character whose write
    // key a newer login claimed; true when it discarded anything.
    [[nodiscard]] bool DiscardSupersededCharacterWriters(std::uint32_t characterId);
    // As above with an ownership answer the caller already read.
    [[nodiscard]] bool                             DiscardSupersededCharacterWriters(std::uint32_t characterId, std::optional<CharacterSessionOwnership> known);
    [[nodiscard]] MapRuntimeResult                 ProcessSessionEndOnce(const bahamut::ipc::SessionEnd& message, bahamut::ipc::IpcScope scope);
    [[nodiscard]] RetainedAirshipSessionEnd*       RetainedSessionEnd(std::uint32_t sessionId);
    [[nodiscard]] const RetainedAirshipSessionEnd* RetainedSessionEnd(std::uint32_t sessionId) const;
    void                                           ReleaseRetainedSessionEnd(std::uint32_t sessionId);
    void                                           ContinuePeerLossAfterAirshipResolution(const MapSession& session, const bahamut::ipc::AirshipTransferContext& context);
    MapSessionContainer                            sessions_;
    std::unordered_map<std::uint32_t, std::vector<protocol::SubPacket>>
        pendingSessionSends_;
    // World requests made by timer-resumed coroutines ride the next drain poll.
    std::unordered_map<std::uint32_t, std::vector<bahamut::ipc::IpcEnvelope>> pendingSessionScopedBackendSends_;
    std::unordered_map<std::uint32_t, bahamut::ipc::IpcScope>                 pendingSessionBackendScopes_;
    std::unordered_map<std::uint32_t, bahamut::ipc::IpcScope>                 pendingSessionSendScopes_;
    // Innermost open result scope; results outside a scope are not observed.
    const QueuedZoneRequestScope* queuedZoneRequestScope_ = nullptr;
    std::unordered_map<std::uint32_t, std::size_t>
        zoneInCompleteReestablishedArrivalCount_;

    struct SeamlessPeerIdentity
    {
        std::uint32_t sessionId                   = 0;
        std::uint32_t actorId                     = 0;
        std::uint32_t zoneId                      = 0;
        std::uint64_t registrationGeneration      = 0;
        std::uint64_t worldRegistrationGeneration = 0;
        std::size_t   zoneInArrivalCount          = 0;
        std::size_t   instanceClearCount          = 0;

        bool operator==(const SeamlessPeerIdentity&) const = default;
    };

    struct SeamlessPeerRetention
    {
        SeamlessPeerIdentity first;
        SeamlessPeerIdentity second;
        std::uint64_t        expiresAtMillis = 0;
        bool                 invalidated     = false;
    };

    mutable std::vector<SeamlessPeerRetention>             seamlessPeerRetentions_;
    std::uint64_t                                          seamlessPeerRetentionTickMillis_ = 0;
    std::function<std::uint64_t()>                         seamlessPeerRetentionClock_;
    PlayerRegistry                                         players_;
    MobRegistry                                            mobs_;
    ContentInstanceSlotPool                                contentInstanceSlots_;
    std::uint64_t                                          lastContentRunId_ = 0; // never reused within a process
    UpdatableRegistry                                      updatables_;
    MobStateMachine                                        mobStateMachine_;
    RegionWeatherPoolRegistry                              regionWeatherPools_;
    AetheryteSpawnRegistry                                 aetheryteSpawns_;
    MobSpawnPoints                                         mobSpawnPoints_;
    std::unordered_map<std::uint32_t, CharacterAppearance> battleNpcAppearances_;
    bool                                                   achievementLookupEnabled_ = false;
    std::unique_ptr<NavmeshLoader>                         navmeshLoader_;
    IMapLuaRuntime*                                        luaRuntime_                     = nullptr;
    bool                                                   refreshingTruthGatheringActors_ = false;
    // Statuses whose damage-taken hook failed, with the script generation of the
    // logged failure; a failure repeats in the log only after a reload.
    std::unordered_map<std::uint32_t, std::uint64_t> damageTakenFailures_;
    // The same for mob status modifier hooks.
    std::unordered_map<std::uint32_t, std::uint64_t> mobModifierFailures_;
    // Set by the Lua action drains that mutate character or local vars so the
    // getPCInWorld snapshot is rebuilt once per batch, not once per action.
    bool                                    luaPlayersInWorldStale_ = false;
    const ZoneRegistry&                     zoneRegistry_;
    const ZoneEntranceRegistry*             zoneEntranceRegistry_ = nullptr;
    std::vector<BattleObjectCollision>      battleObjectCollisions_;
    bool                                    ApplyQueuedBattleForcedMove(std::optional<BattleForcedMove>& pending, std::vector<protocol::SubPacket>& sends);
    const ZonePrivateAreaRegistry*          zonePrivateAreaRegistry_         = nullptr;
    bool                                    supportTicketPersistenceEnabled_ = false;
    const ScriptActorLookup*                scriptActorLookup_               = nullptr;
    std::vector<ScriptActorSpawnDefinition> forcedInstanceActorSpawn_;

    struct OpenWorldCofferState
    {
        data::OpenWorldCoffer             definition;
        ScriptActorSpawnDefinition        actor;
        std::uint64_t                     respawnAt = 0;
        bool                              available = true;
        std::shared_ptr<NormalLootRecord> pending;
    };

    std::vector<OpenWorldCofferState>                  openWorldCoffers_;
    void                                               ReconcileOpenWorldCoffers(std::uint64_t nowMillis);
    void                                               DespawnOpenWorldCoffer(OpenWorldCofferState& state, std::uint64_t nowMillis, std::uint32_t callerSessionId, std::vector<protocol::SubPacket>* sends);
    std::vector<ScriptActorSpawnDefinition>            ambientMobSpawn_;
    std::vector<ScriptActorSpawnDefinition>            gmActorSpawn_;
    std::unordered_map<std::uint32_t, AmbientMobSpawn> ambientMobDefinitions_;
    // actorId -> bnpcId of ambientMobDefinitions_. Every mob tick looks each mob up by actor id.
    std::unordered_map<std::uint32_t, std::uint32_t> ambientMobBnpcIdsByActorId_;
    // actorId -> requiredQuestId for the gated rows of forcedInstanceActorSpawn_.
    std::unordered_map<std::uint32_t, std::uint32_t> questGatedActorQuestIds_;
    // Private ambient definitions are materialized once per live content
    // instance. The actor id is instance-slot packed, so concurrent same-name
    // instances cannot share lifecycle or packet identity.
    std::unordered_map<std::uint32_t, AmbientMobSpawn>
                                                       ambientMobInstanceDefinitions_;
    std::unordered_map<std::uint32_t, AmbientMobSpawn> mobSpeciesTemplates_;
    MobSkillListCatalog                                mobSkillLists_;
    MobSpellListCatalog                                mobSpellLists_;

    std::map<std::uint32_t, std::shared_ptr<const data::mobs::LootDefinition>> contentMobDrops_;

    std::shared_ptr<const MobBehaviorCatalog> mobBehaviors_;

    StatusEffectCatalog statusEffectCatalog_;
    std::uint64_t       nextLinkshellOperationId_ = 1;

    struct AmbientMobRuntimeState
    {
        std::uint64_t registrationGeneration   = 0;
        bool          automaticRespawnDisabled = false;
        bool          manualSuppressed         = false;
        bool          manualSpawnOverride      = false;
        bool          conditionDespawnPending  = false;
    };

    struct AmbientMobSlotRuntimeState
    {
        std::uint32_t activeBnpcId             = 0;
        std::uint64_t registrationGeneration   = 0;
        bool          automaticRespawnDisabled = false;
    };

    SpawnHandler ambientSpawnHandler_;
    std::unordered_map<std::uint32_t, AmbientMobRuntimeState>
        ambientMobRuntimeStates_;
    std::unordered_map<std::uint32_t, AmbientMobRuntimeState>
        ambientMobInstanceRuntimeStates_;
    std::unordered_map<std::string, AmbientMobSlotRuntimeState>
                                                         ambientMobSlotRuntimeStates_;
    AmbientMobSlotSelector                               ambientMobSlotSelector_;
    std::unordered_map<std::uint32_t, std::uint16_t>     zoneWeather_;
    std::unordered_map<std::uint32_t, std::uint16_t>     scheduledZoneWeather_;
    std::unordered_map<std::uint32_t, std::uint16_t>     zoneWeatherOverrides_;
    std::vector<PrivateAreaWeather>                      privateAreaWeather_;
    std::vector<WeatherRotation>                         normalWeatherGroups_;
    std::optional<std::uint64_t>                         weatherUnixMillis_;
    std::unordered_map<std::uint32_t, CharacterPosition> gmActorPositionOverrides_;
    std::uint32_t                                        nextGmActorNumber_ = 0x7F000U;
    std::vector<std::uint32_t>                           freeGmActorNumbers_;
    std::vector<std::uint32_t>                           heldGmActorIds_;
    std::uint64_t                                        nextGmActorRegistrationGeneration_ = 1;
    BattleCommandRegistry                                battleCommandRegistry_             = MakeDeclaredBattleCommandRegistry();
    CommandAcquisition                                   commandAcquisition_                = MakeDeclaredCommandAcquisition();
    GmCommandRegistry                                    gmCommands_;
    std::optional<LevelGrowth>                           levelGrowth_;

    // A Collusion holder's weaponskill flat enmity waits for the landed hit
    // that spends the effect, then follows that hit's enmity.
    // Each resolving weaponskill owns one hold id, so a nested command never
    // releases or claims the outer command's entries.
    struct HeldCollusionEnmity
    {
        std::uint64_t holdId         = 0U;
        std::uint32_t holderActorId  = 0U;
        std::uint32_t mobActorId     = 0U;
        double        amount         = 0.0;
        bool          mobWasFighting = false;
    };

    std::uint64_t                    activeCollusionHoldId_ = 0U;
    std::uint64_t                    nextCollusionHoldId_   = 1U;
    std::vector<HeldCollusionEnmity> heldCollusionEnmity_;

    // Declared last: built after and destroyed before every other member.
    std::unique_ptr<MapRuntimeFacades> facades_;
};

} // namespace bahamut::map
