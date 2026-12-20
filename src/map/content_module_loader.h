#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace bahamut::lua
{

class LuaHost;

}

namespace bahamut::map
{

struct ContentModuleLoadOutcome
{
    std::vector<std::string> loaded;
    std::vector<std::string> dataOnly;
    std::vector<std::string> failed; // "name: message"
};

// Runs init.lua; SQL/C++-only modules are dataOnly and empty or failed modules are failed.
[[nodiscard]] ContentModuleLoadOutcome LoadEnabledContentModules(
    lua::LuaHost&                   host,
    const std::filesystem::path&    modulesRoot,
    const std::vector<std::string>& enabledModuleNames);

// Loads the sibling modules tree and reports failures to the startup owner.
[[nodiscard]] ContentModuleLoadOutcome LoadMapContentModules(
    lua::LuaHost&                host,
    const std::filesystem::path& scriptsRoot);

} // namespace bahamut::map
