#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kStartRecruitingResponsePayloadSize = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildStartRecruitingResponsePacket(
    std::uint32_t sourceActorId,
    bool          success,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
