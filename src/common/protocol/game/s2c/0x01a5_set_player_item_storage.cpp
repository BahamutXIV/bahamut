#include "protocol/game/s2c/0x01a5_set_player_item_storage.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildSetPlayerItemStoragePacket(
    std::uint32_t                       sourceActorId,
    const std::array<std::uint8_t, 32>& storageBits,
    std::uint32_t                       timestamp)
{
    std::vector<std::uint8_t> payload(kSetPlayerItemStoragePayloadSize, 0);
    std::copy(storageBits.begin(), storageBits.end(), payload.begin());

    return MakeMapServerPacket(
        MapServerOpcode::SetPlayerItemStorage,
        sourceActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
