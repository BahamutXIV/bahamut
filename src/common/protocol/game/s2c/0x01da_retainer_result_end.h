#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kRetainerResultEndPayloadSize   = 0x18;
inline constexpr std::size_t kRetainerResultEndSuccessOffset = 0x10;

[[nodiscard]] std::optional<SubPacket> BuildRetainerResultEndPacket(
    std::uint32_t sourceActorId,
    bool          isSuccess,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
