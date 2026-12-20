#include "protocol/game/s2c/0x019d_set_player_title.h"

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

std::optional<SubPacket> BuildSetPlayerTitlePacket(
    std::uint32_t sourceActorId,
    std::uint32_t titleId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt64(titleId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetPlayerTitle,
        sourceActorId,
        payload.Bytes(),
        timestamp);
}

} // namespace bahamut::protocol::map
