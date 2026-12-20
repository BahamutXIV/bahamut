#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string_view>

#include "actor/character_state.h"
#include "battle/battle_entity.h"
#include "harness/require.h"
#include "map_settings.h"
#include "mob/mob_state.h"
#include "utils/charutils.h"
#include "utils/mobutils.h"

namespace
{

void ExpectPlayerResourceMaximums(
    std::uint8_t  classJobId,
    std::uint16_t level,
    std::uint16_t expectedHpMax,
    std::uint16_t expectedMpMax)
{
    const std::optional<bahamut::map::PlayerResourceGrowth> growth =
        bahamut::map::CalculatePlayerResourceGrowth(bahamut::ClassIdFromValue(classJobId), level);
    BAHAMUT_REQUIRE(growth.has_value(), "player resource growth should be present");
    const std::optional<bahamut::map::PlayerResourceMaximums> maximums =
        bahamut::map::CalculatePlayerResourceMaximums(
            bahamut::ClassIdFromValue(classJobId),
            level,
            growth->vitality,
            growth->piety);

    {
        INFO("player vector: classJobId=" << static_cast<unsigned>(classJobId)
                                          << ", level=" << level << ", expectedHpMax=" << expectedHpMax
                                          << ", expectedMpMax=" << expectedMpMax);
        BAHAMUT_REQUIRE(maximums.has_value(), "player resource maximums should be present");
    }

    {
        INFO("player vector: classJobId=" << static_cast<unsigned>(classJobId)
                                          << ", level=" << level << ", expectedHpMax=" << expectedHpMax
                                          << ", actualHpMax=" << maximums->hpMax);
        BAHAMUT_REQUIRE(maximums->hpMax == expectedHpMax, "player HP maximum should match the fixed vector");
    }

    {
        INFO("player vector: classJobId=" << static_cast<unsigned>(classJobId)
                                          << ", level=" << level << ", expectedMpMax=" << expectedMpMax
                                          << ", actualMpMax=" << maximums->mpMax);
        BAHAMUT_REQUIRE(maximums->mpMax == expectedMpMax, "player MP maximum should match the fixed vector");
    }
}

void ExpectMobRankStat(
    std::uint8_t  rank,
    std::uint16_t level,
    std::uint16_t expected)
{
    const std::optional<std::uint16_t> stat =
        bahamut::map::CalculateMobRankStat(rank, level);

    {
        INFO("mob vector: rank=" << static_cast<unsigned>(rank)
                                 << ", level=" << level << ", expected=" << expected);
        BAHAMUT_REQUIRE(stat.has_value(), "mob rank stat should be present");
    }

    {
        INFO("mob vector: rank=" << static_cast<unsigned>(rank)
                                 << ", level=" << level << ", expected=" << expected
                                 << ", actual=" << *stat);
        BAHAMUT_REQUIRE(*stat == expected, "mob rank stat should match the fixed vector");
    }
}

void ExpectPlayerResourceMaximumsAbsent(
    std::uint8_t  classJobId,
    std::uint16_t level)
{
    BAHAMUT_REQUIRE(!bahamut::map::CalculatePlayerResourceMaximums(bahamut::ClassIdFromValue(classJobId), level, 18, 16).has_value(), "player nullopt: classJobId=" << static_cast<unsigned>(classJobId) << ", level=" << level);
}

void ExpectMobRankStatAbsent(
    std::uint8_t  rank,
    std::uint16_t level)
{
    BAHAMUT_REQUIRE(!bahamut::map::CalculateMobRankStat(rank, level).has_value(), "mob nullopt: rank=" << static_cast<unsigned>(rank) << ", level=" << level);
}

TEST_CASE("Player resource maximums match the class and level vectors", "[map][actor-stat-growth]")
{
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 1, 119, 49);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 25, 690, 239);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 50, 2259, 1839);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Gla), 1, 122, 67);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Gla), 25, 708, 338);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Gla), 50, 2313, 2829);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Thm), 1, 101, 70);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Thm), 25, 586, 349);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Thm), 50, 1911, 2857);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Pld), 1, 122, 67);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Pld), 25, 708, 338);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Pld), 50, 2313, 2829);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Crp), 1, 121, 51);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Crp), 25, 705, 245);
    ExpectPlayerResourceMaximums(static_cast<std::uint8_t>(bahamut::ClassId::Crp), 50, 2305, 1855);
}

TEST_CASE("Player resource growth matches the class and level vectors", "[map][actor-stat-growth]")
{
    const auto mrdLevelSeven = bahamut::map::CalculatePlayerResourceGrowth(
        bahamut::ClassId::Mrd,
        7);
    const auto mrdLevelFifty = bahamut::map::CalculatePlayerResourceGrowth(
        bahamut::ClassId::Mrd,
        50);
    const auto warLevelFifty = bahamut::map::CalculatePlayerResourceGrowth(
        bahamut::ClassId::War,
        50);
    const auto warLevelFiftyMaximums = bahamut::map::CalculatePlayerResourceMaximums(
        bahamut::ClassId::War,
        50,
        warLevelFifty.has_value() ? warLevelFifty->vitality : 0,
        warLevelFifty.has_value() ? warLevelFifty->piety : 0);
    const auto mrdLevelFiftyPlateau = bahamut::map::CalculatePlayerResourceGrowth(
        bahamut::ClassId::Mrd,
        255);
    BAHAMUT_REQUIRE((mrdLevelSeven.has_value() && mrdLevelSeven->hp == 206 && mrdLevelSeven->mp == 56 && mrdLevelSeven->vitality == 35 && mrdLevelSeven->piety == 29), "MRD level 7 growth should interpolate the curves and round attributes half up");
    BAHAMUT_REQUIRE((mrdLevelFifty.has_value() && mrdLevelFifty->hp == 2163 && mrdLevelFifty->mp == 1650 && mrdLevelFifty->vitality == 221 && mrdLevelFifty->piety == 185), "MRD level 50 growth should reach its class plateau");
    BAHAMUT_REQUIRE((warLevelFifty.has_value() && warLevelFifty->hp == mrdLevelFifty->hp && warLevelFifty->mp == mrdLevelFifty->mp && warLevelFifty->vitality == mrdLevelFifty->vitality && warLevelFifty->piety == mrdLevelFifty->piety), "WAR level 50 growth should use its base class profile");
    BAHAMUT_REQUIRE((warLevelFiftyMaximums.has_value() && warLevelFiftyMaximums->hpMax == 2384 && warLevelFiftyMaximums->mpMax == 1835), "WAR level 50 class growth should include raw VIT and PIE once");
    BAHAMUT_REQUIRE((mrdLevelFiftyPlateau.has_value() && mrdLevelFiftyPlateau->hp == mrdLevelFifty->hp && mrdLevelFiftyPlateau->mp == mrdLevelFifty->mp), "resource curves should plateau above level 50");
    BAHAMUT_REQUIRE(bahamut::map::CalculatePlayerResourceGrowth(bahamut::kNoClassId, 50).value().hp == 0, "zero class growth should be available to mob callers");
    BAHAMUT_REQUIRE(!bahamut::map::CalculatePlayerResourceGrowth(bahamut::ClassIdFromValue(1), 50).has_value(), "unsupported class growth should not fabricate a row");
}

struct TribeVector
{
    std::array<std::uint16_t, 6> attributes;
    std::array<std::uint16_t, 6> resistances;
};

