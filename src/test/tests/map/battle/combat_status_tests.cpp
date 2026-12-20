#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "battle/combat_status.h"

using namespace bahamut::map;

TEST_CASE("Combat statuses use one active slot and lose their consumers on removal", "[map][battle][status][combat-status]")
{
    StatusEffectContainer statuses;
    StatusEffect          slow;
    slow.id = ToEffectId(223003U);
    REQUIRE(statuses.Add(slow) == AddResult::Applied);
    REQUIRE(StatusAdjustedAttackDelay(4200U, statuses) == 4830U);
    slow.magnitude = 25U;
    statuses.Add(slow);
    REQUIRE(StatusAdjustedAttackDelay(4200U, statuses) == 5250U);
    statuses.Remove(slow.id);
    REQUIRE(StatusAdjustedAttackDelay(4200U, statuses) == 4200U);
    StatusEffect paralysis;
    paralysis.id = ToEffectId(223005U);
    statuses.Add(paralysis);
    REQUIRE(ParalysisInterruptionChance(statuses) == Catch::Approx(0.25));
    statuses.Remove(paralysis.id);
    REQUIRE(ParalysisInterruptionChance(statuses) == 0.0);
    StatusEffect pacification;
    pacification.id = ToEffectId(223013U);
    statuses.Add(pacification);
    REQUIRE(IsPacified(statuses));
    statuses.Remove(pacification.id);
    REQUIRE_FALSE(IsPacified(statuses));
}

TEST_CASE("Control statuses enforce the catalog prevent matrix", "[map][battle][status][combat-status]")
{
    constexpr std::array types{
        BattleCommandType::AutoAttack,
        BattleCommandType::Magic,
        BattleCommandType::WeaponSkill,
        BattleCommandType::Range,
        BattleCommandType::Ability,
        BattleCommandType::Item,
    };
    for (const auto id : { 223004U, 223015U, 223016U, 228001U, 223006U, 223008U, 223013U, 223014U, 223012U, 228011U })
    {
        for (const auto base : { 0U, 200000U })
        {
            CAPTURE(id, base);
            StatusEffectContainer statuses;
            StatusEffect          effect;
            effect.id         = ToEffectId(id - base);
            effect.appliedAt  = 1000U;
            effect.durationMs = 1000U;
            REQUIRE(statuses.Add(effect) == AddResult::Applied);
            const bool all = id == 223004U || id == 223015U || id == 223016U || id == 228001U;
            for (const auto type : types)
            {
                CAPTURE(static_cast<int>(type));
                const bool expected = (all && type != BattleCommandType::Item) ||
                                      ((id == 223006U || id == 223008U) && type == BattleCommandType::Magic) ||
                                      (id == 223013U && (type == BattleCommandType::WeaponSkill || type == BattleCommandType::Range)) ||
                                      (id == 223014U && type == BattleCommandType::Ability);
                CHECK(ControlPreventsCommand(statuses, type, 1999U) == expected);
                CHECK_FALSE(ControlPreventsCommand(statuses, type, 2000U));
            }
            CHECK(ControlPrevents(statuses, ControlPrevent::Movement, 1999U) == (all || id == 228011U));
            CHECK(ControlPrevents(statuses, ControlPrevent::Turn, 1999U) == all);
            CHECK(ControlPrevents(statuses, ControlPrevent::Target, 1999U) == (id == 223012U));
            statuses.Remove(effect.id);
            CHECK_FALSE(ControlPrevents(statuses, ControlPrevent::Movement, 1999U));
        }
    }
}

TEST_CASE("Attack delay applies modifier 59 before Slow", "[map][battle][status][combat-status]")
{
    StatusEffectContainer statuses;
    CHECK(StatusAdjustedAttackDelay(2900U, statuses) == 2900U);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses, -957) == 1943U);
    StatusEffect slow;
    slow.id        = ToEffectId(223003U);
    slow.magnitude = 25U;
    REQUIRE(statuses.Add(slow) == AddResult::Applied);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses) == 3625U);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses, -957) == 2428U);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses, -2900) == 1U);
}

TEST_CASE("Haste magnitude shortens attack delay by an integer percent", "[map][battle][status][combat-status]")
{
    StatusEffectContainer statuses;
    StatusEffect          haste;
    haste.id        = ToEffectId(223002U);
    haste.magnitude = 0U;
    REQUIRE(statuses.Add(haste) == AddResult::Applied);
    CHECK(StatusAdjustedAttackDelay(3000U, statuses) == 3000U);
    REQUIRE(statuses.UpdateMagnitude(haste.id, 20U));
    CHECK(StatusAdjustedAttackDelay(3000U, statuses) == 2400U);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses, -957) == 1554U);

    StatusEffect slow;
    slow.id        = ToEffectId(223003U);
    slow.magnitude = 25U;
    REQUIRE(statuses.Add(slow) == AddResult::Applied);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses) == 2900U);

    REQUIRE(statuses.UpdateMagnitude(haste.id, 150U));
    CHECK(StatusAdjustedAttackDelay(3000U, statuses) >= 1U);
    statuses.Remove(slow.id);
    CHECK(StatusAdjustedAttackDelay(3000U, statuses) == 30U);
    CHECK(StatusAdjustedAttackDelay(1U, statuses) == 1U);
}

