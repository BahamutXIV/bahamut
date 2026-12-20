#include "harness/require.h"
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <iostream>
#include <string_view>
#include <vector>

#include <sol/sol.hpp>

namespace
{

std::filesystem::path ScriptsRoot()
{
    return std::filesystem::current_path() / "scripts";
}

TEST_CASE("Smoke load parses every Lua script without syntax errors", "[common][lua-smoke-load]")
{
    const std::filesystem::path root = ScriptsRoot();
    {
        INFO("smoke-load: scripts/ not found at " << root);
        REQUIRE(std::filesystem::is_directory(root));
    }

    sol::state state;
    state.open_libraries(
        sol::lib::base,
        sol::lib::string,
        sol::lib::table,
        sol::lib::math,
        sol::lib::package);

    std::vector<std::filesystem::path> failures;
    std::size_t                        loaded = 0;

    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(root))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".lua")
        {
            continue;
        }

        sol::load_result parsed = state.load_file(entry.path().string());
        if (!parsed.valid())
        {
            sol::error err = parsed;
            std::cerr << "smoke-load parse failed: "
                      << entry.path().generic_string()
                      << ": " << err.what() << '\n';
            failures.push_back(entry.path());
            continue;
        }
        ++loaded;
    }

    std::cerr << "smoke-load: parsed " << loaded
              << " files, " << failures.size() << " failed\n";

    BAHAMUT_REQUIRE(failures.empty(), "All Lua scripts should parse without syntax errors");
}

} // namespace
