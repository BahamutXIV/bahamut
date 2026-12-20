#pragma once

#include "protocol/game/support/search_types.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kPlayerSearchRequestPayloadSize = 264;

struct PlayerSearchRequest
{
    std::vector<std::uint16_t>  statuses;
    std::vector<std::uint8_t>   classes;
    std::vector<std::uint8_t>   regions;
    std::vector<std::uint16_t>  locations;
    std::vector<std::uint8_t>   grandCompanies;
    std::optional<std::uint8_t> minimumLevel;
    std::optional<std::uint8_t> maximumLevel;
    bool                        currentClassOnly = false;
};

// xivl-client-structs:docs/search-recruitment-wire-contract.md#player-search-requests.
[[nodiscard]] std::optional<PlayerSearchRequest> ParsePlayerSearchFilters(std::span<const std::uint8_t> data);
[[nodiscard]] std::optional<PlayerSearchRequest> ParsePlayerSearchRequestPacket(const SubPacket& packet);
[[nodiscard]] bool                               MatchesPlayerSearch(const PlayerSearchRequest& query, const game::support::PlayerSearchResult& row);

} // namespace bahamut::protocol::map
