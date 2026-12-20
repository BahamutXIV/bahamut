#pragma once

#include "data/enums/action.h"
#include "data/enums/modifier.h"
#include <algorithm>
#include <cstdint>

namespace bahamut::map
{

// Accepted Raise revives in place with HP restored, MP and TP kept, incoming mob enmity
// cleared, and the raise animation. Return restores HP and MP and keeps TP.
// The penalty plan below selects the Weakness/Brink of Death aftermath.
inline constexpr std::uint32_t kRaiseAnimationId             = 0x01000066U;
inline constexpr std::uint32_t kRaiseWeaknessDurationSeconds = 180U;

// Retail evidence gives no expiry deadline. Zero disables the hook.
inline constexpr std::uint64_t kConfirmationOfferTimeoutMillis = 0U;

// KO and Return each wear equipped gear by five percent of catalog maximum.
inline constexpr std::uint32_t kKoDurabilityLossPercent = 5U;

[[nodiscard]] inline constexpr std::uint32_t RevivalDurabilityLoss(
    const std::uint32_t maxDurability,
    const std::uint16_t level,
    const std::int32_t  reducedDurabilityLoss = 0) noexcept
{
    if (maxDurability == 0U || level < 10U || reducedDurabilityLoss >= 100)
    {
        return 0U;
    }
    const std::uint64_t denominator = level < 20U ? 20000U : 10000U;
    // A loss cannot consume more than the item's full condition.
    const std::uint64_t reduction = std::min<std::uint64_t>(
        static_cast<std::uint64_t>(100LL - static_cast<std::int64_t>(reducedDurabilityLoss)),
        denominator / kKoDurabilityLossPercent);
    const std::uint64_t numerator = static_cast<std::uint64_t>(maxDurability) *
                                    kKoDurabilityLossPercent * reduction;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(
        (numerator + denominator - 1U) / denominator,
        maxDurability));
}

enum class RaisePenaltyStatus : std::uint8_t
{
    None         = 0,
    Weakness     = 1,
    BrinkOfDeath = 2,
};

struct RaisePenaltyPlan
{
    bool               removeWeakness     = false;
    bool               removeBrinkOfDeath = false;
    RaisePenaltyStatus status             = RaisePenaltyStatus::None;
    std::uint32_t      durationSeconds    = 0U;
};

[[nodiscard]] inline RaisePenaltyPlan GetRaisePenaltyPlan(
    const bool          suppressPenalty,
    const bool          hasWeakness,
    const bool          hasBrinkOfDeath,
    const std::uint16_t targetLevel,
    const bool          halvesWeaknessAtLevelTen) noexcept
{
    if (suppressPenalty)
    {
        return RaisePenaltyPlan{
            hasWeakness, hasBrinkOfDeath, RaisePenaltyStatus::None, 0U
        };
    }

    std::uint32_t duration = kRaiseWeaknessDurationSeconds;
    if (targetLevel <= 10U && halvesWeaknessAtLevelTen)
    {
        duration = std::max<std::uint32_t>(1U, duration / 2U);
    }

    if (hasBrinkOfDeath)
    {
        return RaisePenaltyPlan{ false, false, RaisePenaltyStatus::BrinkOfDeath, duration };
    }

    if (hasWeakness)
    {
        return RaisePenaltyPlan{ true, false, RaisePenaltyStatus::BrinkOfDeath, duration };
    }

    return RaisePenaltyPlan{ false, false, RaisePenaltyStatus::Weakness, duration };
}

} // namespace bahamut::map
