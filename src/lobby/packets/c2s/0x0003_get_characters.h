#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::lobby
{

// Builds a client-side GetCharacters request subpacket. The lobby's handler
// (HandleGetCharactersPacket) does not read any request payload fields, so
// this carries no body.
[[nodiscard]] std::optional<SubPacket> BuildGetCharactersPacket(std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::lobby
