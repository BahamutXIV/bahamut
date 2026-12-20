#pragma once

#include "class_id.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>

namespace bahamut::map::crafting
{

inline constexpr int kMaxSynthesisQuality = 1000;

class SynthesisExperience
{
public:
    static constexpr int                 kMinRelativeRank     = -20;
    static constexpr int                 kMaxRelativeRank     = 10;
    static constexpr int                 kMaxActionExperience = 75000;
    static constexpr std::array<int, 31> kBaseExperienceTwice = {
        0,
        14,
        30,
        40,
        50,
        60,
        70,
        80,
        90,
        100,
        125,
        150,
        175,
        200,
        225,
        250,
        300,
        350,
        400,
        450,
        500,
        600,
        700,
        800,
        900,
        1000,
        1100,
        1200,
        1300,
        1400,
        1500,
    };

    [[nodiscard]] static int GetQualityBonusPercent(int qualityGained);

    [[nodiscard]] static int GetBaseExperienceTwice(int playerRank, int recipeRank);

    [[nodiscard]] static int GetExperience(int playerRank, int recipeRank, int qualityGained);
};

enum class CraftQualityAttribute
{
    None,
    Vitality,
    Strength,
    Dexterity,
    Intelligence,
    Mind,
    Piety,
};

[[nodiscard]] CraftQualityAttribute GetCraftQualityAttribute(ClassId classId, int hand);

class CraftingPresentation
{
public:
    [[nodiscard]] static std::uint8_t GetOrbState(int glow, int element);

    [[nodiscard]] static std::uint32_t GetStepEffect(int outcome);

    [[nodiscard]] static std::uint32_t GetCompletionEffect(bool success, bool highQuality)
    {
        return 0x60000020u | (success ? (highQuality ? 2u : 1u) : 5u);
    }
};

} // namespace bahamut::map::crafting
