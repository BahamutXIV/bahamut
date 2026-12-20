#include "utils/mobutils.h"

#include "map_settings.h"
#include "mob/mob_state.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::uint16_t calculatePhysicalRating(
    const std::uint16_t level,
    const std::uint16_t dexterity,
    const bool          includesDexterity) noexcept
{
    const std::uint64_t levelTerm = static_cast<std::uint64_t>(level) * 4U;
    const std::uint64_t rating    = levelTerm +
                                    (includesDexterity
                                         ? static_cast<std::uint64_t>(dexterity) / 2U
                                         : 0U);
    return static_cast<std::uint16_t>(std::min<std::uint64_t>(
        rating,
        std::numeric_limits<std::uint16_t>::max()));
}

struct MobRankStatGrowth
{
    std::uint16_t base;
    std::uint16_t slope;
};

// Ranks 1-7 correspond to A-G.
constexpr std::array<MobRankStatGrowth, 7> kMobRankStatGrowth = { {
    { 5, 50 },
    { 4, 45 },
    { 4, 40 },
    { 3, 35 },
    { 3, 30 },
    { 2, 25 },
    { 2, 20 },
} };

struct CurveAnchor
{
    std::uint16_t level;
    double        value;
};

// With the family multipliers below, Lv8,
// 9, 11, 17 and 25 land within one point of xivl-captures:studies/
// battle-result-actor-join/derived/anchor-summary.csv rows A40, A42-A45.
constexpr std::array<CurveAnchor, 12> kMobHpAnchors = { {
    { 1, 67.0 },
    { 5, 102.0 },
    { 10, 175.0 },
    { 16, 317.0 },
    { 26, 603.0 },
    { 32, 897.0 },
    { 41, 1622.0 },
    { 47, 2356.0 },
    { 67, 9101.0 },
    { 76, 10693.0 },
    { 78, 11703.0 },
    { 88, 17918.0 },
} };

constexpr std::array<CurveAnchor, 10> kMobMpAnchors = { {
    { 1, 110.0 },
    { 10, 200.0 },
    { 20, 400.0 },
    { 30, 800.0 },
    { 40, 1500.0 },
    { 50, 2800.0 },
    { 60, 4800.0 },
    { 70, 8000.0 },
    { 80, 13000.0 },
    { 90, 18000.0 },
} };

struct MobFamilyHpMultiplier
{
    std::uint32_t mobRaceId;
    double        multiplier;
};

// Keyed by sql/mob_races.sql ids; every other race is 1.0.
constexpr std::array<MobFamilyHpMultiplier, 12> kMobFamilyHpMultipliers = { {
    { 1057, 1.2 },  // Hedgemole
    { 1040, 1.2 },  // Rat
    { 1059, 1.2 },  // Funguar
    { 1027, 1.2 },  // Flytrap
    { 1025, 1.2 },  // Ogre
    { 1065, 1.2 },  // Amaljaa
    { 1036, 1.2 },  // Dodo
    { 1014, 0.92 }, // Wolf
    { 1041, 0.92 }, // Bat
    { 1103, 0.92 }, // Goblin
    { 1037, 0.92 }, // Diremite
    { 1058, 0.85 }, // Firefly
} };

constexpr std::array<std::uint32_t, 4> kMobCasterJobs = { 22U, 23U, 26U, 27U };

// Pools of these races carry a caster job without casting spells, so
// the job alone does not give them the caster MP pool. A spell list still does.
constexpr std::array<std::uint32_t, 3> kMobNonCasterRaces = { 1027U, 1058U, 1059U }; // Flytrap, Firefly, Funguar

constexpr std::uint32_t kMobMpCasterMultiplier = 5U;
constexpr double        kResourceMaximum       = 32767.0;

// Straight lines in log space; holds the first value below the first anchor
// and continues the last segment's rate above the last anchor.
template <std::size_t N>
[[nodiscard]] double interpolateGeometric(
    const std::array<CurveAnchor, N>& anchors,
    const std::uint16_t               level) noexcept
{
    if (level <= anchors.front().level)
    {
        return anchors.front().value;
    }
    std::size_t segment = 0;
    while (segment + 2 < N && level > anchors[segment + 1].level)
    {
        ++segment;
    }
    const CurveAnchor& from = anchors[segment];
    const CurveAnchor& to   = anchors[segment + 1];
    if (level == to.level)
    {
        return to.value;
    }
    const double t = (static_cast<double>(level) - from.level) /
                     (static_cast<double>(to.level) - from.level);
    return from.value * std::pow(to.value / from.value, t);
}

