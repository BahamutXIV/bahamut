#include "protocol/game/s2c/0x01a0_set_current_mount_goobbue.h"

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

inline constexpr std::size_t kSmallPlayerPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildSetCurrentMountGoobbuePacket(
    std::uint32_t sourceActorId,
    std::uint8_t  appearanceId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt8(appearanceId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetCurrentMountGoobbue,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
