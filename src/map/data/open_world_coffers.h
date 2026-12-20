#pragma once

#include "actor/character_state.h"
#include "lua/map_lua_item_data.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map::data
{

struct CofferPosition
{
    CharacterPosition position;
    std::uint32_t     weight = 1;
};

struct CofferLoot
{
    std::uint32_t itemId      = 0;
    std::uint32_t quantity    = 1;
    std::uint32_t weight      = 1;
    std::uint32_t minQuantity = 1;
};

struct OpenWorldCoffer
{
    std::string                 id;
    std::string                 name;
    std::uint32_t               zoneId         = 0;
    std::uint32_t               keyItemId      = 0;
    std::uint32_t               respawnSeconds = 0;
    std::vector<CofferPosition> positions;
    std::vector<CofferLoot>     loot;
    std::uint32_t               gilMin = 0;
    std::uint32_t               gilMax = 0;
};

// Throws std::runtime_error when a coffer entry or its derived data is invalid.
void RequireCofferEntry(bool valid);

[[nodiscard]] std::vector<OpenWorldCoffer> ParseOpenWorldCoffers(
    std::string_view text, std::span<const MapLuaItemEntry> items);
[[nodiscard]] std::vector<OpenWorldCoffer> LoadOpenWorldCoffers(
    std::span<const MapLuaItemEntry> items,
    const std::filesystem::path&     path = "data/open_world_coffers.yaml");

} // namespace bahamut::map::data
