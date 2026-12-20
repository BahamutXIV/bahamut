#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::uint32_t kSetDisplayNameCustomNameId         = 0;
inline constexpr std::uint32_t kSetDisplayNameInvalidDisplayNameId = 0xFFFFFFFF;

[[nodiscard]] std::optional<SubPacket> BuildSetDisplayNamePacket(
    std::uint32_t    sourceActorId,
    std::uint32_t    displayNameId,
    std::string_view customName = {},
    std::uint32_t    timestamp  = 0,
    bool             isSexMale  = true);

} // namespace bahamut::protocol::map
