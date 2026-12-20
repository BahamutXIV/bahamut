#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::uint32_t kSetActorStatePassive       = 0;
inline constexpr std::uint32_t kSetActorStateDead          = 1;
inline constexpr std::uint32_t kSetActorStateActive        = 2;
inline constexpr std::uint32_t kSetActorStateDead2         = 3;
inline constexpr std::uint32_t kSetActorStateSittingObject = 11;
inline constexpr std::uint32_t kSetActorStateSittingFloor  = 13;
inline constexpr std::uint32_t kSetActorStateMounted       = 15;

inline constexpr std::uint32_t kSetActorSubStateNone    = 0x00;
inline constexpr std::uint32_t kSetActorSubStatePlayer  = 0xBF;
inline constexpr std::uint32_t kSetActorSubStateMonster = 0x03;

[[nodiscard]] std::optional<SubPacket> BuildSetActorStatePacket(
    std::uint32_t sourceActorId,
    std::uint32_t mainState,
    std::uint32_t subState,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
