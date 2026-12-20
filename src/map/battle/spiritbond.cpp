#include "spiritbond.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace bahamut::map
{
namespace
{

[[nodiscard]] double spiritbondLevelMultiplier(const int levelDiff) noexcept
{
    if (levelDiff < kSpiritbondMinLevelDiff)
    {
        return 0.0;
    }
    if (levelDiff < 0)
    {
        return 1.0 + (static_cast<double>(levelDiff) / 15.0);
    }
    return 1.0 + (static_cast<double>(std::min(levelDiff, 10)) / 50.0);
}

[[nodiscard]] std::uint8_t clampedRoll(const std::uint8_t roll) noexcept
{
    return static_cast<std::uint8_t>(std::clamp<std::uint16_t>(roll, 1, 100));
}

[[nodiscard]] std::uint8_t classicMateriaTier(
    const std::uint16_t itemLevel,
    const std::uint8_t  roll,
    const std::uint8_t  bonus) noexcept
{
    if (itemLevel >= 1 && itemLevel <= 30)
    {
        return 1;
    }
    if (itemLevel >= 31 && itemLevel <= 40)
    {
        const std::uint16_t tier2Chance =
            static_cast<std::uint16_t>(std::min<std::uint16_t>(100, static_cast<std::uint16_t>(50 + bonus)));
        return roll <= tier2Chance ? 2 : 1;
    }
    // Levels 41-50 and above 50 use this tier.
    const std::uint16_t tier4Chance =
        static_cast<std::uint16_t>(std::min<std::uint16_t>(100, static_cast<std::uint16_t>(33 + bonus)));
    if (roll <= tier4Chance)
    {
        return 4;
    }
    const std::uint16_t tier3Ceiling =
        static_cast<std::uint16_t>(std::min<std::uint16_t>(100, static_cast<std::uint16_t>(tier4Chance + 33)));
    if (roll <= tier3Ceiling)
    {
        return 3;
    }
    return 2;
}

[[nodiscard]] std::uint8_t traditionalMateriaTier(
    const std::uint16_t itemLevel,
    const std::uint8_t  roll,
    const std::uint8_t  bonus) noexcept
{
    if (itemLevel <= 19)
    {
        return 1;
    }
    if (itemLevel <= 30)
    {
        const std::uint16_t tier2Chance =
            static_cast<std::uint16_t>(std::min<std::uint16_t>(100, static_cast<std::uint16_t>(30 + bonus)));
        return roll <= tier2Chance ? 2 : 1;
    }
    if (itemLevel <= 40)
    {
        const std::uint16_t tier3Chance =
            static_cast<std::uint16_t>(std::min<std::uint16_t>(100, static_cast<std::uint16_t>(30 + bonus)));
        return roll <= tier3Chance ? 3 : 2;
    }
    if (itemLevel <= 49)
    {
        const std::uint16_t tier4Chance =
            static_cast<std::uint16_t>(std::min<std::uint16_t>(100, static_cast<std::uint16_t>(25 + bonus)));
        if (roll <= tier4Chance)
        {
            return 4;
        }
        const std::uint16_t tier3Ceiling = static_cast<std::uint16_t>(
            std::min<std::uint16_t>(100, static_cast<std::uint16_t>(tier4Chance + 50)));
        if (roll <= tier3Ceiling)
        {
            return 3;
        }
        return 2;
    }
    const std::uint16_t tier4Chance =
        static_cast<std::uint16_t>(std::min<std::uint16_t>(100, static_cast<std::uint16_t>(50 + bonus)));
    return roll <= tier4Chance ? 4 : 3;
}

} // namespace

std::uint32_t SpiritbondRequiredKills(const std::uint16_t itemLevel) noexcept
{
    double required = 20.0 + (static_cast<double>(itemLevel) * 2.0);
    if (itemLevel > 20)
    {
        required += std::pow(static_cast<double>(itemLevel - 20), 2.5) / 5.0;
    }
    return static_cast<std::uint32_t>(std::floor(required));
}

std::uint16_t SpiritbondGainForAction(
    const std::uint16_t itemLevel,
    const std::uint16_t actionLevel) noexcept
{
    const std::uint32_t required = SpiritbondRequiredKills(itemLevel);
    if (required == 0)
    {
        return 0;
    }
    const double baseGain = static_cast<double>(kSpiritbondMax) / static_cast<double>(required);
    const int    levelDiff =
        static_cast<int>(actionLevel) - static_cast<int>(itemLevel);
    const double gain = baseGain * spiritbondLevelMultiplier(levelDiff);
    if (gain <= 0.0)
    {
        return 0;
    }
    return static_cast<std::uint16_t>(std::floor(gain));
}

std::uint32_t GearWearLoss(
    const std::uint32_t maxDurability,
    const double        lossPercent) noexcept
{
    if (maxDurability == 0 || !(lossPercent > 0.0))
    {
        return 0;
    }
    const double loss = std::ceil(static_cast<double>(maxDurability) * (lossPercent / 100.0));
    return static_cast<std::uint32_t>(std::max(loss, 1.0));
}

std::uint8_t MateriaConversionTier(
    const std::uint16_t itemLevel,
    const bool          classicRates,
    const std::uint8_t  roll1to100,
    const std::uint8_t  tierBonus) noexcept
{
    if (itemLevel == 0)
    {
        return 0;
    }
    const std::uint8_t roll  = clampedRoll(roll1to100);
    const std::uint8_t bonus = static_cast<std::uint8_t>(std::min<std::uint16_t>(tierBonus, 100));
    if (classicRates)
    {
        return classicMateriaTier(itemLevel, roll, bonus);
    }
    return traditionalMateriaTier(itemLevel, roll, bonus);
}

} // namespace bahamut::map
