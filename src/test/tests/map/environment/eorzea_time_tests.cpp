#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>

#include "environment/eorzea_time.h"
#include "harness/require.h"

namespace
{

TEST_CASE("Eorzea time at the epoch is midnight", "[map][eorzea-time]")
{
    const bahamut::map::EorzeaTime t = bahamut::map::ToEorzeaTime(0U);
    BAHAMUT_REQUIRE(t.hour == 0U, "epoch hour should be 0");
    BAHAMUT_REQUIRE(t.minute == 0U, "epoch minute should be 0");
    BAHAMUT_REQUIRE(t.second == 0U, "epoch second should be 0");
}

TEST_CASE("Eorzea time advances one hour per 175 real seconds", "[map][eorzea-time]")
{
    const bahamut::map::EorzeaTime t =
        bahamut::map::ToEorzeaTime(bahamut::map::RealMillisCeil(bahamut::map::EorzeaClock::Hours{ 1 }));
    BAHAMUT_REQUIRE(t.hour == 1U, "one Eorzean hour should be reached after 175 real seconds");
    BAHAMUT_REQUIRE(t.minute == 0U, "one Eorzean hour boundary minute should be 0");
    BAHAMUT_REQUIRE(t.second == 0U, "one Eorzean hour boundary second should be 0");
}

TEST_CASE("Eorzea time is noon at half an Eorzean day", "[map][eorzea-time]")
{
    const bahamut::map::EorzeaTime t =
        bahamut::map::ToEorzeaTime(bahamut::map::RealMillisCeil(bahamut::map::EorzeaClock::Hours{ 12 }));
    BAHAMUT_REQUIRE(t.hour == 12U, "half Eorzean day should map to hour 12");
    BAHAMUT_REQUIRE(t.minute == 0U, "half Eorzean day minute should be 0");
    BAHAMUT_REQUIRE(t.second == 0U, "half Eorzean day second should be 0");
}

TEST_CASE("Eorzea time rolls over to hour 0 after a full day", "[map][eorzea-time]")
{
    const bahamut::map::EorzeaTime t =
        bahamut::map::ToEorzeaTime(bahamut::map::RealMillisCeil(bahamut::map::EorzeaClock::Days{ 1 }));
    BAHAMUT_REQUIRE(t.hour == 0U, "full Eorzean day should roll over hour to 0");
    BAHAMUT_REQUIRE(t.minute == 0U, "full Eorzean day minute should be 0");
    BAHAMUT_REQUIRE(t.second == 0U, "full Eorzean day second should be 0");
}

TEST_CASE("Eorzea time conversion is a pure function of its input", "[map][eorzea-time]")
{
    const bahamut::map::EorzeaTime a = bahamut::map::ToEorzeaTime(123'456'789U);
    const bahamut::map::EorzeaTime b = bahamut::map::ToEorzeaTime(123'456'789U);
    BAHAMUT_REQUIRE(a.hour == b.hour, "ToEorzeaTime should be a pure function of input ms");
    BAHAMUT_REQUIRE(a.minute == b.minute, "ToEorzeaTime minute should match across calls");
    BAHAMUT_REQUIRE(a.second == b.second, "ToEorzeaTime second should match across calls");
}

TEST_CASE("Eorzea time repeats after whole Eorzean days", "[map][eorzea-time]")
{
    const bahamut::map::EorzeaTime a = bahamut::map::ToEorzeaTime(1'234'567U);
    const bahamut::map::EorzeaTime b =
        bahamut::map::ToEorzeaTime(1'234'567U + bahamut::map::RealMillisCeil(bahamut::map::EorzeaClock::Days{ 1 }));
    const bahamut::map::EorzeaTime c =
        bahamut::map::ToEorzeaTime(1'234'567U + bahamut::map::RealMillisCeil(bahamut::map::EorzeaClock::Days{ 3 }));
    BAHAMUT_REQUIRE((a.hour == b.hour && a.minute == b.minute && a.second == b.second), "Eorzea time should repeat after one Eorzean day");
    BAHAMUT_REQUIRE((a.hour == c.hour && a.minute == c.minute && a.second == c.second), "Eorzea time should repeat after three Eorzean days");
}

TEST_CASE("Eorzea time at one real hour is 20:34:17", "[map][eorzea-time]")
{
    const bahamut::map::EorzeaTime t = bahamut::map::ToEorzeaTime(3'600'000U);
    BAHAMUT_REQUIRE(t.hour == 20U, "one real hour should map to Eorzean hour 20");
    BAHAMUT_REQUIRE(t.minute == 34U, "one real hour should map to Eorzean minute 34");
    BAHAMUT_REQUIRE(t.second == 17U, "one real hour should map to Eorzean second 17");
}

TEST_CASE("Eorzea clock units convert to real milliseconds rounded up", "[map][eorzea-time]")
{
    using bahamut::map::EorzeaClock;
    using bahamut::map::RealMillisCeil;
    BAHAMUT_REQUIRE(RealMillisCeil(EorzeaClock::Seconds{ 1 }) == 49U, "one Eorzean second is 48.6 real ms, rounded up");
    BAHAMUT_REQUIRE(RealMillisCeil(EorzeaClock::Minutes{ 1 }) == 2'917U, "one Eorzean minute is 2916.7 real ms, rounded up");
    BAHAMUT_REQUIRE(RealMillisCeil(EorzeaClock::WeatherBlocks{ 1 }) == 1'400'000U, "one weather block is 8 Eorzean hours");
    BAHAMUT_REQUIRE(RealMillisCeil(EorzeaClock::Minutes{ 20 }) == 58'334U, "20 Eorzean minutes round up to 58334 real ms");
}

} // namespace
