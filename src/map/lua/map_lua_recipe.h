#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace bahamut::map
{

// One synthesis recipe row exposed to Lua.
struct MapLuaRecipeEntry
{
    std::uint32_t                id               = 0;
    std::uint32_t                resultItemId     = 0;
    std::uint32_t                resultQuantity   = 0;
    std::uint32_t                crystalId1       = 0;
    std::uint32_t                crystalQuantity1 = 0;
    std::uint32_t                crystalId2       = 0;
    std::uint32_t                crystalQuantity2 = 0;
    std::array<std::uint32_t, 8> materials{};
    std::string                  job;
    std::uint8_t                 level = 0;
};

} // namespace bahamut::map
