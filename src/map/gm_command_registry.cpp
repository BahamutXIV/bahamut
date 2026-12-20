#include "gm_command_registry.h"

#include "lua/module_manifest.h"
#include "lua/script_resolver.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::string toLower(std::string_view value)
{
    std::string lowered(value);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c)
                   {
                       return static_cast<char>(std::tolower(c));
                   });
    return lowered;
}

[[nodiscard]] GmCommandRegistryLoadResult failFast(const std::filesystem::path& file, std::string_view reason)
{
    GmCommandRegistryLoadResult result;
    result.succeeded = false;
    result.error     = "gm command " + file.filename().string() + ": " + std::string(reason);
    return result;
}

bool Fail(GmCommandRegistryLoadResult& result, const std::filesystem::path& file, std::string_view reason)
{
    result = failFast(file, reason);
    return false;
}

// Module command tables live in the Lua registry, out of reach of scripts.
constexpr const char* kModuleCommandRegistryKey = "bahamut.moduleGmCommands";

} // namespace

bool IsModuleGmCommandScript(std::string_view scriptPath)
{
    return scriptPath.substr(0, kModuleGmCommandScriptPrefix.size()) == kModuleGmCommandScriptPrefix;
}

sol::function FindModuleGmCommandTrigger(bahamut::lua::LuaHost& host, std::string_view scriptPath)
{
    sol::state_view   state(host.RawState());
    const sol::object stored = state.registry()[kModuleCommandRegistryKey];
    if (stored.get_type() != sol::type::table)
    {
        return sol::function();
    }
    const sol::object command = stored.as<sol::table>()[std::string(scriptPath)];
    if (command.get_type() != sol::type::table)
    {
        return sol::function();
    }
    const sol::object trigger = command.as<sol::table>().raw_get<sol::object>("onTrigger");
    if (trigger.get_type() != sol::type::function)
    {
        return sol::function();
    }
    return trigger.as<sol::function>();
}

GmCommandRegistryLoadResult GmCommandRegistry::LoadFromScriptsRoot(bahamut::lua::LuaHost& host)
{
    entries_.clear();

    GmCommandRegistryLoadResult result;
    result.succeeded = true;

    const std::filesystem::path scriptsRoot = host.Resolver().ScriptsRoot();
    if (!LoadDirectory(host, scriptsRoot / "commands" / "gm", {}, result))
    {
        return result;
    }

    // Core is loaded first, so a module can never shadow a core command.
    const std::filesystem::path modulesRoot = scriptsRoot.parent_path() / "modules";
    for (const std::string& moduleName : bahamut::lua::ReadModuleList(modulesRoot))
    {
        if (!LoadDirectory(host, modulesRoot / moduleName / "commands" / "gm", moduleName, result))
        {
            return result;
        }
    }
    return result;
}

