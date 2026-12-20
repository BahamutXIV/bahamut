#pragma once

#include "battle_command_request.h"
#include "map_constants.h"

#include <algorithm>
#include <cstdint>

namespace bahamut::map
{

enum class BattleCommandState : std::uint8_t
{
    Idle      = 0,
    Casting   = 1,
    Animating = 2,
    Recasting = 3,
};

enum class BattleCommandQueueResult : std::uint8_t
{
    Accepted = 0,
    Rejected = 1,
};

// Transition events are reported independently of final state, so a single
// large tick crossing Casting->Animating->Recasting->Idle still
// reports cast completion and action resolution exactly once.
struct BattleCommandTransitions
{
    bool castCompleted = false;
    bool actionDue     = false;
    bool recastBegan   = false;
    bool recastEnded   = false;

    [[nodiscard]] bool Any() const noexcept
    {
        return castCompleted || actionDue || recastBegan || recastEnded;
    }
};

// Force-cast uses a nonzero direct override, otherwise a nonzero multiplier.
// There is no additive stage.
[[nodiscard]] inline std::uint64_t ApplyForceCast(
    std::uint64_t baseCastMs, std::uint32_t overrideMs, double mult) noexcept
{
    if (overrideMs != 0U)
    {
        return overrideMs;
    }
    if (mult != 0.0)
    {
        return static_cast<std::uint64_t>(
            static_cast<double>(baseCastMs) * mult + 0.5);
    }
    return baseCastMs;
}

class BattleCommandStateMachine
{
public:
    BattleCommandStateMachine() = default;

    [[nodiscard]] BattleCommandQueueResult QueueWithTimings(
        const BattleCommandRequest& request, std::uint64_t nowMillis, std::uint64_t castMs, std::uint64_t animateMs, std::uint64_t recastMs) noexcept;

    // Player input readiness follows execution, not the presentation phase.
    // QueueWithTimings admits only from Idle.
    [[nodiscard]] BattleCommandQueueResult QueuePlayerCommandWithTimings(
        const BattleCommandRequest& request, std::uint64_t nowMillis, std::uint64_t castMs, std::uint64_t animateMs, std::uint64_t recastMs) noexcept;

    [[nodiscard]] bool IsExecuting() const noexcept
    {
        return executionActive_ || resolvingEpoch_ != 0U;
    }

    // Player Ability, Magic and Weaponskill results stay apart until this
    // time. Cancellation does not clear it, because only a result sets it.
    void HoldResultFloor(std::uint64_t untilMillis) noexcept
    {
        resultFloorUntil_ = std::max(resultFloorUntil_, untilMillis);
    }

    [[nodiscard]] bool InResultFloor(std::uint64_t nowMillis) const noexcept
    {
        return nowMillis < resultFloorUntil_;
    }

    // Auto-attack waits while the caster's model still plays a command result.
    void HoldAutoAttack(std::uint64_t untilMillis) noexcept
    {
        autoAttackHoldUntil_ = std::max(autoAttackHoldUntil_, untilMillis);
    }

    [[nodiscard]] bool AutoAttackHeld(std::uint64_t nowMillis) const noexcept
    {
        return nowMillis < autoAttackHoldUntil_;
    }

    [[nodiscard]] std::uint64_t ExecutionEpoch() const noexcept
    {
        return executionEpoch_;
    }

    [[nodiscard]] bool BeginResolution(std::uint64_t epoch) noexcept;
    void               EndResolution(std::uint64_t epoch) noexcept;

    [[nodiscard]] bool                                      ReplacePendingPlayerCommand(PendingPlayerBattleCommand input);
    [[nodiscard]] std::optional<PendingPlayerBattleCommand> TakePendingPlayerCommand();

    void ClearPendingPlayerCommand() noexcept
    {
        pendingPlayerCommand_.reset();
    }

    [[nodiscard]] bool HasPendingPlayerCommand() const noexcept
    {
        return pendingPlayerCommand_.has_value();
    }

