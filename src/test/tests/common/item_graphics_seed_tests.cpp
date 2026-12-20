#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <string>
#include <tuple>

namespace
{

using Graphic = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;

std::map<std::uint32_t, Graphic> ReadGraphicRows(const char* path, const std::regex& pattern)
{
    std::ifstream input(path);
    REQUIRE(input.is_open());
    const std::string                sql{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    std::map<std::uint32_t, Graphic> rows;
    for (std::sregex_iterator it(sql.begin(), sql.end(), pattern), end; it != end; ++it)
    {
        rows[static_cast<std::uint32_t>(std::stoul((*it)[1].str()))] = {
            static_cast<std::uint32_t>(std::stoul((*it)[2].str())),
            static_cast<std::uint32_t>(std::stoul((*it)[3].str())),
            static_cast<std::uint32_t>(std::stoul((*it)[4].str()))
        };
    }
    return rows;
}

} // namespace

// Pugilist weapons draw both fists from one item; with an empty off-hand the
// client plays no animation (T-pose). Retail pairs main-hand weapon 56/58/62
// with off-hand 57/59/63 at the same equipment and variant
// (xivl-client-data:derived/actor_appearance_census.csv). Models with no retail
// off-hand witness reuse the main-hand model, as the starting weapon does.
TEST_CASE("Pugilist weapons carry a paired off-hand graphic", "[common][item-graphics-seed]")
{
    const std::regex mainPattern(R"sql(VALUES \((\d+), (\d+), (\d+), (\d+), \d+, (?:\d+|NULL), (?:\d+|NULL), (?:\d+|NULL)\);)sql");
    const std::regex extraPattern(R"sql(VALUES \((\d+), \d+, \d+, \d+, \d+, (\d+), (\d+), (\d+)\);)sql");
    const auto       main  = ReadGraphicRows("sql/item_graphics.sql", mainPattern);
    const auto       extra = ReadGraphicRows("sql/item_graphics.sql", extraPattern);

    std::size_t checked = 0;
    for (const auto& [itemId, graphic] : main)
    {
        if (itemId <= 4020000U || itemId >= 4030000U)
        {
            continue;
        }
        INFO("pugilist weapon " << itemId);
        const auto found = extra.find(itemId);
        REQUIRE(found != extra.end());
        const auto [weaponId, equipmentId, variantId]    = graphic;
        const auto [offWeapon, offEquipment, offVariant] = found->second;
        const bool paired                                = itemId != 4020001U && (weaponId == 56U || weaponId == 58U || weaponId == 62U);
        REQUIRE(offWeapon == (paired ? weaponId + 1U : weaponId));
        REQUIRE(offEquipment == equipmentId);
        REQUIRE(offVariant == variantId);
        ++checked;
    }
    REQUIRE(checked > 50U);
}
