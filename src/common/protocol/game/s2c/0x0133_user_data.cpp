#include "protocol/game/s2c/0x0133_user_data.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildUserDataPacket(
    std::uint32_t                 sourceActorId,
    std::span<const std::uint8_t> encodedLuaParams,
    std::uint32_t                 timestamp)
{
    if (encodedLuaParams.size() > kUserDataPayloadSize)
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> payload(kUserDataPayloadSize, 0);
    std::copy(encodedLuaParams.begin(), encodedLuaParams.end(), payload.begin());

    return MakeMapServerPacket(
        MapServerOpcode::UserData,
        sourceActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
