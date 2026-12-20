#pragma once

#include "protocol/game/s2c/0x01cc_friendlist_added.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSendFriendlistPayloadSize   = 0x328;
inline constexpr std::size_t kSendFriendlistMaxNames      = 0x14;
inline constexpr std::size_t kSendFriendlistCountOffset   = 0x04;
inline constexpr std::size_t kSendFriendlistEntriesOffset = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildSendFriendlistPacket(
    std::uint32_t                    sourceActorId,
    std::span<const FriendlistEntry> friends,
    std::size_t                      offset    = 0,
    std::uint32_t                    timestamp = 0);

} // namespace bahamut::protocol::map
