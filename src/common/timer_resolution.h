#pragma once

namespace bahamut::common
{

// Requests a 1 ms Windows timer resolution; false means no restore is required.
// https://learn.microsoft.com/en-us/windows/win32/api/timeapi/nf-timeapi-timebeginperiod
bool RaiseTimerResolution() noexcept;

// Balance each true RaiseTimerResolution result exactly once; false is a no-op.
void RestoreTimerResolution(bool raised) noexcept;

} // namespace bahamut::common
