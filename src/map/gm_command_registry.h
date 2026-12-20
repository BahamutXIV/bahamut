#pragma once

#include "lua/lua_host.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// A module command's scriptPath starts with this prefix, names its module and
// is not resolver-relative: the script resolver reaches only the scripts tree.
inline constexpr std::string_view kModuleGmCommandScriptPrefix = "modules/";

[[nodiscard]] bool IsModuleGmCommandScript(std::string_view scriptPath);

// The onTrigger of a module command the registry loaded; nil when it holds none.
[[nodiscard]] sol::function FindModuleGmCommandTrigger(bahamut::lua::LuaHost& host, std::string_view scriptPath);

struct GmCommandEntry
{
    std::string   name;       // lowercase file stem, dispatch key
    std::string   scriptPath; // resolver-relative, e.g. "commands/gm/mycmd"; modules/<module>/commands/gm/<name> for a module
    std::uint16_t permission = 0U;
    std::string   parameters; // specifier string, may be empty
};

struct GmCommandRegistryLoadResult
{
    bool        succeeded = false;
    std::string error;                            // first fail-fast validation error
    std::size_t skippedWithoutCmdpropsCount = 0U; // modules without cmdprops
};

// Admits GM modules with cmdprops permission, parameters, and onTrigger.
// Core scripts load first; then each module the manifest lists adds its
// commands/gm directory under the same rules, and a duplicate name fails the load.
class GmCommandRegistry
{
public:
    [[nodiscard]] GmCommandRegistryLoadResult LoadFromScriptsRoot(bahamut::lua::LuaHost& host);

    // Names are stored and matched in lowercase.
    [[nodiscard]] const GmCommandEntry* Find(std::string_view name) const;

    // Returns permitted entries sorted by name.
    [[nodiscard]] std::vector<const GmCommandEntry*> EntriesAtOrBelow(std::uint16_t gmLevel) const;

    [[nodiscard]] std::size_t Size() const;

private:
    // Scans one commands/gm directory. A non-empty moduleName marks a module's.
    [[nodiscard]] bool LoadDirectory(
        bahamut::lua::LuaHost&       host,
        const std::filesystem::path& directory,
        std::string_view             moduleName,
        GmCommandRegistryLoadResult& result);

    std::map<std::string, GmCommandEntry> entries_;
};

} // namespace bahamut::map
