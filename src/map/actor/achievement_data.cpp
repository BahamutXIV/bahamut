#include "achievement_data.h"
#include "player_titles.h"

#include "achievement_category.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<std::vector<std::uint32_t>> makeUInt32List(db::ResultSet& rset, const char* key)
{
    std::vector<std::uint32_t> values;

    while (rset.Next())
    {
        if (rset.IsNull(key))
        {
            return std::nullopt;
        }

        values.push_back(rset.Get<std::uint32_t>(key));
    }

    return values;
}

[[nodiscard]] std::optional<AchievementProgress> makeAchievementProgress(
    const db::ResultSet& rset,
    std::uint32_t        achievementId)
{
    if (rset.IsNull("progress") || rset.IsNull("progress_flags"))
    {
        return std::nullopt;
    }

    return AchievementProgress{
        achievementId,
        rset.Get<std::uint32_t>("progress"),
        rset.Get<std::uint32_t>("progress_flags")
    };
}

// One Behest at a camp marks its step. The other metas need the step's achievement complete.
constexpr std::uint32_t kBehestEveryCampAchievementId = 1065;

struct AchievementSteps
{
    std::uint32_t                 achievementId;
    std::array<std::uint32_t, 21> steps;
};

// xivl-decomp:docs/script/achievement-reward-parents-and-list-steps.md#step-lists
// The client lists 1065 by camp aetheryte. Its steps here are those camps' achievements.
constexpr AchievementSteps kAchievementSteps[] = {
    { 226, { 205, 210, 215, 220, 225 } },
    { 237, { 231, 236 } },
    { 238, { 226, 237 } },
    { 279, { 243, 248, 253, 258, 263, 268, 273, 278 } },
    { 295, { 284, 289, 294 } },
    { kBehestEveryCampAchievementId, { 1066, 1067, 1068, 1069, 1070, 1071, 1072, 1074, 1075, 1076, 1077, 1078, 1079, 1080, 1082, 1083, 1084, 1085, 1086, 1087, 1088 } },
    { 1073, { 1066, 1067, 1068, 1069, 1070, 1071, 1072 } },
    { 1081, { 1074, 1075, 1076, 1077, 1078, 1079, 1080 } },
    { 1089, { 1082, 1083, 1084, 1085, 1086, 1087, 1088 } },
    { 1090, { 1073, 1081, 1089 } },
};

} // namespace

bool AchievementProgressResult::Succeeded() const
{
    return error == AchievementRepositoryError::None && dbStatus.Succeeded() && progress.has_value();
}

bool AchievementSummaryResult::Succeeded() const
{
    return error == AchievementRepositoryError::None && dbStatus.Succeeded() && summary.has_value();
}

AchievementProgressResult GetAchievementProgress(
    std::uint32_t characterId,
    std::uint32_t achievementId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetAchievementProgressSql), characterId, achievementId);
    if (rset == nullptr)
    {
        return { AchievementRepositoryError::QueryFailed, { db::DbError::QueryFailed, "achievement progress query failed" }, std::nullopt };
    }

    if (!rset->Next())
    {
        return { AchievementRepositoryError::None, {}, AchievementProgress{ achievementId, 0, 0 } };
    }

    std::optional<AchievementProgress> progress = makeAchievementProgress(*rset, achievementId);
    if (!progress.has_value())
    {
        return {
            AchievementRepositoryError::InvalidRow,
            { db::DbError::QueryFailed, "achievement progress query returned an invalid row" },
            std::nullopt
        };
    }

    progress->progress = std::min(progress->progress, static_cast<std::uint32_t>(INT32_MAX));
    return { AchievementRepositoryError::None, {}, progress };
}

