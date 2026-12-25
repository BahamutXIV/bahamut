#pragma once

#include "actor/actor_event_conditions.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_spawn.h"
#include "battle/battle_displacement.h"
#include "fishing/fishing_data.h"
#include "gathering/gathering_point.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

struct NormalLootTransaction;

inline constexpr std::uint64_t kContentGroupIdBase  = 0x3000000000000000ULL;
inline constexpr std::uint64_t kFirstContentGroupId = kContentGroupIdBase | 1ULL;

// xivl-client-scripts:docs/director-duty-presentation.md, Caravan escort steps.
inline constexpr std::uint8_t kCaravanStepSuccess = 80;

// Content group ids mix the owning session below the type nibble so two
// sessions can never allocate the same id: 0x3 nibble | session << 16 | ordinal.
[[nodiscard]] inline constexpr std::uint64_t MakeSessionContentGroupId(
    std::uint32_t sessionId,
    std::uint64_t ordinal) noexcept
{
    return kContentGroupIdBase | (static_cast<std::uint64_t>(sessionId) << 16) |
           (ordinal & 0xFFFFULL);
}

struct MapContentGroupState
{
    std::uint64_t              groupId         = 0;
    std::uint32_t              ownerSessionId  = 0;
    std::uint32_t              directorActorId = 0;
    std::vector<std::uint32_t> memberActorIds;
    bool                       isStarted = false;
};

struct GuildleveGatherSourceBinding
{
    gathering::GatheringPoint           point;
    std::optional<fishing::FishingArea> fishingArea;
    ScriptActorSpawnDefinition          spawn;
    std::uint16_t                       guildleveId      = 0;
    std::uint16_t                       attemptCount     = 0;
    std::uint8_t                        aimSlot          = 0;
    std::uint8_t                        difficulty       = 0;
    bool                                itemAcquisition  = false;
    std::uint32_t                       objectiveItemId  = 0;
    std::uint64_t                       areaGeneration   = 0;
    std::uint64_t                       masterGeneration = 0;
};

struct MapContentActorState
{
    std::uint32_t     contentAreaId   = 0;
    std::uint32_t     actorNumber     = 0;
    std::uint32_t     actorId         = 0;
    std::uint32_t     actorClassId    = 0;
    std::uint32_t     battleNpcId     = 0;
    std::uint32_t     battleNpcPoolId = 0;
    std::uint16_t     actorState      = 0;
    bool              isBattleNpc     = false;
    bool              isHostile       = false;
    bool              isDefeated      = false;
    std::string       uniqueId;
    CharacterPosition position;
    // Teardown disables carried conditions before RemoveActor.
    std::optional<ActorEventConditions> eventConditions;
    std::uint32_t                       hp    = 0;
    std::uint32_t                       hpMax = 0;
    std::uint32_t                       mp    = 0;
    std::uint32_t                       mpMax = 0;
    // Unset spawns at the actor class speed.
    std::optional<double> movementSpeed;
    bool                  combatEngaged = false;
    // Map-owned identity for this registration; never persisted or exposed to Lua.
    std::uint64_t registrationGeneration = 0;
    // Client class path and class name from the area's spawn metadata; the
    // roster is the only record a content actor's event hook can resolve from.
    // They trail the struct so positional aggregate initializers keep working.
    std::string classPath;
    std::string className;
    // Idle motion pack sent as the spawn sub-stat; zero keeps the actor class default.
    std::uint32_t animationId = 0;
    // Display name the spawn call supplied; empty keeps the actor class name.
    std::string customDisplayName;
    // Retain the selected source level for spawn to late joiners.
    std::uint16_t level                      = 0;
    bool          guildleveItemPending       = false;
    bool          guildleveItemUnknown       = false;
    std::uint64_t guildleveItemMobGeneration = 0;
    std::uint64_t guildleveItemRetryAtMillis = 0;
    // Own the first clear observation through same-session progress retries.
    std::uint32_t                               guildleveClearObservedTimeUtc = 0;
    std::optional<GuildleveGatherSourceBinding> guildleveGatherSource;
    // SetActorSubStat mode byte from setSubStatMode, replayed on spawn.
    std::uint8_t subStatMode = 0;
    // SetActorSubStat guard byte from setSubStatGuard, replayed on spawn.
    std::uint8_t subStatGuard = 0;
    // charaWork.property[0] from setTargetable; unset keeps the actor class's.
    std::optional<bool> targetable;
};

