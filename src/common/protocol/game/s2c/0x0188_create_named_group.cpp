#include "protocol/game/s2c/0x0188_create_named_group.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt64At;

namespace
{

inline constexpr std::size_t kGroupNameLimit = 0x20;

inline constexpr std::size_t   kCreateNamedGroupPayloadSize  = 0x40;
inline constexpr std::size_t   kCreateNamedGroupRecordStride = 0x40;
inline constexpr std::size_t   kCreateNamedGroupNameOffset   = 0x20;
inline constexpr std::uint16_t kCreateNamedGroupFooter       = 0x121C;

using bahamut::protocol::game::support::WriteAsciiLimitedAtTruncating;

[[nodiscard]] bool WriteNamedGroupAt(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    const GroupHeader&         group)
{
    if (!CanWriteAt(payload, offset, kCreateNamedGroupRecordStride))
    {
        return false;
    }

    if (!WriteUInt64At(payload, offset, group.groupId) || !WriteUInt32At(payload, offset + 0x08, group.typeId) || !WriteUInt32At(payload, offset + 0x0C, static_cast<std::uint32_t>(group.localizedName)) || !WriteUInt16At(payload, offset + 0x10, kCreateNamedGroupFooter))
    {
        return false;
    }

    WriteAsciiLimitedAtTruncating(
        payload,
        offset + kCreateNamedGroupNameOffset,
        kGroupNameLimit,
        group.groupName);
    return true;
}

} // namespace

std::optional<SubPacket> BuildCreateNamedGroupPacket(
    std::uint32_t      playerActorId,
    const GroupHeader& group,
    std::uint32_t      timestamp)
{
    std::vector<std::uint8_t> payload(kCreateNamedGroupPayloadSize, 0);
    if (!WriteNamedGroupAt(payload, 0, group))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::CreateNamedGroup,
        playerActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
