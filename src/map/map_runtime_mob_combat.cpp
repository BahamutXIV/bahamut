#include "data/combat_parameters.h"
#include "map_runtime.h"
#include "protocol/game/s2c/0x00da_unknown_0xda.h"

#include "ability.h"
#include "actor/player_speed_profile.h"
#include "actor/system_actor_spawn.h"
#include "ai/helpers/mob_detection.h"
#include "ai/helpers/target_find.h"
#include "battle/battle_command_state_machine.h"
#include "battle/battle_command_target_policy.h"
#include "battle/battle_entity.h"
#include "battle/body_radius.h"
#include "battle/combat_status.h"
#include "battle/retaliation.h"
#include "battle/spell_interruption.h"
#include "battle/tp_gain.h"
#include "data/enums/command.h"
#include "data/enums/modifier.h"
#include "data/enums/status_effect.h"
#include "hash/murmur2.h"
#include "lua/lua_mob_battle_command.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_settings.h"
#include "mob/mob_behavior.h"
#include "mob/mob_geometry.h"
#include "mob/mob_movement_speed.h"
#include "mob/mob_parts.h"
#include "mob/monster_speeds.h"
#include "mobskill.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x00cf_move_actor_to_position.h"
#include "protocol/game/s2c/0x00de_reset_head.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/s2c/0x0195_set_enmity_indicator.h"
#include "protocol/game/s2c/command_results.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/sub_packet.h"
#include "weapon_skill.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AbandonCasterCast;
using runtime_detail::AmbientMobLifecycleKey;
using runtime_detail::AppendActorStateTrio;
using runtime_detail::AppendMobCombatExit;
using runtime_detail::AppendMobEnmityIndicatorClear;
using runtime_detail::AppendMobEnmityIndicators;
using runtime_detail::AppendMobFacing;
using runtime_detail::AppendMobSkillReadies;
using runtime_detail::AppendNpcChantClear;
using runtime_detail::AppendNpcHateTypeUpdate;
using runtime_detail::AppendNpcMovementStep;
using runtime_detail::AppendQueuedStateCommit;
using runtime_detail::ApplyDamageOutcome;
using runtime_detail::ApplyDamageTo;
using runtime_detail::ClearCasterCast;
using runtime_detail::ConsumeDecoys;
using runtime_detail::DecoyConsumption;
using runtime_detail::DecoyHold;
using runtime_detail::DecoyMissStatusId;
using runtime_detail::EquippedShieldBlock;
using runtime_detail::FindEquippedShield;
using runtime_detail::ForgetMobEnmityIndicators;
using runtime_detail::GetCombatModifier;
using runtime_detail::kAmbientMobLeashYalms;
using runtime_detail::kCorpseDespawnMs;
using runtime_detail::kEnmityIndicatorPendingResend;
using runtime_detail::kHumanoidMobRaceId;
using runtime_detail::KillRewardRecipients;
using runtime_detail::kMeleeSpreadArriveYalms;
using runtime_detail::kMeleeSpreadFreshMs;
using runtime_detail::kMeleeSpreadGroundSlack;
using runtime_detail::kMeleeSpreadGroupRangeYalms;
using runtime_detail::kMeleeSpreadHoldSlackYalms;
using runtime_detail::kMeleeSpreadKeepYalms;
using runtime_detail::kMeleeSpreadStepMs;
using runtime_detail::kMeleeSpreadTryStepRadians;
using runtime_detail::kMobDeathSubState;
using runtime_detail::kMobRecoveryDivisor;
using runtime_detail::kMobRecoveryIntervalMs;
using runtime_detail::kMoveActorStateArrived;
using runtime_detail::kSilentDeathDrainAnimationId;
using runtime_detail::kStopRingEpsilon;
using runtime_detail::kTpCap;
using runtime_detail::MobDecisionDraw;
using runtime_detail::MobHitDirectionOnPlayer;
using runtime_detail::NpcInRingFacing;
using runtime_detail::NpcMovementStepResult;
using runtime_detail::RejectIncompleteMobCallback;
using runtime_detail::ResolveCoveredVictim;
using runtime_detail::RollCounterChance;
using runtime_detail::ShouldRetaliate;

[[nodiscard]] double LookAtRotation(
    double ownerX,
    double ownerZ,
    double x,
    double z)
{
    if (ownerX == x && ownerZ == z)
    {
        return 0.0;
    }
    const double dx = ownerX - x;
    const double dz = ownerZ - z;
    return kPi - std::atan2(dz, dx) + (kPi / 2.0);
}

// A caster-job mob with no behavior, spell list or fixed spell has nothing to cast.
[[nodiscard]] bool CasterHasNothingToCast(const MobState& state, const MobBehavior* const casterBehavior)
{
    return state.isCaster && casterBehavior == nullptr && state.spellListId == 0U && state.spellId == 0U;
}

// An enemy list caster without a behavior chases into melee, swings and uses its
// skill list between spells.
[[nodiscard]] bool CastsBetweenSwings(const MobState& state, const MobBehavior* const casterBehavior)
{
    return state.isCaster && casterBehavior == nullptr && state.spellListId != 0U && IsMobEnemyToPlayer(state);
}

