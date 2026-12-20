#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kEndEventPayloadSize = 0x30;

// Selector 0 completes a normal event; selector 5 forces release.
// Selector 4 requests cancellation/post callbacks for an in-flight function.
[[nodiscard]] std::optional<SubPacket> BuildEndEventPacket(
    std::uint32_t    sourcePlayerActorId,
    std::uint32_t    eventOwnerActorId,
    std::string_view eventName,
    std::uint8_t     eventType,
    std::uint32_t    timestamp        = 0,
    std::uint8_t     teardownSelector = 0);

} // namespace bahamut::protocol::map