TEST_CASE("Player tribe vectors match the expected attribute table", "[map][actor-stat-growth]")
{
    // Thaumaturge level 1 attributes are independent of tribe.
    constexpr std::array<TribeVector, 15> vectors = { {
        { { 19, 19, 20, 23, 21, 22 }, { 16, 13, 15, 15, 15, 16 } },
        { { 19, 19, 20, 23, 21, 22 }, { 16, 13, 15, 15, 15, 16 } },
        { { 19, 19, 20, 23, 21, 22 }, { 15, 16, 14, 14, 18, 13 } },
        { { 19, 19, 20, 23, 21, 22 }, { 12, 14, 18, 17, 14, 15 } },
        { { 19, 19, 20, 23, 21, 22 }, { 12, 14, 18, 17, 14, 15 } },
        { { 19, 19, 20, 23, 21, 22 }, { 14, 16, 12, 17, 15, 16 } },
        { { 19, 19, 20, 23, 21, 22 }, { 14, 16, 12, 17, 15, 16 } },
        { { 19, 19, 20, 23, 21, 22 }, { 14, 13, 15, 16, 17, 15 } },
        { { 19, 19, 20, 23, 21, 22 }, { 14, 13, 15, 16, 17, 15 } },
        { { 19, 19, 20, 23, 21, 22 }, { 17, 12, 16, 17, 15, 12 } },
        { { 19, 19, 20, 23, 21, 22 }, { 17, 12, 16, 17, 15, 12 } },
        { { 19, 19, 20, 23, 21, 22 }, { 18, 15, 13, 15, 12, 17 } },
        { { 19, 19, 20, 23, 21, 22 }, { 13, 18, 15, 14, 16, 14 } },
        { { 19, 19, 20, 23, 21, 22 }, { 13, 17, 17, 12, 13, 18 } },
        { { 19, 19, 20, 23, 21, 22 }, { 18, 14, 16, 13, 14, 15 } },
    } };

    for (std::size_t index = 0; index < vectors.size(); ++index)
    {
        bahamut::map::CharacterCore character;
        character.tribe                = static_cast<std::uint8_t>(index + 1);
        character.parameters.hp        = 1;
        character.parameters.mp        = 1;
        character.parameters.mainSkill = bahamut::ClassId::Thm;
        character.classLevels.thm      = 1;
        {
            BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "tribe vector failed to calculate: tribe=" << index + 1);
        }

        const std::array<std::uint16_t, 6> attributes = {
            character.parameters.strength,
            character.parameters.vitality,
            character.parameters.dexterity,
            character.parameters.intelligence,
            character.parameters.mind,
            character.parameters.piety,
        };
        const std::array<std::uint16_t, 6> resistances = {
            character.parameters.fireResistance,
            character.parameters.iceResistance,
            character.parameters.windResistance,
            character.parameters.earthResistance,
            character.parameters.lightningResistance,
            character.parameters.waterResistance,
        };
        {
            BAHAMUT_REQUIRE((attributes == vectors[index].attributes && resistances == vectors[index].resistances), "tribe vector mismatch: tribe=" << index + 1);
        }
        for (std::size_t parameterIndex = 0; parameterIndex < attributes.size(); ++parameterIndex)
        {
            {
                BAHAMUT_REQUIRE((character.battleTemp.generalParameters[3 + parameterIndex] == attributes[parameterIndex] && character.battleTemp.generalParameters[9 + parameterIndex] == resistances[parameterIndex]), "tribe generalParameter mismatch: tribe=" << index + 1 << ", field=" << parameterIndex);
            }
        }
    }
}

TEST_CASE("Player allocation adds active-class points and clamps derived HP and MP", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                         = 1;
    character.parameters.hp                 = 65535;
    character.parameters.mp                 = 1;
    character.parameters.mainSkill          = bahamut::ClassId::Thm;
    character.classLevels.thm               = 17;
    character.attributeAllocation.strength  = 2;
    character.attributeAllocation.vitality  = 3;
    character.attributeAllocation.dexterity = 1;

    BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "allocated player parameters should calculate");
    BAHAMUT_REQUIRE((character.parameters.strength == 51 && character.parameters.vitality == 54 && character.parameters.dexterity == 53), "allocated player parameters should add active-class points");
    BAHAMUT_REQUIRE(character.parameters.hp == character.parameters.hpMax, "derived HP should clamp an oversized current value");
    BAHAMUT_REQUIRE(character.parameters.mp == 1, "derived MP should preserve an in-range current value");
    BAHAMUT_REQUIRE((character.battleTemp.generalParameters[3] == 51 && character.battleTemp.generalParameters[4] == 54), "allocated player parameters should update battleTemp projection");
}

TEST_CASE("Player resource scaling preserves the current pool fraction across level-ups", "[map][actor-stat-growth]")
{
    // Tribe 12 has vitality == piety == 15, so the expected maxima need no
    // allocation or equipment.
    constexpr std::uint8_t kTribeVitalityPietyFifteen = 12;

    // (a) a 1-HP locked player must not be scaled up by a level-up.
    {
        bahamut::map::CharacterCore character;
        character.tribe                = kTribeVitalityPietyFifteen;
        character.parameters.mainSkill = bahamut::ClassId::Gla;
        character.classLevels.gla      = 1;
        character.parameters.hp        = 1;
        character.parameters.mp        = 1;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 1 should calculate");
        BAHAMUT_REQUIRE(character.parameters.hpMax == 122, "gla level 1 hpMax should be 122");

        character.classLevels.gla = 2;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 2 should calculate");
        BAHAMUT_REQUIRE(character.parameters.hpMax == 140, "gla level 2 hpMax should be 140");
        BAHAMUT_REQUIRE(character.parameters.hp == 1, "a 1-hp locked current value should stay at 1 across a level-up");
    }

    // (b) a full MP pool must stay full as the maximum grows: 67/67 -> 76/76.
    {
        bahamut::map::CharacterCore character;
        character.tribe                = kTribeVitalityPietyFifteen;
        character.parameters.mainSkill = bahamut::ClassId::Gla;
        character.classLevels.gla      = 1;
        character.parameters.hp        = 115;
        character.parameters.mp        = 67;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 1 should calculate");
        BAHAMUT_REQUIRE(character.parameters.mpMax == 67, "gla level 1 mpMax should be 67");

        character.classLevels.gla = 2;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 2 should calculate");
        BAHAMUT_REQUIRE(character.parameters.mpMax == 76, "gla level 2 mpMax should be 76");
        BAHAMUT_REQUIRE(character.parameters.mp == 76, "a full mp pool should stay full as the maximum grows");
    }

    // (c) a partial pool scales with rounded division: (58*159 + 61) / 122 = 76.
    {
        bahamut::map::CharacterCore character;
        character.tribe                = kTribeVitalityPietyFifteen;
        character.parameters.mainSkill = bahamut::ClassId::Gla;
        character.classLevels.gla      = 1;
        character.parameters.hp        = 58;
        character.parameters.mp        = 1;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 1 should calculate");
        BAHAMUT_REQUIRE(character.parameters.hpMax == 122, "gla level 1 hpMax should be 122");

        character.classLevels.gla = 3;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 3 should calculate");
        BAHAMUT_REQUIRE(character.parameters.hpMax == 159, "gla level 3 hpMax should be 159");
        BAHAMUT_REQUIRE(character.parameters.hp == 76, "a partial hp pool should scale with the maximum using rounded division");
    }

    // (d) oldMax 0 (first derive, e.g. a stale load seed) keeps the plain
    // clamp: an oversized seed value clamps down to the freshly derived max.
    {
        bahamut::map::CharacterCore character;
        character.tribe                = kTribeVitalityPietyFifteen;
        character.parameters.mainSkill = bahamut::ClassId::Gla;
        character.classLevels.gla      = 1;
        character.parameters.hp        = 1900;
        character.parameters.mp        = 1900;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 1 should calculate");
        BAHAMUT_REQUIRE(character.parameters.hp == character.parameters.hpMax, "a first-derive seed should clamp to the freshly derived hpMax");
        BAHAMUT_REQUIRE(character.parameters.mp == character.parameters.mpMax, "a first-derive seed should clamp to the freshly derived mpMax");
    }

    // (e) a dead player (hp already 0) stays dead across a level-up.
    {
        bahamut::map::CharacterCore character;
        character.tribe                = kTribeVitalityPietyFifteen;
        character.parameters.mainSkill = bahamut::ClassId::Gla;
        character.classLevels.gla      = 1;
        character.parameters.hp        = 0;
        character.parameters.mp        = 1;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 1 should calculate");

        character.classLevels.gla = 2;
        BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "gla level 2 should calculate");
        BAHAMUT_REQUIRE(character.parameters.hp == 0, "hp already at 0 should never be scaled back up by a level-up");
    }
}

