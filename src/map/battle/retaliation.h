#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bahamut::map
{

// Candidate defender-retaliation calculations. Runtime calls these from
// landed auto-attack ticks; action-type and positioning gates are not modeled.
inline constexpr std::uint32_t kRetaliationDamageCap = 9999U;

// A Vengeance counter is a row in the attacker's own result,
// targeting the holder with this text and effect. No capture shows a spikes
// or counter row, so those retaliations borrow the same shape.
inline constexpr std::uint16_t kVengeanceCounterTextId   = 30379U;
inline constexpr std::uint32_t kVengeanceCounterEffectId = 0x48000200U;

[[nodiscard]] inline std::uint32_t CalculateSpikesDamage(
    const std::int32_t spikes,
    const std::int32_t spikesPotency) noexcept
{
    const std::int64_t total =
        static_cast<std::int64_t>(std::max(spikes, 0)) +
        static_cast<std::int64_t>(std::max(spikesPotency, 0));
    if (total <= 0)
    {
        return 0U;
    }
    return static_cast<std::uint32_t>(std::min<std::int64_t>(total, kRetaliationDamageCap));
}

[[nodiscard]] inline std::uint32_t CalculateCounterDamage(
    const std::int32_t defenderDamage,
    const std::int32_t defenderAttack) noexcept
{
    const double total =
        static_cast<double>(std::max(defenderDamage, 0)) +
        static_cast<double>(std::max(defenderAttack, 0)) * 0.25;
    return static_cast<std::uint32_t>(
        std::min<double>(std::max(1.0, total), static_cast<double>(kRetaliationDamageCap)));
}

[[nodiscard]] inline double ClampCounterChance(const std::int32_t counterChance) noexcept
{
    return std::clamp(static_cast<double>(counterChance), 0.0, 100.0);
}

} // namespace bahamut::map
