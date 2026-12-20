#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kRunEventFunctionPayloadSize = 0x298;

[[nodiscard]] std::optional<SubPacket> BuildRunEventFunctionPacket(
    std::uint32_t                 triggerActorId,
    std::uint32_t                 ownerActorId,
    std::string_view              eventName,
    std::uint8_t                  eventType,
    std::string_view              functionName,
    std::span<const std::uint8_t> encodedLuaParams = {},
    std::uint32_t                 timestamp        = 0);

} // namespace bahamut::protocol::map
