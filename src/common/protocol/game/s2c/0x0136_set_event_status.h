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

inline constexpr std::uint8_t kSetEventStatusTalk   = 1;
inline constexpr std::uint8_t kSetEventStatusPush   = 2;
inline constexpr std::uint8_t kSetEventStatusEmote  = 3;
inline constexpr std::uint8_t kSetEventStatusNotice = 5;

[[nodiscard]] std::optional<SubPacket> BuildSetEventStatusPacket(
    std::uint32_t    sourceActorId,
    bool             enabled,
    std::uint8_t     type,
    std::string_view conditionName,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
