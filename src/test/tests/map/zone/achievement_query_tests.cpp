#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "actor/achievement_category.h"
#include "actor/achievement_data.h"
#include "common/db/fake_database.h"
#include "harness/require.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kProgressColumns  = { "progress", "progress_flags" };
const std::vector<std::string> kLatestColumns    = { "achievement_id" };
const std::vector<std::string> kCompletedColumns = { "packet_offset_id", "title_collected" };

Row MakeAchievementProgressRow(std::int64_t progress, std::int64_t progressFlags)
{
    return Row{ progress, progressFlags };
}

Row MakeCompletedRow(std::uint32_t packetOffset, bool titleCollected = false)
{
    return Row{ static_cast<std::int64_t>(packetOffset), std::int64_t{ titleCollected ? 1 : 0 } };
}

Row MakeSingleUInt32Row(std::uint32_t value)
{
    return Row{ static_cast<std::int64_t>(value) };
}

TEST_CASE("Achievement ids belong to their category", "[map][achievement-query]")
{
    using bahamut::map::AchievementCategory;
    CHECK(AchievementCategory(99) == 0);
    CHECK(AchievementCategory(199) == 100);
    CHECK(AchievementCategory(394) == 200);
    CHECK(AchievementCategory(899) == 700);
    CHECK(AchievementCategory(1199) == 1000);
    CHECK(AchievementCategory(1698) == 1500);
    CHECK(AchievementCategory(2082) == 1000);
}

TEST_CASE("A locked category offers no achievement reward", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kLatestColumns, { MakeSingleUInt32Row(107) });

    const auto result = bahamut::map::GetUnclaimedAchievementRewards(0x100, 100);

    REQUIRE(result.loaded);
    CHECK_FALSE(result.item.has_value());
    CHECK_FALSE(result.title.has_value());
    CHECK(fake.db.calls.size() == 1);
}

TEST_CASE("Achievement progress query loads and maps progress", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kProgressColumns, { MakeAchievementProgressRow(25, 0xAABBCCDD) });

    bahamut::map::AchievementProgressResult result =
        bahamut::map::GetAchievementProgress(0x100, 0x1234);

    BAHAMUT_REQUIRE(result.Succeeded(), "achievement progress query should load progress");
    BAHAMUT_REQUIRE(result.progress.has_value(), "achievement progress query should return progress");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "achievement progress query should query rows once");

    const auto& params = fake.db.calls[0].params;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetAchievementProgressSql, "achievement progress query should use achievement progress SQL");
    BAHAMUT_REQUIRE(params.size() == 2, "achievement progress query should bind character and achievement ids");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[0]) == 0x100, "achievement progress query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[1]) == 0x1234, "achievement progress query should bind achievement id");
    BAHAMUT_REQUIRE(result.progress->achievementId == 0x1234, "achievement progress query should preserve achievement id");
    BAHAMUT_REQUIRE(result.progress->progress == 25, "achievement progress query should preserve progress");
    BAHAMUT_REQUIRE(result.progress->progressFlags == 0xAABBCCDD, "achievement progress query should preserve progress flags");
}

TEST_CASE("Achievement progress query defaults a missing row to zero", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kProgressColumns, {});

    bahamut::map::AchievementProgressResult result =
        bahamut::map::GetAchievementProgress(0x100, 0x1234);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing achievement row should still succeed");
    BAHAMUT_REQUIRE(result.progress.has_value(), "missing achievement row should return zero progress");
    BAHAMUT_REQUIRE(result.progress->achievementId == 0x1234, "missing achievement row should preserve achievement id");
    BAHAMUT_REQUIRE(result.progress->progress == 0, "missing achievement row should default progress to zero");
    BAHAMUT_REQUIRE(result.progress->progressFlags == 0, "missing achievement row should default progress flags to zero");
}

TEST_CASE("Achievement progress query rejects a query failure", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::AchievementProgressResult result =
        bahamut::map::GetAchievementProgress(0x100, 0x1234);

    BAHAMUT_REQUIRE(!result.Succeeded(), "achievement query failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::AchievementRepositoryError::QueryFailed, "achievement query failure should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "achievement query failure should preserve db status");
    BAHAMUT_REQUIRE(!result.progress.has_value(), "achievement query failure should not return progress");
}

TEST_CASE("Achievement progress query rejects an invalid row", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    Row                invalidRow = MakeAchievementProgressRow(0, 0);
    invalidRow[0]                 = Cell{};
    fake.db.enqueueSelect(kProgressColumns, { invalidRow });

    bahamut::map::AchievementProgressResult result =
        bahamut::map::GetAchievementProgress(0x100, 0x1234);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid achievement row should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::AchievementRepositoryError::InvalidRow, "invalid achievement row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid achievement row should preserve db failure status");
    BAHAMUT_REQUIRE(!result.progress.has_value(), "invalid achievement row should not return progress");
}

