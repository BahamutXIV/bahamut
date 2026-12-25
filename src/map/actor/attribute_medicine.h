#pragma once

#include "character_state.h"
#include "consumable_quality.h"
#include "data/enums/consumable_rules.h"

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <tuple>

namespace bahamut::map
{

// One bonus slot per family, indexed by family order.
static_assert(std::tuple_size_v<decltype(CharacterCore::attributeMedicineBonuses)> == kAttributeMedicineFamilies.size());

[[nodiscard]] constexpr const AttributeMedicineFamily* FindAttributeMedicineFamily(
    const std::uint32_t statusId) noexcept
{
    for (const auto& family : kAttributeMedicineFamilies)
    {
        if (family.statusId == statusId)
        {
            return &family;
        }
    }
    return nullptr;
}

struct AttributeMedicineAmounts
{
    std::uint32_t primary;
    std::uint32_t secondary;
};

[[nodiscard]] inline std::optional<AttributeMedicineAmounts> DecodeAttributeMedicineRow(
    const CharacterStatusEffect& row) noexcept
{
    const auto* family = FindAttributeMedicineFamily(row.statusId);
    if (family == nullptr)
    {
        return std::nullopt;
    }
    // The duration tells an HQ row, which also carries the HQ caps.
    const bool highQuality = row.duration == HqConsumableDuration(family->durationSeconds);
    if ((!highQuality && row.duration != family->durationSeconds) ||
        row.tick != 0U || row.tier != 1U ||
        row.extra < static_cast<std::uint64_t>(row.duration) * 1000U)
    {
        return std::nullopt;
    }
    const auto primary   = static_cast<std::uint32_t>(row.magnitude);
    const auto secondary = static_cast<std::uint32_t>(row.magnitude >> 32U);
    const auto percent   = highQuality ? kHqConsumableEffectPercent : 100U;
    if (primary > HqConsumableAmount(family->primaryCap, percent) ||
        secondary > HqConsumableAmount(family->secondaryCap, percent) ||
        (primary == 0U && secondary == 0U))
    {
        return std::nullopt;
    }
    return AttributeMedicineAmounts{ primary, secondary };
}

[[nodiscard]] inline bool SameAttributeMedicineRow(const CharacterStatusEffect& left, const CharacterStatusEffect& right) noexcept
{
    return left.statusId == right.statusId && left.duration == right.duration &&
           left.magnitude == right.magnitude && left.tick == right.tick &&
           left.tier == right.tier && left.extra == right.extra;
}

[[nodiscard]] inline bool AttributeMedicineRowIsActive(
    const CharacterStatusEffect& row, const std::uint64_t nowMillis) noexcept
{
    return DecodeAttributeMedicineRow(row).has_value() && nowMillis < row.extra;
}

[[nodiscard]] inline std::optional<CharacterStatusEffect> MakeAttributeMedicineRow(
    const std::uint32_t statusId, const AttributeMedicineAmounts amounts, const std::uint64_t nowMillis, const bool highQuality = false) noexcept
{
    const auto* family = FindAttributeMedicineFamily(statusId);
    if (family == nullptr)
    {
        return std::nullopt;
    }
    const auto duration       = highQuality ? HqConsumableDuration(family->durationSeconds) : family->durationSeconds;
    const auto durationMillis = static_cast<std::uint64_t>(duration) * 1000U;
    if (nowMillis > std::numeric_limits<std::uint64_t>::max() - durationMillis)
    {
        return std::nullopt;
    }
    CharacterStatusEffect row;
    row.statusId  = statusId;
    row.duration  = duration;
    row.magnitude = amounts.primary | (static_cast<std::uint64_t>(amounts.secondary) << 32U);
    row.tick      = 0U;
    row.tier      = 1U;
    row.extra     = nowMillis + durationMillis;
    return DecodeAttributeMedicineRow(row).has_value() ? std::optional(row) : std::nullopt;
}

[[nodiscard]] constexpr std::uint32_t AttributeMedicinePercentAmount(
    const std::uint16_t base, const std::uint32_t percent, const std::uint32_t cap) noexcept
{
    if (base == 0U || percent == 0U || cap == 0U)
    {
        return 0U;
    }
    const auto floored  = static_cast<std::uint64_t>(base) * percent / 100U;
    const auto positive = floored == 0U ? 1U : floored;
    return static_cast<std::uint32_t>(positive < cap ? positive : cap);
}

} // namespace bahamut::map
