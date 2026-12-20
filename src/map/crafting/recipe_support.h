#pragma once

#include "data/enums/item.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace bahamut::map::crafting
{

inline constexpr std::uint32_t kFirstAllPurposeDyeItemId = static_cast<std::uint32_t>(bahamut::Item::AllPurposeBlueDye);
inline constexpr std::uint32_t kLastAllPurposeDyeItemId  = static_cast<std::uint32_t>(bahamut::Item::AllPurposePurpleDye);
inline constexpr std::uint32_t kFirstCrystalItemId       = static_cast<std::uint32_t>(bahamut::Item::Crystal);
inline constexpr std::uint32_t kLastCrystalItemId        = static_cast<std::uint32_t>(bahamut::Item::WaterCluster);

[[nodiscard]] inline bool IsCrystalIngredient(std::uint32_t itemId)
{
    return itemId >= kFirstCrystalItemId && itemId <= kLastCrystalItemId;
}

[[nodiscard]] std::vector<std::uint8_t> RecipeCraftersForJob(const std::string& job);

struct DyeIngredients
{
    bool          isDyeRecipe     = false;
    std::uint32_t equipmentItemId = 0;
    std::uint32_t dyeItemId       = 0;
};

[[nodiscard]] DyeIngredients GetDyeIngredients(
    std::uint32_t                       resultItemId,
    std::uint32_t                       resultQuantity,
    std::uint32_t                       crystalId1,
    std::uint32_t                       crystalQuantity1,
    std::uint32_t                       crystalId2,
    std::uint32_t                       crystalQuantity2,
    const std::array<std::uint32_t, 8>& materials);

[[nodiscard]] std::uint32_t HqResultItemId(std::uint32_t resultItemId);

} // namespace bahamut::map::crafting
