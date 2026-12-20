#pragma once

#include "protocol/game/support/search_types.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

inline constexpr std::size_t kPlayerSearchInfoResultPayloadSize = 0x3A8;
// xivl-client-structs:docs/search-recruitment-wire-contract.md#player-search-results-and-completion.
inline constexpr std::size_t kPlayerSearchInfoResultHeaderSize           = 12;
inline constexpr std::size_t kPlayerSearchInfoResultCapacity             = 10;
inline constexpr std::size_t kPlayerSearchInfoResultRowStride            = 0x5C;
inline constexpr std::size_t kPlayerSearchInfoResultPreferredClassOffset = 0x00;
inline constexpr std::size_t kPlayerSearchInfoResultClientLanguageOffset = 0x02;
inline constexpr std::size_t kPlayerSearchInfoResultCurrentZoneOffset    = 0x04;
inline constexpr std::size_t kPlayerSearchInfoResultRegionMaskOffset     = 0x03;
inline constexpr std::size_t kPlayerSearchInfoResultStatusOffset         = 0x08;
inline constexpr std::size_t kPlayerSearchInfoResultCurrentClassOffset   = 0x0A;
inline constexpr std::size_t kPlayerSearchInfoResultNameOffset           = 0x0C;
inline constexpr std::size_t kPlayerSearchInfoResultNameSize             = 0x20;

[[nodiscard]] std::optional<SubPacket> BuildPlayerSearchInfoResultPacket(
    std::uint32_t                                sourceActorId,
    std::uint32_t                                searchSessionId,
    support::PlayerSearchCompletion              completion,
    std::span<const support::PlayerSearchResult> results,
    std::size_t                                  offset    = 0,
    std::uint32_t                                timestamp = 0);

} // namespace bahamut::protocol::map
