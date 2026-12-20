#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSetPlayerItemStoragePayloadSize = 0x30;

[[nodiscard]] std::optional<SubPacket> BuildSetPlayerItemStoragePacket(
    std::uint32_t                       sourceActorId,
    const std::array<std::uint8_t, 32>& storageBits,
    std::uint32_t                       timestamp = 0);

} // namespace bahamut::protocol::map
