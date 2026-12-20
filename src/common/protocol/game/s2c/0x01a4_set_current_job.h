#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

// Job state occupies byte 0; bytes 1..7 retain the zeroed compatibility envelope.
// Raw values above one byte are rejected rather than narrowed.
[[nodiscard]] std::optional<SubPacket> BuildSetCurrentJobPacket(
    std::uint32_t sourceActorId,
    std::uint32_t jobId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
