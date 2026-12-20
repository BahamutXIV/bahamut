#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

// Sub-op 0x14 initializes the client cinematic-control gate.
// Client-structure evidence BCS-Y-0990 through BCS-Y-0998 records the dispatcher walk.
inline constexpr std::uint8_t  kSetControlStateSubOpInitGate  = 0x14;
inline constexpr std::uint16_t kSetControlStateSessionInitArg = 2;
// Return recast: arg is uint32 seconds from the header clock.
// xivl-decomp:docs/net/s2c-0193-native-state.md, Handler arguments and stored words.
// xivl-client-scripts:docs/myplayer-timer-consumers.md, Scalar consumer map.
// xivl-decomp:docs/actor/locomotion-selection.md, "On the ordinary MainMenu path".
inline constexpr std::uint8_t kSetControlStateSubOpReturnRecast = 0x12;
// Observed after ZoneInComplete in gridania_to_coerthas.pcapng; clears loading.
inline constexpr std::uint16_t kSetControlStateLoadingCompleteArg = 0x000F;

// Sub-ops 0x10/0x11 use arg as uint32 relative seconds, or 0xFFFFFFFF to clear.
// xivl-client-scripts:docs/request-warden-event-contract.md, Normal/company timer scalar.
[[nodiscard]] std::optional<SubPacket> BuildSetControlStatePacket(
    std::uint32_t sourceActorId,
    std::uint8_t  subOp,
    std::uint32_t arg,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
