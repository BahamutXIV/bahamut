#include "protocol/game/c2s/0x01dd_player_search_request.h"

#include "protocol/opcodes.h"

#include <algorithm>

namespace bahamut::protocol::map
{

namespace
{

// The checkbox's wire bit is known, its matching policy is not.
constexpr bool kPlayerSearchCheckboxSelectsCurrentClass = true;
// Language selectors are Japanese 0, English 1, German 2 and French 3:
// xivl-client-scripts:docs/search-recruitment-native-boundaries.md#search-region-selector-and-english-language-caption
// Testing mask bit k for selector k is inferred from the client's result rows:
// xivl-client-structs:docs/search-recruitment-wire-contract.md#result-region-mask-composition
constexpr std::uint8_t kPlayerSearchRegionSelectorCount = 4;

} // namespace

std::optional<PlayerSearchRequest> ParsePlayerSearchFilters(std::span<const std::uint8_t> data)
{
    if (data.size() != kPlayerSearchRequestPayloadSize ||
        std::any_of(data.begin(), data.begin() + 4, [](auto byte)
                    {
                        return byte != 0;
                    }) ||
        data[6] != 0 || data[7] != 0)
    {
        return std::nullopt;
    }
    const std::size_t used = data[4] | (data[5] << 8);
    if (used >= 256)
    {
        return std::nullopt;
    }
    PlayerSearchRequest query;
    std::size_t         cursor = 8;
    const std::size_t   end    = cursor + used;
    while (cursor < end)
    {
        const std::uint8_t tag   = data[cursor++];
        const std::size_t  width = tag == 2 || tag == 6 || tag == 7 || tag == 8 ? 2 : 1;
        if (width > end - cursor)
        {
            return std::nullopt;
        }
        const std::uint8_t value = data[cursor];
        switch (tag)
        {
            case 1:
                query.classes.push_back(value);
                break;
            case 2:
                if (query.minimumLevel.has_value())
                {
                    return std::nullopt;
                }
                query.minimumLevel = value;
                query.maximumLevel = data[cursor + 1];
                break;
            case 3:
                if (value != 1)
                {
                    return std::nullopt;
                }
                query.currentClassOnly = kPlayerSearchCheckboxSelectsCurrentClass;
                break;
            case 5:
                query.regions.push_back(value);
                break;
            case 6:
                query.locations.push_back(static_cast<std::uint16_t>(value | (data[cursor + 1] << 8)));
                break;
            case 7:
                query.statuses.push_back(static_cast<std::uint16_t>(value | (data[cursor + 1] << 8)));
                break;
            case 8:
                if (data[cursor + 1] != 0)
                {
                    return std::nullopt;
                }
                query.grandCompanies.push_back(value);
                break;
            default:
                return std::nullopt;
        }
        cursor += width;
    }
    return query;
}

std::optional<PlayerSearchRequest> ParsePlayerSearchRequestPacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::PlayerSearchRequest))
    {
        return std::nullopt;
    }
    return ParsePlayerSearchFilters(packet.payload);
}

bool MatchesPlayerSearch(const PlayerSearchRequest& query, const game::support::PlayerSearchResult& row)
{
    // Alternatives within a selector are ORed; selector groups are ANDed.
    const auto selected = [](const auto& values, auto value)
    {
        return values.empty() || std::find(values.begin(), values.end(), value) != values.end();
    };
    if (!selected(query.statuses, row.status) || !selected(query.locations, row.currentZone) ||
        !selected(query.grandCompanies, row.grandCompany))
    {
        return false;
    }
    if (!query.regions.empty() && std::none_of(query.regions.begin(), query.regions.end(), [&](auto region)
                                               {
                                                   return row.clientLanguage == region ||
                                                          (region < kPlayerSearchRegionSelectorCount &&
                                                           (row.regionMask & (1U << region)) != 0);
                                               }))
    {
        return false;
    }
    const auto levelMatches = [&](std::uint8_t classId, std::uint8_t level)
    {
        return level != 0 && selected(query.classes, classId) &&
               (!query.minimumLevel || level >= *query.minimumLevel) &&
               (!query.maximumLevel || level <= *query.maximumLevel);
    };
    if (query.classes.empty() && !query.minimumLevel)
    {
        return true;
    }
    // Tag 3 restricts class/level selection to the current class.
    for (std::size_t i = 0; i < row.classLevels.size(); i += 2)
    {
        if ((!query.currentClassOnly || row.classLevels[i] == row.currentClass) &&
            levelMatches(row.classLevels[i], row.classLevels[i + 1]))
        {
            return true;
        }
    }
    return false;
}

} // namespace bahamut::protocol::map
