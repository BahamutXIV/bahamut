#include "auth/clock.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>

namespace bahamut::auth
{

std::string FormatRfc3339Utc(TimePoint timePoint)
{
    const auto        secondsPoint = std::chrono::time_point_cast<std::chrono::seconds>(timePoint);
    const std::time_t time         = std::chrono::system_clock::to_time_t(secondsPoint);
    std::tm           tm{};
#ifdef _WIN32
    gmtime_s(&tm, &time);
#else
    gmtime_r(&time, &tm);
#endif

    char      buffer[32];
    const int written = std::snprintf(
        buffer,
        sizeof(buffer),
        "%04d-%02d-%02dT%02d:%02d:%02dZ",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec);
    if (written <= 0)
    {
        return {};
    }
    return std::string(buffer, static_cast<std::size_t>(written));
}

} // namespace bahamut::auth
