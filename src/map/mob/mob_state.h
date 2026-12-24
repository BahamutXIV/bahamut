#pragma once

#include "actor/character_state.h"
#include "actor/status_effect_container.h"
#include "battle/battle_command_state_machine.h"
#include "battle/battle_entity.h"
#include "battle/body_radius.h"
#include "data/enums/mob_modifier.h"
#include "mob/enmity_container.h"
#include "mob/mob_claim.h"
#include "mob/mob_parts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map::data::mobs
{

struct LootDefinition;

}

namespace bahamut::map
{

enum class MobBehaviorFlags : std::uint8_t
{
    None       = 0U,
    Aggressive = 1U << 0U,
    Sight      = 1U << 1U,
    Scent      = 1U << 2U,
    Sound      = 1U << 3U,
    LowHp      = 1U << 4U,
    Magic      = 1U << 5U,
};

[[nodiscard]] inline constexpr MobBehaviorFlags operator|(
    MobBehaviorFlags left,
    MobBehaviorFlags right) noexcept
{
    return static_cast<MobBehaviorFlags>(
        static_cast<std::uint8_t>(left) | static_cast<std::uint8_t>(right));
}

[[nodiscard]] inline constexpr bool HasMobBehaviorFlag(
    MobBehaviorFlags value,
    MobBehaviorFlags flag) noexcept
{
    return (static_cast<std::uint8_t>(value) & static_cast<std::uint8_t>(flag)) != 0U;
}

enum class MobAIState
{
    Idle,
    Roam,
    Returning,
    Aggro,
    Engaged,
    Dead
};

inline constexpr double kDefaultMobLinkRadiusYalms = 15.0;

inline constexpr std::uint32_t kEnemyTargetingAllegiance  = 0U;
inline constexpr std::uint32_t kPlayerTargetingAllegiance = 1U;

// One swing a content script gives a monster: the command and motion it shows,
// its potency against the normal swing in percent, and its share of the picks.
struct MobAutoAttack
{
    std::uint16_t commandId   = 0U;
    std::uint32_t animationId = 0U;
    std::uint32_t potency     = 100U;
    std::uint32_t weight      = 1U;
};

// The outcome a status's gain gave a mob, kept as the authority for its loss:
// each delta modifier ends at its value before the loss minus the delta, each
// assigned modifier ends erased, and a taken enmity lock is cleared. A gain
// that failed or had no hook leaves a marker (gainFailed) so the loss neither
// runs its hook nor reverses anything.
struct MobStatusModifierRecord
{
    bool                                                gainFailed   = false;
    bool                                                enmityLocked = false;
    std::vector<std::pair<std::uint32_t, std::int32_t>> deltas;
    std::vector<std::uint32_t>                          assigned;
};

struct MobState : public BattleEntity
{
    std::uint32_t actorId   = 0U;
    std::uint32_t classId   = 0U;
    std::uint32_t mobRaceId = 0U;
    // Actual pool context; zero means absent, never a model-derived class.
    std::uint32_t poolId      = 0U;
    std::uint32_t battleNpcId = 0U;
    std::uint32_t currentJob  = 0U;
    std::uint32_t zoneId      = 0U;
    // Content instance that spawned this row; both zero for open-world mobs.
    std::uint32_t owningSessionId     = 0U;
    std::uint32_t owningContentAreaId = 0U;
    // Nonzero: only members of this content group engage the mob, at any level gap.
    std::uint64_t engageContentGroupId = 0U;
    // Registry-owned identity for this actor registration.
    std::uint64_t registrationGeneration = 0U;
    // Spawn defaults and mob policy overrides share this eligibility gate.
    bool noExperience = false;
    // Holds the swing only. Queued skills still resolve.
    bool          noAutoAttack                = false;
    bool          noCast                      = false;
    std::uint64_t experienceAwardedGeneration = 0U;
    // Positive-HP death consumes the opportunity before any kill callback.
    // EXP eligibility and corpse removal do not release this generation.
    std::uint64_t                    normalLootOpportunityGeneration = 0;
    CharacterPosition                position;
    CharacterPosition                homePosition;
    double                           roamRadius = 0.0;
    std::optional<CharacterPosition> roamDestination;
    std::optional<std::uint64_t>     roamSelectionStep;
    // Each mob waits on its own clock before its next roam; zero means no wait.
    std::uint64_t nextRoamMillis = 0U;
    std::uint32_t hp             = 0U;
    std::uint32_t hpMax          = 0U;
    std::uint32_t mp             = 0U;
    std::uint32_t mpMax          = 0U;
    std::uint16_t level          = 0U;
    std::uint32_t skillListId    = 0U;
    std::uint32_t spellListId    = 0U;
    std::uint64_t combatDelayMs  = 0U;
    // Pool combat_dmg_mult; scales the mob auto-attack base.
    double        combatDamageMultiplier = 1.0;
    std::uint16_t tp                     = 0U;
    // Retail notorious flag from the actor-class path leaf ("NM"/"NmMob").
    // Selects NM Battle System Adjustment multipliers; the same flag selects
    // the hard spawn-stat profile.
    bool                         isNotorious    = false;
    bool                         hpPerMille     = false;
    MobAIState                   currentAIState = MobAIState::Idle;
    EnmityContainer              enmity;
    std::uint64_t                lastTickMillis = 0U;
    std::optional<std::uint64_t> lastRecoveryMillis;
    std::optional<std::uint64_t> lastRegenerationMillis;
    // DOT death retains normal attack credit, independently of the effect source.
    std::optional<ActorHandle> lastNormalAttacker;
    std::uint64_t              lastNormalAttackerWorldGeneration = 0U;
    // Zero means the death has not yet been observed by the tick loop.
    std::uint64_t deathMillis = 0U;
    // A death held back from the killing blow (DEATH_DELAY): it goes out at
    // pendingDeathAtMillis with a silent hit from the killer to apply it.
    std::uint32_t deathDelayMs         = 0U;
    std::uint64_t pendingDeathAtMillis = 0U;
    std::uint32_t pendingDeathKillerId = 0U;
    bool          keepCorpse           = false;
    std::uint32_t deathMainState       = 0U;
    std::uint32_t deathFadeAnimation   = 0U;
    std::uint32_t corpseMs             = 0U;
    std::uint64_t corpseRemoveAtMillis = 0U;
    std::uint32_t deathFadeDelayMs     = 0U;
    std::uint64_t deathFadeAtMillis    = 0U;
    bool          retailKo             = false;
    std::uint32_t deathStatusLossId    = 0U;
    std::uint16_t deathTextId          = 0U;
    // Per viewer character id, the target its enmity icon showed at the kill;
    // a retail KO clears these at the fade.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> deathEnmityIndicators;
    double                                               movementSpeed = 5.0; // yalms/sec run band (0x00D0); 0.5y per 100ms
    double                                               walkSpeed     = 2.0; // yalms/sec walk band (0x00D0)
    // Melee reach, surface to surface (battle/body_radius.h).
    double attackRange = battle::kMobMeleeReach;
    // Spacing and targeting radius from the appearance model; set at spawn.
    double bodyRadius          = battle::kDefaultBodyRadius;
    double detectionRangeYalms = 15.0;
    double standbackRange      = 15.0;  // caster stand-off ring
    bool   isCaster            = false; // caster job or spell list; an enemy list caster fights in melee
    bool   isHostile           = false;
    // Empty preserves the isHostile fallback.
    std::optional<std::uint32_t> allegiance;
    MobBehaviorFlags             behaviorFlags = MobBehaviorFlags::None;
    // Cleared by a content script's setAttackable(false): nothing can target,
    // damage or engage the monster, and it stays out of combat.
    bool isAttackable = true;
    // A content script's engage, until that fight ends; a leve enemy does not leash from it.
    bool scriptEngaged = false;
    // Out of play with its enmity kept: a boss that vanishes between moves
    // resumes on the same enmity when it comes back.
    bool keepsEnmityWhileUnattackable = false;
    // SetActorSubStat mode byte a content script set. Chant packets carry it.
    std::uint8_t subStatMode = 0;
    // SetActorSubStat guard byte a content script set; every sub-stat carries it.
    std::uint8_t subStatGuard = 0;
    // Chant a content script holds up for a move it plays itself; zero when none.
    std::uint8_t scriptChant = 0;
    // A content script holds the mob in place (mob modifier NO_MOVE).
    bool noMove = false;
    // A player-side content NPC that joins its instance's fights (ALLY_ASSIST).
    bool assistsPlayers = false;
    // A content script's own swing set; empty uses the normal auto-attack.
    std::vector<MobAutoAttack> autoAttacks;
    // Rotation the client last received on 0x00CF; unset until first compared.
    std::optional<double> lastSentRotation;
    // Melee spread: the stop this mob holds around a standing target, and when
    // it last stepped aside for a mob that arrived next to it.
    std::optional<CharacterPosition> spreadStop;
    std::uint64_t                    lastSpreadStepMillis = 0;
    bool                             spreadStepping       = false;
    // Modifier 114 from a content script's setMod; see SetHp below.
    bool minimumHpLock = false;
    // combatDamageMultiplier before a content script's setMod(DAMAGE) scaled it.
    // Cleared wherever the multiplier is re-derived from a spawn definition.
    std::optional<double> scriptDamageBase;
    // The floor MINIMUM_HP_LOCK holds HP at: 1 keeps a mob alive, a script's
    // higher value keeps it unharmed.
    std::uint32_t minimumHp         = 1U;
    std::uint32_t movementStepCount = 0U;
    // Avoid re-querying an exhausted corridor while the requested goal is unchanged.
    std::optional<CharacterPosition> movementRetryGoal;
    CharacterPosition                movementRetryPosition;
    std::uint64_t                    movementRetryAfterMillis = 0U;
    // Chase time an engaged ambient mob has spent blocked from an out-of-reach target; any other chase tick clears it.
    std::uint64_t                                    unreachableMillis = 0U;
    std::uint16_t                                    spellId           = 0U;
    double                                           spellRange        = 0.0;
    std::uint64_t                                    castMs            = 0U;
    std::uint64_t                                    recastMs          = 0U;
    std::uint8_t                                     castType          = 0U;
    std::uint16_t                                    spellDamage       = 0U;
    bool                                             casting           = false;
    std::uint64_t                                    castStartMs       = 0U;
    std::uint64_t                                    nextCastMs        = 0U;
    std::optional<ActorHandle>                       castTarget;
    std::optional<BattleCommandRequest>              activeSpellRequest;
    CharacterPosition                                spellCasterPosition;
    double                                           spellRangeHeight        = 0.0;
    std::uint64_t                                    postSpellAbilityReadyAt = 0U;
    std::unordered_map<std::uint32_t, std::uint64_t> spellReadyAt;
    // Only the caller earns EXP credit for the helpers that answered.
    std::uint8_t linkCount        = 0U;
    bool         hasCalledForHelp = false;
    bool         linked           = false;
    bool         noLink           = false;
    double       linkRadiusYalms  = kDefaultMobLinkRadiusYalms;
    // Combat modifiers for retaliation and status effects.
    // Player modifiers live on MapSession.actorModifiers;
    // mobs carry their own map so retaliation works both directions.
    std::unordered_map<std::uint32_t, std::int32_t> mobModifiers;
    // Keyed by full status id.
    std::unordered_map<std::uint32_t, MobStatusModifierRecord> statusModifierRecords;
    // Empty uses the runtime RNG; injected draws must be in [0, 1].
    std::function<double()>                                                    combatDecisionDraw;
    std::optional<std::uint64_t>                                               lastEnmityIndicatorMillis;
    std::optional<std::uint32_t>                                               lastEnmityIndicatorTarget;
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint16_t>> enmityIndicators;
    std::uint64_t                                                              nextSkillMillis     = 0U;
    std::uint64_t                                                              skillResolveMillis  = 0U;
    std::size_t                                                                skillSelectionIndex = 0U;
    std::unordered_map<std::uint32_t, std::uint64_t>                           skillReadyAt;
    std::optional<BattleCommandRequest>                                        activeSkillRequest;
    BattleCommandStateMachine                                                  activeBattleCommand;
    StatusEffectContainer                                                      statusEffects;
    // The client holds the readies chant until a sub-stat clears it.
    bool readyingSkill = false;
    // Body-part damage counters and the broken-once mask; reset on respawn.
    MobPartState parts;

