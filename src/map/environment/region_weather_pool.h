#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

struct RegionWeatherPool
{
    std::uint16_t              regionId = 0;
    std::vector<std::uint16_t> weatherIds;
};

enum class RegionWeatherPoolRegistryError
{
    None,
    InvalidEmptyPool,
    DuplicateRegionId
};

class RegionWeatherPoolRegistry
{
public:
    [[nodiscard]] std::span<const std::uint16_t> PoolFor(std::uint16_t regionId) const noexcept;
    [[nodiscard]] bool                           Contains(std::uint16_t regionId) const noexcept;
    [[nodiscard]] std::size_t                    Size() const noexcept;

    void Install(std::uint16_t regionId, std::vector<std::uint16_t> weatherIds);

private:
    std::unordered_map<std::uint16_t, std::vector<std::uint16_t>> byRegionId_;
};

struct RegionWeatherPoolRegistryBuildResult
{
    RegionWeatherPoolRegistryError           error = RegionWeatherPoolRegistryError::None;
    std::optional<RegionWeatherPoolRegistry> registry;
    std::uint16_t                            regionId = 0;

    [[nodiscard]] bool Succeeded() const
    {
        return error == RegionWeatherPoolRegistryError::None;
    }
};

[[nodiscard]] RegionWeatherPoolRegistryBuildResult BuildRegionWeatherPoolRegistry(
    std::span<const RegionWeatherPool> pools);

} // namespace bahamut::map
