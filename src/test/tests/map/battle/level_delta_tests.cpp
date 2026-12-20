#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <string_view>

#include "battle/level_delta.h"
#include "harness/require.h"

namespace
{

bool NearlyEqual(double left, double right)
{
    return std::abs(left - right) < 1e-9;
}

TEST_CASE("Level delta reads one for an even or negative delta", "[map][level-delta]")
{
    BAHAMUT_REQUIRE(bahamut::map::MobPlayerLevelDeltaMultiplier(false, 0) == 1.0, "even levels should read 1.0");
    BAHAMUT_REQUIRE(bahamut::map::MobPlayerLevelDeltaMultiplier(false, -10) == 1.0, "lower attackers should read 1.0");
    BAHAMUT_REQUIRE(bahamut::map::MobPlayerLevelDeltaMultiplier(true, -10) == 1.0, "lower notorious attackers should read 1.0");
}

TEST_CASE("Level delta close curve scales a plus five mob by 1.175", "[map][level-delta]")
{
    // +5 mob: 1 + 5 * 0.035 = 1.175.
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(false, 5), 1.175), "a +5 mob should scale by 1.175");
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(false, 7), 1.0 + 7 * 0.035), "gap 7 should stay on the close curve");
}

TEST_CASE("Level delta overpower curve takes over past gap seven and caps at ten", "[map][level-delta]")
{
    // Gap 8: min(1 + 7 * 0.035, 1.5) + 1 * 0.16 = 1.245 + 0.16 = 1.405.
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(false, 8), 1.405), "past gap 7 the overpower rate should take over");
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(false, 30), 4.925), "gap 30 should include 23 levels of overpower scaling");
    BAHAMUT_REQUIRE(bahamut::map::MobPlayerLevelDeltaMultiplier(false, 100) == 10.0, "the overpower curve should cap at 10.0");
}

TEST_CASE("Level delta notorious curve scales a plus five mob by 1.375 and shares the cap", "[map][level-delta]")
{
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(true, 5), 1.375), "a +5 notorious should scale by 1.375");
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(true, 7), 1.525), "notorious gap 7 should stay on its close curve");
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(true, 8), 1.685), "notorious gap 8 should start overpower scaling");
    BAHAMUT_REQUIRE(NearlyEqual(bahamut::map::MobPlayerLevelDeltaMultiplier(true, 30), 5.205), "notorious gap 30 should include 23 levels of overpower scaling");
    BAHAMUT_REQUIRE(bahamut::map::MobPlayerLevelDeltaMultiplier(true, 100) == 10.0, "notorious overpower shares the 10.0 cap");
}

} // namespace
