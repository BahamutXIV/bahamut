#include <catch2/catch_test_macros.hpp>

#include "actor/character_state.h"
#include "battle/battle_entity.h"

#include <cmath>
#include <numbers>

namespace
{

using bahamut::map::CharacterPosition;
using bahamut::map::battle::CombatHitbox;

} // namespace

TEST_CASE("Battle entity attack range and auto-attack height follow hitboxes and distance", "[map][battle][battle-entity]")
{
    const CharacterPosition source{ 0.0, 0.0, 0.0, 0.0 };
    const CharacterPosition target{ 0.0, 0.0, 10.0, 0.0 };

    CHECK(bahamut::map::battle::HorizontalDistance(source, target) == 10.0);
    CHECK(bahamut::map::battle::GetAttackRange(
              source, target, 0.0, {}, {}) == 0.0);
    CHECK(bahamut::map::battle::GetAttackRange(
              source, target, 7.0, {}, {}) == 7.0);
    CHECK(bahamut::map::battle::GetAttackRange(
              source, target, 7.0, CombatHitbox{ 1.0, 0.0 }, CombatHitbox{ 2.0, 0.0 }) ==
          10.0);

    const CharacterPosition orientedSource{ 0.0, 0.0, 0.0, 0.0 };
    const CharacterPosition orientedTarget{ 3.0, 0.0, 4.0, 0.0 };
    CHECK(bahamut::map::battle::GetAttackRange(
              orientedSource,
              orientedTarget,
              0.0,
              CombatHitbox{ 0.0, 2.0 },
              {}) == 5.0 - std::sqrt(13.0));

    const CharacterPosition parallelTarget{ 4.0, 0.0, 0.0, 0.0 };
    CHECK(bahamut::map::battle::GetAttackRange(
              orientedSource,
              parallelTarget,
              0.0,
              CombatHitbox{ 0.0, 2.0 },
              CombatHitbox{ 0.0, 1.0 }) == 0.0);

    const CharacterPosition crossingTarget{ 0.0, 0.0, 0.0, std::numbers::pi / 2.0 };
    CHECK(bahamut::map::battle::GetAttackRange(
              orientedSource,
              crossingTarget,
              0.0,
              CombatHitbox{ 0.0, 2.0 },
              CombatHitbox{ 0.0, 2.0 }) == 0.0);

    CHECK(bahamut::map::battle::GetAttackRange(
              orientedSource,
              CharacterPosition{ 0.0, 0.0, 4.0, 0.0 },
              0.0,
              CombatHitbox{ 0.0, 2.0 },
              {}) == 2.0);
    CHECK(bahamut::map::battle::GetAttackRange(
              orientedSource,
              CharacterPosition{ 4.0, 0.0, 0.0, 0.0 },
              0.0,
              CombatHitbox{ 0.0, 2.0 },
              {}) == 0.0);
    CHECK(bahamut::map::battle::GetAttackRange(
              source,
              target,
              7.0,
              CombatHitbox{ 1.0, 0.0 },
              CombatHitbox{ 2.0, 0.0 }) == 10.0);

    CHECK(bahamut::map::battle::WithinAutoAttackHeight(
        source, CharacterPosition{ 0.0, 5.0, 10.0, 0.0 }));
    CHECK_FALSE(bahamut::map::battle::WithinAutoAttackHeight(
        source, CharacterPosition{ 0.0, 5.000001, 10.0, 0.0 }));
}
