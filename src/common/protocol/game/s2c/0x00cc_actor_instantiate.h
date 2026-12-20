#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildActorInstantiatePacket(
    std::uint32_t    sourceActorId,
    std::string_view objectName,
    std::string_view className,
    std::uint32_t    timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildActorInstantiatePacket(
    std::uint32_t                 sourceActorId,
    std::string_view              objectName,
    std::string_view              className,
    std::span<const std::uint8_t> encodedInitParams,
    std::uint32_t                 timestamp = 0);

} // namespace bahamut::protocol::map
