#pragma once

#include "settings.h"

#include <algorithm>
#include <chrono>
#include <cstdint>

namespace bahamut::ipc
{

// Validated current-association traffic refreshes liveness; Heartbeat covers idle periods.
inline constexpr std::uint64_t kIpcHeartbeatIntervalMillis = 2000;

// Default for network.IPC_PEER_TIMEOUT_MS.
inline constexpr std::uint64_t kIpcPeerTimeoutMillis = 10000;

// The configured window, never below three heartbeat intervals.
[[nodiscard]] inline std::uint64_t PeerTimeoutMillis()
{
    constexpr std::string_view kKey = "network.IPC_PEER_TIMEOUT_MS";
    if (!bahamut::settings::Contains(kKey))
    {
        return kIpcPeerTimeoutMillis;
    }
    return std::max<std::uint64_t>(3 * kIpcHeartbeatIntervalMillis, bahamut::settings::GetUncached<std::uint64_t>(kKey));
}

// Each process compares only its own monotonic timestamps.
[[nodiscard]] inline std::uint64_t SteadyMillisecondsNow()
{
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

} // namespace bahamut::ipc
