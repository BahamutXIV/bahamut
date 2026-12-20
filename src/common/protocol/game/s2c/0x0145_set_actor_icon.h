#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::uint32_t kSetActorIconNone          = 0;
inline constexpr std::uint32_t kSetActorIconDisconnecting = 0x00010000;
inline constexpr std::uint32_t kSetActorIconGm            = 0x00020000;
inline constexpr std::uint32_t kSetActorIconAfk           = 0x00000100;

[[nodiscard]] std::optional<SubPacket> BuildSetActorIconPacket(
    std::uint32_t sourceActorId,
    std::uint32_t iconCode  = kSetActorIconNone,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
