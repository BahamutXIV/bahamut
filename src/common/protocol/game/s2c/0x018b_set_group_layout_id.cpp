#include "protocol/game/s2c/0x018b_set_group_layout_id.h"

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
using support::WriteUInt8At;

namespace
{

inline constexpr std::size_t  kSetGroupLayoutIdPayloadSize   = 0x38;
inline constexpr std::size_t  kSetGroupLayoutIdNameOffset    = 0x16;
inline constexpr std::size_t  kSetGroupLayoutIdNameLimit     = 0x22;
inline constexpr std::uint8_t kSetGroupLayoutIdNameReadyFlag = 1;

using bahamut::protocol::game::support::WriteAsciiLimitedAtTruncating;

} // namespace

std::optional<SubPacket> BuildSetGroupLayoutIdPacket(
    std::uint32_t    playerActorId,
    std::uint64_t    groupId,
    std::uint32_t    memberActorId,
    std::uint32_t    displayNameId,
    std::uint32_t    layoutId,
    std::uint8_t     onlineState,
    std::string_view memberName,
    std::uint32_t    timestamp)
{
    std::vector<std::uint8_t> payload(kSetGroupLayoutIdPayloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, groupId) || !WriteUInt32At(payload, 0x08, memberActorId) || !WriteUInt32At(payload, 0x0C, displayNameId) || !WriteUInt32At(payload, 0x10, layoutId) || !WriteUInt8At(payload, 0x14, onlineState) || !WriteUInt8At(payload, 0x15, kSetGroupLayoutIdNameReadyFlag))
    {
        return std::nullopt;
    }

    WriteAsciiLimitedAtTruncating(
        payload,
        kSetGroupLayoutIdNameOffset,
        kSetGroupLayoutIdNameLimit,
        memberName);
    return MakeMapServerPacket(
        MapServerOpcode::SetGroupLayoutId,
        playerActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
