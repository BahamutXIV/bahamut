#include "world_group_cache.h"

#include "protocol/game/s2c/0x017d_group_members_begin.h"
#include "protocol/game/s2c/0x017e_group_members_end.h"
#include "protocol/game/s2c/0x018a_unknown_0x18a.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace bahamut::world
{
namespace
{

[[nodiscard]] std::optional<protocol::SubPacket> BuildMemberChunk(
    std::uint32_t                               playerActorId,
    std::uint32_t                               locationCode,
    std::uint64_t                               sequenceId,
    std::span<const protocol::map::GroupMember> members,
    std::uint32_t                               timestamp)
{
    if (members.size() >= protocol::map::kGroupMembersX64Capacity)
    {
        return protocol::map::BuildGroupMembersX64Packet(
            playerActorId,
            locationCode,
            sequenceId,
            members.first(protocol::map::kGroupMembersX64Capacity),
            timestamp);
    }

    if (members.size() >= protocol::map::kGroupMembersX32Capacity)
    {
        return protocol::map::BuildGroupMembersX32Packet(
            playerActorId,
            locationCode,
            sequenceId,
            members.first(protocol::map::kGroupMembersX32Capacity),
            timestamp);
    }

    if (members.size() >= protocol::map::kGroupMembersX16Capacity)
    {
        return protocol::map::BuildGroupMembersX16Packet(
            playerActorId,
            locationCode,
            sequenceId,
            members.first(protocol::map::kGroupMembersX16Capacity),
            timestamp);
    }

    return protocol::map::BuildGroupMembersX08Packet(
        playerActorId,
        locationCode,
        sequenceId,
        members,
        timestamp);
}

[[nodiscard]] std::size_t MemberChunkSize(std::size_t remaining)
{
    if (remaining >= protocol::map::kGroupMembersX64Capacity)
    {
        return protocol::map::kGroupMembersX64Capacity;
    }

    if (remaining >= protocol::map::kGroupMembersX32Capacity)
    {
        return protocol::map::kGroupMembersX32Capacity;
    }

    if (remaining >= protocol::map::kGroupMembersX16Capacity)
    {
        return protocol::map::kGroupMembersX16Capacity;
    }

    return std::min(remaining, protocol::map::kGroupMembersX08Capacity);
}

[[nodiscard]] std::uint64_t CurrentMillisecondsUtc()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

} // namespace

std::optional<std::vector<protocol::SubPacket>> BuildWorldGroupRosterPackets(
    const WorldGroupRosterCache& cache,
    std::uint32_t                timestamp)
{
    protocol::map::GroupHeader group      = cache.group;
    const std::uint64_t        sequenceId = cache.sequenceId != 0
                                                ? cache.sequenceId
                                                : CurrentMillisecondsUtc();
    const std::size_t          memberCount =
        std::min<std::size_t>(group.memberCount, cache.members.size());
    // Advertise only what we actually send: the header and begin packets must
    // not promise more members than the body chunks carry.
    group.memberCount = static_cast<decltype(group.memberCount)>(memberCount);

    std::vector<protocol::SubPacket> packets;
    packets.reserve(3 + ((memberCount + protocol::map::kGroupMembersX64Capacity - 1) / protocol::map::kGroupMembersX64Capacity));

    std::optional<protocol::SubPacket> header = protocol::map::BuildGroupHeaderPacket(
        cache.playerActorId,
        cache.locationCode,
        sequenceId,
        group,
        timestamp);
    std::optional<protocol::SubPacket> begin = protocol::map::BuildGroupMembersBeginPacket(
        cache.playerActorId,
        cache.locationCode,
        sequenceId,
        group.groupId,
        group.memberCount,
        timestamp);
    if (!header.has_value() || !begin.has_value())
    {
        return std::nullopt;
    }

    packets.push_back(std::move(*header));
    packets.push_back(std::move(*begin));

    std::size_t offset = 0;
    while (offset < memberCount)
    {
        std::span<const protocol::map::GroupMember> remaining(
            cache.members.data() + offset,
            memberCount - offset);
        std::optional<protocol::SubPacket> chunk = BuildMemberChunk(
            cache.playerActorId,
            cache.locationCode,
            sequenceId,
            remaining,
            timestamp);
        if (!chunk.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*chunk));

        offset += MemberChunkSize(remaining.size());
    }

    std::optional<protocol::SubPacket> end = protocol::map::BuildGroupMembersEndPacket(
        cache.playerActorId,
        cache.locationCode,
        sequenceId,
        group.groupId,
        timestamp);
    if (!end.has_value())
    {
        return std::nullopt;
    }

    packets.push_back(std::move(*end));
    return packets;
}

std::optional<protocol::SubPacket> BuildWorldActiveLinkshellCache(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp)
{
    return protocol::map::BuildUnknown0x18APacket(playerActorId, groupId, timestamp);
}

} // namespace bahamut::world
