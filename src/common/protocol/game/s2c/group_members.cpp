// opcodes: 0x017f,0x0180,0x0181,0x0182
#include "protocol/game/s2c/group_members.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/group_wire.h"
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
using support::WriteUInt32At;
using support::WriteUInt64At;
using support::WriteUInt8At;

namespace
{

inline constexpr std::size_t kGroupNameLimit = 0x20;

inline constexpr std::size_t kGroupMembersX08PayloadSize = 0x198;
inline constexpr std::size_t kGroupMembersX16PayloadSize = 0x310;
inline constexpr std::size_t kGroupMembersX32PayloadSize = 0x610;
inline constexpr std::size_t kGroupMembersX64PayloadSize = 0xC10;
inline constexpr std::size_t kGroupMembersEntriesOffset  = 0x10;
inline constexpr std::size_t kGroupMembersEntryStride    = 0x30;
inline constexpr std::size_t kGroupMembersNameOffset     = 0x0E;

using bahamut::protocol::game::support::WriteAsciiLimitedAtTruncating;

[[nodiscard]] bool WriteGroupMemberAt(
    std::vector<std::uint8_t>& payload,
    std::size_t                index,
    const GroupMember&         member)
{
    const std::size_t offset =
        kGroupMembersEntriesOffset + (index * kGroupMembersEntryStride);
    if (!WriteUInt32At(payload, offset, member.actorId) || !WriteUInt32At(payload, offset + 0x04, static_cast<std::uint32_t>(member.localizedName)) || !WriteUInt32At(payload, offset + 0x08, member.unknown2) || !WriteUInt8At(payload, offset + 0x0C, member.flag1 ? 1 : 0) || !WriteUInt8At(payload, offset + 0x0D, member.isOnline ? 1 : 0))
    {
        return false;
    }

    WriteAsciiLimitedAtTruncating(payload, offset + kGroupMembersNameOffset, kGroupNameLimit, member.name);
    return true;
}

[[nodiscard]] std::optional<SubPacket> BuildGroupMembersRowsPacket(
    MapServerOpcode              opcode,
    std::size_t                  payloadSize,
    std::size_t                  capacity,
    bool                         writesCount,
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    std::vector<std::uint8_t> payload(payloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, locationCode) || !WriteUInt64At(payload, support::kGroupSequenceIdOffset, sequenceId))
    {
        return std::nullopt;
    }

    const std::size_t count = std::min(entries.size(), capacity);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (!WriteGroupMemberAt(payload, index, entries[index]))
        {
            return std::nullopt;
        }
    }

    if (writesCount && !WriteUInt32At(
                           payload,
                           kGroupMembersEntriesOffset + (capacity * kGroupMembersEntryStride),
                           static_cast<std::uint32_t>(count)))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(opcode, playerActorId, payload, timestamp);
}

} // namespace

std::optional<SubPacket> BuildGroupMembersX08Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildGroupMembersRowsPacket(
        MapServerOpcode::GroupMembersX08,
        kGroupMembersX08PayloadSize,
        kGroupMembersX08Capacity,
        true,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

std::optional<SubPacket> BuildGroupMembersX16Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildGroupMembersRowsPacket(
        MapServerOpcode::GroupMembersX16,
        kGroupMembersX16PayloadSize,
        kGroupMembersX16Capacity,
        false,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

std::optional<SubPacket> BuildGroupMembersX32Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildGroupMembersRowsPacket(
        MapServerOpcode::GroupMembersX32,
        kGroupMembersX32PayloadSize,
        kGroupMembersX32Capacity,
        false,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

std::optional<SubPacket> BuildGroupMembersX64Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildGroupMembersRowsPacket(
        MapServerOpcode::GroupMembersX64,
        kGroupMembersX64PayloadSize,
        kGroupMembersX64Capacity,
        false,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

} // namespace bahamut::protocol::map
