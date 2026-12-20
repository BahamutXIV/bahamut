#include <catch2/catch_test_macros.hpp>

#include "battle/experience_curve.h"
#include "common/db/fake_database.h"
#include "harness/require.h"
#include "utils/charutils.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::FakeDatabase;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

std::vector<Row> MakeRows()
{
    constexpr std::array<std::int32_t, 50> thresholds = {
        570, 700, 880, 1100, 1500, 1800, 2300, 3200, 4300, 5000, 5900, 6800, 7700, 8700, 9700, 11000, 12000, 13000, 15000, 16000, 20000, 22000, 23000, 25000, 27000, 29000, 31000, 33000, 35000, 38000, 45000, 47000, 50000, 53000, 56000, 59000, 62000, 65000, 68000, 71000, 74000, 78000, 81000, 85000, 89000, 92000, 96000, 100000, 100000, 110000
    };

    std::vector<Row> rows;
    rows.reserve(thresholds.size());
    for (std::size_t index = 0; index < thresholds.size(); ++index)
    {
        rows.push_back(Row{
            static_cast<std::int64_t>(index + 1),
            static_cast<std::int64_t>(thresholds[index]),
            index < 9 ? Cell{} : Cell{ static_cast<std::int64_t>(5 + index - 9) },
            index < 9 ? Cell{} : Cell{ static_cast<std::int64_t>(3 + (index - 9) / 2) } });
    }
    return rows;
}

void EnqueueRows(FakeDatabase& db)
{
    db.enqueueSelect(
        { "level", "exp_to_next_level", "physical_bonus_point", "physical_bonus_max_per_attribute" },
        MakeRows());
}

bahamut::map::LevelGrowthResult LoadRows(std::vector<Row> rows)
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        { "level", "exp_to_next_level", "physical_bonus_point", "physical_bonus_max_per_attribute" },
        std::move(rows));
    bahamut::map::QueryLevelGrowth query;
    return query.GetLevelGrowth();
}

TEST_CASE("Experience curve loads and validates all levels", "[map][experience-curve]")
{
    ScopedFakeDatabase fake;
    EnqueueRows(fake.db);

    bahamut::map::QueryLevelGrowth        query;
    const bahamut::map::LevelGrowthResult result = query.GetLevelGrowth();
    BAHAMUT_REQUIRE(result.Succeeded(), "level growth query should load a complete curve");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "level growth should execute exactly one query");
    BAHAMUT_REQUIRE(result.growth.entries[0].expToNext == 570, "level one growth should preserve the threshold");
    BAHAMUT_REQUIRE(result.growth.entries[49].expToNext == 110000, "level fifty growth should preserve the terminal row");
    BAHAMUT_REQUIRE(!result.growth.entries[8].bonus.has_value(), "level nine may omit its bonus values");
    BAHAMUT_REQUIRE(result.growth.entries[9].bonus.has_value(), "level ten must carry its bonus values");
}

TEST_CASE("Experience curve rejects a missing level", "[map][experience-curve]")
{
    ScopedFakeDatabase fake;
    std::vector<Row>   rows = MakeRows();
    rows.erase(rows.begin() + 17);
    fake.db.enqueueSelect(
        { "level", "exp_to_next_level", "physical_bonus_point", "physical_bonus_max_per_attribute" },
        std::move(rows));

    bahamut::map::QueryLevelGrowth        query;
    const bahamut::map::LevelGrowthResult result = query.GetLevelGrowth();
    BAHAMUT_REQUIRE(!result.Succeeded(), "level growth query should reject an incomplete curve");
    BAHAMUT_REQUIRE(result.error == bahamut::map::LevelGrowthError::InvalidRow, "a missing interior level should be reported as an invalid row");
}

TEST_CASE("Experience curve rejects a query failure", "[map][experience-curve]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::QueryLevelGrowth        query;
    const bahamut::map::LevelGrowthResult result = query.GetLevelGrowth();
    BAHAMUT_REQUIRE(!result.Succeeded(), "level growth should fail closed on query failure");
    BAHAMUT_REQUIRE(result.error == bahamut::map::LevelGrowthError::QueryFailed, "level growth should preserve the query-failure reason");
}

