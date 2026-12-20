#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kFriendlistAddedPayloadSize = 0x47;

inline constexpr std::size_t kFriendlistIdSize = 0x08;

struct FriendlistEntry
{
    std::uint64_t id = 0;
    std::string   name;
};

[[nodiscard]] std::optional<SubPacket> BuildFriendlistAddedPacket(
    std::uint32_t    sourceActorId,
    bool             isSuccess,
    std::uint64_t    friendId,
    bool             isOnline,
    std::string_view nameToAdd,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