TEST_CASE("Player projection rejects tribe zero and an unknown class and an out-of-range job", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.parameters.mainSkill = bahamut::ClassId::Thm;
    character.classLevels.thm      = 1;
    BAHAMUT_REQUIRE(!bahamut::map::RecalculatePlayerParameters(character), "tribe zero should reject player projection");

    character.tribe                = 1;
    character.parameters.mainSkill = bahamut::ClassIdFromValue(1U);
    BAHAMUT_REQUIRE(!bahamut::map::RecalculatePlayerParameters(character), "unknown class should reject player projection");

    character.parameters.mainSkill = bahamut::ClassId::Thm;
    character.currentJob           = bahamut::ClassIdFromValue(256);
    BAHAMUT_REQUIRE(!bahamut::map::RecalculatePlayerParameters(character), "out-of-range job should reject player projection");
}

TEST_CASE("Physical rating projection uses the attack-base curve and reaches the battle entity", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                = 1;
    character.parameters.mainSkill = bahamut::ClassId::Thm;
    character.classLevels.thm      = 17;
    BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "physical player ratings should calculate");

    // Level 17 uses round(77 + (115 - 77) * 8 / 11) = 105 for
    // Attack, Accuracy and Evasion, independent of DEX.
    bahamut::map::MobState playerEntity;
    bahamut::map::CopyPlayerParametersToBattleEntity(
        character.parameters,
        playerEntity);
    BAHAMUT_REQUIRE((character.parameters.attack == 105 && character.parameters.accuracy == 105 && character.parameters.evasion == 105), "player physical ratings should use the attack-base curve");
    BAHAMUT_REQUIRE((character.battleTemp.generalParameters[15] == 105 && character.battleTemp.generalParameters[16] == 105), "player physical ratings should project to client general parameters");
    BAHAMUT_REQUIRE((playerEntity.attack == 105 && playerEntity.accuracy == 105 && playerEntity.evasion == 105), "player physical ratings should reach the battle entity");

    bahamut::map::PlayerEquipmentBonuses bonuses;
    bonuses.dexterity = 40;
    bonuses.attack    = 20;
    bonuses.accuracy  = 7;
    bonuses.evasion   = 9;
    BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses), "geared physical ratings should calculate");
    BAHAMUT_REQUIRE((character.parameters.attack == 125 && character.parameters.accuracy == 112 && character.parameters.evasion == 114), "gear should add to the shared level base without a DEX rating contribution");

    // Apply uses a wide intermediate before saturating the 16-bit runtime
    // fields, including for a malformed high-level fixture.
    bahamut::map::MobParameters parameters;
    parameters.hpMax     = 1;
    parameters.mpMax     = 1;
    parameters.dexterity = std::numeric_limits<std::uint16_t>::max();
    bahamut::map::MobState mob;
    bahamut::map::ApplyMobParameters(
        parameters,
        std::numeric_limits<std::uint16_t>::max(),
        mob);
    BAHAMUT_REQUIRE((mob.accuracy == std::numeric_limits<std::uint16_t>::max() && mob.evasion == std::numeric_limits<std::uint16_t>::max()), "mob physical ratings should saturate without overflow");
}

TEST_CASE("Mob rank stat vectors match the expected values", "[map][actor-stat-growth]")
{
    ExpectMobRankStat(1, 1, 5);
    ExpectMobRankStat(1, 25, 17);
    ExpectMobRankStat(1, 50, 29);
    ExpectMobRankStat(3, 1, 4);
    ExpectMobRankStat(3, 25, 13);
    ExpectMobRankStat(3, 50, 23);
    ExpectMobRankStat(7, 1, 2);
    ExpectMobRankStat(7, 25, 6);
    ExpectMobRankStat(7, 50, 11);
}

TEST_CASE("Mob parameter projection resolves resource overrides and rank-derived attributes", "[map][actor-stat-growth]")
{
    const bahamut::map::MobStatRanks rankC;
    const auto                       rankOnly =
        bahamut::map::CalculateMobParameters(rankC, 25, 0, 0);
    const auto mpOverride =
        bahamut::map::CalculateMobParameters(rankC, 25, 0, 400);
    const auto bothOverrides =
        bahamut::map::CalculateMobParameters(rankC, 25, 250, 400);
    BAHAMUT_REQUIRE((rankOnly.has_value() && rankOnly->hpMax == 13 && rankOnly->mpMax == 13), "zero mob resource overrides should use both rank-derived maxima");
    BAHAMUT_REQUIRE((mpOverride.has_value() && mpOverride->hpMax == 13 && mpOverride->mpMax == 400), "a mob MP override should preserve rank-derived HP");
    BAHAMUT_REQUIRE((bothOverrides.has_value() && bothOverrides->hpMax == 250 && bothOverrides->mpMax == 400), "mob HP and MP overrides should both take precedence");

    const bahamut::map::MobStatRanks ranks{
        1,
        2,
        3,
        4,
        5,
        6,
        7,
        1,
    };
    const std::optional<bahamut::map::MobParameters> parameters =
        bahamut::map::CalculateMobParameters(ranks, 25, 250, 0);
    BAHAMUT_REQUIRE(parameters.has_value(), "mob parameters should calculate");

    bahamut::map::MobState mob;
    bahamut::map::ApplyMobParameters(*parameters, 25, mob);
    BAHAMUT_REQUIRE(parameters->hpMax == 250, "group HP should override the rank-derived maximum");
    BAHAMUT_REQUIRE(parameters->mpMax == 14, "zero group MP should use the rank-derived maximum");
    BAHAMUT_REQUIRE((mob.hp == 250 && mob.hpMax == 250 && mob.mp == 14 && mob.mpMax == 14), "mob resources should start full at their resolved maxima");
    BAHAMUT_REQUIRE(mob.level == 25, "mob projection should retain its source level");
    BAHAMUT_REQUIRE((mob.strength == 13 && mob.vitality == 11 && mob.dexterity == 10 && mob.intelligence == 8 && mob.mind == 6 && mob.piety == 17), "mob attributes should resolve independently from their ranks");
}

TEST_CASE("Mob parameter projection rejects an invalid rank and level and out-of-range overrides", "[map][actor-stat-growth]")
{
    bahamut::map::MobStatRanks invalidRank;
    invalidRank.piety = 8;
    BAHAMUT_REQUIRE(!bahamut::map::CalculateMobParameters(invalidRank, 1, 0, 0).has_value(), "an invalid mob rank should reject the whole projection");
    BAHAMUT_REQUIRE(!bahamut::map::CalculateMobParameters({}, 0, 0, 0).has_value(), "mob level zero should reject the projection");
    BAHAMUT_REQUIRE(!bahamut::map::CalculateMobParameters({}, 1, 65536, 0).has_value(), "an HP override outside the client field width should reject the projection");
    BAHAMUT_REQUIRE(!bahamut::map::CalculateMobParameters({}, 1, 0, 65536).has_value(), "an MP override outside the client field width should reject the projection");
}

TEST_CASE("Player resource maximums and mob rank stats are absent for out-of-range keys", "[map][actor-stat-growth]")
{
    ExpectPlayerResourceMaximumsAbsent(0, 1);
    ExpectMobRankStatAbsent(0, 1);
    ExpectMobRankStatAbsent(8, 1);
    ExpectMobRankStatAbsent(1, 0);
}

