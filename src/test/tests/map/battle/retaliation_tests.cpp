#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"

#include "battle/retaliation.h"

#include <cstdint>
#include <string_view>

namespace
{

TEST_CASE("Spikes damage adds potency and caps per event", "[map][retaliation]")
{
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpikesDamage(50, 30) == 80U, "spikes should add potency to the base return");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpikesDamage(-5, 0) == 0U, "drained spikes should deal nothing");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpikesDamage(0, 0) == 0U, "unspiked defenders should deal nothing");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpikesDamage(9000, 2000) == 9999U, "spikes should cap per event");
}

TEST_CASE("Counter damage adds a quarter of attack and caps per event", "[map][retaliation]")
{
    BAHAMUT_REQUIRE(bahamut::map::CalculateCounterDamage(100, 40) == 110U, "counters should add a quarter of attack");
    BAHAMUT_REQUIRE(bahamut::map::CalculateCounterDamage(0, 0) == 1U, "counters should floor at one");
    BAHAMUT_REQUIRE(bahamut::map::CalculateCounterDamage(99999, 99999) == 9999U, "counters should cap per event");
}

TEST_CASE("Counter chance floors at zero and caps at one hundred", "[map][retaliation]")
{
    BAHAMUT_REQUIRE(bahamut::map::ClampCounterChance(25) == 25.0, "a valid chance should pass through");
    BAHAMUT_REQUIRE(bahamut::map::ClampCounterChance(-5) == 0.0, "a negative chance should floor at zero");
    BAHAMUT_REQUIRE(bahamut::map::ClampCounterChance(150) == 100.0, "an excessive chance should cap at one hundred");
}

} // namespace
