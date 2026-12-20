#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetGrandCompanyPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  currentAllegiance,
    std::uint8_t  rankLimsa,
    std::uint8_t  rankGridania,
    std::uint8_t  rankUldah,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
