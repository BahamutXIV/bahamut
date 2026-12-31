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
    Mainhand3 = 0x14003000,
    // Quarry is asset-calibrated: character bank 4000 calls pic_vfx, supplied by
    // rock-hit bank 4002 (_m as on captured Harvest); no retail Quarry packet.
    Quarry  = 0x04FA0FA2,
    Harvest = 0x04FA1FAC
};

[[nodiscard]] std::optional<SubPacket> BuildGatheringStrikePacket(
    std::uint32_t sourceActorId, std::uint32_t nodeActorId, GatheringStrikeMotion motion, std::uint32_t impactEffectId);

[[nodiscard]] bool IsGatheringStrikePacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
