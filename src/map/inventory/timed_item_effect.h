#pragma once

#include "data/enums/status_effect.h"

#include <array>
#include <cstdint>

namespace bahamut::map
{

// An item whose use applies a wall-clock status. bonusCap is the bonus EXP a
// company manual can add before it ends, and zero for the Sanction scroll.
struct TimedItemEffect
{
    std::uint32_t itemId;
    std::uint32_t statusId;
    std::uint32_t bonusCap;
    std::uint32_t durationSeconds;
    std::uint32_t recastSeconds;
};

// Cap, duration and recast are client item data, and the statuses are client
// status rows (xivl-client-data:docs/item-equipment-columns.md rows itemData.53
// and itemData.59, derived/status_names.csv rows 223198, 223199 and 223992).
// Matching the scroll to Sanction by name and description is an inference.
inline constexpr std::array<TimedItemEffect, 5> kTimedItemEffects{ {
    { 3020504U, static_cast<std::uint32_t>(bahamut::StatusEffect::CraftersGrace), 9000U, 10800U, 5U },
    { 3020505U, static_cast<std::uint32_t>(bahamut::StatusEffect::GatherersGrace), 9000U, 10800U, 5U },
    { 3020506U, static_cast<std::uint32_t>(bahamut::StatusEffect::Sanction), 0U, 10800U, 5400U },
    { 3020509U, static_cast<std::uint32_t>(bahamut::StatusEffect::CraftersGrace), 4000U, 10800U, 5U },
    { 3020510U, static_cast<std::uint32_t>(bahamut::StatusEffect::GatherersGrace), 4000U, 10800U, 5U },
} };

// The client multiplier is 1.5 on synthesis or gathering EXP.
inline constexpr std::uint32_t kManualExperiencePercent = 50U;

// Statuses an item use saves, so a pending item-use reload owns their rows.
inline constexpr std::array<std::uint32_t, 4> kItemUseStatusIds{
    static_cast<std::uint32_t>(bahamut::StatusEffect::WellFed),
    static_cast<std::uint32_t>(bahamut::StatusEffect::CraftersGrace),
    static_cast<std::uint32_t>(bahamut::StatusEffect::GatherersGrace),
    static_cast<std::uint32_t>(bahamut::StatusEffect::Sanction),
};

[[nodiscard]] constexpr const TimedItemEffect* FindTimedItemEffect(const std::uint32_t itemId) noexcept
{
    for (const auto& effect : kTimedItemEffects)
    {
        if (effect.itemId == itemId)
        {
            return &effect;
        }
    }
    return nullptr;
}

} // namespace bahamut::map
