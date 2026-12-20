#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kAchievementAchievedCountPayloadSize = 0x10;

// xivl-client-structs:docs/achievement-rate-consumer.md: progressFlags holds list-step completion bits.
[[nodiscard]] std::optional<SubPacket> BuildAchievementAchievedCountPacket(
    std::uint32_t sourceActorId,
    std::uint32_t achievementId,
    std::uint32_t progressCount,
    std::uint32_t progressFlags,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
