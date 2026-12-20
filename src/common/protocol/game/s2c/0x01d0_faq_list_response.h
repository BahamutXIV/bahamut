#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kFaqListResponsePayloadSize = 0x298;
inline constexpr std::size_t kFaqListResponseTitleSize   = 0x80;
inline constexpr std::size_t kFaqListResponseMaxTitles =
    kFaqListResponsePayloadSize / kFaqListResponseTitleSize;

[[nodiscard]] std::optional<SubPacket> BuildFaqListResponsePacket(
    std::uint32_t                     sourceActorId,
    std::span<const std::string_view> faqTitles,
    std::uint32_t                     timestamp = 0);

} // namespace bahamut::protocol::map
