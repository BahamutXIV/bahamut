#pragma once

#include <chrono>
#include <string>

namespace bahamut::auth
{

using TimePoint       = std::chrono::system_clock::time_point;
using SteadyTimePoint = std::chrono::steady_clock::time_point;

class IClock
{
public:
    virtual ~IClock() = default;

    [[nodiscard]] virtual TimePoint       Now()       = 0;
    [[nodiscard]] virtual SteadyTimePoint SteadyNow() = 0;
};

class SystemClock final : public IClock
{
public:
    [[nodiscard]] TimePoint Now() override
    {
        return std::chrono::system_clock::now();
    }

    [[nodiscard]] SteadyTimePoint SteadyNow() override
    {
        return std::chrono::steady_clock::now();
    }
};

[[nodiscard]] std::string FormatRfc3339Utc(TimePoint timePoint);

} // namespace bahamut::auth