bool GmCommandRegistry::LoadDirectory(
    bahamut::lua::LuaHost&       host,
    const std::filesystem::path& gmDir,
    const std::string_view       moduleName,
    GmCommandRegistryLoadResult& result)
{
    const bool isModule = !moduleName.empty();

    std::error_code existsError;
    const bool      exists = std::filesystem::exists(gmDir, existsError);
    if (existsError)
    {
        result.succeeded = false;
        result.error     = "gm command scan: failed to check " + gmDir.string() + ": " + existsError.message();
        return false;
    }
    if (!exists)
    {
        return true;
    }

    const bool isDirectory = std::filesystem::is_directory(gmDir, existsError);
    if (existsError)
    {
        result.succeeded = false;
        result.error     = "gm command scan: failed to stat " + gmDir.string() + ": " + existsError.message();
        return false;
    }
    if (!isDirectory)
    {
        return true;
    }

    std::vector<std::filesystem::path>  files;
    std::error_code                     iterationError;
    std::filesystem::directory_iterator dirIt(gmDir, iterationError);
    if (iterationError)
    {
        result.succeeded = false;
        result.error     = "gm command scan: failed to iterate " + gmDir.string() + ": " + iterationError.message();
        return false;
    }
    for (const std::filesystem::directory_entry& dirEntry : dirIt)
    {
        if (!dirEntry.is_regular_file())
        {
            continue;
        }
        if (dirEntry.path().extension() != ".lua")
        {
            continue;
        }
        files.push_back(dirEntry.path());
    }

    std::sort(files.begin(), files.end());

    sol::state_view state(host.RawState());

    for (const std::filesystem::path& file : files)
    {
        const std::string stem       = file.stem().string();
        const std::string name       = toLower(stem);
        const std::string scriptPath = isModule
                                           ? std::string(kModuleGmCommandScriptPrefix) + std::string(moduleName) + "/commands/gm/" + stem
                                           : "commands/gm/" + stem;

        // A module sits beside the scripts tree, outside what the resolver serves.
        std::filesystem::path scriptFile = file;
        if (!isModule)
        {
            const bahamut::lua::LuaScriptResolveResult resolved =
                host.Resolver().ResolveScript(scriptPath);
            if (!resolved.Succeeded())
            {
                return Fail(result, file, "failed to resolve script path");
            }
            scriptFile = resolved.path;
        }

        sol::protected_function_result execResult =
            state.safe_script_file(scriptFile.string(), sol::script_pass_on_error);
        if (!execResult.valid())
        {
            const sol::error err = execResult;
            return Fail(result, file, err.what());
        }

        const sol::object returned = execResult;
        if (returned.get_type() != sol::type::table)
        {
            return Fail(result, file, "did not return a table");
        }

        const sol::table  moduleTable = returned.as<sol::table>();
        const sol::object cmdpropsObj = moduleTable["cmdprops"];
        if (cmdpropsObj.get_type() != sol::type::table)
        {
            ++result.skippedWithoutCmdpropsCount;
            continue;
        }

        const sol::table  cmdprops      = cmdpropsObj.as<sol::table>();
        const sol::object permissionObj = cmdprops["permission"];
        const sol::object parametersObj = cmdprops["parameters"];
        if (permissionObj.get_type() != sol::type::number)
        {
            return Fail(result, file, "cmdprops.permission is not a number");
        }
        if (parametersObj.get_type() != sol::type::string)
        {
            return Fail(result, file, "cmdprops.parameters is not a string");
        }

        const double permissionValue = permissionObj.as<double>();
        if (std::trunc(permissionValue) != permissionValue ||
            permissionValue < 0.0 ||
            permissionValue > 65535.0)
        {
            return Fail(result, file, "cmdprops.permission must be an integer in [0, 65535]");
        }

        const sol::object onTriggerObj = moduleTable["onTrigger"];
        if (onTriggerObj.get_type() != sol::type::function)
        {
            return Fail(result, file, "missing callable onTrigger");
        }

        const auto existingIt = entries_.find(name);
        if (existingIt != entries_.end())
        {
            const std::string existingFile =
                std::filesystem::path(existingIt->second.scriptPath).filename().string() + ".lua";
            return Fail(result, file, "duplicate gm command name '" + name + "' also defined in " + existingFile);
        }

        GmCommandEntry entry;
        entry.name       = name;
        entry.scriptPath = scriptPath;
        entry.permission = static_cast<std::uint16_t>(permissionValue);
        entry.parameters = parametersObj.as<std::string>();

        if (isModule)
        {
            const sol::object existing = state.registry()[kModuleCommandRegistryKey];
            sol::table        stored;
            if (existing.get_type() == sol::type::table)
            {
                stored = existing.as<sol::table>();
            }
            else
            {
                stored                                      = state.create_table();
                state.registry()[kModuleCommandRegistryKey] = stored;
            }
            stored[scriptPath] = moduleTable;
        }
        entries_[name] = std::move(entry);
    }

    return true;
}

const GmCommandEntry* GmCommandRegistry::Find(std::string_view name) const
{
    const auto it = entries_.find(toLower(name));
    if (it == entries_.end())
    {
        return nullptr;
    }
    return &it->second;
}

std::vector<const GmCommandEntry*> GmCommandRegistry::EntriesAtOrBelow(std::uint16_t gmLevel) const
{
    std::vector<const GmCommandEntry*> matches;
    for (const auto& [name, entry] : entries_)
    {
        if (entry.permission <= gmLevel)
        {
            matches.push_back(&entry);
        }
    }
    // entries_ is a std::map<std::string, ...>, already name-sorted.
    return matches;
}

std::size_t GmCommandRegistry::Size() const
{
    return entries_.size();
}

} // namespace bahamut::map
