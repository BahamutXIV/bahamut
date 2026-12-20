#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kGmTicketSentResponsePayloadSize = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildGMTicketSentResponsePacket(
    std::uint32_t sourceActorId,
    bool          wasSent,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
