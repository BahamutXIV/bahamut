#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kUnknown0x02ReceiveUnknownOffset = 0x14;
inline constexpr std::size_t kUnknown0x02ReceivePayloadSize   = 0x18;

struct Unknown0x02ReceivePacket
{
    std::uint32_t unknown = 0;
};

struct Unknown0x02ReceivePacketParseResult
{
    std::optional<Unknown0x02ReceivePacket> packet;
    PacketParseError                        error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] Unknown0x02ReceivePacketParseResult ParseUnknown0x02ReceivePacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