// Straight lines between anchors; holds the end values outside the table.
template <std::size_t N>
[[nodiscard]] double interpolateLinear(
    const std::array<CurveAnchor, N>& anchors,
    const std::uint16_t               level) noexcept
{
    if (level <= anchors.front().level)
    {
        return anchors.front().value;
    }
    if (level >= anchors.back().level)
    {
        return anchors.back().value;
    }
    std::size_t segment = 0;
    while (level > anchors[segment + 1].level)
    {
        ++segment;
    }
    const CurveAnchor& from = anchors[segment];
    const CurveAnchor& to   = anchors[segment + 1];
    return from.value + ((to.value - from.value) * (static_cast<double>(level) - from.level) /
                         (static_cast<double>(to.level) - from.level));
}

[[nodiscard]] double mobFamilyMultiplier(const std::uint32_t mobRaceId) noexcept
{
    for (const MobFamilyHpMultiplier& entry : kMobFamilyHpMultipliers)
    {
        if (entry.mobRaceId == mobRaceId)
        {
            return entry.multiplier;
        }
    }
    return 1.0;
}

[[nodiscard]] bool isMobCaster(
    const std::uint32_t classJobId,
    const std::uint32_t mobRaceId,
    const std::uint32_t spellListId) noexcept
{
    if (spellListId != 0U)
    {
        return true;
    }
    return std::find(kMobCasterJobs.begin(), kMobCasterJobs.end(), classJobId) != kMobCasterJobs.end() &&
           std::find(kMobNonCasterRaces.begin(), kMobNonCasterRaces.end(), mobRaceId) == kMobNonCasterRaces.end();
}

[[nodiscard]] double mobMaxHp(const std::uint16_t level, const std::uint32_t mobRaceId) noexcept
{
    return std::min(
        kResourceMaximum,
        std::floor(interpolateGeometric(kMobHpAnchors, level) * mobFamilyMultiplier(mobRaceId)));
}

[[nodiscard]] double mobMaxMp(const std::uint16_t level, const bool caster) noexcept
{
    return std::min(
        kResourceMaximum,
        std::floor(interpolateLinear(kMobMpAnchors, level) * (caster ? kMobMpCasterMultiplier : 1U)));
}

} // namespace

std::optional<std::uint16_t> CalculateMobRankStat(
    const std::uint8_t  rank,
    const std::uint16_t level)
{
    // No upper level bound: the rank formula states none, and a capped
    // resolver would leave an above-cap spawn silently statless.
    if (rank == 0 || rank > kMobRankStatGrowth.size() || level == 0)
    {
        return std::nullopt;
    }

    const MobRankStatGrowth& growth      = kMobRankStatGrowth[rank - 1];
    const std::uint32_t      levelOffset = static_cast<std::uint32_t>(level - 1);
    const std::uint32_t      stat =
        growth.base + (levelOffset * growth.slope) / 100;
    return static_cast<std::uint16_t>(stat);
}

