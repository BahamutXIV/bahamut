#pragma once

#include "protocol/game/s2c/packet_defaults.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetMusicPacket(
    std::uint32_t sourceActorId,
    std::uint16_t musicId,
    std::uint16_t musicTrackMode,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
