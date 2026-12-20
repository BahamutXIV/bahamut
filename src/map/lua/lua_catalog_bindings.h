#pragma once

#include "lua/lua_host.h"

#include "map_lua_guildleve_data.h"
#include "map_lua_item_data.h"
#include "map_lua_recipe.h"

#include <vector>

namespace bahamut::map
{

// Lookup functions over the loaded item, Guildleve and recipe catalogs.
[[nodiscard]] lua::LuaCallbackTableFunction MakeGetItemDataFunction(
    const std::vector<MapLuaItemEntry>& entries);

[[nodiscard]] lua::LuaCallbackTableFunction MakeGetGuildleveDataFunction(
    const std::vector<MapLuaGuildleveEntry>& entries);

[[nodiscard]] lua::LuaCallbackTableFunction MakeRecipeResolverFunction(
    const std::vector<MapLuaRecipeEntry>& entries);

// Publish the shop lookup globals from the startup shop factory. With publish
// false they only validate it. Has*Stock reports whether stock data is present.
bool HasShopStock(lua::LuaHost& host);

lua::LuaHostStatus PrepareShopStock(lua::LuaHost& host, bool required, bool publish);

bool HasGcSealShopStock(lua::LuaHost& host);

lua::LuaHostStatus PrepareGcSealShopStock(lua::LuaHost& host, bool required, bool publish);

} // namespace bahamut::map
