#include "protocol/game/s2c/0x018a_unknown_0x18a.h"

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

inline constexpr std::size_t   kUnknown0x18APayloadSize     = 0x78;
inline constexpr std::size_t   kUnknown0x18AGroupTypeOffset = 0x40;
inline constexpr std::size_t   kUnknown0x18AIndexOffset     = 0x60;
inline constexpr std::uint32_t kUnknown0x18AActiveIndex     = 1;

} // namespace

std::optional<SubPacket> BuildUnknown0x18APacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kUnknown0x18APayloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, groupId) || !WriteUInt32At(payload, kUnknown0x18AGroupTypeOffset, support::GROUP_TYPE_LINKSHELL) || !WriteUInt32At(payload, kUnknown0x18AIndexOffset, groupId == 0 ? 0 : kUnknown0x18AActiveIndex))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::Unknown0x18A,
        playerActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
