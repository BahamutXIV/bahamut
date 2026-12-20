#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::protocol::map
{

struct EventUpdatePacket
{
    std::uint32_t             triggerActorId = 0;
    std::uint32_t             serverCodes    = 0;
    std::uint32_t             unknown1       = 0;
    std::uint32_t             unknown2       = 0;
    std::uint8_t              eventType      = 0;
    std::vector<std::uint8_t> encodedLuaParams;
};

struct EventUpdatePacketParseResult
{
    std::optional<EventUpdatePacket> packet;
    PacketParseError                 error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] EventUpdatePacketParseResult ParseEventUpdatePacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