AchievementSummaryResult GetAchievementSummary(std::uint32_t characterId)
{
    std::unique_ptr<db::ResultSet> latestRset = db::PreparedStmt(std::string(kGetLatestAchievementsSql), characterId);
    if (latestRset == nullptr)
    {
        return { AchievementRepositoryError::QueryFailed, { db::DbError::QueryFailed, "latest achievements query failed" }, std::nullopt };
    }

    std::optional<std::vector<std::uint32_t>> latestAchievementIds = makeUInt32List(*latestRset, "achievement_id");
    if (!latestAchievementIds.has_value())
    {
        return {
            AchievementRepositoryError::InvalidRow,
            { db::DbError::QueryFailed, "latest achievements query returned an invalid row" },
            std::nullopt
        };
    }

    std::unique_ptr<db::ResultSet> completedRset = db::PreparedStmt(std::string(kGetCompletedAchievementOffsetsSql), characterId);
    if (completedRset == nullptr)
    {
        return { AchievementRepositoryError::QueryFailed, { db::DbError::QueryFailed, "completed achievements query failed" }, std::nullopt };
    }

    std::optional<std::vector<std::uint32_t>> completedPacketOffsets = makeUInt32List(*completedRset, "packet_offset_id");
    if (!completedPacketOffsets.has_value())
    {
        return {
            AchievementRepositoryError::InvalidRow,
            { db::DbError::QueryFailed, "completed achievements query returned an invalid row" },
            std::nullopt
        };
    }
    AppendTitleParentOffsets(*completedPacketOffsets);

    return {
        AchievementRepositoryError::None,
        {},
        AchievementSummary{ std::move(*latestAchievementIds), std::move(*completedPacketOffsets) }
    };
}

std::optional<std::vector<std::uint32_t>> GetCompletedAchievementIds(std::uint32_t characterId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetCompletedAchievementIdsSql), characterId);
    if (rset == nullptr)
    {
        return std::nullopt;
    }
    return makeUInt32List(*rset, "achievement_id");
}

AchievementRewardResult GetUnclaimedAchievementReward(
    std::uint32_t characterId,
    std::uint32_t categoryId)
{
    std::unique_ptr<db::ResultSet> master = db::PreparedStmt(std::string(kGetCompletedAchievementIdsSql), characterId);
    if (master == nullptr)
    {
        return {};
    }
    const auto completed = makeUInt32List(*master, "achievement_id");
    if (!completed)
    {
        return {};
    }
    if (std::find(completed->begin(), completed->end(), categoryId) == completed->end())
    {
        return { true, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetUnclaimedAchievementRewardsSql), characterId);
    if (rset == nullptr)
    {
        return {};
    }
    while (rset->Next())
    {
        const auto achievementId = rset->Get<std::uint32_t>("achievement_id");
        if (AchievementCategory(achievementId) == categoryId)
        {
            return { true, AchievementReward{ achievementId, rset->Get<std::uint32_t>("item_id") } };
        }
    }
    return { true, std::nullopt };
}

std::optional<std::uint32_t> GetAchievementStepMask(
    std::uint32_t characterId,
    std::uint32_t achievementId)
{
    const auto meta = std::find_if(std::begin(kAchievementSteps), std::end(kAchievementSteps), [&](const auto& row)
                                   {
                                       return row.achievementId == achievementId;
                                   });
    if (meta == std::end(kAchievementSteps))
    {
        return 0;
    }

    const std::string_view         sql  = achievementId == kBehestEveryCampAchievementId ? kGetStartedAchievementIdsSql : kGetCompletedAchievementIdsSql;
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(sql), characterId);
    if (rset == nullptr)
    {
        return std::nullopt;
    }
    const auto done = makeUInt32List(*rset, "achievement_id");
    if (!done)
    {
        return std::nullopt;
    }

    std::uint32_t mask = 0;
    for (std::size_t index = 0; index < meta->steps.size() && meta->steps[index] != 0; ++index)
    {
        if (std::find(done->begin(), done->end(), meta->steps[index]) != done->end())
        {
            mask |= 1U << index;
        }
    }
    return mask;
}

} // namespace bahamut::map
