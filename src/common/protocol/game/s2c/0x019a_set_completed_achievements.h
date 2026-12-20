#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kCompletedAchievementFlagCount       = 1024;
inline constexpr std::size_t kSetCompletedAchievementsPayloadSize = 0x80;

[[nodiscard]] std::optional<SubPacket> BuildSetCompletedAchievementsPacket(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> completedPacketOffsets = {},
    std::uint32_t                  timestamp              = 0);

} // namespace bahamut::protocol::map
