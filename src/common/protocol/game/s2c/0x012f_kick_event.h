#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kKickEventPayloadSize = 0x70;

[[nodiscard]] std::optional<SubPacket> BuildKickEventPacket(
    std::uint32_t                 triggerActorId,
    std::uint32_t                 ownerActorId,
    std::string_view              eventName,
    std::uint8_t                  eventType,
    std::span<const std::uint8_t> encodedLuaParams = {},
    std::uint32_t                 timestamp        = 0);

} // namespace bahamut::protocol::map
