#include "protocol/game/s2c/0x00e4_set_sheathed_weapon_hidden.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

std::optional<SubPacket> BuildSetSheathedWeaponHiddenPacket(
    std::uint32_t sourceActorId,
    bool          hidden,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kSetSheathedWeaponHiddenPayloadSize, 0);
    payload[0] = kSheathedWeaponHiddenKind;
    payload[1] = hidden ? 1 : 0;
    return bahamut::protocol::game::support::MakeMapServerPacket(
        MapServerOpcode::SetSheathedWeaponHidden,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
