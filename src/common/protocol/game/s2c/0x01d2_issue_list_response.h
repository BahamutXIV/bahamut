#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kIssueListResponsePayloadSize = 0x140;
inline constexpr std::size_t kIssueListResponseIssueSize   = 0x40;
inline constexpr std::size_t kIssueListResponseMaxIssues =
    kIssueListResponsePayloadSize / kIssueListResponseIssueSize;

[[nodiscard]] std::optional<SubPacket> BuildIssueListResponsePacket(
    std::uint32_t                     sourceActorId,
    std::span<const std::string_view> issueStrings,
    std::uint32_t                     timestamp = 0);

} // namespace bahamut::protocol::map
