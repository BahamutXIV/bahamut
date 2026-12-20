#include "battle_command_state_machine.h"

#include <algorithm>
#include <utility>

namespace bahamut::map
{

BattleCommandQueueResult BattleCommandStateMachine::QueueWithTimings(
    const BattleCommandRequest& request, std::uint64_t nowMillis, std::uint64_t castMs, std::uint64_t animateMs, std::uint64_t recastMs) noexcept
{
    if (state_ != BattleCommandState::Idle)
    {
        return BattleCommandQueueResult::Rejected;
    }

    return StartCommand(request, nowMillis, castMs, animateMs, recastMs);
}

BattleCommandQueueResult BattleCommandStateMachine::QueuePlayerCommandWithTimings(
    const BattleCommandRequest& request, std::uint64_t nowMillis, std::uint64_t castMs, std::uint64_t animateMs, std::uint64_t recastMs) noexcept
{
    if (IsExecuting() ||
        (request.commandType != BattleCommandType::Ability &&
         request.commandType != BattleCommandType::Magic &&
         request.commandType != BattleCommandType::WeaponSkill))
    {
        return BattleCommandQueueResult::Rejected;
    }
    ClearPendingPlayerCommand();
    return StartCommand(request, nowMillis, castMs, animateMs, recastMs);
}

BattleCommandQueueResult BattleCommandStateMachine::StartCommand(
    const BattleCommandRequest& request, std::uint64_t nowMillis, std::uint64_t castMs, std::uint64_t animateMs, std::uint64_t recastMs) noexcept
{
    ++executionEpoch_;
    executionActive_  = true;
    request_          = request;
    castStartedAt_    = nowMillis;
    animateStartedAt_ = 0;
    recastUntil_      = 0;

    castDurationMs_    = castMs;
    animateDurationMs_ = animateMs;
    recastDurationMs_  = recastMs;
    if (castDurationMs_ > 0)
    {
        state_ = BattleCommandState::Casting;
    }
    else
    {
        state_            = BattleCommandState::Animating;
        animateStartedAt_ = nowMillis;
    }
    return BattleCommandQueueResult::Accepted;
}

bool BattleCommandStateMachine::BeginResolution(std::uint64_t epoch) noexcept
{
    if (!executionActive_ || executionEpoch_ != epoch || resolvingEpoch_ != 0U)
    {
        return false;
    }
    resolvingEpoch_ = epoch;
    return true;
}

void BattleCommandStateMachine::EndResolution(std::uint64_t epoch) noexcept
{
    if (resolvingEpoch_ != epoch)
    {
        return;
    }
    resolvingEpoch_ = 0U;
    if (executionEpoch_ == epoch)
    {
        executionActive_ = false;
    }
}

bool BattleCommandStateMachine::ReplacePendingPlayerCommand(PendingPlayerBattleCommand input)
{
    // Admission buffers during execution and during the result floor, when
    // the machine is already idle.
    if (input.commandType != BattleCommandType::Ability &&
        input.commandType != BattleCommandType::Magic &&
        input.commandType != BattleCommandType::WeaponSkill)
    {
        return false;
    }
    pendingPlayerCommand_ = std::move(input);
    return true;
}

std::optional<PendingPlayerBattleCommand> BattleCommandStateMachine::TakePendingPlayerCommand()
{
    auto input = std::move(pendingPlayerCommand_);
    pendingPlayerCommand_.reset();
    return input;
}

bool BattleCommandStateMachine::BeginPendingDrain() noexcept
{
    if (IsExecuting() || pendingDrainInProgress_ || !HasPendingPlayerCommand())
    {
        return false;
    }
    pendingDrainInProgress_ = true;
    return true;
}

void BattleCommandStateMachine::Cancel(std::uint64_t /*nowMillis*/) noexcept
{
    // Keep an outer resolver/drain guarded until its owner returns, even if
    // a callback cancels this epoch. Cancellation always drops its input.
    ++executionEpoch_;
    executionActive_ = false;
    ClearPendingPlayerCommand();
    state_               = BattleCommandState::Idle;
    request_             = {};
    castStartedAt_       = 0;
    animateStartedAt_    = 0;
    recastUntil_         = 0;
    castDurationMs_      = 0;
    animateDurationMs_   = 0;
    recastDurationMs_    = 0;
    weaponDrawReadyAtMs_ = 0;
}

void BattleCommandStateMachine::Interrupt(std::uint64_t nowMillis) noexcept
{
    Cancel(nowMillis);
}

std::uint64_t BattleCommandStateMachine::CastDurationMs() const noexcept
{
    return castDurationMs_;
}

bool BattleCommandStateMachine::ResolveAnimatingImmediately(std::uint64_t nowMillis) noexcept
{
    if (state_ != BattleCommandState::Animating)
    {
        return false;
    }

    // Fast-forwarding past the animation would also jump the weapon-draw gate and land the
    // result inside the draw, where the client drops its animation. Leave it for the
    // first tick after the draw instead.
    if (weaponDrawReadyAtMs_ != 0U && nowMillis < weaponDrawReadyAtMs_)
    {
        if (weaponDrawReadyAtMs_ > animateStartedAt_)
        {
            animateDurationMs_ = std::min(animateDurationMs_, weaponDrawReadyAtMs_ - animateStartedAt_);
        }
        return false;
    }

    const auto animateEnd = animateStartedAt_ + animateDurationMs_;
    return Update(std::max(nowMillis, animateEnd));
}

bool BattleCommandStateMachine::Update(std::uint64_t nowMillis) noexcept
{
    return UpdateWithTransitions(nowMillis).Any();
}

BattleCommandTransitions BattleCommandStateMachine::UpdateWithTransitions(
    std::uint64_t nowMillis) noexcept
{
    BattleCommandTransitions transitions;

    // Hold every transition until the weapon-draw presentation completes so
    // the result packet never lands inside the draw window.
    if (weaponDrawReadyAtMs_ != 0U && nowMillis < weaponDrawReadyAtMs_)
    {
        return transitions;
    }

    if (state_ == BattleCommandState::Casting)
    {
        const auto castEnd = castStartedAt_ + castDurationMs_;
        if (nowMillis >= castEnd)
        {
            state_                    = BattleCommandState::Animating;
            animateStartedAt_         = castEnd;
            transitions.castCompleted = true;
        }
    }

    if (state_ == BattleCommandState::Animating)
    {
        const auto animateEnd = animateStartedAt_ + animateDurationMs_;
        if (nowMillis >= animateEnd)
        {
            // Action resolution becomes due as Animating is left, even if the
            // same tick cascades through Recasting to Idle.
            transitions.actionDue = true;
            if (recastDurationMs_ > 0)
            {
                state_                  = BattleCommandState::Recasting;
                recastUntil_            = animateEnd + recastDurationMs_;
                transitions.recastBegan = true;
            }
            else
            {
                state_                  = BattleCommandState::Idle;
                request_                = {};
                transitions.recastEnded = true;
            }
        }
    }

    if (state_ == BattleCommandState::Recasting)
    {
        if (nowMillis >= recastUntil_)
        {
            state_                  = BattleCommandState::Idle;
            request_                = {};
            transitions.recastEnded = true;
        }
    }

    return transitions;
}

} // namespace bahamut::map
