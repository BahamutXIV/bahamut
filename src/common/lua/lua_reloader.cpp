#include "lua/lua_reloader.h"

#include "lua/lua_cache.h"
#include "lua/lua_host.h"
#include "lua/module_manifest.h"
#include "settings.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <system_error>
#include <utility>

namespace bahamut::lua
{
namespace
{

[[nodiscard]] bool StartsWith(std::string_view value, std::string_view prefix)
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

// Returns the first folder under modules/, or empty for a root-level file.
[[nodiscard]] std::string ModuleFolderName(const std::string& sourcePath)
{
    constexpr std::size_t prefixLength = std::string_view("modules/").size();
    const std::size_t     slash        = sourcePath.find('/', prefixLength);
    return slash == std::string::npos ? std::string() : sourcePath.substr(prefixLength, slash - prefixLength);
}

// Returns the manifest spelling for a module folder, or empty when it is unlisted.
// Startup resolves entries through the filesystem, so a case-insensitive volume
// can enable a folder under a different spelling; ask the filesystem as well.
[[nodiscard]] std::string FindListedModule(
    const std::vector<std::string>& listed,
    const std::filesystem::path&    modulesRoot,
    const std::string&              folder)
{
    if (std::find(listed.begin(), listed.end(), folder) != listed.end())
    {
        return folder;
    }
    for (const std::string& name : listed)
    {
        std::error_code errorCode;
        if (std::filesystem::equivalent(modulesRoot / folder, modulesRoot / name, errorCode) && !errorCode)
        {
            return name;
        }
    }
    return {};
}

} // namespace

LuaReloader::LuaReloader(
    LuaHost&              host,
    std::filesystem::path scriptsRoot,
    LuaCache*             cache,
    std::function<void()> onSettingsReloaded)
: host_(host)
, scriptsRoot_(std::move(scriptsRoot))
// A relative scripts root such as "scripts" has no parent; the current directory
// is its repository root, as for the startup source keys (ComputeRepoRelativeSource).
, repoRoot_(scriptsRoot_.has_parent_path() ? scriptsRoot_.parent_path() : std::filesystem::path("."))
, cache_(cache)
, onSettingsReloaded_(std::move(onSettingsReloaded))
, listedModules_(ReadModuleList(repoRoot_ / "modules"))
{
}

LuaReloadResult LuaReloader::ReloadFile(const FileChangeEvent& event)
{
    LuaReloadResult result;

    std::error_code       errorCode;
    std::filesystem::path repoRelative =
        std::filesystem::relative(event.path, repoRoot_, errorCode);
    if (errorCode)
    {
        result.detail = "failed to compute repo-relative path";
        return result;
    }
    const std::string sourcePath = repoRelative.generic_string();
    result.sourcePath            = sourcePath;

    // An unlisted module folder is not enabled, so its edits change nothing.
    std::string moduleName;
    if (StartsWith(sourcePath, "modules/") && event.kind != FileChangeKind::Removed &&
        event.path.extension() == ".lua")
    {
        const std::string folder = ModuleFolderName(sourcePath);
        if (!folder.empty())
        {
            moduleName = FindListedModule(listedModules_, repoRoot_ / "modules", folder);
            if (moduleName.empty())
            {
                result.detail = "module is not listed in a module manifest";
                return result;
            }
        }
    }

    // The mob behavior catalog is decoded once at startup; a reload would leave the
    // live tables and the evaluator's copy disagreeing.
    if (sourcePath == "scripts/data/mob_behaviors.lua" || StartsWith(sourcePath, "scripts/globals/mobs/"))
    {
        result.detail = "mob behavior declarations are read at startup; restart to apply";
        return result;
    }

    // Every change invalidates the whole dispatch cache.
    if (cache_ != nullptr)
    {
        cache_->Clear();
    }

    // Classify settings before paths relative to scripts.
    if (StartsWith(sourcePath, "settings/"))
    {
        // The typed-view callback validates service settings and throws on
        // bad values; a rejected reload must not escape into the tick.
        try
        {
            bahamut::settings::Init(repoRoot_);
            bahamut::settings::Publish(host_.RawState());
            if (onSettingsReloaded_)
            {
                onSettingsReloaded_();
            }
        }
        catch (const std::exception& ex)
        {
            result.action = LuaReloadAction::Failed;
            result.detail = ex.what();
            return result;
        }

        result.action = LuaReloadAction::Reloaded;
        return result;
    }

    // Invalidate suspended work only when a Lua source transaction may change.
    // Settings publishing updates existing tables without replacing script code.
    static_cast<void>(host_.CancelCoroutinesBeforeGeneration(
        host_.ScriptGeneration() + 1,
        [](std::uint64_t coroutineId, std::string_view message)
        {
            std::fprintf(stderr, "lua: coroutine-cancelled id=%llu reason=%.*s\n", static_cast<unsigned long long>(coroutineId), static_cast<int>(message.size()), message.data());
        }));

    // Classify sibling modules before paths relative to scripts.
    if (StartsWith(sourcePath, "modules/"))
    {
        const bool removed = event.kind == FileChangeKind::Removed;
        if (removed)
        {
            result.action = LuaReloadAction::Cleared;
            result.detail = "module file removed; restart to unload";
            return result;
        }
        if (event.path.extension() != ".lua")
        {
            result.detail = "module data or manifest changed; restart to apply";
            return result;
        }

        // The listed module name scopes the reload transaction; root-level files have none.
        if (moduleName.empty())
        {
            const LuaHostStatus status = host_.ExecuteScriptFile(event.path);
            result.action              = status.Succeeded()
                                             ? LuaReloadAction::Reloaded
                                             : LuaReloadAction::Failed;
            result.detail              = status.message;
            return result;
        }

        const LuaHostStatus beginStatus = host_.BeginModuleReload(moduleName);
        if (!beginStatus.Succeeded())
        {
            result.action = LuaReloadAction::Failed;
            result.detail = beginStatus.message;
            return result;
        }

        const LuaHostStatus status = host_.ExecuteScriptFile(event.path);
        if (!status.Succeeded())
        {
            const LuaHostStatus abortStatus = host_.AbortModuleReload(moduleName);
            static_cast<void>(host_.DrainModuleDirtyTargets());
            result.action = LuaReloadAction::Failed;
            result.detail = status.message;
            if (!abortStatus.Succeeded())
            {
                result.detail += "; abort failed: " + abortStatus.message;
            }
            return result;
        }

        const LuaHostStatus commitStatus = host_.CommitModuleReload(moduleName);
        if (!commitStatus.Succeeded())
        {
            const LuaHostStatus abortStatus = host_.AbortModuleReload(moduleName);
            static_cast<void>(host_.DrainModuleDirtyTargets());
            result.action = LuaReloadAction::Failed;
            result.detail = commitStatus.message;
            if (!abortStatus.Succeeded())
            {
                result.detail += "; abort failed: " + abortStatus.message;
            }
            return result;
        }

        const std::size_t cleared = host_.DrainModuleDirtyTargets();
        result.action             = LuaReloadAction::Reloaded;
        result.detail             = "cleared " + std::to_string(cleared) +
                                    " override targets for reapply on next dispatch";
        return result;
    }

    std::filesystem::path scriptsRelative =
        std::filesystem::relative(event.path, scriptsRoot_, errorCode);
    if (errorCode)
    {
        result.detail = "failed to compute scripts-relative path";
        return result;
    }
    const std::string classify = scriptsRelative.generic_string();

    if (classify == "data/shops.lua" || classify == "data/gc_seal_shop_items.lua" || classify == "globals/shop.lua")
    {
        sol::state_view   state(host_.RawState());
        sol::table        loaded     = state["package"]["loaded"];
        const char*       module     = classify == "globals/shop.lua" ? "globals/shop"
                                       : classify == "data/shops.lua" ? "data/shops"
                                                                      : "data/gc_seal_shop_items";
        const sol::object previous   = loaded.raw_get<sol::object>(module);
        const sol::object shopObject = state["bahamut"]["shop"];
        sol::object       purchase;
        sol::object       sell;
        if (shopObject.get_type() == sol::type::table)
        {
            const sol::table shop = shopObject.as<sol::table>();
            purchase              = shop.raw_get<sol::object>("purchaseItem");
            sell                  = shop.raw_get<sol::object>("sellItem");
        }
        if (event.kind == FileChangeKind::Removed)
        {
            loaded[module] = sol::nil;
            result.action  = LuaReloadAction::Cleared;
            result.detail  = "shop stock source unavailable; required runtime setup will fail";
            return result;
        }

        const auto restore = [&]()
        {
            loaded[module] = previous;
            if (classify == "globals/shop.lua" && shopObject.get_type() == sol::type::table)
            {
                sol::table shop          = shopObject.as<sol::table>();
                state["bahamut"]["shop"] = shop;
                shop["purchaseItem"]     = purchase;
                shop["sellItem"]         = sell;
            }
        };

        const LuaHostStatus status = host_.ExecuteScriptFile(event.path);
        if (!status.Succeeded())
        {
            restore();
            result.action = LuaReloadAction::Failed;
            result.detail = status.message;
            return result;
        }
        const sol::object factoryObject = loaded.raw_get<sol::object>("globals/shop");
        if (factoryObject.get_type() != sol::type::table)
        {
            restore();
            result.action = LuaReloadAction::Failed;
            result.detail = "GC stock reload requires the globals/shop factory";
            return result;
        }
        const sol::table factory = factoryObject.as<sol::table>();
        for (const auto& [viewName, dataModule] : {
                 std::pair{ "shopView", "data/shops" },
                 std::pair{ "gcSealShopView", "data/gc_seal_shop_items" } })
        {
            const sol::object source     = loaded.raw_get<sol::object>(dataModule);
            const bool        required   = classify == std::string(dataModule) + ".lua" ||
                                           (source.valid() && source != sol::nil) ||
                                           (std::string_view(viewName) == "gcSealShopView" && classify == "globals/shop.lua");
            const sol::object viewObject = factory.raw_get<sol::object>(viewName);
            if (viewObject.get_type() != sol::type::function)
            {
                restore();
                result.action = LuaReloadAction::Failed;
                result.detail = std::string("shop stock reload requires ") + viewName;
                return result;
            }
            sol::protected_function        validate  = viewObject.as<sol::protected_function>();
            sol::protected_function_result validated = validate(required);
            if (!validated.valid())
            {
                const sol::error error = validated;
                restore();
                result.action = LuaReloadAction::Failed;
                result.detail = error.what();
                return result;
            }
        }
        result.action = LuaReloadAction::Reloaded;
        return result;
    }

    // Clear the source cache before any script classification branch.
    host_.ClearScriptCacheEntriesFromSource(classify);

    // Commands and actions reload lazily after their cache entry is cleared.
    if (StartsWith(classify, "commands/") || StartsWith(classify, "actions/"))
    {
        return result;
    }

    const bool removed = event.kind == FileChangeKind::Removed;

    if (StartsWith(classify, "zones/"))
    {
        std::string_view rest(classify);
        rest.remove_prefix(std::string_view("zones/").size());
        const std::size_t slash = rest.find('/');
        if (slash == std::string_view::npos)
        {
            result.detail = "zones/ path missing trailing segment";
            return result;
        }
        const std::string zone(rest.substr(0, slash));
        std::string_view  tail = rest.substr(slash + 1);

        if (tail == "DefaultActions.lua")
        {
            static_cast<void>(host_.ClearNpcZoneEntries(zone));
            if (removed)
            {
                result.action = LuaReloadAction::Cleared;
                return result;
            }
            LuaHostStatus status = host_.ExecuteScriptFile(event.path);
            result.action        = status.Succeeded() ? LuaReloadAction::Reloaded : LuaReloadAction::Failed;
            result.detail        = status.message;
            return result;
        }

        if (StartsWith(tail, "npcs/"))
        {
            static_cast<void>(host_.ClearNpcEntriesFromSource(sourcePath));
            if (removed)
            {
                result.action = LuaReloadAction::Cleared;
                return result;
            }
            LuaHostStatus status = host_.ExecuteScriptFile(event.path);
            result.action        = status.Succeeded() ? LuaReloadAction::Reloaded : LuaReloadAction::Failed;
            result.detail        = status.message;
            return result;
        }

        // Other zone files re-execute directly.
        if (removed)
        {
            result.action = LuaReloadAction::Cleared;
            return result;
        }
        LuaHostStatus status = host_.ExecuteScriptFile(event.path);
        result.action        = status.Succeeded() ? LuaReloadAction::Reloaded : LuaReloadAction::Failed;
        result.detail        = status.message;
        return result;
    }

    if (StartsWith(classify, "quests/") || StartsWith(classify, "guildleves/"))
    {
        static_cast<void>(host_.ClearQuestEntriesFromSource(sourcePath));
        if (removed)
        {
            result.action = LuaReloadAction::Cleared;
            return result;
        }
        LuaHostStatus status = host_.ExecuteScriptFile(event.path);
        result.action        = status.Succeeded() ? LuaReloadAction::Reloaded : LuaReloadAction::Failed;
        result.detail        = status.message;
        return result;
    }

    // Remaining scripts re-execute idempotently.
    if (removed)
    {
        result.action = LuaReloadAction::Cleared;
        return result;
    }
    LuaHostStatus status = host_.ExecuteScriptFile(event.path);
    result.action        = status.Succeeded() ? LuaReloadAction::Reloaded : LuaReloadAction::Failed;
    result.detail        = status.message;
    return result;
}

} // namespace bahamut::lua
