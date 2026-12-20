#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kGmTicketIssuesRequestPayloadSize = 0x04;

struct GMTicketIssuesRequestPacket
{
    std::uint32_t languageCode = 0;
};

struct GMTicketIssuesRequestPacketParseResult
{
    std::optional<GMTicketIssuesRequestPacket> packet;
    PacketParseError                           error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] GMTicketIssuesRequestPacketParseResult ParseGMTicketIssuesRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
