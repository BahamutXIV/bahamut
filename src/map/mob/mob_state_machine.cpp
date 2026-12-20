#include "mob/mob_state_machine.h"

#include <cmath>
#include <cstdint>

namespace bahamut::map
{
namespace
{

constexpr double        kTwoPi             = 6.283185307179586;
constexpr std::uint64_t kMobRoamIntervalMs = 5000U;

std::uint64_t mixSeed(std::uint64_t seed)
{
    seed ^= seed << 13U;
    seed ^= seed >> 7U;
    seed ^= seed << 17U;
    return seed;
}

} // namespace

std::uint64_t MobRoamStepIndex(std::uint64_t nowMillis) noexcept
{
    return nowMillis / kMobRoamIntervalMs;
}

namespace
{

constexpr std::uint64_t kMobRoamWaitMinMs = 15000U;
constexpr std::uint64_t kMobRoamWaitMaxMs = 35000U;

std::uint64_t drawMs(std::uint32_t actorId, std::uint64_t nowMillis, std::uint64_t minMs, std::uint64_t maxMs)
{
    const std::uint64_t mix = mixSeed((static_cast<std::uint64_t>(actorId) << 32U) ^ nowMillis ^ 0x9E3779B97F4A7C15ULL);
    return minMs + mix % (maxMs - minMs + 1U);
}

} // namespace

std::uint64_t MobRoamWaitMs(const std::uint32_t actorId, const std::uint64_t nowMillis) noexcept
{
    return drawMs(actorId, nowMillis, kMobRoamWaitMinMs, kMobRoamWaitMaxMs);
}

std::uint64_t MobFirstRoamWaitMs(const std::uint32_t actorId, const std::uint64_t nowMillis) noexcept
{
    return drawMs(actorId, nowMillis, 0U, kMobRoamWaitMaxMs);
}

bool MobStateMachine::Update(
    MobState&           state,
    const std::uint64_t nowMillis) const
{
    state.lastTickMillis = nowMillis;

    if (state.currentAIState == MobAIState::Dead)
    {
        return false;
    }

    if (state.enmity.TopTarget().has_value())
    {
        if (state.currentAIState == MobAIState::Idle ||
            state.currentAIState == MobAIState::Roam ||
            state.currentAIState == MobAIState::Returning)
        {
            state.roamDestination.reset();
            state.currentAIState = MobAIState::Aggro;
            return true;
        }
        if (state.currentAIState == MobAIState::Aggro)
        {
            state.roamDestination.reset();
            state.currentAIState = MobAIState::Engaged;
            return true;
        }
        return false;
    }

    if (state.currentAIState == MobAIState::Aggro || state.currentAIState == MobAIState::Engaged)
    {
        state.ResetLinkState();
        state.currentAIState = MobAIState::Idle;
        state.roamDestination.reset();
        state.activeBattleCommand.Cancel(nowMillis);
        return true;
    }

    if (state.currentAIState == MobAIState::Returning)
    {
        state.roamDestination.reset();
        return false;
    }

    const bool roamEligible =
        (state.currentAIState == MobAIState::Idle || state.currentAIState == MobAIState::Roam) && state.roamRadius > 0.0;

    if (!roamEligible)
    {
        state.roamDestination.reset();
        return false;
    }

    if (state.roamDestination.has_value())
    {
        state.currentAIState = MobAIState::Roam;
        return false;
    }

    if (nowMillis < state.nextRoamMillis)
    {
        return false;
    }

    const std::uint64_t roamStep = MobRoamStepIndex(nowMillis);
    if (state.roamSelectionStep.has_value() &&
        roamStep == *state.roamSelectionStep)
    {
        return false;
    }

    const std::uint64_t seedBase =
        static_cast<std::uint64_t>(state.actorId) ^ roamStep;

    const std::uint64_t angleMix = mixSeed(seedBase + 1U);
    const double        angleFraction =
        static_cast<double>(angleMix % 10000U) / 10000.0;
    const double angle = angleFraction * kTwoPi;

    const std::uint64_t radiusMix = mixSeed(angleMix);
    const double        radiusFraction =
        static_cast<double>(radiusMix % 10000U) / 10000.0;
    const double radius = radiusFraction * state.roamRadius;

    CharacterPosition destination = state.homePosition;
    destination.x += radius * std::cos(angle);
    destination.z += radius * std::sin(angle);

    state.roamDestination   = destination;
    state.roamSelectionStep = roamStep;
    state.currentAIState    = MobAIState::Roam;

    return true;
}

} // namespace bahamut::map
