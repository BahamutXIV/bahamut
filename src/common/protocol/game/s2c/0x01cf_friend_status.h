#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kFriendStatusPayloadSize   = 0x666;
inline constexpr std::size_t kFriendStatusCountOffset   = 0x04;
inline constexpr std::size_t kFriendStatusEntriesOffset = 0x08;
inline constexpr std::size_t kFriendStatusEntrySize     = 0x10;
inline constexpr std::size_t kFriendStatusMaxEntries =
    (kFriendStatusPayloadSize - kFriendStatusEntriesOffset) / kFriendStatusEntrySize;

struct FriendStatusEntry
{
    std::uint64_t id       = 0;
    bool          isOnline = false;
};

[[nodiscard]] std::optional<SubPacket> BuildFriendStatusPacket(
    std::uint32_t                      sourceActorId,
    std::span<const FriendStatusEntry> friendStatuses = {},
    std::uint32_t                      nextOffset     = 0,
    std::uint32_t                      timestamp      = 0);

} // namespace bahamut::protocol::map
