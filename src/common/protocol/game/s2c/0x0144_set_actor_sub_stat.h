#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

// Bytes 0-3 are one little-endian packed word on the client; the border is
// (word >> 20) & 15, so only guard's high nibble reaches it. The four names are
// byte labels, not independent domains. xivl-opcodes:docs/s2c-0144-state-route.md
struct ActorSubStat
{
    std::uint8_t  breakage   = 0;
    std::uint8_t  chantId    = 0;
    std::uint8_t  guard      = 0;
    std::uint8_t  waste      = 0;
    std::uint8_t  mode       = 0;
    std::uint16_t motionPack = 0;
};

[[nodiscard]] std::optional<SubPacket> BuildSetActorSubStatPacket(
    std::uint32_t sourceActorId,
    ActorSubStat  subStat   = {},
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
