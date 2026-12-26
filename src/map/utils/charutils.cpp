#include "utils/charutils.h"
#include "actor/attribute_medicine.h"

#include "actor/character_state.h"
#include "battle/battle_entity.h"
#include "data/enums/status_effect.h"
#include "map_settings.h"
#include "utils/result_set_columns.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace bahamut::map
{
namespace
{

struct TribeParameters
{
    std::uint8_t strength;
    std::uint8_t vitality;
    std::uint8_t dexterity;
    std::uint8_t intelligence;
    std::uint8_t mind;
    std::uint8_t piety;
    std::uint8_t fireResistance;
    std::uint8_t iceResistance;
    std::uint8_t windResistance;
    std::uint8_t earthResistance;
    std::uint8_t lightningResistance;
    std::uint8_t waterResistance;
};

// Retail tribe stats; resistance columns are reordered to runtime field order.
// xivl-captures:studies/elemen-playguide/derived/race-base-stats.csv:2-16
inline constexpr std::array<TribeParameters, 15> kTribeParameters = { {
    { 16, 15, 14, 16, 13, 16, 16, 13, 15, 15, 15, 16 },
    { 16, 15, 14, 16, 13, 16, 16, 13, 15, 15, 15, 16 },
    { 18, 17, 15, 13, 15, 12, 15, 16, 14, 14, 18, 13 },
    { 14, 13, 18, 17, 12, 16, 12, 14, 18, 17, 14, 15 },
    { 14, 13, 18, 17, 12, 16, 12, 14, 18, 17, 14, 15 },
    { 15, 14, 15, 18, 15, 13, 14, 16, 12, 17, 15, 16 },
    { 15, 14, 15, 18, 15, 13, 14, 16, 12, 17, 15, 16 },
    { 13, 13, 17, 16, 15, 16, 14, 13, 15, 16, 17, 15 },
    { 13, 13, 17, 16, 15, 16, 14, 13, 15, 16, 17, 15 },
    { 12, 12, 15, 16, 17, 18, 17, 12, 16, 17, 15, 12 },
    { 12, 12, 15, 16, 17, 18, 17, 12, 16, 17, 15, 12 },
    { 16, 15, 17, 13, 14, 15, 18, 15, 13, 15, 12, 17 },
    { 13, 12, 16, 14, 18, 17, 13, 18, 15, 14, 16, 14 },
    { 17, 18, 13, 12, 16, 14, 13, 17, 17, 12, 13, 18 },
    { 15, 16, 12, 15, 17, 15, 18, 14, 16, 13, 14, 15 },
} };

inline constexpr std::size_t  kStrengthParameterIndex            = 3;
inline constexpr std::size_t  kVitalityParameterIndex            = 4;
inline constexpr std::size_t  kDexterityParameterIndex           = 5;
inline constexpr std::size_t  kIntelligenceParameterIndex        = 6;
inline constexpr std::size_t  kMindParameterIndex                = 7;
inline constexpr std::size_t  kPietyParameterIndex               = 8;
inline constexpr std::size_t  kFireResistanceParameterIndex      = 9;
inline constexpr std::size_t  kIceResistanceParameterIndex       = 10;
inline constexpr std::size_t  kWindResistanceParameterIndex      = 11;
inline constexpr std::size_t  kEarthResistanceParameterIndex     = 12;
inline constexpr std::size_t  kLightningResistanceParameterIndex = 13;
inline constexpr std::size_t  kWaterResistanceParameterIndex     = 14;
inline constexpr std::size_t  kAccuracyParameterIndex            = 15;
inline constexpr std::size_t  kEvasionParameterIndex             = 16;
inline constexpr std::size_t  kDefenseParameterIndex             = 18;
inline constexpr std::int64_t kPlayerResourceMaximum             = 32767;

struct CurvePoint
{
    std::uint16_t level;
    double        value;
};

// The attribute curve is for a 1.0 class multiplier, before the
// allocated points.
inline constexpr std::array<CurvePoint, 7> kAttributeCurve = { {
    { 1, 21 },
    { 8, 34 },
    { 9, 36 },
    { 20, 62 },
    { 30, 98 },
    { 40, 148 },
    { 50, 205 },
} };

// HP before VIT and MP before PIE, for a 1.0 profile multiplier.
inline constexpr std::array<CurvePoint, 7> kHpCurve = { {
    { 1, 100 },
    { 10, 250 },
    { 20, 470 },
    { 26, 656 },
    { 31, 906 },
    { 40, 1400 },
    { 50, 2100 },
} };

inline constexpr std::array<CurvePoint, 7> kMpCurve = { {
    { 1, 30 },
    { 10, 70 },
    { 20, 130 },
    { 26, 172 },
    { 30, 230 },
    { 40, 700 },
    { 50, 1650 },
} };

// The displayed Attack and rating base of a naked character, before STR.
inline constexpr std::array<CurvePoint, 7> kAttackBaseCurve = { {
    { 1, 53 },
    { 8, 74 },
    { 9, 77 },
    { 20, 115 },
    { 30, 170 },
    { 40, 250 },
    { 50, 340 },
} };

// Expected Defense from gear, a starter set at level 1 to
// about 1000 at level 50.
inline constexpr std::array<CurvePoint, 2> kGearDefenseCurve = { {
    { 1, 30 },
    { 50, 1000 },
} };

inline constexpr double kDefensePerVitality = 0.67;
inline constexpr double kAttackPerStrength  = 2.0 / 3.0;
inline constexpr double kMagicPerLevel      = 4.8;

// Attribute points come from level 10 at 5, plus 1 per level,
// and one attribute holds at most 3, plus 1 per 2 levels past level 10.
inline constexpr int kBonusPointFirstLevel = 10;

// Half-up rounding and flooring of a curve value times a profile multiplier
// are not exact in double: a true 31.5 or 123 can evaluate a hair low. The
// epsilon keeps such exact results on the intended side of the step.
inline constexpr double kRoundingEpsilon = 1e-6;

[[nodiscard]] std::int64_t roundHalfUp(const double value) noexcept
{
    return static_cast<std::int64_t>(std::floor(value + 0.5 + kRoundingEpsilon));
}

[[nodiscard]] std::int64_t floorResource(const double value) noexcept
{
    return static_cast<std::int64_t>(std::floor(value + kRoundingEpsilon));
}

enum AttributeIndex : std::uint8_t
{
    kAttributeStrength,
    kAttributeVitality,
    kAttributeDexterity,
    kAttributeIntelligence,
    kAttributeMind,
    kAttributePiety,
    kAttributeCount
};

struct ClassProfile
{
    ClassId classId;
    double  strength;
    double  vitality;
    double  dexterity;
    double  intelligence;
    double  mind;
    double  piety;
    double  hp;
    double  mp;
    // The two attributes that take the automatic bonus allocation.
    AttributeIndex primary;
    AttributeIndex secondary;
};

// Per-attribute, HP and MP multipliers for the seven combat
// classes. Crafting and gathering classes use the 1.0 default.
inline constexpr std::array<ClassProfile, 7> kClassProfiles = { {
    { ClassId::Pug, 1.08, 0.98, 1.00, 1.06, 0.92, 0.92, 0.98, 1.00, kAttributeStrength, kAttributeIntelligence },
    { ClassId::Gla, 1.06, 1.04, 1.00, 0.90, 1.06, 0.92, 1.00, 1.60, kAttributeStrength, kAttributeMind },
    { ClassId::Mrd, 1.08, 1.08, 0.98, 0.90, 0.90, 0.90, 1.03, 1.00, kAttributeStrength, kAttributeVitality },
    { ClassId::Arc, 1.00, 0.95, 1.08, 0.92, 0.95, 1.08, 0.92, 1.20, kAttributePiety, kAttributeDexterity },
    { ClassId::Lnc, 1.08, 0.98, 1.02, 0.90, 0.92, 1.06, 0.97, 1.00, kAttributeStrength, kAttributePiety },
    { ClassId::Thm, 0.90, 0.92, 0.95, 1.10, 1.00, 1.06, 0.82, 1.60, kAttributeIntelligence, kAttributePiety },
    { ClassId::Cnj, 0.90, 0.95, 0.95, 1.00, 1.10, 1.06, 0.85, 1.60, kAttributeMind, kAttributePiety },
} };

inline constexpr ClassProfile kDefaultClassProfile{
    kNoClassId, 1, 1, 1, 1, 1, 1, 1, 1, kAttributeStrength, kAttributeVitality
};

struct JobBaseClass
{
    ClassId jobId;
    ClassId baseClassId;
};

inline constexpr std::array<JobBaseClass, 7> kJobBaseClasses = { {
    { ClassId::Mnk, ClassId::Pug },
    { ClassId::Pld, ClassId::Gla },
    { ClassId::War, ClassId::Mrd },
    { ClassId::Brd, ClassId::Arc },
    { ClassId::Drg, ClassId::Lnc },
    { ClassId::Blm, ClassId::Thm },
    { ClassId::Whm, ClassId::Cnj },
} };

inline constexpr std::array<ClassId, 11> kNoncombatClassIds = {
    ClassId::Crp, ClassId::Bsm, ClassId::Arm, ClassId::Gsm, ClassId::Ltw, ClassId::Wvr, ClassId::Alc, ClassId::Cul, ClassId::Min, ClassId::Btn, ClassId::Fsh
};

// The base of magic potency, magic accuracy and magic
// evasion, 4.8 per level plus a quarter of the governing attribute.
[[nodiscard]] std::int64_t calculateMagicRatingBase(
    const std::uint16_t level,
    const std::uint16_t attribute) noexcept
{
    return roundHalfUp(kMagicPerLevel * level + attribute / 4.0);
}

// Rescales a current resource pool to a new maximum, preserving its fraction
// of the old maximum. oldMax 0 uses a plain clamp.
[[nodiscard]] std::uint16_t scaleCurrentResource(
    const std::uint16_t current,
    const std::uint16_t oldMax,
    const std::uint16_t newMax,
    const std::uint16_t minimum)
{
    if (oldMax == 0 || current == 0)
    {
        return std::min(current, newMax);
    }

    const auto scaled = static_cast<std::uint64_t>(
        (static_cast<std::uint64_t>(current) * newMax + oldMax / 2) / oldMax);
    return static_cast<std::uint16_t>(
        std::clamp<std::uint64_t>(scaled, minimum, newMax));
}

[[nodiscard]] bool isBonusPointClass(const ClassId classId) noexcept
{
    switch (classId)
    {
        case ClassId::Pug:
        case ClassId::Gla:
        case ClassId::Mrd:
        case ClassId::Arc:
        case ClassId::Lnc:
        case ClassId::Thm:
        case ClassId::Cnj:
            return true;
        default:
            return false;
    }
}

// Returns the profile for a class or its job's base class. Crafting and
// gathering classes get the default profile, and other ids are unsupported.
[[nodiscard]] const ClassProfile* findClassProfile(ClassId classJobId) noexcept
{
    for (const JobBaseClass& job : kJobBaseClasses)
    {
        if (job.jobId == classJobId)
        {
            classJobId = job.baseClassId;
            break;
        }
    }
    for (const ClassProfile& profile : kClassProfiles)
    {
        if (profile.classId == classJobId)
        {
            return &profile;
        }
    }
    if (std::find(kNoncombatClassIds.begin(), kNoncombatClassIds.end(), classJobId) !=
        kNoncombatClassIds.end())
    {
        return &kDefaultClassProfile;
    }
    return nullptr;
}

// Piecewise-linear over the anchors. Levels past the last anchor plateau.
template <std::size_t N>
[[nodiscard]] double interpolateCurve(
    const std::array<CurvePoint, N>& anchors,
    const std::uint16_t              level) noexcept
{
    if (level <= anchors.front().level)
    {
        return anchors.front().value;
    }
    for (std::size_t index = 1; index < N; ++index)
    {
        const CurvePoint& low  = anchors[index - 1];
        const CurvePoint& high = anchors[index];
        if (level <= high.level)
        {
            return low.value + (high.value - low.value) * (level - low.level) /
                                   static_cast<double>(high.level - low.level);
        }
    }
    return anchors.back().value;
}

struct UnsignedField
{
    bool          valid  = false;
    bool          isNull = false;
    std::uint64_t value  = 0;
};

[[nodiscard]] UnsignedField readUnsigned(
    const db::ResultSet& result,
    const char*          column)
{
    if (!HasColumn(result, column))
    {
        return {};
    }

    if (result.IsNull(column))
    {
        return { true, true, 0 };
    }

    const std::int64_t signedValue = result.Get<std::int64_t>(column);
    if (signedValue < 0)
    {
        return {};
    }

    const std::uint64_t unsignedValue = result.Get<std::uint64_t>(column);
    if (signedValue == 0 && unsignedValue > static_cast<std::uint64_t>(
                                                std::numeric_limits<std::int64_t>::max()))
    {
        return { true, false, unsignedValue };
    }

    return { true, false, static_cast<std::uint64_t>(signedValue) };
}

} // namespace

std::optional<PlayerResourceGrowth> CalculatePlayerResourceGrowth(
    const ClassId       classJobId,
    const std::uint16_t level)
{
    if (classJobId == kNoClassId)
    {
        return PlayerResourceGrowth{};
    }

    const ClassProfile* profile = findClassProfile(classJobId);
    if (profile == nullptr)
    {
        return std::nullopt;
    }

    const double attribute = interpolateCurve(kAttributeCurve, level);
    return PlayerResourceGrowth{
        floorResource(interpolateCurve(kHpCurve, level) * profile->hp),
        floorResource(interpolateCurve(kMpCurve, level) * profile->mp),
        roundHalfUp(attribute * profile->vitality),
        roundHalfUp(attribute * profile->piety),
    };
}

ExpectedStats CalculateExpectedStats(
    const ClassId       classJobId,
    const std::uint16_t level)
{
    const ClassProfile* found   = findClassProfile(classJobId);
    const ClassProfile& profile = found != nullptr ? *found : kDefaultClassProfile;
    const std::uint16_t clamped = std::max<std::uint16_t>(level, 1);

    // The class takes half its points on the primary attribute and the rest
    // on the secondary, each held to the per-attribute cap. Leftover points
    // fall to VIT, STR, DEX, MND, PIE, then INT.
    std::array<int, kAttributeCount> allocated{};
    if (clamped >= kBonusPointFirstLevel)
    {
        const int points             = 5 + (clamped - kBonusPointFirstLevel);
        const int cap                = 3 + (clamped - kBonusPointFirstLevel) / 2;
        allocated[profile.primary]   = std::min(cap, (points + 1) / 2);
        allocated[profile.secondary] = std::min(cap, points - allocated[profile.primary]);
        int left                     = points - allocated[profile.primary] - allocated[profile.secondary];
        for (const AttributeIndex attribute : { kAttributeVitality,
                                                kAttributeStrength,
                                                kAttributeDexterity,
                                                kAttributeMind,
                                                kAttributePiety,
                                                kAttributeIntelligence })
        {
            const int add = std::min(cap - allocated[attribute], left);
            if (add > 0)
            {
                allocated[attribute] += add;
                left -= add;
            }
        }
    }

    const double curve    = interpolateCurve(kAttributeCurve, clamped);
    const auto   expected = [&](const double multiplier, const AttributeIndex attribute)
    {
        return static_cast<std::int32_t>(roundHalfUp(curve * multiplier + allocated[attribute]));
    };

    ExpectedStats stats;
    stats.strength     = expected(profile.strength, kAttributeStrength);
    stats.vitality     = expected(profile.vitality, kAttributeVitality);
    stats.dexterity    = expected(profile.dexterity, kAttributeDexterity);
    stats.intelligence = expected(profile.intelligence, kAttributeIntelligence);
    stats.mind         = expected(profile.mind, kAttributeMind);
    stats.piety        = expected(profile.piety, kAttributePiety);
    stats.attack       = interpolateCurve(kAttackBaseCurve, clamped) + stats.strength * kAttackPerStrength;
    stats.gearDefense  = interpolateCurve(kGearDefenseCurve, clamped);
    stats.defense      = stats.gearDefense + kDefensePerVitality * stats.vitality;
    stats.magic        = kMagicPerLevel * clamped;

    const double reference     = static_cast<double>(clamped) - 1.0;
    stats.expectedWeaponDamage = 7.0 + reference + 0.012 * reference * reference;
    return stats;
}

std::optional<PlayerResourceMaximums> CalculatePlayerResourceMaximums(
    const ClassId       classJobId,
    const std::uint16_t level,
    const std::int64_t  vitality,
    const std::int64_t  piety)
{
    if (classJobId == kNoClassId)
    {
        return std::nullopt;
    }
    const std::optional<PlayerResourceGrowth> growth =
        CalculatePlayerResourceGrowth(classJobId, level);
    if (!growth.has_value())
    {
        return std::nullopt;
    }

    // Vitality and piety are raw totals supplied by the caller, including
    // the class curve. Keep the sums wide until direct bonuses are added.
    return PlayerResourceMaximums{
        growth->hp + vitality,
        growth->mp + piety
    };
}

bool RecalculatePlayerParameters(
    CharacterCore&                character,
    const PlayerEquipmentBonuses& equipment,
    const PlayerTraitBonuses&     traits) noexcept
{
    if (character.tribe == 0 || character.tribe > kTribeParameters.size())
    {
        return false;
    }

    const std::optional<std::uint16_t> storedLevel =
        character.classLevels.GetLevelForClassId(character.parameters.mainSkill);
    if (!storedLevel.has_value())
    {
        return false;
    }

    if (ClassIdValue(character.currentJob) > std::numeric_limits<std::uint8_t>::max())
    {
        return false;
    }

    const std::uint16_t level      = std::max<std::uint16_t>(*storedLevel, 1);
    const ClassId       classJobId = character.currentJob == kNoClassId
                                         ? character.parameters.mainSkill
                                         : character.currentJob;
    const ClassProfile* profile    = findClassProfile(classJobId);
    if (profile == nullptr)
    {
        return false;
    }

    // Growth supplies the full attributes; tribe rows supply resistances.
    const TribeParameters& tribe       = kTribeParameters[character.tribe - 1];
    const double           curve       = interpolateCurve(kAttributeCurve, level);
    const auto             roundedBase = [curve](
                                             const double        multiplier,
                                             const std::uint32_t spent) -> std::int64_t
    {
        return roundHalfUp(
            curve * multiplier +
            static_cast<double>(spent));
    };
    const auto addAttribute = [&roundedBase](
                                  const double        multiplier,
                                  const std::uint32_t spent,
                                  const std::int32_t  bonus) -> std::optional<std::uint16_t>
    {
        const std::int64_t value = roundedBase(multiplier, spent);
        if (value > std::numeric_limits<std::uint16_t>::max())
        {
            return std::nullopt;
        }
        return static_cast<std::uint16_t>(std::clamp<std::int64_t>(
            value + bonus, 0, std::numeric_limits<std::uint16_t>::max()));
    };

    const CharacterAttributeAllocation& allocation = character.attributeAllocation;

    const std::optional<std::uint16_t> strength =
        addAttribute(profile->strength, allocation.strength, equipment.strength);
    const std::optional<std::uint16_t> vitality =
        addAttribute(profile->vitality, allocation.vitality, equipment.vitality);
    const std::optional<std::uint16_t> dexterity =
        addAttribute(profile->dexterity, allocation.dexterity, equipment.dexterity);
    const std::optional<std::uint16_t> intelligence =
        addAttribute(profile->intelligence, allocation.intelligence, equipment.intelligence);
    const std::optional<std::uint16_t> mind =
        addAttribute(profile->mind, allocation.mind, equipment.mind);
    const std::optional<std::uint16_t> piety =
        addAttribute(profile->piety, allocation.piety, equipment.piety);
    if (!strength.has_value() || !vitality.has_value() || !dexterity.has_value() ||
        !intelligence.has_value() || !mind.has_value() || !piety.has_value())
    {
        return false;
    }

    const std::optional<PlayerResourceGrowth> growth =
        CalculatePlayerResourceGrowth(classJobId, level);
    if (!growth.has_value())
    {
        return false;
    }
    // Negative gear offsets the attribute total before the displayed value
    // clamps at zero, so the resource sums use the unclamped totals.
    const std::int64_t rawVitality =
        roundedBase(profile->vitality, allocation.vitality) + equipment.vitality;
    const std::int64_t rawPiety =
        roundedBase(profile->piety, allocation.piety) + equipment.piety;
    const PlayerResourceMaximums maximums{
        growth->hp + rawVitality,
        growth->mp + rawPiety
    };

    // PLAYER_HP_MULT, PLAYER_MP_MULT, and PLAYER_STATS_MULT Battle System
    // Adjustments scale the final parameters. A negative multiplier is ignored.
    const MapSettings& battleTuning = ActiveMapSettings();
    const auto         scaleStat    = [&battleTuning](const std::uint16_t value) noexcept
    {
        const double mult = battleTuning.playerStatsMult < 0.0 ? 1.0 : battleTuning.playerStatsMult;
        return static_cast<std::uint16_t>(
            std::min<double>(static_cast<double>(value) * mult, 65535.0));
    };
    const std::uint16_t scaledDexterity = scaleStat(*dexterity);

    CharacterParameters& parameters = character.parameters;
    parameters.mainSkillLevel       = level;
    parameters.strength             = scaleStat(*strength);
    parameters.vitality             = scaleStat(*vitality);
    parameters.dexterity            = scaledDexterity;
    parameters.intelligence         = scaleStat(*intelligence);
    parameters.mind                 = scaleStat(*mind);
    parameters.piety                = scaleStat(*piety);
    const auto addBonus             = [](const std::int64_t base, const std::int32_t bonus, const std::int64_t minimum = 0)
    {
        return static_cast<std::uint16_t>(std::clamp<std::int64_t>(
            base + bonus, minimum, std::numeric_limits<std::uint16_t>::max()));
    };
    parameters.fireResistance      = addBonus(tribe.fireResistance, equipment.fireResistance);
    parameters.iceResistance       = addBonus(tribe.iceResistance, equipment.iceResistance);
    parameters.windResistance      = addBonus(tribe.windResistance, equipment.windResistance);
    parameters.earthResistance     = addBonus(tribe.earthResistance, equipment.earthResistance);
    parameters.lightningResistance = addBonus(tribe.lightningResistance, equipment.lightningResistance);
    parameters.waterResistance     = addBonus(tribe.waterResistance, equipment.waterResistance);
    const auto addResourceBonus    = [](const std::int64_t base, const std::int64_t minimum)
    {
        return static_cast<std::uint16_t>(std::clamp<std::int64_t>(
            base, minimum, kPlayerResourceMaximum));
    };
    const std::int64_t physicalBase = roundHalfUp(interpolateCurve(kAttackBaseCurve, level));
    // Trait values join the equipment totals, ahead of the percentage layers.
    parameters.accuracy          = addBonus(physicalBase, equipment.accuracy + traits.accuracy);
    parameters.evasion           = addBonus(physicalBase, equipment.evasion + traits.evasion);
    parameters.defense           = addBonus(0, equipment.defense + traits.defense);
    parameters.attack            = addBonus(physicalBase, equipment.attack + traits.attack);
    parameters.criticalHitRating = addBonus(0, equipment.criticalHitRating);
    // Only traits feed the physical crit bonus. Food layers on top of the attack power afterwards.
    parameters.physicalCritRatingBonus = addBonus(0, traits.criticalHitRating);
    parameters.criticalHitEvasion      = addBonus(0, equipment.criticalHitEvasion + traits.criticalHitEvasion);
    parameters.criticalHitAttackPower  = addBonus(0, equipment.criticalHitAttackPower + traits.criticalHitAttackPower);
    parameters.criticalHitResilience   = addBonus(0, equipment.criticalHitResilience + traits.criticalHitResilience);
    parameters.magicCritPotency        = addBonus(0, equipment.magicCritPotency + traits.magicCritPotency);
    parameters.parry                   = addBonus(0, equipment.parry + traits.parry);
    parameters.blockRate               = addBonus(0, equipment.blockRate + traits.blockRate);
    parameters.storeTp                 = addBonus(0, equipment.storeTp + traits.storeTp);
    parameters.magicAccuracy =
        addBonus(calculateMagicRatingBase(level, parameters.mind), equipment.magicAccuracy + traits.magicAccuracy);
    parameters.magicEvasion =
        addBonus(calculateMagicRatingBase(level, parameters.piety), equipment.magicEvasion);
    // Attack magic potency uses the magic rating base with INT.
    parameters.attackMagicPotency =
        addBonus(calculateMagicRatingBase(level, parameters.intelligence), equipment.attackMagicPotency + traits.attackMagicPotency);
    // Spells add their own level and INT terms, so combat retains the bonus separately.
    parameters.attackMagicPotencyBonus = addBonus(0, equipment.attackMagicPotency + traits.attackMagicPotency);
    parameters.healingMagicPotency =
        addBonus(calculateMagicRatingBase(level, parameters.mind), equipment.healingMagicPotency + traits.healingMagicPotency);
    parameters.enhancementMagicPotency =
        addBonus(calculateMagicRatingBase(level, parameters.vitality), equipment.enhancementMagicPotency + traits.enhancementMagicPotency);
    parameters.enfeeblingMagicPotency =
        addBonus(calculateMagicRatingBase(level, parameters.piety), equipment.enfeeblingMagicPotency + traits.enfeeblingMagicPotency);

    parameters.craftsmanship      = addBonus(0, equipment.craftsmanship);
    parameters.magicCraftsmanship = addBonus(0, equipment.magicCraftsmanship);
    parameters.control            = addBonus(0, equipment.control);
    parameters.gathering          = addBonus(0, equipment.gathering);
    parameters.output             = addBonus(0, equipment.output);
    parameters.perception         = addBonus(0, equipment.perception);

    const auto statusTier = [&character](const bahamut::StatusEffect id)
    {
        const auto found = std::find_if(character.statusEffects.begin(), character.statusEffects.end(), [id](const auto& row)
                                        {
                                            return row.statusId == static_cast<std::uint32_t>(id);
                                        });
        return found == character.statusEffects.end() ? 0U : std::max<unsigned>(found->tier, 1U);
    };
    const auto fireTier  = statusTier(bahamut::StatusEffect::FistsOfFire);
    const auto earthTier = statusTier(bahamut::StatusEffect::FistsOfEarth);
    const bool weakness  = statusTier(bahamut::StatusEffect::Weakness) != 0U;
    const bool brink     = statusTier(bahamut::StatusEffect::BrinkOfDeath) != 0U;
    const bool hpBoost   = statusTier(bahamut::StatusEffect::HpBoost) != 0U;
    // Party bonuses: percent of the shared base for HP and MP, and of the
    // pre-layer accuracy ratings. Each delta truncates on its own.
    const bool         comradery            = statusTier(bahamut::StatusEffect::Comradery) != 0U;
    const bool         numbers              = statusTier(bahamut::StatusEffect::StrengthInNumbers) != 0U;
    const std::int64_t partyResourcePercent = (comradery ? 5 : 0) + (numbers ? 10 : 0);
    const auto         partyRating          = [](const std::uint16_t value, const std::int64_t percent)
    {
        return static_cast<std::uint16_t>(std::min<std::int64_t>(
            value + value * percent / 100, UINT16_MAX));
    };
    parameters.accuracy = partyRating(parameters.accuracy, (comradery ? 10 : 0) + (numbers ? 12 : 0));
    parameters.magicAccuracy =
        partyRating(parameters.magicAccuracy, (comradery ? 5 : 0) + (numbers ? 10 : 0));
    // Each layer uses the same base and truncates its own delta before addition.
    const auto battleLayer = [brink](const std::uint16_t base, const unsigned tier)
    {
        const std::int64_t bonus = tier == 0U ? 0 : base * (tier == 2U ? 25 : 20) / 100;
        return static_cast<std::uint16_t>(std::min<std::int64_t>(
            base + bonus - (brink ? base / 2 : 0), UINT16_MAX));
    };
    parameters.attack  = battleLayer(parameters.attack, fireTier);
    parameters.defense = battleLayer(parameters.defense, earthTier);
    if (brink)
    {
        for (auto* value : { &parameters.attackMagicPotency, &parameters.attackMagicPotencyBonus, &parameters.healingMagicPotency, &parameters.enhancementMagicPotency, &parameters.enfeeblingMagicPotency, &parameters.fireResistance, &parameters.iceResistance, &parameters.windResistance, &parameters.earthResistance, &parameters.lightningResistance, &parameters.waterResistance })
        {
            *value = battleLayer(*value, 0U);
        }
    }
    const auto resourceLayer = [weakness, brink, partyResourcePercent](const std::int64_t base, const bool boost)
    {
        const auto positiveBase = std::max<std::int64_t>(base, 0);
        return base + (boost ? positiveBase / 4 : 0) - (weakness ? positiveBase / 4 : 0) -
               (brink ? positiveBase / 2 : 0) + positiveBase * partyResourcePercent / 100;
    };
    const double hpMult = battleTuning.playerHpMult < 0.0 ? 1.0 : battleTuning.playerHpMult;
    const double mpMult = battleTuning.playerMpMult < 0.0 ? 1.0 : battleTuning.playerMpMult;
    // Equipment HP/MP are part of the resource modifier before the actor
    // multiplier, matching the source modifier dependency order.
    const std::int64_t scaledHpMax =
        static_cast<std::int64_t>(static_cast<double>(resourceLayer(maximums.hpMax + equipment.hp, hpBoost)) * hpMult);
    const std::int64_t scaledMpMax =
        static_cast<std::int64_t>(static_cast<double>(resourceLayer(maximums.mpMax + equipment.mp, false)) * mpMult);
    const std::uint16_t oldHpMax = parameters.hpMax;
    const std::uint16_t oldMpMax = parameters.mpMax;
    parameters.hpMax             = addResourceBonus(scaledHpMax, 1);
    parameters.mpMax             = addResourceBonus(scaledMpMax, 0);

    // Preserve the current fraction when level, job, or gear changes a maximum.
    // oldMax 0 uses a plain clamp.
    parameters.hp = scaleCurrentResource(parameters.hp, oldHpMax, parameters.hpMax, 1);
    parameters.mp = scaleCurrentResource(parameters.mp, oldMpMax, parameters.mpMax, 0);

    auto& general                               = character.battleTemp.generalParameters;
    general[kStrengthParameterIndex]            = parameters.strength;
    general[kVitalityParameterIndex]            = parameters.vitality;
    general[kDexterityParameterIndex]           = parameters.dexterity;
    general[kIntelligenceParameterIndex]        = parameters.intelligence;
    general[kMindParameterIndex]                = parameters.mind;
    general[kPietyParameterIndex]               = parameters.piety;
    general[kFireResistanceParameterIndex]      = parameters.fireResistance;
    general[kIceResistanceParameterIndex]       = parameters.iceResistance;
    general[kWindResistanceParameterIndex]      = parameters.windResistance;
    general[kEarthResistanceParameterIndex]     = parameters.earthResistance;
    general[kLightningResistanceParameterIndex] = parameters.lightningResistance;
    general[kWaterResistanceParameterIndex]     = parameters.waterResistance;
    general[kAccuracyParameterIndex]            = parameters.accuracy;
    general[kEvasionParameterIndex]             = parameters.evasion;
    general[kDefenseParameterIndex]             = parameters.defense;
    general[17]                                 = parameters.attack;
    general[23]                                 = parameters.attackMagicPotency;
    general[24]                                 = parameters.healingMagicPotency;
    general[25]                                 = parameters.enhancementMagicPotency;
    general[26]                                 = parameters.enfeeblingMagicPotency;
    general[27]                                 = parameters.magicAccuracy;
    general[28]                                 = parameters.magicEvasion;
    general[29]                                 = parameters.craftsmanship;
    general[30]                                 = parameters.magicCraftsmanship;
    general[31]                                 = parameters.control;
    general[32]                                 = parameters.gathering;
    general[33]                                 = parameters.output;
    general[34]                                 = parameters.perception;
    return true;
}

namespace
{

std::uint16_t* foodParameterField(CharacterParameters& parameters, std::uint32_t modifierId) noexcept
{
    switch (modifierId)
    {
        case 0U:
            return &parameters.hpMax;
        case 1U:
            return &parameters.mpMax;
        case 3U:
            return &parameters.strength;
        case 4U:
            return &parameters.vitality;
        case 5U:
            return &parameters.dexterity;
        case 6U:
            return &parameters.intelligence;
        case 7U:
            return &parameters.mind;
        case 8U:
            return &parameters.piety;
        case 15U:
            return &parameters.accuracy;
        case 16U:
            return &parameters.evasion;
        case 17U:
            return &parameters.attack;
        case 18U:
            return &parameters.defense;
        case 19U:
            return &parameters.criticalHitRating;
        case 21U:
            return &parameters.criticalHitAttackPower;
        case 23U:
            return &parameters.attackMagicPotency;
        case 24U:
            return &parameters.healingMagicPotency;
        case 27U:
            return &parameters.magicAccuracy;
        case 28U:
            return &parameters.magicEvasion;
        case 29U:
            return &parameters.craftsmanship;
        case 30U:
            return &parameters.magicCraftsmanship;
        case 31U:
            return &parameters.control;
        case 32U:
            return &parameters.gathering;
        case 33U:
            return &parameters.output;
        case 34U:
            return &parameters.perception;
        default:
            return nullptr;
    }
}

void syncFoodParameters(CharacterCore& character, std::uint16_t oldHpMax, std::uint16_t oldMpMax) noexcept
{
    auto& parameters = character.parameters;
    parameters.hp    = scaleCurrentResource(parameters.hp, oldHpMax, parameters.hpMax, 1);
    parameters.mp    = scaleCurrentResource(parameters.mp, oldMpMax, parameters.mpMax, 0);
    for (std::uint32_t id = 0; id < character.battleTemp.generalParameters.size(); ++id)
    {
        if (const auto* value = foodParameterField(parameters, id))
        {
            character.battleTemp.generalParameters[id] = *value;
        }
    }
}

std::uint16_t* foodBonusField(CharacterParameters& parameters, const std::uint32_t modifierId) noexcept
{
    return modifierId == 23U ? &parameters.attackMagicPotencyBonus : foodParameterField(parameters, modifierId);
}

// Consumables apply after status scaling. Track the displayed increment separately
// because the full rating can clip before the combat bonus does.
std::uint16_t applyConsumableAttackMagicPotency(
    CharacterParameters& parameters, const CharacterParameters& previous) noexcept
{
    const auto amount             = calculateMagicRatingBase(parameters.mainSkillLevel, parameters.intelligence) -
                                    calculateMagicRatingBase(previous.mainSkillLevel, previous.intelligence) +
                                    parameters.attackMagicPotencyBonus - previous.attackMagicPotencyBonus;
    parameters.attackMagicPotency = static_cast<std::uint16_t>(std::clamp<std::int64_t>(
        previous.attackMagicPotency + amount, 0, UINT16_MAX));
    return static_cast<std::uint16_t>(parameters.attackMagicPotency - previous.attackMagicPotency);
}

} // namespace

std::optional<std::uint16_t> PlayerFoodParameter(
    const CharacterParameters& parameters, std::uint32_t modifierId) noexcept
{
    auto        copy  = parameters;
    const auto* value = foodBonusField(copy, modifierId);
    return value ? std::optional(*value) : std::nullopt;
}

void ClearPlayerFoodBonuses(CharacterCore& character) noexcept
{
    for (const auto& bonus : character.foodBonuses)
    {
        if (auto* value = foodBonusField(character.parameters, bonus.modifierId))
        {
            *value = static_cast<std::uint16_t>(std::clamp<std::int64_t>(
                static_cast<std::int64_t>(*value) - bonus.amount, bonus.modifierId == 0 ? 1 : 0, UINT16_MAX));
        }
        character.parameters.attackMagicPotency -= bonus.attackMagicPotencyApplied;
    }
    character.foodBonuses.clear();
}

bool ApplyPlayerFoodBonuses(CharacterCore& character, std::span<const CharacterFoodBonus> bonuses, const CharacterParameters& previous)
{
    if (!character.foodBonuses.empty())
    {
        return false;
    }
    for (const auto& bonus : bonuses)
    {
        if (!foodBonusField(character.parameters, bonus.modifierId) || bonus.amount < 0)
        {
            return false;
        }
    }
    for (const auto& bonus : bonuses)
    {
        const auto previousParameters = character.parameters;
        auto*      value              = foodBonusField(character.parameters, bonus.modifierId);
        const auto before             = *value;
        const auto maximum            = bonus.modifierId <= 1 ? kPlayerResourceMaximum : UINT16_MAX;
        *value                        = static_cast<std::uint16_t>(std::min<std::int64_t>(
            static_cast<std::int64_t>(*value) + bonus.amount, maximum));
        const auto potencyApplied     = applyConsumableAttackMagicPotency(character.parameters, previousParameters);
        character.foodBonuses.push_back({ bonus.modifierId, static_cast<std::int32_t>(*value) - before, potencyApplied });
    }
    character.parameters.hp = previous.hp;
    character.parameters.mp = previous.mp;
    syncFoodParameters(character, previous.hpMax, previous.mpMax);
    return true;
}

void ClearPlayerAttributeMedicineBonuses(CharacterCore& character) noexcept
{
    for (const auto& bonus : character.attributeMedicineBonuses)
    {
        const auto* family = FindAttributeMedicineFamily(bonus.statusId);
        if (family == nullptr)
        {
            continue;
        }
        const auto subtract = [&](const std::uint32_t modifier, const std::uint16_t applied)
        {
            if (auto* value = foodBonusField(character.parameters, modifier))
            {
                *value = static_cast<std::uint16_t>(std::clamp<std::int64_t>(
                    static_cast<std::int64_t>(*value) - applied, modifier == 0U ? 1 : 0, UINT16_MAX));
            }
        };
        subtract(family->primaryModifier, bonus.primaryApplied);
        if (family->secondaryModifier)
        {
            subtract(*family->secondaryModifier, bonus.secondaryApplied);
        }
        character.parameters.attackMagicPotency -= bonus.attackMagicPotencyApplied;
    }
    character.attributeMedicineBonuses = {};
}

bool ApplyPlayerAttributeMedicineBonuses(
    CharacterCore& character, const CharacterParameters& previous, const std::uint64_t nowMillis)
{
    if (std::any_of(character.attributeMedicineBonuses.begin(), character.attributeMedicineBonuses.end(), [](const auto& bonus)
                    {
                        return bonus.statusId != 0U;
                    }))
    {
        return false;
    }
    auto                                         nextParameters = character.parameters;
    decltype(character.attributeMedicineBonuses) nextBonuses{};
    for (std::size_t index = 0; index < kAttributeMedicineFamilies.size(); ++index)
    {
        const auto&                  family   = kAttributeMedicineFamilies[index];
        const CharacterStatusEffect* selected = nullptr;
        for (const auto& row : character.statusEffects)
        {
            if (row.statusId == family.statusId)
            {
                if (selected != nullptr)
                {
                    return false;
                }
                selected = &row;
            }
        }
        if (selected == nullptr)
        {
            continue;
        }
        const auto amounts = DecodeAttributeMedicineRow(*selected);
        if (!amounts)
        {
            return false;
        }
        if (nowMillis >= selected->extra)
        {
            continue;
        }
        const auto previousParameters = nextParameters;
        auto&      bonus              = nextBonuses[index];
        bonus.statusId                = family.statusId;
        bonus.primaryRequested        = amounts->primary;
        bonus.secondaryRequested      = amounts->secondary;
        const auto add                = [&](const std::uint32_t modifier, const std::uint32_t amount)
            -> std::optional<std::uint16_t>
        {
            auto* value = foodBonusField(nextParameters, modifier);
            if (value == nullptr)
            {
                return std::nullopt;
            }
            const auto before  = *value;
            const auto maximum = modifier == 0U ? kPlayerResourceMaximum : UINT16_MAX;
            if ((modifier == 0U && before == 0U) || before > maximum)
            {
                return std::nullopt;
            }
            *value = static_cast<std::uint16_t>(std::min<std::int64_t>(
                static_cast<std::int64_t>(*value) + amount, maximum));
            return static_cast<std::uint16_t>(*value - before);
        };
        const auto primary = add(family.primaryModifier, amounts->primary);
        if (!primary)
        {
            return false;
        }
        bonus.primaryApplied = *primary;
        if (family.secondaryModifier)
        {
            const auto secondary = add(*family.secondaryModifier, amounts->secondary);
            if (!secondary)
            {
                return false;
            }
            bonus.secondaryApplied = *secondary;
        }
        bonus.attackMagicPotencyApplied = applyConsumableAttackMagicPotency(nextParameters, previousParameters);
    }
    character.parameters               = nextParameters;
    character.attributeMedicineBonuses = nextBonuses;
    character.parameters.hp            = previous.hp;
    character.parameters.mp            = previous.mp;
    syncFoodParameters(character, previous.hpMax, previous.mpMax);
    return true;
}

std::int32_t PlayerAttributeMedicineModifier(
    const CharacterCore& character, const std::uint32_t modifierId, const std::uint64_t nowMillis) noexcept
{
    std::int32_t amount = 0;
    for (const auto& bonus : character.attributeMedicineBonuses)
    {
        const auto* family = FindAttributeMedicineFamily(bonus.statusId);
        if (family == nullptr)
        {
            continue;
        }
        const auto row = std::find_if(character.statusEffects.begin(), character.statusEffects.end(), [&](const auto& candidate)
                                      {
                                          return candidate.statusId == family->statusId;
                                      });
        if (std::count_if(character.statusEffects.begin(), character.statusEffects.end(), [&](const auto& candidate)
                          {
                              return candidate.statusId == family->statusId;
                          }) != 1 ||
            row == character.statusEffects.end() || !AttributeMedicineRowIsActive(*row, nowMillis))
        {
            continue;
        }
        const auto requested = DecodeAttributeMedicineRow(*row);
        if (requested->primary != bonus.primaryRequested || requested->secondary != bonus.secondaryRequested)
        {
            continue;
        }
        if (modifierId == family->primaryModifier)
        {
            amount += bonus.primaryApplied;
        }
        if (family->secondaryModifier && modifierId == *family->secondaryModifier)
        {
            amount += bonus.secondaryApplied;
        }
    }
    return amount;
}

void CopyPlayerParametersToBattleEntity(
    const CharacterParameters& parameters,
    BattleEntity&              entity) noexcept
{
    entity.strength                = parameters.strength;
    entity.vitality                = parameters.vitality;
    entity.dexterity               = parameters.dexterity;
    entity.intelligence            = parameters.intelligence;
    entity.mind                    = parameters.mind;
    entity.piety                   = parameters.piety;
    entity.fireResistance          = parameters.fireResistance;
    entity.iceResistance           = parameters.iceResistance;
    entity.windResistance          = parameters.windResistance;
    entity.earthResistance         = parameters.earthResistance;
    entity.lightningResistance     = parameters.lightningResistance;
    entity.waterResistance         = parameters.waterResistance;
    entity.accuracy                = parameters.accuracy;
    entity.evasion                 = parameters.evasion;
    entity.attack                  = parameters.attack;
    entity.defense                 = parameters.defense;
    entity.criticalHitRating       = parameters.criticalHitRating;
    entity.attackMagicPotency      = parameters.attackMagicPotency;
    entity.attackMagicPotencyBonus = parameters.attackMagicPotencyBonus;
    entity.healingMagicPotency     = parameters.healingMagicPotency;
    entity.enhancementMagicPotency = parameters.enhancementMagicPotency;
    entity.enfeeblingMagicPotency  = parameters.enfeeblingMagicPotency;
    entity.magicAccuracy           = parameters.magicAccuracy;
    entity.criticalHitAttackPower  = parameters.criticalHitAttackPower;
    entity.criticalHitResilience   = parameters.criticalHitResilience;
    entity.craftsmanship           = parameters.craftsmanship;
    entity.magicCraftsmanship      = parameters.magicCraftsmanship;
    entity.control                 = parameters.control;
    entity.gathering               = parameters.gathering;
    entity.output                  = parameters.output;
    entity.perception              = parameters.perception;
    entity.magicEvasion            = parameters.magicEvasion;
}

bool LevelGrowthResult::Succeeded() const
{
    return error == LevelGrowthError::None && dbStatus.Succeeded();
}

LevelGrowthResult QueryLevelGrowth::GetLevelGrowth()
{
    std::unique_ptr<db::ResultSet> result =
        db::PreparedStmt(std::string(kGetExpBaseSql));
    if (result == nullptr)
    {
        return {
            LevelGrowthError::QueryFailed,
            { db::DbError::QueryFailed, "exp_level_growth query failed" },
            {}
        };
    }

    LevelGrowthResult loaded;
    std::size_t       expectedLevel = 1;
    while (result->Next())
    {
        if (expectedLevel > kLevelGrowthCount)
        {
            loaded.error    = LevelGrowthError::InvalidRow;
            loaded.dbStatus = {
                db::DbError::QueryFailed,
                "exp_level_growth query returned too many rows"
            };
            loaded.growth = {};
            return loaded;
        }

        const UnsignedField level             = readUnsigned(*result, "level");
        const UnsignedField expToNext         = readUnsigned(*result, "exp_to_next_level");
        const UnsignedField bonus             = readUnsigned(*result, "physical_bonus_point");
        const UnsignedField cap               = readUnsigned(*result, "physical_bonus_max_per_attribute");
        const bool          expectedBonusNull = expectedLevel < 10;
        if (!level.valid || level.isNull || level.value < 1 || level.value > kMaxSkillLevel ||
            level.value != expectedLevel || !expToNext.valid || expToNext.isNull ||
            expToNext.value == 0 || expToNext.value > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) || !bonus.valid || !cap.valid ||
            bonus.isNull != expectedBonusNull || cap.isNull != expectedBonusNull ||
            (!bonus.isNull &&
             (bonus.value == 0 || bonus.value > std::numeric_limits<std::uint8_t>::max())) ||
            (!cap.isNull &&
             (cap.value == 0 || cap.value > std::numeric_limits<std::uint8_t>::max())))
        {
            loaded.error    = LevelGrowthError::InvalidRow;
            loaded.dbStatus = {
                db::DbError::QueryFailed,
                "exp_level_growth query returned an invalid row"
            };
            loaded.growth = {};
            return loaded;
        }

        LevelGrowthEntry& entry = loaded.growth.entries[expectedLevel - 1];
        entry.level             = static_cast<std::int16_t>(level.value);
        entry.expToNext         = static_cast<std::int32_t>(expToNext.value);
        entry.bonus             = bonus.isNull
                                      ? std::nullopt
                                      : std::optional<std::int32_t>(static_cast<std::int32_t>(bonus.value));
        entry.cap               = cap.isNull
                                      ? std::nullopt
                                      : std::optional<std::int32_t>(static_cast<std::int32_t>(cap.value));

        ++expectedLevel;
    }

    if (expectedLevel != kLevelGrowthCount + 1 || !loaded.growth.Valid())
    {
        loaded.error    = expectedLevel != kLevelGrowthCount + 1
                              ? LevelGrowthError::Incomplete
                              : LevelGrowthError::InvalidRow;
        loaded.dbStatus = {
            db::DbError::QueryFailed,
            "exp_level_growth must define all 50 levels"
        };
        loaded.growth = {};
        return loaded;
    }

    return loaded;
}

