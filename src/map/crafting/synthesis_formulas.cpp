#include "synthesis_formulas.h"

#include <algorithm>
#include <stdexcept>

namespace bahamut::map::crafting
{

[[nodiscard]] int SynthesisExperience::GetQualityBonusPercent(int qualityGained)
{
    const int clamped = std::clamp(qualityGained, 0, kMaxSynthesisQuality);
    return (clamped / 10) * 8;
}

[[nodiscard]] int SynthesisExperience::GetBaseExperienceTwice(int playerRank, int recipeRank)
{
    int relative = recipeRank - playerRank;
    if (relative < kMinRelativeRank)
    {
        return 0;
    }
    relative = std::min(kMaxRelativeRank, relative);
    return kBaseExperienceTwice[static_cast<std::size_t>(relative - kMinRelativeRank)];
}

[[nodiscard]] int SynthesisExperience::GetExperience(int playerRank, int recipeRank, int qualityGained)
{
    const int baseTwice = GetBaseExperienceTwice(playerRank, recipeRank);
    if (baseTwice <= 0)
    {
        return 0;
    }
    const int  qualityPercent = 100 + GetQualityBonusPercent(qualityGained);
    const long experience     = (static_cast<long>(baseTwice) * qualityPercent) / 200;
    return static_cast<int>(std::min<long>(kMaxActionExperience, experience));
}

[[nodiscard]] CraftQualityAttribute GetCraftQualityAttribute(ClassId classId, int hand)
{
    if (hand != 1 && hand != 2)
    {
        throw std::out_of_range("hand");
    }
    const bool mainHand = hand == 1;
    switch (classId)
    {
        case ClassId::Crp:
            return mainHand ? CraftQualityAttribute::Vitality : CraftQualityAttribute::Dexterity;
        case ClassId::Bsm:
            return mainHand ? CraftQualityAttribute::Strength : CraftQualityAttribute::Mind;
        case ClassId::Arm:
            return mainHand ? CraftQualityAttribute::Vitality : CraftQualityAttribute::Strength;
        case ClassId::Gsm:
            return mainHand ? CraftQualityAttribute::Dexterity : CraftQualityAttribute::Intelligence;
        case ClassId::Ltw:
            return mainHand ? CraftQualityAttribute::Vitality : CraftQualityAttribute::Intelligence;
        case ClassId::Wvr:
            return mainHand ? CraftQualityAttribute::Dexterity : CraftQualityAttribute::Mind;
        case ClassId::Alc:
            return mainHand ? CraftQualityAttribute::Intelligence : CraftQualityAttribute::Piety;
        case ClassId::Cul:
            return mainHand ? CraftQualityAttribute::Mind : CraftQualityAttribute::Piety;
        default:
            return CraftQualityAttribute::None;
    }
}

[[nodiscard]] std::uint8_t CraftingPresentation::GetOrbState(int glow, int element)
{
    if (glow < 0 || glow > 3)
    {
        throw std::out_of_range("glow");
    }
    if (element < 0 || element > 6)
    {
        throw std::out_of_range("element");
    }
    return static_cast<std::uint8_t>((glow << 6) | element);
}

[[nodiscard]] std::uint32_t CraftingPresentation::GetStepEffect(int outcome)
{
    if (outcome < 1 || outcome > 4)
    {
        throw std::out_of_range("outcome");
    }
    return 0x60000000u | (static_cast<std::uint32_t>(outcome) << 8);
}

} // namespace bahamut::map::crafting
