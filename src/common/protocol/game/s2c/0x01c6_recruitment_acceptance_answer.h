#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildRecruitmentAcceptanceAnswerPacket(
    std::uint32_t sourceActorId, bool accepted);

} // namespace bahamut::protocol::map
