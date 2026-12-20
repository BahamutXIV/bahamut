#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSetActorStatusAllCount = 20;

[[nodiscard]] std::optional<SubPacket> BuildSetActorStatusAllPacket(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> statusIds,
    std::uint32_t                  timestamp = 0);

} // namespace bahamut::protocol::map