std::optional<MobParameters> CalculateMobParameters(
    const MobStatRanks& ranks,
    const std::uint16_t level,
    const std::uint32_t hpOverride,
    const std::uint32_t mpOverride)
{
    const std::optional<std::uint16_t> hp = CalculateMobRankStat(ranks.hp, level);
    const std::optional<std::uint16_t> mp = CalculateMobRankStat(ranks.mp, level);
    const std::optional<std::uint16_t> strength =
        CalculateMobRankStat(ranks.strength, level);
    const std::optional<std::uint16_t> vitality =
        CalculateMobRankStat(ranks.vitality, level);
    const std::optional<std::uint16_t> dexterity =
        CalculateMobRankStat(ranks.dexterity, level);
    const std::optional<std::uint16_t> intelligence =
        CalculateMobRankStat(ranks.intelligence, level);
    const std::optional<std::uint16_t> mind  = CalculateMobRankStat(ranks.mind, level);
    const std::optional<std::uint16_t> piety = CalculateMobRankStat(ranks.piety, level);
    if (!hp.has_value() || !mp.has_value() || !strength.has_value() ||
        !vitality.has_value() || !dexterity.has_value() ||
        !intelligence.has_value() || !mind.has_value() || !piety.has_value() ||
        hpOverride > std::numeric_limits<std::uint16_t>::max() ||
        mpOverride > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    return MobParameters{
        hpOverride != 0U ? static_cast<std::uint16_t>(hpOverride) : *hp,
        mpOverride != 0U ? static_cast<std::uint16_t>(mpOverride) : *mp,
        *strength,
        *vitality,
        *dexterity,
        *intelligence,
        *mind,
        *piety,
    };
}

void ApplyMobParameters(
    const MobParameters& parameters,
    const std::uint16_t  level,
    MobState&            mob) noexcept
{
    mob.level        = level;
    mob.hp           = parameters.hpMax;
    mob.hpMax        = parameters.hpMax;
    mob.mp           = parameters.mpMax;
    mob.mpMax        = parameters.mpMax;
    mob.strength     = parameters.strength;
    mob.vitality     = parameters.vitality;
    mob.dexterity    = parameters.dexterity;
    mob.intelligence = parameters.intelligence;
    mob.mind         = parameters.mind;
    mob.piety        = parameters.piety;
    if (parameters.attack != 0U || parameters.accuracy != 0U ||
        parameters.defense != 0U || parameters.evasion != 0U)
    {
        // Level-scaled parameters carry their own combat ratings, which are
        // nonzero for every level at or above 1.
        mob.attack        = parameters.attack;
        mob.accuracy      = parameters.accuracy;
        mob.defense       = parameters.defense;
        mob.evasion       = parameters.evasion;
        mob.magicAccuracy = parameters.magicAccuracy;
        mob.magicEvasion  = parameters.magicEvasion;
        return;
    }
    mob.accuracy = calculatePhysicalRating(level, parameters.dexterity, true);
    mob.evasion  = calculatePhysicalRating(level, parameters.dexterity, false);
    // The deferred family-rank model carries no magic curve; mirror the
    // derived physical ratings when directly exercising it.
    mob.magicAccuracy = mob.accuracy;
    mob.magicEvasion  = mob.evasion;
}

namespace
{

[[nodiscard]] std::uint16_t truncateStat(const double value) noexcept
{
    return static_cast<std::uint16_t>(
        std::min<double>(std::max(0.0, value), 65535.0));
}

[[nodiscard]] double levelScaledRawPrimaryStat(const std::uint16_t level, const bool hardProfile) noexcept
{
    const std::uint16_t clampedLevel = std::max<std::uint16_t>(level, 1U);
    return (12.0 + clampedLevel * (hardProfile ? 3.6 : 3.2)) * LevelScaledStatMultiplier(clampedLevel);
}

} // namespace

// Empirical model: see docs/gameplay/mob-population.md for the pinned
// study, attribution, and override precedence. Retail formula is unrecovered.
double LevelScaledStatMultiplier(const std::uint16_t level) noexcept
{
    constexpr double        kLevelOneMultiplier = 0.65;
    constexpr std::uint16_t kLowLevelPlateauEnd = 5U;
    constexpr std::uint16_t kFullStrengthLevel  = 12U;

    if (level <= kLowLevelPlateauEnd)
    {
        return kLevelOneMultiplier;
    }
    if (level >= kFullStrengthLevel)
    {
        return 1.0;
    }

    const double t =
        (static_cast<double>(level) - kLowLevelPlateauEnd) /
        (kFullStrengthLevel - kLowLevelPlateauEnd);
    return kLevelOneMultiplier + ((1.0 - kLevelOneMultiplier) * std::pow(t, 1.35));
}

std::uint16_t LevelScaledPrimaryStat(
    const std::uint16_t level,
    const bool          hardProfile) noexcept
{
    return truncateStat(levelScaledRawPrimaryStat(level, hardProfile));
}

std::uint16_t LevelScaledAttack(const std::uint16_t level, const bool hardProfile) noexcept
{
    const std::uint16_t clampedLevel = std::max<std::uint16_t>(level, 1U);
    return truncateStat(
        ((hardProfile ? 26.0 : 24.0) + (clampedLevel * (hardProfile ? 5.0 : 4.4))) *
        LevelScaledStatMultiplier(clampedLevel));
}

std::uint16_t LevelScaledAccuracy(
    const std::uint16_t level,
    const bool          hardProfile) noexcept
{
    const std::uint16_t clampedLevel = std::max<std::uint16_t>(level, 1U);
    return truncateStat(
        (18.0 + (clampedLevel * (hardProfile ? 4.8 : 4.2))) *
        LevelScaledStatMultiplier(clampedLevel));
}

std::uint16_t LevelScaledDefense(const std::uint16_t level, const bool hardProfile) noexcept
{
    const std::uint16_t clampedLevel = std::max<std::uint16_t>(level, 1U);
    return truncateStat(
        ((hardProfile ? 18.0 : 16.0) + (clampedLevel * (hardProfile ? 4.6 : 4.0))) *
        LevelScaledStatMultiplier(clampedLevel));
}

std::uint16_t LevelScaledEvasion(const std::uint16_t level, const bool hardProfile) noexcept
{
    const std::uint16_t clampedLevel = std::max<std::uint16_t>(level, 1U);
    return truncateStat(
        (14.0 + (clampedLevel * (hardProfile ? 4.4 : 4.0))) *
        LevelScaledStatMultiplier(clampedLevel));
}

bool HasNotoriousActorClassMarker(const std::string_view actorClassPath) noexcept
{
    if (actorClassPath.empty())
    {
        return false;
    }
    const std::string_view leaf =
        actorClassPath.substr(actorClassPath.find_last_of('/') + 1);
    return leaf.find("NM") != std::string_view::npos ||
           leaf.find("NmMob") != std::string_view::npos;
}

std::optional<MobParameters> CalculateLevelScaledMobParameters(
    const std::uint16_t     level,
    const MobStatOverrides& poolOverrides,
    const std::uint32_t     placementHpOverride,
    const std::uint32_t     placementMpOverride,
    const std::uint32_t     groupHpOverride,
    const std::uint32_t     groupMpOverride,
    const bool              hardProfile,
    const std::uint32_t     mobRaceId,
    const bool              caster)
{
    constexpr std::uint32_t kMaximum = std::numeric_limits<std::uint16_t>::max();
    if (level == 0U)
    {
        return std::nullopt;
    }

    const auto meaningful = [](const std::optional<std::uint32_t> value) noexcept
    {
        return value.has_value() && *value > 1U;
    };
    for (const std::optional<std::uint32_t> value : {
             poolOverrides.hp,
             poolOverrides.mp,
             poolOverrides.strength,
             poolOverrides.vitality,
             poolOverrides.dexterity,
             poolOverrides.intelligence,
             poolOverrides.mind,
             poolOverrides.piety,
             poolOverrides.attack,
             poolOverrides.accuracy,
             poolOverrides.defense,
             poolOverrides.evasion })
    {
        if (value.has_value() && *value > kMaximum)
        {
            return std::nullopt;
        }
    }

    const std::uint16_t fallbackHp = truncateStat(mobMaxHp(level, mobRaceId));
    const std::uint16_t fallbackMp = truncateStat(mobMaxMp(level, caster));
    const std::uint16_t primary    = LevelScaledPrimaryStat(level, hardProfile);
    const auto          resource   = [&](const std::optional<std::uint32_t> poolValue,
                                         const std::uint32_t                placementValue,
                                         const std::uint32_t                groupValue,
                                         const std::uint16_t                fallback) noexcept -> std::optional<std::uint16_t>
    {
        if (meaningful(poolValue))
        {
            return static_cast<std::uint16_t>(*poolValue);
        }
        if (placementValue > 1U)
        {
            if (placementValue > kMaximum)
            {
                return std::nullopt;
            }
            return static_cast<std::uint16_t>(placementValue);
        }
        if (groupValue > 1U)
        {
            if (groupValue > kMaximum)
            {
                return std::nullopt;
            }
            return static_cast<std::uint16_t>(groupValue);
        }
        return fallback;
    };
    const auto stat = [&](const std::optional<std::uint32_t> poolValue,
                          const std::uint16_t                fallback) noexcept
    {
        return meaningful(poolValue) ? static_cast<std::uint16_t>(*poolValue) : fallback;
    };

    const std::optional<std::uint16_t> hp =
        resource(poolOverrides.hp, placementHpOverride, groupHpOverride, fallbackHp);
    const std::optional<std::uint16_t> mp =
        resource(poolOverrides.mp, placementMpOverride, groupMpOverride, fallbackMp);
    if (!hp.has_value() || !mp.has_value())
    {
        return std::nullopt;
    }

    MobParameters parameters;
    parameters.hpMax         = *hp;
    parameters.mpMax         = *mp;
    parameters.strength      = stat(poolOverrides.strength, primary);
    parameters.vitality      = stat(poolOverrides.vitality, primary);
    parameters.dexterity     = stat(poolOverrides.dexterity, primary);
    parameters.intelligence  = stat(poolOverrides.intelligence, primary);
    parameters.mind          = stat(poolOverrides.mind, primary);
    parameters.piety         = stat(poolOverrides.piety, primary);
    parameters.attack        = stat(poolOverrides.attack, LevelScaledAttack(level, hardProfile));
    parameters.accuracy      = stat(poolOverrides.accuracy, LevelScaledAccuracy(level, hardProfile));
    parameters.defense       = stat(poolOverrides.defense, LevelScaledDefense(level, hardProfile));
    parameters.evasion       = stat(poolOverrides.evasion, LevelScaledEvasion(level, hardProfile));
    parameters.magicAccuracy = LevelScaledAccuracy(level, hardProfile);
    parameters.magicEvasion  = LevelScaledEvasion(level, hardProfile);
    return parameters;
}

std::optional<MobParameters> ResolveMobSpawnParameters(
    const std::uint16_t     level,
    const MobStatOverrides& poolOverrides,
    const std::uint32_t     placementHpOverride,
    const std::uint32_t     placementMpOverride,
    const std::uint32_t     groupHpOverride,
    const std::uint32_t     groupMpOverride,
    const bool              hardProfile,
    const bool              notorious,
    const std::uint32_t     classJobId,
    const std::uint32_t     mobRaceId,
    const std::uint32_t     spellListId)
{
    const MapSettings&           settings   = ActiveMapSettings();
    const bool                   hard       = hardProfile || notorious;
    std::optional<MobParameters> parameters = CalculateLevelScaledMobParameters(
        level,
        poolOverrides,
        placementHpOverride,
        placementMpOverride,
        groupHpOverride,
        groupMpOverride,
        hard,
        mobRaceId,
        isMobCaster(classJobId, mobRaceId, spellListId));
    if (!parameters.has_value())
    {
        return std::nullopt;
    }

    const auto scaleResource = [](const std::uint16_t value, const double mult)
    {
        const double factor = mult < 0.0 ? 1.0 : mult;
        return static_cast<std::uint16_t>(std::clamp(value * factor, 0.0, kResourceMaximum));
    };

    const auto scale = [](const std::uint16_t value, const double mult) noexcept
    {
        const double factor = mult < 0.0 ? 1.0 : mult;
        return truncateStat(static_cast<double>(value) * factor);
    };
    const double hpMult       = notorious ? settings.nmHpMult : settings.mobHpMult;
    const double mpMult       = notorious ? settings.nmMpMult : settings.mobMpMult;
    const double statsMult    = notorious ? settings.nmStatsMult : settings.mobStatsMult;
    parameters->hpMax         = scaleResource(parameters->hpMax, hpMult);
    parameters->mpMax         = scaleResource(parameters->mpMax, mpMult);
    parameters->strength      = scale(parameters->strength, statsMult);
    parameters->vitality      = scale(parameters->vitality, statsMult);
    parameters->dexterity     = scale(parameters->dexterity, statsMult);
    parameters->intelligence  = scale(parameters->intelligence, statsMult);
    parameters->mind          = scale(parameters->mind, statsMult);
    parameters->piety         = scale(parameters->piety, statsMult);
    parameters->attack        = scale(parameters->attack, statsMult);
    parameters->accuracy      = scale(parameters->accuracy, statsMult);
    parameters->defense       = scale(parameters->defense, statsMult);
    parameters->evasion       = scale(parameters->evasion, statsMult);
    parameters->magicAccuracy = scale(parameters->magicAccuracy, statsMult);
    parameters->magicEvasion  = scale(parameters->magicEvasion, statsMult);
    return parameters;
}

} // namespace bahamut::map
