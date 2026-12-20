#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "environment/region_weather_pool.h"
#include "harness/require.h"

namespace
{

bahamut::map::RegionWeatherPool MakePool(
    std::uint16_t              regionId,
    std::vector<std::uint16_t> weatherIds)
{
    bahamut::map::RegionWeatherPool pool;
    pool.regionId   = regionId;
    pool.weatherIds = std::move(weatherIds);
    return pool;
}

TEST_CASE("Region weather pool registry builds from valid pools", "[map][region-weather-pool-registry]")
{
    std::vector<bahamut::map::RegionWeatherPool> pools = {
        MakePool(101U, { 8001U, 8002U, 8003U }),
        MakePool(102U, { 8001U, 8007U }),
    };

    bahamut::map::RegionWeatherPoolRegistryBuildResult result =
        bahamut::map::BuildRegionWeatherPoolRegistry(pools);

    BAHAMUT_REQUIRE(result.Succeeded(), "registry should build from valid pools");
    BAHAMUT_REQUIRE(result.registry.has_value(), "build result should carry the registry");
    BAHAMUT_REQUIRE(result.registry->Size() == 2U, "registry should report 2 regions");
}

TEST_CASE("Region weather pool registry returns the inserted ids for a region", "[map][region-weather-pool-registry]")
{
    std::vector<bahamut::map::RegionWeatherPool> pools = {
        MakePool(101U, { 8001U, 8002U, 8003U }),
    };

    bahamut::map::RegionWeatherPoolRegistryBuildResult result =
        bahamut::map::BuildRegionWeatherPoolRegistry(pools);
    BAHAMUT_REQUIRE((result.Succeeded() && result.registry.has_value()), "build failed when it should have succeeded");

    std::span<const std::uint16_t> pool = result.registry->PoolFor(101U);
    BAHAMUT_REQUIRE(pool.size() == 3U, "PoolFor(101) should return 3 ids");
    BAHAMUT_REQUIRE(pool[0] == 8001U, "PoolFor(101)[0] should be 8001");
    BAHAMUT_REQUIRE(pool[1] == 8002U, "PoolFor(101)[1] should be 8002");
    BAHAMUT_REQUIRE(pool[2] == 8003U, "PoolFor(101)[2] should be 8003");
}

TEST_CASE("Region weather pool registry falls back to the default pool for an unknown region", "[map][region-weather-pool-registry]")
{
    bahamut::map::RegionWeatherPoolRegistry registry;
    std::span<const std::uint16_t>          pool = registry.PoolFor(999U);
    BAHAMUT_REQUIRE(pool.size() == 4U, "unknown region should fall back to 4-id default pool");
    BAHAMUT_REQUIRE(pool[0] == 8001U, "default pool[0] should be 8001");
}

TEST_CASE("Region weather pool registry rejects an empty pool", "[map][region-weather-pool-registry]")
{
    std::vector<bahamut::map::RegionWeatherPool> pools = {
        MakePool(101U, {}),
    };

    bahamut::map::RegionWeatherPoolRegistryBuildResult result =
        bahamut::map::BuildRegionWeatherPoolRegistry(pools);

    BAHAMUT_REQUIRE(!result.Succeeded(), "build should reject an empty weather pool");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RegionWeatherPoolRegistryError::InvalidEmptyPool, "error should be InvalidEmptyPool");
    BAHAMUT_REQUIRE(result.regionId == 101U, "error should report the offending region id");
}

TEST_CASE("Region weather pool registry rejects a duplicate region id", "[map][region-weather-pool-registry]")
{
    std::vector<bahamut::map::RegionWeatherPool> pools = {
        MakePool(101U, { 8001U }),
        MakePool(101U, { 8002U }),
    };

    bahamut::map::RegionWeatherPoolRegistryBuildResult result =
        bahamut::map::BuildRegionWeatherPoolRegistry(pools);

    BAHAMUT_REQUIRE(!result.Succeeded(), "build should reject a duplicate region id");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RegionWeatherPoolRegistryError::DuplicateRegionId, "error should be DuplicateRegionId");
    BAHAMUT_REQUIRE(result.regionId == 101U, "error should report the duplicated region id");
}

} // namespace