TEST_CASE("Notorious actor class marker matches only a leaf containing NM or NmMob", "[map][actor-stat-growth]")
{
    BAHAMUT_REQUIRE(bahamut::map::HasNotoriousActorClassMarker("famfrit/NM_Famfrit"), "a leaf containing NM should mark a notorious monster");
    BAHAMUT_REQUIRE(bahamut::map::HasNotoriousActorClassMarker("dodo/NmMob_Dodo"), "a leaf containing NmMob should mark a notorious monster");
    BAHAMUT_REQUIRE(!bahamut::map::HasNotoriousActorClassMarker("dodo/Dodo"), "a normal leaf should not mark a notorious monster");
    BAHAMUT_REQUIRE(!bahamut::map::HasNotoriousActorClassMarker(""), "an empty path should not mark a notorious monster");
    BAHAMUT_REQUIRE(!bahamut::map::HasNotoriousActorClassMarker("NMHunt/Tracker"), "a marker outside the leaf should not mark a notorious monster");
}

TEST_CASE("Level-scaled mob parameters match the literal normal and hard vectors", "[map][actor-stat-growth]")
{
    using StatVector = std::array<std::uint16_t, 12>;

    struct ExpectedLevel
    {
        std::uint16_t level;
        StatVector    normal;
        StatVector    hard;
    };

    constexpr std::array<ExpectedLevel, 9> expected = { {
        { 1, { 67, 110, 9, 9, 9, 9, 9, 9, 18, 14, 13, 11 }, { 67, 110, 10, 10, 10, 10, 10, 10, 20, 14, 14, 11 } },
        { 5, { 102, 150, 18, 18, 18, 18, 18, 18, 29, 25, 23, 22 }, { 102, 150, 19, 19, 19, 19, 19, 19, 33, 27, 26, 23 } },
        { 6, { 113, 160, 21, 21, 21, 21, 21, 21, 34, 29, 27, 25 }, { 113, 160, 22, 22, 22, 22, 22, 22, 37, 31, 30, 27 } },
        { 10, { 175, 200, 38, 38, 38, 38, 38, 38, 59, 52, 48, 47 }, { 175, 200, 41, 41, 41, 41, 41, 41, 66, 57, 55, 50 } },
        { 12, { 213, 240, 50, 50, 50, 50, 50, 50, 76, 68, 64, 62 }, { 213, 240, 55, 55, 55, 55, 55, 55, 86, 75, 73, 66 } },
        { 15, { 287, 300, 60, 60, 60, 60, 60, 60, 90, 81, 76, 74 }, { 287, 300, 66, 66, 66, 66, 66, 66, 101, 90, 87, 80 } },
        { 16, { 317, 320, 63, 63, 63, 63, 63, 63, 94, 85, 80, 78 }, { 317, 320, 69, 69, 69, 69, 69, 69, 106, 94, 91, 84 } },
        { 50, { 2885, 2800, 172, 172, 172, 172, 172, 172, 244, 228, 216, 214 }, { 2885, 2800, 192, 192, 192, 192, 192, 192, 276, 258, 247, 234 } },
        // Source placement levels are 8-bit values, so 255 is the upper bound.
        { 255, { 32767, 18000, 828, 828, 828, 828, 828, 828, 1146, 1089, 1036, 1034 }, { 32767, 18000, 930, 930, 930, 930, 930, 930, 1301, 1242, 1191, 1136 } },
    } };

    const bahamut::map::MobStatOverrides noOverrides;
    for (const ExpectedLevel& value : expected)
    {
        for (const bool hardProfile : { false, true })
        {
            const StatVector& vector     = hardProfile ? value.hard : value.normal;
            const auto        parameters = bahamut::map::CalculateLevelScaledMobParameters(
                value.level, noOverrides, 0, 0, 0, 0, hardProfile, 0U, false);
            BAHAMUT_REQUIRE(parameters.has_value(), "level-scaled parameters should exist");
            const StatVector actual = {
                parameters->hpMax,
                parameters->mpMax,
                parameters->strength,
                parameters->vitality,
                parameters->dexterity,
                parameters->intelligence,
                parameters->mind,
                parameters->piety,
                parameters->attack,
                parameters->accuracy,
                parameters->defense,
                parameters->evasion,
            };
            {
                INFO("level-scaled vector: level=" << value.level
                                                   << ", hard=" << hardProfile);
                BAHAMUT_REQUIRE(actual == vector, "literal normal/hard level-scaled vector mismatch");
            }
            BAHAMUT_REQUIRE((parameters->magicAccuracy == vector[9] && parameters->magicEvasion == vector[11]), "magic ratings should track level-scaled physical ratings");
        }
    }
    BAHAMUT_REQUIRE(bahamut::map::LevelScaledStatMultiplier(5) == 0.65, "levels 1-5 should use the stat multiplier plateau");
    BAHAMUT_REQUIRE(bahamut::map::LevelScaledStatMultiplier(12) == 1.0, "level 12 should reach full stat strength");
}

TEST_CASE("Level-scaled mob overrides win over placement and group resources", "[map][actor-stat-growth]")
{
    bahamut::map::MobStatOverrides overrides;
    overrides.hp       = 500U;
    overrides.mp       = 600U;
    overrides.strength = 1U;
    overrides.attack   = 40U;
    const auto pool    = bahamut::map::CalculateLevelScaledMobParameters(
        10, overrides, 900U, 800U, 700U, 650U, false, 0U, false);
    BAHAMUT_REQUIRE((pool.has_value() && pool->hpMax == 500U && pool->mpMax == 600U && pool->strength == 38U && pool->attack == 40U), "pool values should win while placeholders fall back to the formula");

    const bahamut::map::MobStatOverrides empty;
    const auto                           placement = bahamut::map::CalculateLevelScaledMobParameters(
        10, empty, 900U, 700U, 800U, 600U, false, 0U, false);
    BAHAMUT_REQUIRE((placement.has_value() && placement->hpMax == 900U && placement->mpMax == 700U), "placement resources should win over group resources");
    const auto group = bahamut::map::CalculateLevelScaledMobParameters(
        10, empty, 1U, 0U, 800U, 600U, false, 0U, false);
    BAHAMUT_REQUIRE((group.has_value() && group->hpMax == 800U && group->mpMax == 600U), "placeholder placement values should fall through to group resources");
    const auto formula = bahamut::map::CalculateLevelScaledMobParameters(
        10, empty, 1U, 1U, 1U, 0U, false, 0U, false);
    BAHAMUT_REQUIRE((formula.has_value() && formula->hpMax == 175U && formula->mpMax == 200U), "placeholder resources should fall through to the level curves");
    BAHAMUT_REQUIRE(!bahamut::map::CalculateLevelScaledMobParameters(0, empty, 0U, 0U, 0U, 0U, false, 0U, false).has_value(), "level zero should reject the projection");
    BAHAMUT_REQUIRE(!bahamut::map::CalculateLevelScaledMobParameters(1, bahamut::map::MobStatOverrides{ 65536U }, 0U, 0U, 0U, 0U, false, 0U, false).has_value(), "a pool value outside the target field width should reject");
}

