#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "lua/recipes.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kRecipeColumns = {
    "id", "crafted_item", "crafted_quantity", "crystal0_id", "crystal0_quantity", "crystal1_id", "crystal1_quantity", "material0", "material1", "material2", "material3", "material4", "material5", "material6", "material7"
};

Row MakeRecipeRow(
    std::uint32_t                       id,
    std::uint32_t                       craftedItem,
    std::uint32_t                       craftedQuantity,
    std::uint32_t                       crystal0Id,
    std::uint32_t                       crystal0Quantity,
    std::uint32_t                       crystal1Id,
    std::uint32_t                       crystal1Quantity,
    const std::array<std::uint32_t, 8>& materials)
{
    Row row{
        static_cast<std::int64_t>(id),
        static_cast<std::int64_t>(craftedItem),
        static_cast<std::int64_t>(craftedQuantity),
        static_cast<std::int64_t>(crystal0Id),
        static_cast<std::int64_t>(crystal0Quantity),
        static_cast<std::int64_t>(crystal1Id),
        static_cast<std::int64_t>(crystal1Quantity),
    };
    for (std::uint32_t material : materials)
    {
        row.push_back(static_cast<std::int64_t>(material));
    }
    return row;
}

TEST_CASE("Recipes query loads the recipe columns", "[map][recipes]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        kRecipeColumns,
        { MakeRecipeRow(1, 10008504, 12, 1000005, 1, 0, 0, { 10008002, 0, 0, 0, 0, 0, 0, 0 }),
          MakeRecipeRow(2, 8081404, 1, 1000005, 1, 1000004, 1, { 10008203, 10009216, 0, 0, 0, 0, 0, 0 }) });

    bahamut::map::QueryRecipes  query;
    bahamut::map::RecipesResult result = query.GetRecipes();

    const bool queried = fake.db.calls.size() == 1 &&
                         fake.db.calls[0].query.find("FROM recipe") != std::string::npos;

    BAHAMUT_REQUIRE(result.Succeeded(), "recipe load should succeed");
    BAHAMUT_REQUIRE(queried, "recipe load should query recipe once");
    BAHAMUT_REQUIRE(result.entries.size() == 2, "recipe load should keep both rows");
    BAHAMUT_REQUIRE((result.entries[0].id == 1 && result.entries[0].resultItemId == 10008504 && result.entries[0].resultQuantity == 12 && result.entries[0].crystalId1 == 1000005 && result.entries[0].crystalQuantity1 == 1 && result.entries[0].crystalId2 == 0 && result.entries[0].crystalQuantity2 == 0 && result.entries[0].materials[0] == 10008002), "recipe load should map the first row's columns");
    BAHAMUT_REQUIRE((result.entries[1].crystalId2 == 1000004 && result.entries[1].crystalQuantity2 == 1 && result.entries[1].materials[0] == 10008203 && result.entries[1].materials[1] == 10009216), "recipe load should map the second row's crystal2/materials columns");
}

TEST_CASE("Recipes query takes an exact rank only inside the stored band", "[map][recipes]")
{
    struct Sample
    {
        std::int64_t level;
        Cell         exactRank;
        std::uint8_t expected;
    };

    const std::vector<Sample> samples = {
        { 3, std::int64_t{ 30 }, std::uint8_t{ 30 } },
        { 3, std::int64_t{ 21 }, std::uint8_t{ 21 } },
        { 3, std::int64_t{ 25 }, std::uint8_t{ 25 } },
        { 3, Cell{}, std::uint8_t{ 21 } },
        { 3, std::int64_t{ 0 }, std::uint8_t{ 21 } },
        { 3, std::int64_t{ 20 }, std::uint8_t{ 21 } },
        { 3, std::int64_t{ 31 }, std::uint8_t{ 21 } },
        { 3, std::int64_t{ 281 }, std::uint8_t{ 21 } },
        { 21, std::int64_t{ 25 }, std::uint8_t{ 21 } },
    };

    std::vector<std::string> columns = kRecipeColumns;
    columns.insert(columns.end(), { "level", "recipe_rank" });
    std::vector<Row> rows;
    for (const Sample& sample : samples)
    {
        Row row = MakeRecipeRow(static_cast<std::uint32_t>(rows.size() + 1U), 10008504, 1, 1000005, 1, 0, 0, { 10008002, 0, 0, 0, 0, 0, 0, 0 });
        row.push_back(sample.level);
        row.push_back(sample.exactRank);
        rows.push_back(std::move(row));
    }

    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(columns, rows);
    bahamut::map::QueryRecipes  query;
    bahamut::map::RecipesResult result = query.GetRecipes();

    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == samples.size()), "recipe load should keep every rank sample");
    for (std::size_t index = 0; index < samples.size(); ++index)
    {
        INFO("sample " << index);
        CHECK(result.entries[index].level == samples[index].expected);
    }
}

TEST_CASE("Recipes query without the exact rank column uses the band start", "[map][recipes]")
{
    std::vector<std::string> columns = kRecipeColumns;
    columns.emplace_back("level");
    Row row = MakeRecipeRow(1, 10008504, 1, 1000005, 1, 0, 0, { 10008002, 0, 0, 0, 0, 0, 0, 0 });
    row.push_back(std::int64_t{ 3 });

    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(columns, { row });
    bahamut::map::QueryRecipes  query;
    bahamut::map::RecipesResult result = query.GetRecipes();

    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 1), "recipe load should accept the older shape");
    CHECK(result.entries[0].level == 21U);
}