namespace runtime_detail
{

inline constexpr std::uint16_t kMoveActorStateWalking         = 1U;
inline constexpr double        kMonsterFacingThresholdRadians = kPi / 18.0;
// Retry an exhausted corridor at most once per second for a stationary goal.
inline constexpr std::uint64_t kMobPathRetryMillis = 1000U;
// An engaged ambient mob blocked from an out-of-reach target gives up after this much chase time.
inline constexpr std::uint64_t kMobUnreachableGiveUpMillis = 6000U;

[[nodiscard]] double RotationDelta(double left, double right)
{
    const double delta = std::fmod(std::abs(left - right), 2.0 * kPi);
    return delta > kPi ? 2.0 * kPi - delta : delta;
}

// A stationary turn: the current position with the new rotation, as a 0x00CF.
void AppendMobFacing(
    std::vector<protocol::SubPacket>& sends,
    MobState&                         state)
{
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildMoveActorToPositionPacket(
            state.actorId,
            static_cast<float>(state.position.x),
            static_cast<float>(state.position.y),
            static_cast<float>(state.position.z),
            static_cast<float>(state.position.rotation),
            kMoveActorStateArrived,
            0,
            ResolveActorHoverHeight(state.classId, state.actorId));
    if (packet.has_value())
    {
        sends.push_back(std::move(*packet));
        state.lastSentRotation = state.position.rotation;
    }
}

NpcMovementStepResult AppendNpcMovementStep(
    MapRuntime&                       runtime,
    std::vector<protocol::SubPacket>& sends,
    MobState&                         state,
    const CharacterPosition&          targetPosition,
    double                            distanceToTarget,
    double                            stopRing,
    std::uint64_t                     previousTickMillis,
    std::uint64_t                     nowMillis,
    NpcInRingFacing                   inRingFacing,
    bool                              walk)
{
    if (ControlPrevents(state.statusEffects, ControlPrevent::Turn, nowMillis))
    {
        return NpcMovementStepResult::Continuing;
    }
    if (!state.lastSentRotation.has_value())
    {
        state.lastSentRotation = state.position.rotation;
    }
    state.position.rotation = LookAtRotation(
        state.position.x, state.position.z, targetPosition.x, targetPosition.z);

    if (ControlPrevents(state.statusEffects, ControlPrevent::Movement, nowMillis))
    {
        if (inRingFacing == NpcInRingFacing::Send)
        {
            AppendMobFacing(sends, state);
        }
        return NpcMovementStepResult::Continuing;
    }

    if (distanceToTarget <= stopRing + kStopRingEpsilon)
    {
        state.movementStepCount = 0U;
        if (inRingFacing == NpcInRingFacing::Send &&
            RotationDelta(*state.lastSentRotation, state.position.rotation) >
                kMonsterFacingThresholdRadians)
        {
            AppendMobFacing(sends, state);
        }
        return NpcMovementStepResult::Arrived;
    }

    const NavmeshProvider& navmesh   = runtime.Movement().Navmeshes().ProviderForZone(state.zoneId);
    const auto             samePoint = [](const CharacterPosition& left, const CharacterPosition& right)
    {
        return std::abs(left.x - right.x) <= kStopRingEpsilon &&
               std::abs(left.y - right.y) <= kStopRingEpsilon &&
               std::abs(left.z - right.z) <= kStopRingEpsilon;
    };
    if (navmesh.HasNavmesh() && state.movementRetryGoal &&
        samePoint(*state.movementRetryGoal, targetPosition) &&
        samePoint(state.movementRetryPosition, state.position) &&
        nowMillis < state.movementRetryAfterMillis &&
        state.movementRetryAfterMillis - nowMillis <= kMobPathRetryMillis)
    {
        return NpcMovementStepResult::Continuing;
    }
    state.movementRetryGoal.reset();
    const auto deferPathRetry = [&]()
    {
        state.movementRetryGoal        = targetPosition;
        state.movementRetryPosition    = state.position;
        state.movementRetryAfterMillis = nowMillis + kMobPathRetryMillis;
    };

    const std::vector<CharacterPosition> path = navmesh.GetPathInRange(
        state.position,
        targetPosition,
        0.0,
        std::numeric_limits<std::size_t>::max(),
        stopRing);
    if (path.empty())
    {
        if (navmesh.HasNavmesh())
        {
            deferPathRetry();
        }
        return NpcMovementStepResult::NoPath;
    }

    std::size_t       terminalIndex             = path.size() - 1U;
    CharacterPosition terminal                  = path.back();
    const auto        distanceSquaredFromTarget = [&targetPosition](const CharacterPosition& point)
    {
        const double dx = point.x - targetPosition.x;
        const double dz = point.z - targetPosition.z;
        return dx * dx + dz * dz;
    };
    if (stopRing > 0.0 &&
        distanceSquaredFromTarget(terminal) <= stopRing * stopRing)
    {
        // Providers omit the current pose. Include it conceptually so a
        // one-point route can still cross into the final target's ring.
        for (std::size_t inside = path.size(); inside > 0U; --inside)
        {
            const CharacterPosition& from = inside == 1U
                                                ? state.position
                                                : path[inside - 2U];
            if (distanceSquaredFromTarget(from) <= stopRing * stopRing)
            {
                continue;
            }

            terminalIndex                     = inside - 1U;
            const CharacterPosition& to       = path[terminalIndex];
            const double             dx       = to.x - from.x;
            const double             dz       = to.z - from.z;
            const double             a        = dx * dx + dz * dz;
            const double             b        = 2.0 * ((from.x - targetPosition.x) * dx +
                                                       (from.z - targetPosition.z) * dz);
            const double             c        = distanceSquaredFromTarget(from) - stopRing * stopRing;
            const double             fraction = std::clamp(
                (-b - std::sqrt(std::max(0.0, b * b - 4.0 * a * c))) / (2.0 * a),
                0.0,
                1.0);
            terminal.x = from.x + dx * fraction;
            terminal.y = from.y + (to.y - from.y) * fraction;
            terminal.z = from.z + dz * fraction;
            break;
        }
    }

    const std::uint64_t deltaMs =
        (previousTickMillis == 0U || nowMillis < previousTickMillis)
            ? 0U
            : nowMillis - previousTickMillis;
    if (deltaMs == 0U)
    {
        return NpcMovementStepResult::Continuing;
    }
    const double stepLength =
        (walk ? state.walkSpeed : state.movementSpeed) * HeavyMobMovementMultiplier(state, nowMillis) *
        (static_cast<double>(deltaMs) / 1000.0);

    const CharacterPosition stepStart = state.position;

    double remaining = stepLength;
    bool   arrived   = false;
    bool   clamped   = false;
    for (std::size_t index = 0U; index <= terminalIndex; ++index)
    {
        const CharacterPosition& destination = index == terminalIndex
                                                   ? terminal
                                                   : path[index];
        const double             dx          = destination.x - state.position.x;
        const double             dz          = destination.z - state.position.z;
        const double             distance    = std::sqrt(dx * dx + dz * dz);
        if (distance <= 1e-6)
        {
            arrived = index == terminalIndex;
            continue;
        }

        const double      advance   = std::min(remaining, distance);
        const double      fraction  = advance / distance;
        CharacterPosition requested = state.position;
        requested.x += dx * fraction;
        requested.y += (destination.y - state.position.y) * fraction;
        requested.z += dz * fraction;
        if (navmesh.HasNavmesh())
        {
            // Each path segment advances on connected walkable polygons.
            const auto surface = navmesh.MoveAlongSurface(state.position, requested);
            if (!surface)
            {
                state.position = stepStart;
                deferPathRetry();
                return NpcMovementStepResult::NoPath;
            }
            state.position = *surface;
            if (std::hypot(state.position.x - requested.x, state.position.z - requested.z) > kStopRingEpsilon)
            {
                if (samePoint(state.position, stepStart))
                {
                    state.position = stepStart;
                    deferPathRetry();
                    return NpcMovementStepResult::NoPath;
                }
                arrived = false;
                clamped = true;
                deferPathRetry();
                break;
            }
        }
        else
        {
            state.position = requested;
        }
        remaining -= advance;
        if (advance < distance)
        {
            break;
        }
        arrived = index == terminalIndex;
    }

    if (!navmesh.HasNavmesh())
    {
        if (const auto snapped = runtime.Movement().SnapToGround(state.zoneId, state.position); snapped.has_value())
        {
            state.position = *snapped;
        }
    }
    if (arrived && navmesh.HasNavmesh() &&
        distanceSquaredFromTarget(state.position) > (stopRing + kStopRingEpsilon) * (stopRing + kStopRingEpsilon))
    {
        deferPathRetry();
    }

    // Every step goes out: world drains each session's queue every 100 ms, and
    // a step is about 1.7y at run speed, so the client keeps the mob in sync.
    state.movementStepCount += 1U;
    const std::uint16_t moveState =
        arrived || clamped ? kMoveActorStateArrived : walk ? kMoveActorStateWalking
                                                           : kMoveActorStateRunning;
    if (arrived || clamped)
    {
        state.movementStepCount = 0U;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildMoveActorToPositionPacket(
            state.actorId,
            static_cast<float>(state.position.x),
            static_cast<float>(state.position.y),
            static_cast<float>(state.position.z),
            static_cast<float>(state.position.rotation),
            moveState,
            0,
            ResolveActorHoverHeight(state.classId, state.actorId));
    if (packet.has_value())
    {
        sends.push_back(std::move(*packet));
        state.lastSentRotation = state.position.rotation;
    }
    return arrived ? NpcMovementStepResult::Arrived
                   : NpcMovementStepResult::Continuing;
}

} // namespace runtime_detail

[[nodiscard]] double DolRandom01()
{
    static thread_local std::mt19937_64 generator(std::random_device{}());
    return std::uniform_real_distribution<double>(0.0, 1.0)(generator);
}

namespace
{

// Every retail KO, players' too, repeats the unchanged sub-stat four times
// in one viewer's capture [RCAP attack_rat 288-291, ifrit_fight 7750-7753, 8986-8993].
inline constexpr int          kRetailKoSubStatCopies = 4;
inline constexpr std::uint8_t kRetailKoTextLog       = 0x20U;
inline constexpr std::uint8_t kRetailKoHateTypeDead  = 4U;

// Retail's monster KO ahead of the killing blow [RCAP ifrit_fight 7750-7758]: the
// sub-stat copies, the killer's StatusLoss row on the corpse, 0x0134, the corpse's
// worldMaster text and its three speed bands twice. Returns the packet count.
std::size_t appendRetailKoBurst(
    const MobState&                   state,
    const std::uint32_t               killerActorId,
    std::vector<protocol::SubPacket>& sends)
{
    const std::size_t first = sends.size();
    for (int copy = 0; copy < kRetailKoSubStatCopies; ++copy)
    {
        AppendNpcChantClear(sends, state.actorId, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
    }
    if (state.deathStatusLossId != 0U && killerActorId != 0U)
    {
        protocol::map::CommandResult loss;
        loss.targetId = state.actorId;
        loss.effectId = runtime_detail::StatusRowEffectId(runtime_detail::kStatusLossRowEffectType, state.deathStatusLossId);
        if (std::optional<protocol::SubPacket> packet = protocol::map::BuildCommandResultX01Packet(
                killerActorId, runtime_detail::kStatusLossAnimationId, 0U, loss))
        {
            sends.push_back(std::move(*packet));
        }
    }
    const std::uint32_t mainState = state.deathMainState != 0U ? state.deathMainState : protocol::map::kSetActorStateDead;
    if (std::optional<protocol::SubPacket> death =
            protocol::map::BuildSetActorStatePacket(state.actorId, mainState, kMobDeathSubState))
    {
        sends.push_back(std::move(*death));
    }
    if (state.deathTextId != 0U)
    {
        if (std::optional<protocol::SubPacket> text = protocol::map::BuildGameMessageWithoutActorPacket(
                state.actorId, kWorldMasterActorId, state.deathTextId, kRetailKoTextLog))
        {
            sends.push_back(std::move(*text));
        }
    }
    const std::array<float, 3> bands = { protocol::map::kSetActorSpeedDefaultStop, static_cast<float>(state.walkSpeed), static_cast<float>(state.movementSpeed) };
    for (int copy = 0; copy < 2; ++copy)
    {
        if (std::optional<protocol::SubPacket> packet = protocol::map::BuildSetActorSpeedBandsPacket(state.actorId, bands))
        {
            sends.push_back(std::move(*packet));
        }
    }
    return sends.size() - first;
}

// Aegis Boon and Featherfoot recover here.
inline constexpr std::uint32_t kAegisBoonHealCap           = 703U;
inline constexpr std::uint32_t kFeatherfootPercent         = 25U;
inline constexpr std::uint32_t kFeatherfootEnhancedPercent = 50U;
inline constexpr std::uint8_t  kEnhancedTier               = 2U;
inline constexpr std::uint32_t kPercentDivisor             = 100U;

enum class DefensiveRecovery
{
    None,
    Hp,
    Mp,
};

// One one-shot status consumed by the matching result of a mob's physical action.
struct DefensiveReaction
{
    bahamut::StatusEffect status;
    ActionResolution      resolution;
    DefensiveRecovery     recovery;
    std::uint16_t         recoveryTextId;
    std::uint32_t         recoveryEffectId;
};

inline constexpr std::array<DefensiveReaction, 3> kDefensiveReactions{ {
    { bahamut::StatusEffect::AegisBoon, ActionResolution::Block, DefensiveRecovery::Hp, 33008U, 0x30000100U },
    { bahamut::StatusEffect::Foresight, ActionResolution::Parry, DefensiveRecovery::None, 0U, 0U },
    { bahamut::StatusEffect::Featherfoot, ActionResolution::Evade, DefensiveRecovery::Mp, 33010U, 0x30000300U },
} };

std::size_t reactionIndex(const bahamut::StatusEffect status)
{
    const auto found = std::find_if(kDefensiveReactions.begin(), kDefensiveReactions.end(), [status](const DefensiveReaction& reaction)
                                    {
                                        return reaction.status == status;
                                    });
    return static_cast<std::size_t>(found - kDefensiveReactions.begin());
}

std::size_t reactionIndex(const ActionResolution resolution)
{
    const auto found = std::find_if(kDefensiveReactions.begin(), kDefensiveReactions.end(), [resolution](const DefensiveReaction& reaction)
                                    {
                                        return reaction.resolution == resolution;
                                    });
    return static_cast<std::size_t>(found - kDefensiveReactions.begin());
}

struct DefensiveHold
{
    std::uint32_t                                                       actorId           = 0;
    std::uint64_t                                                       sessionGeneration = 0;
    std::array<std::optional<StatusEffect>, kDefensiveReactions.size()> effects;
    std::array<bool, kDefensiveReactions.size()>                        spent{};

    [[nodiscard]] bool Holds(const bahamut::StatusEffect status) const
    {
        return effects[reactionIndex(status)].has_value();
    }
};

DefensiveHold captureDefensiveEffects(BattleCommandDispatchStats& stats, const MobState& attacker, const MapSession* victim, IMapLuaRuntime* lua, std::uint64_t now)
{
    DefensiveHold hold;
    if (!victim || !victim->character || victim->IsKO() || victim->tonicMedicineRaisePending)
    {
        return hold;
    }
    hold.actorId           = victim->ActorId();
    hold.sessionGeneration = victim->registrationGeneration != 0 ? victim->registrationGeneration : victim->sessionId;
    for (std::size_t i = 0; i < kDefensiveReactions.size(); ++i)
    {
        const auto  statusId = static_cast<std::uint32_t>(kDefensiveReactions[i].status);
        const auto* effect   = FindCombatStatus(victim->statusEffects, statusId);
        if (effect && !effect->IsExpired(now) && !MedicineStatusChangeHeld(*victim, statusId))
        {
            hold.effects[i] = *effect;
        }
    }
    stats.targetAegisBoon      = hold.Holds(bahamut::StatusEffect::AegisBoon);
    stats.targetForesight      = hold.Holds(bahamut::StatusEffect::Foresight);
    stats.targetFeatherfoot    = hold.Holds(bahamut::StatusEffect::Featherfoot);
    stats.targetRawEvadeRate   = GetActorModifier(*victim, hold.actorId, kRawEvadeRateModifierId);
    const auto shield          = FindEquippedShield(*victim->character, lua);
    stats.targetCanBlock       = shield.has_value() || GetActorModifier(*victim, hold.actorId, kCanBlockModifierId) != 0;
    const auto& parameters     = victim->character->parameters;
    stats.targetBlockRate      = (shield ? shield->blockRate : 0) + parameters.blockRate + GetActorModifier(*victim, hold.actorId, kBlockRateModifierId);
    stats.targetBlockReduction = (shield ? shield->blockStrength : 0) + GetActorModifier(*victim, hold.actorId, kBlockModifierId);
    stats.targetParry          = parameters.parry + GetActorModifier(*victim, hold.actorId, kParryModifierId) + RampageParryModifier(victim->statusEffects);
    stats.targetRawParryRate   = GetActorModifier(*victim, hold.actorId, kRawParryRateModifierId);
    stats.targetRawBlockRate   = GetActorModifier(*victim, hold.actorId, kRawBlockRateModifierId);
    stats.hitDirection         = ComputeHitDirection(attacker.position, victim->character->position);
    return hold;
}

std::uint32_t defensiveRecoveryAmount(const DefensiveReaction& reaction, const StatusEffect& captured, const std::uint32_t mitigated)
{
    switch (reaction.recovery)
    {
        case DefensiveRecovery::Hp:
            return std::min(mitigated, kAegisBoonHealCap);
        case DefensiveRecovery::Mp:
        {
            // The share of the pre-hit amount rounds upward.
            const std::uint32_t percent = captured.tier == kEnhancedTier ? kFeatherfootEnhancedPercent : kFeatherfootPercent;
            return (mitigated * percent + kPercentDivisor - 1U) / kPercentDivisor;
        }
        case DefensiveRecovery::None:
            break;
    }
    return 0U;
}

// Spends the held status that the row's resolution matches, once per hold. Callers apply the damage of
// the same row or batch first, so the recovery lands on the pool that damage left.
void applyDefensiveEffect(MapRuntime& runtime, MapSessionContainer& sessions, DefensiveHold& hold, const ActionResult& row, std::uint64_t now, std::vector<protocol::SubPacket>& sends)
{
    const std::size_t index = reactionIndex(row.resolution);
    if (index == kDefensiveReactions.size() || row.targetActorId != hold.actorId || hold.spent[index] || !hold.effects[index])
    {
        return;
    }
    hold.spent[index] = true;
    auto* victim      = sessions.FindSessionByCharacterId(hold.actorId);
    if (!victim || !victim->character || victim->IsKO() || victim->tonicMedicineRaisePending ||
        (victim->registrationGeneration != 0 ? victim->registrationGeneration : victim->sessionId) != hold.sessionGeneration)
    {
        return;
    }
    const DefensiveReaction& reaction = kDefensiveReactions[index];
    const auto&              captured = *hold.effects[index];
    const auto               fullId   = ToRawEffectId(captured.id) + kCharacterStatusEffectIdBase;
    const auto*              live     = FindCombatStatus(victim->statusEffects, fullId);
    if (!live || live->instanceGeneration != captured.instanceGeneration || live->IsExpired(now) ||
        MedicineStatusChangeHeld(*victim, fullId))
    {
        return;
    }
    const bool          hp       = reaction.recovery == DefensiveRecovery::Hp;
    const std::uint32_t before   = hp ? victim->Hp() : victim->character->parameters.mp;
    const std::uint32_t maximum  = hp ? victim->HpMax() : victim->character->parameters.mpMax;
    const std::uint32_t recovery = defensiveRecoveryAmount(reaction, captured, row.amountMitigated);
    const std::uint32_t after    = std::min(maximum, before + recovery);
    auto                removed  = runtime.RemoveActorStatusEffect(victim->sessionId, hold.actorId, fullId, captured.instanceGeneration, true, hold.sessionGeneration);
    if (!removed.Succeeded())
    {
        return;
    }
    sends.insert(sends.end(), std::make_move_iterator(removed.clientSends.begin()), std::make_move_iterator(removed.clientSends.end()));
    if (reaction.recovery == DefensiveRecovery::None)
    {
        return;
    }
    auto changed = hp ? runtime.SetActorHp(victim->sessionId, after) : runtime.SetActorMp(victim->sessionId, after);
    sends.insert(sends.end(), std::make_move_iterator(changed.clientSends.begin()), std::make_move_iterator(changed.clientSends.end()));
    if (changed.Succeeded())
    {
        protocol::map::CommandResult recovered;
        recovered.targetId          = hold.actorId;
        recovered.amount            = static_cast<std::uint16_t>(after - before);
        recovered.worldMasterTextId = reaction.recoveryTextId;
        recovered.effectId          = reaction.recoveryEffectId;
        recovered.hitNum            = 1U;
        auto packet                 = protocol::map::BuildCommandResultX01Packet(hold.actorId, 0x7C000062U, 0U, recovered);
        if (packet)
        {
            sends.push_back(std::move(*packet));
        }
    }
}

// For a batch whose damage was already applied as one unit.
void applyDefensiveEffects(MapRuntime& runtime, MapSessionContainer& sessions, DefensiveHold& hold, std::span<const ActionResult> rows, std::uint64_t now, std::vector<protocol::SubPacket>& sends)
{
    for (const auto& row : rows)
    {
        applyDefensiveEffect(runtime, sessions, hold, row, now, sends);
    }
}

inline constexpr std::uint32_t kOutmaneuverBlockTp   = 200U;
inline constexpr std::uint32_t kOutmaneuverMpPercent = 10U;

// Each block adds TP while Outmaneuver II is held, and MP at the enhanced tier. The status stays.
// The hit amount is the row's damage after the block and before Stoneskin, or the prevented amount when Aegis Boon absorbed it.
void applyOutmaneuverBlock(MapRuntime& runtime, MapSessionContainer& sessions, const ActionResult& row, std::uint32_t amount, std::uint64_t now, std::vector<protocol::SubPacket>& sends)
{
    if (row.resolution != ActionResolution::Block)
    {
        return;
    }
    auto* victim = sessions.FindSessionByCharacterId(row.targetActorId);
    if (!victim || !victim->character || victim->IsKO() || victim->tonicMedicineRaisePending)
    {
        return;
    }
    const auto  statusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Outmaneuver2);
    const auto* held     = FindCombatStatus(victim->statusEffects, statusId);
    if (!held || held->IsExpired(now) || MedicineStatusChangeHeld(*victim, statusId))
    {
        return;
    }
    const std::uint32_t mp = held->tier == kEnhancedTier ? (amount * kOutmaneuverMpPercent + kPercentDivisor - 1U) / kPercentDivisor : 0U;
    auto                tp = runtime.SetActorTp(victim->sessionId, victim->character->parameters.tp + kOutmaneuverBlockTp);
    sends.insert(sends.end(), std::make_move_iterator(tp.clientSends.begin()), std::make_move_iterator(tp.clientSends.end()));
    if (mp > 0U)
    {
        auto changed = runtime.SetActorMp(victim->sessionId, victim->character->parameters.mp + mp);
        sends.insert(sends.end(), std::make_move_iterator(changed.clientSends.begin()), std::make_move_iterator(changed.clientSends.end()));
    }
}

void readDefenseResult(ActionResult& row, const MapLuaRuntimeAction& action)
{
    row.amountMitigated = action.actionAmountMitigated;
    if (action.actionDefense == 2U)
    {
        row.resolution = ActionResolution::Block;
    }
    else if (action.actionDefense == 3U)
    {
        row.resolution = ActionResolution::Parry;
    }
    else if (action.actionDefense == 4U)
    {
        row.resolution = ActionResolution::Evade;
    }
}

// scripts/enum/modifier.lua KNOCKBACK_IMMUNE.
inline constexpr std::uint32_t kKnockbackImmuneModifierId = 130U;

struct MobKnockback
{
    std::uint32_t moveBits = 0; // 0 moves nothing
    double        units    = 0.0;
};

// Effect id move bits and the distance they move (xivl-decomp:docs/actor/forced-displacement.md).
MobKnockback MobKnockbackFor(const std::uint32_t commandId)
{
    switch (commandId)
    {
        case 23079U: // Hoofkick
        case 23091U: // Head Butt
        case 23362U: // Vulcan Burst
        case 23578U:
            return { 0x1E00U, 10.0 };
        case 23167U: // Head Butt, short
            return { 0x1800U, 3.0 };
        default:
            return {};
    }
}

// A player ability on self, or a mob skill whose leaf declares the self target.
bool TargetsCaster(const BattleCommandSpec& spec, const std::uint32_t commandId)
{
    return spec.targetPolicy == BattleCommandTargetPolicy::Self ||
           (FindAbility(commandId) != nullptr &&
            ResolveBattleCommandTargetPolicy(spec) == BattleCommandTargetPolicy::Self);
}

} // namespace

void MapRuntime::TickMobs(const std::uint64_t nowMillis)
{
    TickMobs(nowMillis, MobTickPhase::All);
}

void MapRuntime::TickMobMaintenance(const std::uint64_t nowMillis)
{
    TickMobs(nowMillis, MobTickPhase::Maintenance);
}

void MapRuntime::TickMobs(const std::uint64_t nowMillis, const MobTickPhase phase)
{
    if (phase != MobTickPhase::Combat)
    {
        ReconcileAmbientMobSpawns(nowMillis);
    }

    for (std::uint32_t mobActorId : mobs_.MobIds())
    {
        const MobState* mob = mobs_.Get(mobActorId);
        if (mob == nullptr)
        {
            continue;
        }
        const std::uint32_t     zoneId          = mob->zoneId;
        const CharacterPosition preTickPosition = mob->position;
        // Ambient rows are public. A row owned by an instance names that
        // instance's actors and must not reach the rest of the zone. Read the
        // scope before the tick, which may remove a despawning row.
        const MapBroadcastScope senderScope = ActorBroadcastScope(mobActorId);

        MapMobTickResult tickResult = TickMobAt(mobActorId, nowMillis, phase);

        const MobState*         afterTick = mobs_.Get(mobActorId);
        const CharacterPosition aoiPosition =
            afterTick != nullptr ? afterTick->position : preTickPosition;

        BroadcastToZone(
            zoneId,
            std::move(tickResult.clientSends),
            0,
            aoiPosition,
            senderScope);
    }
    if (phase != MobTickPhase::Combat)
    {
        RetryNormalLoot();
        TickLootList(nowMillis);
        Inventory().RetryMateriaConversions();
        Inventory().RetryResourceMedicines(nowMillis);
    }
}

bool MapRuntime::ApplyQueuedBattleForcedMove(
    std::optional<BattleForcedMove>& pending, std::vector<protocol::SubPacket>& sends)
{
    if (!pending)
    {
        return false;
    }
    const BattleForcedMove move = *pending;
    pending.reset();
    TargetFind  find(sessions_, mobs_, move.source.actorId);
    const auto* source = mobs_.Get(move.source.actorId);
    // The client still moves a target the same result knocked out.
    const bool pushed = move.pushYalms > 0.0;
    if (source == nullptr ||
        !find.IsValidTarget(move.source, { TargetRelation::Self, TargetLife::Alive }) ||
        (!find.IsValidTarget(move.target, { TargetRelation::Hostile, TargetLife::Alive }) &&
         !find.IsValidTarget(move.target, { TargetRelation::Hostile, TargetLife::Dead })))
    {
        return false;
    }
    if (!pushed)
    {
        const auto* behavior = MobBehaviors().BehaviorFor(*source);
        if (behavior == nullptr || !behavior->drawInImmunityModifier.has_value() ||
            GetCombatModifier(sessions_, mobs_, move.target.actorId, *behavior->drawInImmunityModifier) > 0)
        {
            return false;
        }
    }
    MapSession*              player = sessions_.FindSessionByCharacterId(move.target.actorId);
    MobState*                mob    = move.target.kind == TargetKind::Mob && mobs_.Get(move.target.actorId)
                                          ? &mobs_.GetOrCreate(move.target.actorId)
                                          : nullptr;
    const CharacterPosition* start  = mob ? &mob->position : player && player->character ? &player->character->position
                                                                                         : nullptr;
    if (!start)
    {
        return false;
    }
    BattleMovementBoundary boundary;
    std::string            privateArea;
    std::uint32_t          privateType = 0;
    // TargetFind already authenticated same live zone/content ownership. Keep
    // private geometry on its exact owner, never on a zone-name approximation.
    if (player && player->character && player->character->currentPrivateArea)
    {
        privateArea     = *player->character->currentPrivateArea;
        privateType     = player->character->currentPrivateAreaType;
        const auto area = std::find_if(player->contentAreas.begin(), player->contentAreas.end(), [&](const MapContentAreaState& value)
                                       {
                                           return !value.isFinished && value.areaName == privateArea && value.privateAreaType == privateType;
                                       });
        if (area == player->contentAreas.end())
        {
            return false;
        }
        boundary = area->battleMovementBoundary;
    }
    std::vector<BattleObjectCollision> collisions;
    for (const BattleObjectCollision& collision : battleObjectCollisions_)
    {
        if (collision.zoneId == source->zoneId && collision.privateAreaName == privateArea && collision.privateAreaLevel == privateType)
        {
            collisions.push_back(collision);
        }
    }
    // The client's destinations: xivl-decomp:docs/actor/forced-displacement.md
    CharacterPosition requested = *start;
    const double      dx        = start->x - source->position.x;
    const double      dy        = start->y - source->position.y;
    const double      dz        = start->z - source->position.z;
    if (pushed)
    {
        if (const double length = std::hypot(dx, dy, dz); length > 0.000001)
        {
            requested.x += dx / length * move.pushYalms;
            requested.y += dy / length * move.pushYalms;
            requested.z += dz / length * move.pushYalms;
        }
    }
    else
    {
        requested          = source->position;
        requested.rotation = start->rotation;
        if (const double length = std::hypot(dx, dz); length > 0.000001)
        {
            requested.x += dx / length * source->bodyRadius;
            requested.z += dz / length * source->bodyRadius;
        }
    }
    const auto destination = ResolveBattleDrawInEndpoint(*start, requested, boundary, Movement().Navmeshes().ProviderForZone(source->zoneId), collisions);
    if (!destination || std::sqrt(
                            std::pow(destination->x - start->x, 2.0) +
                            std::pow(destination->y - start->y, 2.0) +
                            std::pow(destination->z - start->z, 2.0)) < 0.05)
    {
        return false;
    }
    const auto packet = protocol::map::BuildMoveActorToPositionPacket(move.target.actorId,
                                                                      static_cast<float>(destination->x),
                                                                      static_cast<float>(destination->y),
                                                                      static_cast<float>(destination->z),
                                                                      static_cast<float>(destination->rotation),
                                                                      kMoveActorStateArrived,
                                                                      0,
                                                                      mob ? ResolveActorHoverHeight(mob->classId, mob->actorId) : 0.0F);
    if (!packet)
    {
        return false;
    }
    if (player)
    {
        const CharacterPosition previous = player->character->position;
        player->character->position      = *destination;
        if (!players_.UpdatePlayerPosition(*player).Succeeded())
        {
            player->character->position = previous;
            return false;
        }
        player->seamlessHasLastSample = false;
        player->moveState             = kMoveActorStateArrived;
        static_cast<void>(Movement().StagePositionPersistence(*player));
        MapRuntimeResult tradeCleanup;
        Inventory().CancelSeparatedTrade(tradeCleanup, *player);
        sends.insert(sends.end(),
                     std::make_move_iterator(tradeCleanup.clientSends.begin()),
                     std::make_move_iterator(tradeCleanup.clientSends.end()));
        QueuePendingBackendSends(player->sessionId, tradeCleanup);

        Movement().BroadcastPlayerMove(*player);
        static_cast<void>(SyncPlayerVisibility(*player));
    }
    else
    {
        mob->position = *destination;
        mob->roamDestination.reset();
        mob->movementStepCount = 0;
        mob->lastTickMillis    = CurrentMillisecondsUtc();
        mob->lastSentRotation  = destination->rotation;
        sends.push_back(*packet);
    }
    return true;
}

MapMobTickResult MapRuntime::TickMobAt(
    const std::uint32_t mobActorId,
    const std::uint64_t nowMillis)
{
    return TickMobAt(mobActorId, nowMillis, MobTickPhase::All);
}

std::optional<CharacterPosition> MapRuntime::MeleeSpreadStop(
    MobState&                state,
    const std::uint32_t      targetActorId,
    const CharacterPosition& targetPosition,
    const double             targetRadius,
    const std::uint64_t      nowMillis)
{
    MeleeSpreadSolution& solution = meleeSpreads_[targetActorId];
    if (nowMillis - solution.solvedAtMillis > kMeleeSpreadFreshMs || !solution.stops.contains(state.actorId))
    {
        solution.solvedAtMillis = nowMillis;
        solution.stops.clear();
        std::vector<battle::MeleeSpreadMember> members;
        for (const std::uint32_t mobId : mobs_.MobIds())
        {
            const MobState* mob = mobs_.Get(mobId);
            if (mob == nullptr || mob->zoneId != state.zoneId ||
                (mob->isCaster && !CasterHasNothingToCast(*mob, MobBehaviors().CasterBehaviorFor(*mob)) &&
                 !CastsBetweenSwings(*mob, MobBehaviors().CasterBehaviorFor(*mob))) ||
                !IsMobEnemyToPlayer(*mob) ||
                (mob->currentAIState != MobAIState::Aggro && mob->currentAIState != MobAIState::Engaged))
            {
                continue;
            }
            const std::optional<std::uint32_t> top = mob->enmity.TopTarget();
            if (!top.has_value() || *top != targetActorId)
            {
                continue;
            }
            const double body     = battle::BodyRadius(*mob);
            const double stop     = battle::MeleeStopDistance(body, targetRadius, mob->attackRange);
            const double distance = std::hypot(mob->position.x - targetPosition.x, mob->position.z - targetPosition.z);
            if (distance > stop + kMeleeSpreadGroupRangeYalms)
            {
                continue;
            }
            battle::MeleeSpreadMember member;
            member.id        = mobId;
            member.x         = mob->position.x;
            member.z         = mob->position.z;
            member.radius    = stop;
            member.maxRadius = targetRadius + body + mob->attackRange - battle::kMeleeReachMargin;
            member.body      = body;
            // One in range stepping aside still holds its place: counted as arriving,
            // it would yield its stop the moment it set off and turn in place.
            member.standing = distance <= stop + kMeleeSpreadHoldSlackYalms;
            members.push_back(member);
        }
        if (members.size() >= 2U)
        {
            for (const battle::MeleeSpreadStop& stop : battle::SolveMeleeSpread(targetPosition.x, targetPosition.z, members))
            {
                solution.stops[stop.id] = stop;
            }
        }
        if (meleeSpreads_.size() > 256U)
        {
            std::erase_if(
                meleeSpreads_,
                [nowMillis](const auto& entry)
                {
                    return nowMillis - entry.second.solvedAtMillis > 5000U;
                });
        }
    }

    const MeleeSpreadSolution& current = meleeSpreads_[targetActorId];
    const auto                 found   = current.stops.find(state.actorId);
    if (found == current.stops.end())
    {
        state.spreadStop.reset();
        return std::nullopt;
    }

    // The solved stop if it lies on the ground; else the nearest bearing back
    // toward the approach line that does. Without a navmesh the solved point stands.
    const battle::MeleeSpreadStop&   solved = found->second;
    const double                     shift  = battle::MeleeSpreadWrap(solved.theta - solved.theta0);
    const int                        steps  = static_cast<int>(std::ceil(std::abs(shift) / kMeleeSpreadTryStepRadians));
    std::optional<CharacterPosition> chosen;
    bool                             anyGround = false;
    for (int k = 0; k <= steps && !chosen.has_value(); ++k)
    {
        const double      theta                       = solved.theta0 + (steps == 0 ? 0.0 : shift * (steps - k) / steps);
        CharacterPosition point                       = targetPosition;
        point.x                                       = targetPosition.x + solved.radius * std::cos(theta);
        point.z                                       = targetPosition.z + solved.radius * std::sin(theta);
        const std::optional<CharacterPosition> ground = Movement().SnapToGround(state.zoneId, point);
        if (!ground.has_value())
        {
            continue;
        }
        anyGround = true;
        if (std::hypot(ground->x - point.x, ground->z - point.z) <= kMeleeSpreadGroundSlack)
        {
            chosen = *ground;
        }
    }
    if (!chosen.has_value() && !anyGround)
    {
        CharacterPosition point = targetPosition;
        point.x                 = solved.x;
        point.z                 = solved.z;
        chosen                  = point;
    }
    if (!chosen.has_value())
    {
        state.spreadStop.reset();
        return std::nullopt;
    }
    if (state.spreadStop.has_value() &&
        std::hypot(state.spreadStop->x - chosen->x, state.spreadStop->z - chosen->z) <= kMeleeSpreadKeepYalms)
    {
        return state.spreadStop;
    }
    state.spreadStop = chosen;
    return chosen;
}

MapMobTickResult MapRuntime::TickMobAt(
    const std::uint32_t mobActorId,
    const std::uint64_t nowMillis,
    const MobTickPhase  phase)
{
    bool allyFought = false;
    if (MobState* ally = mobs_.Find(mobActorId);
        ally != nullptr && ally->assistsPlayers)
    {
        StepAllyAssist(*ally);
        allyFought = ally->enmity.Size() != 0U || ally->currentAIState == MobAIState::Aggro ||
                     ally->currentAIState == MobAIState::Engaged;
    }
    MapMobTickResult tickResult = TickMobAtBody(mobActorId, nowMillis, phase);
    if (MobState* ally = mobs_.Find(mobActorId);
        ally != nullptr && ally->assistsPlayers)
    {
        RehomeAlly(*ally, allyFought);
    }
    // The body can end a fight or remove a corpse; the claim follows after it.
    // A retail KO corpse keeps its claim until the fade releases it.
    const MobState* mob       = mobs_.Get(mobActorId);
    const bool      claimHeld = mob != nullptr && mob->retailKo && mob->currentAIState == MobAIState::Dead &&
                                mob->deathFadeAtMillis != 0U;
    if (mob != nullptr && mob->claim.has_value() && !claimHeld)
    {
        ReconcileMobClaim(mobs_.GetOrCreate(mobActorId), tickResult.clientSends);
    }
    else if (mob != nullptr && mob->isAttackable && IsMobEnemyToPlayer(*mob) &&
             mob->currentAIState != MobAIState::Dead)
    {
        SyncMonsterGroupAudience(mobs_.GetOrCreate(mobActorId), tickResult.clientSends);
    }
    if (mobs_.Get(mobActorId) != nullptr)
    {
        MobState& state = mobs_.GetOrCreate(mobActorId);
        // Stream departures invalidate delivery even between ratio refreshes.
        std::erase_if(state.enmityIndicators, [&](const auto& entry)
                      {
                          const auto* viewer = sessions_.FindSessionByCharacterId(entry.first);
                          return viewer == nullptr ||
                                 std::find(viewer->streamedActorIds.begin(), viewer->streamedActorIds.end(), mobActorId) == viewer->streamedActorIds.end();
                      });
        if ((state.currentAIState == MobAIState::Aggro || state.currentAIState == MobAIState::Engaged) &&
            state.enmity.TopTarget())
        {
            const bool refreshDue = state.lastEnmityIndicatorTarget != state.enmity.TopTarget() ||
                                    !state.lastEnmityIndicatorMillis || nowMillis < *state.lastEnmityIndicatorMillis ||
                                    nowMillis - *state.lastEnmityIndicatorMillis >= 1000U;
            const auto audience   = MobClaimAudience(state);
            // A viewer filtered out of the audience (locked, loading) was marked pending
            // without a packet; resend as soon as it returns instead of at the next throttle.
            const auto viewerMissing = [&]
            {
                const auto top = state.enmity.TopTarget();
                for (const auto sessionId : audience)
                {
                    const auto* viewer = sessions_.GetSession(sessionId);
                    if (viewer == nullptr || !viewer->character)
                    {
                        continue;
                    }
                    const auto viewerId = viewer->character->id;
                    const auto cached   = state.enmityIndicators.find(viewerId);
                    if (cached == state.enmityIndicators.end() ||
                        cached->second.second != kEnmityIndicatorPendingResend)
                    {
                        continue;
                    }
                    if (viewerId == top || state.enmity.EnmityForEntity(viewerId) ||
                        (state.claim && MobClaimIncludes(*state.claim, viewerId)))
                    {
                        return true;
                    }
                }
                return false;
            };
            if (refreshDue)
            {
                AppendMobEnmityIndicators(state, sessions_, audience, state.enmity.TopTarget(), tickResult.clientSends);
                state.lastEnmityIndicatorMillis = nowMillis;
            }
            else if (viewerMissing())
            {
                AppendMobEnmityIndicators(state, sessions_, audience, state.enmity.TopTarget(), tickResult.clientSends, true);
            }
        }
        else
        {
            ForgetMobEnmityIndicators(state);
        }
    }
    return tickResult;
}

// Retail's corpse fade [RCAP ifrit_fight 8955-8979]: 0x00DE, the 0x00DA fade, each
// viewer's enmity icon cleared from the target it showed, then hateType 4.
void MapRuntime::AppendRetailCorpseFade(MobState& state, std::vector<protocol::SubPacket>& sends)
{
    if (std::optional<protocol::SubPacket> reset = protocol::map::BuildResetHeadPacket(state.actorId))
    {
        sends.push_back(std::move(*reset));
    }
    if (state.deathFadeAnimation != 0U)
    {
        if (std::optional<protocol::SubPacket> fade = protocol::map::BuildUnknown0xDAPacket(state.actorId, state.deathFadeAnimation))
        {
            sends.push_back(std::move(*fade));
        }
    }
    bool cleared = false;
    for (const auto& [viewerId, target] : state.deathEnmityIndicators)
    {
        if (const MapSession* viewer = sessions_.FindSessionByCharacterId(viewerId); viewer != nullptr)
        {
            AppendMobEnmityIndicatorClear(state.actorId, viewer->sessionId, target, sends);
            cleared = true;
        }
    }
    state.deathEnmityIndicators.clear();
    if (!cleared)
    {
        if (std::optional<protocol::SubPacket> clear = protocol::map::BuildSetEnmityIndicatorPacket(
                state.actorId, protocol::map::kSetEnmityIndicatorNoTarget, protocol::map::kSetEnmityIndicatorAmountLocked))
        {
            sends.push_back(std::move(*clear));
        }
    }
    if (state.claim.has_value())
    {
        ReleaseMobClaim(state, kRetailKoHateTypeDead, sends);
    }
    else
    {
        static_cast<void>(AppendNpcHateTypeUpdate(sends, state.actorId, kRetailKoHateTypeDead));
    }
}

MapMobTickResult MapRuntime::TickMobAtBody(
    const std::uint32_t mobActorId,
    const std::uint64_t nowMillis,
    const MobTickPhase  phase)
{
    MapMobTickResult tickResult;
    const MobState*  existing = mobs_.Get(mobActorId);
    if (existing == nullptr)
    {
        tickResult.error = MapMobTickError::MissingMob;
        return tickResult;
    }

    MobState& state = mobs_.GetOrCreate(mobActorId);
    // A Behest target fights only its roster, however an outsider gained enmity.
    if (state.engageContentGroupId != 0U)
    {
        for (const std::uint32_t sessionId : sessions_.SessionIds())
        {
            const MapSession* outsider = sessions_.GetSession(sessionId);
            if (outsider != nullptr && outsider->currentContentGroupId != state.engageContentGroupId &&
                state.enmity.EnmityForEntity(outsider->ActorId()).has_value())
            {
                state.enmity.RemoveEntity(outsider->ActorId());
            }
        }
    }
    const MobAIState    previousAIState    = state.currentAIState;
    const std::uint64_t previousTickMillis = state.lastTickMillis;
    // The lock's 500 ms schedule also runs on combat ticks between maintenance passes.
    constexpr auto tauntedId = static_cast<std::uint32_t>(bahamut::StatusEffect::Taunted);
    if (const auto* taunted = FindDefenderStatus(state.statusEffects, tauntedId))
    {
        if (state.IsKO() || state.Hp() == 0U || taunted->IsExpired(nowMillis) ||
            state.enmity.EnmityLockTarget() != taunted->sourceActorId ||
            !MobTaunterIsAlive(state, taunted->sourceActorId, sessions_, mobs_))
        {
            state.enmity.ClearEnmityLock();
            state.statusEffects.Remove(taunted->id);
            FinalizeMobStatusRecord(state, tauntedId);
            AppendMobStatusSnapshot(tickResult.clientSends, mobActorId);
        }
        else if (taunted->ShouldTick(nowMillis))
        {
            StatusEffect updated = *taunted;
            updated.lastTickAt   = nowMillis;
            ++updated.tickCount;
            state.statusEffects.UpdateFields(updated);
            state.enmity.RefreshEnmityLock();
        }
    }
    if (phase != MobTickPhase::Combat)
    {
        bool expiredAbsorbStatus = false;
        // The closed actor clock emits one DOT pulse before effect ticks and expiry.
        if (!state.IsKO() && state.Hp() > 0U &&
            (!state.lastRegenerationMillis || nowMillis < *state.lastRegenerationMillis ||
             nowMillis - *state.lastRegenerationMillis >= 3000U))
        {
            state.lastRegenerationMillis = nowMillis;
            const auto dot               = static_cast<std::uint32_t>(std::clamp<std::int32_t>(
                GetMobModifier(state, 128U), 0, UINT16_MAX));
            // Refresh rides the same 3 s clock as the player model; a DoT pulse's
            // state publish carries the new MP, otherwise it is published below.
            const std::uint32_t mpBefore = state.mp;
            if (const auto refresh = GetMobModifier(state, kRefreshModifierId); refresh > 0)
            {
                state.mp = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                    static_cast<std::uint64_t>(state.mp) + static_cast<std::uint32_t>(refresh), state.mpMax));
            }
            if (dot > 0U)
            {
                // The row is built before the damage call so a build failure
                // writes no HP; its amount is the post-reaction damage below.
                protocol::map::CommandResult row;
                row.targetId          = mobActorId;
                row.worldMasterTextId = 10105U;
                row.effectId          = 0x30000022U;
                auto visual           = protocol::map::BuildCommandResultX01Packet(mobActorId, 0x7C000062U, 0U, row);
                if (!visual)
                {
                    tickResult.error = MapMobTickError::PacketBuildFailed;
                    return tickResult;
                }
                std::uint32_t credit = 0U;
                if (state.lastNormalAttacker)
                {
                    const auto       handle       = *state.lastNormalAttacker;
                    const auto*      player       = handle.kind == TargetKind::Player
                                                        ? sessions_.FindSessionByCharacterId(handle.actorId)
                                                        : nullptr;
                    const auto*      mob          = handle.kind == TargetKind::Mob ? mobs_.Get(handle.actorId) : nullptr;
                    const auto*      owner        = mob && mob->owningSessionId != 0U ? sessions_.GetSession(mob->owningSessionId) : nullptr;
                    const bool       worldMatches = player
                                                        ? player->worldRegistrationGeneration == state.lastNormalAttackerWorldGeneration
                                                        : mob && (mob->owningSessionId == 0U || (owner &&
                                                                                                 owner->worldRegistrationGeneration == state.lastNormalAttackerWorldGeneration));
                    const bool       dead         = player ? player->IsKO() || player->Hp() == 0U
                                                           : mob && (mob->IsKO() || mob->Hp() == 0U);
                    const TargetFind targets(sessions_, mobs_, mobActorId, nowMillis);
                    if (worldMatches && targets.IsValidTarget(handle,
                                                              { TargetRelation::Any, dead ? TargetLife::Dead : TargetLife::Alive }))
                    {
                        credit = handle.actorId;
                    }
                }
                auto damage = DamageMob(mobActorId, credit, dot, DamageActionType::PoisonPulse, false, 1U, false);
                for (auto& packet : damage.clientSends)
                {
                    tickResult.clientSends.push_back(std::move(packet));
                }
                if (!damage.Succeeded())
                {
                    tickResult.error = MapMobTickError::CharacterSaveFailed;
                    return tickResult;
                }
                RecordBehestPulseDamage(state, damage.actualDamageTaken, dot);
                row.amount = static_cast<std::uint16_t>(std::min<std::uint32_t>(damage.postReactionDamage, kMaxBattleAmount));
                visual     = protocol::map::BuildCommandResultX01Packet(mobActorId, 0x7C000062U, 0U, row);
                if (!visual)
                {
                    tickResult.error = MapMobTickError::PacketBuildFailed;
                    return tickResult;
                }
                tickResult.clientSends.push_back(std::move(*visual));
                if (!AppendActorStateAtQuicklyForAll(tickResult.clientSends, mobActorId))
                {
                    tickResult.error = MapMobTickError::PacketBuildFailed;
                    return tickResult;
                }
            }
            if (dot == 0U && state.mp != mpBefore &&
                !AppendActorStateAtQuicklyForAll(tickResult.clientSends, mobActorId))
            {
                tickResult.error = MapMobTickError::PacketBuildFailed;
                return tickResult;
            }
        }
        if (luaRuntime_ != nullptr && !state.IsKO() && state.Hp() > 0U)
        {
            state.statusEffects.TickEffects(nowMillis, [&](const StatusEffect& effect)
                                            {
                                                const auto       status = luaRuntime_->FireEffectTick(state, state.zoneId, {}, effect);
                                                MapRuntimeResult actionResult;
                                                if (status.Succeeded())
                                                {
                                                    static_cast<void>(ApplyLuaRuntimeActions(actionResult, status));
                                                    tickResult.clientSends.insert(
                                                        tickResult.clientSends.end(),
                                                        std::make_move_iterator(actionResult.clientSends.begin()),
                                                        std::make_move_iterator(actionResult.clientSends.end()));
                                                }
                                                if (status.eventCoroutineId != 0U)
                                                {
                                                    luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
                                                }
                                            });
        }
        bool expiredPart = false;
        // Combo Bloodletter (223127) adds a fixed end-of-bleed hit. onMobLose in
        // bloodletter.lua only drops the regen penalty, so the hit is applied here.
        constexpr std::uint32_t    kComboBloodletterStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Bloodletter);
        constexpr std::uint32_t    kComboBloodletterEndHit   = 570U;
        std::vector<std::uint32_t> bleedEndSources;
        state.statusEffects.CheckExpiry(nowMillis, [&](const StatusEffect& expired)
                                        {
                                            const std::uint32_t fullId = kCharacterStatusEffectIdBase + ToRawEffectId(expired.id);
                                            if (fullId == kComboBloodletterStatusId)
                                            {
                                                bleedEndSources.push_back(expired.sourceActorId);
                                            }
                                            FireMobStatusModifierHook(state, expired, fullId, -1);
                                            // Recovery is the 0x0144 bit clearing alone: no status or 30113 row.
                                            const bool partEffect = IsPartIncapacitationStatusId(fullId);
                                            expiredAbsorbStatus   = expiredAbsorbStatus || !partEffect;
                                            expiredPart           = expiredPart || partEffect;
                                        });
        for (const std::uint32_t sourceActorId : bleedEndSources)
        {
            if (state.IsKO() || state.Hp() == 0U)
            {
                break;
            }
            auto damage = DamageMob(mobActorId, sourceActorId, kComboBloodletterEndHit, DamageActionType::PoisonPulse, false, 1U, false);
            for (auto& packet : damage.clientSends)
            {
                tickResult.clientSends.push_back(std::move(packet));
            }
            if (!damage.Succeeded())
            {
                tickResult.error = MapMobTickError::CharacterSaveFailed;
                return tickResult;
            }
            RecordBehestDamage(mobActorId, sourceActorId, damage.actualDamageTaken);
            protocol::map::CommandResult row;
            row.targetId          = mobActorId;
            row.amount            = static_cast<std::uint16_t>(std::min<std::uint32_t>(damage.postReactionDamage, kMaxBattleAmount));
            row.worldMasterTextId = 10105U;
            row.effectId          = 0x30000022U;
            auto visual           = protocol::map::BuildCommandResultX01Packet(mobActorId, 0x7C000062U, 0U, row);
            if (!visual)
            {
                tickResult.error = MapMobTickError::PacketBuildFailed;
                return tickResult;
            }
            tickResult.clientSends.push_back(std::move(*visual));
            // DamageMob returns the pulse hit without the HP property update.
            if (!AppendActorStateAtQuicklyForAll(tickResult.clientSends, mobActorId))
            {
                tickResult.error = MapMobTickError::PacketBuildFailed;
                return tickResult;
            }
        }
        if (expiredAbsorbStatus)
        {
            AppendMobStatusSnapshot(tickResult.clientSends, mobActorId);
        }
        if (expiredPart)
        {
            AppendMobBreakageUpdate(tickResult.clientSends, state, battleCommandRegistry_);
            if (!state.IsKO())
            {
                AppendQueuedStateCommit(tickResult.clientSends, mobActorId);
            }
        }
    }

    const AmbientMobSpawn* ambientDefinition =
        FindAmbientMobDefinitionByActorId(mobActorId);
    const auto inCombat = [](MobAIState aiState)
    {
        return aiState == MobAIState::Aggro || aiState == MobAIState::Engaged;
    };
    const auto clearWeaponSkill = [&state, &tickResult]()
    {
        if (!state.activeSkillRequest.has_value())
        {
            return;
        }
        if (state.readyingSkill)
        {
            AppendNpcChantClear(tickResult.clientSends, state.actorId, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
            AppendQueuedStateCommit(tickResult.clientSends, state.actorId);
            state.readyingSkill = false;
        }
        state.activeSkillRequest.reset();
        state.skillResolveMillis = 0U;
    };
    const auto distanceFromHome = [&state]()
    {
        const double deltaX = state.homePosition.x - state.position.x;
        const double deltaZ = state.homePosition.z - state.position.z;
        return std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
    };
    // The leash and the unreachable-target rule both drop the fight this way.
    const auto abandonFightForHome = [&state, &clearWeaponSkill, nowMillis]()
    {
        state.unreachableMillis = 0U;
        state.enmity.Reset();
        state.ResetLinkState();
        state.activeBattleCommand.Cancel(nowMillis);
        clearWeaponSkill();
        state.currentAIState     = MobAIState::Returning;
        state.lastRecoveryMillis = nowMillis;
    };

    // A trip chosen on this tick starts its travel clock now; the time the mob
    // stood still before choosing it is not travel.
    bool selectedRoamTrip = false;
    if (phase != MobTickPhase::Maintenance)
    {
        // Enmity seeded after setAttackable(false) never restarts the fight. A
        // content script's ground skill still resolves: an emitter nobody can
        // target strikes where it was aimed.
        const bool groundSkillPending = state.activeSkillRequest.has_value() &&
                                        !state.activeSkillRequest->validCasterHandle &&
                                        state.activeSkillRequest->hasAoeOrigin;
        if (!state.isAttackable && !state.keepsEnmityWhileUnattackable &&
            state.currentAIState != MobAIState::Dead && !groundSkillPending)
        {
            const bool wasFighting = inCombat(state.currentAIState);
            state.enmity.Reset();
            state.ResetLinkState();
            state.activeBattleCommand.Cancel(nowMillis);
            clearWeaponSkill();
            AbandonCasterCast(state, tickResult.clientSends);
            state.roamDestination.reset();
            state.unreachableMillis = 0U;
            state.currentAIState    = MobAIState::Idle;
            state.lastTickMillis    = nowMillis;
            ReleaseMobPeerEnmityOn(mobActorId, tickResult.clientSends);
            if (wasFighting)
            {
                AppendMobCombatExit(tickResult.clientSends, mobActorId);
            }
            return tickResult;
        }

        if (!inCombat(state.currentAIState))
        {
            state.unreachableMillis = 0U;
            state.scriptEngaged     = state.scriptEngaged && state.enmity.Size() != 0U;
        }
        // A Skirmish or leve enemy pulled off its post leashes and walks home as a field mob does.
        // A leve script's own engage may start far from the player, so it does not leash.
        if (inCombat(state.currentAIState) && distanceFromHome() > kAmbientMobLeashYalms &&
            (ambientDefinition != nullptr || (state.owningContentAreaId != 0U && IsSkirmishEnemy(state)) ||
             (!state.scriptEngaged && IsGuildleveEnemy(state))))
        {
            abandonFightForHome();
        }
        if (!state.IsKO() && state.Hp() > 0U &&
            ControlPreventsCommand(state.statusEffects, BattleCommandType::AutoAttack, nowMillis))
        {
            // Clears a readies chant before the request it belongs to goes.
            clearWeaponSkill();
            state.activeBattleCommand.Cancel(nowMillis);
            AbandonCasterCast(state, tickResult.clientSends);
            state.lastTickMillis = nowMillis;
            return tickResult;
        }
        // Content enemies wait for their script, except a leve's and a Skirmish isle's.
        if (state.isHostile &&
            (state.currentAIState == MobAIState::Idle ||
             state.currentAIState == MobAIState::Roam) &&
            state.enmity.Size() == 0U &&
            HasMobBehaviorFlag(state.behaviorFlags, MobBehaviorFlags::Aggressive) &&
            ((state.owningSessionId == 0U && state.owningContentAreaId == 0U) || IsGuildleveEnemy(state) || IsSkirmishEnemy(state)))
        {
            const std::optional<ActorHandle> target =
                FindPassiveDetectionTarget(sessions_, mobs_, state, &Movement().Navmeshes().ProviderForZone(state.zoneId));
            if (target.has_value())
            {
                state.enmity.AddEnmity(target->actorId, kPassiveMobAggroEnmity);
                RemoveAggroStatuses(state, target->actorId);
            }
        }
        const bool hadRoamDestination = state.roamDestination.has_value();
        static_cast<void>(mobStateMachine_.Update(state, nowMillis));
        selectedRoamTrip = !hadRoamDestination && state.roamDestination.has_value() &&
                           state.currentAIState == MobAIState::Roam;

        if (previousAIState != MobAIState::Engaged && state.currentAIState == MobAIState::Engaged &&
            state.isCaster && state.spellListId != 0U && !state.isNotorious)
        {
            // Fresh engagement resets shared readiness; spell recasts survive it.
            state.nextCastMs = 0U;
        }

        if ((ambientDefinition != nullptr || IsGuildleveEnemy(state)) && inCombat(previousAIState) &&
            !inCombat(state.currentAIState) &&
            state.currentAIState != MobAIState::Returning)
        {
            state.lastRecoveryMillis = nowMillis;
            if (distanceFromHome() > kStopRingEpsilon)
            {
                state.currentAIState = MobAIState::Returning;
            }
        }
    }

    if (state.currentAIState == MobAIState::Dead)
    {
        if (state.pendingDeathAtMillis != 0U && nowMillis >= state.pendingDeathAtMillis)
        {
            // The client queues a death state and applies it at the next hit on
            // the actor, so a silent hit from the killer follows it.
            state.pendingDeathAtMillis = 0U;
            const std::uint32_t mainState =
                state.deathMainState != 0U ? state.deathMainState : protocol::map::kSetActorStateDead;
            if (std::optional<protocol::SubPacket> death = protocol::map::BuildSetActorStatePacket(
                    mobActorId, mainState, kMobDeathSubState);
                death.has_value())
            {
                tickResult.clientSends.push_back(std::move(*death));
            }
            protocol::map::CommandResult drain;
            drain.targetId             = mobActorId;
            const std::uint32_t source = state.pendingDeathKillerId != 0U ? state.pendingDeathKillerId : mobActorId;
            if (std::optional<protocol::SubPacket> hit = protocol::map::BuildCommandResultX01Packet(
                    source, kSilentDeathDrainAnimationId, 0U, drain);
                hit.has_value())
            {
                tickResult.clientSends.push_back(std::move(*hit));
            }
            // The fade's hit drains the corpse's change queue, so sent with the
            // death it cuts the sink short; DEATH_FADE_DELAY holds it back.
            if (state.deathFadeAnimation != 0U)
            {
                state.deathFadeAtMillis = nowMillis + state.deathFadeDelayMs;
            }
            if (state.corpseMs != 0U)
            {
                state.corpseRemoveAtMillis = nowMillis + state.corpseMs;
            }
        }
        // A timed corpse goes on the next tick of any phase, not the slower maintenance tick.
        const bool corpseDue = state.corpseRemoveAtMillis != 0U && nowMillis >= state.corpseRemoveAtMillis;
        if (state.deathFadeAtMillis != 0U && (nowMillis >= state.deathFadeAtMillis || (state.retailKo && corpseDue)))
        {
            state.deathFadeAtMillis = 0U;
            if (state.retailKo)
            {
                AppendRetailCorpseFade(state, tickResult.clientSends);
            }
            else if (std::optional<protocol::SubPacket> fade = protocol::map::BuildUnknown0xDAPacket(mobActorId, state.deathFadeAnimation);
                     fade.has_value())
            {
                tickResult.clientSends.push_back(std::move(*fade));
            }
        }
        if (phase == MobTickPhase::Combat && !corpseDue)
        {
            return tickResult;
        }
        if (state.deathMillis == 0U && !corpseDue)
        {
            state.deathMillis = nowMillis;
            return tickResult;
        }
        // A bare remove snaps a corpse back to its standing pose for a frame,
        // so a script that fades its corpses first keeps them past the timer.
        if (!state.keepCorpse && (corpseDue || (state.corpseMs == 0U && nowMillis - state.deathMillis >= kCorpseDespawnMs)))
        {
            const std::uint64_t                registrationGeneration = state.registrationGeneration;
            const bool                         retailKo               = state.retailKo;
            std::optional<protocol::SubPacket> removePacket =
                retailKo ? protocol::map::BuildRemoveActorRetailPacket(mobActorId)
                         : protocol::map::BuildRemoveActorPacket(mobActorId);
            const MapBroadcastScope corpseScope = ActorBroadcastScope(mobActorId);
            if (removePacket.has_value())
            {
                tickResult.clientSends.push_back(*removePacket);
            }
            if (removePacket.has_value() && corpseScope.contentInstanceId == 0)
            {
                // TickMobs broadcasts tickResult from this pose with this scope.
                const std::vector<std::uint32_t> audience =
                    ResolveBroadcastAudience(state.zoneId, corpseScope, 0, state.position);
                RemoveActorFromStreams(
                    mobActorId,
                    &*removePacket,
                    0,
                    nullptr,
                    &audience);
            }
            else
            {
                // Instance copies reach their audience through the scoped broadcast only.
                RemoveActorFromStreams(mobActorId);
            }
            ReleaseMonsterGroupMember(mobActorId, &tickResult.clientSends);
            // Retail sends the remove twice, with the pack group's delete between [RCAP ifrit_fight 9048-9050].
            if (retailKo && removePacket.has_value())
            {
                tickResult.clientSends.push_back(*removePacket);
            }

            RemoveAmbientMobSpawn(mobActorId);
            if (ambientDefinition != nullptr && ambientDefinition->bnpcId != 0U)
            {
                AmbientMobRuntimeState& lifecycle =
                    ambientDefinition->contentInstanceId != 0
                        ? ambientMobInstanceRuntimeStates_[AmbientMobLifecycleKey(*ambientDefinition)]
                        : ambientMobRuntimeStates_[AmbientMobLifecycleKey(*ambientDefinition)];
                lifecycle.manualSpawnOverride     = false;
                lifecycle.conditionDespawnPending = false;
                ScheduleAmbientMobRespawn(
                    *ambientDefinition,
                    nowMillis,
                    registrationGeneration);
            }
            mobs_.Remove(mobActorId);
        }
        return tickResult;
    }

    if (phase != MobTickPhase::Maintenance)
    {
        if (!inCombat(previousAIState) && inCombat(state.currentAIState))
        {
            state.unreachableMillis = 0U;
            AppendMobCombatEntry(state, state.enmity.TopTarget(), tickResult.clientSends, 0U);
        }
        else if (inCombat(previousAIState) && !inCombat(state.currentAIState))
        {
            state.unreachableMillis = 0U;
            AppendMobCombatExit(tickResult.clientSends, mobActorId);
        }
    }

    const bool recoverySuppressed = !state.isAttackable ||
                                    (!state.IsKO() && state.Hp() > 0U &&
                                     ControlPreventsCommand(state.statusEffects, BattleCommandType::AutoAttack, nowMillis));
    if (phase != MobTickPhase::Combat && !recoverySuppressed &&
        ambientDefinition != nullptr && !inCombat(state.currentAIState))
    {
        if (!state.lastRecoveryMillis.has_value() ||
            nowMillis < *state.lastRecoveryMillis)
        {
            state.lastRecoveryMillis = nowMillis;
        }
        else if (nowMillis - *state.lastRecoveryMillis >= kMobRecoveryIntervalMs)
        {
            const std::uint32_t hpStep     = std::max(1U, state.hpMax / kMobRecoveryDivisor);
            const std::uint32_t mpStep     = std::max(1U, state.mpMax / kMobRecoveryDivisor);
            const std::uint32_t previousHp = state.hp;
            const std::uint32_t previousMp = state.mp;
            state.hp                       = std::min(state.hpMax, state.hp + hpStep);
            state.mp                       = std::min(state.mpMax, state.mp + mpStep);
            state.lastRecoveryMillis       = nowMillis;
            if (state.hp != previousHp || state.mp != previousMp)
            {
                static_cast<void>(AppendActorStateAtQuicklyForAll(
                    tickResult.clientSends, mobActorId));
            }
        }
    }

    if (phase == MobTickPhase::Maintenance)
    {
        return tickResult;
    }

    if (!state.IsKO() && ControlPreventsCommand(state.statusEffects, BattleCommandType::AutoAttack, nowMillis))
    {
        clearWeaponSkill();
        state.activeBattleCommand.Cancel(nowMillis);
        AbandonCasterCast(state, tickResult.clientSends);
        return tickResult;
    }

    // A content area's id may be 0, so a leve enemy is matched by its area, not the id.
    if ((ambientDefinition != nullptr || state.owningContentAreaId != 0U || IsGuildleveEnemy(state)) &&
        state.currentAIState == MobAIState::Returning)
    {
        clearWeaponSkill();
        AbandonCasterCast(state, tickResult.clientSends);
        const double                homeDistance = distanceFromHome();
        const NpcMovementStepResult movement     = AppendNpcMovementStep(
            *this,
            tickResult.clientSends,
            state,
            state.homePosition,
            homeDistance,
            0.0,
            previousTickMillis,
            nowMillis);
        if (movement == NpcMovementStepResult::Arrived)
        {
            if (state.hp != state.hpMax)
            {
                state.hp = state.hpMax;
                static_cast<void>(AppendActorStateAtQuicklyForAll(
                    tickResult.clientSends, mobActorId));
            }
            state.currentAIState    = MobAIState::Idle;
            state.roamSelectionStep = MobRoamStepIndex(nowMillis);
            state.nextRoamMillis    = nowMillis + MobRoamWaitMs(state.actorId, nowMillis);
        }
        else if (movement == NpcMovementStepResult::NoPath && ambientDefinition == nullptr)
        {
            state.currentAIState = MobAIState::Idle;
        }
        else if (movement == NpcMovementStepResult::NoPath)
        {
            const std::uint64_t registrationGeneration = state.registrationGeneration;
            if (DespawnAmbientMobDefinition(*ambientDefinition, true, true))
            {
                tickResult.clientSends.clear();
                ScheduleAmbientMobRespawn(
                    *ambientDefinition,
                    nowMillis,
                    registrationGeneration);
            }
        }
        return tickResult;
    }

    if (state.currentAIState == MobAIState::Roam)
    {
        clearWeaponSkill();
        AbandonCasterCast(state, tickResult.clientSends);
        if (!state.roamDestination.has_value())
        {
            return tickResult;
        }

        const CharacterPosition destination = *state.roamDestination;
        const double            deltaX      = destination.x - state.position.x;
        const double            deltaZ      = destination.z - state.position.z;
        const double            distanceToDestination =
            std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
        // Retail mobs walk when they roam; they run to chase or go home.
        const NpcMovementStepResult movement = AppendNpcMovementStep(
            *this,
            tickResult.clientSends,
            state,
            destination,
            distanceToDestination,
            0.0,
            selectedRoamTrip ? nowMillis : previousTickMillis,
            nowMillis,
            NpcInRingFacing::None,
            true);
        if (movement == NpcMovementStepResult::Arrived ||
            movement == NpcMovementStepResult::NoPath)
        {
            state.roamDestination.reset();
            state.roamSelectionStep = MobRoamStepIndex(nowMillis);
            state.nextRoamMillis    = nowMillis + MobRoamWaitMs(state.actorId, nowMillis);
            state.currentAIState    = MobAIState::Idle;
        }
        return tickResult;
    }

    // A content script's ground skill resolves whether or not the mob is fighting.
    const bool scriptedGroundSkill = state.activeSkillRequest.has_value() &&
                                     !state.activeSkillRequest->validCasterHandle &&
                                     state.activeSkillRequest->hasAoeOrigin;
    if (state.currentAIState != MobAIState::Engaged && !scriptedGroundSkill)
    {
        clearWeaponSkill();
        AbandonCasterCast(state, tickResult.clientSends);
        return tickResult;
    }

    if (state.activeSkillRequest.has_value())
    {
        if (ControlPreventsCommand(state.statusEffects, state.activeSkillRequest->commandType, nowMillis))
        {
            clearWeaponSkill();
            return tickResult;
        }
        if (nowMillis < state.skillResolveMillis)
        {
            return tickResult;
        }

        const BattleCommandRequest      request         = *state.activeSkillRequest;
        const MobBehaviorCatalog&       behaviors       = MobBehaviors();
        const MobBehaviorCommand* const behaviorCommand = behaviors.AdmittedCommand(state, request.commandId);
        const bool                      queuedBehavior  = behaviorCommand != nullptr && behaviorCommand->queuedOrigin;
        // A queued-origin command is refused outside its cohort before any draw;
        // every other behavior command is refused only after the paralysis draw.
        const MobBehavior* const        owner        = behaviors.OwnerOf(request.commandId);
        const MobBehaviorCommand* const ownerCommand = owner != nullptr ? owner->FindCommand(request.commandId) : nullptr;
        if ((ownerCommand != nullptr && ownerCommand->queuedOrigin && behaviors.CohortRefuses(state, request.commandId)) ||
            ControlPreventsCommand(state.statusEffects, request.commandType, nowMillis) ||
            (ParalysisInterruptionChance(state.statusEffects) > 0.0 &&
             DolRandom01() < ParalysisInterruptionChance(state.statusEffects)))
        {
            clearWeaponSkill();
            return tickResult;
        }
        if (behaviors.CohortRefuses(state, request.commandId) ||
            behaviors.ControlPrevents(state, request.commandId, request.commandType, nowMillis))
        {
            clearWeaponSkill();
            return tickResult;
        }
        if (!IsMobBattleAction(request.commandId, IsMobEnemyToPlayer(state)))
        {
            clearWeaponSkill();
            return tickResult;
        }
        // Retail clears the readies chant just before the skill's result.
        const bool chantCleared = state.readyingSkill;
        if (state.readyingSkill)
        {
            AppendNpcChantClear(tickResult.clientSends, mobActorId, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
            state.readyingSkill = false;
        }
        // For the exits below that publish no result.
        const auto commitChantClear = [&]
        {
            if (chantCleared)
            {
                AppendQueuedStateCommit(tickResult.clientSends, mobActorId);
            }
        };
        const std::optional<BattleCommandSpec> spec =
            battleCommandRegistry_.Lookup(request.commandId);
        const MapSession* primarySession =
            sessions_.FindSessionByCharacterId(
                request.targetActorId == mobActorId ? state.enmity.TopTarget().value_or(0U) : request.targetActorId);
        const std::uint32_t observerSessionId =
            primarySession != nullptr
                ? primarySession->sessionId
                : FindContentAreaOwnerSessionId(mobActorId);

        TargetFind         find(sessions_, mobs_, mobActorId, nowMillis);
        const bool         selfTarget   = spec.has_value() && TargetsCaster(*spec, request.commandId);
        const bool         selfBehavior = behaviorCommand != nullptr && behaviorCommand->target == MobBehaviorTarget::Self;
        const TargetFilter skillTarget{ selfTarget || selfBehavior ? TargetRelation::Self : TargetRelation::Hostile, TargetLife::Alive };
        // Hostile for every skill but the ones that hit all combatants in their circle.
        const TargetFilter resolveFilter{
            spec.has_value() && spec->aoeRelation == AoeRelation::AllCombatants
                ? TargetRelation::AnyOther
                : skillTarget.relation,
            TargetLife::Alive
        };
        // A content script queues its ground blast without normal admission. It lands where
        // it was aimed, whether or not its target stayed.
        // Its shape is the catalog's: a circle round the point, a cone from it along the
        // aimed facing, or a line of aoe_range ahead of it, range_width wide.
        const bool groundBlast         = !queuedBehavior && !request.validCasterHandle && request.hasAoeOrigin &&
                                         spec.has_value() && spec->commandType == BattleCommandType::WeaponSkill &&
                                         spec->aoeType >= 1U && spec->aoeType <= 3U && spec->aoeRange > 0.0;
        bool       primaryOutsideBlast = false;
        const auto targetPosition      = [&]() -> std::optional<CharacterPosition>
        {
            if (const auto* target = mobs_.Get(request.targetActorId))
            {
                return target->position;
            }
            if (const auto* target = sessions_.FindSessionByCharacterId(request.targetActorId);
                target != nullptr && target->character)
            {
                return target->character->position;
            }
            return std::nullopt;
        }();
        if (!groundBlast &&
            (!spec || (spec->commandType != BattleCommandType::WeaponSkill && spec->commandType != BattleCommandType::Ability) ||
             request.commandType != spec->commandType ||
             (queuedBehavior && !request.hasAoeOrigin) ||
             (FindAbility(request.commandId) != nullptr
                  ? spec->commandType != BattleCommandType::Ability
                  : spec->commandType != BattleCommandType::WeaponSkill) ||
             ((FindAbility(request.commandId) || FindWeaponSkill(request.commandId)) &&
              !behaviors.InBehavior(state)) ||
             !request.validCasterHandle || !request.validTargetHandle ||
             !find.IsValidTarget(*request.validCasterHandle, { TargetRelation::Self, TargetLife::Alive }) ||
             !find.IsValidTarget(*request.validTargetHandle, skillTarget) ||
             state.poolId != request.validMobPoolId || state.battleNpcId != request.validMobBattleNpcId ||
             state.classId != request.validMobClassId ||
             state.currentJob != request.validJob || state.level != request.validLevel ||
             request.nominalTpQuote != spec->tpCost || request.effectiveMpQuote != spec->mpCost ||
             state.tp < spec->tpCost || state.mp < spec->mpCost || !targetPosition ||
             (spec->range != 0U &&
              ((spec->minRange > 0U &&
                BattleCommandRangeGap(state.actorId, state.position, request.targetActorId, *targetPosition) <
                    spec->minRange) ||
               BattleCommandRangeGap(state.actorId, state.position, request.targetActorId, *targetPosition) >
                   spec->range ||
               std::abs(state.position.y - targetPosition->y) > static_cast<double>(spec->rangeHeight) / 2.0))))
        {
            commitChantClear();
            clearWeaponSkill();
            return tickResult;
        }
        // Native WeaponSkillState faces the live target before its current-pose cone.
        if (!groundBlast && behaviorCommand != nullptr && behaviorCommand->faceTarget && !selfTarget && !selfBehavior)
        {
            state.position.rotation = LookAtRotation(
                state.position.x, state.position.z, targetPosition->x, targetPosition->z);
            AppendMobFacing(tickResult.clientSends, state);
        }
        const MobBehaviorAreaShape behaviorShape = behaviorCommand != nullptr ? behaviorCommand->area.shape : MobBehaviorAreaShape::None;
        // A cone reaches only what its sector covers, the selected target included.
        const bool               coneArea = behaviorShape == MobBehaviorAreaShape::RadialCone ||
                                            (behaviorShape != MobBehaviorAreaShape::TargetCircle && spec.has_value() && spec->aoeType == 2U);
        std::vector<ActorHandle> affected;
        if (groundBlast)
        {
            const CharacterPosition point{
                request.aoeOriginX, request.aoeOriginY, request.aoeOriginZ, request.aoeOriginFacing
            };
            const double height = battle::HeightBand(spec->rangeHeight);
            if (spec->aoeType == 2U)
            {
                affected = find.FindWithinConeAtPosition(
                    point, request.aoeOriginFacing, TargetContext::Zone, CatalogConeArea(*spec), height, resolveFilter);
            }
            else
            {
                affected = find.FindWithinAreaAtPosition(point, TargetContext::Zone, spec->aoeRange, resolveFilter, height);
            }
            if (spec->aoeType == 3U)
            {
                const double facingX   = std::sin(request.aoeOriginFacing);
                const double facingZ   = std::cos(request.aoeOriginFacing);
                const double halfWidth = static_cast<double>(spec->rangeWidth) / 2.0;
                std::erase_if(affected, [&](const ActorHandle& handle)
                              {
                                  const auto* player   = sessions_.FindSessionByCharacterId(handle.actorId);
                                  const auto* mob      = mobs_.Get(handle.actorId);
                                  const auto* position = mob ? &mob->position : player && player->character ? &player->character->position
                                                                                                            : nullptr;
                                  if (position == nullptr)
                                  {
                                      return true;
                                  }
                                  const double dx      = position->x - point.x;
                                  const double dz      = position->z - point.z;
                                  const double forward = dx * facingX + dz * facingZ;
                                  const double side    = dx * facingZ - dz * facingX;
                                  return forward < 0.0 || forward > static_cast<double>(spec->aoeRange) ||
                                         std::abs(side) > halfWidth;
                              });
            }
            primaryOutsideBlast =
                find.FindSingleTarget(request.targetActorId, { TargetRelation::Hostile, TargetLife::Alive }).has_value() &&
                std::none_of(
                    affected.begin(),
                    affected.end(),
                    [&request](const ActorHandle& handle)
                    {
                        return handle.actorId == request.targetActorId;
                    });
        }
        else if (spec.has_value() && (spec->commandType == BattleCommandType::WeaponSkill || spec->commandType == BattleCommandType::Ability))
        {
            TargetFind affectedTargetFind(sessions_, mobs_, mobActorId, nowMillis);
            const auto primary = affectedTargetFind.FindSingleTarget(request.targetActorId, skillTarget);
            if (primary)
            {
                if (behaviorShape == MobBehaviorAreaShape::RadialCone)
                {
                    const double            radius = behaviorCommand->area.radius;
                    const CharacterPosition origin = state.position;
                    affected                       = affectedTargetFind.FindWithinAreaAtPosition(origin, TargetContext::Zone, radius, skillTarget);
                    std::erase_if(affected, [&](const ActorHandle& target)
                                  {
                                      const auto* player   = sessions_.FindSessionByCharacterId(target.actorId);
                                      const auto* mob      = mobs_.Get(target.actorId);
                                      const auto* position = mob ? &mob->position : player && player->character ? &player->character->position
                                                                                                                : nullptr;
                                      return !position || !InRadialCone(origin, *position, radius, spec->rangeHeight / 2.0);
                                  });
                }
                else if (behaviorShape == MobBehaviorAreaShape::TargetCircle)
                {
                    affected = affectedTargetFind.FindWithinArea(request.targetActorId, TargetContext::Zone, TargetOrigin::Target, behaviorCommand->area.radius, skillTarget, battle::HeightBand(spec->rangeHeight));
                }
                else if (spec->aoeType == 2U && spec->aoeRange > 0.0)
                {
                    if (!selfTarget && !selfBehavior)
                    {
                        state.position.rotation = LookAtRotation(
                            state.position.x, state.position.z, targetPosition->x, targetPosition->z);
                        AppendMobFacing(tickResult.clientSends, state);
                    }
                    affected = affectedTargetFind.FindWithinConeAtPosition(
                        state.position, state.position.rotation, TargetContext::Zone, CatalogConeArea(*spec), battle::HeightBand(spec->rangeHeight), resolveFilter);
                }
                else if (spec->aoeType == 1U && spec->aoeRange > 0.0)
                {
                    affected = affectedTargetFind.FindWithinArea(request.targetActorId, TargetContext::Zone, spec->aoeTarget == 1U ? TargetOrigin::Caster : TargetOrigin::Target, spec->aoeRange, resolveFilter, battle::HeightBand(spec->rangeHeight));
                }
                else if (spec->aoeType == 3U && spec->aoeRange > 0.0)
                {
                    CharacterPosition center = spec->aoeTarget == 1U ? state.position : *targetPosition;
                    center.rotation += spec->aoeRotateAngle * kPi;
                    affected = affectedTargetFind.FindWithinBoxAtPosition(center, TargetContext::Zone, spec->aoeMinRange, spec->aoeRange, spec->rangeWidth, spec->rangeHeight, resolveFilter);
                }
                else
                {
                    affected.push_back(*primary);
                }
            }
        }

        if (groundBlast || (spec.has_value() && spec->aoeType != 0U))
        {
            const CharacterPosition center  = groundBlast
                                                  ? CharacterPosition{ request.aoeOriginX, request.aoeOriginY, request.aoeOriginZ, request.aoeOriginFacing }
                                              : spec->aoeTarget == 1U ? state.position
                                                                      : *targetPosition;
            const auto              primary = find.FindSingleTarget(request.targetActorId, skillTarget);
            if (!groundBlast && !coneArea && primary &&
                std::find(affected.begin(), affected.end(), *primary) == affected.end())
            {
                affected.push_back(*primary);
            }
            find.LimitAreaTargets(affected, center, request.targetActorId);
        }

        // Covered members' non-ranged physical hits land on their Cover user,
        // after the cap, once per action even when the Cover user is also hit.
        {
            std::vector<ActorHandle> redirected;
            redirected.reserve(affected.size());
            for (const ActorHandle& handle : affected)
            {
                const std::optional<ActorHandle> cover = ResolveCoveredVictim(
                    sessions_, mobs_, state, handle.actorId, request.commandType, spec.has_value() ? &*spec : nullptr, nowMillis);
                const ActorHandle& landed = cover.has_value() ? *cover : handle;
                if (std::find(redirected.begin(), redirected.end(), landed) == redirected.end())
                {
                    redirected.push_back(landed);
                }
            }
            affected = std::move(redirected);
        }

        const auto startSkillRecast = [&]
        {
            if (behaviors.InBehavior(state))
            {
                auto recast = static_cast<std::uint64_t>(spec->recastSeconds) * 1000U;
                if (behaviorCommand != nullptr && behaviorCommand->recastReduction.has_value())
                {
                    const auto traits = commandAcquisition_.traitLevelIndex.CommandsUnlockedThrough(
                        ClassIdFromValue(static_cast<std::uint8_t>(state.currentJob)), state.level);
                    if (std::find(traits.begin(), traits.end(), static_cast<std::int32_t>(behaviorCommand->recastReduction->traitId)) != traits.end())
                    {
                        // The trait's own onAbilityStart reduction.
                        recast -= std::min<std::uint64_t>(recast, behaviorCommand->recastReduction->millis);
                    }
                }
                state.skillReadyAt[request.commandId] = nowMillis + recast;
            }
            else
            {
                state.nextSkillMillis = nowMillis +
                                        static_cast<std::uint64_t>(spec.has_value() ? spec->recastSeconds : 0U) *
                                            1000U;
            }
        };

        // A ground skill that finds nobody still plays where it was aimed: one row on
        // the caster, no text, effect 1 (ifrit_fight.xiv, Eruption with nobody inside).
        if (groundBlast && affected.empty() && !primaryOutsideBlast && observerSessionId != 0U)
        {
            protocol::map::CommandResult row;
            row.targetId                    = mobActorId;
            row.effectId                    = 1U;
            row.hitNum                      = 1U;
            EventRuntimeResult battleResult = SendBattleActionResult(
                observerSessionId,
                mobActorId,
                static_cast<std::uint16_t>(request.commandId),
                spec->animationId,
                std::span<const protocol::map::CommandResult>{ &row, 1U });
            if (battleResult.Succeeded())
            {
                for (protocol::SubPacket& packet : battleResult.clientSends)
                {
                    tickResult.clientSends.push_back(std::move(packet));
                }
            }
            clearWeaponSkill();
            return tickResult;
        }
        if (luaRuntime_ == nullptr || (affected.empty() && !primaryOutsideBlast))
        {
            // Without its recast a cone that covers nobody is readied again on the next tick.
            if (coneArea && affected.empty() && !groundBlast)
            {
                startSkillRecast();
            }
            commitChantClear();
            clearWeaponSkill();
            return tickResult;
        }

        // Every callback is validated before the debit or any effect, so a late
        // failure cancels the whole skill instead of leaving part of it applied.
        struct StagedSkillCallback
        {
            ActorHandle         target;
            DecoyHold           decoy;
            DefensiveHold       defenses;
            MapLuaRuntimeStatus status;
        };

        std::vector<StagedSkillCallback> stagedCallbacks;
        stagedCallbacks.reserve(affected.size());
        const MobBehavior* const activeBehavior  = behaviors.BehaviorFor(state);
        const bool               behaviorReports = behaviorCommand != nullptr && behaviorCommand->reportsOutcome;
        for (const ActorHandle target : affected)
        {
            if (!TargetFind(sessions_, mobs_, mobActorId, nowMillis).IsValidTarget(target, resolveFilter))
            {
                continue;
            }

            BattleCommandRequest targetRequest = request;
            targetRequest.targetActorId        = target.actorId;
            if (luaRuntime_ != nullptr)
            {
                BattleCommandDispatchStats dispatchStats;
                dispatchStats.sourceAccuracy           = state.accuracy;
                dispatchStats.sourceMagicAccuracy      = state.magicAccuracy;
                dispatchStats.sourceAttackMagicPotency = state.attackMagicPotency;
                dispatchStats.sourceIsNotorious        = state.isNotorious;
                dispatchStats.sourceWeaponDelayMs      = static_cast<std::uint32_t>(
                    std::min<std::uint64_t>(state.combatDelayMs, UINT32_MAX));
                dispatchStats.sourceCombatDamageMultiplier =
                    state.combatDamageMultiplier * MobAttackScale(state.statusEffects, nowMillis);
                const std::uint16_t mobSourceLevel =
                    std::max<std::uint16_t>(state.level, 1U);
                if (spec.has_value())
                {
                    FillSkillDispatchStats(dispatchStats, *spec);
                }
                if (const MapSession* targetSession =
                        sessions_.FindSessionByCharacterId(target.actorId);
                    targetSession != nullptr)
                {
                    dispatchStats.targetEvasion  = targetSession->evasion;
                    dispatchStats.targetDefense  = targetSession->defense;
                    dispatchStats.targetVitality = targetSession->vitality;
                    if (targetSession->character.has_value())
                    {
                        dispatchStats.targetMp    = targetSession->character->parameters.mp;
                        dispatchStats.targetMpMax = targetSession->character->parameters.mpMax;
                        dispatchStats.targetTp    = targetSession->character->parameters.tp;
                        dispatchStats.targetHp    = targetSession->character->parameters.hp;
                        dispatchStats.targetHpMax = targetSession->character->parameters.hpMax;
                    }
                    const std::uint16_t mobTargetLevel =
                        targetSession->character.has_value()
                            ? std::max<std::uint16_t>(
                                  targetSession->character->parameters.mainSkillLevel, 1U)
                            : 1U;
                    FillCritDispatchStats(
                        dispatchStats, state, *targetSession, mobSourceLevel, mobTargetLevel);
                    FillMagicDispatchStats(dispatchStats, state, *targetSession);
                }
                else if (const MobState* targetMob = mobs_.Get(target.actorId);
                         targetMob != nullptr)
                {
                    dispatchStats.targetEvasion  = targetMob->evasion;
                    dispatchStats.targetDefense  = targetMob->defense;
                    dispatchStats.targetVitality = targetMob->vitality;
                    dispatchStats.targetMp       = targetMob->mp;
                    dispatchStats.targetMpMax    = targetMob->mpMax;
                    dispatchStats.targetTp       = targetMob->tp;
                    dispatchStats.targetHp       = targetMob->hp;
                    dispatchStats.targetHpMax    = targetMob->hpMax;
                    FillCritDispatchStats(
                        dispatchStats,
                        state,
                        *targetMob,
                        mobSourceLevel,
                        std::max<std::uint16_t>(targetMob->level, 1U));
                    FillMagicDispatchStats(dispatchStats, state, *targetMob);
                }
                dispatchStats.gigantoadBehavior      = behaviorCommand != nullptr && behaviorCommand->leafFlag == MobBehaviorLeafFlag::GigantoadBehavior;
                dispatchStats.gladiatorStatus        = behaviorCommand != nullptr && behaviorCommand->leafFlag == MobBehaviorLeafFlag::GladiatorStatus;
                const auto* gazePlayer               = sessions_.FindSessionByCharacterId(target.actorId);
                const auto* gazeMob                  = mobs_.Get(target.actorId);
                const auto* gazePosition             = gazeMob ? &gazeMob->position : gazePlayer && gazePlayer->character ? &gazePlayer->character->position
                                                                                                                          : nullptr;
                dispatchStats.targetFacingGazeSource = gazePosition && FacesSource(*gazePosition, state.position);
                ApplyCombatStatModifiers(
                    dispatchStats, sessions_, mobs_, mobActorId, target.actorId, targetRequest.commandType);
                if (state.currentJob != 0U && state.currentJob <= 255U && state.level != 0U)
                {
                    const auto traits = commandAcquisition_.traitLevelIndex.CommandsUnlockedThrough(
                        ClassIdFromValue(static_cast<std::uint8_t>(state.currentJob)), state.level);
                    dispatchStats.sourceTraitIds.assign(traits.begin(), traits.end());
                }
                if (behaviorCommand != nullptr && activeBehavior->hitDirection)
                {
                    const CharacterPosition* hitTargetPosition = nullptr;
                    if (const auto* mob = mobs_.Get(target.actorId))
                    {
                        hitTargetPosition = &mob->position;
                    }
                    else if (const auto* player = sessions_.FindSessionByCharacterId(target.actorId);
                             player != nullptr && player->character)
                    {
                        hitTargetPosition = &player->character->position;
                    }
                    if (hitTargetPosition != nullptr)
                    {
                        dispatchStats.hitDirection = ComputeHitDirection(state.position, *hitTargetPosition);
                    }
                    dispatchStats.isCombo = false; // Native player combo ownership is not an NPC requirement.
                    for (const MobBehaviorStatusResistance& rule : activeBehavior->statusResistances)
                    {
                        if (spec->statusId != rule.statusId)
                        {
                            continue;
                        }
                        const auto resistance                   = GetCombatModifier(sessions_, mobs_, target.actorId, rule.resistanceModifierId);
                        const auto infliction                   = rule.inflictionModifierId != 0U
                                                                      ? GetCombatModifier(sessions_, mobs_, mobActorId, rule.inflictionModifierId)
                                                                      : 0;
                        dispatchStats.skillStatusChanceModifier = (infliction - resistance) * 0.01;
                        dispatchStats.skillStatusImmune         = resistance >= 100;
                    }
                }
                const DecoyHold decoy = DecoyMissStatusId(
                    sessions_, state, target.actorId, targetRequest.commandType, spec.has_value() ? &*spec : nullptr, nowMillis);
                dispatchStats.targetForcedMiss = decoy.statusId != 0U;
                auto                defenses   = spec && spec->actionType == 1U && decoy.statusId == 0U
                                                     ? captureDefensiveEffects(dispatchStats, state, sessions_.FindSessionByCharacterId(target.actorId), luaRuntime_, nowMillis)
                                                     : DefensiveHold{};
                MapLuaRuntimeStatus luaStatus  = luaRuntime_->FireMobBattleCommand(
                    state, state.zoneId, {}, targetRequest, dispatchStats);
                if (RejectIncompleteMobCallback(*luaRuntime_, luaStatus))
                {
                    commitChantClear();
                    clearWeaponSkill();
                    return tickResult;
                }
                stagedCallbacks.push_back({ target, decoy, std::move(defenses), std::move(luaStatus) });
            }
        }

        // One catalog debit for the execution, never one debit per target. A scripted
        // ground blast was never quoted, so it debits nothing.
        if (!groundBlast)
        {
            state.tp = static_cast<std::uint16_t>(state.tp - spec->tpCost);
            state.mp -= spec->mpCost;
        }
        if (!groundBlast && (spec->tpCost != 0U || spec->mpCost != 0U))
        {
            static_cast<void>(AppendActorStateAtQuicklyForAll(tickResult.clientSends, mobActorId));
        }
        bool                          resultPublished = false;
        std::vector<ActionResult>     rows;
        std::vector<DecoyConsumption> spentDecoys;
        std::vector<DefensiveHold>    defenseHolds;
        rows.reserve(affected.size());
        for (StagedSkillCallback& staged : stagedCallbacks)
        {
            const ActorHandle          target    = staged.target;
            const MapLuaRuntimeStatus& luaStatus = staged.status;
            if (!luaStatus.Succeeded() || !luaStatus.executed)
            {
                continue;
            }
            if (staged.decoy.statusId != 0U)
            {
                spentDecoys.push_back({ target.actorId, staged.decoy });
            }
            std::vector<ActionResult> commandRows;
            bool                      forcedMoveQueued = false;
            for (const MapLuaRuntimeAction& action : luaStatus.runtimeActions)
            {
                if (action.kind != MapLuaRuntimeActionKind::PushActionResult || action.targetActorId != target.actorId)
                {
                    continue;
                }
                ActionResult row;
                row.targetActorId = action.targetActorId;
                row.amount        = action.actionAmount;
                row.resolution    = action.actionWasCrit ? ActionResolution::Critical : ActionResolution::Hit;
                readDefenseResult(row, action);
                row.hitNum   = behaviorCommand != nullptr && behaviorCommand->actionHitNumber ? action.actionHitNum : 1U;
                row.noDamage = behaviorReports && action.actionNoDamage;
                row.landed   = behaviorReports && action.actionLanded;
                if (request.commandType != BattleCommandType::Magic)
                {
                    row.hitDirection = kHitDirectionFront;
                    if (const auto* rowMob = mobs_.Get(row.targetActorId))
                    {
                        row.hitDirection = ComputeHitDirection(state.position, rowMob->position);
                    }
                    else if (const auto* rowPlayer = sessions_.FindSessionByCharacterId(row.targetActorId);
                             rowPlayer != nullptr && rowPlayer->character)
                    {
                        row.hitDirection = ComputeHitDirection(state.position, rowPlayer->character->position);
                    }
                }
                PopulateHitFields(row, ResolveDefenderMaxHp(mobs_, sessions_, row.targetActorId));
                // A self buff's row is the status it landed, with or without a behavior.
                // A script's failed row (no damage, not landed) always keeps its own text.
                const bool failedRow = action.actionNoDamage && !action.actionLanded;
                if ((behaviorReports || failedRow || (selfTarget && FindAbility(request.commandId) == nullptr)) &&
                    action.actionHasResultFields)
                {
                    row.hasResultFields   = true;
                    row.worldMasterTextId = action.actionTextId;
                    row.effectId          = action.actionEffectId ? action.actionEffectId : row.effectId;
                    row.param             = action.actionParam;
                    if (behaviorCommand != nullptr && behaviorCommand->drawIn && activeBehavior->drawInImmunityModifier.has_value() && row.landed && row.hitNum == 1U &&
                        !forcedMoveQueued &&
                        GetCombatModifier(sessions_, mobs_, target.actorId, *activeBehavior->drawInImmunityModifier) <= 0)
                    {
                        if (request.validCasterHandle &&
                            TargetFind(sessions_, mobs_, mobActorId, nowMillis).IsValidTarget(*request.validCasterHandle, { TargetRelation::Self, TargetLife::Alive }) &&
                            TargetFind(sessions_, mobs_, mobActorId, nowMillis).IsValidTarget(target, skillTarget))
                        {
                            row.forcedMove   = BattleForcedMove{ *request.validCasterHandle, target };
                            row.effectId     = (row.effectId & ~0x3E00U) | 0x2800U;
                            forcedMoveQueued = true;
                        }
                    }
                }
                const MobKnockback knockback = MobKnockbackFor(request.commandId);
                if (knockback.moveBits != 0U && row.amount > 0U &&
                    (row.resolution == ActionResolution::Hit || row.resolution == ActionResolution::Critical) &&
                    GetCombatModifier(sessions_, mobs_, target.actorId, kKnockbackImmuneModifierId) <= 0)
                {
                    row.moveBits    = knockback.moveBits;
                    const auto self = TargetFind(sessions_, mobs_, mobActorId, nowMillis).FindSingleTarget(mobActorId, { TargetRelation::Self, TargetLife::Alive });
                    if (!forcedMoveQueued && self)
                    {
                        row.forcedMove   = BattleForcedMove{ *self, target, knockback.units };
                        forcedMoveQueued = true;
                    }
                }
                commandRows.push_back(std::move(row));
            }
            MapLuaRuntimeStatus effectStatus = luaStatus;
            std::erase_if(
                effectStatus.runtimeActions,
                [](const MapLuaRuntimeAction& action)
                {
                    return action.kind == MapLuaRuntimeActionKind::PushActionResult;
                });
            MapRuntimeResult actionResult;
            const bool       effectsApplied =
                ApplyLuaRuntimeActions(actionResult, effectStatus);
            tickResult.clientSends.insert(
                tickResult.clientSends.end(),
                std::make_move_iterator(actionResult.clientSends.begin()),
                std::make_move_iterator(actionResult.clientSends.end()));
            if (!effectsApplied)
            {
                // Effects and the debit already landed; the skill ends without rows or recast.
                commitChantClear();
                clearWeaponSkill();
                return tickResult;
            }
            if (!TargetFind(sessions_, mobs_, mobActorId, nowMillis).IsValidTarget(target, resolveFilter))
            {
                continue;
            }
            if (staged.defenses.actorId != 0U)
            {
                defenseHolds.push_back(std::move(staged.defenses));
            }
            rows.insert(rows.end(), std::make_move_iterator(commandRows.begin()), std::make_move_iterator(commandRows.end()));
        }

        // The dodged target still reads the shot as a miss ("Magitek Cannon misses you").
        if (primaryOutsideBlast)
        {
            ActionResult row;
            row.targetActorId = request.targetActorId;
            row.amount        = 0U;
            row.hitNum        = 1U;
            if (request.commandType != BattleCommandType::Magic)
            {
                row.hitDirection = kHitDirectionFront;
                if (const auto* rowMob = mobs_.Get(row.targetActorId))
                {
                    row.hitDirection = ComputeHitDirection(state.position, rowMob->position);
                }
                else if (const auto* rowPlayer = sessions_.FindSessionByCharacterId(row.targetActorId);
                         rowPlayer != nullptr && rowPlayer->character)
                {
                    row.hitDirection = ComputeHitDirection(state.position, rowPlayer->character->position);
                }
            }
            rows.push_back(row);
        }

        const bool isRangedAction =
            request.commandType == BattleCommandType::Range ||
            (spec.has_value() && spec->isRanged);
        constexpr std::uint8_t kMagicActionType = 2U;
        // A row's recovery follows that row's damage, so earlier hits cannot be offset by a later block.
        const auto settleDefense = [&](const ActionResult& row, const std::uint32_t hitAmount, std::vector<protocol::SubPacket>& sends)
        {
            const auto hold = std::find_if(defenseHolds.begin(), defenseHolds.end(), [&row](const DefensiveHold& held)
                                           {
                                               return held.actorId == row.targetActorId;
                                           });
            if (hold != defenseHolds.end())
            {
                applyDefensiveEffect(*this, sessions_, *hold, row, nowMillis, sends);
            }
            applyOutmaneuverBlock(*this, sessions_, row, hitAmount, nowMillis, sends);
        };
        // Player damage and its row's recovery resolve in row order before the
        // wire, so each row shows the damage taken after Stoneskin and a later
        // hit cannot KO a player ahead of an earlier block. Packets stay
        // buffered until publication.
        std::vector<std::optional<MapPlayerDamageResult>> playerDamages(rows.size());
        std::vector<std::vector<protocol::SubPacket>>     defenseSends(rows.size());
        for (std::size_t index = 0U; index < rows.size(); ++index)
        {
            ActionResult&       row       = rows[index];
            const std::uint32_t hitAmount = static_cast<std::uint32_t>(row.amount) + row.amountMitigated;
            const auto          settle    = [&]
            {
                settleDefense(row, hitAmount, defenseSends[index]);
            };
            // Aegis Boon absorbs a landed block entirely; the hit still counts for Rampage.
            const bool absorbedBlock = row.resolution == ActionResolution::Block && row.amount == 0U && row.amountMitigated > 0U;
            if ((!absorbedBlock && (row.noDamage || row.amount == 0U)) || (selfTarget && row.targetActorId == mobActorId))
            {
                settle();
                continue;
            }
            const MapSession* targetSession = sessions_.FindSessionByCharacterId(row.targetActorId);
            if (targetSession == nullptr ||
                !TargetFind(sessions_, mobs_, mobActorId, nowMillis).FindSingleTarget(row.targetActorId, resolveFilter))
            {
                settle();
                continue;
            }
            playerDamages[index] = DamagePlayer(
                targetSession->sessionId,
                mobActorId,
                row.amount,
                nowMillis,
                request.commandType == BattleCommandType::Magic ? DamageActionType::Spell
                                                                : DamageActionType::Skill,
                isRangedAction,
                MobHitDirectionOnPlayer(state, targetSession),
                false,
                true,
                false,
                false,
                false,
                !(spec.has_value() && spec->actionType == kMagicActionType), // A magical skill adds no Rampage stack.
                absorbedBlock);
            row.amount = static_cast<std::uint16_t>(
                std::min<std::uint32_t>(playerDamages[index]->postReactionDamage, UINT16_MAX));
            settle();
        }

        if (observerSessionId != 0U && spec.has_value() && (!affected.empty() || !rows.empty()))
        {
            std::vector<protocol::map::CommandResult> wireRows =
                BuildHitFieldWireRows(rows, mobs_, sessions_);
            for (std::size_t index = 0U; index < rows.size(); ++index)
            {
                if (playerDamages[index].has_value() && playerDamages[index]->knockedOut)
                {
                    wireRows.push_back(KnockoutRow(rows[index].targetActorId));
                }
            }
            EventRuntimeResult battleResult = SendBattleActionResult(
                observerSessionId,
                mobActorId,
                static_cast<std::uint16_t>(request.commandId),
                spec->animationId,
                std::span<const protocol::map::CommandResult>{ wireRows });
            if (battleResult.Succeeded())
            {
                resultPublished = true;
                for (protocol::SubPacket& packet : battleResult.clientSends)
                {
                    tickResult.clientSends.push_back(std::move(packet));
                }
            }
        }

        ConsumeDecoys(*this, sessions_, spentDecoys, tickResult.clientSends);

        const auto publishDefense = [&](const std::size_t index)
        {
            for (protocol::SubPacket& packet : defenseSends[index])
            {
                tickResult.clientSends.push_back(std::move(packet));
            }
        };
        for (std::size_t index = 0U; index < rows.size(); ++index)
        {
            const ActionResult& row = rows[index];
            if (!playerDamages[index].has_value() &&
                (row.noDamage || row.amount == 0U ||
                 !TargetFind(sessions_, mobs_, mobActorId, nowMillis).FindSingleTarget(row.targetActorId, resolveFilter)))
            {
                publishDefense(index);
                continue;
            }
            if (playerDamages[index].has_value())
            {
                for (protocol::SubPacket& packet : playerDamages[index]->clientSends)
                {
                    tickResult.clientSends.push_back(std::move(packet));
                }
            }
            else if (selfTarget && row.targetActorId == mobActorId)
            {
                const MapSettings& settings = ActiveMapSettings();
                double             healMult = state.isNotorious ? settings.nmHealingMult : settings.mobHealingMult;
                if (!(healMult >= 0.0))
                {
                    healMult = 1.0;
                }
                const auto          amount = static_cast<std::uint32_t>(std::min<double>(row.amount * healMult, static_cast<double>(kMaxBattleAmount)));
                const std::uint64_t healed = static_cast<std::uint64_t>(state.hp) + amount;
                state.SetHp(static_cast<std::uint32_t>(std::min<std::uint64_t>(state.hpMax, healed)));
            }
            else if (mobs_.Get(row.targetActorId) != nullptr)
            {
                MapMobDamageResult damageResult = DamageMob(
                    row.targetActorId, mobActorId, row.amount, request.commandType == BattleCommandType::Magic ? DamageActionType::Spell : DamageActionType::Skill, isRangedAction);
                for (protocol::SubPacket& packet : damageResult.clientSends)
                {
                    tickResult.clientSends.push_back(std::move(packet));
                }
            }
            static_cast<void>(AppendActorStateAtQuicklyForAll(
                tickResult.clientSends,
                row.targetActorId));
            publishDefense(index);
        }

        if (!resultPublished)
        {
            commitChantClear();
        }
        else
        {
            for (ActionResult& row : rows)
            {
                static_cast<void>(ApplyQueuedBattleForcedMove(row.forcedMove, tickResult.clientSends));
            }
        }

        startSkillRecast();
        clearWeaponSkill();
        return tickResult;
    }

    // A content mob hated by one player in its instance hates every live player there,
    // so it turns on the next one when its target falls.
    if (state.owningContentAreaId != 0U && state.enmity.Size() > 0U)
    {
        const std::uint32_t        ownerId = FindContentAreaOwnerSessionId(mobActorId);
        const MapSession*          owner   = ownerId == 0U ? nullptr : sessions_.GetSession(ownerId);
        const MapContentAreaState* area    = owner == nullptr ? nullptr : FindContentArea(*owner, state.owningContentAreaId);
        if (area != nullptr && IsMobEnemyToPlayer(state))
        {
            const std::uint64_t instanceId = ContentInstanceIdOf(*area);
            for (const std::uint32_t sessionId : sessions_.SessionIds())
            {
                const MapSession* player = sessions_.GetSession(sessionId);
                if (player != nullptr && player->character.has_value() &&
                    player->character->currentContentInstanceId == instanceId &&
                    player->playerState == PlayerLifeState::Normal && player->Hp() > 0U &&
                    !state.enmity.EnmityForEntity(player->character->id).has_value())
                {
                    state.enmity.AddEnmity(player->character->id, kPassiveMobAggroEnmity);
                }
            }
        }
    }

    const std::optional<std::uint32_t> targetActorId = state.enmity.TopTarget();
    if (!targetActorId.has_value())
    {
        AbandonCasterCast(state, tickResult.clientSends);
        return tickResult;
    }

    const auto removeDepartedTarget = [&](const std::uint32_t departedActorId)
    {
        const MobAIState stateBeforeRemoval = state.currentAIState;
        state.enmity.RemoveEntity(departedActorId);
        if (!state.enmity.TopTarget().has_value())
        {
            static_cast<void>(mobStateMachine_.Update(state, nowMillis));
            if ((ambientDefinition != nullptr || state.owningContentAreaId != 0U || IsGuildleveEnemy(state)) &&
                state.currentAIState == MobAIState::Idle &&
                distanceFromHome() > kStopRingEpsilon)
            {
                state.currentAIState     = MobAIState::Returning;
                state.lastRecoveryMillis = nowMillis;
            }
        }
        if (inCombat(stateBeforeRemoval) && !inCombat(state.currentAIState))
        {
            AppendMobCombatExit(tickResult.clientSends, mobActorId);
        }
        AbandonCasterCast(state, tickResult.clientSends);
    };

    const MapSession* targetSession = sessions_.FindSessionByCharacterId(*targetActorId);
    if (targetSession != nullptr && !targetSession->character.has_value())
    {
        targetSession = nullptr;
    }
    const MobState* targetMob = nullptr;
    if (targetSession == nullptr)
    {
        targetMob = mobs_.Get(*targetActorId);
        if (targetMob == nullptr)
        {
            AbandonCasterCast(state, tickResult.clientSends);
            return tickResult;
        }
        if (targetMob->currentAIState == MobAIState::Dead || !targetMob->isAttackable)
        {
            removeDepartedTarget(*targetActorId);
            return tickResult;
        }
    }
    const std::uint32_t targetZoneId = targetSession != nullptr
                                           ? ActiveCharacterZoneId(*targetSession)
                                           : targetMob->zoneId;
    if (targetZoneId != state.zoneId)
    {
        removeDepartedTarget(*targetActorId);
        return tickResult;
    }
    // Retail mobs stop attacking a KO'd player at once and fall back to the
    // next hated target, or go passive.
    if (targetSession != nullptr &&
        (targetSession->playerState != PlayerLifeState::Normal || targetSession->Hp() == 0U))
    {
        removeDepartedTarget(*targetActorId);
        return tickResult;
    }
    if (ControlPrevents(targetSession != nullptr ? targetSession->statusEffects : targetMob->statusEffects,
                        ControlPrevent::Target,
                        nowMillis))
    {
        AbandonCasterCast(state, tickResult.clientSends);
        return tickResult;
    }
    const std::uint32_t targetSessionId =
        targetSession != nullptr ? targetSession->sessionId : 0U;
    const CharacterPosition& targetPosition =
        targetSession != nullptr ? targetSession->character->position
                                 : targetMob->position;

    const double deltaX           = targetPosition.x - state.position.x;
    const double deltaZ           = targetPosition.z - state.position.z;
    const double distanceToTarget = std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
    const double verticalDistance = std::abs(targetPosition.y - state.position.y);
    const double selfRadius       = battle::BodyRadius(state);
    const double targetRadius     = targetSession != nullptr ? battle::BodyRadius(*targetSession)
                                                             : battle::BodyRadius(*targetMob);
    const double rangeGap         = distanceToTarget - selfRadius - targetRadius;

    const std::uint32_t casterObserverSessionId =
        targetSession != nullptr ? targetSessionId
                                 : FindContentAreaOwnerSessionId(mobActorId);

    // A content script's own swing shows its command and scales the normal swing by its potency.
    std::optional<std::uint16_t> swingCommandId;
    double                       swingPotencyScale = 1.0;
    const auto                   emitMobBattleCommand =
        [&](const BattleCommandRequest& plannedRequest, const std::uint32_t animationId)
    {
        // A Covered victim's swing lands on the Cover user; enmity stays on the planned target.
        BattleCommandRequest             swingRequest = plannedRequest;
        const std::optional<ActorHandle> coverUser    = ResolveCoveredVictim(
            sessions_, mobs_, state, *targetActorId, plannedRequest.commandType, nullptr, nowMillis);
        const std::uint32_t hitActorId         = coverUser.has_value() ? coverUser->actorId : *targetActorId;
        swingRequest.targetActorId             = hitActorId;
        const MapSession*         hitSession   = coverUser.has_value() ? sessions_.FindSessionByCharacterId(hitActorId) : targetSession;
        const std::uint32_t       hitSessionId = hitSession != nullptr ? hitSession->sessionId : 0U;
        std::vector<ActionResult> rows;
        DecoyHold                 decoy;
        DefensiveHold             defenses;
        if (luaRuntime_ != nullptr)
        {
            BattleCommandDispatchStats dispatchStats;
            dispatchStats.sourceAccuracy      = state.accuracy;
            dispatchStats.sourceIsNotorious   = state.isNotorious;
            dispatchStats.sourceWeaponDelayMs = static_cast<std::uint32_t>(
                std::min<std::uint64_t>(state.combatDelayMs, UINT32_MAX));
            dispatchStats.sourceCombatDamageMultiplier =
                state.combatDamageMultiplier * swingPotencyScale * MobAttackScale(state.statusEffects, nowMillis);
            const std::uint16_t commandSourceLevel =
                std::max<std::uint16_t>(state.level, 1U);
            if (hitSession != nullptr)
            {
                dispatchStats.targetEvasion  = hitSession->evasion;
                dispatchStats.targetDefense  = hitSession->defense;
                dispatchStats.targetVitality = hitSession->vitality;
                const std::uint16_t commandTargetLevel =
                    hitSession->character.has_value()
                        ? std::max<std::uint16_t>(
                              hitSession->character->parameters.mainSkillLevel, 1U)
                        : 1U;
                FillCritDispatchStats(
                    dispatchStats, state, *hitSession, commandSourceLevel, commandTargetLevel);
                defenses = captureDefensiveEffects(dispatchStats, state, hitSession, luaRuntime_, nowMillis);
            }
            else
            {
                dispatchStats.targetEvasion  = targetMob->evasion;
                dispatchStats.targetDefense  = targetMob->defense;
                dispatchStats.targetVitality = targetMob->vitality;
                FillCritDispatchStats(
                    dispatchStats,
                    state,
                    *targetMob,
                    commandSourceLevel,
                    std::max<std::uint16_t>(targetMob->level, 1U));
            }
            ApplyCombatStatModifiers(
                dispatchStats, sessions_, mobs_, mobActorId, hitActorId, swingRequest.commandType);
            decoy = DecoyMissStatusId(
                sessions_, state, hitActorId, swingRequest.commandType, nullptr, nowMillis);
            dispatchStats.targetForcedMiss = decoy.statusId != 0U;
            const std::uint32_t zoneId     = 0;
            std::string_view    zoneName;
            if (state.currentJob != 0U && state.currentJob <= 255U && state.level != 0U)
            {
                const auto traits = commandAcquisition_.traitLevelIndex.CommandsUnlockedThrough(
                    ClassIdFromValue(static_cast<std::uint8_t>(state.currentJob)), state.level);
                dispatchStats.sourceTraitIds.assign(traits.begin(), traits.end());
            }
            MapLuaRuntimeStatus luaStatus = luaRuntime_->FireMobBattleCommand(
                state, zoneId, zoneName, swingRequest, dispatchStats);
            if (RejectIncompleteMobCallback(*luaRuntime_, luaStatus))
            {
                // The caller keeps its swing cadence; the attempt yields no rows, damage or result.
                return;
            }
            if (luaStatus.Succeeded() && luaStatus.executed)
            {
                for (const MapLuaRuntimeAction& runtimeAction : luaStatus.runtimeActions)
                {
                    if (runtimeAction.kind == MapLuaRuntimeActionKind::PushActionResult)
                    {
                        ActionResult row;
                        row.targetActorId = runtimeAction.targetActorId;
                        row.amount        = runtimeAction.actionAmount;
                        row.hitNum        = 1U;
                        if (runtimeAction.actionDefense == 2U)
                        {
                            row.resolution = ActionResolution::Block;
                        }
                        else if (runtimeAction.actionDefense == 3U)
                        {
                            row.resolution = ActionResolution::Parry;
                        }
                        else if (runtimeAction.actionWasCrit && runtimeAction.actionAmount > 0U)
                        {
                            row.resolution = ActionResolution::Critical;
                        }
                        readDefenseResult(row, runtimeAction);
                        row.hitDirection = MobHitDirectionOnPlayer(state, hitSession);
                        rows.push_back(row);
                    }
                }
            }
            if (!(luaStatus.Succeeded() && luaStatus.executed))
            {
                decoy = {};
            }
        }

        // A block, parry or evade opens the defender's timing command window.
        if (MapSession* defender = hitSession != nullptr ? sessions_.GetSession(hitSessionId) : nullptr;
            defender != nullptr)
        {
            const bool physical = swingRequest.commandType == BattleCommandType::AutoAttack ||
                                  swingRequest.commandType == BattleCommandType::WeaponSkill;
            for (const ActionResult& row : rows)
            {
                if (row.targetActorId != hitActorId)
                {
                    continue;
                }
                if (row.resolution == ActionResolution::Block)
                {
                    SetTimingCommandFlag(*defender, TimingCommandFlag::Block, nowMillis);
                }
                else if (row.resolution == ActionResolution::Parry)
                {
                    SetTimingCommandFlag(*defender, TimingCommandFlag::Parry, nowMillis);
                }
                else if (physical && row.amount == 0U && decoy.statusId == 0U)
                {
                    SetTimingCommandFlag(*defender, TimingCommandFlag::Evade, nowMillis);
                }
            }
        }

        std::uint32_t damageSum     = 0U;
        std::size_t   targetRows    = 0U;
        bool          targetCritHit = false;
        for (const ActionResult& row : rows)
        {
            if (row.targetActorId == hitActorId)
            {
                damageSum += row.amount;
                ++targetRows;
                targetCritHit = targetCritHit || row.resolution == ActionResolution::Critical;
            }
        }

        // Each block's hit amount before Stoneskin, kept for Outmaneuver.
        std::vector<std::uint32_t> hitAmounts;
        bool                       absorbedBlock = false;
        for (const ActionResult& row : rows)
        {
            hitAmounts.push_back(static_cast<std::uint32_t>(row.amount) + row.amountMitigated);
            absorbedBlock = absorbedBlock || (row.targetActorId == hitActorId && row.resolution == ActionResolution::Block && row.amount == 0U && row.amountMitigated > 0U);
        }

        // Player reactions resolve before the wire so a Vengeance counter
        // joins this result as its own row.
        std::optional<MapPlayerDamageResult> playerDamage;
        if ((damageSum > 0U || absorbedBlock) && hitSession != nullptr)
        {
            playerDamage = DamagePlayer(
                hitSessionId, mobActorId, damageSum, nowMillis, DamageActionType::AutoAttack, false, MobHitDirectionOnPlayer(state, hitSession), targetCritHit, true, true, false, false, true, absorbedBlock);
            // The hit number is the damage taken after Stoneskin and Vengeance.
            if (targetRows == 1U)
            {
                for (ActionResult& row : rows)
                {
                    if (row.targetActorId == hitActorId)
                    {
                        row.amount = static_cast<std::uint16_t>(
                            std::min<std::uint32_t>(playerDamage->postReactionDamage, UINT16_MAX));
                    }
                }
            }
            if (playerDamage->vengeanceCounter > 0U)
            {
                // Retail ships the counter as text 30379 with
                // effect 0x48000200, targeting the Vengeance holder.
                ActionResult counter;
                counter.targetActorId = hitActorId;
                counter.amount        = static_cast<std::uint16_t>(
                    std::min<std::uint32_t>(playerDamage->vengeanceCounter, kRetaliationDamageCap));
                counter.worldMasterTextId = kVengeanceCounterTextId;
                counter.effectId          = kVengeanceCounterEffectId;
                counter.hitNum            = 1U;
                counter.param             = 1U;
                counter.hasResultFields   = true;
                rows.push_back(counter);
            }
        }

        std::vector<protocol::map::CommandResult> wireRows =
            BuildHitFieldWireRows(rows, mobs_, sessions_);
        if (playerDamage.has_value() && playerDamage->knockedOut)
        {
            wireRows.push_back(KnockoutRow(hitActorId));
        }
        EventRuntimeResult battleResult = SendBattleActionResult(
            casterObserverSessionId,
            mobActorId,
            swingCommandId.value_or(static_cast<std::uint16_t>(swingRequest.commandId)),
            animationId,
            std::span<const protocol::map::CommandResult>{ wireRows });

        if (battleResult.Succeeded())
        {
            for (protocol::SubPacket& packet : battleResult.clientSends)
            {
                tickResult.clientSends.push_back(std::move(packet));
            }
        }

        if (damageSum > 0U && hitSession == nullptr)
        {
            MapMobDamageResult damageResult =
                DamageMob(hitActorId, mobActorId, damageSum);
            for (protocol::SubPacket& packet : damageResult.clientSends)
            {
                tickResult.clientSends.push_back(std::move(packet));
            }
            static_cast<void>(AppendActorStateAtQuicklyForAll(
                tickResult.clientSends, hitActorId));
        }
        else if (playerDamage.has_value())
        {
            for (protocol::SubPacket& packet : playerDamage->clientSends)
            {
                tickResult.clientSends.push_back(std::move(packet));
            }
            static_cast<void>(AppendActorStateAtQuicklyForAll(
                tickResult.clientSends, hitActorId));

            // Damage helpers own retaliation and recursion prevention.
        }

        // The batch's damage is already applied, so a recovery cannot offset a hit that killed the holder.
        if (decoy.statusId == 0U)
        {
            applyDefensiveEffects(*this, sessions_, defenses, rows, nowMillis, tickResult.clientSends);
            for (std::size_t index = 0U; index < hitAmounts.size(); ++index)
            {
                applyOutmaneuverBlock(*this, sessions_, rows[index], hitAmounts[index], nowMillis, tickResult.clientSends);
            }
        }

        if (decoy.statusId != 0U)
        {
            ConsumeDecoys(*this, sessions_, { { hitActorId, decoy } }, tickResult.clientSends);
        }

        if (swingRequest.commandType == BattleCommandType::AutoAttack && damageSum > 0U && !state.assistsPlayers)
        {
            // A landed mob swing adds a flat amount, scaled by the TP multiplier.
            const std::uint64_t tpGain = ScaleTpGain(
                kMobLandedSwingTp,
                state.isNotorious ? ActiveMapSettings().nmTpGainMult
                                  : ActiveMapSettings().mobTpGainMult);
            state.tp = static_cast<std::uint16_t>(std::min<std::uint64_t>(
                kTpCap,
                static_cast<std::uint64_t>(state.tp) + tpGain));
            static_cast<void>(AppendActorStateAtQuicklyForAll(
                tickResult.clientSends, mobActorId));
        }
    };

    // The selected controller and an enemy list caster try a ready spell before
    // normal abilities. A mob mid-cast neither moves nor swings.
    const MobBehaviorCatalog& behaviors          = MobBehaviors();
    const MobBehavior* const  casterBehavior     = behaviors.CasterBehaviorFor(state);
    const bool                castsBetweenSwings = CastsBetweenSwings(state, casterBehavior);
    const bool                castWasInFlight    = state.casting;
    if ((casterBehavior != nullptr || castsBetweenSwings) &&
        TickCasterCast(state, casterObserverSessionId, targetSessionId, *targetActorId, rangeGap, nowMillis, tickResult.clientSends))
    {
        return tickResult;
    }
    // A spell that just resolved may have felled or removed the target. The
    // next tick drops it instead of chasing or swinging at it now.
    if (castsBetweenSwings && castWasInFlight)
    {
        const MapSession* const after    = sessions_.FindSessionByCharacterId(*targetActorId);
        const MobState* const   afterMob = mobs_.Get(*targetActorId);
        const bool              gone     = after != nullptr && after->character.has_value()
                                               ? after->playerState != PlayerLifeState::Normal || after->Hp() == 0U
                                               : afterMob == nullptr || afterMob->currentAIState == MobAIState::Dead;
        if (gone)
        {
            return tickResult;
        }
    }

    const std::vector<std::uint32_t>* skillList =
        mobSkillLists_.Find(state.skillListId);
    const MobBehavior* const ownBehavior      = behaviors.BehaviorFor(state);
    const bool               normalContext    = ownBehavior != nullptr;
    bool                     skillCheckPassed = !normalContext;
    // A caster with nothing to cast uses its skill list and fights in melee.
    const bool casterWithoutSpells = CasterHasNothingToCast(state, casterBehavior);
    const bool usesSkillList       = !state.isCaster || casterBehavior != nullptr || casterWithoutSpells || castsBetweenSwings;
    if (normalContext && usesSkillList &&
        !state.casting && !state.activeBattleCommand.IsExecuting() &&
        nowMillis >= state.postSpellAbilityReadyAt &&
        skillList != nullptr && !skillList->empty() && nowMillis >= state.nextSkillMillis)
    {
        state.nextSkillMillis = nowMillis + ownBehavior->selection.checkMs;
        skillCheckPassed      = state.tp >= ownBehavior->selection.minTp &&
                                MobDecisionDraw(state) < ownBehavior->selection.chance;
    }
    if (usesSkillList && !state.casting && nowMillis >= state.postSpellAbilityReadyAt &&
        skillList != nullptr && !skillList->empty() &&
        skillCheckPassed && (normalContext || nowMillis >= state.nextSkillMillis))
    {
        TargetFind                        find(sessions_, mobs_, mobActorId, nowMillis);
        const bool                        uniformReady = normalContext;
        std::vector<BattleCommandRequest> readyRequests;
        const std::size_t                 listSize = skillList->size();
        for (std::size_t attempt = 0; attempt < listSize; ++attempt)
        {
            const std::size_t   index     = (state.skillSelectionIndex + attempt) % listSize;
            const std::uint32_t commandId = (*skillList)[index];
            if (behaviors.CohortRefuses(state, commandId) ||
                behaviors.ControlPrevents(state, commandId, std::nullopt, nowMillis) ||
                (uniformReady && state.skillReadyAt.contains(commandId) && nowMillis < state.skillReadyAt.at(commandId)))
            {
                continue;
            }
            if (!IsMobBattleAction(commandId, IsMobEnemyToPlayer(state)))
            {
                continue;
            }
            // An incapacitated part blocks the moves that need it; only this random pick is filtered.
            if (const MobSkill* partSkill = FindMobSkill(commandId);
                partSkill != nullptr && SkillBlockedByParts(NeededPartsForSkill(partSkill->id), IncapacitatedMask(state.statusEffects)))
            {
                continue;
            }
            const std::optional<BattleCommandSpec> spec =
                battleCommandRegistry_.Lookup(commandId);
            const bool                      selfTarget      = spec.has_value() && TargetsCaster(*spec, commandId);
            const MobBehaviorCommand* const behaviorCommand = behaviors.AdmittedCommand(state, commandId);
            const bool                      selfBehavior    = behaviorCommand != nullptr && behaviorCommand->target == MobBehaviorTarget::Self;
            const TargetFilter              skillTarget{ selfTarget || selfBehavior ? TargetRelation::Self : TargetRelation::Hostile, TargetLife::Alive };
            const std::uint32_t             selectedTarget = selfTarget || selfBehavior ? mobActorId : *targetActorId;
            if (!spec.has_value() ||
                (spec->commandType != BattleCommandType::WeaponSkill && spec->commandType != BattleCommandType::Ability) ||
                state.tp < spec->tpCost || state.mp < spec->mpCost ||
                behaviors.TypePrevented(state, spec->commandType, nowMillis) ||
                ControlPreventsCommand(state.statusEffects, spec->commandType, nowMillis) ||
                !find.FindSingleTarget(selectedTarget, skillTarget).has_value() ||
                (FindAbility(commandId) != nullptr
                     ? spec->commandType != BattleCommandType::Ability
                     : spec->commandType != BattleCommandType::WeaponSkill) ||
                ((FindAbility(commandId) || FindWeaponSkill(commandId)) &&
                 !normalContext))
            {
                continue;
            }
            if (!selfTarget && !selfBehavior && spec->range != 0U &&
                ((spec->minRange > 0U && rangeGap < static_cast<double>(spec->minRange)) ||
                 rangeGap > static_cast<double>(spec->range) ||
                 verticalDistance > static_cast<double>(spec->rangeHeight) / 2.0))
            {
                continue;
            }

            BattleCommandRequest request;
            request.sourceActorId       = mobActorId;
            request.targetActorId       = selectedTarget;
            request.commandType         = spec->commandType;
            request.validCasterHandle   = find.FindSingleTarget(mobActorId, { TargetRelation::Self, TargetLife::Alive });
            request.validTargetHandle   = find.FindSingleTarget(selectedTarget, skillTarget);
            request.validMobPoolId      = state.poolId;
            request.validMobBattleNpcId = state.battleNpcId;
            request.validMobClassId     = state.classId;
            request.validJob            = state.currentJob;
            request.validLevel          = state.level;
            request.nominalTpQuote      = spec->tpCost;
            request.effectiveMpQuote    = spec->mpCost;
            request.commandId           = commandId;
            request.scriptName          = behaviorCommand != nullptr && !behaviorCommand->script.empty() ? behaviorCommand->script : spec->scriptName;
            request.validTargetFilter   = skillTarget;
            if (behaviorCommand != nullptr && behaviorCommand->queuedOrigin)
            {
                request.hasAoeOrigin    = true;
                request.aoeOriginX      = state.position.x;
                request.aoeOriginY      = state.position.y;
                request.aoeOriginZ      = state.position.z;
                request.aoeOriginFacing = state.position.rotation;
            }
            request.queuedAt = nowMillis;
            if (uniformReady)
            {
                readyRequests.push_back(std::move(request));
                continue;
            }
            state.activeSkillRequest  = request;
            state.skillResolveMillis  = nowMillis + spec->castTimeMs;
            state.skillSelectionIndex = (index + 1U) % listSize;
            state.readyingSkill       = spec->castTimeMs > 0U &&
                                        AppendMobSkillReadies(tickResult.clientSends, mobActorId, static_cast<std::uint16_t>(commandId), spec->castType, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
            return tickResult;
        }
        if (!readyRequests.empty())
        {
            // Selected normal behaviors choose uniformly from the ready entries.
            auto       request       = std::move(readyRequests[std::min(readyRequests.size() - 1U, static_cast<std::size_t>(MobDecisionDraw(state) * readyRequests.size()))]);
            const auto spec          = battleCommandRegistry_.Lookup(request.commandId);
            const auto commandId     = static_cast<std::uint16_t>(request.commandId);
            state.activeSkillRequest = std::move(request);
            state.skillResolveMillis = nowMillis + spec->castTimeMs;
            state.readyingSkill      = spec->castTimeMs > 0U &&
                                       AppendMobSkillReadies(tickResult.clientSends, mobActorId, commandId, spec->castType, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
            return tickResult;
        }
    }

    // An enemy list caster ticked its spell above; a second tick could start
    // another spell right after one resolved and swing during it.
    const bool castInFlight =
        !castsBetweenSwings &&
        TickCasterCast(state, casterObserverSessionId, targetSessionId, *targetActorId, rangeGap, nowMillis, tickResult.clientSends);

    // Content areas never regenerate a mob's MP, so an allied list caster that
    // can no longer afford a spell fights on in melee instead of standing idle.
    const bool allyMeleeFallback = state.isCaster && !castInFlight && !state.casting &&
                                   state.spellListId != 0U && !IsMobEnemyToPlayer(state) &&
                                   !HasAffordableListSpell(state);
    const bool holdsCasterRing   = state.isCaster && !allyMeleeFallback && !casterWithoutSpells && !castsBetweenSwings;
    // A content script's hold (NO_MOVE) keeps the mob where it stands.
    bool chaseBlocked = false;
    if (!castInFlight && !state.noMove)
    {
        double       stopRing  = holdsCasterRing
                                     ? state.standbackRange
                                     : battle::MeleeStopDistance(selfRadius, targetRadius, state.attackRange);
        const double chaseRing = stopRing;
        // A mob that has arrived stays put while the target drifts less than the
        // slack. A chase in progress still closes to the ring.
        if (!holdsCasterRing && state.movementStepCount == 0U && stopRing > 0.0 &&
            distanceToTarget > stopRing && distanceToTarget <= stopRing + kMeleeSpreadHoldSlackYalms)
        {
            stopRing = distanceToTarget;
        }
        CharacterPosition stepTarget   = targetPosition;
        double            stepDistance = distanceToTarget;
        NpcInRingFacing   facing       = NpcInRingFacing::Send;
        // Several mobs on one standing player: each goes to its own stop around
        // it instead of stacking on the approach line [RCAP].
        std::optional<CharacterPosition> spreadStop;
        if (!holdsCasterRing && targetSession != nullptr && targetSession->moveState == 0U)
        {
            spreadStop = MeleeSpreadStop(state, *targetActorId, targetPosition, targetRadius, nowMillis);
        }
        if (spreadStop.has_value())
        {
            const double toStop  = std::hypot(spreadStop->x - state.position.x, spreadStop->z - state.position.z);
            const bool   inRange = distanceToTarget <= stopRing + kMeleeSpreadHoldSlackYalms;
            bool         hold    = toStop <= kMeleeSpreadArriveYalms ||
                                   (inRange && !state.spreadStepping && toStop <= kMeleeSpreadKeepYalms);
            // Stepping aside for a mob that arrived next to it: one step at a time.
            if (!hold && inRange && !state.spreadStepping)
            {
                if (nowMillis - state.lastSpreadStepMillis < kMeleeSpreadStepMs)
                {
                    hold = true;
                }
                else
                {
                    state.lastSpreadStepMillis = nowMillis;
                }
            }
            state.spreadStepping = !hold;
            if (hold)
            {
                // Inside its own ring: stand and face the target.
                stopRing = distanceToTarget;
            }
            else
            {
                stepTarget   = *spreadStop;
                stepDistance = toStop;
                stopRing     = 0.0;
                facing       = NpcInRingFacing::None;
            }
        }
        else
        {
            state.spreadStepping = false;
        }
        const CharacterPosition     stepFrom = state.position;
        const NpcMovementStepResult step     = AppendNpcMovementStep(
            *this,
            tickResult.clientSends,
            state,
            stepTarget,
            stepDistance,
            stopRing,
            previousTickMillis,
            nowMillis,
            facing);
        // Continuing counts only as a deferred retry that left the mob in place. Arrived
        // counts only for a target above attack height with no mesh route to it. A failed
        // route to a melee-spread stop says nothing about the target.
        const bool stationary                 = state.position.x == stepFrom.x && state.position.y == stepFrom.y &&
                                                state.position.z == stepFrom.z;
        const bool mayGiveUp                  = !state.spreadStepping && !holdsCasterRing && ambientDefinition != nullptr &&
                                                !ControlPrevents(state.statusEffects, ControlPrevent::Movement, nowMillis) &&
                                                !ControlPrevents(state.statusEffects, ControlPrevent::Turn, nowMillis) &&
                                                Movement().Navmeshes().ProviderForZone(state.zoneId).HasNavmesh();
        const auto arrivedTooHighWithoutRoute = [&]()
        {
            return std::abs(targetPosition.y - state.position.y) > battle::kAutoAttackHeightLimit &&
                   Movement()
                       .Navmeshes()
                       .ProviderForZone(state.zoneId)
                       .GetPathInRange(
                           state.position,
                           targetPosition,
                           0.0,
                           std::numeric_limits<std::size_t>::max(),
                           chaseRing)
                       .empty();
        };
        chaseBlocked = mayGiveUp &&
                       (step == NpcMovementStepResult::NoPath ||
                        (step == NpcMovementStepResult::Arrived && arrivedTooHighWithoutRoute()) ||
                        (step == NpcMovementStepResult::Continuing && stationary &&
                         state.movementRetryGoal.has_value()));
    }
    const bool outOfReach =
        battle::SurfaceGap(state.position, selfRadius, targetPosition, targetRadius) > state.attackRange ||
        std::abs(targetPosition.y - state.position.y) > battle::kAutoAttackHeightLimit;
    if (!(chaseBlocked && outOfReach))
    {
        state.unreachableMillis = 0U;
    }
    else
    {
        // Only chase ticks add time, one tick at a time, so a stun that returns above
        // or a gap between ticks does not count as blocked time.
        if (previousTickMillis != 0U && nowMillis > previousTickMillis)
        {
            state.unreachableMillis += std::min(nowMillis - previousTickMillis, runtime_detail::kMobPathRetryMillis);
        }
        if (state.unreachableMillis >= runtime_detail::kMobUnreachableGiveUpMillis)
        {
            abandonFightForHome();
            AppendMobCombatExit(tickResult.clientSends, mobActorId);
            return tickResult;
        }
    }

    const std::uint64_t lastAttackAt  = state.activeBattleCommand.LastAttackAt();
    const std::uint64_t attackDelayMs = StatusAdjustedAttackDelay(
        state.combatDelayMs, state.statusEffects, GetMobModifier(state, 59U));
    if (nowMillis < lastAttackAt || nowMillis - lastAttackAt < attackDelayMs)
    {
        return tickResult;
    }
    // Measured from where the step above left the mob. Out of reach the swing
    // stays ready, so it lands as soon as the mob closes.
    if (holdsCasterRing || state.noAutoAttack || outOfReach)
    {
        return tickResult;
    }
    state.activeBattleCommand.MarkAutoAttacked(nowMillis, attackDelayMs);
    if ((ParalysisInterruptionChance(state.statusEffects) > 0.0 &&
         DolRandom01() < ParalysisInterruptionChance(state.statusEffects)))
    {
        return tickResult;
    }

    BattleCommandRequest autoAttackRequest;
    autoAttackRequest.sourceActorId     = mobActorId;
    autoAttackRequest.targetActorId     = *targetActorId;
    autoAttackRequest.commandType       = BattleCommandType::AutoAttack;
    autoAttackRequest.commandId         = static_cast<std::uint32_t>(bahamut::Command::AutoAttack);
    autoAttackRequest.queuedAt          = nowMillis;
    std::uint32_t autoAttackAnimationId = state.mobRaceId == kHumanoidMobRaceId
                                              ? kPlayerAutoAttackAnimationId
                                              : kMobAutoAttackAnimationId;
    if (!state.autoAttacks.empty())
    {
        std::uint64_t totalWeight = 0U;
        for (const MobAutoAttack& swing : state.autoAttacks)
        {
            totalWeight += swing.weight;
        }
        auto pick = static_cast<std::uint64_t>(DolRandom01() * static_cast<double>(totalWeight));
        for (const MobAutoAttack& swing : state.autoAttacks)
        {
            if (pick < swing.weight)
            {
                swingCommandId        = swing.commandId;
                swingPotencyScale     = static_cast<double>(swing.potency) / 100.0;
                autoAttackAnimationId = swing.animationId;
                break;
            }
            pick -= swing.weight;
        }
    }
    emitMobBattleCommand(autoAttackRequest, autoAttackAnimationId);

    return tickResult;
}

void MapRuntime::CallMobForHelp(
    MobState&                         state,
    const std::uint32_t               targetActorId,
    std::vector<protocol::SubPacket>& clientSends,
    const std::uint32_t               inlineSessionId)
{
    // Level-1 field mobs never link: there is no retail evidence that they do,
    // and a pack of them overwhelms a new player [DESIGN].
    const auto levelOneField = [this](const MobState& mob)
    {
        if (mob.level > 1U)
        {
            return false;
        }
        const ZoneDefinition* zone = zoneRegistry_.GetZone(mob.zoneId);
        return zone == nullptr || zone->zoneName.find("Town") == std::string::npos;
    };
    const auto canLink = [&levelOneField](const MobState& mob)
    {
        return IsMobEnemyToPlayer(mob) && !mob.isNotorious && !mob.noLink &&
               mob.isAttackable && mob.hp > 0U && !mob.IsKO() && !levelOneField(mob);
    };
    if (state.hasCalledForHelp || state.linked || !canLink(state) ||
        !TargetFind(sessions_, mobs_, state.actorId)
             .FindSingleTarget(targetActorId, { TargetRelation::Hostile, TargetLife::Alive }))
    {
        return;
    }
    state.hasCalledForHelp = true;

    const CharacterPosition* targetPosition = nullptr;
    std::uint16_t            targetLevel    = 0U;
    if (const MapSession* player = sessions_.FindSessionByCharacterId(targetActorId);
        player != nullptr && player->character.has_value())
    {
        targetPosition = &player->character->position;
        targetLevel    = player->character->parameters.mainSkillLevel;
    }
    else if (const MobState* target = mobs_.Get(targetActorId); target != nullptr)
    {
        targetPosition = &target->position;
        targetLevel    = target->level;
    }
    const int     gap         = static_cast<int>(targetLevel) - static_cast<int>(state.level);
    constexpr int kLinkMinGap = 3;
    constexpr int kLinkMaxGap = 10;
    if (targetPosition == nullptr || gap < kLinkMinGap || gap > kLinkMaxGap)
    {
        return;
    }
    const auto                                    wanted = static_cast<std::size_t>(std::min(3, gap / kLinkMinGap));
    const double                                  radius = state.linkRadiusYalms > 0.0
                                                               ? state.linkRadiusYalms
                                                               : kDefaultMobLinkRadiusYalms;
    std::vector<std::pair<double, std::uint32_t>> candidates;
    const TargetFind                              peers(sessions_, mobs_, state.actorId);
    for (const std::uint32_t actorId : mobs_.MobIds())
    {
        const MobState* helper = mobs_.Get(actorId);
        if (actorId == state.actorId || helper == nullptr || !canLink(*helper) ||
            (helper->currentAIState != MobAIState::Idle &&
             helper->currentAIState != MobAIState::Roam) ||
            helper->enmity.Size() != 0U ||
            !peers.FindSingleTarget(actorId, { TargetRelation::Friendly, TargetLife::Alive }) ||
            !TargetFind(sessions_, mobs_, actorId)
                 .FindSingleTarget(targetActorId, { TargetRelation::Hostile, TargetLife::Alive }))
        {
            continue;
        }
        const double dx              = helper->position.x - state.position.x;
        const double dy              = helper->position.y - state.position.y;
        const double dz              = helper->position.z - state.position.z;
        const double distanceSquared = dx * dx + dy * dy + dz * dz;
        if (distanceSquared <= radius * radius)
        {
            candidates.emplace_back(distanceSquared, actorId);
        }
    }
    std::sort(candidates.begin(), candidates.end());
    for (const auto& [distanceSquared, actorId] : candidates)
    {
        static_cast<void>(distanceSquared);
        MobState&  helper   = mobs_.GetOrCreate(actorId);
        const bool atTarget = helper.position.x == targetPosition->x &&
                              helper.position.y == targetPosition->y &&
                              helper.position.z == targetPosition->z;
        // Near partial routes also admit helpers; a zero-length route needs no points.
        if (!atTarget && Movement().Navmeshes().ProviderForZone(state.zoneId).GetPath(helper.position, *targetPosition, 1.0, 64U).empty())
        {
            continue;
        }
        helper.ResetLinkState();
        helper.linked           = true;
        helper.hasCalledForHelp = true;
        helper.enmity.AddEnmity(targetActorId, kPassiveMobAggroEnmity);
        RemoveAggroStatuses(helper, targetActorId);
        helper.roamDestination.reset();
        helper.currentAIState    = MobAIState::Aggro;
        helper.unreachableMillis = 0U;
        // Retail claims a pack with one occupancy on the group its members share.
        if (state.claim.has_value())
        {
            JoinMonsterGroup(helper, state);
        }
        AppendMobCombatEntry(helper, targetActorId, clientSends, inlineSessionId);
        ++state.linkCount;
        if (static_cast<std::size_t>(state.linkCount) >= wanted)
        {
            break;
        }
    }
}

void MapRuntime::AppendMobCombatEntry(
    MobState&                          state,
    const std::optional<std::uint32_t> targetActorId,
    std::vector<protocol::SubPacket>&  clientSends,
    const std::uint32_t                inlineSessionId)
{
    // The first player to engage claims the mob for their party. Each viewer
    // learns the claim before the nameplate turns claimed (retail order).
    std::vector<std::uint32_t> claimViewers;
    if (targetActorId.has_value() && TryEstablishMobClaim(state, *targetActorId))
    {
        const std::vector<std::uint32_t> recipients =
            inlineSessionId != 0U ? std::vector<std::uint32_t>{ inlineSessionId }
                                  : MobClaimAudience(state);
        claimViewers = AppendMobClaimOccupancy(state, recipients, clientSends);
        AppendBattleMusicStart(state, *targetActorId, clientSends);
    }
    state.enmityIndicators.clear();
    state.lastEnmityIndicatorTarget.reset();
    state.lastEnmityIndicatorMillis.reset();
    AppendMobEnmityIndicators(state, sessions_, MobClaimAudience(state), targetActorId, clientSends);
    static_cast<void>(AppendActorStateTrio(
        clientSends,
        state.actorId,
        protocol::map::kSetActorStateActive));
    if (state.claim.has_value())
    {
        AppendMobClaimHateType(state, claimViewers, 3U, clientSends);
    }
    else
    {
        static_cast<void>(AppendNpcHateTypeUpdate(clientSends, state.actorId, 2U));
    }

    if (!targetActorId.has_value())
    {
        return;
    }

    CallMobForHelp(state, *targetActorId, clientSends, inlineSessionId);

    const CharacterPosition* targetPosition = nullptr;
    if (const MapSession* targetSession =
            sessions_.FindSessionByCharacterId(*targetActorId);
        targetSession != nullptr && targetSession->character.has_value())
    {
        targetPosition = &targetSession->character->position;
    }
    else if (const MobState* targetMob = mobs_.Get(*targetActorId);
             targetMob != nullptr)
    {
        targetPosition = &targetMob->position;
    }
    // A mob a content script holds in place keeps its facing: Ifrit's nails
    // face the arena centre whoever hits them (ifrit_fight.xiv).
    if (targetPosition == nullptr || state.noMove ||
        (targetPosition->x == state.position.x &&
         targetPosition->z == state.position.z))
    {
        return;
    }

    state.position.rotation = LookAtRotation(
        state.position.x,
        state.position.z,
        targetPosition->x,
        targetPosition->z);
    AppendMobFacing(clientSends, state);
}

void MapRuntime::ReleaseMobPeerEnmityOn(
    const std::uint32_t               mobActorId,
    std::vector<protocol::SubPacket>& clientSends)
{
    for (const std::uint32_t otherId : mobs_.MobIds())
    {
        if (otherId == mobActorId)
        {
            continue;
        }
        MobState& other = mobs_.GetOrCreate(otherId);
        if (other.currentAIState == MobAIState::Dead)
        {
            continue;
        }
        other.enmity.RemoveEntity(mobActorId);
        const bool wasFighting =
            other.currentAIState == MobAIState::Aggro ||
            other.currentAIState == MobAIState::Engaged;
        if (wasFighting && !other.enmity.TopTarget().has_value())
        {
            other.ResetLinkState();
            other.currentAIState = MobAIState::Idle;
            AppendMobCombatExit(clientSends, otherId);
        }
    }
}

void MapRuntime::AppendMobStatusSnapshot(
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               actorId)
{
    const MobState* mob = mobs_.Get(actorId);
    if (mob == nullptr)
    {
        return;
    }
    const std::vector<CharacterStatusEffect> rows = ClientStatusRows(mob->statusEffects);
    if (std::optional<protocol::SubPacket> snapshot =
            BuildActorStatusSnapshotPacket(actorId, rows);
        snapshot.has_value())
    {
        sends.push_back(std::move(*snapshot));
    }
}

std::uint32_t MapRuntime::SpendCollusion(
    const std::uint32_t               attackerActorId,
    MobState&                         mob,
    std::vector<protocol::SubPacket>& clientSends)
{
    constexpr auto      kCollusion = static_cast<std::uint32_t>(bahamut::StatusEffect::Collusion);
    MapSession*         holder     = sessions_.FindSessionByCharacterId(attackerActorId);
    const StatusEffect* collusion  = holder != nullptr ? FindDefenderStatus(holder->statusEffects, kCollusion) : nullptr;
    if (collusion == nullptr || collusion->IsExpired(CurrentMillisecondsUtc()))
    {
        return attackerActorId;
    }
    // A missing, relogged, KO'd or out-of-scope source leaves normal enmity.
    const MapSession* source = sessions_.FindSessionByCharacterId(collusion->sourceActorId);
    const bool        redirect =
        source != nullptr && source->character.has_value() && holder->character.has_value() &&
        collusion->sourceActorId != attackerActorId &&
        source->registrationGeneration == collusion->sourceGeneration &&
        source->playerState == PlayerLifeState::Normal && source->zoneId == mob.zoneId &&
        source->character->currentContentInstanceId == holder->character->currentContentInstanceId;
    // The 1.23b text for command 27188 fires the effect only with the holder
    // within 8 yalms of the source; farther away the hit keeps normal enmity
    // and Collusion waits for the next one.
    constexpr double kCollusionRangeYalms = 8.0;
    if (redirect &&
        battle::HorizontalDistance(holder->character->position, source->character->position) > kCollusionRangeYalms)
    {
        return attackerActorId;
    }
    const std::uint32_t enmityActorId = redirect ? collusion->sourceActorId : attackerActorId;
    EventRuntimeResult  spent         = RemoveActorStatusEffect(holder->sessionId, attackerActorId, kCollusion);
    for (protocol::SubPacket& packet : spent.clientSends)
    {
        clientSends.push_back(std::move(packet));
    }
    std::erase_if(heldCollusionEnmity_, [&](const HeldCollusionEnmity& held)
                  {
                      if (held.holdId != activeCollusionHoldId_ || held.holderActorId != attackerActorId ||
                          held.mobActorId != mob.actorId)
                      {
                          return false;
                      }
                      mob.enmity.AddEnmity(enmityActorId, held.amount);
                      return true;
                  });
    return enmityActorId;
}

void MapRuntime::FlushHeldCollusionEnmity(const std::uint64_t holdId)
{
    std::erase_if(heldCollusionEnmity_, [&](const HeldCollusionEnmity& held)
                  {
                      if (held.holdId != holdId)
                      {
                          return false;
                      }
                      // A mob that died, or reset out of combat, during resolution keeps
                      // its cleared enmity.
                      const MobState* mob      = mobs_.Get(held.mobActorId);
                      const bool      fighting = mob != nullptr && (mob->currentAIState == MobAIState::Aggro ||
                                                                    mob->currentAIState == MobAIState::Engaged);
                      if (mob != nullptr && mob->currentAIState != MobAIState::Dead &&
                          (fighting || !held.mobWasFighting))
                      {
                          mobs_.GetOrCreate(held.mobActorId).enmity.AddEnmity(held.holderActorId, held.amount);
                      }
                      return true;
                  });
}

MapMobDamageResult MapRuntime::DamageMob(
    const std::uint32_t    mobActorId,
    const std::uint32_t    attackerActorId,
    const std::uint32_t    amount,
    const DamageActionType actionType,
    const bool             isRanged,
    const std::uint8_t     hitDirection,
    const bool             allowRetaliation,
    const bool             wasCrit,
    const std::uint32_t    deferBattleCompleteForSessionId,
    const bool             suppressGeneratedEnmity,
    const bool             suppressGeneratedTp,
    const double           enmityModifier)
{
    MapMobDamageResult result;
    if (mobs_.Get(mobActorId) == nullptr)
    {
        result.error = MapMobDamageError::MissingMob;
        return result;
    }

    MobState& state = mobs_.GetOrCreate(mobActorId);
    if (state.currentAIState == MobAIState::Dead)
    {
        return result;
    }
    if (!state.isAttackable && actionType != DamageActionType::PoisonPulse)
    {
        return result;
    }
    // A Behest target takes nothing from a player outside its roster, retaliation included.
    if (const auto* outsider = sessions_.FindSessionByCharacterId(attackerActorId);
        state.engageContentGroupId != 0U && outsider != nullptr && outsider->currentContentGroupId != state.engageContentGroupId)
    {
        return result;
    }
    std::optional<ActorHandle> normalAttacker;
    std::uint64_t              normalAttackerWorldGeneration = 0U;
    if (actionType != DamageActionType::PoisonPulse)
    {
        // Prepare credit without replacing it on a failed lethal EXP save.
        const auto*      player = sessions_.FindSessionByCharacterId(attackerActorId);
        const auto*      mob    = player ? nullptr : mobs_.Get(attackerActorId);
        const bool       dead   = player ? player->IsKO() || player->Hp() == 0U
                                         : mob && (mob->IsKO() || mob->Hp() == 0U);
        const TargetFind targets(sessions_, mobs_, mobActorId);
        normalAttacker = targets.FindSingleTarget(attackerActorId,
                                                  { TargetRelation::Any, dead ? TargetLife::Dead : TargetLife::Alive });
        if (normalAttacker)
        {
            const auto* owner             = mob && mob->owningSessionId != 0U ? sessions_.GetSession(mob->owningSessionId) : nullptr;
            normalAttackerWorldGeneration = player  ? player->worldRegistrationGeneration
                                            : owner ? owner->worldRegistrationGeneration
                                                    : 0U;
        }
    }
    std::uint32_t damageAmount = ApplyMobDamageTakenReactions(
        state, attackerActorId, actionType, isRanged, hitDirection, amount, CurrentMillisecondsUtc(), result.clientSends, allowRetaliation);
    const std::uint32_t mobClassId = state.classId;

    const bool          ambient     = state.owningSessionId == 0U && state.owningContentAreaId == 0U;
    const std::uint32_t lootActorId = [&]() -> std::uint32_t
    {
        const std::uint32_t creditActorId = state.claim.has_value() ? ClaimCreditActorId(state) : attackerActorId;
        // An unclaimed blow from a trust pays its leader.
        const MapSession* credited = sessions_.FindSessionByCharacterId(creditActorId);
        if (credited == nullptr || !credited->isClientless)
        {
            return creditActorId;
        }
        const MapSession* leader = sessions_.GetSession(credited->clientlessLeaderSessionId);
        return leader != nullptr && leader->character.has_value() ? leader->ActorId() : 0U;
    }();
    const auto* lootSession        = sessions_.FindSessionByCharacterId(lootActorId);
    const auto  crystalEligibleFor = [&state](const MapSession* candidate)
    {
        if (state.noExperience || !candidate || !candidate->character)
        {
            return false;
        }
        const auto& credited = *candidate->character;
        const auto  level    = std::max<std::uint16_t>(credited.classLevels.GetLevelForClassId(credited.parameters.mainSkill).value_or(1U), 1U);
        // Scaled base EXP before the kill can level the credited player, ignoring the level cap.
        const double expRate = ActiveMapSettings().expRate < 0.0 ? 1.0 : ActiveMapSettings().expRate;
        return static_cast<double>(BaseExperienceBeforeLevelCap(level, state.level)) * expRate >= 1.0;
    };
    const bool  crystalEligible       = crystalEligibleFor(lootSession);
    bool        killerCrystalEligible = false;
    MapSession* killer                = nullptr;
    if (state.hp > 0U && damageAmount >= state.hp && !state.minimumHpLock && IsMobEnemyToPlayer(state))
    {
        killer = sessions_.FindSessionByCharacterId(attackerActorId);
        if (!ambient)
        {
            const std::uint32_t        ownerId = FindContentAreaOwnerSessionId(mobActorId);
            MapSession*                owner   = ownerId == 0U ? nullptr : sessions_.GetSession(ownerId);
            const MapContentAreaState* area    = owner == nullptr
                                                     ? nullptr
                                                     : FindContentArea(*owner, state.owningContentAreaId);
            if (killer == nullptr && area != nullptr)
            {
                const MobState* ally = mobs_.Get(attackerActorId);
                if (ally != nullptr && !IsMobEnemyToPlayer(*ally) &&
                    ally->owningSessionId == state.owningSessionId &&
                    ally->owningContentAreaId == state.owningContentAreaId)
                {
                    killer = owner;
                }
            }
            if (area == nullptr || killer == nullptr || !killer->character.has_value() ||
                (area->inPlace ? !CharacterInContentScope(*killer, *area)
                               : killer->character->currentContentInstanceId != ContentInstanceIdOf(*area)))
            {
                killer = nullptr;
            }
        }
        const std::uint32_t experienceInlineSessionId = killer != nullptr ? killer->sessionId : 0U;
        if (ambient && state.claim.has_value())
        {
            // Rewards follow the claim roster, so a lethal blow from outside
            // it earns nothing and the roster is paid through a present member.
            if (killer == nullptr || !MobClaimIncludes(*state.claim, attackerActorId))
            {
                const std::uint32_t creditActorId = ClaimCreditActorId(state);
                killer                            = creditActorId != 0U ? sessions_.FindSessionByCharacterId(creditActorId) : nullptr;
            }
        }
        // Rewards, loot and quest credit for a trust's kill go through its leader.
        if (killer != nullptr && killer->isClientless)
        {
            killer = sessions_.GetSession(killer->clientlessLeaderSessionId);
            if (killer != nullptr && !killer->character.has_value())
            {
                killer = nullptr;
            }
        }
        killerCrystalEligible = crystalEligibleFor(killer);
        if (!state.noExperience && state.experienceAwardedGeneration != state.registrationGeneration && killer != nullptr)
        {
            const NormalInventoryOwner killerOwner(*killer);
            if (!DistributeExperiencePoints(state, *killer, CurrentMillisecondsUtc(), result.clientSends, experienceInlineSessionId))
            {
                result.error = MapMobDamageError::CharacterSaveFailed;
                return result;
            }
            killer                            = killerOwner.Find(sessions_);
            state.experienceAwardedGeneration = state.registrationGeneration;
            if (killer == nullptr)
            {
                result.error = MapMobDamageError::OwnerLost;
                result.clientSends.clear();
                return result;
            }
        }
    }

    // Loot belongs to the claim holder, not the killing blow.
    const auto               normalLoot = state.hp > 0U && damageAmount >= state.hp && !state.minimumHpLock
                                              ? CaptureNormalLoot(state, lootActorId, crystalEligible, killer ? killer->ActorId() : 0U, killerCrystalEligible)
                                              : std::shared_ptr<NormalLootRecord>{};
    const ApplyDamageOutcome outcome    = ApplyDamageTo(state, damageAmount);
    // A DoT pulse credits the Behest gate to its statuses' appliers at the pulse's caller.
    if (actionType != DamageActionType::PoisonPulse)
    {
        RecordBehestDamage(state.actorId, attackerActorId, outcome.damageTaken);
    }
    if (actionType != DamageActionType::PoisonPulse)
    {
        state.lastNormalAttacker                = normalAttacker;
        state.lastNormalAttackerWorldGeneration = normalAttackerWorldGeneration;
    }
    result.actualDamageTaken  = outcome.damageTaken;
    result.postReactionDamage = damageAmount;
    // A lethal hit spends Collusion too; mitigated-to-zero hits and DoT ticks
    // leave it for the holder's next landed damage.
    std::uint32_t enmityActorId = attackerActorId;
    if (actionType != DamageActionType::PoisonPulse && outcome.damageTaken > 0U)
    {
        enmityActorId = SpendCollusion(attackerActorId, state, result.clientSends);
    }

    if (outcome.currentHp == 0U)
    {
        if (outcome.damageTaken > 0U && IsMobEnemyToPlayer(state) && killer != nullptr)
        {
            // Each claiming party member in the same area within 50 yalms earns kill
            // credit, including kills without EXP.
            for (MapSession* credited : KillRewardRecipients(sessions_, state, *killer))
            {
                if (credited->isClientless)
                {
                    continue;
                }
                std::vector<protocol::SubPacket> achievementSends;
                if (!UpdateAchievements(*credited, MobKillAchievementChanges(), achievementSends))
                {
                    ShowErrorFmt("achievement kill save or publication failed for actor {}", credited->ActorId());
                }
                if (credited->ActorId() == attackerActorId)
                {
                    result.clientSends.insert(result.clientSends.end(),
                                              std::make_move_iterator(achievementSends.begin()),
                                              std::make_move_iterator(achievementSends.end()));
                }
                else
                {
                    AppendPendingSessionSends(credited->sessionId, std::move(achievementSends));
                }
            }
        }
        state.currentAIState = MobAIState::Dead;
        state.enmity.Reset();

        // Clear peer enmity now so fighters do not remain engaged after a kill.
        for (const std::uint32_t otherId : mobs_.MobIds())
        {
            if (otherId == mobActorId)
            {
                continue;
            }
            MobState& other = mobs_.GetOrCreate(otherId);
            if (other.currentAIState == MobAIState::Dead)
            {
                continue;
            }
            other.enmity.RemoveEntity(mobActorId);
            const bool wasFighting =
                other.currentAIState == MobAIState::Aggro ||
                other.currentAIState == MobAIState::Engaged;
            if (wasFighting && !other.enmity.TopTarget().has_value())
            {
                other.ResetLinkState();
                other.currentAIState = MobAIState::Idle;
                AppendMobCombatExit(result.clientSends, otherId);
            }
        }

        if (state.retailKo)
        {
            // The enmity icon stays up until the fade clears it.
            std::vector<protocol::SubPacket> chantClear;
            ClearCasterCast(state, chantClear);
            state.deathEnmityIndicators.clear();
            for (const auto& [viewerId, shown] : state.enmityIndicators)
            {
                state.deathEnmityIndicators.emplace_back(viewerId, shown.first);
            }
            result.retailKo             = true;
            result.deathStateIndex      = result.clientSends.size();
            result.deathStateCount      = appendRetailKoBurst(state, attackerActorId, result.clientSends);
            const std::uint64_t deathAt = CurrentMillisecondsUtc();
            state.deathFadeAtMillis     = deathAt + state.deathFadeDelayMs;
            state.corpseRemoveAtMillis  = state.corpseMs != 0U ? deathAt + state.corpseMs : 0U;
        }
        else if (state.deathDelayMs != 0U)
        {
            // The blow's number shows on the standing body; the death follows.
            state.pendingDeathAtMillis = CurrentMillisecondsUtc() + state.deathDelayMs;
            state.pendingDeathKillerId = attackerActorId;
        }
        else
        {
            result.deathStateIndex = result.clientSends.size();
            if (!AppendActorStateTrio(
                    result.clientSends,
                    mobActorId,
                    protocol::map::kSetActorStateDead))
            {
                result.deathStateIndex.reset();
            }
            if (state.corpseMs != 0U)
            {
                state.corpseRemoveAtMillis = CurrentMillisecondsUtc() + state.corpseMs;
            }
        }

        if (!state.retailKo)
        {
            // The nameplate's enmity icon follows the last 0x0195, and a corpse
            // keeps it until cleared. hateType 4 follows from the claim release.
            std::optional<protocol::SubPacket> enmityClear =
                protocol::map::BuildSetEnmityIndicatorPacket(
                    mobActorId,
                    protocol::map::kSetEnmityIndicatorNoTarget,
                    protocol::map::kSetEnmityIndicatorAmountLocked);
            std::optional<protocol::SubPacket> resetHead =
                protocol::map::BuildResetHeadPacket(mobActorId);
            if (enmityClear.has_value() && resetHead.has_value())
            {
                result.clientSends.push_back(std::move(*enmityClear));
                result.clientSends.push_back(std::move(*resetHead));
            }

            ClearCasterCast(state, result.clientSends);
        }

        result.battleCompleteDeferred = AppendContentBattleCompleteOnRosterCleared(mobActorId, result.clientSends, deferBattleCompleteForSessionId);

        // Ambient quest credit follows the reward roster, so an outsider's
        // lethal blow earns none and each eligible claimant earns one hook. A
        // claimed kill with no present claimant credits nobody.
        // Private content keeps the killing blow's session or the area owner.
        std::vector<std::uint32_t> questSessionIds;
        const bool                 rosterCredit = ambient && state.claim.has_value() && IsMobEnemyToPlayer(state);
        if (rosterCredit || (ambient && killer != nullptr && IsMobEnemyToPlayer(state)))
        {
            if (killer != nullptr)
            {
                for (const MapSession* credited : KillRewardRecipients(sessions_, state, *killer))
                {
                    // KO'd claimants and trusts earn no quest credit.
                    if (!credited->IsKO() && !credited->isClientless)
                    {
                        questSessionIds.push_back(credited->sessionId);
                    }
                }
            }
        }
        else
        {
            const MapSession* killerSession = sessions_.FindSessionByCharacterId(attackerActorId);
            if (killerSession != nullptr && killerSession->isClientless)
            {
                // A trust's blow credits the content owner instead.
                killerSession = nullptr;
            }
            if (killerSession == nullptr)
            {
                const std::uint32_t ownerSessionId = FindContentAreaOwnerSessionId(mobActorId);
                if (ownerSessionId != 0U)
                {
                    killerSession = sessions_.GetSession(ownerSessionId);
                }
            }
            if (killerSession != nullptr)
            {
                questSessionIds.push_back(killerSession->sessionId);
            }
        }
        for (const std::uint32_t questSessionId : questSessionIds)
        {
            MapSession* questSession = sessions_.GetSession(questSessionId);
            if (questSession == nullptr)
            {
                continue;
            }
            std::string_view      zoneName;
            const ZoneDefinition* zone = zoneRegistry_.GetZone(questSession->zoneId);
            if (zone != nullptr)
            {
                zoneName = zone->zoneName;
            }

            MapRuntimeResult dispatchResult;
            static_cast<void>(DispatchBNpcKillToSession(
                *questSession,
                questSession->zoneId,
                zoneName,
                mobClassId,
                dispatchResult));
            MapRuntimeResult signalResult =
                ResumeLuaSignal(questSessionId, "mobkill");

            // The caller's sends belong to the attacker; other members' sends queue.
            std::vector<protocol::SubPacket> sends = std::move(dispatchResult.clientSends);
            sends.insert(sends.end(),
                         std::make_move_iterator(signalResult.clientSends.begin()),
                         std::make_move_iterator(signalResult.clientSends.end()));
            const MapSession* sendOwner = sessions_.GetSession(questSessionId);
            if (sendOwner != nullptr && sendOwner->ActorId() != attackerActorId &&
                (ambient && killer != nullptr))
            {
                AppendPendingSessionSends(questSessionId, std::move(sends));
            }
            else
            {
                result.clientSends.insert(result.clientSends.end(),
                                          std::make_move_iterator(sends.begin()),
                                          std::make_move_iterator(sends.end()));
            }
        }

        // Quest/director and mobkill work completes before issuing the captured awards.
        SelectNormalLoot(normalLoot);
        return result;
    }

    if (actionType == DamageActionType::PoisonPulse)
    {
        return result;
    }

    // Mobs of one allegiance never turn on each other when an area blast hits them both:
    // no enmity and no combat entry toward the attacker.
    const MobState* attackerMob = mobs_.Get(attackerActorId);
    const bool      allyAttacker =
        attackerMob != nullptr &&
        TargetingAllegianceForMob(*attackerMob) == TargetingAllegianceForMob(state);
    if (!suppressGeneratedEnmity && !allyAttacker)
    {
        const StatusEffectContainer* sourceEffects = nullptr;
        if (const MapSession* enmitySource = sessions_.FindSessionByCharacterId(attackerActorId);
            enmitySource != nullptr)
        {
            sourceEffects = &enmitySource->statusEffects;
        }
        else if (attackerMob != nullptr)
        {
            sourceEffects = &attackerMob->statusEffects;
        }
        double enmityScale = 1.0;
        if (sourceEffects != nullptr)
        {
            const auto nowMillis = CurrentMillisecondsUtc();
            enmityScale          = StatusEnmityScale(*sourceEffects, nowMillis);
            if (sessions_.FindSessionByCharacterId(attackerActorId) != nullptr)
            {
                enmityScale *= EnmityMedicineEnmityScale(*sourceEffects, nowMillis);
            }
            enmityScale *= DamageEnmityScale(*sourceEffects, nowMillis);
        }
        // A huge script multiplier can overflow; keep the list finite.
        const double enmity = static_cast<double>(outcome.damageTaken) * enmityModifier * enmityScale;
        if (std::isfinite(enmity))
        {
            // Only a new entry is aggro. An existing one may be content bookkeeping.
            const bool aggro = !state.enmity.EnmityForEntity(enmityActorId).has_value();
            state.enmity.AddEnmity(enmityActorId, enmity);
            if (aggro)
            {
                RemoveAggroStatuses(state, enmityActorId);
            }
        }
    }
    TryInterruptMobCastFromDamage(
        state,
        mobs_,
        sessions_,
        attackerActorId,
        outcome.damageTaken,
        CurrentMillisecondsUtc(),
        result.clientSends,
        wasCrit);

    // Damage-taken TP follows the mob's max-HP share, then the map multiplier.
    const std::uint16_t tpGain =
        damageAmount > 0U && !suppressGeneratedTp && !state.assistsPlayers
            ? ScaleTpGain(
                  CalculateMobStyleDefenderTpGain(outcome.damageTaken, state.hpMax),
                  state.isNotorious ? ActiveMapSettings().nmTpGainMult
                                    : ActiveMapSettings().mobTpGainMult)
            : 0U;
    state.tp = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(
            static_cast<std::uint32_t>(state.tp) + tpGain,
            kTpCap));

    const MapSession* attackerSession = sessions_.FindSessionByCharacterId(attackerActorId);
    if (!allyAttacker &&
        (state.currentAIState == MobAIState::Idle || state.currentAIState == MobAIState::Roam))
    {
        state.currentAIState    = MobAIState::Aggro;
        state.unreachableMillis = 0U;
        AppendMobCombatEntry(
            state,
            attackerActorId,
            result.clientSends,
            attackerSession != nullptr ? attackerSession->sessionId : 0U);
    }
    else if (!allyAttacker && attackerSession != nullptr && !state.claim.has_value() &&
             (state.currentAIState == MobAIState::Aggro || state.currentAIState == MobAIState::Engaged) &&
             TryEstablishMobClaim(state, attackerActorId))
    {
        // A player joins a fight no player started: the first one holds it.
        const std::array<std::uint32_t, 1> viewer{ attackerSession->sessionId };
        const std::vector<std::uint32_t>   reached =
            AppendMobClaimOccupancy(state, viewer, result.clientSends);
        AppendMobClaimHateType(state, reached, 3U, result.clientSends);
        AppendBattleMusicStart(state, attackerActorId, result.clientSends);
    }

    // Mob-defender retaliation (spikes/counter from the mobModifier
    // store). Physical AutoAttack/Skill, non-ranged, non-rear only; return
    // damage suppresses further retaliation to avoid ping-pong loops.
    if (allowRetaliation && outcome.damageTaken > 0U && state.hp > 0U &&
        ShouldRetaliate(actionType, isRanged, hitDirection, outcome.damageTaken))
    {
        const std::uint32_t spikesDamage = CalculateSpikesDamage(
            GetMobModifier(state, kSpikesModifierId),
            GetMobModifier(state, kSpikesPotencyModifierId));
        if (spikesDamage > 0U)
        {
            if (sessions_.FindSessionByCharacterId(attackerActorId) != nullptr)
            {
                MapSession*           atkSession   = sessions_.FindSessionByCharacterId(attackerActorId);
                MapPlayerDamageResult spikesResult = DamagePlayer(
                    atkSession->sessionId, mobActorId, spikesDamage, CurrentMillisecondsUtc(), DamageActionType::AutoAttack, false, MobHitDirectionOnPlayer(state, atkSession), false, false);
                for (protocol::SubPacket& packet : spikesResult.clientSends)
                {
                    result.clientSends.push_back(std::move(packet));
                }
            }
            else if (mobs_.Get(attackerActorId) != nullptr)
            {
                MapMobDamageResult spikesResult = DamageMob(
                    attackerActorId, mobActorId, spikesDamage, DamageActionType::AutoAttack, false, 1U, false);
                for (protocol::SubPacket& packet : spikesResult.clientSends)
                {
                    result.clientSends.push_back(std::move(packet));
                }
            }
            AppendRetaliationHit(
                result.clientSends, mobActorId, attackerActorId, spikesDamage);
        }
        const double counterChance = ClampCounterChance(
            GetMobModifier(state, kCounterChanceModifierId));
        if (counterChance > 0.0 &&
            RollCounterChance(mobActorId, outcome.damageTaken, CurrentMillisecondsUtc()) < counterChance)
        {
            const std::uint32_t counterDamage = CalculateCounterDamage(
                GetMobModifier(state, kDamageModifierId),
                static_cast<std::int32_t>(state.attack * MobAttackScale(state.statusEffects, CurrentMillisecondsUtc())));
            if (counterDamage > 0U)
            {
                if (sessions_.FindSessionByCharacterId(attackerActorId) != nullptr)
                {
                    MapSession*           atkSession    = sessions_.FindSessionByCharacterId(attackerActorId);
                    MapPlayerDamageResult counterResult = DamagePlayer(
                        atkSession->sessionId, mobActorId, counterDamage, CurrentMillisecondsUtc(), DamageActionType::AutoAttack, false, MobHitDirectionOnPlayer(state, atkSession), false, false);
                    for (protocol::SubPacket& packet : counterResult.clientSends)
                    {
                        result.clientSends.push_back(std::move(packet));
                    }
                }
                else if (mobs_.Get(attackerActorId) != nullptr)
                {
                    MapMobDamageResult counterResult = DamageMob(
                        attackerActorId, mobActorId, counterDamage, DamageActionType::AutoAttack, false, 1U, false);
                    for (protocol::SubPacket& packet : counterResult.clientSends)
                    {
                        result.clientSends.push_back(std::move(packet));
                    }
                }
                AppendRetaliationHit(
                    result.clientSends, mobActorId, attackerActorId, counterDamage);
            }
        }
    }

    return result;
}

namespace runtime_detail
{

// worldMaster 30127: "<actor> readies <command>."
inline constexpr std::uint16_t kSkillReadiesTextId = 30127U;

} // namespace runtime_detail

bool MobTaunterIsAlive(
    const MobState& mob, const std::uint32_t sourceActorId, const MapSessionContainer& sessions, const MobRegistry& mobs)
{
    if (sourceActorId == 0U || sourceActorId == mob.actorId)
    {
        return false;
    }
    if (const auto* player = sessions.FindSessionByCharacterId(sourceActorId))
    {
        return player->character && !player->IsKO() && player->Hp() > 0U && PlayerSharesMobScope(*player, mob, sessions);
    }
    const auto* source = mobs.Get(sourceActorId);
    return source != nullptr && !source->IsKO() && source->Hp() > 0U && source->zoneId == mob.zoneId &&
           source->owningSessionId == mob.owningSessionId && source->owningContentAreaId == mob.owningContentAreaId;
}

namespace runtime_detail
{

[[nodiscard]] bool AppendActorStateTrio(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint32_t                     mainState)
{
    // A bare 0x0134 does not animate. X00 and X01 must follow in order.
    std::optional<protocol::SubPacket> statePacket =
        protocol::map::BuildSetActorStatePacket(
            actorId,
            mainState,
            protocol::map::kSetActorSubStateNone);
    if (!statePacket.has_value())
    {
        return false;
    }

    sends.push_back(std::move(*statePacket));
    return AppendWeaponStateFlushCompanions(sends, actorId);
}

[[nodiscard]] bool AppendNpcHateTypeUpdate(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint8_t                      hateType)
{
    const std::vector<protocol::map::SetActorPropertyValue> values = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("npcWork.hateType"), hateType)
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(
            actorId, "npcWork/hate", values);
    if (!packet.has_value())
    {
        return false;
    }

    sends.push_back(std::move(*packet));
    return true;
}

// A mob leaving combat goes passive, drops to enmity type 1 and clears the
// nameplate enmity icon, which otherwise keeps showing the last 0x0195.
void AppendMobCombatExit(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     mobActorId)
{
    static_cast<void>(AppendActorStateTrio(sends, mobActorId, protocol::map::kSetActorStatePassive));
    static_cast<void>(AppendNpcHateTypeUpdate(sends, mobActorId, 1U));
    std::optional<protocol::SubPacket> enmityClear =
        protocol::map::BuildSetEnmityIndicatorPacket(
            mobActorId, protocol::map::kSetEnmityIndicatorNoTarget, protocol::map::kSetEnmityIndicatorAmountLocked);
    std::optional<protocol::SubPacket> resetHead = protocol::map::BuildResetHeadPacket(mobActorId);
    if (enmityClear.has_value() && resetHead.has_value())
    {
        sends.push_back(std::move(*enmityClear));
        sends.push_back(std::move(*resetHead));
    }
}

void AppendNpcChantClear(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     casterActorId,
    std::uint8_t                      subStatMode,
    std::uint8_t                      subStatGuard,
    std::uint8_t                      breakage)
{
    protocol::map::ActorSubStat subStat;
    subStat.breakage = breakage;
    subStat.mode     = subStatMode;
    subStat.guard    = subStatGuard;
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorSubStatPacket(casterActorId, subStat);
    if (packet.has_value())
    {
        sends.push_back(std::move(*packet));
    }
}

// Retail readies a mob skill with the chant, then an X01 from the mob to itself
// carrying the begin-cast motion, text 30127 and effect 1 (ifrit_fight.xiv,
// 1.23b, packets 4103-4104). A skill with no begin-cast motion winds up silently.
bool AppendMobSkillReadies(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     mobActorId,
    std::uint16_t                     commandId,
    std::uint8_t                      castType,
    std::uint8_t                      subStatMode,
    std::uint8_t                      subStatGuard,
    std::uint8_t                      breakage)
{
    if (castType == 0U)
    {
        return false;
    }

    protocol::map::ActorSubStat chant;
    chant.breakage = breakage;
    chant.chantId  = CastChantId(castType);
    chant.mode     = subStatMode;
    chant.guard    = subStatGuard;
    if (chant.chantId != 0U)
    {
        std::optional<protocol::SubPacket> chantPacket =
            protocol::map::BuildSetActorSubStatPacket(mobActorId, chant);
        if (chantPacket.has_value())
        {
            sends.push_back(std::move(*chantPacket));
        }
    }

    protocol::map::CommandResult row;
    row.targetId          = mobActorId;
    row.worldMasterTextId = kSkillReadiesTextId;
    row.effectId          = 1U;
    row.hitNum            = 1U;
    std::optional<protocol::SubPacket> readiesPacket =
        protocol::map::BuildCommandResultX01Packet(
            mobActorId,
            kCastBeginAnimBase | static_cast<std::uint32_t>(castType),
            commandId,
            row);
    if (readiesPacket.has_value())
    {
        sends.push_back(std::move(*readiesPacket));
    }
    return true;
}

void ClearCasterCast(
    MobState&                         state,
    std::vector<protocol::SubPacket>& sends)
{
    state.activeSpellRequest.reset();
    if (!state.casting)
    {
        return;
    }
    AppendNpcChantClear(sends, state.actorId, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
    state.casting     = false;
    state.castStartMs = 0U;
    state.castTarget.reset();
}

void AppendQueuedStateCommit(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId)
{
    protocol::map::CommandResult row;
    row.targetId = actorId;
    row.hitNum   = 1U;
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildCommandResultX01Packet(actorId, 0x7C000062U, 0U, row);
    if (packet.has_value())
    {
        sends.push_back(std::move(*packet));
    }
}

void AbandonCasterCast(
    MobState&                         state,
    std::vector<protocol::SubPacket>& sends)
{
    const bool wasCasting = state.casting;
    ClearCasterCast(state, sends);
    if (wasCasting)
    {
        AppendQueuedStateCommit(sends, state.actorId);
    }
}

} // namespace runtime_detail

// xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv
[[nodiscard]] protocol::map::CommandResult KnockoutRow(const std::uint32_t targetActorId)
{
    protocol::map::CommandResult row;
    row.targetId          = targetActorId;
    row.worldMasterTextId = 30108U;
    row.hitNum            = 1;
    return row;
}

[[nodiscard]] std::vector<protocol::map::CommandResult> BuildHitFieldWireRows(
    std::vector<ActionResult>& rows,
    const MobRegistry&         mobs,
    const MapSessionContainer& sessions)
{
    for (ActionResult& row : rows)
    {
        if (!row.hasResultFields)
        {
            PopulateHitFields(row, ResolveDefenderMaxHp(mobs, sessions, row.targetActorId));
        }
        if (row.moveBits != 0U)
        {
            row.effectId = (row.effectId & ~0x3E00U) | row.moveBits;
        }
    }

    std::vector<protocol::map::CommandResult> wireRows;
    wireRows.reserve(rows.size());
    for (const ActionResult& row : rows)
    {
        wireRows.push_back(ToWireCommandResult(row));
    }
    return wireRows;
}

// Player and mob modifiers use separate stores.
[[nodiscard]] std::int32_t GetMobModifier(
    const MobState& mob, std::uint32_t modifierId) noexcept
{
    const auto it = mob.mobModifiers.find(modifierId);
    return it == mob.mobModifiers.end() ? 0 : it->second;
}

namespace runtime_detail
{

[[nodiscard]] DecoyHold DecoyMissStatusId(
    const MapSessionContainer& sessions,
    const MobState&            attacker,
    const std::uint32_t        victimActorId,
    const BattleCommandType    type,
    const BattleCommandSpec*   spec,
    const std::uint64_t        nowMs)
{
    const MapSession* victim = sessions.FindSessionByCharacterId(victimActorId);
    if (victim == nullptr || !victim->character.has_value())
    {
        return {};
    }
    const std::uint32_t statusId = DecoyForcedMissStatusId(
        victim->statusEffects,
        type,
        spec != nullptr && spec->isRanged,
        spec != nullptr ? spec->actionType : std::uint8_t{ 0U },
        IsMobEnemyToPlayer(attacker),
        nowMs);
    if (statusId == 0U)
    {
        return {};
    }
    const StatusEffect* effect = FindCombatStatus(victim->statusEffects, statusId);
    return { statusId,
             effect != nullptr ? effect->instanceGeneration : 0U,
             victim->registrationGeneration != 0 ? victim->registrationGeneration : victim->sessionId };
}

// Removes only the instance the dispatch saw; a replacement is left alone.
void ConsumeDecoys(
    MapRuntime&                          runtime,
    const MapSessionContainer&           sessions,
    const std::vector<DecoyConsumption>& spent,
    std::vector<protocol::SubPacket>&    sends)
{
    for (const DecoyConsumption& decoy : spent)
    {
        const MapSession* victim = sessions.FindSessionByCharacterId(decoy.victimActorId);
        if (victim == nullptr)
        {
            continue;
        }
        EventRuntimeResult removed = runtime.RemoveActorStatusEffect(
            victim->sessionId,
            decoy.victimActorId,
            decoy.hold.statusId,
            decoy.hold.instanceGeneration,
            true,
            decoy.hold.sessionGeneration);
        sends.insert(sends.end(),
                     std::make_move_iterator(removed.clientSends.begin()),
                     std::make_move_iterator(removed.clientSends.end()));
    }
}

// The side of the player a mob strikes from; a missing session or character
// reads as the front bit.
[[nodiscard]] std::uint8_t MobHitDirectionOnPlayer(const MobState& mob, const MapSession* player) noexcept
{
    if (player == nullptr || !player->character.has_value())
    {
        return kHitDirectionFront;
    }
    return ComputeHitDirection(mob.position, player->character->position);
}

// The Cover user a Covered player's non-ranged physical mob action lands on
// instead, or nullopt when the action stays on the victim. Centre distance
// within 8 yalms (3D) of the Covered member; the mob's enmity is not touched.
[[nodiscard]] std::optional<ActorHandle> ResolveCoveredVictim(
    const MapSessionContainer& sessions,
    const MobRegistry&         mobs,
    const MobState&            attacker,
    const std::uint32_t        victimActorId,
    const BattleCommandType    type,
    const BattleCommandSpec*   spec,
    const std::uint64_t        nowMs)
{
    constexpr std::uint32_t kCoveredStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Covered);
    constexpr std::uint32_t kCoverStatusId   = static_cast<std::uint32_t>(bahamut::StatusEffect::Cover);
    constexpr double        kCoverRangeYalms = 8.0;
    constexpr std::uint8_t  kPhysicalAction  = 1U;
    const bool              ranged           = type == BattleCommandType::Range || (spec != nullptr && spec->isRanged);
    const bool              physical         = type == BattleCommandType::AutoAttack ||
                                               ((type == BattleCommandType::WeaponSkill || type == BattleCommandType::Ability) &&
                                                spec != nullptr && spec->actionType == kPhysicalAction);
    if (ranged || !physical || !IsMobEnemyToPlayer(attacker))
    {
        return std::nullopt;
    }
    const MapSession* victim = sessions.FindSessionByCharacterId(victimActorId);
    if (victim == nullptr || !victim->character.has_value())
    {
        return std::nullopt;
    }
    const StatusEffect* covered = FindCombatStatus(victim->statusEffects, kCoveredStatusId);
    if (covered == nullptr || covered->IsExpired(nowMs) || covered->sourceActorId == 0U ||
        covered->sourceActorId == victimActorId)
    {
        return std::nullopt;
    }
    const MapSession* cover = sessions.FindSessionByCharacterId(covered->sourceActorId);
    if (cover == nullptr || !cover->character.has_value() || cover->playerState != PlayerLifeState::Normal ||
        cover->Hp() == 0U || ActiveCharacterZoneId(*cover) != ActiveCharacterZoneId(*victim))
    {
        return std::nullopt;
    }
    // The redirect lasts only while the Cover user still holds Cover.
    const StatusEffect* coverStatus = FindCombatStatus(cover->statusEffects, kCoverStatusId);
    if (coverStatus == nullptr || coverStatus->IsExpired(nowMs))
    {
        return std::nullopt;
    }
    const CharacterPosition& a  = victim->character->position;
    const CharacterPosition& b  = cover->character->position;
    const double             dx = a.x - b.x;
    const double             dy = a.y - b.y;
    const double             dz = a.z - b.z;
    if (std::sqrt(dx * dx + dy * dy + dz * dz) > kCoverRangeYalms)
    {
        return std::nullopt;
    }
    return TargetFind(sessions, mobs, attacker.actorId, nowMs)
        .FindSingleTarget(covered->sourceActorId, { TargetRelation::Hostile, TargetLife::Alive });
}

void AppendMobEnmityIndicatorClear(
    const std::uint32_t actorId, const std::uint32_t sessionId, const std::uint32_t previousTarget, std::vector<protocol::SubPacket>& sends)
{
    for (const auto target : { previousTarget, protocol::map::kSetEnmityIndicatorNoTarget })
    {
        auto packet = protocol::map::BuildSetEnmityIndicatorPacket(
            actorId, target, protocol::map::kSetEnmityIndicatorAmountLocked);
        if (packet)
        {
            packet->header.targetId = sessionId;
            sends.push_back(std::move(*packet));
        }
    }
}

void AppendMobEnmityIndicators(
    MobState&                            state,
    const MapSessionContainer&           sessions,
    const std::span<const std::uint32_t> audience,
    const std::optional<std::uint32_t>   target,
    std::vector<protocol::SubPacket>&    sends,
    const bool                           pendingOnly)
{
    if (!target)
    {
        return;
    }
    const double topEnmity = state.enmity.EnmityForEntity(*target).value_or(0.0);
    // A pending-only pass serves returning viewers between scheduled refreshes,
    // so it leaves every other viewer's cache and the shared throttle alone.
    if (!pendingOnly)
    {
        std::erase_if(state.enmityIndicators, [&](auto& entry)
                      {
                          const auto* viewer = sessions.FindSessionByCharacterId(entry.first);
                          if (viewer == nullptr)
                          {
                              return true;
                          }
                          if (std::find(audience.begin(), audience.end(), viewer->sessionId) == audience.end())
                          {
                              entry.second.second = kEnmityIndicatorPendingResend;
                              return false;
                          }
                          if (entry.first == *target || state.enmity.EnmityForEntity(entry.first) ||
                              (state.claim && MobClaimIncludes(*state.claim, entry.first)))
                          {
                              return false;
                          }
                          AppendMobEnmityIndicatorClear(state.actorId, viewer->sessionId, entry.second.first, sends);
                          return true;
                      });
    }
    for (const auto sessionId : audience)
    {
        const auto* viewer = sessions.GetSession(sessionId);
        if (viewer == nullptr || !viewer->character)
        {
            continue;
        }
        const auto viewerId = viewer->character->id;
        const auto enmity   = state.enmity.EnmityForEntity(viewerId);
        if (!enmity && viewerId != *target &&
            (!state.claim || !MobClaimIncludes(*state.claim, viewerId)))
        {
            continue;
        }
        std::uint16_t amount = protocol::map::kSetEnmityIndicatorAmountLocked;
        if (viewerId == *target)
        {
            amount = 100U;
        }
        else if (enmity)
        {
            amount = topEnmity > 0.0
                         ? static_cast<std::uint16_t>(std::clamp(std::floor(100.0 * *enmity / topEnmity), 1.0, 100.0))
                         : 1U;
        }
        const auto previous = state.enmityIndicators.find(viewerId);
        if (pendingOnly &&
            (previous == state.enmityIndicators.end() ||
             previous->second.second != kEnmityIndicatorPendingResend))
        {
            continue;
        }
        if (previous != state.enmityIndicators.end() &&
            previous->second.first == *target && previous->second.second == amount)
        {
            continue;
        }
        auto packet = protocol::map::BuildSetEnmityIndicatorPacket(state.actorId, *target, amount);
        if (packet)
        {
            packet->header.targetId = sessionId;
            sends.push_back(std::move(*packet));
            state.enmityIndicators[viewerId] = { *target, amount };
        }
    }
    if (!pendingOnly)
    {
        state.lastEnmityIndicatorTarget = target;
    }
}

// AppendMobCombatExit clears the client icon when the fight ends; this only
// forgets what each viewer was sent.
void ForgetMobEnmityIndicators(MobState& state)
{
    state.enmityIndicators.clear();
    state.lastEnmityIndicatorTarget.reset();
    state.lastEnmityIndicatorMillis.reset();
}

std::vector<MapSession*> KillRewardRecipients(
    MapSessionContainer& sessions,
    const MobState&      mob,
    const MapSession&    killer)
{
    if (!killer.character.has_value())
    {
        return {};
    }

    const CharacterCore& killerCharacter = *killer.character;
    const auto           sameBoundary    = [&killerCharacter](const CharacterCore& character)
    {
        return character.EffectiveZoneId() == killerCharacter.EffectiveZoneId() &&
               character.currentPrivateArea == killerCharacter.currentPrivateArea &&
               character.currentPrivateAreaType == killerCharacter.currentPrivateAreaType &&
               character.currentContentInstanceId == killerCharacter.currentContentInstanceId;
    };
    const auto inRange = [&mob](const CharacterCore& character)
    {
        const double deltaX = character.position.x - mob.position.x;
        const double deltaZ = character.position.z - mob.position.z;
        return deltaX * deltaX + deltaZ * deltaZ <= 50.0 * 50.0;
    };

    // A claimed mob pays the roster recorded with the claim, whatever party the
    // killing blow's owner has joined since.
    std::vector<MapSession*>   party;
    std::vector<std::uint32_t> memberIds;
    if (mob.claim.has_value())
    {
        memberIds.push_back(mob.claim->holderActorId);
        memberIds.insert(memberIds.end(), mob.claim->memberActorIds.begin(), mob.claim->memberActorIds.end());
    }
    else if (killer.currentParty.has_value())
    {
        memberIds = killer.currentParty->memberActorIds;
    }
    else
    {
        memberIds.push_back(killer.sessionId);
    }
    for (const std::uint32_t memberId : memberIds)
    {
        MapSession* member = mob.claim.has_value() ? sessions.FindSessionByCharacterId(memberId)
                                                   : sessions.GetSession(memberId);
        if (member == nullptr)
        {
            member = sessions.FindSessionByCharacterId(memberId);
        }
        // A Behest target pays only its roster, never a party member who did not sign up.
        if (member != nullptr && member->character.has_value() &&
            std::find(party.begin(), party.end(), member) == party.end() &&
            sameBoundary(*member->character) && inRange(*member->character) &&
            (mob.engageContentGroupId == 0U || member->currentContentGroupId == mob.engageContentGroupId))
        {
            party.push_back(member);
        }
    }
    return party;
}

} // namespace runtime_detail

// Mob-mob twin of the player roll, driven by the mob cast fields instead
// of the command state machine.
void TryInterruptMobCastFromDamage(
    MobState&                         state,
    MobRegistry&                      mobs,
    MapSessionContainer&              sessions,
    const std::uint32_t               attackerActorId,
    const std::uint32_t               damageDealt,
    const std::uint64_t               nowMillis,
    std::vector<protocol::SubPacket>& sends,
    const bool                        wasCrit)
{
    if (!state.casting || state.castMs == 0U || damageDealt == 0U ||
        nowMillis < state.castStartMs ||
        HasSanguineRite(state.statusEffects, nowMillis))
    {
        return;
    }
    const std::optional<std::uint16_t> attackerLevel =
        ResolveAttackerCombatLevel(mobs, sessions, attackerActorId);
    if (!attackerLevel.has_value())
    {
        return;
    }
    const double baseRate = CalculateSpellInterruptRate(
        *attackerLevel,
        std::max<std::uint16_t>(state.level, 1U),
        std::max<std::uint32_t>(state.hpMax, 1U),
        damageDealt,
        static_cast<double>(state.attackMagicPotency),
        0.0,
        IsNotoriousAttacker(mobs, attackerActorId));
    const double rate =
        baseRate + (wasCrit ? kSpellInterruptCritBonusRate : 0.0);
    if (!RollSpellInterrupt(rate, nowMillis, state.actorId, damageDealt))
    {
        return;
    }
    ClearCasterCast(state, sends);
    AppendInterruptText(sends, state.actorId, state.spellId, kMobInterruptAnimationId, kMobInterruptTextId);
}

} // namespace bahamut::map