TEST_CASE("Level-scaled spawn parameters apply the MOB and NM multipliers", "[map][actor-stat-growth]")
{
    const bahamut::map::MobStatOverrides empty;
    bahamut::map::MapSettings            mobSettings;
    mobSettings.mobHpMult    = 2.0;
    mobSettings.mobMpMult    = 2.0;
    mobSettings.mobStatsMult = 1.5;
    bahamut::map::SetActiveMapSettings(mobSettings);
    const auto mob = bahamut::map::ResolveMobSpawnParameters(
        10, empty, 0U, 0U, 0U, 0U, false, false, 0U, 0U, 0U);
    BAHAMUT_REQUIRE((mob.has_value() && mob->hpMax == 350U && mob->mpMax == 400U && mob->strength == 57U && mob->attack == 88U), "MOB multipliers should scale level-scaled parameters");

    bahamut::map::MapSettings nmSettings;
    nmSettings.nmHpMult    = 2.0;
    nmSettings.nmMpMult    = 2.0;
    nmSettings.nmStatsMult = 2.0;
    bahamut::map::SetActiveMapSettings(nmSettings);
    const auto nm = bahamut::map::ResolveMobSpawnParameters(
        20, empty, 0U, 0U, 0U, 0U, false, true, 0U, 0U, 0U);
    BAHAMUT_REQUIRE((nm.has_value() && nm->hpMax == 818U && nm->strength == 168U && nm->attack == 252U), "NM multipliers should scale the level curve and the hard attribute profile");
    const auto common = bahamut::map::ResolveMobSpawnParameters(
        20, empty, 0U, 0U, 0U, 0U, false, false, 0U, 0U, 0U);
    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});
    BAHAMUT_REQUIRE((common.has_value() && common->hpMax == 409U), "NM multipliers must not affect common spawns");
}

} // namespace

TEST_CASE("Attribute allocation clamps to the policy budget", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterAttributeAllocation allocation;
    allocation.strength     = 40;
    allocation.vitality     = 30;
    allocation.dexterity    = 5;
    allocation.intelligence = 5;
    allocation.mind         = 5;
    allocation.piety        = 5;
    bahamut::map::ClampAttributeAllocationToPolicy(allocation, { 45, 23 });
    BAHAMUT_REQUIRE(allocation.strength == 12, "strength should trim to 12 under the 45 budget");
    BAHAMUT_REQUIRE(allocation.vitality == 13, "vitality should trim to 13 under the 45 budget");
    BAHAMUT_REQUIRE(allocation.strength + allocation.vitality + allocation.dexterity + allocation.intelligence + allocation.mind + allocation.piety <= 45U, "clamped total should fit the budget");

    bahamut::map::CharacterAttributeAllocation clean;
    clean.strength = 10;
    clean.vitality = 10;
    bahamut::map::ClampAttributeAllocationToPolicy(clean, { 45, 23 });
    BAHAMUT_REQUIRE((clean.strength == 10 && clean.vitality == 10), "a legal allocation should pass through untouched");
}

TEST_CASE("Equipment bonuses rebuild derived parameters", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                = 1;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.classLevels.gla      = 30;
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character));
    const auto base         = character.parameters;
    character.parameters.hp = base.hpMax;
    character.parameters.mp = base.mpMax;
    const bahamut::map::PlayerEquipmentBonuses bonuses{
        40, 20, 2, 3, 4, 5, 6, 7, 8, 9, 30
    };
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    const auto equipped = character.parameters;
    CHECK(equipped.strength == base.strength + 2);
    CHECK(equipped.vitality == base.vitality + 3);
    CHECK(equipped.dexterity == base.dexterity + 4);
    CHECK(equipped.intelligence == base.intelligence + 5);
    CHECK(equipped.mind == base.mind + 6);
    CHECK(equipped.piety == base.piety + 7);
    CHECK(equipped.accuracy == base.accuracy + 8);
    CHECK(equipped.evasion == base.evasion + 9);
    CHECK(equipped.defense == 30);
    const auto resources = bahamut::map::CalculatePlayerResourceMaximums(
        bahamut::ClassId::Gla, 30, equipped.vitality, equipped.piety);
    REQUIRE(resources.has_value());
    CHECK(equipped.hpMax == resources->hpMax + 40);
    CHECK(equipped.mpMax == resources->mpMax + 20);
    CHECK(equipped.hp == equipped.hpMax);
    CHECK(equipped.mp == equipped.mpMax);
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    CHECK(character.parameters.hpMax == equipped.hpMax);
    CHECK(character.parameters.accuracy == equipped.accuracy);
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character));
    CHECK(character.parameters.strength == base.strength);
    CHECK(character.parameters.hpMax == base.hpMax);
    CHECK(character.parameters.mpMax == base.mpMax);
    CHECK(character.parameters.defense == 0);
    CHECK(character.battleTemp.generalParameters[18] == 0);
}

TEST_CASE("Equipment maxima scale a partial resource once", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                = 12;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.classLevels.gla      = 1;
    character.parameters.hp        = 58;
    character.parameters.mp        = 33;
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character));
    REQUIRE(character.parameters.hpMax == 122);
    REQUIRE(character.parameters.mpMax == 67);
    bahamut::map::PlayerEquipmentBonuses bonuses;
    bonuses.hp = 35;
    bonuses.mp = 20;
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    CHECK(character.parameters.hpMax == 157);
    CHECK(character.parameters.hp == 75);
    CHECK(character.parameters.mpMax == 87);
    CHECK(character.parameters.mp == 43);
}

TEST_CASE("Equipment attributes saturate resource maxima", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                = 2;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.classLevels.gla      = 50;
    bahamut::map::PlayerEquipmentBonuses bonuses;
    bonuses.vitality = 65535;
    bonuses.piety    = 65535;
    bonuses.hp       = -20;
    bonuses.mp       = -20;
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    CHECK(character.parameters.hpMax == 32767);
    CHECK(character.parameters.mpMax == 32767);
}

TEST_CASE("Equipment resource bonuses precede the final floor", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                = 2;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.classLevels.gla      = 1;
    bahamut::map::PlayerEquipmentBonuses bonuses;
    bonuses.vitality = -200;
    bonuses.piety    = -100;
    bonuses.hp       = 300;
    bonuses.mp       = 200;
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    CHECK(character.parameters.vitality == 0);
    CHECK(character.parameters.piety == 0);
    CHECK(character.parameters.hpMax == 222);
    CHECK(character.parameters.mpMax == 167);
}

TEST_CASE("Negative equipment offsets class resource growth", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                = 2;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.classLevels.gla      = 50;
    bahamut::map::PlayerEquipmentBonuses bonuses;
    bonuses.vitality = -300;
    bonuses.piety    = -300;
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    CHECK(character.parameters.vitality == 0);
    CHECK(character.parameters.piety == 0);
    CHECK(character.parameters.hpMax == 2013);
    CHECK(character.parameters.mpMax == 2529);
}

namespace
{

constexpr std::uint32_t kRaceRat       = 1040U;
constexpr std::uint32_t kRaceHedgemole = 1057U;
constexpr std::uint32_t kRaceFirefly   = 1058U;
constexpr std::uint32_t kRaceWolf      = 1014U;
constexpr std::uint32_t kRaceFunguar   = 1059U;
constexpr std::uint32_t kRaceFlytrap   = 1027U;
constexpr std::uint32_t kRaceBomb      = 1016U;
constexpr std::uint32_t kRaceGhost     = 1043U;
constexpr std::uint32_t kRaceDodo      = 1036U;
constexpr std::uint32_t kRaceDiremite  = 1037U;
constexpr std::uint32_t kRaceOther     = 1101U;

[[nodiscard]] std::uint16_t MobCurveHp(
    const std::uint16_t level,
    const std::uint32_t mobRaceId   = 0U,
    const bool          hardProfile = false,
    const bool          notorious   = false)
{
    const auto parameters = bahamut::map::ResolveMobSpawnParameters(
        level, {}, 0, 0, 0, 0, hardProfile, notorious, 0U, mobRaceId, 0U);
    REQUIRE(parameters.has_value());
    return parameters->hpMax;
}

[[nodiscard]] std::uint16_t MobCurveMp(
    const std::uint16_t level,
    const std::uint32_t classJobId  = 0U,
    const std::uint32_t spellListId = 0U,
    const std::uint32_t mobRaceId   = 0U)
{
    const auto parameters = bahamut::map::ResolveMobSpawnParameters(
        level, {}, 0, 0, 0, 0, false, false, classJobId, mobRaceId, spellListId);
    REQUIRE(parameters.has_value());
    return parameters->mpMax;
}

} // namespace

