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

std::map<std::uint32_t, Graphic> ReadBowRows(const char* path, const std::regex& pattern)
{
    std::ifstream input(path);
    REQUIRE(input.is_open());
    const std::string                sql{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    std::map<std::uint32_t, Graphic> rows;
    for (std::sregex_iterator it(sql.begin(), sql.end(), pattern), end; it != end; ++it)
    {
        const auto itemId = static_cast<std::uint32_t>(std::stoul((*it)[1].str()));
        if (itemId < 4070001U || itemId >= 4080000U)
        {
            continue;
        }
        rows[itemId] = {
            static_cast<std::uint32_t>(std::stoul((*it)[2].str())),
            static_cast<std::uint32_t>(std::stoul((*it)[3].str())),
            static_cast<std::uint32_t>(std::stoul((*it)[4].str()))
        };
    }
    return rows;
}

} // namespace

// Retail bow holders carry quiver 226/1 whatever the bow variant, most often
// variant 10; the one model-203 holder carries 226/4/1
// (xivl-client-data:derived/actor_appearance_census.csv). No retail source maps
// a quiver per bow item, so the variant is a server choice; the starting bow
// keeps its 226/1/0 row.
TEST_CASE("Every bow carries a quiver", "[common][bow-quiver-seed]")
{
    const std::regex mainPattern(R"sql(VALUES \((\d+), (\d+), (\d+), (\d+), \d+, (?:\d+|NULL), (?:\d+|NULL), (?:\d+|NULL)\);)sql");
    const std::regex extraPattern(R"sql(VALUES \((\d+), \d+, \d+, \d+, \d+, (\d+), (\d+), (\d+)\);)sql");
    const auto       bows    = ReadBowRows("sql/item_graphics.sql", mainPattern);
    const auto       quivers = ReadBowRows("sql/item_graphics.sql", extraPattern);

    REQUIRE(bows.size() > 50U);
    for (const auto& [itemId, graphic] : bows)
    {
        INFO("bow " << itemId);
        const auto found = quivers.find(itemId);
        REQUIRE(found != quivers.end());
        const Graphic expected = itemId == 4070001U             ? Graphic{ 226U, 1U, 0U }
                                 : std::get<0>(graphic) == 203U ? Graphic{ 226U, 4U, 1U }
                                                                : Graphic{ 226U, 1U, 10U };
        REQUIRE(found->second == expected);
    }
}