TEST_CASE("Berserk and Rampage derive stats from the stack count", "[map][battle][status][combat-status]")
{
    StatusEffectContainer statuses;
    CHECK(BerserkAttackModifier(statuses) == 0);
    CHECK(BerserkDefenseModifier(statuses) == 0);
    CHECK(RampageParryModifier(statuses) == 0);

    StatusEffect berserk;
    berserk.id    = ToEffectId(223207U);
    berserk.tier  = 1U;
    berserk.extra = 3U;
    REQUIRE(statuses.Add(berserk) == AddResult::Applied);
    CHECK(BerserkAttackModifier(statuses) == 60);
    CHECK(BerserkDefenseModifier(statuses) == -60);
    berserk.tier  = 2U;
    berserk.extra = 25U;
    statuses.Add(berserk);
    CHECK(BerserkAttackModifier(statuses) == 240);
    CHECK(BerserkDefenseModifier(statuses) == -200);
    statuses.Remove(berserk.id);
    CHECK(BerserkAttackModifier(statuses) == 0);

    StatusEffect rampage;
    rampage.id    = ToEffectId(223208U);
    rampage.extra = 4U;
    REQUIRE(statuses.Add(rampage) == AddResult::Applied);
    CHECK(RampageParryModifier(statuses) == 80);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses) == 2500U);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses, -957) == 1543U);
    rampage.extra = 99U;
    statuses.Add(rampage);
    CHECK(StatusAdjustedAttackDelay(2900U, statuses) == 1900U);
}

TEST_CASE("Decoy forces a miss on ranged and magic - Enhanced Decoy adds melee", "[map][battle][status][decoy][combat-status]")
{
    struct Action
    {
        BattleCommandType type;
        bool              ranged;
        std::uint8_t      actionType;
        bool              rangedOrMagic;
        bool              melee;
    };

    constexpr std::uint8_t kPhysical = 1U;
    constexpr std::uint8_t kMagic    = 2U;
    constexpr std::uint8_t kHeal     = 3U;
    constexpr std::array   actions{
        Action{ BattleCommandType::Range, false, kPhysical, true, false },
        Action{ BattleCommandType::WeaponSkill, true, kPhysical, true, false },
        Action{ BattleCommandType::Magic, false, kMagic, true, false },
        Action{ BattleCommandType::WeaponSkill, false, kMagic, true, false },
        Action{ BattleCommandType::AutoAttack, false, 0U, false, true },
        Action{ BattleCommandType::WeaponSkill, false, kPhysical, false, true },
        Action{ BattleCommandType::Ability, false, kPhysical, false, true },
        Action{ BattleCommandType::Ability, false, kHeal, false, false },
        Action{ BattleCommandType::Ability, false, 4U, false, false },
    };

    for (const std::uint32_t statusId : { 0U, kDecoyStatusId, kDecoy2StatusId })
    {
        StatusEffectContainer statuses;
        if (statusId != 0U)
        {
            StatusEffect decoy;
            decoy.id = ToEffectId(statusId - 200000U);
            REQUIRE(statuses.Add(decoy) == AddResult::Applied);
        }
        for (const Action& action : actions)
        {
            CAPTURE(statusId, static_cast<int>(action.type), action.ranged, action.actionType);
            std::uint32_t expected = 0U;
            if (statusId == kDecoy2StatusId && (action.rangedOrMagic || action.melee))
            {
                expected = kDecoy2StatusId;
            }
            else if (statusId == kDecoyStatusId && action.rangedOrMagic)
            {
                expected = kDecoyStatusId;
            }
            CHECK(DecoyForcedMissStatusId(statuses, action.type, action.ranged, action.actionType, true, 0U) == expected);
            CHECK(DecoyForcedMissStatusId(statuses, action.type, action.ranged, action.actionType, false, 0U) == 0U);
        }
    }
}

TEST_CASE("Decoy ignores an expired instance and a magic heal still counts as magic", "[map][battle][status][decoy][combat-status]")
{
    StatusEffectContainer statuses;
    StatusEffect          decoy;
    decoy.id         = ToEffectId(kDecoyStatusId - 200000U);
    decoy.appliedAt  = 0U;
    decoy.durationMs = 1000U;
    REQUIRE(statuses.Add(decoy) == AddResult::Applied);
    CHECK(DecoyForcedMissStatusId(statuses, BattleCommandType::Magic, false, 3U, true, 0U) == kDecoyStatusId);
    CHECK(DecoyForcedMissStatusId(statuses, BattleCommandType::Magic, false, 2U, true, 10000U) == 0U);
}
