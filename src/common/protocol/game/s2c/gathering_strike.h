#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

enum class GatheringStrikeMotion : std::uint32_t
{
    Mainhand1 = 0x14001000,
    Mainhand2 = 0x14002000,
    Mainhand3 = 0x14003000
};

[[nodiscard]] std::optional<SubPacket> BuildGatheringStrikePacket(
    std::uint32_t sourceActorId, std::uint32_t nodeActorId, GatheringStrikeMotion motion, std::uint32_t impactEffectId);

[[nodiscard]] bool IsGatheringStrikePacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
