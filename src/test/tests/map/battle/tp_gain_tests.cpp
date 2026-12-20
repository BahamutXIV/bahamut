#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"

#include "battle/tp_gain.h"

#include <cstdint>

namespace
{

TEST_CASE("Swing TP gain follows delay and Store TP and rounding", "[map][tp-gain]")
{
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3000U, 0) == 300U, "a 3s delay should gain 100 TP per delay-second");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3000U, 100) == 330U, "100 Store TP should add ten percent");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3100U, 50) == 326U, "swing TP should round 325.5 up to 326");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3700U, 50) == 389U, "swing TP should round 388.5 up to 389");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3848U, 50) == 404U, "swing TP should round 404.04 down to 404");
    // 300 * 0.35 lands exactly on 105.0 in binary floating point.
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3000U, 0, 0.35) == 105U, "the offhand scale should match the configured cast");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(0U, 0) == 1U, "a zero delay should still move TP by one");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3000U, -2000) == 1U, "drained Store TP should floor at one");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSwingTpGain(3000U, 0, 0.0) == 1U, "a zero scale should floor at one");
}

TEST_CASE("Player-style defender TP gain follows the level curve", "[map][tp-gain]")
{
    BAHAMUT_REQUIRE(bahamut::map::CalculatePlayerStyleDefenderTpGain(1U, 100U) == 420U, "level 1 taking 100 damage should gain 420 TP");
    BAHAMUT_REQUIRE(bahamut::map::CalculatePlayerStyleDefenderTpGain(50U, 100U) == 18U, "level 50 taking 100 damage should gain 18 TP");
    // Damage 10000 places each gain inside its observed interval.
    const auto per10000 = [](std::uint16_t level)
    {
        return static_cast<double>(bahamut::map::CalculatePlayerStyleDefenderTpGain(level, 10000U)) / 10000.0;
    };
    BAHAMUT_REQUIRE((per10000(26U) > 0.8235 && per10000(26U) <= 0.8305), "Lv26 k should sit in (0.8235, 0.8305]");
    BAHAMUT_REQUIRE((per10000(27U) > 0.7759 && per10000(27U) <= 0.7765), "Lv27 k should sit in (0.7759, 0.7765]");
    BAHAMUT_REQUIRE((per10000(30U) > 0.636 && per10000(30U) <= 0.6381), "Lv30 k should sit in (0.636, 0.6381]");
    BAHAMUT_REQUIRE((per10000(50U) > 0.1744 && per10000(50U) <= 0.1818), "Lv50 k should sit in (0.1744, 0.1818]");
    BAHAMUT_REQUIRE((per10000(28U) < per10000(27U) && per10000(28U) > per10000(30U) && per10000(55U) < per10000(50U)), "k should fall monotonically between and beyond anchors");
    BAHAMUT_REQUIRE(bahamut::map::CalculatePlayerStyleDefenderTpGain(10U, 0U) == 0U, "zero damage should gain zero TP");
}

TEST_CASE("Mob-style defender TP gain follows the HP share", "[map][tp-gain]")
{
    BAHAMUT_REQUIRE(bahamut::map::CalculateMobStyleDefenderTpGain(160U, 1600U) == 160U, "a 1600 max-HP mob hit for 160 should gain 160 TP");
    BAHAMUT_REQUIRE(bahamut::map::CalculateMobStyleDefenderTpGain(100U, 32000U) == 5U, "a 32000 max-HP mob hit for 100 should gain 5 TP");
    BAHAMUT_REQUIRE(bahamut::map::CalculateMobStyleDefenderTpGain(1U, 3U) == 534U, "the HP-share feed should round up");
    BAHAMUT_REQUIRE(bahamut::map::CalculateMobStyleDefenderTpGain(100U, 0U) == 0U, "zero max HP should gain zero TP");
}

TEST_CASE("Scaled TP gain applies the adjustment and the flat mob swing bonus", "[map][tp-gain]")
{
    BAHAMUT_REQUIRE(bahamut::map::ScaleTpGain(100U, 2.0) == 200U, "a double adjustment should double the gain");
    BAHAMUT_REQUIRE(bahamut::map::ScaleTpGain(100U, 0.0) == 0U, "a zero adjustment should silence the gain");
    BAHAMUT_REQUIRE(bahamut::map::kMobLandedSwingTp == 300U, "a landed mob swing should add a flat 300 TP");
    BAHAMUT_REQUIRE(bahamut::map::ScaleTpGain(100U, -1.0) == 100U, "a negative adjustment should be ignored");
}

} // namespace
