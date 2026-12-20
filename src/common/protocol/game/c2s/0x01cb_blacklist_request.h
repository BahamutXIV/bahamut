#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct BlacklistRequestPacket
{
    // First request word: index of the first row to send. Absent bodies mean 0.
    std::uint32_t offset = 0;
};

struct BlacklistRequestPacketParseResult
{
    std::optional<BlacklistRequestPacket> packet;
    PacketParseError                      error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] BlacklistRequestPacketParseResult ParseBlacklistRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
