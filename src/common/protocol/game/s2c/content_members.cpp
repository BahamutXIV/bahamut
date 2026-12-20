// opcodes: 0x0183,0x0184,0x0185,0x0186
#include "protocol/game/s2c/content_members.h"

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

using support::MakeMapServerPacket;
using support::WriteUInt32At;
using support::WriteUInt64At;

namespace
{

inline constexpr std::size_t kContentMembersX08PayloadSize = 0x198;
inline constexpr std::size_t kContentMembersX16PayloadSize = 0xD0;
inline constexpr std::size_t kContentMembersX32PayloadSize = 0x190;
inline constexpr std::size_t kContentMembersX64PayloadSize = 0x310;
inline constexpr std::size_t kContentMembersEntriesOffset  = 0x10;
inline constexpr std::size_t kContentMembersEntryStride    = 0x0C;

[[nodiscard]] bool WriteContentMemberAt(
    std::vector<std::uint8_t>& payload,
    std::size_t                index,
    const GroupMember&         member)
{
    const std::size_t offset =
        kContentMembersEntriesOffset + (index * kContentMembersEntryStride);
    return WriteUInt32At(payload, offset, member.actorId) && WriteUInt32At(payload, offset + 0x04, support::kContentMemberLayoutId) && WriteUInt32At(payload, offset + 0x08, 1);
}

[[nodiscard]] std::optional<SubPacket> BuildContentMembersRowsPacket(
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
        if (!WriteContentMemberAt(payload, index, entries[index]))
        {
            return std::nullopt;
        }
    }

    if (writesCount && !WriteUInt32At(
                           payload,
                           kContentMembersEntriesOffset + (capacity * kContentMembersEntryStride),
                           static_cast<std::uint32_t>(count)))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(opcode, playerActorId, payload, timestamp);
}

} // namespace

std::optional<SubPacket> BuildContentMembersX08Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildContentMembersRowsPacket(
        MapServerOpcode::ContentMembersX08,
        kContentMembersX08PayloadSize,
        kContentMembersX08Capacity,
        true,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

std::optional<SubPacket> BuildContentMembersX16Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildContentMembersRowsPacket(
        MapServerOpcode::ContentMembersX16,
        kContentMembersX16PayloadSize,
        kContentMembersX16Capacity,
        false,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

std::optional<SubPacket> BuildContentMembersX32Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildContentMembersRowsPacket(
        MapServerOpcode::ContentMembersX32,
        kContentMembersX32PayloadSize,
        kContentMembersX32Capacity,
        false,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

std::optional<SubPacket> BuildContentMembersX64Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp)
{
    return BuildContentMembersRowsPacket(
        MapServerOpcode::ContentMembersX64,
        kContentMembersX64PayloadSize,
        kContentMembersX64Capacity,
        false,
        playerActorId,
        locationCode,
        sequenceId,
        entries,
        timestamp);
}

} // namespace bahamut::protocol::map
