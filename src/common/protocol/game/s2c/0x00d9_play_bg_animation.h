#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildPlayBGAnimationPacket(
    std::uint32_t    sourceActorId,
    std::string_view animationName,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
