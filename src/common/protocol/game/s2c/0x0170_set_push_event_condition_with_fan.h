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

// CALIBRATION: matches every retail fan condition sample.
// xivl-opcodes:data/vendor/captures/payload_samples.json
inline constexpr float kPushFanDefaultHeight = 2.0F;

[[nodiscard]] std::optional<SubPacket> BuildSetPushEventConditionWithFanPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    float            radius,
    float            height,
    bool             outwards,
    bool             silent,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
