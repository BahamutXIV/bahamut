#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"

#include "battle/spiritbond.h"

#include <cstdint>
#include <string_view>

namespace
{

TEST_CASE("Spiritbond required kills grow with item level", "[map][spiritbond]")
{
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondRequiredKills(1) == 22, "a level 1 item should need 22 even kills");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondRequiredKills(10) == 40, "a level 10 item should need 40 even kills");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondRequiredKills(20) == 60, "a level 20 item should need 60 even kills");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondRequiredKills(30) == 143, "a level 30 item should carry the exponential penalty");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondRequiredKills(50) == 1105, "a level 50 item should need 1105 even kills");
}

TEST_CASE("Spiritbond gain scales with the target level difference", "[map][spiritbond]")
{
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondGainForAction(10, 10) == 250, "an even kill should grant the full slice");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondGainForAction(10, 1) == 100, "a weaker target should scale the gain down linearly");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondGainForAction(10, 30) == 300, "a stronger target should bonus the gain capped at twenty percent");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondGainForAction(10, 0) == 83, "a target ten below should grant a third of the slice");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondGainForAction(20, 5) == 0, "a target fifteen below should grant nothing");
    BAHAMUT_REQUIRE(bahamut::map::SpiritbondGainForAction(30, 10) == 0, "a target more than fifteen below should grant nothing");
}

TEST_CASE("Spiritbond gear wear loss follows the tick rate and durability", "[map][spiritbond]")
{
    BAHAMUT_REQUIRE(bahamut::map::GearWearLoss(100, 1.0) == 1, "a one percent mob-kill tick should wear at least one point");
    BAHAMUT_REQUIRE(bahamut::map::GearWearLoss(1000, 20.0) == 200, "a twenty percent death tick should wear two hundred points");
    BAHAMUT_REQUIRE(bahamut::map::GearWearLoss(0, 20.0) == 0, "an item without durability should not wear");
    BAHAMUT_REQUIRE(bahamut::map::GearWearLoss(100, 0.0) == 0, "a zero rate should disable wear");
    BAHAMUT_REQUIRE(bahamut::map::GearWearLoss(100, -1.0) == 0, "a negative rate should disable wear");
}

TEST_CASE("Spiritbond materia tiers follow the roll boundaries", "[map][spiritbond]")
{
    using bahamut::map::MateriaConversionTier;
    BAHAMUT_REQUIRE(MateriaConversionTier(0, true, 50, 0) == 0, "an invalid item level should convert to nothing");
    BAHAMUT_REQUIRE(MateriaConversionTier(25, true, 100, 0) == 1, "classic low items should always yield tier one");
    BAHAMUT_REQUIRE(MateriaConversionTier(35, true, 50, 0) == 2, "a roll on the classic boundary should yield tier two");
    BAHAMUT_REQUIRE(MateriaConversionTier(35, true, 51, 0) == 1, "a roll past the classic boundary should yield tier one");
    BAHAMUT_REQUIRE(MateriaConversionTier(45, true, 33, 0) == 4, "a roll on the classic top boundary should yield tier four");
    BAHAMUT_REQUIRE(MateriaConversionTier(45, true, 66, 0) == 3, "a roll inside the classic middle band should yield tier three");
    BAHAMUT_REQUIRE(MateriaConversionTier(45, true, 67, 0) == 2, "a roll past the classic middle band should yield tier two");
    BAHAMUT_REQUIRE(MateriaConversionTier(50, false, 50, 0) == 4, "a roll on the traditional top boundary should yield tier four");
    BAHAMUT_REQUIRE(MateriaConversionTier(50, false, 51, 0) == 3, "a roll past the traditional top boundary should yield tier three");
    BAHAMUT_REQUIRE(MateriaConversionTier(25, false, 30, 0) == 2, "a roll on the traditional low boundary should yield tier two");
}

} // namespace
