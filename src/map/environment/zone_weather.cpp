#include "environment/zone_weather.h"

#include "environment/eorzea_time.h"

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>

namespace bahamut::map
{
namespace
{

constexpr std::array<std::uint16_t, 4U> kDefaultWeatherPoolStorage = {
    8001U,
    8002U,
    8003U,
    8004U,
};

}

std::uint16_t ResolveZoneWeather(
    const std::uint16_t                rotation,
    const std::optional<std::uint16_t> seasonal,
    const std::optional<std::uint16_t> content,
    const std::optional<std::uint16_t> personal,
    const std::optional<std::uint16_t> zoneOverride) noexcept
{
    return personal.value_or(content.value_or(zoneOverride.value_or(seasonal.value_or(rotation))));
}

std::int64_t EorzeanWeatherBlockIndex(const std::uint64_t realUnixMs) noexcept
{
    namespace chrono = std::chrono;
    using Real       = chrono::duration<std::uint64_t, std::milli>;

    const Real          real{ realUnixMs };
    const auto          days = chrono::floor<EorzeaClock::Days>(real);
    const std::uint64_t hoursPerDay =
        chrono::duration_cast<EorzeaClock::Hours>(EorzeaClock::Days{ 1 }).count();
    const std::uint64_t hourInDay =
        chrono::floor<EorzeaClock::Hours>(real - days).count();
    const std::uint64_t hoursIntoBlock =
        chrono::floor<EorzeaClock::Hours>(real % EorzeaClock::WeatherBlocks{ 1 }).count();
    const std::uint64_t hourInBlockStart =
        (hourInDay - hoursIntoBlock + 8U) % hoursPerDay;
    const std::uint64_t calcBase = days.count() * 100U + hourInBlockStart;
    return static_cast<std::int64_t>(calcBase);
}

std::uint8_t EorzeanWeatherTarget(const std::int64_t blockIndex) noexcept
{
    const std::uint64_t calcBase = static_cast<std::uint64_t>(blockIndex);
    const std::uint64_t step1    = (calcBase << 11U) ^ calcBase;
    const std::uint64_t step2    = (step1 >> 8U) ^ step1;
    return static_cast<std::uint8_t>(step2 % 100U);
}

std::uint16_t PickWeatherForRegion(
    const std::uint8_t                   target,
    const std::span<const std::uint16_t> pool) noexcept
{
    assert(!pool.empty());
    return pool[static_cast<std::size_t>(target) % pool.size()];
}

std::span<const std::uint16_t> DefaultWeatherPool() noexcept
{
    return std::span<const std::uint16_t>(
        kDefaultWeatherPoolStorage.data(),
        kDefaultWeatherPoolStorage.size());
}

} // namespace bahamut::map
