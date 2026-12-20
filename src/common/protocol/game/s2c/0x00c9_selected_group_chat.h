#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::world
{

inline constexpr std::size_t kSelectedGroupChatSenderNameSize = 0x20;
inline constexpr std::size_t kSelectedGroupChatMessageSize    = 0x200;
inline constexpr std::size_t kSelectedGroupChatPayloadSize    = 0x228;

[[nodiscard]] std::optional<SubPacket> BuildSelectedGroupChatMessagePacket(
    std::uint32_t    selectedGroupEntryToken,
    std::string_view senderName,
    std::string_view message);

} // namespace bahamut::protocol::world
