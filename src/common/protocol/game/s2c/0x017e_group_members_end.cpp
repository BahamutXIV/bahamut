#include "protocol/game/s2c/0x017e_group_members_end.h"

#include "protocol/game/support/group_wire.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteUInt64At;

namespace
{

inline constexpr std::size_t kGroupMembersEndPayloadSize = 0x18;

} // namespace

std::optional<SubPacket> BuildGroupMembersEndPacket(
    std::uint32_t playerActorId,
    std::uint32_t locationCode,
    std::uint64_t sequenceId,
    std::uint64_t groupId,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kGroupMembersEndPayloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, locationCode) || !WriteUInt64At(payload, support::kGroupSequenceIdOffset, sequenceId) || !WriteUInt64At(payload, 0x10, groupId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::GroupMembersEnd, playerActorId, payload, timestamp);
}

} // namespace bahamut::protocol::map
