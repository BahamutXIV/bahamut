#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

// The system flag word of the addressed actor. On a non-player retainer 1 shows
// the star and 0 clears it. A closed rebuild gate drops the packet, so it
// follows the actor's 0x00CC.
// xivl-decomp:docs/net/s2c-0138-018e-0192-element-consumers.md#s2c-0x018e-system-flag-word
// xivl-decomp:docs/actor/player-nameplate-icons.md#other-controls-and-native-state-icons
[[nodiscard]] std::optional<SubPacket> BuildSetRetainerStarPacket(
    std::uint32_t actorId,
    bool          starred,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
