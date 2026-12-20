#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kRecruiterStatePayloadSize = 0x18;

[[nodiscard]] std::optional<SubPacket> BuildRecruiterStatePacket(
    std::uint32_t sourceActorId,
    bool          isRecruiting,
    bool          isRecruiter,
    std::uint64_t recruitmentId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