    [[nodiscard]] bool BeginPendingDrain() noexcept;

    void EndPendingDrain() noexcept
    {
        pendingDrainInProgress_ = false;
    }

    void Cancel(std::uint64_t nowMillis) noexcept;
    void Interrupt(std::uint64_t nowMillis) noexcept;

    // Delay resolution until the 0x7C weapon-draw animation releases the model.
    void SetWeaponDrawReadyAt(std::uint64_t readyAtMs) noexcept
    {
        weaponDrawReadyAtMs_ = readyAtMs;
    }

    bool                     Update(std::uint64_t nowMillis) noexcept;
    BattleCommandTransitions UpdateWithTransitions(std::uint64_t nowMillis) noexcept;

    // Resolves Animating into Recasting without cascading to Idle.
    bool ResolveAnimatingImmediately(std::uint64_t nowMillis) noexcept;

    [[nodiscard]] BattleCommandState CurrentState() const noexcept
    {
        return state_;
    }

    [[nodiscard]] const BattleCommandRequest& CurrentRequest() const noexcept
    {
        return request_;
    }

    [[nodiscard]] bool IsBusy() const noexcept
    {
        return state_ != BattleCommandState::Idle;
    }

    [[nodiscard]] std::uint64_t CastStartedAt() const noexcept
    {
        return castStartedAt_;
    }

    [[nodiscard]] std::uint64_t CastDurationMs() const noexcept;

    [[nodiscard]] std::uint64_t LastAttackAt() const noexcept
    {
        return lastAttackAt_;
    }

    void MarkAttacked(std::uint64_t nowMillis) noexcept
    {
        lastAttackAt_ = nowMillis;
    }

    void MarkAutoAttacked(std::uint64_t nowMillis, std::uint64_t delayMillis) noexcept
    {
        // Keep only the combat tick's polling lag; a swing held back longer
        // restarts the delay, or the next swing would land in the same round.
        const std::uint64_t elapsed = nowMillis >= lastAttackAt_ ? nowMillis - lastAttackAt_ : 0U;
        const std::uint64_t carry   = std::min(delayMillis, static_cast<std::uint64_t>(kCombatTickInterval.count()));
        if (delayMillis != 0U && elapsed >= delayMillis && elapsed - delayMillis < carry)
        {
            lastAttackAt_ += delayMillis;
            return;
        }
        lastAttackAt_ = nowMillis;
    }

private:
    [[nodiscard]] BattleCommandQueueResult StartCommand(
        const BattleCommandRequest& request, std::uint64_t nowMillis, std::uint64_t castMs, std::uint64_t animateMs, std::uint64_t recastMs) noexcept;

    bool                                      executionActive_        = false;
    std::uint64_t                             executionEpoch_         = 0;
    std::uint64_t                             resolvingEpoch_         = 0;
    bool                                      pendingDrainInProgress_ = false;
    std::optional<PendingPlayerBattleCommand> pendingPlayerCommand_;
    BattleCommandState                        state_ = BattleCommandState::Idle;
    BattleCommandRequest                      request_{};
    std::uint64_t                             castStartedAt_       = 0;
    std::uint64_t                             animateStartedAt_    = 0;
    std::uint64_t                             recastUntil_         = 0;
    std::uint64_t                             lastAttackAt_        = 0;
    std::uint64_t                             resultFloorUntil_    = 0;
    std::uint64_t                             autoAttackHoldUntil_ = 0;
    // Cast duration is per command. Animate and recast durations are fixed per
    // command type; the catalog animation_duration is unread.
    std::uint64_t castDurationMs_    = 0;
    std::uint64_t animateDurationMs_ = 0;
    std::uint64_t recastDurationMs_  = 0;
    // Weapon-draw presentation deadline. Zero disables the gate.
    std::uint64_t weaponDrawReadyAtMs_ = 0;
};

} // namespace bahamut::map
