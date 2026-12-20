#include "protocol/game/s2c/0x0143_delete_group.h"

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

inline constexpr std::size_t kDeleteGroupPayloadSize = 0x20;

inline constexpr std::uint64_t kGroupHeaderListControl = 3;

} // namespace

std::optional<SubPacket> BuildDeleteGroupPacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kDeleteGroupPayloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, kGroupHeaderListControl) || !WriteUInt64At(payload, 0x08, groupId) || !WriteUInt64At(payload, 0x10, 0) || !WriteUInt64At(payload, 0x18, groupId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::DeleteGroup, playerActorId, payload, timestamp);
}

std::optional<SubPacket> BuildDeleteMonsterGroupPacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kDeleteGroupPayloadSize, 0);
    if (!WriteUInt64At(payload, 0x18, groupId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::DeleteGroup, playerActorId, payload, timestamp);
}

} // namespace bahamut::protocol::map
