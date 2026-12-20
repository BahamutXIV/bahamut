#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetPushEventConditionWithTriggerBoxPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    std::uint32_t    bgObj,
    std::uint32_t    layout,
    bool             outwards,
    bool             silent,
    std::string_view reactName = {},
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
