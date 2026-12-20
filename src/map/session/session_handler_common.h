#pragma once

#include "session_lifecycle.h"

#include <cstddef>
#include <string_view>

namespace bahamut::map::session_detail
{

[[nodiscard]] inline MapSessionPlan makeInvalidPacketPlan()
{
    MapSessionPlan plan;
    plan.error = MapSessionError::InvalidPacket;
    return plan;
}

[[nodiscard]] inline bool equalsIgnoreAsciiCase(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        const auto lower = [](char value)
        {
            return value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value;
        };
        if (lower(left[i]) != lower(right[i]))
        {
            return false;
        }
    }
    return true;
}

// Loads the friend or blacklist rows once per session; false when they cannot
// be read.
[[nodiscard]] bool ensureSocialLoaded(MapSession& session, bool friends);

} // namespace bahamut::map::session_detail
