#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

// The client replaces its eight-entry recent list with all eight dwords.
// xivl-decomp:docs/script/player-achievement-titles.md#the-0x019b-vector
inline constexpr std::size_t kSetLatestAchievementSlots        = 8;
inline constexpr std::size_t kSetLatestAchievementsPayloadSize = 0x20;

[[nodiscard]] std::optional<SubPacket> BuildSetLatestAchievementsPacket(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> latestAchievementIds = {},
    std::uint32_t                  timestamp            = 0);

} // namespace bahamut::protocol::map
