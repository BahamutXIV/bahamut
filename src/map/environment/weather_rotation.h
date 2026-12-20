#pragma once

#include "environment/eorzea_time.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

class RegionWeatherPoolRegistry;

inline constexpr std::uint64_t kWeatherRotationBlockMillis     = RealMillisCeil(EorzeaClock::WeatherBlocks{ 1 });
inline constexpr std::uint16_t kPublicWeatherTransitionSeconds = 5U;

struct WeightedWeather
{
    std::uint16_t id     = 0;
    std::uint32_t weight = 0;
};

// Each 8-hour Eorzean block is a seeded weighted draw over the region's
// weather entries; city zones map the drawn weather through allowed links.
class WeatherRotation
{
public:
    [[nodiscard]] static WeatherRotation              Parse(std::string_view text, std::span<const std::uint16_t> membership);
    [[nodiscard]] static std::vector<WeatherRotation> LoadAll(const std::filesystem::path& directory, const RegionWeatherPoolRegistry& pools);
    [[nodiscard]] bool                                Valid() const noexcept;
    [[nodiscard]] std::uint16_t                       Region() const noexcept;
    [[nodiscard]] bool                                Contains(std::uint32_t zoneId) const noexcept;
    [[nodiscard]] std::span<const WeightedWeather>    Entries() const noexcept;
    [[nodiscard]] std::uint16_t                       Select(std::uint32_t zoneId, std::uint64_t unixMillis) const noexcept;

private:
    std::uint16_t                                        region_ = 0;
    std::vector<std::uint32_t>                           fieldZones_;
    std::vector<std::uint32_t>                           cityZones_;
    std::vector<WeightedWeather>                         entries_;
    std::vector<std::pair<std::uint16_t, std::uint16_t>> links_;
    std::uint64_t                                        totalWeight_ = 0;
};

} // namespace bahamut::map
