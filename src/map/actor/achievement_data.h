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

// The recent list is newest completion first and holds only unlocked categories.
// The CASE is AchievementCategory in SQL.
inline constexpr std::string_view kGetLatestAchievementsSql =
    "SELECT chara_achievements.achievement_id FROM chara_achievements "
    "INNER JOIN achievement "
    "ON chara_achievements.achievement_id = achievement.achievement_id "
    "WHERE character_id = ? AND reward_points <> 0 AND completed_at IS NOT NULL "
    "AND EXISTS (SELECT 1 FROM chara_achievements AS master "
    "WHERE master.character_id = chara_achievements.character_id AND master.completed_at IS NOT NULL "
    "AND master.achievement_id <> chara_achievements.achievement_id "
    "AND master.achievement_id = CASE "
    "WHEN chara_achievements.achievement_id >= 2000 THEN 1000 "
    "WHEN chara_achievements.achievement_id >= 1500 THEN 1500 "
    "WHEN chara_achievements.achievement_id >= 1400 THEN 1400 "
    "WHEN chara_achievements.achievement_id >= 1300 THEN 1300 "
    "WHEN chara_achievements.achievement_id >= 1200 THEN 1200 "
    "WHEN chara_achievements.achievement_id >= 1000 THEN 1000 "
    "WHEN chara_achievements.achievement_id >= 900 THEN 900 "
    "WHEN chara_achievements.achievement_id >= 700 THEN 700 "
    "WHEN chara_achievements.achievement_id >= 600 THEN 600 "
    "WHEN chara_achievements.achievement_id >= 500 THEN 500 "
    "WHEN chara_achievements.achievement_id >= 400 THEN 400 "
    "WHEN chara_achievements.achievement_id >= 200 THEN 200 "
    "ELSE 100 END) "
    "ORDER BY completed_at DESC, chara_achievements.id DESC LIMIT 8";

inline constexpr std::string_view kGetCompletedAchievementOffsetsSql =
    "SELECT packet_offset_id, title_claimed_at IS NOT NULL AS title_collected FROM chara_achievements "
    "INNER JOIN achievement "
    "ON chara_achievements.achievement_id = achievement.achievement_id "
    "WHERE character_id = ? AND completed_at IS NOT NULL";

inline constexpr std::string_view kGetCompletedAchievementIdsSql =
    "SELECT achievement_id FROM chara_achievements "
    "WHERE character_id = ? AND completed_at IS NOT NULL";

inline constexpr std::string_view kGetAchievementRewardStateSql =
    "SELECT chara_achievements.achievement_id, achievement_reward_item.item_id, "
    "reward_claimed_at IS NOT NULL AS reward_claimed, title_claimed_at IS NOT NULL AS title_collected "
    "FROM chara_achievements LEFT JOIN achievement_reward_item "
    "ON chara_achievements.achievement_id = achievement_reward_item.achievement_id "
    "WHERE character_id = ? AND completed_at IS NOT NULL "
    "ORDER BY chara_achievements.achievement_id";

inline constexpr std::string_view kClaimAchievementRewardSql =
    "UPDATE chara_achievements SET reward_claimed_at = UNIX_TIMESTAMP() "
    "WHERE character_id = ? AND achievement_id = ? AND completed_at IS NOT NULL AND reward_claimed_at IS NULL";

inline constexpr std::string_view kClaimAchievementTitleSql =
    "UPDATE chara_achievements SET title_claimed_at = UNIX_TIMESTAMP() "
    "WHERE character_id = ? AND achievement_id = ? AND completed_at IS NOT NULL AND title_claimed_at IS NULL";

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

// An item reward sets itemId. A title reward sets titleId and parentAchievementId.
struct AchievementReward
{
    std::uint32_t achievementId       = 0;
    std::uint32_t itemId              = 0;
    std::uint32_t titleId             = 0;
    std::uint32_t parentAchievementId = 0;
};

struct AchievementRewardResult
{
    bool                             loaded = false;
    std::optional<AchievementReward> item;
    std::optional<AchievementReward> title;
};

// The lowest unclaimed item and title rewards of the category, none while it is locked.
[[nodiscard]] AchievementRewardResult GetUnclaimedAchievementRewards(
    std::uint32_t characterId,
    std::uint32_t categoryId);

// Done steps of a meta achievement, step n in bit n - 1. Zero without a query for any other id, and
// nothing when the read failed.
[[nodiscard]] std::optional<std::uint32_t> GetAchievementStepMask(
    std::uint32_t characterId,
    std::uint32_t achievementId);

} // namespace bahamut::map
