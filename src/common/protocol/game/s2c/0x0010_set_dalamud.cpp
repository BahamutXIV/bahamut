#include "protocol/game/s2c/0x0010_set_dalamud.h"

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

std::optional<SubPacket> BuildSetDalamudPacket(
    std::uint32_t playerActorId,
    std::uint8_t  dalamudLevel,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallZoneInPayloadSize);
    // Client reads only the low byte of this word, without sign extension.
    std::uint32_t packedLevel = static_cast<std::uint32_t>(dalamudLevel);
    if (!payload.WriteUInt32(packedLevel))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetDalamud,
        playerActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