// A telegraph a duty script hands the trusts: a circle (x1, z1, radius) or a lane from
// (x1, z1) to (x2, z2) with radius as the half width. It goes off at endsAtMillis.
struct ContentTrustHazard
{
    std::string   key;
    bool          line         = false;
    double        x1           = 0.0;
    double        z1           = 0.0;
    double        x2           = 0.0;
    double        z2           = 0.0;
    double        radius       = 0.0;
    std::uint64_t endsAtMillis = 0;
};

// What a duty script tells trusts about its fight. Steers trusts only; the fight itself
// never reads it. Times are on the runtime clock.
struct ContentTrustHints
{
    // How long a hazard stays readable after it goes off, covering the hit landing.
    static constexpr std::uint64_t kHazardGraceMillis = 750;

    bool                            hasArena    = false;
    double                          arenaX      = 0.0;
    double                          arenaZ      = 0.0;
    double                          arenaRadius = 0.0;
    double                          bossRing    = 0.0;
    std::vector<ContentTrustHazard> hazards;
    std::vector<std::uint32_t>      priorityActorIds;
    std::vector<std::uint32_t>      avoidedCommandIds;
    double                          retreatRadius      = 0.0;
    std::uint64_t                   retreatUntilMillis = 0;
    std::uint64_t                   gatherUntilMillis  = 0;
    bool                            gatherRecover      = false;

    [[nodiscard]] bool HazardLive(const ContentTrustHazard& hazard, const std::uint64_t nowMillis) const noexcept
    {
        return nowMillis <= hazard.endsAtMillis + kHazardGraceMillis;
    }
};

// The largest party a content area admits, the client's party size.
inline constexpr std::uint8_t kContentMaxPartySizeLimit = 8;
// No retail anchor; a party member joins a content area only within this many
// yalms of its leader, the area-of-interest radius.
inline constexpr double kContentEntrantRadiusYalms = 50.0;

// A party member admitted into another session's content area. The owner's
// area records where each one came from so teardown can send them back.
struct MapContentParticipant
{
    std::uint32_t     sessionId                   = 0;
    std::uint64_t     registrationGeneration      = 0;
    std::uint64_t     worldRegistrationGeneration = 0;
    std::uint32_t     returnZoneId                = 0;
    CharacterPosition returnPosition;
    std::uint16_t     guildleveAttemptCount = 0;
    bool              guildleveCacheDirty   = true;
    // Set once a helper has been paid its share of the completed run.
    bool guildleveHelperPaid = false;
    // Set once a member of a running caravan has been sent its opening steps.
    bool caravanStepSent = false;
};

struct MapContentAreaState
{
    struct BonusChest
    {
        std::uint32_t                                                   actorId         = 0;
        std::uint64_t                                                   expiresAtMillis = 0;
        bool                                                            opened          = false;
        std::vector<std::pair<std::uint32_t, std::uint32_t>>            rewards;
        std::uint64_t                                                   registrationGeneration      = 0;
        std::uint64_t                                                   worldRegistrationGeneration = 0;
        std::shared_ptr<NormalLootTransaction>                          transaction;
        std::map<std::uint32_t, std::shared_ptr<NormalLootTransaction>> participantTransactions;
    };

    std::uint32_t                     contentAreaId   = 0;
    std::uint32_t                     ownerSessionId  = 0;
    std::uint32_t                     starterActorId  = 0;
    std::uint32_t                     parentZoneId    = 0;
    std::uint32_t                     privateAreaType = 1;
    std::uint32_t                     directorActorId = 0;
    std::string                       areaClassPath;
    std::string                       contentScript;
    std::string                       areaName;
    std::string                       directorPath;
    bool                              isFinished = false;
    std::vector<std::uint32_t>        spawnedActorIds;
    std::vector<MapContentActorState> spawnedActors;
    // False while a content transfer blocks onUpdate before ZoneInComplete.
    bool                   warpComplete = true;
    BattleMovementBoundary battleMovementBoundary;
    // Steers the trusts; see ContentTrustHints.
    ContentTrustHints trustHints;
    // Latches the per-tick onUpdate failure log to one line per distinct error.
    std::string lastOnUpdateFailureLog;

