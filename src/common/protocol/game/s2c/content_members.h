// opcodes: 0x0183,0x0184,0x0185,0x0186
#pragma once

#include "protocol/game/s2c/group_members.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kContentMembersX08Capacity = 8;
inline constexpr std::size_t kContentMembersX16Capacity = 16;
inline constexpr std::size_t kContentMembersX32Capacity = 32;
inline constexpr std::size_t kContentMembersX64Capacity = 64;

[[nodiscard]] std::optional<SubPacket> BuildContentMembersX08Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildContentMembersX16Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildContentMembersX32Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildContentMembersX64Packet(
    std::uint32_t                playerActorId,
    std::uint32_t                locationCode,
    std::uint64_t                sequenceId,
    std::span<const GroupMember> entries,
    std::uint32_t                timestamp = 0);

} // namespace bahamut::protocol::map
