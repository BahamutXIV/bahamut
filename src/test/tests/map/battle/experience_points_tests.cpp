#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"

#include "battle/experience_points.h"
#include "harness/level_growth_harness.h"
#include "harness/require.h"
#include "parameter_data.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace
{

TEST_CASE("Experience points party caps follow the captured cap curve", "[map][experience-points]")
{
    constexpr std::array<std::uint32_t, 8> expected = { 930, 698, 620, 582, 558, 543, 532, 524 };

    for (std::uint8_t size = 1; size <= expected.size(); ++size)
    {
        BAHAMUT_REQUIRE(bahamut::map::PartyExperienceCap(35, size) == expected[size - 1], "level 35 party cap should use ceiling division");
    }
    BAHAMUT_REQUIRE(bahamut::map::SoloExperienceCap(9) == 225, "level 9 should close the first solo-cap band");
    BAHAMUT_REQUIRE(bahamut::map::SoloExperienceCap(10) == 300, "level 10 should open the second solo-cap band");
    BAHAMUT_REQUIRE(bahamut::map::SoloExperienceCap(19) == 320, "level 19 should use its singleton cap");
    BAHAMUT_REQUIRE(bahamut::map::SoloExperienceCap(20) == 425, "level 20 should use its singleton cap");
    BAHAMUT_REQUIRE(bahamut::map::SoloExperienceCap(40) == 1080, "level 40 should close the captured cap curve");
    BAHAMUT_REQUIRE(bahamut::map::SoloExperienceCap(41) == 1110, "level 41 should open the calibrated extension");
    BAHAMUT_REQUIRE(bahamut::map::PartyExperienceCap(36, 4) == 600, "coherent level 36 cap should not hard-code the conflicting row");
    BAHAMUT_REQUIRE(bahamut::map::PartyExperienceCap(49, 8) == 760, "calibrated level 49 cap should be available");
    BAHAMUT_REQUIRE(bahamut::map::PartyExperienceCap(50, 1) == 0, "level 50 should not receive experience");
    BAHAMUT_REQUIRE(bahamut::map::PartyExperienceCap(35, 0) == 0, "an empty party should be rejected");
    BAHAMUT_REQUIRE(bahamut::map::PartyExperienceCap(35, 9) == 0, "party sizes beyond eight should be rejected");
}

TEST_CASE("Base experience and difficulty follow the level brackets", "[map][experience-points]")
{
    using bahamut::map::ExperienceDifficulty;
    BAHAMUT_REQUIRE(bahamut::map::GetBaseExperienceValue(1, 1) == 100, "equal level should return 100");
    BAHAMUT_REQUIRE(bahamut::map::GetBaseExperienceValue(35, 39) == 300, "level brackets should select the correct curve column");
    BAHAMUT_REQUIRE(bahamut::map::GetBaseExperienceValue(50, 30) == 0, "low targets should award zero");
    BAHAMUT_REQUIRE(bahamut::map::GetBaseExperienceValue(0, 1) == 0, "invalid player levels should award zero");
    BAHAMUT_REQUIRE(bahamut::map::ExperienceDifficultyFor(49) == ExperienceDifficulty::EasyPrey, "49 should be easy prey");
    BAHAMUT_REQUIRE(bahamut::map::ExperienceDifficultyFor(50) == ExperienceDifficulty::DecentChallenge, "50 should be decent challenge");
    BAHAMUT_REQUIRE(bahamut::map::ExperienceDifficultyFor(100) == ExperienceDifficulty::EvenMatch, "100 should be even match");
    BAHAMUT_REQUIRE(bahamut::map::ExperienceDifficultyFor(120) == ExperienceDifficulty::Tough, "120 should be tough");
    BAHAMUT_REQUIRE(bahamut::map::ExperienceDifficultyFor(200) == ExperienceDifficulty::VeryTough, "200 should be very tough");
}

TEST_CASE("Base experience before the level cap matches the awarded base", "[map][experience-points]")
{
    using bahamut::map::BaseExperienceBeforeLevelCap;
    using bahamut::map::CalculateExperiencePoints;
    INFO("level 50 earns no EXP, but its pre-cap base keeps the level-difference value");
    REQUIRE(CalculateExperiencePoints({ 50, 50 }).base == 0U);
    REQUIRE(BaseExperienceBeforeLevelCap(50, 50) == 440U);
    INFO("a target 20 levels below still yields nothing");
    REQUIRE(BaseExperienceBeforeLevelCap(50, 30) == 0U);
    INFO("below the cap it matches the solo award base");
    REQUIRE(BaseExperienceBeforeLevelCap(49, 50) == CalculateExperiencePoints({ 49, 50 }).base);
    REQUIRE(BaseExperienceBeforeLevelCap(20, 18) == CalculateExperiencePoints({ 20, 18 }).base);
    INFO("levels outside 1-50 are rejected");
    REQUIRE(BaseExperienceBeforeLevelCap(0, 1) == 0U);
    REQUIRE(BaseExperienceBeforeLevelCap(51, 51) == 0U);
}

TEST_CASE("Experience bonuses and chain stages add before the final floor", "[map][experience-points]")
{
    bahamut::map::ExperiencePointsInput input{
        1, 1, 1, 1000, 1000, { 1, 2000 }
    };
    const auto first = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE(first.base == 150, "even-match base should use the level curve");
    BAHAMUT_REQUIRE(first.chainPercent == 20, "an active stage-one chain should add 20 percent");
    BAHAMUT_REQUIRE(first.total == 255, "chain and rested bonuses should add before the final floor");
    BAHAMUT_REQUIRE(first.restedConsumed == 75, "rested pool should consume only its awarded delta");
    BAHAMUT_REQUIRE((first.chain.stage == 2 && first.chain.deadlineMillis == 81000), "displayed chain one should advance the stored stage and allow 80 seconds");

    input.nowMillis    = 2000;
    input.chain        = { 1, 2000 };
    const auto expired = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE((expired.chainPercent == 0 && expired.chain.stage == 1 && expired.chain.deadlineMillis == 102000), "the deadline endpoint should expire and reseed the chain");

    input.playerLevel     = 1;
    input.mobLevel        = 0;
    input.chain           = { 3, 999999 };
    const auto ineligible = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE((ineligible.chain.stage == 3 && ineligible.chain.deadlineMillis == 999999), "an ineligible kill should not alter chain state");

    constexpr std::array<std::uint8_t, 5>  expectedPercents  = { 20, 25, 30, 40, 50 };
    constexpr std::array<std::uint64_t, 5> expectedDeadlines = {
        81000, 61000, 41000, 21000, 11000
    };
    for (std::uint8_t stage = 1; stage <= expectedPercents.size(); ++stage)
    {
        input.mobLevel     = 1;
        input.nowMillis    = 1000;
        input.chain        = { stage, 2000 };
        const auto chained = bahamut::map::CalculateExperiencePoints(input);
        BAHAMUT_REQUIRE(chained.chainPercent == expectedPercents[stage - 1], "each active chain stage should use its exact percentage");
        BAHAMUT_REQUIRE(chained.chain.deadlineMillis == expectedDeadlines[stage - 1], "each displayed chain number should select its exact window");
    }

    input.restedPool       = 1;
    input.chain            = {};
    const auto partialRest = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE(partialRest.restedConsumed == 1, "a short rested pool should contribute and consume only its exact award");
}

TEST_CASE("Base experience magnitude follows the level curve and caps at the level difference", "[map][experience-points]")
{
    bahamut::map::ExperiencePointsInput input;
    input.playerLevel = 1;
    input.partySize   = 1;

    input.mobLevel    = 0;
    const auto lower  = bahamut::map::CalculateExperiencePoints(input);
    input.mobLevel    = 1;
    const auto even   = bahamut::map::CalculateExperiencePoints(input);
    input.mobLevel    = 5;
    const auto capped = bahamut::map::CalculateExperiencePoints(input);

    BAHAMUT_REQUIRE((lower.baseValue == 72 && lower.base == 135), "base magnitude should use the lower-level curve and negative level modifier");
    BAHAMUT_REQUIRE((even.baseValue == 100 && even.base == 150), "even-match magnitude should use the level curve independently of difficulty");
    BAHAMUT_REQUIRE((capped.baseValue == 200 && capped.base == 225), "higher foes should reach the level-difference cap");
}

TEST_CASE("Link bonus adds 25 percent per link up to 100 percent", "[map][experience-points]")
{
    BAHAMUT_REQUIRE(bahamut::map::GetLinkBonus(0) == 0, "no link should add no bonus");
    BAHAMUT_REQUIRE(bahamut::map::GetLinkBonus(1) == 25, "one link should add 25 percent");
    BAHAMUT_REQUIRE(bahamut::map::GetLinkBonus(2) == 50, "two links should add 50 percent");
    BAHAMUT_REQUIRE(bahamut::map::GetLinkBonus(3) == 75, "three links should add 75 percent");
    BAHAMUT_REQUIRE(bahamut::map::GetLinkBonus(4) == 100, "four links should add 100 percent");
    BAHAMUT_REQUIRE(bahamut::map::GetLinkBonus(9) == 100, "five or more links should cap at 100 percent");

    bahamut::map::ExperiencePointsInput input{ 1, 1, 1, 0, 1000, {}, 2 };
    const auto                          linked = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE(linked.linkPercent == 50, "two links should report 50 percent");
    BAHAMUT_REQUIRE(linked.total == 225, "link bonus should stack on the base value");

    input.linkCount    = 1;
    input.restedPool   = 1000;
    input.nowMillis    = 1000;
    input.chain        = { 1, 2000 };
    const auto stacked = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE((stacked.linkPercent == 25 && stacked.chainPercent == 20), "link and chain percentages should report independently");
    BAHAMUT_REQUIRE(stacked.total == 292, "link, chain, and rested bonuses should stack");
    BAHAMUT_REQUIRE(stacked.restedConsumed == 75, "rested pool should consume only its awarded delta under a link");

    input.playerLevel   = 50;
    input.mobLevel      = 30;
    input.linkCount     = 4;
    const auto zeroBase = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE((zeroBase.linkPercent == 0 && zeroBase.total == 0), "a zero base award should suppress the link bonus");
}

TEST_CASE("Food bonus stacks on the base and rested bonuses and a zero base suppresses it", "[map][experience-points]")
{
    bahamut::map::ExperiencePointsInput input{ 1, 1, 1, 0, 1000, {}, 0, 3 };
    const auto                          fed = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE(fed.foodPercent == 3, "Well Fed should report its bonus percent");
    BAHAMUT_REQUIRE(fed.total == 154, "the food bonus should stack on the base value");

    input.restedPool     = 1000;
    const auto restedFed = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE(restedFed.total == 229, "food and rested bonuses should stack");
    BAHAMUT_REQUIRE(restedFed.restedConsumed == 75, "rested pool should consume only its awarded delta under food");

    input.playerLevel      = 50;
    input.mobLevel         = 30;
    input.foodBonusPercent = 3;
    const auto zeroBase    = bahamut::map::CalculateExperiencePoints(input);
    BAHAMUT_REQUIRE((zeroBase.foodPercent == 0 && zeroBase.total == 0), "a zero base award should suppress the food bonus");
}

} // namespace

