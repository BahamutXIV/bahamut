#pragma once

#include <chrono>
#include <cstdint>

namespace bahamut::map
{

inline constexpr std::chrono::milliseconds kIpcPumpInterval{ 10 };

inline constexpr std::chrono::milliseconds kRuntimeTickPollInterval{ 10 };
inline constexpr std::chrono::milliseconds kCombatTickInterval{ 333 };

// Natural HP/MP recovery ticks every 3 s.
inline constexpr std::uint64_t kNaturalRecoveryIntervalMs = 3000U;
inline constexpr std::uint64_t kPassiveTpDecayIntervalMs  = 3000U;

// Delayed updates consume one interval and restart from the actual update.
[[nodiscard]] inline bool AdvanceRecoveryInterval(
    const std::uint64_t nowMillis,
    std::uint64_t&      lastTickMillis,
    const std::uint64_t intervalMillis) noexcept
{
    if (nowMillis < lastTickMillis || nowMillis - lastTickMillis < intervalMillis)
    {
        return false;
    }
    lastTickMillis = nowMillis;
    return true;
}

inline constexpr std::chrono::milliseconds kLuaHotReloadPollInterval{ 10 };

inline constexpr std::chrono::milliseconds kShutdownPollInterval{ 10 };

} // namespace bahamut::map
