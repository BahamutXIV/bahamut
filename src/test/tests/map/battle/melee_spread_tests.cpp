#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "battle/melee_spread.h"

#include <array>
#include <cmath>

namespace
{

namespace battle = bahamut::map::battle;

constexpr double kDeg = 3.14159265358979323846 / 180.0;

battle::MeleeSpreadMember M(
    std::uint32_t id, double bearingDeg, double dist = 6.0, bool standing = false, double radius = 2.0, double body = 0.5)
{
    battle::MeleeSpreadMember member;
    member.id        = id;
    member.x         = dist * std::cos(bearingDeg * kDeg);
    member.z         = dist * std::sin(bearingDeg * kDeg);
    member.radius    = radius;
    member.maxRadius = 7.0;
    member.body      = body;
    member.standing  = standing;
    return member;
}

double Dist(const battle::MeleeSpreadStop& a, const battle::MeleeSpreadStop& b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

double Shift(const battle::MeleeSpreadStop& stop)
{
    return battle::MeleeSpreadWrap(stop.theta - stop.theta0) / kDeg;
}

} // namespace

TEST_CASE("Melee spread stops a lone mob on its approach line", "[map][battle][melee-spread]")
{
    const std::array members{ M(1, 40) };
    const auto       stop = battle::SolveMeleeSpread(0.0, 0.0, members)[0];
    CHECK(Shift(stop) == Catch::Approx(0.0).margin(1e-3));
    CHECK(stop.x == Catch::Approx(2.0 * std::cos(40 * kDeg)));
    CHECK(stop.z == Catch::Approx(2.0 * std::sin(40 * kDeg)));
}

TEST_CASE("Melee spread splits two mobs on one line opposite ways", "[map][battle][melee-spread]")
{
    const std::array members{ M(7, 90), M(3, 90) };
    const auto       stops = battle::SolveMeleeSpread(0.0, 0.0, members);
    CHECK(Shift(stops[1]) < 0.0); // the lower id goes the negative way
    CHECK(Shift(stops[0]) > 0.0);
    CHECK(-Shift(stops[0]) == Catch::Approx(Shift(stops[1])).margin(1e-2));
    CHECK(Dist(stops[0], stops[1]) >= 1.0); // bodies 0.5 + 0.5 no longer overlap
}

TEST_CASE("Melee spread keeps three mobs within the shift cap", "[map][battle][melee-spread]")
{
    const std::array members{ M(1, 80, 6.0, false, 6.5), M(2, 90, 6.0, false, 6.5), M(3, 100, 6.0, false, 6.5) };
    const auto       stops = battle::SolveMeleeSpread(0.0, 0.0, members);
    for (const auto& stop : stops)
    {
        CHECK(std::abs(Shift(stop)) <= 25.01);
    }
    // Bodies 0.5 each plus the 0.2 gap: 1.2 apart, no further.
    CHECK(Dist(stops[0], stops[1]) >= 1.19);
    CHECK(Dist(stops[1], stops[2]) >= 1.19);
    CHECK(Dist(stops[0], stops[1]) <= 1.6);
    CHECK(std::abs(Shift(stops[1])) <= 1.0); // the middle one keeps its line
    CHECK(Shift(stops[0]) < 0.0);
    CHECK(Shift(stops[2]) > 0.0);
}

TEST_CASE("Melee spread leaves mobs alone when their bodies do not touch", "[map][battle][melee-spread]")
{
    // radius 2, 40 degrees apart: about 1.37 between centres, more than 1.2
    const std::array members{ M(1, 70), M(2, 110) };
    for (const auto& stop : battle::SolveMeleeSpread(0.0, 0.0, members))
    {
        CHECK(Shift(stop) == Catch::Approx(0.0).margin(1e-3));
    }
}

TEST_CASE("Melee spread leaves mobs that are already apart alone", "[map][battle][melee-spread]")
{
    const std::array members{ M(1, 0), M(2, 120), M(3, 240) };
    for (const auto& stop : battle::SolveMeleeSpread(0.0, 0.0, members))
    {
        CHECK(Shift(stop) == Catch::Approx(0.0).margin(1e-3));
    }
}

TEST_CASE("Melee spread moves a standing mob less than an arrival", "[map][battle][melee-spread]")
{
    const std::array members{ M(1, 90, 6.5, true, 6.5), M(2, 95, 6.0, false, 6.5) };
    const auto       stops = battle::SolveMeleeSpread(0.0, 0.0, members);
    CHECK(std::abs(Shift(stops[0])) < std::abs(Shift(stops[1])));
}

TEST_CASE("Melee spread puts a mob that cannot fit a rank out", "[map][battle][melee-spread]")
{
    const std::array members{
        M(1, 90, 6.0, false, 1.5), M(2, 90, 6.0, false, 1.5), M(3, 90, 6.0, false, 1.5), M(4, 90, 6.0, false, 1.5)
    };
    const auto stops     = battle::SolveMeleeSpread(0.0, 0.0, members);
    bool       anySecond = false;
    for (std::size_t i = 0; i < stops.size(); ++i)
    {
        if (stops[i].secondRank)
        {
            anySecond = true;
            CHECK(stops[i].radius == Catch::Approx(3.0));
        }
        for (std::size_t j = i + 1; j < stops.size(); ++j)
        {
            if (!stops[i].secondRank && !stops[j].secondRank)
            {
                CHECK(Dist(stops[i], stops[j]) >= 1.0);
            }
        }
    }
    CHECK(anySecond);
}

TEST_CASE("Melee spread solution ignores member order", "[map][battle][melee-spread]")
{
    const std::array first{ M(1, 85), M(2, 90), M(3, 96) };
    const std::array second{ M(3, 96), M(1, 85), M(2, 90) };
    const auto       a = battle::SolveMeleeSpread(0.0, 0.0, first);
    const auto       b = battle::SolveMeleeSpread(0.0, 0.0, second);
    CHECK(a[0].theta == Catch::Approx(b[1].theta).margin(1e-4));
    CHECK(a[1].theta == Catch::Approx(b[2].theta).margin(1e-4));
    CHECK(a[2].theta == Catch::Approx(b[0].theta).margin(1e-4));
}
