#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::map
{

[[nodiscard]] std::uint16_t ResolveZoneWeather(
    std::uint16_t                rotation,
    std::optional<std::uint16_t> seasonal,
    std::optional<std::uint16_t> content,
    std::optional<std::uint16_t> personal,
    std::optional<std::uint16_t> zoneOverride = std::nullopt) noexcept;

[[nodiscard]] std::int64_t EorzeanWeatherBlockIndex(std::uint64_t realUnixMs) noexcept;

[[nodiscard]] std::uint8_t EorzeanWeatherTarget(std::int64_t blockIndex) noexcept;

[[nodiscard]] std::uint16_t PickWeatherForRegion(
    std::uint8_t                   target,
    std::span<const std::uint16_t> pool) noexcept;

[[nodiscard]] std::span<const std::uint16_t> DefaultWeatherPool() noexcept;

} // namespace bahamut::map
