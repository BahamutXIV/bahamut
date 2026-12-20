#include "protocol/game/s2c/0x019a_set_completed_achievements.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

namespace
{

[[nodiscard]] std::vector<std::uint8_t> BuildCompletedAchievementFlags(
    std::span<const std::uint32_t> completedPacketOffsets)
{
    std::vector<std::uint8_t> payload(kSetCompletedAchievementsPayloadSize, 0);
    for (std::uint32_t offset : completedPacketOffsets)
    {
        if (offset >= kCompletedAchievementFlagCount)
        {
            continue;
        }

        const std::size_t  byteIndex = offset / 8;
        const std::uint8_t bitIndex  = static_cast<std::uint8_t>(offset % 8);
        payload[byteIndex] =
            static_cast<std::uint8_t>(payload[byteIndex] | (1U << (7 - bitIndex)));
    }

    return payload;
}

} // namespace

std::optional<SubPacket> BuildSetCompletedAchievementsPacket(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> completedPacketOffsets,
    std::uint32_t                  timestamp)
{
    return MakeMapServerPacket(
        MapServerOpcode::SetCompletedAchievements,
        sourceActorId,
        BuildCompletedAchievementFlags(completedPacketOffsets),
        timestamp);
}

} // namespace bahamut::protocol::map
