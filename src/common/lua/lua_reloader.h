#pragma once

#include "lua/lua_filewatcher.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace bahamut::lua
{

class LuaHost;
class LuaCache;

enum class LuaReloadAction
{
    Skipped,
    Reloaded,
    Cleared,
    Failed
};

struct LuaReloadResult
{
    LuaReloadAction action = LuaReloadAction::Skipped;
    std::string     sourcePath;
    std::string     detail;
};

// Reloads settings, modules, and scripts through their owning transactions.
// Removed files clear registrations without execution, and commands reload lazily.
// Module registrations publish only after successful execution.
// Only module folders listed in a module manifest when the reloader is created may reload.
class LuaReloader
{
public:
    // Cache and settings callback are optional.
    LuaReloader(
        LuaHost&              host,
        std::filesystem::path scriptsRoot,
        LuaCache*             cache              = nullptr,
        std::function<void()> onSettingsReloaded = nullptr);

    [[nodiscard]] LuaReloadResult ReloadFile(const FileChangeEvent& event);

private:
    LuaHost&              host_;
    std::filesystem::path scriptsRoot_;
    std::filesystem::path repoRoot_;
    LuaCache*             cache_;
    std::function<void()> onSettingsReloaded_;

    std::vector<std::string> listedModules_;
};

} // namespace bahamut::lua
