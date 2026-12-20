#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "battle/battle_displacement.h"
#include "mob/mob_geometry.h"

#include <array>
#include <numbers>

using namespace bahamut::map;

TEST_CASE("Gigantoad radial cone and gaze retain distinct facing contracts", "[map][gigantoad][gigantoad-behavior]")
{
    const CharacterPosition source{ 0.0, 0.0, 0.0, 0.0 };
    const double            edge = std::numbers::pi * 0.125;
    REQUIRE(InRadialCone(source, { 10.0 * std::sin(edge), 0.0, 10.0 * std::cos(edge), 0.0 }, 10.0, 5.0));
    REQUIRE_FALSE(InRadialCone(source, { 0.0, 0.0, 10.01, 0.0 }, 10.0, 5.0));
    REQUIRE_FALSE(InRadialCone(source, { 0.0, 0.0, -1.0, 0.0 }, 10.0, 5.0));
    REQUIRE(FacesSource({ 0.0, 0.0, 2.0, std::numbers::pi }, source));
    REQUIRE_FALSE(FacesSource({ 0.0, 0.0, 2.0, 0.0 }, source));
}

TEST_CASE("Battle draw-in keeps source boundary insets and refuses a different floor", "[map][gigantoad][movement][gigantoad-behavior]")
{
    StraightLineNavmesh     navmesh;
    const CharacterPosition start{ 0.0, 0.0, 0.0, 0.0 };
    const auto              circle = ClampBattleBoundary({ BattleBoundaryKind::Circle, 0.0, 0.0, 5.0, 0.0 }, start, { 10.0, 0.0, 0.0, 0.0 });
    REQUIRE(circle.has_value());
    REQUIRE(circle->x == Catch::Approx(4.9));
    const auto line = ClampBattleBoundary({ BattleBoundaryKind::Line, 0.0, 0.0, 1.0, 0.0 }, { 2.0, 0.0, 0.0, 0.0 }, { -2.0, 0.0, 0.0, 0.0 });
    REQUIRE(line.has_value());
    REQUIRE(line->x == Catch::Approx(0.1));
    REQUIRE_FALSE(ResolveBattleDrawInEndpoint(start, { 0.0, 2.0, 0.0, 0.0 }, {}, navmesh, {}).has_value());
    REQUIRE(ResolveBattleDrawInEndpoint(start, { 2.0, 0.5, 0.0, 0.0 }, {}, navmesh, {}).has_value());
}

TEST_CASE("Battle draw-in clips the earliest enabled circle or rotated box at its actual height", "[map][gigantoad][movement][gigantoad-behavior]")
{
    StraightLineNavmesh   navmesh;
    BattleObjectCollision circle;
    circle.enabled            = true;
    circle.position           = { 5.0, 0.0, 0.0, 0.0 };
    circle.radius             = 1.0;
    circle.height             = 2.0;
    BattleObjectCollision box = circle;
    box.box                   = true;
    box.position              = { 8.0, 0.0, 0.0, std::numbers::pi * 0.5 };
    box.width                 = 4.0;
    box.depth                 = 2.0;
    std::array obstacles{ box, circle };
    const auto clipped = ResolveBattleDrawInEndpoint({}, { 10.0, 0.0, 0.0, 0.0 }, {}, navmesh, obstacles);
    REQUIRE(clipped.has_value());
    REQUIRE(clipped->x == Catch::Approx(3.92));
    circle.enabled     = false;
    obstacles          = { box, circle };
    const auto boxOnly = ResolveBattleDrawInEndpoint({}, { 10.0, 0.0, 0.0, 0.0 }, {}, navmesh, obstacles);
    REQUIRE(boxOnly.has_value());
    REQUIRE(boxOnly->x == Catch::Approx(6.92));
    circle.enabled    = true;
    circle.position.y = 20.0;
    obstacles         = { box, circle };
    REQUIRE(ResolveBattleDrawInEndpoint({}, { 10.0, 0.0, 0.0, 0.0 }, {}, navmesh, obstacles)->x == Catch::Approx(6.92));
}
