#include "protocol/game/s2c/0x017d_group_members_begin.h"

#include "protocol/game/support/group_wire.h"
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

namespace
{

inline constexpr std::size_t kGroupMembersBoundaryPayloadSize = 0x20;

} // namespace

std::optional<SubPacket> BuildGroupMembersBeginPacket(
    std::uint32_t playerActorId,
    std::uint32_t locationCode,
    std::uint64_t sequenceId,
    std::uint64_t groupId,
    std::uint32_t memberCount,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kGroupMembersBoundaryPayloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, locationCode) || !WriteUInt64At(payload, support::kGroupSequenceIdOffset, sequenceId) || !WriteUInt64At(payload, 0x10, groupId) || !WriteUInt32At(payload, 0x18, memberCount))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::GroupMembersBegin,
        playerActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
