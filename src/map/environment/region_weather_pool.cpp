#include "environment/region_weather_pool.h"

#include "environment/zone_weather.h"

#include <utility>

namespace bahamut::map
{

std::span<const std::uint16_t> RegionWeatherPoolRegistry::PoolFor(
    const std::uint16_t regionId) const noexcept
{
    auto iter = byRegionId_.find(regionId);
    if (iter == byRegionId_.end())
    {
        return DefaultWeatherPool();
    }
    return std::span<const std::uint16_t>(iter->second.data(), iter->second.size());
}

bool RegionWeatherPoolRegistry::Contains(const std::uint16_t regionId) const noexcept
{
    return byRegionId_.contains(regionId);
}

std::size_t RegionWeatherPoolRegistry::Size() const noexcept
{
    return byRegionId_.size();
}

void RegionWeatherPoolRegistry::Install(
    const std::uint16_t        regionId,
    std::vector<std::uint16_t> weatherIds)
{
    byRegionId_.emplace(regionId, std::move(weatherIds));
}

RegionWeatherPoolRegistryBuildResult BuildRegionWeatherPoolRegistry(
    const std::span<const RegionWeatherPool> pools)
{
    RegionWeatherPoolRegistry registry;
    for (const RegionWeatherPool& pool : pools)
    {
        if (pool.weatherIds.empty())
        {
            return {
                RegionWeatherPoolRegistryError::InvalidEmptyPool,
                std::nullopt,
                pool.regionId
            };
        }
        if (registry.Contains(pool.regionId))
        {
            return {
                RegionWeatherPoolRegistryError::DuplicateRegionId,
                std::nullopt,
                pool.regionId
            };
        }
        registry.Install(pool.regionId, pool.weatherIds);
    }

    RegionWeatherPoolRegistryBuildResult result;
    result.registry = std::move(registry);
    return result;
}

} // namespace bahamut::map
