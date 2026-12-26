#include "recipes.h"

#include "utils/result_set_columns.h"

#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<std::uint32_t> readUInt32(const db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    return rset.Get<std::uint32_t>(key);
}

[[nodiscard]] std::optional<std::uint32_t> readNonNegativeInt32(const db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const std::int64_t wide = rset.Get<std::int64_t>(key);
    if (wide < 0 || wide > std::numeric_limits<std::int32_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(wide);
}

// Catalog rows 1..5384 store a ten-rank band (1..6) in `level`; only the
// quest recipes 5385..5389 keep a literal rank (20, 21, 36). A band uses
// `recipe_rank` when it is one of the band's ten ranks, else the first of
// them, so band 2 without a rank is 11.
constexpr std::uint8_t kLastStoredRankBand = 6;

[[nodiscard]] std::uint8_t effectiveRecipeRank(std::uint8_t storedLevel, std::optional<std::int64_t> exactRank)
{
    if (storedLevel < 1 || storedLevel > kLastStoredRankBand)
    {
        return storedLevel;
    }
    const std::int64_t first = (storedLevel - 1) * 10 + 1;
    const std::int64_t last  = storedLevel * 10;
    const bool         exact = exactRank.has_value() && *exactRank >= first && *exactRank <= last;
    return static_cast<std::uint8_t>(exact ? *exactRank : first);
}

[[nodiscard]] std::optional<MapLuaRecipeEntry> makeRecipeEntry(const db::ResultSet& rset)
{
    std::optional<std::uint32_t> id               = readUInt32(rset, "id");
    std::optional<std::uint32_t> resultItemId     = readUInt32(rset, "crafted_item");
    std::optional<std::uint32_t> resultQuantity   = readNonNegativeInt32(rset, "crafted_quantity");
    std::optional<std::uint32_t> crystalId1       = readUInt32(rset, "crystal0_id");
    std::optional<std::uint32_t> crystalQuantity1 = readNonNegativeInt32(rset, "crystal0_quantity");
    std::optional<std::uint32_t> crystalId2       = readUInt32(rset, "crystal1_id");
    std::optional<std::uint32_t> crystalQuantity2 = readNonNegativeInt32(rset, "crystal1_quantity");

    if (!id.has_value() || !resultItemId.has_value() || !resultQuantity.has_value() ||
        !crystalId1.has_value() || !crystalQuantity1.has_value() || !crystalId2.has_value() ||
        !crystalQuantity2.has_value())
    {
        return std::nullopt;
    }

    MapLuaRecipeEntry entry;
    entry.id               = *id;
    entry.resultItemId     = *resultItemId;
    entry.resultQuantity   = *resultQuantity;
    entry.crystalId1       = *crystalId1;
    entry.crystalQuantity1 = *crystalQuantity1;
    entry.crystalId2       = *crystalId2;
    entry.crystalQuantity2 = *crystalQuantity2;

    static constexpr std::array<std::string_view, 8> kMaterialColumns = {
        "material0", "material1", "material2", "material3", "material4", "material5", "material6", "material7"
    };
    for (std::size_t slot = 0; slot < kMaterialColumns.size(); ++slot)
    {
        std::optional<std::uint32_t> material = readUInt32(rset, std::string(kMaterialColumns[slot]));
        if (!material.has_value())
        {
            return std::nullopt;
        }
        entry.materials[slot] = *material;
    }

    if (HasColumn(rset, "job") && !rset.IsNull("job"))
    {
        entry.job = rset.Get<std::string>("job");
    }
    if (HasColumn(rset, "level") && !rset.IsNull("level"))
    {
        const std::int64_t          level = rset.Get<std::int64_t>("level");
        std::optional<std::int64_t> exactRank;
        if (HasColumn(rset, "recipe_rank") && !rset.IsNull("recipe_rank"))
        {
            exactRank = rset.Get<std::int64_t>("recipe_rank");
        }
        entry.level = effectiveRecipeRank(
            static_cast<std::uint8_t>(std::clamp<std::int64_t>(level, 0, std::numeric_limits<std::uint8_t>::max())),
            exactRank);
    }

    return entry;
}

} // namespace

bool RecipesResult::Succeeded() const
{
    return error == RecipesError::None && dbStatus.Succeeded();
}

RecipesResult QueryRecipes::GetRecipes()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetRecipesSql));
    if (rset == nullptr)
    {
        return { RecipesError::QueryFailed, { db::DbError::QueryFailed, "recipe query failed" }, {} };
    }

    RecipesResult result;
    for (std::size_t rowIndex = 0; rset->Next(); ++rowIndex)
    {
        std::optional<MapLuaRecipeEntry> entry = makeRecipeEntry(*rset);
        if (!entry.has_value())
        {
            return {
                RecipesError::InvalidRow,
                { db::DbError::QueryFailed,
                  "recipe query returned an invalid row (index " + std::to_string(rowIndex) + ")" },
                {}
            };
        }

        result.entries.push_back(std::move(*entry));
    }

    return result;
}

} // namespace bahamut::map
