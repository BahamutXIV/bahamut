#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildInventoryBeginChangePacket(
    std::uint32_t playerActorId,
    bool          clearItemPackage = false,
    std::uint32_t timestamp        = 0);

} // namespace bahamut::protocol::map
