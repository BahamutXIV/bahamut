#include "protocol/game/s2c/0x019f_achievement_achieved_count.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildAchievementAchievedCountPacket(
    std::uint32_t sourceActorId,
    std::uint32_t achievementId,
    std::uint32_t progressCount,
    std::uint32_t progressFlags,
    std::uint32_t timestamp)
{
    ByteWriter payload(kAchievementAchievedCountPayloadSize);
    if (!payload.WriteUInt32(achievementId) || !payload.WriteUInt32(progressCount) || !payload.WriteUInt32(progressFlags))
    {
        return std::nullopt;
    }

    while (payload.Size() < kAchievementAchievedCountPayloadSize)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(MapServerOpcode::AchievementAchievedCount,
                               sourceActorId,
                               payload.Bytes(),
                               timestamp);
}

} // namespace bahamut::protocol::map
