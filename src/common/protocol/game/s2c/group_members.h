// opcodes: 0x017f,0x0180,0x0181,0x0182
#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kGroupMembersX08Capacity = 8;
inline constexpr std::size_t kGroupMembersX16Capacity = 16;
inline constexpr std::size_t kGroupMembersX32Capacity = 32;
inline constexpr std::size_t kGroupMembersX64Capacity = 64;

struct GroupMember
{
    std::uint32_t actorId       = 0;
    std::int32_t  localizedName = -1;
    std::uint32_t unknown2      = 0;
    bool          flag1         = false;
    bool          isOnline      = true;
    std::string   name;
};

[[nodiscard]] std::optional<SubPacket> BuildGroupMembersX08Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildGroupMembersX16Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildGroupMembersX32Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildGroupMembersX64Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

} // namespace bahamut::protocol::map
