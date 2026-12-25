#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::world
{

inline constexpr std::size_t kTellUndeliveredNameSize = 0x20;

// Chat channel. The client queues its own text row and ignores the string, which must end in NUL.
// xivl-decomp:docs/net/chat-clientbound-records.md#0x00ca-tell-not-delivered
[[nodiscard]] std::optional<SubPacket> BuildTellUndeliveredPacket(std::uint32_t sourceId);

} // namespace bahamut::protocol::world