    // Map-owned identity for this registration; never persisted or exposed to Lua.
    std::uint64_t registrationGeneration = 0;

    // Runtime-wide id of this run, unique across sessions and kept by a Behest
    // host transfer. Zero before the area registers; never persisted.
    std::uint64_t runId = 0;

    // Zone-unique slot packed into every actor id this instance spawns; owned
    // by the map runtime's per-zone pool and released on teardown.
    std::uint32_t             instanceSlot              = 0;
    std::uint16_t             guildleveId               = 0;
    std::uint16_t             guildleveAttemptCount     = 0;
    std::uint32_t             guildleveDirectorActorId  = 0;
    bool                      guildleveBonusChestRolled = false;
    std::optional<BonusChest> guildleveBonusChest;
    // Content coffers whose party loot is out; the loot leaves once per coffer.
    std::vector<std::uint32_t> lootReleasedActorIds;

    // Set when the owner leaves while the area still runs. The leave releases
    // its group, and the area's own late finish erases it in place of the exit cleanup.
    bool ownerLeft = false;

    struct RaidLockout
    {
        std::uint8_t  timerSlot = 0;
        std::uint32_t seconds   = 0;
    };

    // A raid run's retry timer if it is abandoned: held from its start to its outcome.
    std::optional<RaidLockout> abandonLockout;

    // Members already credited with this run's success or failure.
    std::vector<std::uint32_t> caravanCompletedActorIds;
    bool                       caravanFailed     = false;
    std::uint32_t              caravanFinishTime = 0;
    std::uint8_t               caravanProgress   = 0;
    std::uint8_t               caravanStep       = 0;

    // Run clock, started at the first content tick of any family.
    std::optional<std::uint64_t> runStartedAtMillis;
    std::uint64_t                runElapsedMillis = 0;

    // Trait the content script declared for this area name, captured at create.
    bool tickBeforeArrival = false;
    // Trait the content script declared: no trusts while this area is live.
    bool noTrusts = false;

    // Party members sharing this owner's run. Only native admission writes it.
    std::vector<MapContentParticipant> participants;
    // Every member ever admitted, kept after a member leaves: a Skirmish
    // outcome locks out each one, present or not.
    std::vector<std::uint32_t> admittedCharacterIds;
    // Set once the create committed and its party registered. A create that
    // rolls back never sets it, so its teardown owes no outcome.
    bool         admitted     = false;
    std::uint8_t maxPartySize = 1;
    bool         publicEvent  = false;
    // A regional Guildleve runs in the public zone: no private area, no instance
    // stamp. The slot only bands the actor ids.
    bool          inPlace                    = false;
    std::uint64_t guildlevePartyGroupId      = 0;
    std::uint64_t guildleveReconnectDeadline = 0;
    bool          guildleveOwnerRemoved      = false;
    // Each gathering point is reserved to one player until release.
    mutable std::map<std::uint32_t, std::uint32_t> guildleveGatherReservations;
};

// A participant's link to the owner's area. Every field must still match for
// the participant to resolve the area; a stale link resolves nothing.
struct MapContentParticipation
{
    std::uint32_t ownerSessionId              = 0;
    std::uint64_t ownerRegistrationGeneration = 0;
    std::uint32_t contentAreaId               = 0;
    std::uint64_t areaRegistrationGeneration  = 0;
    std::uint32_t directorActorId             = 0;
    std::uint16_t guildleveId                 = 0;
    std::uint16_t guildleveAttemptCount       = 0;
    // Keep the failure timestamp stable across an unknown save reply, even after owner teardown.
    std::uint32_t guildleveDetachTime    = 0;
    bool          guildleveDetachPending = false;
};

// Names one live content instance across all sessions; zero means no instance.
// Session ids are character ids and never zero, so a live id is never zero.
[[nodiscard]] inline std::uint64_t ContentInstanceIdOf(
    const MapContentAreaState& area) noexcept
{
    return (static_cast<std::uint64_t>(area.ownerSessionId) << 32) | area.contentAreaId;
}

// The stamp a character inside the area carries: an in-place area shares the
// public zone, so its members keep the public (zero) stamp.
[[nodiscard]] inline std::uint64_t ContentScopeIdOf(
    const MapContentAreaState& area) noexcept
{
    return area.inPlace ? 0 : ContentInstanceIdOf(area);
}

} // namespace bahamut::map