TEST_CASE("Achievement summary query loads latest and completed offsets", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kLatestColumns, { MakeSingleUInt32Row(101), MakeSingleUInt32Row(202) });
    fake.db.enqueueSelect(kCompletedColumns, { MakeCompletedRow(0), MakeCompletedRow(1023) });

    bahamut::map::AchievementSummaryResult result = bahamut::map::GetAchievementSummary(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "achievement summary query should load summary");
    BAHAMUT_REQUIRE(result.summary.has_value(), "achievement summary query should return summary");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 2, "achievement summary should query latest and completed rows");

    const auto& latestParams    = fake.db.calls[0].params;
    const auto& completedParams = fake.db.calls[1].params;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetLatestAchievementsSql, "achievement summary should query latest achievements");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == bahamut::map::kGetCompletedAchievementOffsetsSql, "achievement summary should query completed achievement offsets");
    BAHAMUT_REQUIRE((latestParams.size() == 1 && ParamAs<std::uint32_t>(latestParams[0]) == 0x100), "latest achievement query should bind character id");
    BAHAMUT_REQUIRE((completedParams.size() == 1 && ParamAs<std::uint32_t>(completedParams[0]) == 0x100), "completed achievement query should bind character id");
    BAHAMUT_REQUIRE(result.summary->latestAchievementIds.size() == 2, "achievement summary should preserve latest achievement count");
    BAHAMUT_REQUIRE((result.summary->latestAchievementIds[0] == 101 && result.summary->latestAchievementIds[1] == 202), "achievement summary should preserve latest achievement ids");
    BAHAMUT_REQUIRE(result.summary->completedPacketOffsets.size() == 2, "achievement summary should preserve completed offset count");
    BAHAMUT_REQUIRE((result.summary->completedPacketOffsets[0] == 0 && result.summary->completedPacketOffsets[1] == 1023), "achievement summary should preserve completed offsets");
}

TEST_CASE("Achievement summary query rejects an invalid summary row", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    Row                invalidRow{ Cell{} };
    fake.db.enqueueSelect(kLatestColumns, { invalidRow });
    fake.db.enqueueSelect(kCompletedColumns, {});

    bahamut::map::AchievementSummaryResult result = bahamut::map::GetAchievementSummary(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid achievement summary row should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::AchievementRepositoryError::InvalidRow, "invalid achievement summary row should report invalid row");
    BAHAMUT_REQUIRE(!result.summary.has_value(), "invalid achievement summary row should not return summary");
}

} // namespace

TEST_CASE("Achievement persisted count stays nonnegative on the wire", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kProgressColumns, { MakeAchievementProgressRow(0xFFFFFFFF, 0x80000000) });
    const auto result = bahamut::map::GetAchievementProgress(0x100, 101);
    REQUIRE(result.Succeeded());
    CHECK(result.progress->progress == 0x7FFFFFFF);
    CHECK(result.progress->progressFlags == 0x80000000);
}

TEST_CASE("Achievement step mask follows the client step order", "[map][achievement-query]")
{
    struct StepCase
    {
        std::uint32_t    achievementId;
        std::vector<Row> done;
        std::uint32_t    mask;
        std::string_view sql;
    };

    const std::vector<StepCase> cases{
        { 226, { MakeSingleUInt32Row(225), MakeSingleUInt32Row(205), MakeSingleUInt32Row(210), MakeSingleUInt32Row(220), MakeSingleUInt32Row(101) }, 0x1B, bahamut::map::kGetCompletedAchievementIdsSql },
        { 238, { MakeSingleUInt32Row(226), MakeSingleUInt32Row(237) }, 0x3, bahamut::map::kGetCompletedAchievementIdsSql },
        // Camps 1280007, 1280082, 1280032 and 1280036 are steps 2, 13, 15 and 21.
        { 1065, { MakeSingleUInt32Row(1067), MakeSingleUInt32Row(1079), MakeSingleUInt32Row(1082), MakeSingleUInt32Row(1088) }, 0x105002, bahamut::map::kGetStartedAchievementIdsSql },
    };
    for (const auto& step : cases)
    {
        CAPTURE(step.achievementId);
        ScopedFakeDatabase fake;
        fake.db.enqueueSelect(kLatestColumns, step.done);
        CHECK(bahamut::map::GetAchievementStepMask(0x100, step.achievementId) == step.mask);
        REQUIRE(fake.db.calls.size() == 1);
        CHECK(fake.db.calls[0].query == step.sql);
    }
}

TEST_CASE("Achievement step mask runs no query for an achievement without steps", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    CHECK(bahamut::map::GetAchievementStepMask(0x100, 101) == 0U);
    CHECK(fake.db.calls.empty());
}

TEST_CASE("Achievement step mask reports a failed read", "[map][achievement-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    CHECK_FALSE(bahamut::map::GetAchievementStepMask(0x100, 226).has_value());
}
