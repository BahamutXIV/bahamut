#include "protocol/game/s2c/0x019e_achievement_earned.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

namespace
{

inline constexpr std::size_t kSmallPlayerPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildAchievementEarnedPacket(
    std::uint32_t sourceActorId,
    std::uint32_t achievementId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt64(achievementId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::AchievementEarned,
        sourceActorId,
        payload.Bytes(),
        timestamp);
}

} // namespace bahamut::protocol::map
