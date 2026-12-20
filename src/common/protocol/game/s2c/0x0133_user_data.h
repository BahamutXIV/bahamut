#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

// Client dispatches this opcode by its exact 0xC0-byte payload size.
inline constexpr std::size_t kUserDataPayloadSize = 0xC0;

[[nodiscard]] std::optional<SubPacket> BuildUserDataPacket(
    std::uint32_t                 sourceActorId,
    std::span<const std::uint8_t> encodedLuaParams,
    std::uint32_t                 timestamp = 0);

} // namespace bahamut::protocol::map
