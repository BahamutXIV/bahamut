#include "map_runtime.h"

#include "ai/helpers/target_find.h"
#include "battle/battle_command_target_policy.h"
#include "battle/battle_entity.h"
#include "battle/body_radius.h"
#include "battle/combat_status.h"
#include "data/enums/status_effect.h"
#include "map_runtime_internal.h"
#include "map_settings.h"
#include "mob/mob_behavior.h"
#include "mob/mob_command_position.h"
#include "mob/mob_geometry.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/s2c/command_results.h"
#include "protocol/sub_packet.h"
#include "spell.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AbandonCasterCast;
using runtime_detail::AppendNpcChantClear;
using runtime_detail::ClearCasterCast;
using runtime_detail::ConsumeDecoys;
using runtime_detail::DecoyConsumption;
using runtime_detail::DecoyHold;
using runtime_detail::DecoyMissStatusId;
using runtime_detail::kCastBeginAnimBase;
using runtime_detail::MobDecisionDraw;
using runtime_detail::MobHitDirectionOnPlayer;
using runtime_detail::RejectIncompleteMobCallback;
using runtime_detail::SpellCastChantId;

namespace
{

// The foes a hostile spell reaches: its target, plus for an area spell the
// nearest others around the area's centre, eight at most.
[[nodiscard]] std::vector<ActorHandle> HostileSpellTargets(
    const TargetFind& find, const BattleCommandSpec& spec, const ActorHandle primary, const CharacterPosition& casterPosition, const CharacterPosition* targetPosition)
{
    const TargetFilter hostileAlive{ TargetRelation::Hostile, TargetLife::Alive };
    auto               affected = spec.aoeType == 1U && spec.aoeRange > 0.0
                                      ? find.FindWithinArea(primary.actorId, TargetContext::Zone, spec.aoeTarget == 1U ? TargetOrigin::Caster : TargetOrigin::Target, spec.aoeRange, hostileAlive, battle::HeightBand(spec.rangeHeight))
                                      : std::vector<ActorHandle>{ primary };
    if (spec.aoeType != 0U)
    {
        const auto* center = spec.aoeTarget == 1U ? &casterPosition : targetPosition;
        if (center != nullptr)
        {
            find.LimitAreaTargets(affected, *center, primary.actorId);
        }
    }
    return affected;
}

// The spec a mob casts. A hostile mob takes a spell's hostile-mob leaf and aims
// it at its foe; players and allied mobs keep the shared spec.
[[nodiscard]] std::optional<BattleCommandSpec> MobSpellSpec(
    const BattleCommandRegistry& registry, const std::uint32_t commandId, const bool hostile)
{
    std::optional<BattleCommandSpec> spec = registry.Lookup(commandId);
    if (const std::string_view route = hostile ? FindHostileMobSpellScript(commandId) : std::string_view{};
        spec.has_value() && !route.empty())
    {
        spec->scriptName   = std::string(route);
        spec->targetPolicy = BattleCommandTargetPolicy::HostileAlive;
    }
    return spec;
}

// Whether a list caster aims the spell at its own side. Only a leaf declares Self:
// a row's own self target is not yet cast by mobs.
[[nodiscard]] bool IsCasterSideSpell(const BattleCommandSpec& spec) noexcept
{
    return spec.targetPolicy == BattleCommandTargetPolicy::Self ||
           ResolveBattleCommandTargetPolicy(spec) == BattleCommandTargetPolicy::FriendlyAlive;
}

} // namespace

