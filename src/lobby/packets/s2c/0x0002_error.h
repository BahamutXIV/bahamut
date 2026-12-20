#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t kErrorPacketPayloadSize = 0x210;

struct ErrorPacket
{
    std::uint64_t sequence   = 0;
    std::uint32_t errorCode  = 0;
    std::uint32_t statusCode = 0;
    std::uint32_t textId     = 0;
    std::string   message;
};

[[nodiscard]] std::optional<SubPacket> BuildErrorPacket(
    const ErrorPacket& packet,
    std::uint32_t      timestamp = 0);

struct ErrorPacketParseResult
{
    std::optional<ErrorPacket> packet;
    PacketParseError           error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

// Parses an Error response subpacket (see BuildErrorPacket for the layout
// this mirrors): the lobby returns this in place of the normal response for
// an expired session or an unavailable character/world selection.
[[nodiscard]] ErrorPacketParseResult ParseErrorPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::lobby