TEST_CASE("Experience points base curve matches the sampled values", "[map][experience][experience-points]")
{
    struct Sample
    {
        std::uint16_t playerLevel;
        std::uint16_t mobLevel;
        std::uint32_t expected;
    };

    constexpr std::array samples = {
        Sample{ 1, 1, 150 }, Sample{ 19, 19, 160 }, Sample{ 23, 23, 200 }, Sample{ 26, 26, 230 }, Sample{ 27, 27, 230 }, Sample{ 30, 30, 260 }, Sample{ 43, 43, 380 }, Sample{ 49, 49, 430 }, Sample{ 1, 2, 180 }, Sample{ 1, 4, 225 }, Sample{ 9, 12, 225 }, Sample{ 10, 15, 300 }, Sample{ 19, 25, 320 }, Sample{ 20, 28, 425 }, Sample{ 29, 40, 625 }, Sample{ 30, 40, 780 }, Sample{ 30, 29, 225 }, Sample{ 30, 25, 123 }, Sample{ 30, 20, 42 }, Sample{ 30, 11, 0 }, Sample{ 30, 10, 0 }
    };
    for (const auto& sample : samples)
    {
        CAPTURE(sample.playerLevel, sample.mobLevel);
        const auto award = bahamut::map::CalculateExperiencePoints({ sample.playerLevel, sample.mobLevel });
        CHECK(award.base == sample.expected);
        CHECK(award.total == sample.expected);
    }
}

