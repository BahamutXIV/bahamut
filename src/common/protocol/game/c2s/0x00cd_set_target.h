#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::uint32_t kSetTargetNoAttackTarget = 0xE0000000;

struct SetTargetPacket
{
    std::uint32_t actorId      = 0;
    std::uint32_t attackTarget = kSetTargetNoAttackTarget;

    [[nodiscard]] bool IsAutoAttackEnabled() const;
};

struct SetTargetPacketParseResult
{
    std::optional<SetTargetPacket> packet;
    PacketParseError               error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SetTargetPacketParseResult ParseSetTargetPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
