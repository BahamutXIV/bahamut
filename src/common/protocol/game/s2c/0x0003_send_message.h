#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSendMessagePayloadSize = 0x228;
inline constexpr std::size_t kSendMessageSenderSize  = 0x20;
inline constexpr std::size_t kSendMessageTypeOffset  = 0x20;
inline constexpr std::size_t kSendMessageTextOffset  = 0x24;

[[nodiscard]] std::optional<SubPacket> BuildSendMessagePacket(
    std::uint32_t    sourceActorId,
    std::uint32_t    messageType,
    std::string_view sender,
    std::string_view message,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
