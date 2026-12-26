#pragma once

#include <array>
#include <cstdint>

namespace bahamut::map
{

inline constexpr std::uint32_t kItemAchievementCategoryId         = 500;
inline constexpr std::uint32_t kGrandCompanyAchievementCategoryId = 1500;

// A category is unlocked once its master row is completed for the character.
inline constexpr std::array<std::uint32_t, 12> kAchievementCategoryIds = { 100, 200, 400, 500, 600, 700, 900, 1000, 1200, 1300, 1400, 1500 };

// The category that owns an achievement, zero for an id outside the sheet.
// xivl-decomp:config/achievement_initializer_rule.json
[[nodiscard]] constexpr std::uint32_t AchievementCategory(std::uint32_t achievementId) noexcept
{
    if (achievementId >= 2000 && achievementId < 2100)
    {
        return 1000;
    }
    if (achievementId < kAchievementCategoryIds.front() || achievementId >= 2000)
    {
        return 0;
    }
    std::uint32_t category = 0;
    for (const auto id : kAchievementCategoryIds)
    {
        if (id <= achievementId)
        {
            category = id;
        }
    }
    return category;
}

} // namespace bahamut::map
