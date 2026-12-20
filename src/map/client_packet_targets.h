#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <vector>

namespace bahamut::map
{

// Packets built without a target are addressed to the session that owns them.
inline void StampPacketTargets(
    std::vector<protocol::SubPacket>& packets,
    std::uint32_t                     sessionId)
{
    for (protocol::SubPacket& packet : packets)
    {
        if (packet.header.targetId == 0)
        {
            packet.header.targetId = sessionId;
        }
    }
}

} // namespace bahamut::map
