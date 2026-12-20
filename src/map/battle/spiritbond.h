#pragma once

#include <cstdint>

namespace bahamut::map
{

// Spiritbond is stored from 0 to 10000.
inline constexpr std::uint16_t kSpiritbondMax = 10000;
// Trivial targets below this level difference grant no spiritbond.
inline constexpr int kSpiritbondMinLevelDiff = -15;

// Kills of even-level targets needed to bond an item of this level.
// floor(20 + 2 * itemLevel + extra), where items above 20 add
// pow(itemLevel - 20, 2.5) / 5.
[[nodiscard]] std::uint32_t SpiritbondRequiredKills(std::uint16_t itemLevel) noexcept;

// Bond gained for one action (kill, craft, or gather) at the given level.
// Returns 0 when the target is too weak to grant bond. Caller applies the
// IncreasedSpiritbondGain modifier and the main-hand inhibit; those read
// live status state and do not belong in the curve.
[[nodiscard]] std::uint16_t SpiritbondGainForAction(
    std::uint16_t itemLevel,
    std::uint16_t actionLevel) noexcept;

// Durability points lost for one wear event.
// max(1, ceil(maxDurability * lossPercent / 100)). Returns 0 when
// the rate is not positive or the item has no durability track.
[[nodiscard]] std::uint32_t GearWearLoss(
    std::uint32_t maxDurability,
    double        lossPercent) noexcept;

// Materia tier produced by converting a fully bonded item.
// Classic selects the retail-accurate ladder; otherwise the traditional
// custom ladder applies. roll is 1-100 (clamped); tierBonus is additional
// percentage points toward the highest tier (clamped to 0-100).
// Returns 0 for an invalid item level.
[[nodiscard]] std::uint8_t MateriaConversionTier(
    std::uint16_t itemLevel,
    bool          classicRates,
    std::uint8_t  roll1to100,
    std::uint8_t  tierBonus) noexcept;

} // namespace bahamut::map
