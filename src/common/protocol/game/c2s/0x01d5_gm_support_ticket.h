#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kGmSupportTicketHeaderSize = 0x08;
inline constexpr std::size_t kGmSupportTicketTitleSize  = 0x80;
inline constexpr std::size_t kGmSupportTicketBodySize   = 0x800;
inline constexpr std::size_t kGmSupportTicketFullPayloadSize =
    kGmSupportTicketHeaderSize + kGmSupportTicketTitleSize + kGmSupportTicketBodySize;

struct GMSupportTicketPacket
{
    std::uint32_t languageCode     = 0;
    std::uint32_t ticketIssueIndex = 0;
    std::string   ticketTitle;
    std::string   ticketBody;
};

struct GMSupportTicketPacketParseResult
{
    std::optional<GMSupportTicketPacket> packet;
    PacketParseError                     error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] GMSupportTicketPacketParseResult ParseGMSupportTicketPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