TEST_CASE("Recipes query reports a query failure", "[map][recipes]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    bahamut::map::QueryRecipes  query;
    bahamut::map::RecipesResult result = query.GetRecipes();

    BAHAMUT_REQUIRE(!result.Succeeded(), "recipe query failure should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RecipesError::QueryFailed, "recipe query failure should report QueryFailed");
}

TEST_CASE("Recipes query rejects an invalid row", "[map][recipes]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeRecipeRow(1, 10008504, 12, 1000005, 1, 0, 0, { 10008002, 0, 0, 0, 0, 0, 0, 0 });
    row[1]                 = Cell{};
    fake.db.enqueueSelect(kRecipeColumns, { row });

    bahamut::map::QueryRecipes  query;
    bahamut::map::RecipesResult result = query.GetRecipes();

    BAHAMUT_REQUIRE(!result.Succeeded(), "recipe invalid row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RecipesError::InvalidRow, "recipe invalid row should report InvalidRow");
}

[[nodiscard]] bahamut::map::MapLuaRecipeEntry MakeCatalogEntry(
    std::uint32_t                       id,
    std::uint32_t                       resultItemId,
    const std::array<std::uint32_t, 8>& materials)
{
    bahamut::map::MapLuaRecipeEntry entry;
    entry.id           = id;
    entry.resultItemId = resultItemId;
    entry.materials    = materials;
    return entry;
}

TEST_CASE("Recipe catalog by id finds known ids and misses unknown ones", "[map][recipes]")
{
    std::vector<bahamut::map::MapLuaRecipeEntry> entries = {
        MakeCatalogEntry(1, 10008504, { 10008002, 0, 0, 0, 0, 0, 0, 0 }),
        MakeCatalogEntry(2, 8081404, { 10008203, 10009216, 0, 0, 0, 0, 0, 0 })
    };
    bahamut::map::RecipeCatalog catalog(entries);

    const bahamut::map::MapLuaRecipeEntry* hit  = catalog.ById(2);
    const bahamut::map::MapLuaRecipeEntry* miss = catalog.ById(999);
    const bahamut::map::MapLuaRecipeEntry* zero = catalog.ById(0);

    BAHAMUT_REQUIRE((hit != nullptr && hit->resultItemId == 8081404), "ById should find id 2");
    BAHAMUT_REQUIRE(miss == nullptr, "ById should miss an unknown id");
    BAHAMUT_REQUIRE(zero == nullptr, "ById(0) is the reserved no-recipe sentinel");
    BAHAMUT_REQUIRE(catalog.Count() == 2, "Count should report the loaded row count");
}

TEST_CASE("Recipe catalog by result item returns the smallest matching id", "[map][recipes]")
{
    std::vector<bahamut::map::MapLuaRecipeEntry> entries = {
        MakeCatalogEntry(1, 10008203, { 10008003, 0, 0, 0, 0, 0, 0, 0 }),
        MakeCatalogEntry(2, 10008203, { 10008003, 10008003, 10008003, 0, 0, 0, 0, 0 })
    };
    bahamut::map::RecipeCatalog catalog(entries);

    const bahamut::map::MapLuaRecipeEntry* found = catalog.ByResultItem(10008203);
    const bahamut::map::MapLuaRecipeEntry* miss  = catalog.ByResultItem(999);

    BAHAMUT_REQUIRE((found != nullptr && found->id == 1), "ByResultItem should return the smallest id");
    BAHAMUT_REQUIRE(miss == nullptr, "ByResultItem should miss an unknown item id");
}

TEST_CASE("Recipe catalog by materials matches an exact fingerprint in ascending id order", "[map][recipes]")
{
    std::vector<bahamut::map::MapLuaRecipeEntry> entries = {
        MakeCatalogEntry(1, 10302124, { 10008205, 10009215, 0, 0, 0, 0, 0, 0 }),
        MakeCatalogEntry(2, 10302122, { 10009215, 10008205, 0, 0, 0, 0, 0, 0 }),
        MakeCatalogEntry(3, 10302120, { 10008205, 10009215, 0, 0, 0, 0, 0, 0 })
    };
    bahamut::map::RecipeCatalog catalog(entries);

    const std::vector<const bahamut::map::MapLuaRecipeEntry*> matches =
        catalog.ByMaterials({ 10008205, 10009215, 0, 0, 0, 0, 0, 0 });
    const std::vector<const bahamut::map::MapLuaRecipeEntry*> noMatches =
        catalog.ByMaterials({ 1, 2, 3, 4, 5, 6, 7, 8 });

    BAHAMUT_REQUIRE(matches.size() == 2, "ByMaterials should group same-order fingerprints");
    BAHAMUT_REQUIRE((matches[0]->id == 1 && matches[1]->id == 3), "ByMaterials should preserve ascending id order");
    BAHAMUT_REQUIRE(noMatches.empty(), "ByMaterials should miss an unknown fingerprint");
}

} // namespace