std::optional<CharacterBonusPolicy> GetCharacterBonusPolicy(
    const LevelGrowth& growth,
    const ClassId      classId,
    const std::int16_t level) noexcept
{
    if (!isBonusPointClass(classId))
    {
        return std::nullopt;
    }

    const LevelGrowthEntry* entry = growth.ForLevel(level);
    if (entry == nullptr || !entry->bonus.has_value() || !entry->cap.has_value())
    {
        return std::nullopt;
    }
    return CharacterBonusPolicy{ *entry->bonus, *entry->cap };
}

void ClampAttributeAllocationToPolicy(
    CharacterAttributeAllocation& allocation,
    const CharacterBonusPolicy&   policy) noexcept
{
    const std::uint32_t cap     = policy.cap < 0 ? 0U : static_cast<std::uint32_t>(policy.cap);
    std::uint32_t*      stats[] = {
        &allocation.strength,
        &allocation.vitality,
        &allocation.dexterity,
        &allocation.intelligence,
        &allocation.mind,
        &allocation.piety,
    };
    for (std::uint32_t* stat : stats)
    {
        *stat = std::min(*stat, cap);
    }
    const std::uint32_t budget =
        policy.budget < 0 ? 0U : static_cast<std::uint32_t>(policy.budget);
    for (;;)
    {
        std::uint32_t total = 0;
        for (const std::uint32_t* stat : stats)
        {
            total += *stat;
        }
        if (total <= budget)
        {
            return;
        }
        std::uint32_t* largest = *std::max_element(
            stats, stats + 6, [](const std::uint32_t* left, const std::uint32_t* right)
            {
                return *left < *right;
            });
        if (*largest == 0U)
        {
            return;
        }
        --*largest;
    }
}

std::optional<CharacterBonusPolicy> BoundCharacterAttributeAllocation(
    const LevelGrowth& growth,
    CharacterCore&     character) noexcept
{
    const ClassId                      classId = character.parameters.mainSkill;
    const std::optional<std::uint16_t> level   = character.classLevels.GetLevelForClassId(classId);
    if (!level.has_value())
    {
        return std::nullopt;
    }
    const std::optional<CharacterBonusPolicy> policy =
        GetCharacterBonusPolicy(growth, classId, static_cast<std::int16_t>(*level));
    if (policy.has_value())
    {
        ClampAttributeAllocationToPolicy(character.attributeAllocation, *policy);
    }
    else
    {
        character.attributeAllocation = {};
    }
    return policy;
}

} // namespace bahamut::map
