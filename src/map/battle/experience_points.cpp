#include "experience_points.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace bahamut::map
{
namespace
{

using ExperienceValueRow = std::array<std::uint16_t, 10>;

// Normalized difficulty values for level brackets 1-5 through 46-50.
// Rows run from mob level difference +15 through -19; lower differences award zero.
constexpr std::array<ExperienceValueRow, 35> kBaseExperienceTable = {
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 600, 600, 600, 530 },
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 600, 600, 600, 530 },
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 600, 600, 600, 530 },
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 600, 600, 600, 530 },
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 600, 600, 600, 530 },
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 600, 600, 600, 530 },
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 600, 600, 600, 530 },
    ExperienceValueRow{ 600, 600, 600, 600, 600, 600, 550, 550, 550, 530 },
    ExperienceValueRow{ 550, 550, 550, 550, 550, 550, 500, 500, 500, 470 },
    ExperienceValueRow{ 450, 450, 450, 450, 450, 450, 450, 450, 450, 400 },
    ExperienceValueRow{ 350, 350, 350, 350, 350, 350, 400, 400, 400, 340 },
    ExperienceValueRow{ 200, 200, 200, 200, 200, 200, 300, 300, 300, 270 },
    ExperienceValueRow{ 160, 160, 160, 160, 160, 160, 200, 200, 200, 200 },
    ExperienceValueRow{ 140, 140, 140, 140, 140, 140, 150, 150, 150, 150 },
    ExperienceValueRow{ 120, 120, 120, 120, 120, 120, 125, 125, 125, 125 },
    ExperienceValueRow{ 100, 100, 100, 100, 100, 100, 100, 100, 100, 100 },
    ExperienceValueRow{ 72, 72, 72, 72, 72, 72, 72, 86, 86, 86 },
    ExperienceValueRow{ 50, 50, 50, 50, 50, 50, 61, 72, 72, 72 },
    ExperienceValueRow{ 40, 40, 45, 45, 46, 46, 50, 50, 61, 61 },
    ExperienceValueRow{ 30, 35, 40, 40, 41, 41, 46, 46, 50, 50 },
    ExperienceValueRow{ 25, 30, 35, 35, 37, 37, 41, 43, 46, 47 },
    ExperienceValueRow{ 20, 25, 30, 30, 33, 33, 37, 39, 43, 43 },
    ExperienceValueRow{ 0, 20, 25, 25, 29, 29, 33, 35, 39, 40 },
    ExperienceValueRow{ 0, 15, 20, 20, 24, 24, 29, 31, 35, 37 },
    ExperienceValueRow{ 0, 0, 15, 15, 20, 20, 24, 28, 31, 33 },
    ExperienceValueRow{ 0, 0, 0, 0, 15, 15, 20, 24, 28, 30 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 15, 20, 24, 27 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 15, 20, 23 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 0, 15, 20 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 15 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    ExperienceValueRow{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
};

constexpr std::array<std::uint16_t, 50> kSoloCaps = {
    225, 225, 225, 225, 225, 225, 225, 225, 225, 300, 300, 300, 300, 300, 300, 300, 300, 300, 320, 425, 450, 475, 500, 525, 550, 575, 575, 600, 625, 780, 810, 840, 870, 900, 930, 960, 990, 1020, 1050, 1080, 1110, 1140, 1170, 1200, 1230, 1260, 1290, 1320, 1350, 0
};

// Base EXP at the lower participant level, before modifiers.
constexpr std::array<std::uint16_t, 50> kBaseExperienceByLevel = {
    150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 160, 170, 180, 190, 200, 210, 220, 230, 230, 240, 250, 260, 270, 280, 290, 300, 310, 320, 330, 340, 350, 360, 370, 380, 380, 390, 400, 410, 420, 430, 430, 440
};

[[nodiscard]] constexpr double partyExperienceModifier(const std::uint8_t partySize) noexcept
{
    // Five through eight members hold at one half.
    constexpr std::array<double, 8> values = { 1.0, 0.75, 2.0 / 3.0, 7.0 / 12.0, 0.5, 0.5, 0.5, 0.5 };
    return values[partySize - 1];
}

[[nodiscard]] constexpr std::uint8_t ChainPercent(const std::uint8_t stage) noexcept
{
    constexpr std::array<std::uint8_t, 6> values = { 0, 20, 25, 30, 40, 50 };
    return values[std::min<std::size_t>(stage, values.size() - 1)];
}

[[nodiscard]] constexpr std::uint64_t chainWindowMillis(const std::uint8_t displayedChain) noexcept
{
    // The first kill allows 100 s, followed by displayed chains #1 through #5+.
    constexpr std::array<std::uint64_t, 6> values = { 100000, 80000, 60000, 40000, 20000, 10000 };
    return values[std::min<std::size_t>(displayedChain, values.size() - 1)];
}

// Base EXP from the level-difference rule alone; the caller owns the level and party range checks.
[[nodiscard]] std::uint32_t scaledBaseExperience(
    const std::uint16_t playerLevel,
    const std::uint16_t mobLevel,
    const std::uint8_t  partySize) noexcept
{
    const std::int32_t difference = static_cast<std::int32_t>(mobLevel) - playerLevel;
    if (difference <= -20)
    {
        return 0;
    }
    const std::uint16_t baseLevel = std::max<std::uint16_t>(1, std::min(playerLevel, mobLevel));
    // Level-difference modifiers use caps from the lower-level bracket.
    const double differenceCap      = baseLevel < 10 ? 1.5 : baseLevel < 20 ? 2.0
                                                         : baseLevel < 30   ? 2.5
                                                                            : 3.0;
    const double differenceModifier = difference >= 0
                                          ? std::min(1.0 + 0.2 * difference, differenceCap)
                                          : 1.0 + 0.1 * difference + 0.0025 * difference * difference;
    return static_cast<std::uint32_t>(
        kBaseExperienceByLevel[baseLevel - 1] * differenceModifier * partyExperienceModifier(partySize));
}

} // namespace

