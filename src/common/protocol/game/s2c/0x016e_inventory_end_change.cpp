#include "protocol/game/s2c/0x016e_inventory_end_change.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

namespace
{

inline constexpr std::size_t kSmallZoneInPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildInventoryEndChangePacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeMapServerPacket(
        MapServerOpcode::InventoryEndChange,
        sourceActorId,
        std::vector<std::uint8_t>(kSmallZoneInPayloadSize, 0),
        timestamp);
}

} // namespace bahamut::protocol::map
