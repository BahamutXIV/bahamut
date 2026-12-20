#include "protocol/game/s2c/0x019b_set_latest_achievements.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildSetLatestAchievementsPacket(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> latestAchievementIds,
    std::uint32_t                  timestamp)
{
    ByteWriter        payload(kSetLatestAchievementsPayloadSize);
    const std::size_t count = std::min(latestAchievementIds.size(), kSetLatestAchievementSlots);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (!payload.WriteUInt32(latestAchievementIds[index]))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetLatestAchievements,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
