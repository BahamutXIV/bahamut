#pragma once

#include "data/enums/consumable_rules.h"

#include <cstdint>

namespace bahamut::map
{

// Marks an HQ Well Fed row, so a stat rebuild applies the item's HQ multiplier again.
inline constexpr std::uint8_t kHqWellFedTier = 2U;

[[nodiscard]] constexpr bool IsHighQualityConsumable(const std::uint8_t quality) noexcept
{
    return quality > 1U;
}

[[nodiscard]] constexpr std::uint32_t HqConsumableEffectPercent(const std::uint32_t itemId) noexcept
{
    for (const auto& entry : kHqConsumableEffectOverrides)
    {
        if (entry.itemId == itemId)
        {
            return entry.percent;
        }
    }
    return kHqConsumableEffectPercent;
}

// The client's item-detail rounding: an HQ value or cap rounds away from zero.
[[nodiscard]] constexpr std::uint32_t HqConsumableAmount(const std::uint32_t amount, const std::uint32_t percent) noexcept
{
    return static_cast<std::uint32_t>((static_cast<std::uint64_t>(amount) * percent + 99U) / 100U);
}

[[nodiscard]] constexpr std::uint32_t HqConsumableDuration(const std::uint32_t seconds) noexcept
{
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(seconds) * kHqConsumableDurationPercent / 100U);
}

} // namespace bahamut::map
