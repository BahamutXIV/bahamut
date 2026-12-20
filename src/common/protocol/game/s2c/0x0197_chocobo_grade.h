#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildChocoboGradePacket(
    std::uint32_t sourceActorId,
    std::uint8_t  chocoboAppearance,
    std::uint32_t rentalExpireTime,
    std::uint8_t  rentalMinutesLeft,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
