#include "content_module_loader.h"

#include "log/log.h"
#include "lua/lua_host.h"
#include "lua/module_manifest.h"

#include <system_error>

namespace bahamut::map
{
namespace
{
namespace fs = std::filesystem;

constexpr const char* kModuleUtilsFileName = "module_utils.lua";

[[nodiscard]] bool hasDataModuleContent(const fs::path& moduleDir)
{
    std::error_code errorCode;
    for (fs::recursive_directory_iterator
             it(moduleDir, fs::directory_options::skip_permission_denied, errorCode),
         end;
         !errorCode && it != end;
         it.increment(errorCode))
    {
        if (!it->is_regular_file(errorCode))
        {
            continue;
        }
        const fs::path extension = it->path().extension();
        if (extension == ".sql" || extension == ".cpp")
        {
            return true;
        }
    }

    return false;
}

void failAfterAbort(
    lua::LuaHost&             host,
    const std::string&        name,
    const lua::LuaHostStatus& failure,
    ContentModuleLoadOutcome& outcome)
{
    const lua::LuaHostStatus abortStatus = host.AbortModuleReload(name);
    static_cast<void>(host.DrainModuleDirtyTargets());
    std::string message = failure.message;
    if (!abortStatus.Succeeded())
    {
        message += "; abort failed: " + abortStatus.message;
    }
    outcome.failed.push_back(name + ": " + message);
}

} // namespace

ContentModuleLoadOutcome LoadEnabledContentModules(
    lua::LuaHost&                   host,
    const fs::path&                 modulesRoot,
    const std::vector<std::string>& enabledModuleNames)
{
    ContentModuleLoadOutcome outcome;

    for (const std::string& name : enabledModuleNames)
    {
        const fs::path moduleDir = modulesRoot / name;
        const fs::path initPath  = moduleDir / "init.lua";

        std::error_code errorCode;
        if (!fs::is_regular_file(initPath, errorCode))
        {
            if (fs::is_directory(moduleDir, errorCode) && hasDataModuleContent(moduleDir))
            {
                outcome.dataOnly.push_back(name);
                continue;
            }
            outcome.failed.push_back(
                name + ": modules/" + name + " has no init.lua and no sql or cpp content");
            continue;
        }

        const lua::LuaHostStatus beginStatus = host.BeginModuleReload(name);
        if (!beginStatus.Succeeded())
        {
            outcome.failed.push_back(name + ": " + beginStatus.message);
            continue;
        }

        const lua::LuaHostStatus loadStatus = host.ExecuteScriptFile(initPath);
        if (!loadStatus.Succeeded())
        {
            failAfterAbort(host, name, loadStatus, outcome);
            continue;
        }

        const lua::LuaHostStatus commitStatus = host.CommitModuleReload(name);
        if (!commitStatus.Succeeded())
        {
            failAfterAbort(host, name, commitStatus, outcome);
            continue;
        }

        static_cast<void>(host.DrainModuleDirtyTargets());
        outcome.loaded.push_back(name);
    }

    return outcome;
}

ContentModuleLoadOutcome LoadMapContentModules(lua::LuaHost& host, const fs::path& scriptsRoot)
{
    ContentModuleLoadOutcome outcome;
    const fs::path           modulesRoot = scriptsRoot.parent_path() / "modules";

    std::error_code errorCode;
    if (!fs::is_directory(modulesRoot, errorCode))
    {
        return outcome;
    }

    // Load the override engine before module init.lua files can call bahamut.module.new().
    const fs::path moduleUtilsPath = modulesRoot / kModuleUtilsFileName;
    if (fs::is_regular_file(moduleUtilsPath, errorCode))
    {
        lua::LuaHostStatus bootstrapStatus = host.ExecuteScriptFile(moduleUtilsPath);
        if (!bootstrapStatus.Succeeded())
        {
            ShowErrorFmt("content modules: module_utils.lua failed to load: {}", bootstrapStatus.message);
            outcome.failed.push_back("module_utils: " + bootstrapStatus.message);
            return outcome;
        }
    }
    else
    {
        ShowInfoFmt("content modules: module_utils.lua not found, override engine unavailable");
    }

    const std::vector<std::string> enabledModuleNames = lua::ReadModuleList(modulesRoot);
    outcome                                           = LoadEnabledContentModules(host, modulesRoot, enabledModuleNames);

    for (const std::string& name : outcome.loaded)
    {
        ShowInfoFmt("content modules: loaded {}", name);
    }
    for (const std::string& name : outcome.dataOnly)
    {
        ShowInfoFmt("content modules: loaded {} (data only)", name);
    }
    ShowInfoFmt(
        "content modules: loaded={} dataOnly={} failed={}",
        outcome.loaded.size(),
        outcome.dataOnly.size(),
        outcome.failed.size());

    for (const std::string& failure : outcome.failed)
    {
        ShowErrorFmt("content modules: failed to load {}", failure);
    }

    for (const std::string& target : host.UnresolvedModuleOverrideTargets())
    {
        ShowErrorFmt("content modules: override target not found: {}", target);
    }
    return outcome;
}

} // namespace bahamut::map
