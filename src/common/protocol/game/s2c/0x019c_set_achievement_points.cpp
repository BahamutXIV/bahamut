#include "protocol/game/s2c/0x019c_set_achievement_points.h"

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

std::optional<SubPacket> BuildSetAchievementPointsPacket(
    std::uint32_t sourceActorId,
    std::uint32_t achievementPoints,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt64(achievementPoints))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetAchievementPoints,
        sourceActorId,
        payload.Bytes(),
        timestamp);
}

} // namespace bahamut::protocol::map
