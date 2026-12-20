#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr float kSetActorSpeedDefaultStop   = 0.0F;
inline constexpr float kSetActorSpeedDefaultWalk   = 2.0F;
inline constexpr float kSetActorSpeedDefaultRun    = 5.0F;
inline constexpr float kSetActorSpeedDefaultActive = 5.0F;

[[nodiscard]] std::optional<SubPacket> BuildSetActorSpeedPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildSetActorSpeedPacket(
    std::uint32_t sourceActorId,
    float         stopSpeed,
    float         walkSpeed,
    float         runSpeed,
    float         activeSpeed,
    std::uint32_t timestamp = 0);

// One band per speed, indexed from 0; the footer is the band count. Retail
// monsters send three (stop, walk, run) [RCAP attack_rat 293, ifrit_fight 7757].
[[nodiscard]] std::optional<SubPacket> BuildSetActorSpeedBandsPacket(
    std::uint32_t          sourceActorId,
    std::span<const float> speeds,
    std::uint32_t          timestamp = 0);

} // namespace bahamut::protocol::map
