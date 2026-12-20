#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSetActorAppearanceIdCount = 28;

[[nodiscard]] std::optional<SubPacket> BuildSetActorAppearancePacket(
    std::uint32_t                  sourceActorId,
    std::uint32_t                  modelId,
    std::span<const std::uint32_t> appearanceIds,
    std::uint32_t                  timestamp = 0);

} // namespace bahamut::protocol::map
