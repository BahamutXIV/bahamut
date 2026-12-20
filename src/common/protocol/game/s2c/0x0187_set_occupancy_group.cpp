#include "protocol/game/s2c/0x0187_set_occupancy_group.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteUInt32At;
using support::WriteUInt64At;

std::optional<SubPacket> BuildSetOccupancyGroupPacket(
    std::uint32_t playerActorId,
    std::uint64_t occupiedGroupId,
    std::uint32_t occupiedGroupType,
    std::uint64_t occupyingGroupId,
    std::uint32_t timestamp)
{
    // +0x0C and the name storage at +0x1C stay zero in every retail packet.
    std::vector<std::uint8_t> payload(kSetOccupancyGroupPayloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, occupiedGroupId) || !WriteUInt32At(payload, 0x08, occupiedGroupType) || !WriteUInt64At(payload, 0x10, occupyingGroupId) || !WriteUInt32At(payload, 0x18, kSetOccupancyGroupNoLocalName))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetOccupancyGroup,
        playerActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