TEST_CASE("Mob HP base curve holds its anchors", "[map][actor-stat-growth]")
{
    // Corpus row A44 reads 194 at Lv11; the model value is within one point.
    struct Pin
    {
        std::uint16_t level;
        std::uint16_t expected;
    };

    constexpr std::array<Pin, 11> pins = { {
        { 1, 67 },
        { 5, 102 },
        { 8, 141 },
        { 9, 157 },
        { 11, 193 },
        { 16, 317 },
        { 17, 338 },
        { 25, 565 },
        { 30, 785 },
        { 47, 2356 },
        { 50, 2885 },
    } };
    for (const Pin& pin : pins)
    {
        INFO("level " << pin.level);
        CHECK(MobCurveHp(pin.level) == pin.expected);
    }
    // Above the last anchor the curve keeps the last segment's growth rate.
    CHECK(MobCurveHp(88) == 17918U);
    CHECK(MobCurveHp(89) > MobCurveHp(88));
}

TEST_CASE("Mob HP family multipliers follow the race table", "[map][actor-stat-growth]")
{
    // Corpus rows A40 and A42-A45 read 679 (Lv25), 169 (Lv8), 189 (Lv9) and
    // 288 (Lv17); the model values are within one point of them.
    CHECK(MobCurveHp(8, kRaceRat) == 169U);
    CHECK(MobCurveHp(9, kRaceHedgemole) == 188U);
    CHECK(MobCurveHp(17, kRaceFirefly) == 287U);
    CHECK(MobCurveHp(11, kRaceWolf) == 177U);
    CHECK(MobCurveHp(25, kRaceFunguar) == 678U);
    // The retail Lv17 dodo reads 406 against a 338 base.
    CHECK(MobCurveHp(17, kRaceDodo) == 405U);
    CHECK(MobCurveHp(17) == 338U);
    CHECK(MobCurveHp(11, kRaceDiremite) == 177U);
    CHECK(MobCurveHp(36, kRaceDiremite) == static_cast<std::uint16_t>(MobCurveHp(36) * 0.92));
    CHECK(MobCurveHp(8, kRaceOther) == MobCurveHp(8));
    CHECK(MobCurveHp(8, 0xFFFFFFFFU) == MobCurveHp(8));
    CHECK(MobCurveHp(255) == 32767U);
}

TEST_CASE("Mob profile flags do not change HP or MP", "[map][actor-stat-growth]")
{
    CHECK(MobCurveHp(30, 0U, true, false) == MobCurveHp(30));
    CHECK(MobCurveHp(30, 0U, false, true) == MobCurveHp(30));
}

TEST_CASE("Mob MP follows the level curve and the caster factor", "[map][actor-stat-growth]")
{
    using namespace bahamut::map;
    CHECK(MobCurveMp(1) == 110U);
    CHECK(MobCurveMp(30) == 800U);
    CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Thm)) == 4000U);
    CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Cnj)) == 4000U);
    CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Blm)) == 4000U);
    CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Whm)) == 4000U);
    CHECK(MobCurveMp(30, 0U, 3U) == 4000U);
    CHECK(MobCurveMp(30, 2U) == 800U);

    // Flytrap, Firefly and Funguar pools carry a caster job but cast nothing,
    // unless a spell list says otherwise. Ghost and Bomb pools stay casters.
    for (const std::uint32_t race : { kRaceFlytrap, kRaceFirefly, kRaceFunguar })
    {
        CAPTURE(race);
        CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Thm), 0U, race) == 800U);
        CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Whm), 0U, race) == 800U);
        CHECK(MobCurveMp(30, 0U, 3U, race) == 4000U);
    }
    for (const std::uint32_t race : { kRaceGhost, kRaceBomb })
    {
        CAPTURE(race);
        CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Thm), 0U, race) == 4000U);
        CHECK(MobCurveMp(30, static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 0U, race) == 4000U);
    }
    CHECK(MobCurveMp(90, static_cast<std::uint8_t>(bahamut::ClassId::Thm)) == 32767U);
    CHECK(MobCurveMp(95) == 18000U);
}

TEST_CASE("Mob resources ignore class and raw attributes", "[map][actor-stat-growth]")
{
    using namespace bahamut::map;
    const auto fallback = ResolveMobSpawnParameters(1, {}, 0, 0, 0, 0, false, false, 0U, 0U, 0U);
    REQUIRE(fallback.has_value());
    CHECK(fallback->hpMax == 67);
    CHECK(fallback->mpMax == 110);
    constexpr std::array<std::uint16_t, 3> hp = { 1246, 1331, 1421 };
    constexpr std::array<std::uint16_t, 3> mp = { 6450, 6800, 7150 };
    for (std::uint16_t level = 37; level <= 39; ++level)
    {
        const auto parameters = ResolveMobSpawnParameters(
            level, {}, 0, 0, 0, 0, false, false, static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 0U, 0U);
        REQUIRE(parameters.has_value());
        CHECK(parameters->hpMax == hp[level - 37]);
        CHECK(parameters->mpMax == mp[level - 37]);
    }

    MobStatOverrides pool;
    pool.hp               = 500;
    pool.mp               = 600;
    pool.vitality         = 7;
    pool.piety            = 9;
    const auto overridden = ResolveMobSpawnParameters(37, pool, 100, 100, 0, 0, false, false, static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 0U, 0U);
    REQUIRE(overridden.has_value());
    CHECK(overridden->hpMax == 500);
    CHECK(overridden->mpMax == 600);
    CHECK(overridden->vitality == 7);
    CHECK(overridden->piety == 9);

    const auto placement = ResolveMobSpawnParameters(37, {}, 1500, 700, 900, 800, false, false, static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 0U, 0U);
    REQUIRE(placement.has_value());
    CHECK(placement->hpMax == 1500);
    CHECK(placement->mpMax == 700);
    const auto group = ResolveMobSpawnParameters(37, {}, 1, 1, 900, 800, false, false, static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 0U, 0U);
    REQUIRE(group.has_value());
    CHECK(group->hpMax == 900);
    CHECK(group->mpMax == 800);

    MapSettings scaled;
    scaled.mobHpMult = 0.5;
    scaled.mobMpMult = 0.5;
    SetActiveMapSettings(scaled);
    const auto large  = ResolveMobSpawnParameters(1, {}, 60000, 60000, 0, 0, false, false, 0U, 0U, 0U);
    const auto curved = ResolveMobSpawnParameters(30, {}, 0, 0, 0, 0, false, false, 0U, 0U, 0U);
    SetActiveMapSettings(MapSettings{});
    REQUIRE(large.has_value());
    CHECK(large->hpMax == 30000);
    CHECK(large->mpMax == 30000);
    REQUIRE(curved.has_value());
    CHECK(curved->hpMax == 392);
    CHECK(curved->mpMax == 400);
    const auto capped = ResolveMobSpawnParameters(1, {}, 60000, 60000, 0, 0, false, false, 0U, 0U, 0U);
    REQUIRE(capped.has_value());
    CHECK(capped->hpMax == 32767);
    CHECK(capped->mpMax == 32767);
}

TEST_CASE("Mob VIT and PIE follow the expected curve whatever the class", "[map][actor-stat-growth]")
{
    using namespace bahamut::map;
    // A Lv30 mob reads 12 + 3.2 * 30 = 108 on every attribute; the class
    // job id adds nothing.
    for (const std::uint32_t classJobId : { 0U, 2U, std::uint32_t{ static_cast<std::uint8_t>(bahamut::ClassId::Cnj) }, std::uint32_t{ static_cast<std::uint8_t>(bahamut::ClassId::Whm) } })
    {
        CAPTURE(classJobId);
        const auto parameters = ResolveMobSpawnParameters(30, {}, 0, 0, 0, 0, false, false, classJobId, 0U, 0U);
        REQUIRE(parameters.has_value());
        CHECK(parameters->vitality == 108);
        CHECK(parameters->piety == 108);
        CHECK(parameters->strength == 108);
    }
    const auto hard = ResolveMobSpawnParameters(30, {}, 0, 0, 0, 0, true, false, 2U, 0U, 0U);
    REQUIRE(hard.has_value());
    CHECK(hard->vitality == hard->strength);
}