TEST_CASE("Experience curve rejects invalid growth rows", "[map][experience-curve]")
{
    std::vector<Row> zeroThreshold = MakeRows();
    zeroThreshold[0][1]            = static_cast<std::int64_t>(0);

    std::vector<Row> earlyBonus = MakeRows();
    earlyBonus[8][2]            = static_cast<std::int64_t>(1);

    std::vector<Row> missingLateCap = MakeRows();
    missingLateCap[9][3]            = Cell{};

    std::vector<Row> zeroLateBonus = MakeRows();
    zeroLateBonus[9][2]            = static_cast<std::int64_t>(0);

    std::vector<Row> wrongOrder = MakeRows();
    wrongOrder[10][0]           = static_cast<std::int64_t>(10);

    BAHAMUT_REQUIRE(!LoadRows(std::move(zeroThreshold)).Succeeded(), "level growth should reject a zero EXP threshold");
    BAHAMUT_REQUIRE(!LoadRows(std::move(earlyBonus)).Succeeded(), "level growth should reject a bonus before level ten");
    BAHAMUT_REQUIRE(!LoadRows(std::move(missingLateCap)).Succeeded(), "level growth should reject a missing level-ten cap");
    BAHAMUT_REQUIRE(!LoadRows(std::move(zeroLateBonus)).Succeeded(), "level growth should reject a zero level-ten bonus");
    BAHAMUT_REQUIRE(!LoadRows(std::move(wrongOrder)).Succeeded(), "level growth should reject non-contiguous ordered levels");
}

TEST_CASE("Experience curve preserves multi-level carry and cap zeroing", "[map][experience-curve]")
{
    ScopedFakeDatabase fake;
    EnqueueRows(fake.db);
    bahamut::map::QueryLevelGrowth        query;
    const bahamut::map::LevelGrowthResult result = query.GetLevelGrowth();
    BAHAMUT_REQUIRE(result.Succeeded(), "level growth fixture should be valid");

    const bahamut::map::SkillLevelUpResult crossed =
        bahamut::map::LevelUpIfThresholdCrossed(1, 2150, result.growth);
    const bahamut::map::SkillLevelUpResult capped =
        bahamut::map::LevelUpIfThresholdCrossed(50, 999999, result.growth);
    BAHAMUT_REQUIRE((crossed.level == 4 && crossed.skillPoint == 0 && crossed.levelsGained == 3), "growth lookup should preserve multi-level carry semantics");
    BAHAMUT_REQUIRE((capped.level == 50 && capped.skillPoint == 0 && capped.levelsGained == 0), "growth lookup should preserve cap zeroing semantics");
}

TEST_CASE("Experience curve bonus policy is limited to combat classes", "[map][experience-curve]")
{
    ScopedFakeDatabase fake;
    EnqueueRows(fake.db);
    bahamut::map::QueryLevelGrowth        query;
    const bahamut::map::LevelGrowthResult result = query.GetLevelGrowth();
    BAHAMUT_REQUIRE(result.Succeeded(), "bonus policy fixture should be valid");

    const std::optional<bahamut::map::CharacterBonusPolicy> combat =
        bahamut::map::GetCharacterBonusPolicy(result.growth, bahamut::ClassId::Thm, 10);
    BAHAMUT_REQUIRE((combat.has_value() && combat->budget == 5 && combat->cap == 3), "level ten combat class should receive its retail bonus policy");
    BAHAMUT_REQUIRE(!bahamut::map::GetCharacterBonusPolicy(result.growth, bahamut::ClassId::Crp, 10).has_value(), "crafting class should not receive bonus points");
    BAHAMUT_REQUIRE(!bahamut::map::GetCharacterBonusPolicy(result.growth, bahamut::ClassIdFromValue(99), 10).has_value(), "unknown class should not receive bonus points");
}

} // namespace
