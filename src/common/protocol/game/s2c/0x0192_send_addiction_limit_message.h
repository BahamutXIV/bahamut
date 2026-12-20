#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t  kSendAddictionLimitMessagePayloadSize = 0x08;
inline constexpr std::uint8_t kAddictionLimitKindFirstWarning       = 0;
inline constexpr std::uint8_t kAddictionLimitKindMaxValid           = 4;

[[nodiscard]] std::optional<SubPacket> BuildSendAddictionLimitMessagePacket(
    std::uint32_t sourceActorId,
    std::uint8_t  kind,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
