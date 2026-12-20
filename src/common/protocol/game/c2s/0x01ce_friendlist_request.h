#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kFriendlistRequestPayloadSize = 0x08;

struct FriendlistRequestPacket
{
    std::uint32_t num1 = 0;
    std::uint32_t num2 = 0;
};

struct FriendlistRequestPacketParseResult
{
    std::optional<FriendlistRequestPacket> packet;
    PacketParseError                       error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] FriendlistRequestPacketParseResult ParseFriendlistRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
