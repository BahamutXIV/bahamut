#include "timer_resolution.h"

#ifdef _WIN32
#include <windows.h>

#include <timeapi.h>
#endif

namespace bahamut::common
{

namespace
{

constexpr unsigned int kTimerResolutionMs = 1;

} // namespace

bool RaiseTimerResolution() noexcept
{
#ifdef _WIN32
    return timeBeginPeriod(kTimerResolutionMs) == TIMERR_NOERROR;
#else
    return false;
#endif
}

void RestoreTimerResolution(bool raised) noexcept
{
#ifdef _WIN32
    if (raised)
    {
        timeEndPeriod(kTimerResolutionMs);
    }
#else
    (void)raised;
#endif
}

} // namespace bahamut::common
