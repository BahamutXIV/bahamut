#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kPingPacketPayloadSize = 0x04;

struct PingPacket
{
    std::uint32_t time = 0;
};

struct PingPacketParseResult
{
    std::optional<PingPacket> packet;
    PacketParseError          error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] PingPacketParseResult ParsePingPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