std::uint8_t GetLinkBonus(const std::uint8_t linkCount) noexcept
{
    // Each linked mob adds 25 percent, capped at 100 percent.
    switch (linkCount)
    {
        case 0:
            return 0;
        case 1:
            return 25;
        case 2:
            return 50;
        case 3:
            return 75;
        default:
            return 100;
    }
}

std::uint16_t GetBaseExperienceValue(
    const std::uint16_t playerLevel,
    const std::uint16_t mobLevel) noexcept
{
    if (playerLevel < 1 || playerLevel > 50)
    {
        return 0;
    }

    const std::int32_t difference = static_cast<std::int32_t>(mobLevel) - playerLevel;
    if (difference < -19)
    {
        return 0;
    }
    const std::int32_t clampedDifference = std::min<std::int32_t>(difference, 15);
    const std::size_t  row               = static_cast<std::size_t>(15 - clampedDifference);
    const std::size_t  column            = static_cast<std::size_t>((playerLevel - 1) / 5);
    return kBaseExperienceTable[row][column];
}

ExperienceDifficulty ExperienceDifficultyFor(const std::uint16_t baseValue) noexcept
{
    if (baseValue >= 200)
    {
        return ExperienceDifficulty::VeryTough;
    }
    if (baseValue >= 120)
    {
        return ExperienceDifficulty::Tough;
    }
    if (baseValue >= 100)
    {
        return ExperienceDifficulty::EvenMatch;
    }
    if (baseValue >= 50)
    {
        return ExperienceDifficulty::DecentChallenge;
    }
    return ExperienceDifficulty::EasyPrey;
}