    // Set on the first engage by a player. Credit follows it, not the killing blow.
    std::optional<MobClaim> claim;
    // The MonsterParty group clients know this mob by; zero until first claimed.
    std::uint64_t monsterGroupId = 0;

    std::shared_ptr<const data::mobs::LootDefinition> loot;

    void ResetLinkState() noexcept
    {
        linkCount        = 0U;
        hasCalledForHelp = false;
        linked           = false;
    }

    [[nodiscard]] std::uint32_t ActorId() const noexcept override
    {
        return actorId;
    }

    [[nodiscard]] std::uint32_t Hp() const noexcept override
    {
        return hp;
    }

    [[nodiscard]] std::uint32_t HpMax() const noexcept override
    {
        return hpMax;
    }

    void SetHp(std::uint32_t newHp) noexcept override
    {
        hp = minimumHpLock && newHp < minimumHp ? std::min(minimumHp, hpMax) : newHp;
    }

    [[nodiscard]] BattleCommandStateMachine& BattleCommands() noexcept override
    {
        return activeBattleCommand;
    }

    [[nodiscard]] const BattleCommandStateMachine& BattleCommands() const noexcept override
    {
        return activeBattleCommand;
    }

    [[nodiscard]] StatusEffectContainer& StatusEffects() noexcept override
    {
        return statusEffects;
    }

    [[nodiscard]] const StatusEffectContainer& StatusEffects() const noexcept override
    {
        return statusEffects;
    }

    [[nodiscard]] bool IsKO() const noexcept override
    {
        return currentAIState == MobAIState::Dead;
    }
};

[[nodiscard]] inline std::uint32_t TargetingAllegianceForMob(
    const MobState& mob) noexcept
{
    return mob.allegiance.value_or(
        mob.isHostile ? kEnemyTargetingAllegiance
                      : kPlayerTargetingAllegiance);
}

[[nodiscard]] inline bool IsMobEnemyToPlayer(const MobState& mob) noexcept
{
    return TargetingAllegianceForMob(mob) != kPlayerTargetingAllegiance;
}

} // namespace bahamut::map
