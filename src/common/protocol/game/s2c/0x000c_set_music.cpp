#include "protocol/game/s2c/0x000c_set_music.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kSmallZoneInPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildSetMusicPacket(
    std::uint32_t sourceActorId,
    std::uint16_t musicId,
    std::uint16_t musicTrackMode,
    std::uint32_t timestamp)
{
    if (musicTrackMode > 255U)
    {
        return std::nullopt;
    }
    (void)sourceActorId;
    std::uint64_t combined = static_cast<std::uint64_t>(
        static_cast<std::uint32_t>(musicId) | (static_cast<std::uint32_t>(musicTrackMode) << 16));

    ByteWriter payload(kSmallZoneInPayloadSize);
    if (!payload.WriteUInt64(combined))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::SetMusic, 0, PadPayload(payload), timestamp);
}

} // namespace bahamut::protocol::map
