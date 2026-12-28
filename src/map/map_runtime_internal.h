#pragma once

// Helpers shared by the MapRuntime implementation files. Not part of the
// MapRuntime interface; include only from MapRuntime implementation files.

#include "map_runtime.h"

#include "content/content_actor_spawn.h"
#include "data/datasets/mob_pools/dataset.h"
#include "data/enums/modifier.h"
#include "director/director_spawn.h"
#include "protocol/opcodes.h"
#include "transports/airship_persistence.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bahamut::map
{

// Auto-attack command and animation ids are client wire identities.
inline constexpr std::uint32_t kPlayerAutoAttackAnimationId = 0x19001000U;
inline constexpr std::uint32_t kMobAutoAttackAnimationId    = 0x11001000U;

inline constexpr std::uint32_t kMagicAnimationIdStub = 0x20000000U;

// Keep command results outside the client's 0x7C weapon-draw window.
inline constexpr std::uint64_t kWeaponDrawPresentationMs = 750U;

// Minimum spacing between consecutive Ability, Magic and Weaponskill results
// for one player, from observed result spacing.
inline constexpr std::uint64_t kPlayerCommandResultFloorMs = 1000U;

inline constexpr double kPi = 3.14159265358979323846;

class DolMethodScope
{
public:
    DolMethodScope(IMapLuaRuntime* runtime, MapLuaDolMethodHandler handler)
    : runtime_(runtime)
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetDolMethodHandler(std::move(handler));
        }
    }

    ~DolMethodScope()
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetDolMethodHandler({});
        }
    }

    DolMethodScope(const DolMethodScope&)            = delete;
    DolMethodScope& operator=(const DolMethodScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

struct GenericVarScopeExit
{
    std::function<void()> restore;

    ~GenericVarScopeExit()
    {
        restore();
    }
};

bool AirshipInventoryReady(const MapSession& session);

// Reads the stored rows for the session's pending retainer transfer through
// SaveRetainerTransfer. Saved applies it and queues both packages' updates
// once (the returned sends), NotSaved keeps the live image, and either
// releases the hold; a read that cannot decide keeps it and returns nothing.
[[nodiscard]] std::vector<protocol::SubPacket> ReconcileRetainerTransfer(MapSession& session);

[[nodiscard]] bool PlayerSharesMobScope(
    const MapSession& player, const MobState& mob, const MapSessionContainer& sessions);

bool HarmfulMedicinePreventsCommand(const StatusEffectContainer& effects,
                                    const BattleCommandType      type,
                                    const std::uint64_t          nowMillis);

[[nodiscard]] const StatusEffect* FindDefenderStatus(
    const StatusEffectContainer& container, std::uint32_t fullStatusId) noexcept;

// The product of the live kEnmityRules fixed scales that apply to native damage
// and heal enmity (Antagonize, Shroud of Saints). Script-fixed enmity is scaled
// in scripts/globals/actions.lua.
[[nodiscard]] double StatusEnmityScale(
    const StatusEffectContainer& container, std::uint64_t nowMillis) noexcept;

// The product of the live kEnmityRules scales that apply to damage enmity only.
[[nodiscard]] double DamageEnmityScale(
    const StatusEffectContainer& container, std::uint64_t nowMillis) noexcept;

// The product of the live kEnmityRules magnitude scales.
[[nodiscard]] double EnmityMedicineEnmityScale(
    const StatusEffectContainer& container, std::uint64_t nowMillis) noexcept;

[[nodiscard]] std::int32_t GetActorModifier(
    const MapSession& session,
    std::uint32_t     actorId,
    std::uint32_t     modifierId);

// Attack and Defense as the character sheet shows them: base plus modifiers and Berserk stacks.
[[nodiscard]] std::uint16_t SheetAttackRating(const MapSession& session);
[[nodiscard]] std::uint16_t SheetDefenseRating(const MapSession& session);

bool MedicineStatusChangeHeld(const MapSession& session, std::uint32_t statusId);

[[nodiscard]] bool AppendPlayerModeChange(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint32_t                     mainState);

[[nodiscard]] bool AppendCommandDetailForSelf(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint16_t                     hotbarSlot,
    std::uint32_t                     recastSeconds,
    std::uint32_t                     recastEndUnix);

[[nodiscard]] double LookAtRotation(
    double ownerX,
    double ownerZ,
    double x,
    double z);

void AppendNpcCastStart(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     casterActorId,
    std::uint32_t                     targetActorId,
    std::uint16_t                     spellId,
    std::uint8_t                      castType,
    std::uint8_t                      subStatMode,
    std::uint8_t                      subStatGuard = 0U,
    std::uint8_t                      breakage     = 0U);

// One 0x0144 update carrying the mob's current breakage byte and held chant.
void AppendMobBreakageUpdate(
    std::vector<protocol::SubPacket>& sends,
    const MobState&                   mob,
    const BattleCommandRegistry&      registry);

void AppendPlayerCastClear(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     casterActorId);

void CancelPlayerBattleCommand(
    MapSession&                       session,
    std::vector<protocol::SubPacket>& sends,
    std::uint64_t                     nowMillis);

[[nodiscard]] std::uint32_t ResolveDefenderMaxHp(
    const MobRegistry&         mobs,
    const MapSessionContainer& sessions,
    std::uint32_t              targetActorId);

// The "defeats" row a monster's knockout adds on the player after the damage rows.
[[nodiscard]] protocol::map::CommandResult KnockoutRow(std::uint32_t targetActorId);

[[nodiscard]] std::vector<protocol::map::CommandResult> BuildHitFieldWireRows(
    std::vector<ActionResult>& rows,
    const MobRegistry&         mobs,
    const MapSessionContainer& sessions);

[[nodiscard]] std::uint64_t CurrentMillisecondsUtc();

[[nodiscard]] CharacterItemPackage* FindCharacterItemPackage(
    CharacterCore& character,
    std::uint16_t  packageId);

[[nodiscard]] const CharacterItemPackage* FindCharacterItemPackage(
    const CharacterCore& character,
    std::uint16_t        packageId);

[[nodiscard]] bool IsItemCompatibleWithClassJob(
    const CharacterCore&   character,
    ClassId                classId,
    ClassId                jobId,
    const MapLuaItemEntry& item);

[[nodiscard]] bool IsItemCompatibleWithEquipmentSlot(
    std::uint16_t          equipSlot,
    const MapLuaItemEntry& item);

// Bit mask of the equipment slots a multi-slot armor point occupies, its own
// slot included. Zero for every other item.
[[nodiscard]] std::uint64_t CoveredEquipmentSlotMask(const MapLuaItemEntry& item);

struct NormalInventoryOwner
{
    std::uint32_t sessionId;
    std::uint32_t characterId;
    std::uint64_t generation;

    explicit NormalInventoryOwner(const MapSession& session)
    : sessionId(session.sessionId)
    , characterId(session.ActorId())
    , generation(session.registrationGeneration)
    {
    }

    [[nodiscard]] MapSession* Find(MapSessionContainer& sessions) const
    {
        MapSession* live = sessions.GetSession(sessionId);
        return live != nullptr && live->character && live->character->id == characterId &&
                       live->registrationGeneration == generation
                   ? live
                   : nullptr;
    }
};

// Holds the live inventory after an unknown write: reserves the pending
// item ids and requests a saved-row resync.
void RequireInventoryReload(MapSession& live, const CharacterCore& pending);

[[nodiscard]] EventRuntimeResult ApplyInventoryOperationsWithPersistence(
    MapSessionContainer&                sessions,
    MapSession&                         session,
    std::uint32_t                       actorId,
    std::span<const InventoryOperation> operations);

[[nodiscard]] double DolRandom01();

// One gathering award: the EXP after status bonuses and what it earns in rested EXP.
struct DolExperience
{
    std::uint32_t  total = 0;
    RestedActivity rested;
};

[[nodiscard]] MapLuaDolMethodHandler MakeDolMethodHandler(
    IMapLuaRuntime*                                  runtime,
    MapSession&                                      session,
    std::uint32_t                                    eventOwner,
    std::function<std::string(
        std::span<const InventoryOperation>,
        DolExperience,
        std::uint32_t,
        gathering::StepToken)>                       saveAward,
    std::function<void()>                            requireInventoryReload,
    std::function<bool()>                            refuseTransaction,
    std::function<bool(std::uint64_t)>               completeNode,
    std::function<bool(std::string_view, int, bool)> revealTruth,
    std::function<double()>                          draw       = DolRandom01,
    std::function<double()>                          targetDraw = DolRandom01);

[[nodiscard]] std::optional<std::size_t> FindCharacterStatusEffectIndex(
    const CharacterCore& character,
    std::uint32_t        statusEffectId);

[[nodiscard]] bool IsNonCombatCommandId(std::uint32_t commandId);

[[nodiscard]] std::int32_t GetMobModifier(
    const MobState& mob, std::uint32_t modifierId) noexcept;

// The mob modifier ids with a native home; SetMobMod and authored spawn rows
// accept only these.
[[nodiscard]] bool IsNativeMobModifier(std::uint32_t modifierId) noexcept;

// Writes a native mob modifier into its MobState field.
void ApplyNativeMobModifier(MobState& mob, std::uint32_t modifierId, std::int32_t value);

// Applies authored pool and spawn rows to a freshly spawned mob: normal rows
// enter its modifier store and mob-modifier rows enter their native field.
// Mob-modifier ids without a native home stay authored data.
void ApplyMobSpawnModifiers(MobState& mob, std::span<const data::pools::Modifier> modifiers);

// The mob's damage-taken down and up modifiers applied to one hit.
[[nodiscard]] std::uint32_t ScaleMobDamageTaken(
    const MobState& mob, std::uint32_t amount, bool physical) noexcept;

void ApplyCombatStatModifiers(
    BattleCommandDispatchStats& stats,
    const MapSessionContainer&  sessions,
    const MobRegistry&          mobs,
    const std::uint32_t         sourceActorId,
    const std::uint32_t         targetActorId,
    const BattleCommandType     commandType = BattleCommandType::AutoAttack) noexcept;

// CommandResult hit direction bits: Front=1, Right=2, Rear=4, Left=8.
inline constexpr std::uint8_t kHitDirectionFront = 1U;
inline constexpr std::uint8_t kHitDirectionRight = 2U;
inline constexpr std::uint8_t kHitDirectionRear  = 4U;
inline constexpr std::uint8_t kHitDirectionLeft  = 8U;

[[nodiscard]] std::uint8_t ComputeHitDirection(
    const CharacterPosition& attacker,
    const CharacterPosition& target) noexcept;

void FillCritDispatchStats(
    BattleCommandDispatchStats& stats,
    const BattleEntity&         source,
    const BattleEntity&         target,
    const std::uint16_t         sourceLevel,
    const std::uint16_t         targetLevel) noexcept;

void FillSkillDispatchStats(
    BattleCommandDispatchStats& stats,
    const BattleCommandSpec&    spec) noexcept;

void FillMagicDispatchStats(
    BattleCommandDispatchStats& stats,
    const BattleEntity&         source,
    const BattleEntity&         target) noexcept;

void FillPhysicalDispatchStats(
    BattleCommandDispatchStats& stats,
    const BattleEntity&         source,
    const std::uint32_t         weaponDelayMs) noexcept;

void AppendRetaliationHit(
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               holderActorId,
    const std::uint32_t               attackerActorId,
    const std::uint32_t               retaliationDamage);

void SetActorModifier(
    MapSession&   session,
    std::uint32_t actorId,
    std::uint32_t modifierId,
    std::int32_t  value);

bool TonicRecipientProjectionHeld(const MapSession& session, const CharacterParameters& next);

void AppendStatusGainRow(std::vector<protocol::SubPacket>& sends, std::uint32_t actorId, std::uint32_t statusId);

void AppendStatusWearOffRow(
    std::vector<protocol::SubPacket>& sends,
    const StatusEffectCatalog&        catalog,
    std::uint32_t                     actorId,
    std::uint32_t                     statusId);

[[nodiscard]] bool HasDolStatus(const MapSession& session, std::uint32_t statusId);

[[nodiscard]] std::size_t CountPresentedStatusEffects(
    std::span<const CharacterStatusEffect> effects,
    std::size_t                            end);

void ApplyAirshipInventory(CharacterCore& live, const CharacterCore& saved, std::uint64_t reserved);

[[nodiscard]] bool AppendCharaStateAtQuicklyForAll(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint16_t                     hp,
    std::uint16_t                     hpMax,
    std::uint16_t                     mp,
    std::uint16_t                     mpMax,
    std::uint16_t                     tp);

[[nodiscard]] bool SameBazaarListing(const CharacterInventoryItem& left, const CharacterInventoryItem& right);

bool BuildInventoryResync(std::uint32_t actorId, const CharacterCore& current, const CharacterCore& previous, std::vector<protocol::SubPacket>& sends);

[[nodiscard]] bool IsStaticActorId(std::uint32_t actorId);

[[nodiscard]] std::uint16_t MaskBattleCommandId(std::uint32_t ownerActorId);

class GuildleveInteractionScope
{
public:
    GuildleveInteractionScope(IMapLuaRuntime* runtime, MapLuaGuildleveInteractionHandler handler)
    : runtime_(runtime)
    {
        if (runtime_)
        {
            runtime_->SetGuildleveInteractionHandler(std::move(handler));
        }
    }

    ~GuildleveInteractionScope()
    {
        if (runtime_)
        {
            runtime_->SetGuildleveInteractionHandler({});
        }
    }

    GuildleveInteractionScope(const GuildleveInteractionScope&)            = delete;
    GuildleveInteractionScope& operator=(const GuildleveInteractionScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

[[nodiscard]] bool IsCommandStaticActorOwner(std::uint32_t eventOwner);

[[nodiscard]] bool HasUsableSynthesisTool(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime,
    std::uint16_t         toolSlot);

[[nodiscard]] bool AppendLuaActionResult(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    EventRuntimeResult         actionResult,
    std::string_view           actionName);

[[nodiscard]] bool IsCraftCommandOwner(std::uint32_t ownerActorId);

[[nodiscard]] MapLuaCraftInventoryBatchHandler MakeCraftInventoryBatchHandler(
    IMapLuaRuntime*                           runtime,
    MapSession&                               session,
    std::uint64_t                             eventOwner,
    std::function<bool()>                     refuseTransaction,
    std::function<void(const CharacterCore&)> requireInventoryReload);

[[nodiscard]] bool HasCurrentEvent(const MapSession& session);

void ClearCurrentEvent(MapSession& session);

[[nodiscard]] std::uint32_t ResolveDirectorActorId(
    const MapSession& session,
    std::uint32_t     actorId);

[[nodiscard]] MapDirectorState* FindGuildleveDirector(
    MapSession&   session,
    std::uint32_t actorId);

[[nodiscard]] const MapDirectorState* FindGuildleveDirector(
    const MapSession& session,
    std::uint32_t     actorId);

[[nodiscard]] CharacterRegionalGuildleve* FindRegionalGuildleve(
    MapSession&   session,
    std::uint16_t guildleveId);

[[nodiscard]] bool IsCharacterInContentArea(
    const MapSession&          session,
    const MapContentAreaState& contentArea);

// True when the session's character carries the stamps of this area. An
// in-place area has none, so the character must be a public-zone owner or
// participant of that area.
[[nodiscard]] bool CharacterInContentScope(
    const MapSession&          session,
    const MapContentAreaState& contentArea);

[[nodiscard]] bool IsZoneNpcActorId(
    std::uint32_t actorId,
    std::uint32_t zoneId);

void MergePendingClientSends(MapRuntimeResult& result, MapSession& session);

void AppendCraftFailureCleanup(
    MapRuntime&       runtime,
    MapRuntimeResult& result,
    MapSession&       session);

struct LocalCraftSaveScope
{
    MapSessionContainer&  sessions;
    std::uint32_t         sessionId;
    std::uint64_t         generation;
    std::function<void()> finishSaving;

    ~LocalCraftSaveScope()
    {
        if (auto* live = sessions.GetSession(sessionId); live && live->registrationGeneration == generation)
        {
            live->localGuildleveSaving = false;
        }
        finishSaving();
    }
};

[[nodiscard]] std::string PrepareCraftInventoryOperations(
    const CharacterCore&                           character,
    std::uint32_t                                  actorId,
    std::span<const MapLuaCraftInventoryOperation> craftOperations,
    IMapLuaRuntime&                                luaRuntime,
    std::vector<InventoryOperation>&               operations);

template <typename T>
[[nodiscard]] std::optional<T> DolUnsigned(const lua::LuaHandleValue& value)
{
    const double* number = std::get_if<double>(&value.value);
    if (number == nullptr || !std::isfinite(*number) || *number < 0.0 ||
        std::floor(*number) != *number ||
        static_cast<long double>(*number) >
            static_cast<long double>(std::numeric_limits<T>::max()))
    {
        return std::nullopt;
    }
    return static_cast<T>(*number);
}

[[nodiscard]] std::uint16_t HotbarMaxRecastSeconds(const CommandAcquisition& acquisition, std::uint32_t commandId);

[[nodiscard]] bool AppendHotbarTransition(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    const CharacterHotbar&            previous,
    const CharacterHotbar&            current,
    const AdditionalActionLayout&     previousLayout,
    const AdditionalActionLayout&     currentLayout);

[[nodiscard]] bool IsActorStreamed(const MapSession& session, std::uint32_t actorId);

[[nodiscard]] const MapContentActorState* FindOwnedGatherSource(const MapSession& session, std::uint32_t actorId);

[[nodiscard]] std::uint32_t ActiveCharacterZoneId(const MapSession& session);

[[nodiscard]] MapDirectorState* FindDirector(
    MapSession&   session,
    std::uint32_t actorId);

[[nodiscard]] MapContentAreaState* FindContentArea(
    MapSession&   session,
    std::uint32_t contentAreaId);

[[nodiscard]] const MapContentAreaState* FindContentArea(
    const MapSession& session,
    std::uint32_t     contentAreaId);

[[nodiscard]] const MapContentAreaState* FindOwnedGuildleveContentArea(
    const MapSession& session, std::uint32_t zoneId);

[[nodiscard]] MapContentActorState* FindContentActor(
    MapSession&   session,
    std::uint32_t actorId);

void AddDirectorMember(
    MapSession&       session,
    MapDirectorState& director,
    std::uint32_t     memberActorId);

// Implementation helpers shared across the MapRuntime implementation files.
namespace runtime_detail
{

// Scopes one Lua action batch for a session. Nested batches on the same
// session (quest completion re-entry, in-batch zone change) share the depth so
// only the outermost settles its deferred ENpc derive. A nested batch for
// another session runs on that session's depth and settles its queue. On an
// unwind without an explicit Settle (early return or throw) the outermost batch
// discards the deferred derive: a batch that did not complete must not derive.
struct LuaEnpcBatchScope
{
    IMapLuaRuntime* runtime = nullptr;
    MapSession*     session = nullptr;
    bool            settled = false;

    LuaEnpcBatchScope(IMapLuaRuntime* runtimePtr, MapSession& sessionRef)
    : runtime(runtimePtr)
    , session(&sessionRef)
    {
        ++session->luaEnpcBatchDepth;
    }

    LuaEnpcBatchScope(const LuaEnpcBatchScope&)            = delete;
    LuaEnpcBatchScope& operator=(const LuaEnpcBatchScope&) = delete;

    ~LuaEnpcBatchScope()
    {
        if (--session->luaEnpcBatchDepth == 0 && !settled)
        {
            static_cast<void>(session->deferredQuestEnpcCommands.Drain());
        }
    }

    void Settle(bool actionsApplied)
    {
        if (session->luaEnpcBatchDepth != 1)
        {
            return;
        }
        settled = true;
        if (runtime != nullptr)
        {
            runtime->SettleDeferredCommands(*session, actionsApplied);
        }
        else
        {
            static_cast<void>(session->deferredQuestEnpcCommands.Drain());
        }
    }
};

inline constexpr double        kAmbientMobStreamRadiusYalms    = 50.0;
inline constexpr std::uint32_t kBahamutEmoteAnimationPrefix    = 0x05000000;
inline constexpr std::uint32_t kBahamutEmoteControlNoIncrement = 10105;
inline constexpr std::uint32_t kRestedExperienceCap            = 20160;
inline constexpr std::uint32_t kRestedExperiencePerMinute      = 2;

inline constexpr std::string_view kContentGroupInitTarget = "/_init";
inline constexpr std::string_view kContentGroupDirectorProperty =
    "contentGroupWork._globalTemp.director";
// Lua index 1, which locks the client's party commands and player search.
inline constexpr std::string_view kContentGroupPartyLockProperty =
    "contentGroupWork.property[0]";
inline constexpr std::string_view kMainFunctionName                 = "main";
inline constexpr std::string_view kOnCreateFunctionName             = "onCreate";
inline constexpr std::string_view kOnUpdateFunctionName             = "onUpdate";
inline constexpr std::string_view kOnAbortFunctionName              = "onAbort";
inline constexpr std::string_view kOnDestroyFunctionName            = "onDestroy";
inline constexpr std::uint16_t    kQuestMessageCompletionDataTextId = 25225;
// NPC-linkpearl toasts: "obtained" on first possession, "a glow emanates" on
// a new pending call. Both take the 1-based linkshell id as their only param.
inline constexpr std::uint16_t kNpcLinkshellObtainedTextId   = 25118;
inline constexpr std::uint16_t kNpcLinkshellNewMessageTextId = 25119;

inline constexpr std::uint32_t kActorNumberMask = 0x0007FFFFU;
// Corpse hold: the 1.x client waits 450 frames after the collapse/death
// pose, then fades over 30 frames; at 30fps that is 15s plus a 1s fade,
// with a few seconds for the collapse animation.
inline constexpr std::uint64_t kCorpseDespawnMs    = 19000U;
inline constexpr std::uint32_t kPlayerDeathTimerMs = 60000U;
// Race 1101 is the Person model used by humanoid content spawns. Selecting the
// player swing is inferred from the race table, not capture-attested. Ambient
// rows do not carry a race id.
inline constexpr std::uint32_t kHumanoidMobRaceId = 1101U;

inline constexpr std::uint16_t kMoveActorStateArrived = 0U;
inline constexpr std::uint16_t kMoveActorStateRunning = 2U;
inline constexpr double        kStopRingEpsilon       = 1e-3;

inline constexpr double kAmbientMobLeashYalms = 50.0;

inline constexpr std::uint64_t kMobRecoveryIntervalMs = 10000U;
inline constexpr std::uint32_t kMobRecoveryDivisor    = 10U;

inline constexpr std::uint32_t kStatusLossAnimationId = 0x7C000062U;

// Status gain rows carry 0x20 and loss rows 0x28 in the top byte of the per-target effect id.
inline constexpr std::uint32_t kStatusGainEffectType    = 0x20000000U;
inline constexpr std::uint32_t kStatusLossRowEffectType = 0x28000000U;

constexpr std::uint32_t StatusRowEffectId(const std::uint32_t type, const std::uint32_t statusId) noexcept
{
    return type | (statusId < kCharacterStatusEffectIdBase ? statusId + kCharacterStatusEffectIdBase : statusId);
}

// Retail's monster KO is 0x0134 main state Dead with sub state 3 [RCAP].
inline constexpr std::uint32_t kMobDeathSubState = 3U;
// A hit with no log or plate that applies a queued death state (battle_protocol.md, KO).
inline constexpr std::uint32_t kSilentDeathDrainAnimationId = 0x7C000062U;

inline constexpr std::uint16_t kTpCap                     = 3000;
inline constexpr std::uint16_t kTpThresholdSignalValue    = 1000;
inline constexpr std::int32_t  kOutOfCombatTpDecayPerTick = 90;
inline constexpr std::uint16_t kCommonEquipmentClassId    = 0;
inline constexpr std::uint16_t kUndershirtEquipSlot       = 9;
inline constexpr std::uint16_t kUndergarmentEquipSlot     = 11;

// Melee spread [DESIGN]: mobs this far past their stop
// distance count as gathering on the target; a solution is reused this long;
// a mob is at its stop within kMeleeSpreadArriveYalms and keeps standing while
// its stop moved less than kMeleeSpreadKeepYalms; a mob in range steps aside at
// most once per kMeleeSpreadStepMs; an unusable stop is walked back toward the
// approach line in kMeleeSpreadTryStepRadians steps.
inline constexpr double        kMeleeSpreadGroupRangeYalms = 8.0;
inline constexpr std::uint64_t kMeleeSpreadFreshMs         = 250U;
inline constexpr double        kMeleeSpreadArriveYalms     = 0.4;
inline constexpr double        kMeleeSpreadKeepYalms       = 0.4;
inline constexpr double        kMeleeSpreadHoldSlackYalms  = 0.3;
inline constexpr std::uint64_t kMeleeSpreadStepMs          = 2000U;
inline constexpr double        kMeleeSpreadTryStepRadians  = 5.0 * 3.14159265358979323846 / 180.0;
inline constexpr double        kMeleeSpreadGroundSlack     = 0.3;

inline constexpr std::string_view kStarterArcherArrowsVar = "StarterArcherArrows";

inline constexpr std::uint16_t kHotbarSlotCount                  = kVisibleActionSlotCount;
inline constexpr std::uint32_t kEquipAbilityDefaultRecastSeconds = 5U;

inline constexpr std::uint16_t kUnknownCommandMaxRecastSeconds = 1U;

inline constexpr std::uint16_t kActionSetTextId = 30603U;
// Inferred from kActionSetTextId's (slot, commandId) param shape; retail
// text for 30604 is not available locally.
inline constexpr std::uint16_t kActionRemoveTextId            = 30604U;
inline constexpr std::uint16_t kActionSlotEmptyTextId         = 30716U;
inline constexpr std::uint16_t kActionAlreadySetTextId        = 30719U;
inline constexpr std::uint16_t kActionBarFullTextId           = 30720U;
inline constexpr std::uint16_t kActionNotYetAcquiredTextId    = 30742U;
inline constexpr std::uint16_t kClassActionCannotRemoveTextId = 30745U;

enum class NpcMovementStepResult
{
    Continuing,
    Arrived,
    NoPath
};

enum class NpcInRingFacing
{
    None,
    Send
};

struct ApplyDamageOutcome
{
    std::uint32_t previousHp  = 0U;
    std::uint32_t currentHp   = 0U;
    std::uint32_t damageTaken = 0U;
};

struct EquippedShieldBlock
{
    std::int32_t blockRate     = 0;
    std::int32_t blockStrength = 0;
};

inline constexpr std::uint16_t kTradeCompleteTextId = 25039;
// Which trader reads which row, and that the server sends it, is INFERRED.
// xivl-decomp:docs/script/player-trade-refusals-and-gates.md#worldmaster-rows
inline constexpr std::uint16_t kTradeCanceledTextId         = 25040;
inline constexpr std::uint16_t kTradeCanceledByPlayerTextId = 25041;
inline constexpr std::uint16_t kTradeTargetTooFarTextId     = 25042;
inline constexpr std::uint16_t kTradeCannotReceiveTextId    = 25102;
inline constexpr std::uint16_t kTradeDamagedItemTextId      = 25199;

// Maximum player trade separation in XZ yalms.
inline constexpr double kMaxTradeDistanceYalms = 5.0;

inline constexpr std::string_view kNpcLinkshellChatTarget =
    "playerWork/npcLinkshellChat";

inline constexpr std::uint16_t kItemEquippedTextId    = 30601;
inline constexpr std::uint16_t kItemRemovedTextId     = 30602;
inline constexpr std::uint16_t kUnableToUnequipTextId = 30730;

// The Decoy instance a hostile mob action on this player victim is forced to
// miss against, with the identity to spend later; statusId 0 when none applies.
struct DecoyHold
{
    std::uint32_t statusId           = 0;
    std::uint64_t instanceGeneration = 0;
    std::uint64_t sessionGeneration  = 0;
};

// A decoyed victim spends the Decoy once per action, whatever the roll was.
struct DecoyConsumption
{
    std::uint32_t victimActorId = 0;
    DecoyHold     hold;
};

// Cache amount for a viewer filtered out of the audience (locked, loading): the
// entry stays so the first tick back in the audience resends instead of
// waiting for the next throttled refresh. No real amount is zero.
inline constexpr std::uint16_t kEnmityIndicatorPendingResend = 0U;

// Per-mille of max HP and MP restored on successive passive
// ticks; the last step repeats.
inline constexpr std::array<std::uint32_t, 3> kInCombatRecoveryRamp{ 10U, 30U, 60U };
inline constexpr std::array<std::uint32_t, 4> kOutOfCombatRecoveryRamp{ 15U, 25U, 45U, 75U };

// Registration state captured by ApplyLuaContentAreaCreate so a failing
// onCreate can leave the session as it found it.
struct ContentAreaCreateRegistration
{
    std::uint32_t contentAreaId                 = 0;
    std::uint32_t directorActorId               = 0;
    std::uint32_t aliasKey                      = 0;
    std::uint32_t previousAliasValue            = 0;
    std::uint64_t createdContentGroupId         = 0;
    std::uint64_t previousCurrentContentGroupId = 0;
    bool          createdDirector               = false;
    bool          wroteAlias                    = false;
    bool          aliasExisted                  = false;
    // A session's first content area legitimately carries id 0, so the unwind
    // must never erase by id alone.
    bool registeredContentArea = false;

    // Rezone rename: the director actor id was rewritten in place, along with
    // every content group and the login director pointing at the old id.
    bool                       renamedDirector         = false;
    bool                       renamedLoginDirector    = false;
    std::uint32_t              previousDirectorActorId = 0;
    std::vector<std::uint64_t> renamedContentGroupIds;

    // Reused-director branch: the fields overwritten on a director this call
    // did not create.
    bool                      reusedDirector                  = false;
    bool                      previousDirectorHasContentGroup = false;
    std::uint32_t             previousDirectorZoneId          = 0;
    std::uint64_t             previousDirectorContentGroupId  = 0;
    std::string               previousDirectorScriptPath;
    std::vector<std::uint8_t> previousDirectorEncodedCreateParams;
};

inline constexpr double kActorStreamRadiusYalms = 50.0;
// Removal radius has no retail anchor. The gap above the spawn radius keeps an
// actor at the edge from flapping.
inline constexpr double kActorStreamRemovalRadiusYalms = 60.0;

// Live sources that supersede a script-actor definition's spawn pose.
struct SpawnActorLiveState
{
    const MobRegistry*                                          mobs      = nullptr;
    const std::unordered_map<std::uint32_t, CharacterPosition>* overrides = nullptr;
    // Ambient rows: a missing or KO mob is a corpse or a removed row.
    bool requireLiveMob = false;
};

struct ResolvedSpawnDefinition
{
    const ScriptActorSpawnDefinition* actor   = nullptr;
    bool                              ambient = false;
};

void                        ForgetSummonedRetainer(MapSession& session);
[[nodiscard]] std::uint32_t AmbientMobLifecycleKey(
    const AmbientMobSpawn& definition) noexcept;
[[nodiscard]] std::uint16_t RollSourceMobLevel(
    std::uint16_t minimum,
    std::uint16_t maximum);
[[nodiscard]] bool                         IsHardPrivateContent(const MapContentAreaState& area);
[[nodiscard]] std::optional<MobParameters> ResolveContentBattleParameters(
    const MapContentBattleSpawnPoint& spawnPoint,
    std::uint16_t                     level,
    bool                              hardContentProfile,
    bool                              notorious);
// Party scaling: HP and MP by one percent, attack by the other. Attack stands in for damage dealt.
void               ScaleGuildlevePartyStats(MobParameters& parameters, std::uint32_t hpMpPercent, std::uint32_t attackPercent);
[[nodiscard]] bool HasStarterArcherArrowsMarker(const CharacterCore& character);
[[nodiscard]] bool SamePosition(
    const CharacterPosition& left,
    const CharacterPosition& right);
[[nodiscard]] bool AppendWeaponStateFlushCompanions(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId);
[[nodiscard]] bool AppendActorStateTrio(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint32_t                     mainState);
[[nodiscard]] bool AppendNpcHateTypeUpdate(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint8_t                      hateType);
void AppendMobCombatExit(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     mobActorId);
[[nodiscard]] bool AppendExpSkillPointUpdate(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    ClassId                           classId,
    std::uint32_t                     newExperience);
[[nodiscard]] bool AppendExpChainCommandResult(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint8_t                      chainNumber,
    std::uint16_t                     windowSeconds,
    std::uint32_t                     earnerActorId);
[[nodiscard]] bool AppendExpEarnedCommandResult(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    ClassId                           classId,
    std::uint32_t                     expGained,
    std::uint32_t                     bonusPercent,
    std::uint32_t                     earnerActorId,
    bool                              reward);
[[nodiscard]] bool AppendExpLevelUpProperty(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    ClassId                           classId,
    std::uint16_t                     newLevel,
    std::uint16_t                     levelsGained);
[[nodiscard]] bool AppendExpAttainLevelRows(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint16_t                     newLevel,
    std::uint16_t                     levelsGained);
[[nodiscard]] bool AppendExpLearnCommandRows(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    const std::vector<std::uint32_t>& commandIds);
[[nodiscard]] std::optional<std::uint16_t> FirstFreeHotbarSlot(const CharacterHotbar& hotbar);
[[nodiscard]] bool                         AppendCommandAcquiredUpdates(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::span<const std::uint32_t>    commandIds);
[[nodiscard]] bool AppendHotbarSlotUpdate(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint16_t                     commandBorder,
    std::uint16_t                     slot,
    std::uint32_t                     packedCommand,
    std::uint32_t                     maxRecastSeconds,
    std::uint32_t                     recastEndUnix,
    bool                              compatible,
    std::optional<std::uint16_t>      acquiredIndex = std::nullopt);
[[nodiscard]] bool AppendEquipAbilityAcknowledgement(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId);
void AppendMobFacing(
    std::vector<protocol::SubPacket>& sends,
    MobState&                         state);
NpcMovementStepResult AppendNpcMovementStep(
    MapRuntime&                       runtime,
    std::vector<protocol::SubPacket>& sends,
    MobState&                         state,
    const CharacterPosition&          targetPosition,
    double                            distanceToTarget,
    double                            stopRing,
    std::uint64_t                     previousTickMillis,
    std::uint64_t                     nowMillis,
    NpcInRingFacing                   inRingFacing = NpcInRingFacing::None,
    bool                              walk         = false);
[[nodiscard]] std::uint8_t CastChantId(std::uint8_t castType);
[[nodiscard]] std::uint8_t SpellCastChantId(std::uint8_t castType);
void                       AppendNpcChantClear(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     casterActorId,
    std::uint8_t                      subStatMode,
    std::uint8_t                      subStatGuard = 0U,
    std::uint8_t                      breakage     = 0U);
bool AppendMobSkillReadies(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     mobActorId,
    std::uint16_t                     commandId,
    std::uint8_t                      castType,
    std::uint8_t                      subStatMode,
    std::uint8_t                      subStatGuard,
    std::uint8_t                      breakage);
void ClearCasterCast(
    MobState&                         state,
    std::vector<protocol::SubPacket>& sends);
void ClearPlayerCastIfCasting(
    MapSession&                       session,
    std::vector<protocol::SubPacket>& sends);
// The client holds a 0x0144 until a result names the actor. This result prints
// nothing and applies it.
void AppendQueuedStateCommit(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId);
// For a clear with no result of its own: ClearCasterCast when the mob was casting,
// then the commit.
void AbandonCasterCast(
    MobState&                         state,
    std::vector<protocol::SubPacket>& sends);
void AppendActorDespawn(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId);
[[nodiscard]] ApplyDamageOutcome ApplyDamageTo(
    BattleEntity& target,
    std::uint32_t amount) noexcept;
[[nodiscard]] std::optional<EquippedShieldBlock> FindEquippedShield(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime);
[[nodiscard]] std::optional<protocol::SubPacket> BuildContextualCommandPacket(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime);
[[nodiscard]] bool AppendClassCommandProperties(
    std::vector<protocol::SubPacket>& sends,
    const CharacterCore&              character,
    const IMapLuaRuntime*             luaRuntime,
    const CommandAcquisition&         acquisition);
[[nodiscard]] bool                   IsCommonEquipmentSlot(std::uint16_t equipSlot);
[[nodiscard]] std::optional<ClassId> ClassIdForEquipmentMainSkill(
    std::int32_t mainSkill);
[[nodiscard]] bool ActiveEquipmentCompatibleWithClassJob(
    const CharacterCore&  character,
    ClassId               classId,
    ClassId               jobId,
    const IMapLuaRuntime* luaRuntime);
// Drops a worn shield that a two-handed main hand leaves no hand for. Returns
// the removed entry so the caller can persist and announce the cleared slot.
[[nodiscard]] std::optional<CharacterEquipmentEntry> RemoveShieldBlockedByMainHand(
    CharacterEquipment&   equipment,
    const IMapLuaRuntime& luaRuntime);
[[nodiscard]] std::uint16_t ClassIdForEquipmentSlot(
    const CharacterCore& character,
    std::uint16_t        equipSlot);
void SetEquipmentEntry(
    CharacterEquipment&        equipment,
    ClassId                    classId,
    std::uint16_t              equipSlot,
    std::uint64_t              serverItemId,
    std::uint32_t              itemId,
    std::optional<std::size_t> normalItemIndex);
[[nodiscard]] std::vector<CharacterEquipmentEntry> BuildEquipmentChanges(
    const CharacterEquipment& previous,
    const CharacterEquipment& current);
[[nodiscard]] std::optional<CharacterEquipment> LoadEquipmentForClass(
    const CharacterCore& character,
    ClassId              classId);
[[nodiscard]] std::optional<CharacterHotbar> LoadHotbarForClass(
    std::uint32_t characterId,
    ClassId       classId);
[[nodiscard]] bool AppendAdditionalActionLevelUpdate(
    std::vector<protocol::SubPacket>& sends,
    const CharacterCore&              character,
    const CommandAcquisition&         acquisition,
    std::uint16_t                     previousLevel);
[[nodiscard]] bool PrepareClassHotbar(
    const CharacterCore&                character,
    ClassId                             classId,
    ClassId                             jobId,
    const CommandAcquisition&           acquisition,
    CharacterHotbar&                    hotbar,
    std::vector<CharacterHotbarChange>& operations);
[[nodiscard]] const CharacterHotbarEntry* FindHotbarEntry(
    const CharacterHotbar& hotbar,
    std::uint16_t          slot);
[[nodiscard]] std::optional<CharacterAppearance> BuildEquipmentAppearance(
    CharacterAppearance       next,
    ClassId                   classId,
    const CharacterEquipment& equipment,
    const IMapLuaRuntime&     luaRuntime,
    bool                      requireItemData = true);
[[nodiscard]] bool AppendEquipmentChange(
    MapRuntimeResult&                                       result,
    const MapLuaRuntimeStatus&                              status,
    const CharacterCore&                                    character,
    std::span<const CharacterEquipmentEntry>                changedEntries,
    std::span<const protocol::map::InventoryItemPacketData> sourceItems);
[[nodiscard]] bool AppendRuntimePacket(
    EventRuntimeResult&                result,
    std::optional<protocol::SubPacket> packet);
[[nodiscard]] bool HasMapServerOpcode(
    const protocol::SubPacket& packet,
    protocol::MapServerOpcode  opcode);
[[nodiscard]] std::optional<std::uint32_t> ReadPayloadUInt32At(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset);
[[nodiscard]] bool AppendTradeOfferingCache(
    EventRuntimeResult&                 result,
    std::uint32_t                       ownerActorId,
    const MapTradeOfferingPackageState& offeringPackage,
    bool                                asLinkedPackage);
[[nodiscard]] bool AppendTradeOfferingCacheToBothSides(
    EventRuntimeResult&                 result,
    MapSessionContainer&                sessions,
    const MapTradeTransactionState&     trade,
    MapSession&                         owner,
    const MapTradeOfferingPackageState& previous,
    EventRuntimeResult&                 otherResult);
[[nodiscard]] bool AppendTradeText(EventRuntimeResult& result, std::uint16_t textId);
[[nodiscard]] bool AppendTradeFailureCleanup(
    EventRuntimeResult& result,
    MapSession&         session,
    std::uint16_t       textId);
[[nodiscard]] bool AppendTradeOfferRemovalOperations(
    CharacterCore&                   character,
    const MapTradeTransactionState&  trade,
    std::vector<InventoryOperation>& operations,
    EventRuntimeResult&              result);
void AppendTradeOfferAddOperations(
    const CharacterCore&             giver,
    const MapTradeTransactionState&  trade,
    std::vector<InventoryOperation>& additions);
[[nodiscard]] bool TradeCurrencyAdditionsFit(
    const CharacterCore&                character,
    const MapTradeTransactionState&     trade,
    std::span<const InventoryOperation> additions);
[[nodiscard]] std::string                          NpcLinkshellChatExtraProperty(std::uint16_t npcLinkshellId);
[[nodiscard]] std::string                          NpcLinkshellChatCallingProperty(std::uint16_t npcLinkshellId);
[[nodiscard]] protocol::map::SetActorPropertyValue NpcLinkshellChatByteProperty(
    std::string_view name,
    bool             value);
[[nodiscard]] CharacterNpcLinkshell* FindNpcLinkshellChat(
    CharacterCore& character,
    std::uint16_t  npcLinkshellId);

// The package a loot item is stored in outside the loot list.
[[nodiscard]] inline std::uint16_t LootDestinationPackage(std::uint32_t itemId)
{
    if (itemId >= 1000000U && itemId <= 1999999U)
    {
        return kCharacterItemPackageCurrencyCrystals;
    }
    return itemId >= 2000001U && itemId <= 2002048U ? kCharacterItemPackageKeyItems : kCharacterItemPackageNormal;
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeSingleNumberLuaParam(
    std::uint32_t value);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeTwoNumberLuaParams(
    std::uint32_t first,
    std::uint32_t second);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeThreeNumberLuaParams(
    std::uint32_t first,
    std::uint32_t second,
    std::uint32_t third);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeActorAndThreeNumberLuaParams(
    std::uint32_t actorId,
    std::uint32_t first,
    std::uint32_t second,
    std::uint32_t third);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeThreeNumberAndActorLuaParams(
    std::uint32_t first,
    std::uint32_t second,
    std::uint32_t third,
    std::uint32_t actorId);
[[nodiscard]] bool FirstReturnValueIsTrue(
    const MapLuaRuntimeStatus& status);
[[nodiscard]] bool AppendQuestCompletionDataPacket(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapSession&             session,
    const CharacterScenarioQuest& quest,
    std::string_view              actionName);
[[nodiscard]] bool AppendEquipmentGameMessage(
    MapRuntime&                runtime,
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::uint32_t              characterId,
    std::uint16_t              textId,
    std::uint16_t              equipSlot,
    std::uint32_t              itemId,
    std::uint8_t               quality);
[[nodiscard]] bool AppendClassChangedGameMessage(
    MapRuntime&                runtime,
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::uint32_t              characterId,
    ClassId                    classId);
[[nodiscard]] bool AppendLuaSameZoneMoveActionResult(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    SameZoneMoveRuntimeResult  actionResult,
    std::string_view           actionName);
[[nodiscard]] EventRuntimeError ToEventRuntimeError(InventoryOperationError error);
[[nodiscard]] std::string_view  LuaInventoryOperationActionName(
    std::span<const MapLuaRuntimeAction> actions);
[[nodiscard]] std::vector<InventoryOperation> MakeLuaInventoryOperations(
    std::span<const MapLuaRuntimeAction> actions,
    const IMapLuaRuntime*                luaRuntime);
[[nodiscard]] std::string CraftInventoryOperationErrorCode(
    const InventoryOperationError error);
[[nodiscard]] std::optional<bool> GatheringActorInteractionEnable(
    const IMapLuaRuntime* runtime, const MapSession& session, const ScriptActorSpawnDefinition& actor, ClassId classId, bool requireSelected);
[[nodiscard]] ScriptActorSpawnPlan BuildViewerScriptActorSpawnAndInitPlan(
    const ScriptActorSpawnDefinition& actor, const MapSession& session, const IMapLuaRuntime* runtime);
[[nodiscard]] bool IsDolGatheringPointSelected(
    const IMapLuaRuntime& runtime, const MapSession& session, std::uint32_t zoneId, std::uint32_t pointId);
[[nodiscard]] bool IsPlaceDrivenOwner(std::uint32_t ownerActorId);
[[nodiscard]] bool IsDolReadyOwner(
    std::uint32_t ownerActorId,
    std::uint16_t commandId);
[[nodiscard]] std::int32_t EquippedOffhandToolKind(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime);
[[nodiscard]] bool IsFishingEnabled(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeQuestCompletionDataParams(
    std::uint16_t textId,
    std::uint32_t questId);
[[nodiscard]] int                                   DolRandomInt(int minimum, int maximum);
[[nodiscard]] bahamut::ipc::ZoneTransferDestination MakeZoneTransferDestination(const MapLuaRuntimeAction& action);
[[nodiscard]] MapContentGroupState*                 FindContentGroup(
    MapSession&   session,
    std::uint64_t groupId);
[[nodiscard]] const MapContentGroupState* FindContentGroup(
    const MapSession& session,
    std::uint64_t     groupId);
[[nodiscard]] MapContentGroupState* FindContentGroupByDirector(
    MapSession&   session,
    std::uint32_t directorActorId);
[[nodiscard]] bool SharesRunningContentArea(const MapSession& session);
void               AddressUntargetedSends(
    std::vector<protocol::SubPacket>& sends,
    const std::size_t                 start,
    const std::uint32_t               sessionId);
void               CleanupFinishedContentAreaExit(MapSession& session);
void               ReleaseRunningContentAreaExit(MapSession& session);
[[nodiscard]] bool AppendUniqueActorId(
    std::vector<std::uint32_t>& actorIds,
    std::uint32_t               actorId);
[[nodiscard]] std::uint64_t AllocateFreshPartyGroupId(MapSession& session);
void                        ResetCurrentPartyToSoloSelf(MapSession& session);
[[nodiscard]] bool          RemoveActorId(
    std::vector<std::uint32_t>& actorIds,
    std::uint32_t               actorId);
[[nodiscard]] bool IsBattleCommandOwner(std::uint32_t ownerActorId);
[[nodiscard]] bool CanResolveEventOwnerActor(
    const MapSession& session,
    std::uint32_t     actorId);
[[nodiscard]] bool IsSessionCharacterActor(
    const MapSession& session,
    std::uint32_t     actorId);
[[nodiscard]] bool                  HasContentActor(const MapSession& session, std::uint32_t actorId);
[[nodiscard]] MapContentGroupState& EnsureDirectorContentGroup(
    MapSession&       session,
    MapDirectorState& director);
void StartDirectorContentGroup(
    MapSession&       session,
    MapDirectorState& director);
[[nodiscard]] bool                                   CanProjectDirector(const MapDirectorState& director);
[[nodiscard]] std::optional<DirectorSpawnDefinition> MakeDirectorSpawnDefinition(
    const MapSession&       session,
    const MapDirectorState& director,
    const ZoneRegistry&     zoneRegistry);
[[nodiscard]] bool AppendDirectorProjectionPackets(
    MapRuntimeResult&                 result,
    const MapSession&                 session,
    const MapDirectorState&           director,
    const ZoneRegistry&               zoneRegistry,
    std::vector<protocol::SubPacket>& packets);
// A freshly spawned Guildleve Director holds no state, so a started run's
// aims, markers, signal and start time are sent again after each spawn.
[[nodiscard]] bool AppendGuildleveDirectorSync(
    const MapDirectorState&           director,
    std::vector<protocol::SubPacket>& packets);
// Ends a session's duty content group on its client: the roster is deleted and
// the current content group cleared, which removes the duty nameplate icon.
[[nodiscard]] bool AppendDutyGroupRelease(
    const MapSession&                 session,
    std::uint32_t                     directorActorId,
    std::uint64_t                     groupId,
    std::vector<protocol::SubPacket>& packets);
[[nodiscard]] MapRuntimeEventState MakeEventStartedState(
    const MapSession& session);
[[nodiscard]] MapRuntimeEventState MakeEventUpdatedState(
    const MapSession& session);
bool                        HasPublicPresentation(const MapSession& session);
void                        ResetSessionPresentation(MapSession& session, const std::uint32_t zoneId);
std::uint16_t               SessionWeather(const MapSession& session, const std::uint32_t zoneId, const std::uint16_t publicWeather);
std::uint16_t               SessionMusic(const MapSession& session, const std::uint32_t zoneId, const std::uint16_t publicMusic);
void                        QueuePublicWeatherChange(MapRuntime& runtime, const std::uint32_t zoneId, const std::uint16_t before, const std::uint16_t after);
AirshipRepositoryResult     AirshipMissingSession();
std::optional<CharacterVar> FindNormalVar(const std::vector<CharacterVar>& vars, const std::string& name);
bool                        SameNormalVar(const std::optional<CharacterVar>& a, const std::optional<CharacterVar>& b);
void                        ReplaceNormalVar(std::vector<CharacterVar>& vars, const std::string& name, const std::optional<CharacterVar>& value);
std::uint8_t                MateriaConversionHostFlag(const MapLuaItemEntry& item);
bool                        SameMateriaConversionEvent(const MapSession& session, std::uint64_t mapGeneration, std::uint64_t worldGeneration, std::uint64_t eventGeneration);
std::uint8_t                BazaarSignFlags(const CharacterCore& character);
BazaarListingCatalog        RepairListingCatalog(const MapLuaItemEntry& entry);
PlayerRepairCatalog         PlayerRepairData(const MapLuaItemEntry& entry);
[[nodiscard]] bool          IsValidChocoboName(std::string_view name);
[[nodiscard]] std::uint32_t ChocoboLenderIssuance(std::uint32_t actorClassId);
bool                        PlayerHasMobEnmity(const MapSession& session, const MobRegistry& mobs);
[[nodiscard]] std::int32_t  GetCombatModifier(
    const MapSessionContainer& sessions,
    const MobRegistry&         mobs,
    const std::uint32_t        actorId,
    const std::uint32_t        modifierId) noexcept;
[[nodiscard]] DecoyHold DecoyMissStatusId(
    const MapSessionContainer& sessions,
    const MobState&            attacker,
    const std::uint32_t        victimActorId,
    const BattleCommandType    type,
    const BattleCommandSpec*   spec,
    const std::uint64_t        nowMs);
void ConsumeDecoys(
    MapRuntime&                          runtime,
    const MapSessionContainer&           sessions,
    const std::vector<DecoyConsumption>& spent,
    std::vector<protocol::SubPacket>&    sends);
[[nodiscard]] bool ShouldRetaliate(
    DamageActionType actionType, bool isRanged, std::uint8_t hitDirection, std::uint32_t incomingDamage) noexcept;
[[nodiscard]] double RollCounterChance(
    std::uint32_t defenderActorId, std::uint32_t incomingDamage, std::uint64_t nowMillis) noexcept;
[[nodiscard]] std::uint8_t               MobHitDirectionOnPlayer(const MobState& mob, const MapSession* player) noexcept;
[[nodiscard]] std::optional<ActorHandle> ResolveCoveredVictim(
    const MapSessionContainer& sessions,
    const MobRegistry&         mobs,
    const MobState&            attacker,
    const std::uint32_t        victimActorId,
    const BattleCommandType    type,
    const BattleCommandSpec*   spec,
    const std::uint64_t        nowMs);
double MobDecisionDraw(MobState& state);
void   AppendMobEnmityIndicators(
    MobState&                            state,
    const MapSessionContainer&           sessions,
    const std::span<const std::uint32_t> audience,
    const std::optional<std::uint32_t>   target,
    std::vector<protocol::SubPacket>&    sends,
    const bool                           pendingOnly = false);
void ForgetMobEnmityIndicators(MobState& state);
// The viewer's {previousTarget, 0xFFFF} then {no target, 0xFFFF}.
void AppendMobEnmityIndicatorClear(
    std::uint32_t                     actorId,
    std::uint32_t                     sessionId,
    std::uint32_t                     previousTarget,
    std::vector<protocol::SubPacket>& sends);
// Wear is planned against pending; member supplies the synthesis claims.
void PrepareActivityGearWearOperations(
    IMapLuaRuntime&                  luaRuntime,
    MapSession&                      member,
    const CharacterCore&             pending,
    std::vector<InventoryOperation>& operations);
// Applies wear to pending and appends its changes to the outcome's single save.
[[nodiscard]] InventoryOperationError AppendActivityGearWear(
    IMapLuaRuntime&           luaRuntime,
    MapSession&               member,
    CharacterCore&            pending,
    InventoryOperationResult& transaction);
// False means the old registration is unavailable, independent of wear success.
bool ApplyKillGearWear(
    MapSessionContainer&              sessions,
    IMapLuaRuntime&                   luaRuntime,
    MapSession&                       member,
    const std::uint16_t               mobLevel,
    std::vector<protocol::SubPacket>& sends);
// No value means the owner is unavailable; otherwise the value reports breakage.
std::optional<bool> ApplyRevivalGearWear(
    MapSessionContainer&              sessions,
    IMapLuaRuntime&                   luaRuntime,
    MapSession&                       member,
    std::vector<protocol::SubPacket>& sends);
std::vector<MapSession*> KillRewardRecipients(
    MapSessionContainer& sessions,
    const MobState&      mob,
    const MapSession&    killer);
[[nodiscard]] bool HasUnspentBonusPoints(const MapSession& session);
void               UnwindContentAreaCreate(
    MapSession&                          session,
    const ContentAreaCreateRegistration& registration);
[[nodiscard]] bool AppendKeepListMassDelete(
    std::vector<protocol::SubPacket>& out,
    const std::uint32_t               sourceActorId,
    std::vector<std::uint32_t>        keepIds);
[[nodiscard]] const CharacterPosition& LiveSpawnActorPosition(
    const std::uint32_t                                         actorId,
    const CharacterPosition&                                    spawnPosition,
    const MobState*                                             mob,
    const std::unordered_map<std::uint32_t, CharacterPosition>* overrides);
[[nodiscard]] double DistanceSqXz(const CharacterPosition& a, const CharacterPosition& b);
[[nodiscard]] bool   ActorMatchesSessionPrivateArea(
    const ScriptActorSpawnDefinition& actor,
    const MapSession&                 session);
[[nodiscard]] bool ActorQuestGateOpen(
    const ScriptActorSpawnDefinition& actor,
    const MapSession&                 session);
void AppendQuestEnpcOverlayPackets(
    std::vector<protocol::SubPacket>& out,
    const MapSession&                 session,
    const ScriptActorSpawnDefinition& actor,
    const QuestEnpcRegistry&          enpcRegistry);
[[nodiscard]] bool AppendScriptActorSpawnPackets(
    std::vector<protocol::SubPacket>&              out,
    MapRuntimeError&                               error,
    MapSession&                                    session,
    std::uint32_t                                  zoneId,
    const std::vector<ScriptActorSpawnDefinition>& source,
    const QuestEnpcRegistry*                       enpcRegistry       = nullptr,
    const std::optional<CharacterPosition>&        streamCenter       = std::nullopt,
    double                                         streamRadius       = 0.0,
    bool                                           isContinuousStream = false,
    const IMapLuaRuntime*                          dolRuntime         = nullptr,
    const SpawnActorLiveState&                     live               = {});
[[nodiscard]] std::optional<CharacterPosition>                           ZoneInSpawnStreamCenter(const MapSession& session);
[[nodiscard]] bool                                                       HasStreamPinningPushTrigger(const ScriptActorSpawnDefinition& actor);
[[nodiscard]] std::vector<std::uint32_t>                                 StreamPrunePinnedActorIds(const MapSession& session);
[[nodiscard]] std::unordered_map<std::uint32_t, ResolvedSpawnDefinition> ResolveSpawnDefinitions(
    const MapSession&                              session,
    const std::unordered_set<std::uint32_t>&       actorIds,
    const std::vector<ScriptActorSpawnDefinition>& forcedInstanceSpawns,
    const std::vector<ScriptActorSpawnDefinition>& gmSpawns,
    const std::vector<ScriptActorSpawnDefinition>& ambientSpawns);
[[nodiscard]] bool                       IsEventStatusOrQuestGraphicPacket(const protocol::SubPacket& packet);
[[nodiscard]] bool                       IsPacketOpcode(const protocol::SubPacket& packet, const protocol::MapServerOpcode opcode);
[[nodiscard]] std::vector<std::uint32_t> CollectSeamlessKeepActorIds(const MapSession& session);

[[nodiscard]] bool IsLuaInventoryOperationAction(const MapLuaRuntimeAction& action);

[[nodiscard]] bool PersistedEquipmentAppearanceMatches(
    const CharacterAppearance& left,
    const CharacterAppearance& right);

[[nodiscard]] EventRuntimeResult ApplyStarterLoadoutReload(
    CharacterCore&        character,
    std::uint32_t         actorId,
    const IMapLuaRuntime* luaRuntime,
    bool                  inventoryReady,
    InventorySaveResult&  resultCode);

bool CanPlayerMount(
    const MapSession& session, const ZoneRegistry& zones, const MobRegistry& mobs, const std::uint8_t mountState, const std::uint32_t nowSeconds);

// Takes a rider off either mount outside the ride command.
EventRuntimeResult DismountPlayer(MapRuntime& runtime, MapSession& session, bool keepRental, bool sendMusic);

EventRuntimeResult ExpirePlayerRental(
    MapRuntime& runtime, MapSession& session, const ZoneRegistry& zones, const std::uint64_t nowSeconds);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeLuaRuntimeActionParams(
    std::span<const MapLuaRuntimeActionArgument> arguments);

// A supported mob callback that failed, or still holds a coroutine, never
// completed. Release a retained ID once through the runtime that issued it.
[[nodiscard]] inline bool RejectIncompleteMobCallback(IMapLuaRuntime& runtime, const MapLuaRuntimeStatus& status)
{
    if (status.Succeeded() && status.eventCoroutineId == 0U)
    {
        return false;
    }
    if (status.eventCoroutineId != 0U)
    {
        runtime.ReleaseCoroutine(status.eventCoroutineId);
    }
    return true;
}

// Appends a built packet. A missing packet marks the result PacketBuildFailed
// and returns false; a caller that returns the result next can ignore it.
inline bool AppendEventPacket(EventRuntimeResult& result, std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return false;
    }
    result.clientSends.push_back(std::move(*packet));
    return true;
}

inline constexpr std::uint32_t kCastBeginAnimBase = 0x6F000000U;

inline constexpr std::uint32_t kWeaponStateFlushAnimX01 = 0x7C000062U;

[[nodiscard]] std::int32_t GetRawActorModifier(
    const MapSession& session,
    std::uint32_t     actorId,
    std::uint32_t     modifierId);

} // namespace runtime_detail

bool MobTaunterIsAlive(
    const MobState& mob, const std::uint32_t sourceActorId, const MapSessionContainer& sessions, const MobRegistry& mobs);
void TryInterruptPlayerCastFromDamage(
    MapSession&                       session,
    MobRegistry&                      mobs,
    MapSessionContainer&              sessions,
    const std::uint32_t               attackerActorId,
    const std::uint32_t               damageDealt,
    const std::uint64_t               nowMillis,
    std::vector<protocol::SubPacket>& sends,
    const bool                        wasCrit = false);
void InterruptPlayerCastOnMovement(
    MapSession&                       session,
    std::vector<protocol::SubPacket>& sends,
    const std::uint64_t               nowMillis);
void TryInterruptMobCastFromDamage(
    MobState&                         state,
    MobRegistry&                      mobs,
    MapSessionContainer&              sessions,
    const std::uint32_t               attackerActorId,
    const std::uint32_t               damageDealt,
    const std::uint64_t               nowMillis,
    std::vector<protocol::SubPacket>& sends,
    const bool                        wasCrit = false);
[[nodiscard]] std::optional<std::uint16_t> ResolveAttackerCombatLevel(
    MobRegistry&         mobs,
    MapSessionContainer& sessions,
    const std::uint32_t  attackerActorId);
[[nodiscard]] bool IsNotoriousAttacker(
    MobRegistry&        mobs,
    const std::uint32_t attackerActorId);
[[nodiscard]] bool HasSanguineRite(
    const StatusEffectContainer& effects,
    const std::uint64_t          nowMillis);
void AppendInterruptText(
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               casterActorId,
    const std::uint32_t               interruptedCommandId,
    const std::uint32_t               animationId,
    const std::uint16_t               textId);

} // namespace bahamut::map
