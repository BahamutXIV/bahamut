#pragma once

#include "gathering_point.h"

#include "data/enums/item.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace bahamut::map::gathering
{

inline constexpr int kMsgOpen          = 26;
inline constexpr int kMsgSecondaryOpen = 27;
inline constexpr int kMsgExhausted     = 20;
inline constexpr int kMsgSuccess       = 25;
inline constexpr int kMsgDepleted      = 31;
inline constexpr int kMsgMiss          = 42;
inline constexpr int kMsgFarther       = 43;
inline constexpr int kMsgCloser        = 44;
inline constexpr int kMsgPromising     = 45;
inline constexpr int kMsgNearFinalCut  = 47;
inline constexpr int kMsgAttemptsLeft  = 40344;

[[nodiscard]] inline bool IsCatalyst(std::uint32_t itemId)
{
    return itemId >= static_cast<std::uint32_t>(bahamut::Item::CarbonizedMatter) &&
           itemId <= static_cast<std::uint32_t>(bahamut::Item::CretifiedMatter);
}

[[nodiscard]] inline std::uint32_t WardShardItemId(int tier)
{
    switch (tier)
    {
        case 1:
            return static_cast<std::uint32_t>(bahamut::Item::FireShard);
        case 2:
            return static_cast<std::uint32_t>(bahamut::Item::IceShard);
        case 3:
            return static_cast<std::uint32_t>(bahamut::Item::EarthShard);
        case 4:
            return static_cast<std::uint32_t>(bahamut::Item::WindShard);
        case 5:
            return static_cast<std::uint32_t>(bahamut::Item::WaterShard);
        case 6:
            return static_cast<std::uint32_t>(bahamut::Item::LightningShard);
        default:
            return 0;
    }
}

struct LandGatheringStats
{
    int          rank                          = 1;
    int          gathering                     = 0;
    int          output                        = 0;
    int          perception                    = 0;
    int          primaryAttribute              = 0;
    int          secondaryAttribute            = 0;
    int          strikeBonus                   = 0;
    int          aimBonus                      = 0;
    int          qualityBonus                  = 0;
    int          remainderBonus                = 0;
    int          remainderCostReductionPercent = 0;
    std::uint8_t qualityFloor                  = 1;
    bool         forceHighQuality              = false;
};

[[nodiscard]] inline int QuantizeAim(double gaugeValue)
{
    const double clamped = std::clamp(gaugeValue, 0.0, 100.0);
    return std::clamp(static_cast<int>(std::round(clamped / 10.0)) - 5, -5, 5);
}

// How near the first aim value (0-100) sits to the closest authored sweet spot,
// where notch s is aim value 50 + 10s. A pool without sweet spots has no miss.
[[nodiscard]] inline double AimAccuracy(double aimValue, const std::vector<LandGatheringPoolEntry>& entries)
{
    const double aim     = std::clamp(aimValue, 0.0, 100.0);
    double       nearest = 100.0;
    bool         aimed   = false;
    for (const LandGatheringPoolEntry& entry : entries)
    {
        if (entry.sweetSpot && entry.weight > 0)
        {
            nearest = std::min(nearest, std::abs(aim - (50.0 + 10.0 * *entry.sweetSpot)));
            aimed   = true;
        }
    }
    return aimed ? 100.0 - nearest : 100.0;
}

// The logging client rounds its -45 to 45 degree angle into these whole readings.
inline constexpr int kMinLogAngle = -46;
inline constexpr int kMaxLogAngle = 45;

// The hidden logging target is a whole angle on the client's sweep.
inline constexpr int kMinLogTargetAngle = -45;
inline constexpr int kMaxLogTargetAngle = 45;

// CALIBRATION: degrees from the target that score full, that score nothing, and that feel promising.
inline constexpr double kLogFullScoreDistance = 5.0;
inline constexpr double kLogNoScoreDistance   = 45.0;
inline constexpr double kLogPromisingDistance = 15.0;

// Every target is equally likely for a roll spread evenly over 0 to 1.
[[nodiscard]] inline int LoggingTargetAngle(double roll01)
{
    constexpr int count = kMaxLogTargetAngle - kMinLogTargetAngle + 1;
    return kMinLogTargetAngle + std::clamp(static_cast<int>(roll01 * count), 0, count - 1);
}

[[nodiscard]] inline double MiningGaugeScore(double power)
{
    return std::clamp(power, 0.0, 100.0);
}

// CALIBRATION: 0-100 by the distance between a logging reading and the target.
[[nodiscard]] inline double LoggingGaugeScore(double distance)
{
    return std::clamp(100.0 * (kLogNoScoreDistance - distance) / (kLogNoScoreDistance - kLogFullScoreDistance), 0.0, 100.0);
}

// Mean LoggingGaugeScore over every target and every reading.
[[nodiscard]] inline double AverageLoggingGaugeScore()
{
    static const double average = []
    {
        double total = 0.0;
        for (int target = kMinLogTargetAngle; target <= kMaxLogTargetAngle; ++target)
        {
            for (int angle = kMinLogAngle; angle <= kMaxLogAngle; ++angle)
            {
                total += LoggingGaugeScore(std::abs(angle - target));
            }
        }
        return total / ((kMaxLogTargetAngle - kMinLogTargetAngle + 1) * (kMaxLogAngle - kMinLogAngle + 1));
    }();
    return average;
}

// The hot and cold line for a logging strike that yields nothing. A strike with
// no reading has no distance.
[[nodiscard]] inline int LoggingFeedbackMessage(std::optional<double> distance, std::optional<double> previousDistance)
{
    if (!distance)
    {
        return kMsgMiss;
    }
    if (*distance <= kLogFullScoreDistance)
    {
        return kMsgNearFinalCut;
    }
    if (*distance <= kLogPromisingDistance)
    {
        return kMsgPromising;
    }
    if (!previousDistance || *distance == *previousDistance)
    {
        return kMsgMiss;
    }
    return *distance < *previousDistance ? kMsgCloser : kMsgFarther;
}

// Mean AimAccuracy over the whole aim range. Its corners fall on whole aim values,
// so the trapezoid sum is exact.
[[nodiscard]] inline double AverageAimAccuracy(const std::vector<LandGatheringPoolEntry>& entries)
{
    double total = (AimAccuracy(0.0, entries) + AimAccuracy(100.0, entries)) / 2.0;
    for (int aim = 1; aim < 100; ++aim)
    {
        total += AimAccuracy(aim, entries);
    }
    return total / 100.0;
}

// Scales the base chance by aim accuracy plus gauge score over their expected sum,
// so average play keeps the base chance.
[[nodiscard]] inline double StrikeSuccessChance(double baseChance, double aimAccuracy, double gaugeScore, double averageAimAccuracy, double averageGaugeScore)
{
    return std::min(1.0, baseChance * (aimAccuracy + gaugeScore) / (averageAimAccuracy + averageGaugeScore));
}

[[nodiscard]] inline int RecommendedRank(int grade)
{
    const int safe = std::clamp(grade, 1, 10);
    return safe == 1 ? 1 : 8 + (safe - 2) * 10;
}

[[nodiscard]] inline int AttemptCount(const LandGatheringStats& stats, int grade, bool secondary)
{
    (void)grade;
    return secondary ? 1 : std::clamp(2 + std::max(0, stats.output) / 35, 2, 5);
}

// The node bar starts at 100 plus any Remainder bonus.
[[nodiscard]] inline int LandStartingBar(const LandGatheringStats& stats)
{
    return 100 + std::max(0, stats.remainderBonus);
}

// Main-hand cost per strike: an even split of 100 over AttemptCount, less the Resolve percentage.
[[nodiscard]] inline int LandStrikeCost(const LandGatheringStats& stats, int grade)
{
    const int attempts  = AttemptCount(stats, grade, false);
    const int base      = (100 + attempts - 1) / attempts;
    const int reduction = std::clamp(stats.remainderCostReductionPercent, 0, 75);
    return std::max(1, (base * (100 - reduction) + 99) / 100);
}

[[nodiscard]] inline double MainHandSuccessChance(const LandGatheringStats& stats, int grade)
{
    const int    recommended    = RecommendedRank(grade);
    const int    difference     = std::max(1, stats.rank) - recommended;
    const double rankAdjustment = std::clamp(difference * 0.015, -0.18, 0.18);
    const double primary        = stats.primaryAttribute > 0
                                      ? (stats.primaryAttribute / (stats.primaryAttribute + 300.0)) * 0.20
                                      : 0.0;
    const double secondary      = stats.secondaryAttribute > 0
                                      ? (stats.secondaryAttribute / (stats.secondaryAttribute + 500.0)) * 0.06
                                      : 0.0;
    const double status         = std::max(0, stats.strikeBonus) * 0.015 + std::max(0, stats.aimBonus) * 0.005;
    return std::clamp(0.28 + rankAdjustment + primary + secondary + status, 0.08, 0.70);
}

[[nodiscard]] inline double SecondarySuccessChance(const LandGatheringStats& stats, int grade)
{
    const int    recommended    = RecommendedRank(grade);
    const int    difference     = std::max(1, stats.rank) - recommended;
    const double rankAdjustment = std::clamp(difference * 0.012, -0.25, 0.24);
    const double gathering      = stats.gathering > 0
                                      ? (stats.gathering / (stats.gathering + 250.0)) * 0.30
                                      : 0.0;
    const double primary        = stats.primaryAttribute > 0
                                      ? (stats.primaryAttribute / (stats.primaryAttribute + 400.0)) * 0.08
                                      : 0.0;
    const double secondary      = stats.secondaryAttribute > 0
                                      ? (stats.secondaryAttribute / (stats.secondaryAttribute + 500.0)) * 0.05
                                      : 0.0;
    const double status         = stats.strikeBonus * 0.01 + stats.aimBonus * 0.004;
    return std::clamp(0.55 + rankAdjustment + gathering + primary + secondary + status, 0.10, 0.95);
}

[[nodiscard]] inline int RollQuality(const LandGatheringStats& stats, bool forceHighQuality, double roll01)
{
    if (forceHighQuality)
    {
        return 4;
    }
    const double perceptionChance = stats.perception > 0
                                        ? (stats.perception / (stats.perception + 500.0)) * 0.35
                                        : 0.0;
    const double chance           = std::min(0.60, perceptionChance + std::max(0, stats.qualityBonus) * 0.08);
    return roll01 < chance ? 4 : std::clamp<int>(stats.qualityFloor, 1, 4);
}

[[nodiscard]] inline int ItemRarityScore(bool isRare, int sellPrice, int itemLevel, int rarity)
{
    return (isRare ? 100000 : 0) + std::max(0, sellPrice) +
           (std::max(0, itemLevel) * 10) + (std::max(0, rarity) * 100);
}

class GatheringExperienceBalance
{
public:
    [[nodiscard]] static int BaseExperience(int grade)
    {
        const int safe = std::clamp(grade, 1, 10);
        return std::max(1, 20 + safe * 25 + RecommendedRank(safe) * 2);
    }

    [[nodiscard]] static int RankModifierPercent(int playerRank, int grade)
    {
        return 100 + std::clamp((RecommendedRank(grade) - std::max(1, playerRank)) * 5, -75, 50);
    }

    [[nodiscard]] static int Experience(int playerRank, int grade)
    {
        return std::max(1, static_cast<int>(std::floor(BaseExperience(grade) * (RankModifierPercent(playerRank, grade) / 100.0))));
    }
};

[[nodiscard]] inline const LandGatheringPoolEntry* ChooseGatheringEntry(
    const std::vector<LandGatheringPoolEntry>& entries,
    bool                                       allowCatalysts,
    std::optional<int>                         aimNotch,
    int                                        favorBonusPercent,
    const std::function<int(std::uint32_t)>&   rarityOf,
    double                                     roll01)
{
    std::vector<const LandGatheringPoolEntry*> candidates;
    for (const LandGatheringPoolEntry& entry : entries)
    {
        if ((allowCatalysts || !IsCatalyst(entry.itemId)) && entry.weight > 0)
        {
            candidates.push_back(&entry);
        }
    }
    if (candidates.empty())
    {
        return nullptr;
    }
    if (aimNotch)
    {
        std::vector<const LandGatheringPoolEntry*> matching;
        for (const LandGatheringPoolEntry* entry : candidates)
        {
            if (!entry->sweetSpot || *entry->sweetSpot == *aimNotch)
            {
                matching.push_back(entry);
            }
        }
        if (!matching.empty())
        {
            candidates = std::move(matching);
        }
        else
        {
            int                                        bestDistance = 127;
            std::vector<const LandGatheringPoolEntry*> nearest;
            for (const LandGatheringPoolEntry* entry : candidates)
            {
                if (!entry->sweetSpot)
                {
                    continue;
                }
                const int distance = std::abs(static_cast<int>(*entry->sweetSpot) - *aimNotch);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    nearest.clear();
                }
                if (distance == bestDistance)
                {
                    nearest.push_back(entry);
                }
            }
            if (!nearest.empty())
            {
                candidates = std::move(nearest);
            }
        }
    }

    const int        bonus     = std::max(0, favorBonusPercent);
    int              maxWeight = 1;
    int              minRarity = 0;
    int              maxRarity = 0;
    bool             first     = true;
    std::vector<int> rarities;
    rarities.reserve(candidates.size());
    for (const LandGatheringPoolEntry* entry : candidates)
    {
        maxWeight        = std::max(maxWeight, entry->weight);
        const int rarity = rarityOf ? rarityOf(entry->itemId) : 0;
        rarities.push_back(rarity);
        if (first || rarity < minRarity)
        {
            minRarity = rarity;
        }
        if (first || rarity > maxRarity)
        {
            maxRarity = rarity;
        }
        first = false;
    }

    std::vector<double> effectiveWeights;
    effectiveWeights.reserve(candidates.size());
    double total = 0.0;
    for (std::size_t index = 0; index < candidates.size(); ++index)
    {
        const int    weight      = candidates[index]->weight;
        const double rarityRatio = maxRarity > minRarity
                                       ? static_cast<double>(rarities[index] - minRarity) /
                                             (maxRarity - minRarity)
                                       : 0.0;
        const double adjusted    = weight + std::ceil((maxWeight - weight) * bonus / 100.0) +
                                   std::ceil(weight * bonus / 100.0 * rarityRatio);
        effectiveWeights.push_back(adjusted);
        total += adjusted;
    }
    if (total <= 0.0)
    {
        return candidates.front();
    }
    double roll = std::clamp(roll01, 0.0, std::nextafter(1.0, 0.0)) * total;
    for (std::size_t index = 0; index < candidates.size(); ++index)
    {
        if (roll < effectiveWeights[index])
        {
            return candidates[index];
        }
        roll -= effectiveWeights[index];
    }
    return candidates.back();
}

} // namespace bahamut::map::gathering
