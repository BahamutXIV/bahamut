#include "protocol/game/s2c/0x000e_logout.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildLogoutPacket(
    std::uint32_t playerActorId,
    std::uint32_t timestamp)
{
    return MakeMapServerPacket(MapServerOpcode::Logout,
                               playerActorId,
                               std::vector<std::uint8_t>(kLogoutPacketPayloadSize, 0),
                               timestamp);
}

} // namespace bahamut::protocol::map
