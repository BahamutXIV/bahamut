#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

struct LockTargetPacket
{
    std::uint32_t actorId  = 0;
    std::uint32_t otherVal = 0;
};

struct LockTargetPacketParseResult
{
    std::optional<LockTargetPacket> packet;
    PacketParseError                error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LockTargetPacketParseResult ParseLockTargetPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
