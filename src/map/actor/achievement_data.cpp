#include "achievement_data.h"
#include "player_titles.h"

#include <algorithm>
#include <cstdint>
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

} // namespace bahamut::map
