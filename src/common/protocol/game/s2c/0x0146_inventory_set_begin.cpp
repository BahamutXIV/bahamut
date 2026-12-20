#include "protocol/game/s2c/0x0146_inventory_set_begin.h"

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

std::optional<SubPacket> BuildInventorySetBeginPacket(
    std::uint32_t sourceActorId,
    std::uint16_t capacity,
    std::uint16_t packageId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallZoneInPayloadSize);
    if (!payload.WriteUInt32(sourceActorId) || !payload.WriteUInt16(capacity) || !payload.WriteUInt16(packageId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::InventorySetBegin,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
