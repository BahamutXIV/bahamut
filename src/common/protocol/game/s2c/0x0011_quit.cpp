#include "protocol/game/s2c/0x0011_quit.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildQuitPacket(
    std::uint32_t playerActorId,
    std::uint32_t timestamp)
{
    return MakeMapServerPacket(MapServerOpcode::Quit,
                               playerActorId,
                               std::vector<std::uint8_t>(kQuitPacketPayloadSize, 0),
                               timestamp);
}

} // namespace bahamut::protocol::map