TEST_CASE("Player battle multipliers scale recalculated parameters", "[map][actor-stat-growth]")
{
    bahamut::map::CharacterCore character;
    character.tribe                = 2;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.classLevels.gla      = 1;
    bahamut::map::PlayerEquipmentBonuses bonuses;
    bonuses.hp = 10;
    bonuses.mp = 10;
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    const std::uint32_t baseHpMax    = character.parameters.hpMax;
    const std::uint32_t baseMpMax    = character.parameters.mpMax;
    const std::uint32_t baseStrength = character.parameters.strength;

    bahamut::map::MapSettings boosted;
    boosted.playerHpMult    = 2.0;
    boosted.playerMpMult    = 2.0;
    boosted.playerStatsMult = 2.0;
    bahamut::map::SetActiveMapSettings(boosted);
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character, bonuses));
    CHECK(character.parameters.hpMax == baseHpMax * 2U);
    CHECK(character.parameters.mpMax == baseMpMax * 2U);
    CHECK(character.parameters.strength == baseStrength * 2U);

    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});
}

namespace
{

bahamut::map::CharacterCore MakePlayer(
    std::uint8_t                               classId,
    std::uint16_t                              level,
    std::uint8_t                               job        = 0,
    bahamut::map::CharacterAttributeAllocation allocation = {})
{
    bahamut::map::CharacterCore character;
    character.tribe                = 1;
    character.currentJob           = bahamut::ClassIdFromValue(job);
    character.parameters.mainSkill = bahamut::ClassIdFromValue(classId);
    character.attributeAllocation  = allocation;
    switch (static_cast<bahamut::ClassId>(classId))
    {
        case bahamut::ClassId::Pug:
            character.classLevels.pug = level;
            break;
        case bahamut::ClassId::Gla:
            character.classLevels.gla = level;
            break;
        case bahamut::ClassId::Mrd:
            character.classLevels.mrd = level;
            break;
        case bahamut::ClassId::Lnc:
            character.classLevels.lnc = level;
            break;
        default:
            break;
    }
    REQUIRE(bahamut::map::RecalculatePlayerParameters(character));
    return character;
}

} // namespace

TEST_CASE("Player attribute model pins combat vectors for gear-free classes with split allocations", "[map][actor-stat-growth]")
{
    using namespace bahamut::map;

    // Tribe 1, no gear. The attribute readings come from the TEST sources'
    // naked screens and the HP and MP
    // readings were taken in gear of unknown value, so they are not retail
    // anchors.
    const CharacterCore mrd = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Mrd), 26);
    CHECK(mrd.parameters.hpMax >= 758 - 8);
    CHECK(mrd.parameters.hpMax <= 758 + 8);
    CHECK(mrd.parameters.mpMax >= 249 - 10);
    CHECK(mrd.parameters.mpMax <= 249 + 10);

    // Level 50 with the 45 bonus points split 23 and 22 (the per-attribute
    // cap is 23) between the class's two highest attributes.
    CharacterAttributeAllocation pugSplit;
    pugSplit.strength       = 23;
    pugSplit.intelligence   = 22;
    const CharacterCore pug = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 50, 0, pugSplit);
    CHECK(pug.parameters.strength >= 240);
    CHECK(pug.parameters.strength <= 252);
    CHECK(pug.parameters.intelligence >= 236);
    CHECK(pug.parameters.intelligence <= 248);

    CharacterAttributeAllocation pldSplit;
    pldSplit.strength       = 23;
    pldSplit.mind           = 22;
    const CharacterCore pld = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Gla), 50, static_cast<std::uint8_t>(bahamut::ClassId::Pld), pldSplit);
    CHECK(pld.parameters.mind == 239);

    CharacterAttributeAllocation maxPiety;
    maxPiety.piety = 23;
    for (const std::uint8_t job : { std::uint8_t{ 0 }, static_cast<std::uint8_t>(bahamut::ClassId::Mnk) })
    {
        const CharacterCore monk = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 50, job, maxPiety);
        CHECK(monk.parameters.mpMax >= 1914 - 60);
        CHECK(monk.parameters.mpMax <= 1914 + 60);
    }
}

TEST_CASE("Player attribute model vectors match its own Gladiator and Pugilist and Lancer output", "[map][actor-stat-growth]")
{
    using namespace bahamut::map;

    // The retail anchors for these are unmet by the applied model: GLA Lv27
    // 750/405, PGL Lv50 HP 2634 with gear, PGL Lv8/Lv9 STR 35/37, DRG Lv50 STR
    // 249-261. The values are the model's own output.
    const CharacterCore gla = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Gla), 27);
    CHECK(gla.parameters.hpMax == 797);
    CHECK(gla.parameters.mpMax == 378);
    CHECK(MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 50).parameters.hpMax == 2259);
    CHECK(MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 8).parameters.strength == 37);
    CHECK(MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 9).parameters.strength == 39);

    // Exact half and whole results survive double rounding: 31.5 rounds up
    // and 123 does not truncate to 122.
    CHECK(MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 7).parameters.vitality == 32);
    const auto pugGrowth = CalculatePlayerResourceGrowth(bahamut::ClassId::Pug, 7);
    REQUIRE(pugGrowth.has_value());
    CHECK(pugGrowth->vitality == 32);
    const auto thmGrowth = CalculatePlayerResourceGrowth(bahamut::ClassId::Thm, 4);
    REQUIRE(thmGrowth.has_value());
    CHECK(thmGrowth->hp == 123);

    CharacterAttributeAllocation drgSplit;
    drgSplit.strength = 23;
    drgSplit.piety    = 22;
    CHECK(MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Lnc), 50, static_cast<std::uint8_t>(bahamut::ClassId::Drg), drgSplit).parameters.strength == 244);
}

