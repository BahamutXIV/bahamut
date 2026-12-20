#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "environment/eorzea_time.h"
#include "environment/region_weather_pool.h"
#include "environment/weather_rotation.h"
#include "environment/zone_weather.h"
#include "fixtures/log_capture.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "log/log.h"

namespace
{

TEST_CASE("Zone weather block index is deterministic for the same input", "[map][zone-weather]")
{
    const std::int64_t a = bahamut::map::EorzeanWeatherBlockIndex(1'700'000'000'000U);
    const std::int64_t b = bahamut::map::EorzeanWeatherBlockIndex(1'700'000'000'000U);
    BAHAMUT_REQUIRE(a == b, "block index should be deterministic for the same input");
}

TEST_CASE("Zone weather block index advances only across an eight Eorzean hour boundary", "[map][zone-weather]")
{
    const std::uint64_t base = 0U;
    const std::uint64_t justAfter =
        bahamut::map::RealMillisCeil(bahamut::map::EorzeaClock::WeatherBlocks{ 1 });
    const std::uint64_t justBefore = justAfter - 1U;

    const std::int64_t base_block   = bahamut::map::EorzeanWeatherBlockIndex(base);
    const std::int64_t before_block = bahamut::map::EorzeanWeatherBlockIndex(justBefore);
    const std::int64_t after_block  = bahamut::map::EorzeanWeatherBlockIndex(justAfter);

    BAHAMUT_REQUIRE(base_block == before_block, "block index should not advance within an 8-Eorzean-hour window");
    BAHAMUT_REQUIRE(after_block != base_block, "block index should advance after crossing an 8-Eorzean-hour boundary");
}

TEST_CASE("Zone weather target is deterministic and stays within 0 to 99", "[map][zone-weather]")
{
    const std::uint8_t a = bahamut::map::EorzeanWeatherTarget(12345);
    const std::uint8_t b = bahamut::map::EorzeanWeatherTarget(12345);
    BAHAMUT_REQUIRE(a == b, "target hash should be deterministic");
    BAHAMUT_REQUIRE(a < 100U, "target should be in [0, 99]");
}

TEST_CASE("Zone weather target covers the low and high quartiles across 1000 inputs", "[map][zone-weather]")
{
    bool sawLow  = false;
    bool sawHigh = false;
    for (std::int64_t i = 0; i < 1000; ++i)
    {
        const std::uint8_t t = bahamut::map::EorzeanWeatherTarget(i);
        if (t < 25U)
        {
            sawLow = true;
        }
        if (t >= 75U)
        {
            sawHigh = true;
        }
    }
    BAHAMUT_REQUIRE(sawLow, "target hash should cover the low quartile across 1000 inputs");
    BAHAMUT_REQUIRE(sawHigh, "target hash should cover the high quartile across 1000 inputs");
}

TEST_CASE("Zone weather pick is deterministic and always returns a pool element", "[map][zone-weather]")
{
    constexpr std::array<std::uint16_t, 5U> pool = { 8001U, 8002U, 8003U, 8004U, 8010U };
    std::span<const std::uint16_t>          poolSpan(pool.data(), pool.size());

    bool sawAll = true;
    for (std::uint8_t t = 0U; t < 100U; ++t)
    {
        const std::uint16_t picked = bahamut::map::PickWeatherForRegion(t, poolSpan);
        bool                found  = false;
        for (std::uint16_t expected : pool)
        {
            if (picked == expected)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            sawAll = false;
            break;
        }
    }
    const std::uint16_t a = bahamut::map::PickWeatherForRegion(42U, poolSpan);
    const std::uint16_t b = bahamut::map::PickWeatherForRegion(42U, poolSpan);
    BAHAMUT_REQUIRE(sawAll, "pick should always return an element from the pool");
    BAHAMUT_REQUIRE(a == b, "pick should be deterministic for the same target");
}

TEST_CASE("Zone weather default pool holds the four first weather ids", "[map][zone-weather]")
{
    const std::span<const std::uint16_t> pool = bahamut::map::DefaultWeatherPool();
    BAHAMUT_REQUIRE(pool.size() == 4U, "default pool should have 4 ids");
    BAHAMUT_REQUIRE(pool[0] == 8001U, "default pool[0] should be 8001 (Clear)");
    BAHAMUT_REQUIRE(pool[1] == 8002U, "default pool[1] should be 8002 (Fine)");
    BAHAMUT_REQUIRE(pool[2] == 8003U, "default pool[2] should be 8003 (Cloudy)");
    BAHAMUT_REQUIRE(pool[3] == 8004U, "default pool[3] should be 8004 (Foggy)");
}

TEST_CASE("Zone weather curated region 103 keeps its weights and SplitMix64 block rolls", "[map][zone-weather]")
{
    constexpr std::array<std::uint16_t, 16> membership{
        8001, 8002, 8003, 8004, 8007, 8010, 8027, 8028, 8029, 8030, 8031, 8032, 8065, 8066, 8067, 8068
    };
    std::ifstream     input("data/regions/black_shroud/weather_rotation.yaml", std::ios::binary);
    const std::string text{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    const auto        group = bahamut::map::WeatherRotation::Parse(text, membership);
    REQUIRE(group.Valid());
    constexpr std::array<std::uint16_t, 6> ids{ 8001, 8002, 8003, 8004, 8007, 8010 };
    constexpr std::array<std::uint32_t, 6> weights{ 20, 30, 20, 15, 10, 5 };
    REQUIRE(group.Entries().size() == 6);
    for (std::size_t index = 0; index < ids.size(); ++index)
    {
        CHECK(group.Entries()[index].id == ids[index]);
        CHECK(group.Entries()[index].weight == weights[index]);
    }
    // Literal blocks cover every weighted outcome, city rain/storm links and repeats.
    constexpr std::array<std::uint16_t, 19> expected{
        8002, 8003, 8004, 8001, 8003, 8001, 8003, 8002, 8007, 8004, 8010, 8007, 8004, 8002, 8002, 8010, 8010, 8010, 8010
    };
    for (std::size_t block = 0; block < expected.size(); ++block)
    {
        const auto start = block * 1'400'000ULL;
        CHECK(group.Select(150, start) == expected[block]);
        CHECK(group.Select(162, start + 1'399'999U) == expected[block]);
        const std::uint16_t city = expected[block] == 8007 || expected[block] == 8010 ? 8003 : expected[block];
        CHECK(group.Select(155, start) == city);
        CHECK(group.Select(206, start + 700'000U) == city);
    }
}

TEST_CASE("Zone weather invalid region group serves Clear and logs the rejection", "[map][zone-weather]")
{
    // The logger is asynchronous, so the captured text is read only after
    // ShutdownLog flushes it.
    const auto      previousSettings = bahamut::common::ActiveLogSettings();
    std::error_code errorCode;
    const auto      logDir = std::filesystem::temp_directory_path() / "bahamut_zone_weather_tests";
    std::filesystem::create_directories(logDir, errorCode);
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    bahamut::common::InitializeLog("zoneweathertests", (logDir / "zone-weather-tests.log").string());
    std::optional<bahamut::test::LogCapture> logs;
    logs.emplace();
    constexpr std::array<std::uint16_t, 2> membership{ 8001, 8002 };
    for (const auto text : {
             "region: 103\nfield_zones: [150]\ncity_zones: [206]\nweather: []\nlinks: []\n",
             "region: 103\nfield_zones: [150]\ncity_zones: [206]\nweather: [{id: 8001, weight: 0}]\nlinks: []\n",
             "region: 103\nfield_zones: [150]\ncity_zones: [206]\nweather: [{id: 8007, weight: 1}]\nlinks: []\n" })
    {
        const auto group = bahamut::map::WeatherRotation::Parse(text, membership);
        CHECK_FALSE(group.Valid());
        CHECK(group.Select(150, 11'200'000U) == 8001);
        CHECK(group.Select(206, 14'000'000U) == 8001);
    }
    bahamut::common::ShutdownLog();
    const std::string text = logs->Text();
    logs.reset();
    bahamut::common::SetActiveLogSettings(previousSettings);
    CHECK(text.find("weather rotation region 103 rejected") != std::string::npos);
    CHECK(text.find("serving 8001") != std::string::npos);
}

constexpr std::string_view kRegion101Text =
    "region: 101\n"
    "field_zones: [128, 129]\n"
    "city_zones: [133]\n"
    "weather:\n"
    "  - { id: 8002, weight: 40 }\n"
    "  - { id: 8003, weight: 25 }\n"
    "  - { id: 8004, weight: 15 }\n"
    "  - { id: 8006, weight: 10 }\n"
    "  - { id: 8007, weight: 10 }\n"
    "links:\n"
    "  - { from: 8006, to: 8003 }\n"
    "  - { from: 8007, to: 8003 }\n";

constexpr std::string_view kRegion104Text =
    "region: 104\n"
    "field_zones: [170]\n"
    "city_zones: [175]\n"
    "weather:\n"
    "  - { id: 8001, weight: 1 }\n"
    "  - { id: 8007, weight: 1 }\n"
    "  - { id: 8012, weight: 1 }\n"
    "links:\n"
    "  - { from: 8007, to: 8003 }\n"
    "  - { from: 8012, to: 8003 }\n";

constexpr std::array<std::uint16_t, 7> kRegion101Pool{ 8001, 8002, 8003, 8004, 8006, 8007, 8027 };
constexpr std::array<std::uint16_t, 6> kRegion104Pool{ 8001, 8002, 8003, 8007, 8012, 8027 };

// Independent copy of the documented roll: splitmix64 over block * 65536 + region.
std::uint64_t ReferenceRoll(const std::uint64_t block, const std::uint16_t region, const std::uint64_t total)
{
    std::uint64_t value = block * 65536U + region;
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return (value ^ (value >> 31U)) % total;
}

TEST_CASE("Zone weather region 101 rolls per block and links city zones to their field", "[map][zone-weather]")
{
    const auto group = bahamut::map::WeatherRotation::Parse(kRegion101Text, kRegion101Pool);
    REQUIRE(group.Valid());
    CHECK(group.Region() == 101);
    constexpr std::array<std::uint16_t, 5> ids{ 8002, 8003, 8004, 8006, 8007 };
    constexpr std::array<std::uint64_t, 5> weights{ 40, 25, 15, 10, 10 };
    std::array<bool, 5>                    seen{};
    for (std::uint64_t block = 0; block < 64; ++block)
    {
        auto        roll  = ReferenceRoll(block, 101, 100);
        std::size_t index = 0;
        while (roll >= weights[index])
        {
            roll -= weights[index];
            ++index;
        }
        seen[index]      = true;
        const auto start = block * bahamut::map::kWeatherRotationBlockMillis;
        CHECK(group.Select(128, start) == ids[index]);
        CHECK(group.Select(129, start + bahamut::map::kWeatherRotationBlockMillis - 1U) == ids[index]);
        const std::uint16_t city = ids[index] == 8006 || ids[index] == 8007 ? 8003 : ids[index];
        CHECK(group.Select(133, start) == city);
    }
    CHECK(std::all_of(seen.begin(), seen.end(), [](const bool value)
                      {
                          return value;
                      }));
    // Zones outside the declared roles are not scheduled by this group.
    CHECK_FALSE(group.Contains(150));
    CHECK(group.Select(150, 0) == 8001);
}

TEST_CASE("Zone weather group with an out-of-pool candidate is rejected and serves Clear", "[map][zone-weather]")
{
    // 8006 is a candidate but the region pool lacks it.
    constexpr std::array<std::uint16_t, 5> pool{ 8002, 8003, 8004, 8007, 8027 };
    const auto                             group = bahamut::map::WeatherRotation::Parse(kRegion101Text, pool);
    CHECK_FALSE(group.Valid());
    CHECK(group.Region() == 101);
    CHECK(group.Contains(128));
    CHECK(group.Select(128, 0) == 8001);
    CHECK(group.Select(133, 5 * bahamut::map::kWeatherRotationBlockMillis) == 8001);
    // An unsupported city-link target rejects the group as well.
    constexpr std::array<std::uint16_t, 3> noCloudy{ 8001, 8007, 8012 };
    CHECK_FALSE(bahamut::map::WeatherRotation::Parse(kRegion104Text, noCloudy).Valid());
}

TEST_CASE("Zone weather load reads every region file into its own group", "[map][zone-weather]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("bahamut_normal_weather", "load_all");
    const auto&                                         directory = temp.Path();
    const auto                                          write     = [&](const std::string& slug, const std::string& name, const std::string_view text)
    {
        std::filesystem::create_directories(directory / "regions" / slug);
        std::ofstream output(directory / "regions" / slug / name, std::ios::binary);
        output << text;
    };
    // The record's region field is the identity: the directory slug sorts first here but names no region.
    write("a_thanalan", "weather_rotation.yaml", kRegion104Text);
    write("la_noscea", "weather_rotation.yaml", kRegion101Text);
    // Overlaps zone 128 owned by region 101, so the whole group is skipped.
    write("mor_dhona", "weather_rotation.yaml", "region: 105\nfield_zones: [128]\ncity_zones: []\nweather: [{id: 8001, weight: 1}]\nlinks: []\n");
    // A second record for region 101 is skipped even though its zones are free.
    write("zz_region_101_copy", "weather_rotation.yaml", "region: 101\nfield_zones: [900]\ncity_zones: []\nweather: [{id: 8001, weight: 1}]\nlinks: []\n");
    // Only a weather_rotation.yaml file in a region directory is a rotation.
    write("coerthas", "region.yaml", "region: 102\n");
    write("coerthas", "notes.yaml", "region: 102\n");
    bahamut::map::RegionWeatherPoolRegistry pools;
    pools.Install(101, { kRegion101Pool.begin(), kRegion101Pool.end() });
    pools.Install(104, { kRegion104Pool.begin(), kRegion104Pool.end() });
    pools.Install(105, { 8001 });
    const auto groups = bahamut::map::WeatherRotation::LoadAll(directory, pools);
    REQUIRE(groups.size() == 2);
    CHECK(groups[0].Region() == 101);
    CHECK(groups[1].Region() == 104);
    CHECK(groups[0].Valid());
    CHECK(groups[1].Valid());
    CHECK(groups[0].Contains(133));
    CHECK_FALSE(groups[0].Contains(175));
    CHECK(groups[1].Contains(175));
    // Each city link applies only inside its own region group.
    for (std::uint64_t block = 0; block < 32; ++block)
    {
        const auto start = block * bahamut::map::kWeatherRotationBlockMillis;
        const auto field = groups[1].Select(170, start);
        const auto city  = groups[1].Select(175, start);
        CHECK(city == (field == 8007 || field == 8012 ? 8003 : field));
    }
}

TEST_CASE("Zone weather shipped region files load through discovery", "[map][zone-weather]")
{
    const std::vector<std::uint16_t>        membership{ 8001, 8002, 8003, 8004, 8006, 8007, 8010, 8012, 8017 };
    bahamut::map::RegionWeatherPoolRegistry pools;
    for (const std::uint16_t region : std::initializer_list<std::uint16_t>{ 101, 102, 103, 104, 105 })
    {
        pools.Install(region, membership);
    }
    const auto groups = bahamut::map::WeatherRotation::LoadAll("data", pools);
    REQUIRE(groups.size() == 5);
    for (std::size_t index = 0; index < groups.size(); ++index)
    {
        CHECK(groups[index].Region() == static_cast<std::uint16_t>(101 + index));
        CHECK(groups[index].Valid());
    }
    CHECK(groups[0].Contains(128));
    CHECK(groups[0].Contains(133));
    CHECK(groups[2].Contains(150));
    CHECK(groups[2].Contains(206));
    CHECK(groups[3].Contains(175));
    CHECK(groups[4].Contains(190));
}

TEST_CASE("Zone weather content and zone overrides take precedence over the seasonal weather", "[map][zone-weather]")
{
    using bahamut::map::ResolveZoneWeather;
    CHECK(ResolveZoneWeather(8002, 8027, std::nullopt, std::nullopt, 8001) == 8001);
    CHECK(ResolveZoneWeather(8030, 8027, std::nullopt, std::nullopt, 8001) == 8001);
    CHECK(ResolveZoneWeather(8030, 8027, 8017, std::nullopt, 8001) == 8017);
    CHECK(ResolveZoneWeather(8030, 8027, std::nullopt, std::nullopt) == 8027);
}

} // namespace