TEST_CASE("Experience points party size modifiers match the expected base", "[map][experience][experience-points]")
{
    constexpr std::array<std::uint32_t, 8> expected = { 260, 195, 173, 151, 130, 130, 130, 130 };
    for (std::uint8_t size = 1; size <= expected.size(); ++size)
    {
        CAPTURE(size);
        const auto award = bahamut::map::CalculateExperiencePoints({ 30, 30, size });
        CHECK(award.base == expected[size - 1]);
        CHECK(award.total == expected[size - 1]);
    }
    const auto lowerFoe = bahamut::map::CalculateExperiencePoints({ 30, 29, 2 });
    CHECK(lowerFoe.base == 169);
    CHECK(lowerFoe.chain.stage == 0);
}

TEST_CASE("Experience points chain windows and percents follow each kill", "[map][experience][experience-points]")
{
    bahamut::map::ExperiencePointsInput    input{ 30, 30, 1, 0, 1000 };
    constexpr std::array<std::uint64_t, 7> windows  = { 100000, 80000, 60000, 40000, 20000, 10000, 10000 };
    constexpr std::array<std::uint8_t, 7>  percents = { 0, 20, 25, 30, 40, 50, 50 };
    // The opening kill starts the chain silently; displayed numbers begin on the second.
    constexpr std::array<std::uint8_t, 7> chainNumbers = { 0, 1, 2, 3, 4, 5, 6 };
    for (std::size_t kill = 0; kill < windows.size(); ++kill)
    {
        CAPTURE(kill);
        const auto award = bahamut::map::CalculateExperiencePoints(input);
        CHECK(award.chainPercent == percents[kill]);
        CHECK(award.chain.deadlineMillis == input.nowMillis + windows[kill]);
        CHECK(award.chainNumber == chainNumbers[kill]);
        CHECK(award.chainWindowSeconds == (kill == 0 ? 0U : windows[kill] / 1000U));
        input.chain = award.chain;
        input.nowMillis += 1000;
    }

    input.chain.stage    = 255;
    const auto saturated = bahamut::map::CalculateExperiencePoints(input);
    CHECK(saturated.chainNumber == 255);
    CHECK(saturated.chain.stage == 255);
    CHECK(saturated.chainPercent == 50);

    input.chain               = { 4, 44000 };
    input.nowMillis           = 43000;
    const auto beforeDeadline = bahamut::map::CalculateExperiencePoints(input);
    CHECK(beforeDeadline.chainPercent == 40);
    CHECK(beforeDeadline.chain.deadlineMillis == 63000);

    input.mobLevel      = 29;
    const auto lowerFoe = bahamut::map::CalculateExperiencePoints(input);
    CHECK(lowerFoe.chainPercent == 0);
    CHECK(lowerFoe.chainNumber == 0);
    CHECK(lowerFoe.chain.stage == 4);
    CHECK(lowerFoe.chain.deadlineMillis == 44000);

    input.mobLevel        = 30;
    input.nowMillis       = 44000;
    const auto atDeadline = bahamut::map::CalculateExperiencePoints(input);
    CHECK(atDeadline.chainPercent == 0);
    CHECK(atDeadline.chainNumber == 0);
    CHECK(atDeadline.chain.stage == 1);
    CHECK(atDeadline.chain.deadlineMillis == 144000);
}

