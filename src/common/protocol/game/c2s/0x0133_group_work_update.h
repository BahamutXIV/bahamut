#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

struct GroupWorkUpdatePacket
{
    std::uint64_t groupId = 0;
    std::string   workString;
};

struct GroupWorkUpdatePacketParseResult
{
    std::optional<GroupWorkUpdatePacket> packet;
    PacketParseError                     error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] GroupWorkUpdatePacketParseResult ParseGroupWorkUpdatePacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
