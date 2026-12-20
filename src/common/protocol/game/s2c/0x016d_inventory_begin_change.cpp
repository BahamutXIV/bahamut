#include "protocol/game/s2c/0x016d_inventory_begin_change.h"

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

std::optional<SubPacket> BuildInventoryBeginChangePacket(
    std::uint32_t playerActorId,
    bool          clearItemPackage,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallZoneInPayloadSize);
    if (!payload.WriteUInt8(clearItemPackage ? 2 : 0))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::InventoryBeginChange,
        playerActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