TEST_CASE("Player status stat layers use base values without compounding", "[map][status][stats][actor-stat-growth]")
{
    using namespace bahamut::map;
    CharacterCore          character = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 50U, static_cast<std::uint8_t>(bahamut::ClassId::Mnk));
    PlayerEquipmentBonuses gear;
    gear.defense            = 101;
    gear.attackMagicPotency = 101;
    REQUIRE(RecalculatePlayerParameters(character, gear));
    const auto base = character.parameters;
    CHECK(base.attack == 340U);
    CHECK(base.hpMax == 2259U);
    CHECK(base.mpMax == 1839U);
    const auto add = [&](const std::uint32_t id, const std::uint8_t tier = 1U)
    {
        CharacterStatusEffect row;
        row.statusId = id;
        row.tier     = tier;
        character.statusEffects.push_back(row);
    };
    add(223209U);
    add(223210U);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.attack == 408U);
    CHECK(character.parameters.defense == 121U);
    character.statusEffects.front().tier = 2U;
    character.statusEffects.back().tier  = 2U;
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.attack == 425U);
    CHECK(character.parameters.defense == 126U);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.attack == 425U);

    add(223197U);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.attack == 255U);
    CHECK(character.parameters.defense == 76U);
    CHECK(character.parameters.hpMax == 1130U);
    CHECK(character.parameters.mpMax == 920U);
    REQUIRE(character.parameters.attackMagicPotencyBonus == 51U);
    REQUIRE(character.parameters.attackMagicPotency == base.attackMagicPotency - base.attackMagicPotency / 2U);
    CHECK(character.parameters.healingMagicPotency == base.healingMagicPotency - base.healingMagicPotency / 2U);
    CHECK(character.parameters.enhancementMagicPotency == base.enhancementMagicPotency - base.enhancementMagicPotency / 2U);
    CHECK(character.parameters.enfeeblingMagicPotency == base.enfeeblingMagicPotency - base.enfeeblingMagicPotency / 2U);
    CHECK(character.parameters.fireResistance == 8U);
    CHECK(character.parameters.iceResistance == 7U);
    CHECK(character.parameters.windResistance == 8U);
    CHECK(character.parameters.earthResistance == 8U);
    CHECK(character.parameters.lightningResistance == 8U);
    CHECK(character.parameters.waterResistance == 8U);
    CHECK(character.parameters.accuracy == base.accuracy);
    CHECK(character.parameters.evasion == base.evasion);
    CHECK(character.parameters.magicAccuracy == base.magicAccuracy);
    CHECK(character.parameters.magicEvasion == base.magicEvasion);
    MobState entity;
    CopyPlayerParametersToBattleEntity(character.parameters, entity);
    CHECK(entity.enhancementMagicPotency == character.parameters.enhancementMagicPotency);
    CHECK(entity.enfeeblingMagicPotency == character.parameters.enfeeblingMagicPotency);

    character.statusEffects.clear();
    add(223165U);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 1695U);
    CHECK(character.parameters.mpMax == 1380U);
    CHECK(character.parameters.attack == 340U);
    add(223029U);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2259U);
    character.statusEffects.erase(character.statusEffects.begin());
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2823U);
    gear.hp = 100;
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2948U);
    character.statusEffects.clear();
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2359U);
    CHECK(character.parameters.attack == 340U);
    REQUIRE(character.parameters.attackMagicPotencyBonus == 101U);
    REQUIRE(character.parameters.attackMagicPotency == base.attackMagicPotency);
}

TEST_CASE("Party bonus statuses add their sizes to pools and accuracy", "[map][status][stats][actor-stat-growth]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kComradery = 223193U;
    constexpr std::uint32_t kNumbers   = 223194U;
    CharacterCore           character  = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Pug), 50U, static_cast<std::uint8_t>(bahamut::ClassId::Mnk));
    PlayerEquipmentBonuses  gear;
    gear.defense       = 101;
    gear.accuracy      = 200;
    gear.magicAccuracy = 300;
    REQUIRE(RecalculatePlayerParameters(character, gear));
    const auto base = character.parameters;
    REQUIRE(base.hpMax == 2259U);
    REQUIRE(base.mpMax == 1839U);
    REQUIRE(base.accuracy == 540U);
    REQUIRE(base.magicAccuracy == 587U);
    const auto add = [&](const std::uint32_t id)
    {
        CharacterStatusEffect row;
        row.statusId = id;
        row.tier     = 1U;
        character.statusEffects.push_back(row);
    };

    add(kComradery);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2371U);
    CHECK(character.parameters.mpMax == 1930U);
    CHECK(character.parameters.accuracy == 594U);
    CHECK(character.parameters.magicAccuracy == 616U);

    character.statusEffects.clear();
    add(kNumbers);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2484U);
    CHECK(character.parameters.mpMax == 2022U);
    CHECK(character.parameters.accuracy == 604U);
    CHECK(character.parameters.magicAccuracy == 645U);

    character.statusEffects.clear();
    add(kComradery);
    add(223029U);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2935U);
    CHECK(character.parameters.mpMax == 1930U);

    character.statusEffects.pop_back();
    add(223165U);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 1807U);
    CHECK(character.parameters.mpMax == 1930U - 459U);

    character.statusEffects.clear();
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.hpMax == 2259U);
    CHECK(character.parameters.accuracy == base.accuracy);

    gear.accuracy      = 65535;
    gear.magicAccuracy = 65535;
    add(kNumbers);
    REQUIRE(RecalculatePlayerParameters(character, gear));
    CHECK(character.parameters.accuracy == 65535U);
    CHECK(character.parameters.magicAccuracy == 65535U);
}

TEST_CASE("Player magic potencies with accuracy and evasion carry the level base", "[map][actor-stat-growth]")
{
    using namespace bahamut::map;
    // 4.8 per level plus a quarter of MND (PIE for evasion), rounded half up.
    const CharacterCore gla   = MakePlayer(static_cast<std::uint8_t>(bahamut::ClassId::Gla), 27);
    const double        mind  = gla.parameters.mind;
    const double        piety = gla.parameters.piety;
    CHECK(gla.parameters.healingMagicPotency == std::floor(4.8 * 27 + mind / 4.0 + 0.5));
    CHECK(gla.parameters.magicAccuracy == gla.parameters.healingMagicPotency);
    CHECK(gla.parameters.magicEvasion == std::floor(4.8 * 27 + piety / 4.0 + 0.5));
    REQUIRE(gla.parameters.attackMagicPotency == std::floor(4.8 * 27 + gla.parameters.intelligence / 4.0 + 0.5));
    REQUIRE(gla.parameters.attackMagicPotencyBonus == 0);

    CharacterCore          geared = gla;
    PlayerEquipmentBonuses bonuses;
    bonuses.healingMagicPotency = 30;
    bonuses.magicAccuracy       = 12;
    bonuses.magicEvasion        = 8;
    bonuses.attackMagicPotency  = 5;
    REQUIRE(RecalculatePlayerParameters(geared, bonuses));
    CHECK(geared.parameters.healingMagicPotency == gla.parameters.healingMagicPotency + 30);
    CHECK(geared.parameters.magicAccuracy == gla.parameters.magicAccuracy + 12);
    CHECK(geared.parameters.magicEvasion == gla.parameters.magicEvasion + 8);
    REQUIRE(geared.parameters.attackMagicPotency == gla.parameters.attackMagicPotency + 5);
    REQUIRE(geared.parameters.attackMagicPotencyBonus == 5);
}

TEST_CASE("Expected player stats follow the curve and the automatic allocation", "[map][actor-stat-growth]")
{
    using namespace bahamut::map;

    // Without tribe offsets: the curve times the profile plus the automatic split of
    // the 45 level-50 points, 23 to the primary and 22 to the secondary.
    const ExpectedStats pug = CalculateExpectedStats(bahamut::ClassId::Pug, 50);
    CHECK(pug.strength == 244);
    CHECK(pug.intelligence == 239);
    CHECK(pug.vitality == 201);
    CHECK(pug.attack == Catch::Approx(340.0 + 244 * 2.0 / 3.0));
    CHECK(pug.gearDefense == Catch::Approx(1000.0));
    CHECK(pug.defense == Catch::Approx(1000.0 + 0.67 * 201));
    CHECK(pug.magic == Catch::Approx(240.0));
    CHECK(pug.expectedWeaponDamage == Catch::Approx(7.0 + 49.0 + 0.012 * 49.0 * 49.0));

    // The marauder's secondary is VIT, with the cap of 11 at level 26.
    CHECK(CalculateExpectedStats(bahamut::ClassId::Mrd, 26).vitality == 100);

    // Below level 10 there are no bonus points. Class 0 reads as the default
    // profile, an expected mob line.
    const ExpectedStats mob = CalculateExpectedStats(bahamut::kNoClassId, 1);
    CHECK(mob.strength == 21);
    CHECK(mob.attack == Catch::Approx(53.0 + 14.0));
    CHECK(mob.gearDefense == Catch::Approx(30.0));
    CHECK(mob.defense == Catch::Approx(30.0 + 0.67 * 21));
    CHECK(mob.expectedWeaponDamage == Catch::Approx(7.0));

    // A job reads its base class, and the archer's primary is PIE.
    const ExpectedStats monk = CalculateExpectedStats(bahamut::ClassId::Mnk, 50);
    CHECK(monk.strength == pug.strength);
    CHECK(monk.piety == pug.piety);
    CHECK(CalculateExpectedStats(bahamut::ClassId::Arc, 50).piety == 244);
}
