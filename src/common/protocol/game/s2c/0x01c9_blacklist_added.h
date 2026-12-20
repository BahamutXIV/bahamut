#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kBlacklistResultPayloadSize = 0x28;

[[nodiscard]] std::optional<SubPacket> BuildBlacklistAddedPacket(
    std::uint32_t    sourceActorId,
    bool             isSuccess,
    std::string_view nameToAdd,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
