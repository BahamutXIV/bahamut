#include <catch2/catch_test_macros.hpp>
#include <sol/sol.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "gm_command_registry.h"
#include "harness/require.h"
#include "lua/lua_host.h"

namespace
{

std::filesystem::path GoodScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "gm_dispatch";
}

std::filesystem::path BadScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "gm_dispatch_bad";
}

std::filesystem::path Bad2ScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "gm_dispatch_bad2";
}

std::filesystem::path ModuleScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "gm_module" / "scripts";
}

std::filesystem::path ModuleDuplicateScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "gm_module_dup" / "scripts";
}

std::filesystem::path EmptyScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "gm_dispatch_missing";
}

TEST_CASE("GM command registry admits modules that declare cmdprops", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(GoodScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(result.succeeded, "gm registry load should succeed for good fixtures");

    const bahamut::map::GmCommandEntry* goodEntry   = registry.Find("good_cmd");
    const bahamut::map::GmCommandEntry* secondEntry = registry.Find("second_cmd");

    BAHAMUT_REQUIRE(registry.Size() == 6, "gm registry should admit six cmdprops modules");
    BAHAMUT_REQUIRE(result.skippedWithoutCmdpropsCount == 1, "gm registry should skip exactly one legacy module");
    BAHAMUT_REQUIRE(goodEntry != nullptr, "gm registry should find good_cmd");
    BAHAMUT_REQUIRE((goodEntry != nullptr && goodEntry->scriptPath == "commands/gm/good_cmd"), "gm registry should record resolver-relative script path");
    BAHAMUT_REQUIRE((goodEntry != nullptr && goodEntry->permission == 2), "gm registry should record good_cmd permission");
    BAHAMUT_REQUIRE((goodEntry != nullptr && goodEntry->parameters == "is"), "gm registry should record good_cmd parameters");
    BAHAMUT_REQUIRE(secondEntry != nullptr, "gm registry should find second_cmd");
    BAHAMUT_REQUIRE((secondEntry != nullptr && secondEntry->permission == 5), "gm registry should record second_cmd permission");
    BAHAMUT_REQUIRE((secondEntry != nullptr && secondEntry->parameters.empty()), "gm registry should record second_cmd empty parameters");
}

TEST_CASE("Every project GM command declares cmdprops", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(std::filesystem::current_path() / "scripts");
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(result.succeeded, "gm registry load should succeed for the project commands");
    BAHAMUT_REQUIRE(result.skippedWithoutCmdpropsCount == 0, "every project command file should declare cmdprops");
    BAHAMUT_REQUIRE(registry.Size() > 0, "gm registry should admit the project commands");
}

TEST_CASE("GM command registry skips a legacy module without failing", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(GoodScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(result.succeeded, "gm registry load should not fail on legacy module");
    BAHAMUT_REQUIRE(result.skippedWithoutCmdpropsCount == 1, "gm registry should count the legacy module as skipped");
    BAHAMUT_REQUIRE(registry.Find("legacy_cmd") == nullptr, "gm registry should not admit the legacy module");
}

TEST_CASE("GM command registry find is case-insensitive", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost           host(GoodScriptsRoot());
    bahamut::map::GmCommandRegistry registry;
    std::ignore = registry.LoadFromScriptsRoot(host);

    const bahamut::map::GmCommandEntry* upper = registry.Find("GOOD_CMD");
    const bahamut::map::GmCommandEntry* mixed = registry.Find("Good_Cmd");

    BAHAMUT_REQUIRE(upper != nullptr, "gm registry Find should be case-insensitive for uppercase");
    BAHAMUT_REQUIRE(mixed != nullptr, "gm registry Find should be case-insensitive for mixed case");
    BAHAMUT_REQUIRE((upper != nullptr && upper->name == "good_cmd"), "gm registry should store the dispatch key lowercase");
}

TEST_CASE("GM command registry filters entries by level and sorts them by name", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost           host(GoodScriptsRoot());
    bahamut::map::GmCommandRegistry registry;
    std::ignore = registry.LoadFromScriptsRoot(host);

    const std::vector<const bahamut::map::GmCommandEntry*> atZero  = registry.EntriesAtOrBelow(0);
    const std::vector<const bahamut::map::GmCommandEntry*> atThree = registry.EntriesAtOrBelow(3);
    const std::vector<const bahamut::map::GmCommandEntry*> atFive  = registry.EntriesAtOrBelow(5);

    BAHAMUT_REQUIRE(atZero.size() == 2, "gm registry should include only the permission-0 entries at level 0");
    BAHAMUT_REQUIRE(atThree.size() == 5, "gm registry should include permission-0 and permission-2 entries at level 3");
    BAHAMUT_REQUIRE(atFive.size() == 6, "gm registry should include all six entries at level 5");
    BAHAMUT_REQUIRE(atFive[0]->name < atFive[1]->name, "gm registry entries should be sorted by name");
}

TEST_CASE("GM command registry load fails fast on bad cmdprops and names the file", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(BadScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(!result.succeeded, "gm registry load should fail on bad cmdprops");
    BAHAMUT_REQUIRE(result.error.find("bad_cmd.lua") != std::string::npos, "gm registry fail-fast error should name the offending file");
}

TEST_CASE("GM command registry load fails fast on a negative permission", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(Bad2ScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(!result.succeeded, "gm registry load should fail on negative permission");
    BAHAMUT_REQUIRE(result.error.find("negative_cmd.lua") != std::string::npos, "gm registry fail-fast error should name the offending file");
}

TEST_CASE("GM command registry load of a missing directory succeeds empty", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(EmptyScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(result.succeeded, "gm registry load should succeed when commands/gm is missing");
    BAHAMUT_REQUIRE(registry.Size() == 0, "gm registry should have zero entries when commands/gm is missing");
}

TEST_CASE("GM command registry loads a listed module's commands after core", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(ModuleScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(result.succeeded, "gm registry load should succeed with a listed module");

    const bahamut::map::GmCommandEntry* coreEntry   = registry.Find("core_cmd");
    const bahamut::map::GmCommandEntry* moduleEntry = registry.Find("alpha_cmd");

    BAHAMUT_REQUIRE(coreEntry != nullptr, "gm registry should still load the core command");
    BAHAMUT_REQUIRE((coreEntry != nullptr && !bahamut::map::IsModuleGmCommandScript(coreEntry->scriptPath)), "a core command is not a module command");
    BAHAMUT_REQUIRE(moduleEntry != nullptr, "gm registry should load the listed module's command");
    BAHAMUT_REQUIRE((moduleEntry != nullptr && moduleEntry->scriptPath == "modules/alpha/commands/gm/alpha_cmd"), "gm registry should record the module-qualified script path");
    BAHAMUT_REQUIRE((moduleEntry != nullptr && moduleEntry->permission == 3 && moduleEntry->parameters == "s"), "gm registry should record the module command's cmdprops");
    BAHAMUT_REQUIRE(
        (moduleEntry != nullptr && bahamut::map::FindModuleGmCommandTrigger(host, moduleEntry->scriptPath).valid()),
        "gm registry should keep the module command's onTrigger reachable");
}

TEST_CASE("GM command registry ignores an unlisted module", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(ModuleScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(result.succeeded, "gm registry load should succeed with an unlisted module present");
    BAHAMUT_REQUIRE(registry.Find("beta_cmd") == nullptr, "gm registry should not load an unlisted module's command");
    BAHAMUT_REQUIRE(registry.Size() == 2, "gm registry should hold only the core and the listed module command");
}

TEST_CASE("GM command registry load fails on a module command that repeats a core name", "[map][gm-command-registry]")
{
    bahamut::lua::LuaHost                     host(ModuleDuplicateScriptsRoot());
    bahamut::map::GmCommandRegistry           registry;
    bahamut::map::GmCommandRegistryLoadResult result = registry.LoadFromScriptsRoot(host);

    BAHAMUT_REQUIRE(!result.succeeded, "gm registry load should fail on a duplicate command name");
    BAHAMUT_REQUIRE(result.error.find("duplicate gm command name 'dup_cmd'") != std::string::npos, "gm registry error should name the duplicate command");
}

TEST_CASE("Core scripts own no trust command and never reach for the trust module", "[map][gm-command-registry]")
{
    namespace fs = std::filesystem;

    const fs::path scriptsRoot = fs::current_path() / "scripts";
    BAHAMUT_REQUIRE(fs::exists(scriptsRoot / "commands" / "gm"), "the test runs from the repository root");
    BAHAMUT_REQUIRE(!fs::exists(scriptsRoot / "commands" / "gm" / "trust.lua"),
                    "the !trust command belongs to modules/trust, and a core file of that name stops the map service when the module is listed");

    std::vector<std::string> offenders;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(scriptsRoot))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".lua")
        {
            continue;
        }

        std::ifstream      in(entry.path(), std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        if (text.str().find("bahamut.trust") != std::string::npos)
        {
            offenders.push_back(entry.path().string());
        }
    }

    BAHAMUT_REQUIRE(offenders.empty(), "core Lua must not reference bahamut.trust, which only the trust module defines");
}

} // namespace