std::uint32_t SoloExperienceCap(const std::uint16_t playerLevel) noexcept
{
    if (playerLevel < 1 || playerLevel > kSoloCaps.size())
    {
        return 0;
    }
    return kSoloCaps[playerLevel - 1];
}

std::uint32_t PartyExperienceCap(
    const std::uint16_t playerLevel,
    const std::uint8_t  partySize) noexcept
{
    if (partySize < 1 || partySize > 8)
    {
        return 0;
    }
    const std::uint64_t solo        = SoloExperienceCap(playerLevel);
    const std::uint64_t numerator   = solo * (static_cast<std::uint64_t>(partySize) + 1);
    const std::uint64_t denominator = 2 * static_cast<std::uint64_t>(partySize);
    return static_cast<std::uint32_t>((numerator + denominator - 1) / denominator);
}

std::uint32_t BaseExperienceBeforeLevelCap(
    const std::uint16_t playerLevel,
    const std::uint16_t mobLevel) noexcept
{
    if (playerLevel < 1 || playerLevel > kBaseExperienceByLevel.size())
    {
        return 0;
    }
    return scaledBaseExperience(playerLevel, mobLevel, 1);
}

ExperiencePointsResult CalculateExperiencePoints(
    const ExperiencePointsInput& input) noexcept
{
    ExperiencePointsResult result;
    result.chain      = input.chain;
    result.baseValue  = GetBaseExperienceValue(input.playerLevel, input.mobLevel);
    result.difficulty = ExperienceDifficultyFor(result.baseValue);

    if (input.playerLevel < 1 || input.playerLevel >= kBaseExperienceByLevel.size() ||
        input.partySize < 1 || input.partySize > 8)
    {
        return result;
    }

    result.base = scaledBaseExperience(input.playerLevel, input.mobLevel, input.partySize);

    const bool qualifiesForChain = result.base > 0 && input.mobLevel >= input.playerLevel;
    if (qualifiesForChain)
    {
        const bool active           = input.chain.stage > 0 && input.nowMillis < input.chain.deadlineMillis;
        result.chainPercent         = active ? ChainPercent(input.chain.stage) : 0;
        result.chain.stage          = active ? static_cast<std::uint8_t>(std::min(input.chain.stage + 1, 255)) : 1;
        result.chain.deadlineMillis = input.nowMillis + chainWindowMillis(active ? input.chain.stage : 0);
        if (active)
        {
            result.chainNumber        = input.chain.stage;
            result.chainWindowSeconds = static_cast<std::uint16_t>(chainWindowMillis(input.chain.stage) / 1000);
        }
    }

    // Link and chain percentages use the same base value. Link bonus applies
    // whenever base EXP exists.
    // Well Fed joins the same stack from its live status magnitude.
    result.linkPercent = result.base == 0 ? 0 : GetLinkBonus(input.linkCount);
    result.foodPercent = result.base == 0 ? 0 : input.foodBonusPercent;

    const std::uint64_t baseNumerator   = static_cast<std::uint64_t>(result.base) * 100;
    const std::uint64_t chainNumerator  = static_cast<std::uint64_t>(result.base) * result.chainPercent;
    const std::uint64_t linkNumerator   = static_cast<std::uint64_t>(result.base) * result.linkPercent;
    const std::uint64_t foodNumerator   = static_cast<std::uint64_t>(result.base) * result.foodPercent;
    const std::uint64_t restedNumerator = std::min<std::uint64_t>(
        static_cast<std::uint64_t>(input.restedPool) * 100,
        static_cast<std::uint64_t>(result.base) * 50);
    const std::uint64_t withoutRest = (baseNumerator + chainNumerator + linkNumerator + foodNumerator) / 100;
    result.total                    = static_cast<std::uint32_t>(
        (baseNumerator + chainNumerator + linkNumerator + foodNumerator + restedNumerator) / 100);
    result.restedConsumed = result.total - static_cast<std::uint32_t>(withoutRest);
    return result;
}

} // namespace bahamut::map
