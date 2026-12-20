#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::uint16_t kSetSpecialEventWorkBombFestival = 18;

[[nodiscard]] std::optional<SubPacket> BuildSetSpecialEventWorkPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
