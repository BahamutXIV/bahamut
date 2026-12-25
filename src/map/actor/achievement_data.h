#pragma once

#include "actor/player_spawn.h"
#include "db/database.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetAchievementProgressSql =
    "SELECT progress, progress_flags FROM chara_achievements "
    "WHERE character_id = ? AND achievement_id = ?";

// The recent list is newest completion first.
inline constexpr std::string_view kGetLatestAchievementsSql =
    "SELECT chara_achievements.achievement_id FROM chara_achievements "
    "INNER JOIN achievement "
    "ON chara_achievements.achievement_id = achievement.achievement_id "
    "WHERE character_id = ? AND reward_points <> 0 AND completed_at IS NOT NULL "
    "ORDER BY completed_at DESC, chara_achievements.id DESC LIMIT 8";

inline constexpr std::string_view kGetCompletedAchievementOffsetsSql =
    "SELECT packet_offset_id FROM chara_achievements "
    "INNER JOIN achievement "
    "ON chara_achievements.achievement_id = achievement.achievement_id "
    "WHERE character_id = ? AND completed_at IS NOT NULL";

inline constexpr std::string_view kGetCompletedAchievementIdsSql =
    "SELECT achievement_id FROM chara_achievements "
    "WHERE character_id = ? AND completed_at IS NOT NULL";

inline constexpr std::string_view kGetStartedAchievementIdsSql =
    "SELECT achievement_id FROM chara_achievements "
    "WHERE character_id = ? AND (completed_at IS NOT NULL OR progress >= 1)";

enum class AchievementRepositoryError
{
    None,
    QueryFailed,
    InvalidRow
};

struct AchievementProgress
{
    std::uint32_t achievementId = 0;
    std::uint32_t progress      = 0;
    std::uint32_t progressFlags = 0;
};

struct AchievementProgressResult
{
    AchievementRepositoryError         error = AchievementRepositoryError::None;
    db::DbStatus                       dbStatus;
    std::optional<AchievementProgress> progress;

    [[nodiscard]] bool Succeeded() const;
};

struct AchievementSummaryResult
{
    AchievementRepositoryError        error = AchievementRepositoryError::None;
    db::DbStatus                      dbStatus;
    std::optional<AchievementSummary> summary;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] AchievementProgressResult GetAchievementProgress(
    std::uint32_t characterId,
    std::uint32_t achievementId);

[[nodiscard]] AchievementSummaryResult GetAchievementSummary(std::uint32_t characterId);

// Every achievement the character completed, or nothing when the read failed.
[[nodiscard]] std::optional<std::vector<std::uint32_t>> GetCompletedAchievementIds(std::uint32_t characterId);

// Done steps of a meta achievement, step n in bit n - 1. Zero without a query for any other id, and
// nothing when the read failed.
[[nodiscard]] std::optional<std::uint32_t> GetAchievementStepMask(
    std::uint32_t characterId,
    std::uint32_t achievementId);

} // namespace bahamut::map
