#pragma once

#include "db/database.h"
#include "map_lua_recipe.h"

#include <array>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetRecipesSql =
    "SELECT id, crafted_item, crafted_quantity, crystal0_id, crystal0_quantity, "
    "crystal1_id, crystal1_quantity, material0, material1, material2, material3, "
    "material4, material5, material6, material7, job, level, recipe_rank "
    "FROM recipe "
    "ORDER BY id";

enum class RecipesError
{
    None,
    QueryFailed,
    InvalidRow
};

struct RecipesResult
{
    RecipesError                   error = RecipesError::None;
    db::DbStatus                   dbStatus;
    std::vector<MapLuaRecipeEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

class QueryRecipes
{
public:
    [[nodiscard]] RecipesResult GetRecipes();
};

class RecipeCatalog
{
public:
    explicit RecipeCatalog(std::vector<MapLuaRecipeEntry> entries)
    : entries_(std::move(entries))
    {
    }

    [[nodiscard]] std::size_t Count() const
    {
        return entries_.size();
    }

    [[nodiscard]] const std::vector<MapLuaRecipeEntry>& Entries() const
    {
        return entries_;
    }

    // id 0 is the reserved "no recipe" sentinel and always misses.
    [[nodiscard]] const MapLuaRecipeEntry* ById(std::uint32_t id) const
    {
        if (id == 0)
        {
            return nullptr;
        }

        for (const MapLuaRecipeEntry& entry : entries_)
        {
            if (entry.id == id)
            {
                return &entry;
            }
        }

        return nullptr;
    }

    // Entries are ordered by id, so the first result-item match wins.
    [[nodiscard]] const MapLuaRecipeEntry* ByResultItem(std::uint32_t itemId) const
    {
        for (const MapLuaRecipeEntry& entry : entries_)
        {
            if (entry.resultItemId == itemId)
            {
                return &entry;
            }
        }

        return nullptr;
    }

    // Exact ordered eight-slot match; missing slots are zero.
    [[nodiscard]] std::vector<const MapLuaRecipeEntry*> ByMaterials(
        const std::array<std::uint32_t, 8>& materials) const
    {
        std::vector<const MapLuaRecipeEntry*> matches;
        for (const MapLuaRecipeEntry& entry : entries_)
        {
            if (entry.materials == materials)
            {
                matches.push_back(&entry);
            }
        }

        return matches;
    }

private:
    std::vector<MapLuaRecipeEntry> entries_;
};

} // namespace bahamut::map
