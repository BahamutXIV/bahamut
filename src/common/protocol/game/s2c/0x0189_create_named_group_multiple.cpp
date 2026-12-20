#include "protocol/game/s2c/0x0189_create_named_group_multiple.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt64At;
using support::WriteUInt8At;

namespace
{

inline constexpr std::size_t kGroupNameLimit = 0x20;

inline constexpr std::size_t   kCreateNamedGroupMultiplePayloadSize = 0x208;
inline constexpr std::size_t   kCreateNamedGroupRecordStride        = 0x40;
inline constexpr std::size_t   kCreateNamedGroupNameOffset          = 0x20;
inline constexpr std::size_t   kCreateNamedGroupMultipleCountOffset = 0x200;
inline constexpr std::uint16_t kCreateNamedGroupFooter              = 0x121C;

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

std::optional<SubPacket> BuildCreateNamedGroupMultiplePacket(
    std::uint32_t                playerActorId,
    std::span<const GroupHeader> groups,
    std::uint32_t                timestamp)
{
    std::vector<std::uint8_t> payload(kCreateNamedGroupMultiplePayloadSize, 0);
    const std::size_t         count = std::min(groups.size(), kCreateNamedGroupMultipleCapacity);
    for (std::size_t index = 0; index < count; ++index)
    {
        const std::size_t offset = index * kCreateNamedGroupRecordStride;
        if (!WriteNamedGroupAt(payload, offset, groups[index]))
        {
            return std::nullopt;
        }
    }

    if (!WriteUInt8At(
            payload,
            kCreateNamedGroupMultipleCountOffset,
            static_cast<std::uint8_t>(count)))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::CreateNamedGroupMultiple,
        playerActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
