#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "actor/character_state.h"
#include "battle/body_radius.h"
#include "mob/mob_state.h"

#include <cmath>
#include <limits>

namespace
{

using bahamut::map::CharacterAppearance;
using bahamut::map::CharacterAppearanceSlot;
using bahamut::map::CharacterPosition;
namespace battle = bahamut::map::battle;

CharacterAppearance Appearance(std::uint32_t modelId, std::uint32_t size)
{
    CharacterAppearance appearance;
    appearance.modelId                                                                = modelId;
    appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::Size)] = size;
    return appearance;
}

} // namespace

TEST_CASE("Body radius scales the model record by the SIZE slot", "[map][battle][body-radius]")
{
    // mon/m0009: base 3.7y, SIZE 0 -> 0.8, SIZE 2 -> 1.0, SIZE 7 -> 1.6.
    CHECK(battle::ModelBodyRadius(10009U, 0U).value() == Catch::Approx(3.7 * 0.8));
    CHECK(battle::ModelBodyRadius(10009U, 2U).value() == Catch::Approx(3.7));
    CHECK(battle::ModelBodyRadius(10009U, 7U).value() == Catch::Approx(3.7 * 1.6));
    // A SIZE index outside the table reads scale 1.
    CHECK(battle::ModelBodyRadius(10009U, 8U).value() == Catch::Approx(3.7));

    // Appearance ids 0x100-9999 name the same monster models as 10000+.
    CHECK(battle::NormalizeModelId(0x100U + 9U) == 10009U);
    CHECK(battle::NormalizeModelId(10009U) == 10009U);
    CHECK(battle::NormalizeModelId(5U) == 5U);
    CHECK(battle::ModelBodyRadius(0x100U + 9U, 2U).value() == Catch::Approx(3.7));

    CHECK_FALSE(battle::ModelBodyRadius(0U, 2U).has_value());
    CHECK_FALSE(battle::ModelBodyRadius(19999U, 2U).has_value());
}

TEST_CASE("Body radius falls back by actor kind", "[map][battle][body-radius]")
{
    CHECK(battle::BodyRadius(Appearance(10009U, 2U), false) == Catch::Approx(3.7));
    CHECK(battle::BodyRadius(Appearance(1U, 2U), true) == Catch::Approx(0.3));
    CHECK(battle::BodyRadius(Appearance(0U, 2U), true) == battle::kPlayerBodyRadius);
    CHECK(battle::BodyRadius(Appearance(0U, 2U), false) == battle::kDefaultBodyRadius);

    bahamut::map::MobState mob;
    CHECK(battle::BodyRadius(mob) == battle::kDefaultBodyRadius);
    mob.bodyRadius = 2.5;
    CHECK(battle::BodyRadius(mob) == 2.5);
    mob.bodyRadius = -1.0;
    CHECK(battle::BodyRadius(mob) == 0.0);
    mob.bodyRadius = std::numeric_limits<double>::quiet_NaN();
    CHECK(battle::BodyRadius(mob) == battle::kDefaultBodyRadius);
}

TEST_CASE("Body radius measures ranges edge to edge", "[map][battle][body-radius]")
{
    const CharacterPosition source{ 0.0, 0.0, 0.0, 0.0 };
    const CharacterPosition target{ 6.0, 3.0, 8.0, 0.0 };

    // Height plays no part: XZ distance 10 less both radii.
    CHECK(battle::SurfaceGap(source, 0.3, target, 3.7) == Catch::Approx(6.0));
    CHECK(battle::SurfaceGap(source, 0.3, source, 0.5) == Catch::Approx(-0.8));
    CHECK(battle::SurfaceGap(source, -1.0, target, 0.0) == Catch::Approx(10.0));

    // A large mob swings only just past both bodies: 6y edge to edge is out of
    // its reach, though inside a player's.
    CHECK(battle::SurfaceGap(source, 0.3, target, 3.7) > battle::kMobMeleeReach);
    CHECK(battle::SurfaceGap(source, 0.3, CharacterPosition{ 3.0, 0.0, 4.0, 0.0 }, 3.7) <= battle::kMobMeleeReach);

    // A melee chaser stops both radii plus the stop gap out, never past its
    // reach less the margin.
    CHECK(battle::MeleeStopDistance(0.5, 0.3, battle::kMeleeReach) == Catch::Approx(1.3));
    CHECK(battle::MeleeStopDistance(3.7, 0.3, battle::kMeleeReach) == Catch::Approx(4.5));
    CHECK(battle::MeleeStopDistance(0.5, 0.3, 0.7) == Catch::Approx(1.0));
    CHECK(battle::MeleeStopDistance(0.0, 0.0, 0.0) == 0.0);

    CHECK(battle::HeightBand(10U) == 5.0);
    CHECK(std::isinf(battle::HeightBand(0U)));
}
