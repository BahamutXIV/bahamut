#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::world
{

struct ClientSessionIdParseResult
{
    std::optional<std::uint32_t> sessionId;
    protocol::PacketParseError   error = protocol::PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

// Reads the 12-digit decimal session ID of a client session-ID frame.
[[nodiscard]] ClientSessionIdParseResult ParseClientSessionId(const protocol::SubPacket& subPacket);

} // namespace bahamut::world
