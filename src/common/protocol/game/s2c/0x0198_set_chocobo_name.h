#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::string_view kSetChocoboNameTooLong = "ERR: Too Long";

[[nodiscard]] std::optional<SubPacket> BuildSetChocoboNamePacket(
    std::uint32_t    sourceActorId,
    std::string_view name,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
