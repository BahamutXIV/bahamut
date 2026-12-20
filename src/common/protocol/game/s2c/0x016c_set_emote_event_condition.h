#pragma once

#include "protocol/game/s2c/0x012e_set_talk_event_condition.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetEmoteEventConditionPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    std::uint16_t    emoteId,
    std::uint8_t     unknown1  = 4,
    std::uint8_t     unknown2  = 0,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
