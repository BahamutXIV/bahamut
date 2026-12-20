#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

struct GroupHeader
{
    std::uint64_t groupId       = 0;
    std::uint32_t typeId        = 0;
    std::int32_t  localizedName = -1;
    std::string   groupName;
    std::uint32_t memberCount = 0;
};

inline constexpr std::size_t kGroupHeaderSelectedEntryTokenOffset = 0x64;

// Reads the opaque token from the packet's emitted token vector. It is
// client-local selection state, not an actor or persistent group identifier.
[[nodiscard]] std::optional<std::uint32_t> ReadGroupHeaderSelectedEntryToken(
    const SubPacket& packet);

[[nodiscard]] std::optional<SubPacket> BuildGroupHeaderPacket(
    std::uint32_t      playerActorId,
    std::uint32_t      locationCode,
    std::uint64_t      sequenceId,
    const GroupHeader& group,
    std::uint32_t      timestamp = 0);

} // namespace bahamut::protocol::map
