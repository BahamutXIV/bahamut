#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct FriendStatusRequestPacket
{
    std::uint32_t offset = 0;
};

struct FriendStatusRequestPacketParseResult
{
    std::optional<FriendStatusRequestPacket> packet;
    PacketParseError                         error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] FriendStatusRequestPacketParseResult ParseFriendStatusRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