bool MapRuntime::TickSelectedThaumaturgeCast(
    MobState& state, const std::uint32_t observerSessionId, const std::uint32_t targetActorId, const std::uint64_t nowMillis, std::vector<protocol::SubPacket>& sends)
{
    const TargetFilter hostileAlive{ TargetRelation::Hostile, TargetLife::Alive };
    TargetFind         find(sessions_, mobs_, state.actorId);
    const auto         positionOf = [&](std::uint32_t actorId) -> const CharacterPosition*
    {
        if (const auto* player = sessions_.FindSessionByCharacterId(actorId);
            player != nullptr && player->character)
        {
            return &player->character->position;
        }
        const auto* mob = mobs_.Get(actorId);
        return mob != nullptr ? &mob->position : nullptr;
    };
    const MobBehaviorCatalog& behaviors      = MobBehaviors();
    const MobBehavior* const  casterBehavior = behaviors.CasterBehaviorFor(state);
    if (casterBehavior == nullptr || !IsMobEnemyToPlayer(state) ||
        luaRuntime_ == nullptr ||
        HasLiveStatusFlag(state.statusEffects, static_cast<std::uint32_t>(ControlPrevent::Spell), nowMillis) ||
        ControlPreventsCommand(state.statusEffects, BattleCommandType::Magic, nowMillis))
    {
        AbandonCasterCast(state, sends);
        return false;
    }

    if (!state.casting)
    {
        if (nowMillis < state.nextCastMs || state.activeSkillRequest || state.activeBattleCommand.IsExecuting())
        {
            return false;
        }
        state.nextCastMs = nowMillis + casterBehavior->casting->intervalMs;
        if (MobDecisionDraw(state) >= casterBehavior->casting->chance)
        {
            return false;
        }
        const auto* spells   = mobSpellLists_.Find(state.spellListId);
        const auto  target   = find.FindSingleTarget(targetActorId, hostileAlive);
        const auto* position = positionOf(targetActorId);
        if (spells == nullptr || !target || position == nullptr)
        {
            return false;
        }
        const bool                        resonance = state.statusEffects.HasActiveStatus(casterBehavior->casting->rangeStatusId, nowMillis);
        const double                      factor    = resonance ? casterBehavior->casting->rangeStatusScale : 1.0;
        std::vector<BattleCommandRequest> readyRequests;
        for (const auto id : *spells)
        {
            const auto spec  = MobSpellSpec(battleCommandRegistry_, id, IsMobEnemyToPlayer(state));
            const auto ready = state.spellReadyAt.find(id);
            if (!behaviors.CanUseSpell(state, id) || !spec ||
                spec->commandType != BattleCommandType::Magic || spec->scriptName.empty() ||
                ResolveBattleCommandTargetPolicy(*spec) != BattleCommandTargetPolicy::HostileAlive ||
                (ready != state.spellReadyAt.end() && nowMillis < ready->second) ||
                CalculateSpellCost(state.level, spec->mpCost) > state.mp ||
                state.tp < spec->tpCost ||
                (spec->minRange > 0U &&
                 BattleCommandRangeGap(state.actorId, state.position, targetActorId, *position) < spec->minRange) ||
                BattleCommandRangeGap(state.actorId, state.position, targetActorId, *position) > spec->range * factor ||
                (spec->rangeHeight != 0U && std::abs(position->y - state.position.y) > spec->rangeHeight * factor / 2.0))
            {
                continue;
            }
            BattleCommandRequest request;
            request.sourceActorId       = state.actorId;
            request.targetActorId       = targetActorId;
            request.commandId           = id;
            request.commandType         = BattleCommandType::Magic;
            request.scriptName          = spec->scriptName;
            request.queuedAt            = nowMillis;
            request.validCasterHandle   = find.FindSingleTarget(state.actorId, { TargetRelation::Self, TargetLife::Alive });
            request.validTargetHandle   = target;
            request.validMobPoolId      = state.poolId;
            request.validMobBattleNpcId = state.battleNpcId;
            request.validMobClassId     = state.classId;
            request.validJob            = state.currentJob;
            request.validLevel          = state.level;
            request.effectiveMpQuote    = CalculateSpellCost(state.level, spec->mpCost);
            request.nominalTpQuote      = spec->tpCost;
            readyRequests.push_back(std::move(request));
        }
        if (readyRequests.empty())
        {
            return false;
        }
        auto       request                = std::move(readyRequests[std::min(readyRequests.size() - 1U, static_cast<std::size_t>(MobDecisionDraw(state) * readyRequests.size()))]);
        const auto spec                   = *MobSpellSpec(battleCommandRegistry_, request.commandId, IsMobEnemyToPlayer(state));
        state.spellId                     = static_cast<std::uint16_t>(request.commandId);
        state.spellRange                  = spec.range * factor;
        state.spellRangeHeight            = spec.rangeHeight * factor;
        state.castMs                      = spec.castTimeMs;
        state.recastMs                    = static_cast<std::uint64_t>(spec.recastSeconds) * 1000U;
        state.castType                    = spec.castType;
        state.spellDamage                 = spec.basePotency;
        state.spellCasterPosition         = state.position;
        state.castTarget                  = request.validTargetHandle;
        state.activeSpellRequest          = std::move(request);
        state.casting                     = true;
        state.castStartMs                 = nowMillis;
        state.spellReadyAt[state.spellId] = nowMillis + state.castMs + state.recastMs;
        // The source owns distinct spell/normal-action clocks from start.
        state.nextCastMs              = nowMillis + casterBehavior->casting->intervalMs;
        state.postSpellAbilityReadyAt = nowMillis + casterBehavior->casting->abilityDelayMs;
        AppendNpcCastStart(sends, state.actorId, targetActorId, state.spellId, state.castType, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
        return true;
    }

    const auto  request        = state.activeSpellRequest;
    const auto  spec           = MobSpellSpec(battleCommandRegistry_, state.spellId, IsMobEnemyToPlayer(state));
    const auto* targetPosition = positionOf(targetActorId);
    if (!request || !spec || !behaviors.CanUseSpell(state, request->commandId) || spec->commandType != BattleCommandType::Magic ||
        spec->castTimeMs != state.castMs || static_cast<std::uint64_t>(spec->recastSeconds) * 1000U != state.recastMs ||
        request->commandId != state.spellId || request->commandType != BattleCommandType::Magic ||
        request->scriptName != spec->scriptName || spec->scriptName.empty() ||
        !request->validCasterHandle || !request->validTargetHandle ||
        request->validTargetHandle->actorId != targetActorId ||
        !find.IsValidTarget(*request->validCasterHandle, { TargetRelation::Self, TargetLife::Alive }) ||
        !find.IsValidTarget(*request->validTargetHandle, hostileAlive) ||
        state.poolId != request->validMobPoolId || state.battleNpcId != request->validMobBattleNpcId ||
        state.classId != request->validMobClassId || state.currentJob != request->validJob ||
        state.level != request->validLevel ||
        request->effectiveMpQuote != CalculateSpellCost(state.level, spec->mpCost) ||
        request->nominalTpQuote != spec->tpCost || state.mp < *request->effectiveMpQuote ||
        state.tp < spec->tpCost || MovedSinceSpellStart(state) || targetPosition == nullptr ||
        (spec->minRange > 0U &&
         BattleCommandRangeGap(state.actorId, state.position, targetActorId, *targetPosition) < spec->minRange) ||
        BattleCommandRangeGap(state.actorId, state.position, targetActorId, *targetPosition) > state.spellRange ||
        (state.spellRangeHeight != 0.0 && std::abs(targetPosition->y - state.position.y) > state.spellRangeHeight / 2.0))
    {
        AbandonCasterCast(state, sends);
        return false;
    }
    if (nowMillis < state.castStartMs + state.castMs)
    {
        return true;
    }
    if (ParalysisInterruptionChance(state.statusEffects) > 0.0 &&
        DolRandom01() < ParalysisInterruptionChance(state.statusEffects))
    {
        AbandonCasterCast(state, sends);
        return false;
    }

    auto affected = HostileSpellTargets(find, *spec, *request->validTargetHandle, state.position, positionOf(targetActorId));
    if (affected.empty())
    {
        AbandonCasterCast(state, sends);
        return false;
    }
    const bool                       darkSeal = state.statusEffects.HasActiveStatus(static_cast<std::uint32_t>(bahamut::StatusEffect::DarkSeal2), nowMillis);
    std::vector<MapLuaRuntimeStatus> outcomes;
    std::vector<DecoyConsumption>    spentDecoys;
    for (const auto target : affected)
    {
        if (!find.IsValidTarget(target, hostileAlive))
        {
            continue;
        }
        BattleCommandRequest targetRequest = *request;
        targetRequest.targetActorId        = target.actorId;
        BattleCommandDispatchStats stats;
        FillSkillDispatchStats(stats, *spec);
        const double configured = ActiveMapSettings().mobMagicDamageMult;
        stats.skillBasePotency  = static_cast<std::uint16_t>(std::min<double>(spec->basePotency * (configured >= 0.0 ? configured : 1.0), static_cast<double>(kMaxBattleAmount)));
        stats.sourceLevel       = state.level;
        if (darkSeal)
        {
            stats.skillAccuracyModifier += 50.0F;
        }
        if (const auto* player = sessions_.FindSessionByCharacterId(target.actorId);
            player != nullptr && player->character)
        {
            stats.targetLevel = std::max<std::uint16_t>(player->character->parameters.mainSkillLevel, 1U);
            stats.targetMp    = player->character->parameters.mp;
            stats.targetMpMax = player->character->parameters.mpMax;
            stats.targetTp    = player->character->parameters.tp;
            stats.targetHp    = player->character->parameters.hp;
            stats.targetHpMax = player->character->parameters.hpMax;
            FillMagicDispatchStats(stats, state, *player);
            FillCritDispatchStats(stats, state, *player, state.level, stats.targetLevel);
        }
        else if (const auto* mob = mobs_.Get(target.actorId))
        {
            stats.targetLevel = std::max<std::uint16_t>(mob->level, 1U);
            stats.targetMp    = mob->mp;
            stats.targetMpMax = mob->mpMax;
            stats.targetTp    = mob->tp;
            stats.targetHp    = mob->hp;
            stats.targetHpMax = mob->hpMax;
            FillMagicDispatchStats(stats, state, *mob);
            FillCritDispatchStats(stats, state, *mob, state.level, stats.targetLevel);
        }
        ApplyCombatStatModifiers(stats, sessions_, mobs_, state.actorId, target.actorId, targetRequest.commandType);
        const auto traits = commandAcquisition_.traitLevelIndex.CommandsUnlockedThrough(ClassIdFromValue(static_cast<std::uint8_t>(state.currentJob)), state.level);
        stats.sourceTraitIds.assign(traits.begin(), traits.end());
        const DecoyHold decoy  = DecoyMissStatusId(sessions_, state, target.actorId, targetRequest.commandType, &*spec, nowMillis);
        stats.targetForcedMiss = decoy.statusId != 0U;
        auto status            = luaRuntime_->FireMobBattleCommand(state, state.zoneId, {}, targetRequest, stats);
        if (RejectIncompleteMobCallback(*luaRuntime_, status))
        {
            ClearCasterCast(state, sends);
            return false;
        }
        if (status.Succeeded() && status.executed)
        {
            outcomes.push_back(status);
            if (decoy.statusId != 0U)
            {
                spentDecoys.push_back({ target.actorId, decoy });
            }
        }
    }
    if (outcomes.empty())
    {
        ClearCasterCast(state, sends);
        return false; // A missing/failed Lua owner never receives generic damage.
    }
    const auto removeConsumedStatus = [&](std::uint32_t id)
    {
        MapLuaRuntimeStatus status;
        status.characterId = state.actorId;
        status.zoneId      = state.zoneId;
        MapLuaRuntimeAction action;
        action.kind           = MapLuaRuntimeActionKind::StatusEffectRemove;
        action.actorId        = state.actorId;
        action.statusEffectId = id;
        MapRuntimeResult removed;
        static_cast<void>(ApplyLuaRuntimeAction(removed, status, action));
        sends.insert(sends.end(), std::make_move_iterator(removed.clientSends.begin()), std::make_move_iterator(removed.clientSends.end()));
    };
    // The execution copy receives Dark Seal for every affected target; the
    // native status slot is consumed once before publishing those outcomes.
    if (darkSeal)
    {
        removeConsumedStatus(static_cast<std::uint32_t>(bahamut::StatusEffect::DarkSeal2));
    }
    state.mp -= *request->effectiveMpQuote;
    state.tp                          = static_cast<std::uint16_t>(state.tp - spec->tpCost);
    state.spellReadyAt[state.spellId] = state.castStartMs + state.castMs + state.recastMs;
    static_cast<void>(AppendActorStateAtQuicklyForAll(sends, state.actorId));
    AppendNpcChantClear(sends, state.actorId, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
    std::vector<ActionResult>  rows;
    std::vector<std::uint32_t> knockedOut;
    for (auto& status : outcomes)
    {
        auto effects = status;
        std::erase_if(effects.runtimeActions, [](const MapLuaRuntimeAction& action)
                      {
                          return action.kind == MapLuaRuntimeActionKind::PushActionResult;
                      });
        MapRuntimeResult applied;
        if (!ApplyLuaRuntimeActions(applied, effects))
        {
            // Earlier outcomes already landed; a failed one ends the spell without a result.
            state.casting = false;
            state.castTarget.reset();
            state.activeSpellRequest.reset();
            return false;
        }
        sends.insert(sends.end(), std::make_move_iterator(applied.clientSends.begin()), std::make_move_iterator(applied.clientSends.end()));
        for (const auto& action : status.runtimeActions)
        {
            if (action.kind != MapLuaRuntimeActionKind::PushActionResult ||
                !find.FindSingleTarget(action.targetActorId, hostileAlive))
            {
                continue;
            }
            ActionResult row;
            row.targetActorId = action.targetActorId;
            row.amount        = action.actionAmount;
            row.hitNum        = 1U;
            if (action.actionWasCrit && action.actionAmount > 0U)
            {
                row.resolution = ActionResolution::Critical;
            }
            if (row.amount != 0U)
            {
                PopulateHitFields(row, ResolveDefenderMaxHp(mobs_, sessions_, row.targetActorId));
                if (const auto* player = sessions_.FindSessionByCharacterId(row.targetActorId))
                {
                    auto damage = DamagePlayer(
                        player->sessionId, state.actorId, row.amount, nowMillis, DamageActionType::Spell, false, MobHitDirectionOnPlayer(state, player));
                    row.amount = static_cast<std::uint16_t>(damage.postReactionDamage);
                    if (damage.knockedOut)
                    {
                        knockedOut.push_back(row.targetActorId);
                    }
                    sends.insert(sends.end(), std::make_move_iterator(damage.clientSends.begin()), std::make_move_iterator(damage.clientSends.end()));
                }
                else
                {
                    auto damage = DamageMob(row.targetActorId, state.actorId, row.amount, DamageActionType::Spell);
                    row.amount  = static_cast<std::uint16_t>(damage.postReactionDamage);
                    sends.insert(sends.end(), std::make_move_iterator(damage.clientSends.begin()), std::make_move_iterator(damage.clientSends.end()));
                }
                static_cast<void>(AppendActorStateAtQuicklyForAll(sends, row.targetActorId));
            }
            rows.push_back(row);
        }
    }
    auto wireRows = BuildHitFieldWireRows(rows, mobs_, sessions_);
    for (const std::uint32_t targetId : knockedOut)
    {
        wireRows.push_back(KnockoutRow(targetId));
    }
    auto result = SendBattleActionResult(observerSessionId, state.actorId, state.spellId, spec->animationId, std::span<const protocol::map::CommandResult>{ wireRows });
    if (result.Succeeded())
    {
        sends.insert(sends.end(), std::make_move_iterator(result.clientSends.begin()), std::make_move_iterator(result.clientSends.end()));
    }
    // Source onCommandFinish consumes Resonance only after an executed spell.
    if (state.statusEffects.HasActiveStatus(static_cast<std::uint32_t>(bahamut::StatusEffect::Resonance2), nowMillis))
    {
        removeConsumedStatus(static_cast<std::uint32_t>(bahamut::StatusEffect::Resonance2));
    }
    ConsumeDecoys(*this, sessions_, spentDecoys, sends);
    state.casting = false;
    state.castTarget.reset();
    state.activeSpellRequest.reset();
    return false;
}

bool MapRuntime::HasAffordableListSpell(const MobState& state) const
{
    const std::vector<std::uint32_t>* spells = mobSpellLists_.Find(state.spellListId);
    if (spells == nullptr)
    {
        return false;
    }
    for (const std::uint32_t commandId : *spells)
    {
        const std::optional<BattleCommandSpec> spec = battleCommandRegistry_.Lookup(commandId);
        if (spec.has_value() && spec->commandType == BattleCommandType::Magic &&
            CalculateSpellCost(state.level, spec->mpCost) <= state.mp)
        {
            return true;
        }
    }
    return false;
}

bool MapRuntime::TickCasterCast(
    MobState&                         state,
    const std::uint32_t               observerSessionId,
    const std::uint32_t               combatTargetSessionId,
    const std::uint32_t               combatTargetActorId,
    const double                      combatRangeGap,
    const std::uint64_t               nowMillis,
    std::vector<protocol::SubPacket>& sends)
{
    if (state.noCast || ControlPreventsCommand(state.statusEffects, BattleCommandType::Magic, nowMillis))
    {
        AbandonCasterCast(state, sends);
        return false;
    }
    if (MobBehaviors().CasterBehaviorFor(state) != nullptr || state.activeSpellRequest.has_value())
    {
        return TickSelectedThaumaturgeCast(state, observerSessionId, combatTargetActorId, nowMillis, sends);
    }
    if (!state.isCaster)
    {
        return false;
    }

    // An enemy casts from any seeded list at any level. An ally keeps the 1-50
    // band.
    const bool enemy         = IsMobEnemyToPlayer(state);
    const bool catalogCaster = state.spellListId != 0U;
    const bool enemyCatalog  = catalogCaster && enemy;
    if (state.spellListId != 0U &&
        (!catalogCaster || state.level == 0U || (!enemy && state.level > 50U)))
    {
        AbandonCasterCast(state, sends);
        return false;
    }

    std::uint32_t targetSessionId = combatTargetSessionId;
    std::uint32_t targetActorId   = combatTargetActorId;
    double        rangeGap        = combatRangeGap;
    TargetFilter  targetFilter{
        state.spellListId != 0U ? TargetRelation::Hostile : TargetRelation::Any,
        TargetLife::Alive
    };
    TargetFind find(sessions_, mobs_, state.actorId, nowMillis);
    const auto positionOf = [&](const std::uint32_t actorId) -> const CharacterPosition*
    {
        if (const auto* session = sessions_.FindSessionByCharacterId(actorId);
            session != nullptr && session->character.has_value())
        {
            return &session->character->position;
        }
        const auto* mob = mobs_.Get(actorId);
        return mob != nullptr ? &mob->position : nullptr;
    };
    const auto inSpellRange = [&](const std::uint32_t actorId, const BattleCommandSpec& spec)
    {
        const auto* position = positionOf(actorId);
        if (position == nullptr)
        {
            return false;
        }
        const double gap = BattleCommandRangeGap(state.actorId, state.position, actorId, *position);
        return (spec.minRange == 0U || gap >= spec.minRange) && gap <= spec.range &&
               std::abs(position->y - state.position.y) <= battle::HeightBand(spec.rangeHeight);
    };
    if (state.casting && state.spellListId != 0U)
    {
        const auto spec = MobSpellSpec(battleCommandRegistry_, state.spellId, enemy);
        if (spec && IsCasterSideSpell(*spec))
        {
            targetFilter.relation = TargetRelation::Friendly;
            if (state.castTarget)
            {
                targetActorId   = state.castTarget->actorId;
                targetSessionId = 0U;
            }
        }
    }
    if (state.casting && state.castTarget.has_value() &&
        (state.castTarget->actorId != targetActorId ||
         !find.IsValidTarget(*state.castTarget, targetFilter)))
    {
        AbandonCasterCast(state, sends);
        return false;
    }

    if (!state.casting)
    {
        if (nowMillis < state.nextCastMs || state.activeSkillRequest || state.activeBattleCommand.IsExecuting())
        {
            return false;
        }
        // An enemy list caster casts whenever a spell is ready. Its cooldown starts with the cast.
        if (!enemyCatalog)
        {
            state.nextCastMs = nowMillis + 8000U;
            if (MobDecisionDraw(state) >= 0.40)
            {
                return false;
            }
        }
    }
    if (state.spellListId != 0U && !state.casting)
    {
        state.spellId      = 0U;
        const auto* spells = mobSpellLists_.Find(state.spellListId);
        if (spells == nullptr || spells->empty())
        {
            return false;
        }
        std::vector<std::pair<std::uint32_t, ActorHandle>> eligible;
        for (const auto commandId : *spells)
        {
            const auto spec  = MobSpellSpec(battleCommandRegistry_, commandId, enemy);
            const auto ready = state.spellReadyAt.find(commandId);
            if (!IsMobBattleAction(commandId, IsMobEnemyToPlayer(state)) ||
                !spec.has_value() || spec->commandType != BattleCommandType::Magic ||
                spec->scriptName.empty() ||
                CalculateSpellCost(state.level, spec->mpCost) > state.mp ||
                (ready != state.spellReadyAt.end() && nowMillis < ready->second))
            {
                continue;
            }
            std::optional<ActorHandle> selectedTarget;
            const auto                 policy = ResolveBattleCommandTargetPolicy(*spec);
            if (policy == BattleCommandTargetPolicy::HostileAlive && inSpellRange(combatTargetActorId, *spec))
            {
                selectedTarget = find.FindSingleTarget(combatTargetActorId, targetFilter);
            }
            else if (IsCasterSideSpell(*spec) && spec->statusId != 0U)
            {
                // A friendly or self spell that applies a status is support and goes on
                // the caster, unless the status is already up.
                if (!state.statusEffects.HasActiveStatus(spec->statusId, nowMillis))
                {
                    selectedTarget = find.FindSingleTarget(state.actorId, { TargetRelation::Friendly, TargetLife::Alive });
                }
            }
            else if (policy == BattleCommandTargetPolicy::FriendlyAlive)
            {
                const TargetFilter friendlyAlive{ TargetRelation::Friendly, TargetLife::Alive };
                const MobState*    wounded = nullptr;
                for (const auto actorId : mobs_.MobIds())
                {
                    const auto* ally = mobs_.Get(actorId);
                    // heal/support selection requires strictly below 50% HP. An enemy
                    // heals itself or a member of its own claim group. A linked pack
                    // counts too: a streamed helper keeps its own singleton group.
                    const auto inLink = [](const MobState& mob)
                    {
                        return mob.linked || mob.linkCount > 0U;
                    };
                    const bool groupMate = ally != nullptr &&
                                           ((state.monsterGroupId != 0U && ally->monsterGroupId == state.monsterGroupId) ||
                                            (inLink(state) && inLink(*ally) && state.enmity.TopTarget().has_value() &&
                                             ally->enmity.TopTarget() == state.enmity.TopTarget()));
                    if (ally == nullptr || (enemyCatalog && actorId != state.actorId && !groupMate) || ally->hpMax == 0U ||
                        static_cast<std::uint64_t>(ally->hp) * 2U >= ally->hpMax ||
                        !inSpellRange(actorId, *spec))
                    {
                        continue;
                    }
                    const auto handle = find.FindSingleTarget(actorId, friendlyAlive);
                    if (!handle)
                    {
                        continue;
                    }
                    const std::uint64_t fraction = wounded != nullptr
                                                       ? static_cast<std::uint64_t>(ally->hp) * wounded->hpMax
                                                       : 0U;
                    const std::uint64_t previous = wounded != nullptr
                                                       ? static_cast<std::uint64_t>(wounded->hp) * ally->hpMax
                                                       : 0U;
                    if (wounded == nullptr || fraction < previous ||
                        (fraction == previous && actorId < wounded->actorId))
                    {
                        wounded        = ally;
                        selectedTarget = handle;
                    }
                }
            }
            if (!selectedTarget)
            {
                continue;
            }
            eligible.emplace_back(commandId, *selectedTarget);
        }
        if (!eligible.empty())
        {
            const auto [commandId, target] = eligible[std::min(eligible.size() - 1U, static_cast<std::size_t>(MobDecisionDraw(state) * eligible.size()))];
            const auto spec                = *MobSpellSpec(battleCommandRegistry_, commandId, enemy);
            targetActorId                  = target.actorId;
            targetSessionId                = target.kind == TargetKind::Player ? combatTargetSessionId : 0U;
            targetFilter.relation          = IsCasterSideSpell(spec) ? TargetRelation::Friendly : TargetRelation::Hostile;
            rangeGap                       = BattleCommandRangeGap(state.actorId, state.position, targetActorId, *positionOf(targetActorId));
            state.spellId                  = static_cast<std::uint16_t>(commandId);
            state.spellRange               = spec.range;
            state.castMs                   = spec.castTimeMs;
            state.recastMs                 = static_cast<std::uint64_t>(spec.recastSeconds) * 1000U;
            state.castType                 = spec.castType;
            state.spellDamage              = spec.basePotency;
        }
    }
    if (state.spellId == 0U || !IsMobBattleAction(state.spellId, IsMobEnemyToPlayer(state)))
    {
        AbandonCasterCast(state, sends);
        return false;
    }

    if (state.casting)
    {
        if (nowMillis >= state.castStartMs + state.castMs)
        {
            const std::optional<BattleCommandSpec> magicSpec = MobSpellSpec(battleCommandRegistry_, state.spellId, enemy);
            // The target may have left range while the spell charged. A list
            // spell rechecks the full range it was chosen with.
            if ((ParalysisInterruptionChance(state.statusEffects) > 0.0 &&
                 DolRandom01() < ParalysisInterruptionChance(state.statusEffects)) ||
                (targetFilter.relation == TargetRelation::Friendly || enemyCatalog
                     ? !magicSpec || !inSpellRange(targetActorId, *magicSpec)
                     : rangeGap > state.spellRange))
            {
                AbandonCasterCast(state, sends);
                return false;
            }
            AppendNpcChantClear(sends, state.actorId, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));

            const std::uint32_t completionAnimationId =
                magicSpec.has_value() && magicSpec->animationId != 0U ? magicSpec->animationId : kMagicAnimationIdStub;
            // Notorious and common spell output follow their own Battle
            // System Adjustment knobs; negative reads as 1.0.
            const MapSettings& settings = ActiveMapSettings();
            double             dmgMult  = state.isNotorious ? settings.nmMagicDamageMult : settings.mobMagicDamageMult;
            if (!(dmgMult >= 0.0))
            {
                dmgMult = 1.0;
            }
            double healMult = state.isNotorious ? settings.nmHealingMult : settings.mobHealingMult;
            if (!(healMult >= 0.0))
            {
                healMult = 1.0;
            }
            // Friendly spell results restore HP; support effects are applied by Lua.
            const bool          isHeal         = magicSpec.has_value() &&
                                                 ResolveBattleCommandTargetPolicy(*magicSpec) ==
                                                     BattleCommandTargetPolicy::FriendlyAlive;
            const double        outMult        = isHeal ? healMult : dmgMult;
            const bool          luaOwnsSpell   = magicSpec.has_value() &&
                                                 !magicSpec->scriptName.empty();
            bool                spellCompleted = !luaOwnsSpell;
            const std::uint16_t scriptPotency  = static_cast<std::uint16_t>(std::min<double>(
                static_cast<double>(state.spellDamage) * outMult, static_cast<double>(kMaxBattleAmount)));
            // Lua-owned spells must never fall back to generic HP damage when
            // the runtime is absent or the handler cannot produce an outcome.
            std::uint16_t amount            = luaOwnsSpell
                                                  ? 0U
                                                  : scriptPotency;
            bool          hpAbsorbRequested = false;
            bool          landedCritical    = false;
            // Decoy instance this dispatch spends; 0 when none applies.
            DecoyHold decoy;
            // An enemy's area spell also reaches the foes around its target,
            // gathered before any of them is hit, as the scripted caster's does.
            const std::vector<ActorHandle> areaTargets =
                enemyCatalog && !isHeal && luaOwnsSpell && magicSpec->aoeType != 0U && state.castTarget.has_value()
                    ? HostileSpellTargets(find, *magicSpec, *state.castTarget, state.position, positionOf(targetActorId))
                    : std::vector<ActorHandle>{};

            // One target's dispatch. An area spell repeats it for each foe it reaches.
            const auto fireAt = [&](const std::uint32_t actorId, DecoyHold& hold) -> MapLuaRuntimeStatus
            {
                BattleCommandRequest request;
                request.sourceActorId = state.actorId;
                request.targetActorId = actorId;
                request.commandType   = BattleCommandType::Magic;
                request.commandId     = state.spellId;
                request.queuedAt      = nowMillis;
                if (luaOwnsSpell)
                {
                    request.scriptName = magicSpec->scriptName;
                }

                BattleCommandDispatchStats dispatchStats;
                if (magicSpec.has_value())
                {
                    FillSkillDispatchStats(dispatchStats, *magicSpec);
                }
                dispatchStats.skillBasePotency  = scriptPotency;
                dispatchStats.sourceLevel       = std::max<std::uint16_t>(state.level, 1U);
                dispatchStats.sourceIsNotorious = state.isNotorious;
                if (const MapSession* targetSession =
                        sessions_.FindSessionByCharacterId(actorId);
                    targetSession != nullptr && targetSession->character.has_value())
                {
                    dispatchStats.targetMp          = targetSession->character->parameters.mp;
                    dispatchStats.targetMpMax       = targetSession->character->parameters.mpMax;
                    dispatchStats.targetTp          = targetSession->character->parameters.tp;
                    dispatchStats.targetHp          = targetSession->character->parameters.hp;
                    dispatchStats.targetHpMax       = targetSession->character->parameters.hpMax;
                    const std::uint16_t targetLevel = std::max<std::uint16_t>(
                        targetSession->character->parameters.mainSkillLevel, 1U);
                    dispatchStats.targetLevel = targetLevel;
                    FillMagicDispatchStats(dispatchStats, state, *targetSession);
                    FillCritDispatchStats(
                        dispatchStats, state, *targetSession, std::max<std::uint16_t>(state.level, 1U), targetLevel);
                }
                else if (const MobState* targetMob = mobs_.Get(actorId);
                         targetMob != nullptr)
                {
                    dispatchStats.targetMp          = targetMob->mp;
                    dispatchStats.targetMpMax       = targetMob->mpMax;
                    dispatchStats.targetTp          = targetMob->tp;
                    dispatchStats.targetHp          = targetMob->hp;
                    dispatchStats.targetHpMax       = targetMob->hpMax;
                    const std::uint16_t targetLevel = std::max<std::uint16_t>(
                        targetMob->level, 1U);
                    dispatchStats.targetLevel = targetLevel;
                    FillMagicDispatchStats(dispatchStats, state, *targetMob);
                    FillCritDispatchStats(
                        dispatchStats, state, *targetMob, std::max<std::uint16_t>(state.level, 1U), targetLevel);
                }
                ApplyCombatStatModifiers(
                    dispatchStats, sessions_, mobs_, state.actorId, actorId, request.commandType);

                if (state.currentJob != 0U && state.currentJob <= 255U && state.level != 0U)
                {
                    const auto traits = commandAcquisition_.traitLevelIndex.CommandsUnlockedThrough(
                        ClassIdFromValue(static_cast<std::uint8_t>(state.currentJob)), state.level);
                    dispatchStats.sourceTraitIds.assign(traits.begin(), traits.end());
                }
                hold = DecoyMissStatusId(
                    sessions_, state, actorId, request.commandType, magicSpec.has_value() ? &*magicSpec : nullptr, nowMillis);
                dispatchStats.targetForcedMiss = hold.statusId != 0U;
                return luaRuntime_->FireMobBattleCommand(state, 0, {}, request, dispatchStats);
            };

            if (luaRuntime_ != nullptr && (amount != 0U || luaOwnsSpell))
            {
                MapLuaRuntimeStatus luaStatus = fireAt(targetActorId, decoy);
                if (RejectIncompleteMobCallback(*luaRuntime_, luaStatus))
                {
                    state.casting = false;
                    state.castTarget.reset();
                    return false;
                }
                if (!(luaStatus.Succeeded() && luaStatus.executed))
                {
                    decoy = {};
                }
                if (luaStatus.Succeeded() && luaStatus.executed)
                {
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
                    spellCompleted = effectsApplied;
                    sends.insert(
                        sends.end(),
                        std::make_move_iterator(actionResult.clientSends.begin()),
                        std::make_move_iterator(actionResult.clientSends.end()));
                    if (luaOwnsSpell)
                    {
                        amount = 0U;
                    }
                    for (const MapLuaRuntimeAction& action : luaStatus.runtimeActions)
                    {
                        if (action.kind != MapLuaRuntimeActionKind::PushActionResult)
                        {
                            continue;
                        }
                        if (action.targetActorId == targetActorId)
                        {
                            amount         = action.actionAmount;
                            landedCritical = action.actionWasCrit && action.actionAmount > 0U;
                        }
                        else if (action.targetActorId == state.actorId && action.actionHpAbsorb)
                        {
                            hpAbsorbRequested = true;
                        }
                    }
                    if (!effectsApplied)
                    {
                        amount            = 0U;
                        hpAbsorbRequested = false;
                        landedCritical    = false;
                    }
                }
                else if (luaOwnsSpell)
                {
                    amount = 0U;
                }
            }

            std::vector<protocol::map::CommandResult> hitRows;
            if (amount != 0U)
            {
                // The battle log prints from the row's text id, so a damage
                // row takes the same hit text and effect the player path does.
                ActionResult hit;
                hit.targetActorId = targetActorId;
                hit.amount        = amount;
                hit.hitNum        = 1U;
                if (landedCritical)
                {
                    hit.resolution = ActionResolution::Critical;
                }
                if (!isHeal)
                {
                    PopulateHitFields(hit, ResolveDefenderMaxHp(mobs_, sessions_, targetActorId));
                }
                hitRows.push_back(ToWireCommandResult(hit));
            }
            else if (decoy.statusId != 0U)
            {
                // A forced miss shows the Miss row a normal miss omits here.
                ActionResult miss;
                miss.targetActorId = targetActorId;
                miss.hitNum        = 1U;
                PopulateHitFields(miss, ResolveDefenderMaxHp(mobs_, sessions_, targetActorId));
                hitRows.push_back(ToWireCommandResult(miss));
            }
            const std::size_t spellResultPosition = sends.size();

            std::uint32_t              actualDamage = 0U;
            std::uint32_t              resultDamage = 0U;
            std::vector<std::uint32_t> knockedOut;
            if (amount != 0U && targetSessionId != 0U && !isHeal)
            {
                MapPlayerDamageResult damageResult = DamagePlayer(
                    targetSessionId, state.actorId, amount, nowMillis, DamageActionType::Spell, false, MobHitDirectionOnPlayer(state, sessions_.GetSession(targetSessionId)));
                actualDamage = damageResult.actualDamageTaken;
                resultDamage = damageResult.postReactionDamage;
                if (damageResult.knockedOut)
                {
                    knockedOut.push_back(targetActorId);
                }
                for (protocol::SubPacket& packet : damageResult.clientSends)
                {
                    sends.push_back(std::move(packet));
                }
                static_cast<void>(
                    AppendActorStateAtQuicklyForAll(sends, targetActorId));
            }
            else if (amount != 0U && !isHeal)
            {
                MapMobDamageResult damageResult = DamageMob(
                    targetActorId, state.actorId, amount, DamageActionType::Spell);
                actualDamage = damageResult.actualDamageTaken;
                resultDamage = damageResult.postReactionDamage;
                for (protocol::SubPacket& packet : damageResult.clientSends)
                {
                    sends.push_back(std::move(packet));
                }
                static_cast<void>(
                    AppendActorStateAtQuicklyForAll(sends, targetActorId));
            }
            else if (amount != 0U)
            {
                if (mobs_.Get(targetActorId) != nullptr)
                {
                    MobState& ally = mobs_.GetOrCreate(targetActorId);
                    if (!ally.IsKO())
                    {
                        ally.SetHp(std::min<std::uint32_t>(
                            ally.HpMax(), ally.Hp() + amount));
                        static_cast<void>(
                            AppendActorStateAtQuicklyForAll(sends, targetActorId));
                    }
                }
            }
            if (!isHeal && !hitRows.empty())
            {
                // Keep the established hit text/effect; absorption is not a miss.
                hitRows.front().amount = static_cast<std::uint16_t>(resultDamage);
            }
            // The other foes each land their own row in the one result.
            if (spellCompleted && luaRuntime_ != nullptr)
            {
                for (const ActorHandle& other : areaTargets)
                {
                    DecoyHold hold;
                    if (other.actorId == targetActorId || !find.IsValidTarget(other, targetFilter))
                    {
                        continue;
                    }
                    const MapLuaRuntimeStatus status = fireAt(other.actorId, hold);
                    if (RejectIncompleteMobCallback(*luaRuntime_, status) || !(status.Succeeded() && status.executed))
                    {
                        continue;
                    }
                    MapLuaRuntimeStatus effects = status;
                    std::erase_if(effects.runtimeActions, [](const MapLuaRuntimeAction& action)
                                  {
                                      return action.kind == MapLuaRuntimeActionKind::PushActionResult;
                                  });
                    MapRuntimeResult applied;
                    if (!ApplyLuaRuntimeActions(applied, effects))
                    {
                        continue;
                    }
                    sends.insert(sends.end(), std::make_move_iterator(applied.clientSends.begin()), std::make_move_iterator(applied.clientSends.end()));
                    ActionResult row;
                    row.targetActorId = other.actorId;
                    row.hitNum        = 1U;
                    for (const MapLuaRuntimeAction& action : status.runtimeActions)
                    {
                        if (action.kind == MapLuaRuntimeActionKind::PushActionResult && action.targetActorId == other.actorId)
                        {
                            row.amount = action.actionAmount;
                            if (action.actionWasCrit && action.actionAmount > 0U)
                            {
                                row.resolution = ActionResolution::Critical;
                            }
                        }
                    }
                    if (row.amount == 0U && hold.statusId == 0U)
                    {
                        continue;
                    }
                    PopulateHitFields(row, ResolveDefenderMaxHp(mobs_, sessions_, other.actorId));
                    if (row.amount != 0U)
                    {
                        if (const auto* player = sessions_.FindSessionByCharacterId(other.actorId))
                        {
                            auto damage = DamagePlayer(
                                player->sessionId, state.actorId, row.amount, nowMillis, DamageActionType::Spell, false, MobHitDirectionOnPlayer(state, player));
                            row.amount = static_cast<std::uint16_t>(damage.postReactionDamage);
                            if (damage.knockedOut)
                            {
                                knockedOut.push_back(other.actorId);
                            }
                            sends.insert(sends.end(), std::make_move_iterator(damage.clientSends.begin()), std::make_move_iterator(damage.clientSends.end()));
                        }
                        else
                        {
                            auto damage = DamageMob(other.actorId, state.actorId, row.amount, DamageActionType::Spell);
                            row.amount  = static_cast<std::uint16_t>(damage.postReactionDamage);
                            sends.insert(sends.end(), std::make_move_iterator(damage.clientSends.begin()), std::make_move_iterator(damage.clientSends.end()));
                        }
                        static_cast<void>(AppendActorStateAtQuicklyForAll(sends, other.actorId));
                    }
                    hitRows.push_back(ToWireCommandResult(row));
                    if (hold.statusId != 0U)
                    {
                        ConsumeDecoys(*this, sessions_, { { other.actorId, hold } }, sends);
                    }
                }
            }
            for (const std::uint32_t targetId : knockedOut)
            {
                hitRows.push_back(KnockoutRow(targetId));
            }
            EventRuntimeResult spellResult = SendBattleActionResult(
                observerSessionId,
                state.actorId,
                state.spellId,
                completionAnimationId,
                std::span<const protocol::map::CommandResult>{ hitRows });
            if (spellResult.Succeeded())
            {
                sends.insert(sends.begin() + spellResultPosition,
                             std::make_move_iterator(spellResult.clientSends.begin()),
                             std::make_move_iterator(spellResult.clientSends.end()));
            }
            if (decoy.statusId != 0U)
            {
                ConsumeDecoys(*this, sessions_, { { targetActorId, decoy } }, sends);
            }

            if (hpAbsorbRequested && actualDamage > 0U)
            {
                const std::uint32_t missingHp =
                    state.hpMax - std::min(state.hp, state.hpMax);
                const std::uint32_t recovered = std::min(actualDamage, missingHp);
                if (recovered > 0U)
                {
                    state.SetHp(state.hp + recovered);
                    static_cast<void>(AppendActorStateAtQuicklyForAll(sends, state.actorId));
                }
            }

            state.casting = false;
            state.castTarget.reset();
            if (catalogCaster && spellCompleted && magicSpec.has_value())
            {
                const auto cost       = CalculateSpellCost(state.level, magicSpec->mpCost);
                const auto previousMp = state.mp;
                state.mp              = state.mp > cost ? state.mp - cost : 0U;
                if (state.mp != previousMp)
                {
                    static_cast<void>(AppendActorStateAtQuicklyForAll(sends, state.actorId));
                }
                state.spellReadyAt[state.spellId] = state.castStartMs + state.castMs + state.recastMs;
            }
            return false; // cast resolved this tick; movement may resume
        }

        return true; // mid-cast: hold position (magic suppresses movement)
    }

    if (rangeGap <= state.spellRange &&
        (!state.spellReadyAt.contains(state.spellId) || nowMillis >= state.spellReadyAt.at(state.spellId)))
    {
        AppendNpcCastStart(
            sends, state.actorId, targetActorId, state.spellId, state.castType, state.subStatMode, state.subStatGuard, BreakageByte(state.statusEffects));
        state.casting                     = true;
        state.castStartMs                 = nowMillis;
        state.castTarget                  = find.FindSingleTarget(targetActorId, targetFilter);
        state.spellReadyAt[state.spellId] = nowMillis + state.castMs + state.recastMs;
        if (enemyCatalog)
        {
            // 15 s between an enemy's list spells, none for a notorious
            // monster, and no skill for 8 s after a spell. No retail capture
            // shows mob spell cadence.
            if (!state.isNotorious)
            {
                state.nextCastMs = nowMillis + 15000U;
            }
            state.postSpellAbilityReadyAt = nowMillis + 8000U;
        }
        return true; // cast started this tick: suppress the movement step
    }

    return false;
}

namespace runtime_detail
{

inline constexpr std::uint16_t kCastBeginTextId = 30128U;

inline constexpr std::uint8_t kCastBeginParam = 1U;

} // namespace runtime_detail

using runtime_detail::kCastBeginParam;
using runtime_detail::kCastBeginTextId;

// Retail keeps the mode byte on chant packets (ifrit_fight.xiv seq 5682, 0x0144 chant 0xB0 mode 0x40).
void AppendNpcCastStart(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     casterActorId,
    std::uint32_t                     targetActorId,
    std::uint16_t                     spellId,
    std::uint8_t                      castType,
    std::uint8_t                      subStatMode,
    std::uint8_t                      subStatGuard,
    std::uint8_t                      breakage)
{
    protocol::map::ActorSubStat chant;
    chant.breakage = breakage;
    chant.chantId  = SpellCastChantId(castType);
    chant.mode     = subStatMode;
    chant.guard    = subStatGuard;
    std::optional<protocol::SubPacket> chantPacket =
        protocol::map::BuildSetActorSubStatPacket(casterActorId, chant);
    if (chantPacket.has_value())
    {
        sends.push_back(std::move(*chantPacket));
    }

    protocol::map::CommandResult row;
    row.targetId          = targetActorId;
    row.worldMasterTextId = kCastBeginTextId;
    row.param             = kCastBeginParam;
    row.hitNum            = 1U;
    std::optional<protocol::SubPacket> beginPacket =
        protocol::map::BuildCommandResultX01Packet(
            casterActorId,
            kCastBeginAnimBase | static_cast<std::uint32_t>(castType),
            spellId,
            row);
    if (beginPacket.has_value())
    {
        sends.push_back(std::move(*beginPacket));
    }
}

[[nodiscard]] std::uint32_t ResolveDefenderMaxHp(
    const MobRegistry&         mobs,
    const MapSessionContainer& sessions,
    std::uint32_t              targetActorId)
{
    if (const MobState* mob = mobs.Get(targetActorId); mob != nullptr)
    {
        return std::max<std::uint32_t>(mob->HpMax(), 1U);
    }
    if (const MapSession* targetSession = sessions.FindSessionByCharacterId(targetActorId);
        targetSession != nullptr && targetSession->character.has_value())
    {
        return std::max<std::uint32_t>(targetSession->character->parameters.hpMax, 1U);
    }
    return 1U;
}

// Static registry fields for the Lua action table. Missing specs
// keep the zero defaults so unregistered commands resolve generically.
void FillSkillDispatchStats(
    BattleCommandDispatchStats& stats,
    const BattleCommandSpec&    spec) noexcept
{
    stats.skillBasePotency      = spec.basePotency;
    stats.skillTpCost           = spec.tpCost;
    stats.skillMpCost           = spec.mpCost;
    stats.skillCastTimeMs       = spec.castTimeMs;
    stats.skillRecastSeconds    = spec.recastSeconds;
    stats.skillStatusId         = spec.statusId;
    stats.skillStatusDuration   = spec.statusDuration;
    stats.skillStatusChance     = spec.statusChance;
    stats.skillAccuracyModifier = spec.accuracyModifier;
    stats.skillAoeType          = spec.aoeType;
    stats.skillAoeRange         = spec.aoeRange;
    stats.skillAoeMinRange      = spec.aoeMinRange;
    stats.skillAoeConeAngle     = spec.aoeConeAngle;
    stats.skillAoeRotateAngle   = spec.aoeRotateAngle;
    stats.skillAoeTarget        = spec.aoeTarget;
    stats.skillCastType         = spec.castType;
    stats.skillNumHits          = spec.numHits;
    stats.skillPositionBonus    = NormalMobPositionMask(spec.positionBonus);
    stats.skillRangeWidth       = spec.rangeWidth;
    stats.skillComboStep        = spec.comboStep;
    stats.skillComboId1         = spec.comboId1;
    stats.skillComboId2         = spec.comboId2;
    stats.skillActionType       = spec.actionType;
    stats.skillActionProperty   = spec.actionProperty;
}

// Magic accuracy / potency inputs for resist tiers and magic damage.
void FillMagicDispatchStats(
    BattleCommandDispatchStats& stats,
    const BattleEntity&         source,
    const BattleEntity&         target) noexcept
{
    stats.sourceIntelligence        = source.intelligence;
    stats.sourceMagicAccuracy       = source.magicAccuracy;
    stats.targetMagicEvasion        = target.magicEvasion;
    stats.sourceAttackMagicPotency  = dynamic_cast<const MapSession*>(&source) != nullptr
                                          ? source.attackMagicPotencyBonus
                                          : source.attackMagicPotency;
    stats.sourceHealingMagicPotency = source.healingMagicPotency;
}

namespace runtime_detail
{

double MobDecisionDraw(MobState& state)
{
    return state.combatDecisionDraw ? state.combatDecisionDraw() : DolRandom01();
}

} // namespace runtime_detail

} // namespace bahamut::map