TEST_CASE("Activity awards draw half their base from the rested pool", "[map][experience-points]")
{
    const auto growth  = bahamut::tests::harness::MakeTestLevelGrowth();
    const auto prepare = [&](std::uint16_t level, std::uint32_t experience, std::uint32_t pool, std::uint32_t restedBase, std::uint32_t fraction = 0)
    {
        bahamut::map::CharacterCore character;
        character.parameters.mainSkill = bahamut::ClassId::Min;
        character.restBonus            = pool;
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Min, level));
        REQUIRE(character.classExperience.SetExperienceForClassId(bahamut::ClassId::Min, experience));
        bahamut::map::PendingPlayerExperience pending;
        REQUIRE(bahamut::map::PreparePlayerExperience(character, 100, &growth, false, pending, { restedBase * 100, fraction }) == bahamut::map::PlayerExperienceError::None);
        CHECK(pending.gain == 100 + pending.restedConsumed);
        CHECK(pending.progress.restBonus == pool - pending.restedConsumed);
        return pending.restedConsumed;
    };

    CHECK(prepare(10, 0, 1000, 100) == 50);
    CHECK(prepare(10, 0, 1000, 47) == 23);
    CHECK(prepare(10, 0, 30, 100) == 30);
    CHECK(prepare(10, 0, 0, 100) == 0);
    INFO("the award and the rested half round down together, as for a kill");
    CHECK(prepare(10, 0, 1000, 11, 50) == 6);
    CHECK(prepare(10, 0, 1000, 11, 49) == 5);
    CHECK(prepare(10, 0, 5, 100, 50) == 5);
    INFO("awards without an activity base never touch the pool");
    CHECK(prepare(10, 0, 1000, 0) == 0);
    INFO("level 49 needs 100000, so only the room left after the award is rested");
    CHECK(prepare(49, 100000 - 120, 1000, 100) == 20);
    CHECK(prepare(49, 100000 - 90, 1000, 100) == 0);
    CHECK(prepare(50, 0, 1000, 100) == 0);
}
