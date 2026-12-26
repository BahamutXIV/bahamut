#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

// xivl-decomp:docs/net/s2c-00e4-0135-0176.md#kind-2
inline constexpr std::uint8_t kSheathedWeaponHiddenKind = 2;

// CALIBRATION: the client reads two bytes and no capture gives the size.
inline constexpr std::size_t kSetSheathedWeaponHiddenPayloadSize = 0x08;

// INFERRED: the client hides the main hand weapon only while it is sheathed.
[[nodiscard]] std::optional<SubPacket> BuildSetSheathedWeaponHiddenPacket(
    std::uint32_t sourceActorId,
    bool          hidden,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
