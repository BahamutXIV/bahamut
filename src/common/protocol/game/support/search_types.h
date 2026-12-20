#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace bahamut::protocol::game::support
{

struct PlayerSearchResult
{
    std::string                  name;
    std::string                  comment;
    std::uint8_t                 preferredClass = 0;
    std::uint8_t                 clientLanguage = 0;
    std::uint8_t                 regionMask     = 0;
    std::uint16_t                status         = 0;
    std::uint8_t                 currentClass   = 0;
    std::uint16_t                currentZone    = 0;
    std::uint8_t                 grandCompany   = 0;
    std::array<std::uint8_t, 40> classLevels{};
    std::array<std::uint8_t, 8>  jobClasses{};
    // Backend identity, never part of the client row.
    std::uint32_t characterId = 0;
};

// Result limit and directory timeout are server policy.
inline constexpr std::size_t   kPlayerSearchResultLimit   = 200;
inline constexpr std::uint64_t kPlayerSearchTimeoutMillis = 5000;

enum class PlayerSearchCompletion : std::uint8_t
{
    None     = 0,
    Begin    = 1,
    Complete = 2,
    Error    = 4,
};

} // namespace bahamut::protocol::game::support
