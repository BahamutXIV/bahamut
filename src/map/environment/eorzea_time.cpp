#include "environment/eorzea_time.h"

namespace bahamut::map
{

EorzeaTime ToEorzeaTime(std::uint64_t realUnixMs) noexcept
{
    namespace chrono = std::chrono;
    using Real       = chrono::duration<std::uint64_t, std::milli>;

    const auto intoDay = chrono::floor<EorzeaClock::Seconds>(Real{ realUnixMs } % EorzeaClock::Days{ 1 });
    const auto hours   = chrono::floor<EorzeaClock::Hours>(intoDay);
    const auto minutes = chrono::floor<EorzeaClock::Minutes>(intoDay - hours);

    EorzeaTime time;
    time.hour   = static_cast<std::uint8_t>(hours.count());
    time.minute = static_cast<std::uint8_t>(minutes.count());
    time.second = static_cast<std::uint8_t>((intoDay - hours - minutes).count());
    return time;
}

} // namespace bahamut::map
