#pragma once

#include "../gathering/gathering_point.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::map::fishing
{

inline constexpr std::uint16_t kInputJig      = 22708;
inline constexpr std::uint16_t kInputCancel   = 22709;
inline constexpr std::uint16_t kInputTutorial = 22710;
inline constexpr std::uint16_t kInputWait     = 22711;

// Item id ranges for consumable bait and for reusable lures.
inline constexpr std::uint32_t kBaitItemIdFirst = 3940000U;
inline constexpr std::uint32_t kBaitItemIdLast  = 3940099U;
inline constexpr std::uint32_t kLureItemIdFirst = 3940100U;
inline constexpr std::uint32_t kLureItemIdLast  = 3940199U;

[[nodiscard]] constexpr bool IsBaitItemId(const std::uint32_t itemId)
{
    return itemId >= kBaitItemIdFirst && itemId <= kBaitItemIdLast;
}

[[nodiscard]] constexpr bool IsLureItemId(const std::uint32_t itemId)
{
    return itemId >= kLureItemIdFirst && itemId <= kLureItemIdLast;
}

enum class FishingMode : std::uint8_t
{
    Rod          = 1,
    Spearfishing = 2
};

enum class FishingPhase : std::uint8_t
{
    Invalid   = 0,
    Depth     = 1,
    Waiting   = 2,
    Jig       = 3,
    Spear     = 4,
    Caught    = 5,
    Failed    = 6,
    Cancelled = 7,
    Expired   = 8
};

struct FishingPool
{
    std::uint32_t id      = 0;
    std::uint32_t placeId = 0;
    std::string   gatheringType;
    std::uint8_t  grade     = 1;
    std::string   waterType = "neutral";
    std::string   label;
};

struct FishingPoolEntry
{
    std::uint32_t              poolId   = 0;
    std::uint32_t              itemId   = 0;
    int                        weight   = 100;
    std::uint8_t               minDepth = 0;
    std::uint8_t               maxDepth = 10;
    std::optional<std::int8_t> sweetSpot;
    std::uint8_t               difficulty = 10;
    std::uint8_t               minRank    = 1;
    // Quest-only catches: offered while the character holds this quest at minPhase or later.
    std::optional<std::uint32_t> requiredQuestId;
    std::uint32_t                minPhase = 0;
};

struct FishingArea
{
    std::uint32_t id      = 0;
    std::uint32_t zoneId  = 0;
    std::uint32_t placeId = 0;
    std::string   placeName;
    std::uint8_t  region             = 0;
    std::uint8_t  grade              = 1;
    float         anchorX            = 0.000F;
    float         anchorZ            = 0.000F;
    std::uint32_t fishingPoolId      = 0;
    std::uint32_t spearfishingPoolId = 0;
    std::string   waterType          = "neutral";

    [[nodiscard]] double DistanceSquared(float x, float z) const
    {
        const double dx = static_cast<double>(anchorX) - x;
        const double dz = static_cast<double>(anchorZ) - z;
        return dx * dx + dz * dz;
    }

    [[nodiscard]] std::uint32_t PoolIdForMode(FishingMode mode) const
    {
        return mode == FishingMode::Spearfishing ? spearfishingPoolId : fishingPoolId;
    }
};

struct FishingBaitRule
{
    std::uint32_t itemId           = 0;
    std::string   waterType        = "neutral";
    std::uint32_t poolId           = 0;
    double        biteBonus        = 0.0;
    double        weightMultiplier = 1.0;
    double        lureLossChance   = 0.10;

    [[nodiscard]] bool Matches(std::uint32_t baitId, std::string_view poolWater, std::uint32_t pool) const
    {
        return baitId == itemId && (poolId == 0 || poolId == pool) &&
               (waterType == "neutral" || waterType == poolWater);
    }
};

struct FishingStats
{
    int  rank                 = 1;
    int  gathering            = 0;
    int  output               = 0;
    int  perception           = 0;
    int  dexterity            = 0;
    int  piety                = 0;
    int  strikeBonus          = 0;
    int  yieldBonus           = 0;
    int  qualityBonus         = 0;
    int  rareFindBonusPercent = 0;
    bool hasCatalysts         = false;
};

[[nodiscard]] inline int QuantizeDepth(double gaugeValue)
{
    const double clamped = std::clamp(gaugeValue, 0.0, 100.0);
    return std::clamp(static_cast<int>(std::round(clamped / 10.0)), 0, 10);
}

[[nodiscard]] inline double BiteChance(const FishingStats& stats, int grade, double baitBonus)
{
    const int    expectedRank     = std::max(1, grade * 10);
    const double rankAdjustment   = std::clamp((stats.rank - expectedRank) * 0.012, -0.12, 0.18);
    const double outputAdjustment = stats.output > 0
                                        ? (stats.output / (stats.output + 250.0)) * 0.35
                                        : 0.0;
    return std::clamp(0.18 + rankAdjustment + outputAdjustment + baitBonus, 0.10, 0.85);
}

[[nodiscard]] inline int InitialFishHp(int rank, int difficulty, int grade)
{
    return std::clamp(65 + difficulty - rank + grade * 3, 45, 100);
}

[[nodiscard]] inline int JigTolerance(const FishingStats& stats, int rank, int difficulty)
{
    const int rankAdvantage = std::clamp((rank - difficulty) / 3, -6, 8);
    return std::clamp(8 + rankAdvantage + stats.dexterity / 40 + stats.gathering / 60 + stats.strikeBonus, 8, 28);
}

[[nodiscard]] inline int JigDamage(const FishingStats& stats, int distance, int tolerance)
{
    int damage = 0;
    if (distance <= tolerance)
    {
        damage = 35;
    }
    else if (distance <= 2 * tolerance)
    {
        damage = 24;
    }
    else if (distance <= 3 * tolerance)
    {
        damage = 12;
    }
    if (damage > 0)
    {
        damage += std::min(12, stats.gathering / 50) + std::max(0, stats.strikeBonus);
    }
    return std::clamp(damage, 0, 60);
}

[[nodiscard]] inline double SpearfishingSuccessChance(const FishingStats& stats, int difficulty)
{
    const double gathering = stats.gathering > 0
                                 ? (stats.gathering / (stats.gathering + 400.0)) * 0.25
                                 : 0.0;
    return std::clamp(0.55 + (stats.rank - difficulty) * 0.015 + gathering, 0.10, 0.95);
}

[[nodiscard]] inline int RollYield(const FishingStats& stats, double roll01)
{
    const int    base        = std::max(1, 1 + stats.yieldBonus);
    const double extraChance = stats.piety > 0
                                   ? std::min(0.45, stats.piety / (stats.piety + 500.0))
                                   : 0.0;
    return std::min(99, base + (roll01 >= 0.0 && roll01 < extraChance ? 1 : 0));
}

[[nodiscard]] inline int RollQuality(const FishingStats& stats, double roll01)
{
    const double perception = stats.perception > 0
                                  ? (stats.perception / (stats.perception + 500.0)) * 0.35
                                  : 0.0;
    const double chance     = std::min(0.60, perception + std::max(0, stats.qualityBonus) * 0.08);
    return roll01 >= 0.0 && roll01 < chance ? 4 : 1;
}

} // namespace bahamut::map::fishing
