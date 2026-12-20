#include "protocol/game/s2c/0x0006_mass_delete_actor_start.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildMassDeleteActorStartPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeMapServerPacket(
        MapServerOpcode::MassDeleteActorStart,
        sourceActorId,
        std::vector<std::uint8_t>(kMassDeleteActorStartPayloadSize, 0),
        timestamp);
}

} // namespace bahamut::protocol::map
