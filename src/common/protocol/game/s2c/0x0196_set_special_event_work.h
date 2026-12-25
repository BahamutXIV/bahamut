#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::uint16_t kSetSpecialEventWorkBombFestival = 18;
// The client lists five more camps at cost 0 (xivl-client-scripts:docs/aetheryte-list-widget-contract.md).
inline constexpr std::uint16_t kSetSpecialEventWorkCalamity = 20;

[[nodiscard]] std::optional<SubPacket> BuildSetSpecialEventWorkPacket(
    std::uint32_t sourceActorId,
    std::uint16_t work,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
