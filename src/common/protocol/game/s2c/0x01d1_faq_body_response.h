#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

// xivl-decomp:docs/net/support-desk-exchange.md#replies
inline constexpr std::size_t kFaqBodyResponsePayloadSize = 0x804;
inline constexpr std::size_t kFaqBodyResponseTextOffset  = 0x04;
inline constexpr std::size_t kFaqBodyResponseTextSize =
    kFaqBodyResponsePayloadSize - kFaqBodyResponseTextOffset;

[[nodiscard]] std::optional<SubPacket> BuildFaqBodyResponsePacket(
    std::uint32_t    sourceActorId,
    std::string_view bodyText,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
