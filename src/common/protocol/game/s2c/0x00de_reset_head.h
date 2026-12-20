#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kResetHeadPayloadSize = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildResetHeadPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
