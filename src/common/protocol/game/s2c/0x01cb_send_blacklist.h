#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSendBlacklistPayloadSize = 0x666;
inline constexpr std::size_t kSendBlacklistMaxNames    = 0x32;
inline constexpr std::size_t kSendBlacklistCountOffset = 0x04;
inline constexpr std::size_t kSendBlacklistNamesOffset = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildSendBlacklistPacket(
    std::uint32_t                sourceActorId,
    std::span<const std::string> blacklistedNames,
    std::size_t                  offset    = 0,
    std::uint32_t                timestamp = 0);

} // namespace bahamut::protocol::map
