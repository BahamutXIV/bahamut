// world opcodes: 0x00ca
#include "protocol/game/s2c/tell_undelivered.h"

#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::world
{

std::optional<SubPacket> BuildTellUndeliveredPacket(std::uint32_t sourceId)
{
    const std::vector<std::uint8_t> payload(kTellUndeliveredNameSize, 0);
    return MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(WorldServerOpcode::TellUndelivered),
        sourceId,
        payload);
}

} // namespace bahamut::protocol::world
