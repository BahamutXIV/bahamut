#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"

#include "battle/spell_interruption.h"

#include <cmath>
#include <cstdint>

namespace
{

bool Close(const double actual, const double expected, const double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

TEST_CASE("Spell interruption skill target follows the growth curve", "[map][spell-interruption]")
{
    BAHAMUT_REQUIRE(bahamut::map::SpellInterruptSkillTarget(1) == 0.0, "level 1 should open the skill target at zero");
    BAHAMUT_REQUIRE(bahamut::map::SpellInterruptSkillTarget(50) == 341.0, "level 50 should close the skill target at 341");
    BAHAMUT_REQUIRE(Close(bahamut::map::SpellInterruptSkillTarget(10), 7.894088663184773, 1e-6), "level 10 should sit on the growth curve");
}

TEST_CASE("Spell interruption level delta bonus scales with the attacker level", "[map][spell-interruption]")
{
    BAHAMUT_REQUIRE(bahamut::map::SpellInterruptLevelDeltaBonus(0) == 0.0, "an even match should add no bonus");
    BAHAMUT_REQUIRE(bahamut::map::SpellInterruptLevelDeltaBonus(-8) == -6.0, "a lower attacker should scale down close to the fight");
    BAHAMUT_REQUIRE(bahamut::map::SpellInterruptLevelDeltaBonus(5) == 22.5, "a higher attacker should scale up quadratically past 2");
}

TEST_CASE("Spell interruption rate clamps and gates by level and damage", "[map][spell-interruption]")
{
    BAHAMUT_REQUIRE(Close(bahamut::map::CalculateSpellInterruptRate(10, 10, 500, 50, 100.0, 0.0, false), 1.4472906395821727, 1e-6), "ten percent of max HP against an even match should rate near 1.45");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpellInterruptRate(10, 10, 500, 500, 0.0, 0.0, false) == 95.0, "a full-HP hit should clamp at the 95 percent cap");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpellInterruptRate(1, 10, 500, 50, 100.0, 0.0, false) == 0.0, "an attacker three or more levels down should never interrupt");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpellInterruptRate(1, 10, 500, 50, 0.0, 0.0, true) == 5.75, "a notorious attacker should bypass the low-level floor");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpellInterruptRate(10, 10, 500, 50, 100.0, 50.0, false) == 0.0, "resistance should cover a small rate");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpellInterruptRate(10, 10, 500, 0, 100.0, 0.0, false) == 0.0, "zero damage should never interrupt");
    BAHAMUT_REQUIRE(bahamut::map::CalculateSpellInterruptRate(10, 10, 0, 50, 100.0, 0.0, false) == 0.0, "zero max HP should never interrupt");
}

TEST_CASE("Spell interruption roll never fires at zero and always fires at total rate", "[map][spell-interruption]")
{
    BAHAMUT_REQUIRE(!bahamut::map::RollSpellInterrupt(0.0, 1000, 7, 50), "a zero rate should never fire");
    BAHAMUT_REQUIRE(bahamut::map::RollSpellInterrupt(100.0, 1000, 7, 50), "a total rate should always fire");
    BAHAMUT_REQUIRE(bahamut::map::RollSpellInterrupt(42.5, 123456, 99, 17) == bahamut::map::RollSpellInterrupt(42.5, 123456, 99, 17), "the draw should be deterministic for its inputs");
}

} // namespace
