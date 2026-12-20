#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace bahamut::map
{

inline constexpr std::int16_t kMaxSkillLevel    = 50;
inline constexpr std::size_t  kLevelGrowthCount = static_cast<std::size_t>(kMaxSkillLevel);

// One row of the server-owned level curve. The bonus fields are retained here
// so the same validated lookup can supply the character allocation policy;
// early levels legitimately have no bonus values.
struct LevelGrowthEntry
{
    std::int16_t                level     = 0;
    std::int32_t                expToNext = 0;
    std::optional<std::int32_t> bonus;
    std::optional<std::int32_t> cap;
};

struct LevelGrowth
{
    std::array<LevelGrowthEntry, kLevelGrowthCount> entries{};

    [[nodiscard]] const LevelGrowthEntry* ForLevel(std::int16_t level) const noexcept;
    [[nodiscard]] bool                    Valid() const noexcept;
};

struct SkillLevelUpResult
{
    std::int16_t level        = 1;
    std::int32_t skillPoint   = 0;
    std::int16_t levelsGained = 0;
};

// The "(+N%)" share a rested award adds to its log line.
inline constexpr std::uint32_t kRestedExperienceLogPercent = 50U;

// What a synthesis or gathering award earns in rested EXP, in hundredths of a
// point. The rested bonus is half the base, rounded down together with the
// fraction the award itself dropped, as for a kill.
struct RestedActivity
{
    std::uint32_t baseHundredths     = 0;
    std::uint32_t fractionHundredths = 0;
    // Status bonus already in the award, for the log line.
    std::uint32_t statusPercent = 0;
    // The company manual status this activity draws on, and the EXP it boosts.
    std::uint32_t manualStatusId = 0;
    std::uint32_t manualBase     = 0;
};

[[nodiscard]] SkillLevelUpResult LevelUpIfThresholdCrossed(
    std::int16_t       level,
    std::int32_t       skillPoint,
    const LevelGrowth& growth);

} // namespace bahamut::map
