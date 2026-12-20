#pragma once

#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::world
{

// Low 32 bits of the host actor id used when packing group-relation host
// ids; shared by the trade and linkshell relation managers.
inline constexpr std::uint64_t kGroupRelationHostLowBits = 0x00C17909ULL;

struct WorldGroupRosterCache
{
    std::uint32_t                           playerActorId = 0;
    std::uint32_t                           locationCode  = 0;
    std::uint64_t                           sequenceId    = 0;
    protocol::map::GroupHeader              group;
    std::vector<protocol::map::GroupMember> members;
};

[[nodiscard]] std::optional<std::vector<protocol::SubPacket>> BuildWorldGroupRosterPackets(
    const WorldGroupRosterCache& cache,
    std::uint32_t                timestamp = 0);

// Retail 0x018A payload meaning is opaque. This emits Bahamut's linkshell
// projection policy.
[[nodiscard]] std::optional<protocol::SubPacket> BuildWorldActiveLinkshellCache(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::world
