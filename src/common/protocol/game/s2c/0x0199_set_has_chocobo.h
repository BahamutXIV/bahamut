#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetHasChocoboPacket(
    std::uint32_t sourceActorId,
    bool          hasChocobo,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
