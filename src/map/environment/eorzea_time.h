#pragma once

#include <chrono>
#include <cstdint>
#include <ratio>

namespace bahamut::map
{

struct EorzeaTime
{
    std::uint8_t hour   = 0;
    std::uint8_t minute = 0;
    std::uint8_t second = 0;
};

// Eorzean units as exact durations. The periods are real seconds: an Eorzean
// day is 70 real minutes, so one Eorzean second is 7/144 of a real second.
// Counts are measured from the Unix epoch, which is Eorzean midnight.
struct EorzeaClock
{
    using Seconds       = std::chrono::duration<std::uint64_t, std::ratio<7, 144>>;
    using Minutes       = std::chrono::duration<std::uint64_t, std::ratio_multiply<Seconds::period, std::ratio<60>>>;
    using Hours         = std::chrono::duration<std::uint64_t, std::ratio_multiply<Minutes::period, std::ratio<60>>>;
    using Days          = std::chrono::duration<std::uint64_t, std::ratio_multiply<Hours::period, std::ratio<24>>>;
    using WeatherBlocks = std::chrono::duration<std::uint64_t, std::ratio_multiply<Hours::period, std::ratio<8>>>;
};

// Real milliseconds an Eorzean duration spans, rounded up so a deadline is
// never early.
template <class Rep, class Period>
[[nodiscard]] constexpr std::uint64_t RealMillisCeil(const std::chrono::duration<Rep, Period> eorzeanDuration) noexcept
{
    return static_cast<std::uint64_t>(std::chrono::ceil<std::chrono::milliseconds>(eorzeanDuration).count());
}

[[nodiscard]] EorzeaTime ToEorzeaTime(std::uint64_t realUnixMs) noexcept;

} // namespace bahamut::map
