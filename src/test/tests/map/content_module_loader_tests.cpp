#include <catch2/catch_test_macros.hpp>

#include "content_module_loader.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "lua/lua_host.h"
#include "lua/lua_reloader.h"
#include "lua/module_manifest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <sol/sol.hpp>

namespace
{
namespace fs = std::filesystem;

fs::path RealScriptsRoot()
{
    return fs::current_path() / "scripts";
}

fs::path RealModulesRoot()
{
    return fs::current_path() / "modules";
}

bool Contains(const std::vector<std::string>& names, std::string_view value)
{
    return std::find(names.begin(), names.end(), value) != names.end();
}

bool ResultEquals(const bahamut::lua::LuaCallbackResult& result, double expected)
{
    return result.Succeeded() && result.returnValues.size() == 1 && result.returnValues[0].numberValue == expected;
}

TEST_CASE("Content module manifest parsing keeps unique entries and ignores comments", "[map][content-module-loader]")
{
    const std::string manifest =
        "# header comment\n"
        "\n"
        "example\n"
        "  spaced/   # inline comment + trailing slash\n"
        "example\n" // duplicate, should collapse
        "# commented_out\n"
        "   \n";

    std::vector<std::string> names = bahamut::lua::ParseModuleManifest(manifest);

    BAHAMUT_REQUIRE(names.size() == 2, "manifest should yield two unique entries");
    BAHAMUT_REQUIRE((names.size() >= 1 && names[0] == "example"), "first entry should be example");
    BAHAMUT_REQUIRE((names.size() >= 2 && names[1] == "spaced"), "second entry should strip the trailing slash and inline comment");
    BAHAMUT_REQUIRE(!Contains(names, "commented_out"), "commented entries must be ignored");
}

TEST_CASE("Content module loader loads a listed module", "[map][content-module-loader]")
{
    bahamut::lua::LuaHost host(RealScriptsRoot());

    bahamut::lua::LuaHostStatus bootstrapStatus =
        host.ExecuteScriptFile(RealModulesRoot() / "module_utils.lua");

    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadEnabledContentModules(host, RealModulesRoot(), { "example" });

    std::optional<std::string> registeredName =
        host.GetGlobalString("bahamut.module._byName.example.name");

    BAHAMUT_REQUIRE(bootstrapStatus.Succeeded(), "module_utils.lua bootstrap should execute");
    BAHAMUT_REQUIRE(outcome.failed.empty(), "listed example module should not fail");
    BAHAMUT_REQUIRE(Contains(outcome.loaded, "example"), "example should be loaded when listed");
    BAHAMUT_REQUIRE((registeredName.has_value() && *registeredName == "example"), "example init.lua should register itself via bahamut.module.new");
}

TEST_CASE("Content module loader skips an unlisted module", "[map][content-module-loader]")
{
    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadEnabledContentModules(host, RealModulesRoot(), {});

    std::optional<std::string> registeredName =
        host.GetGlobalString("bahamut.module._byName.example.name");

    BAHAMUT_REQUIRE(outcome.loaded.empty(), "nothing should load from an empty list");
    BAHAMUT_REQUIRE(outcome.failed.empty(), "an empty list should not fail");
    BAHAMUT_REQUIRE(!registeredName.has_value(), "an unlisted module must not register itself");
}

TEST_CASE("Content module loader reports a listed module with no folder", "[map][content-module-loader]")
{
    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadEnabledContentModules(host, RealModulesRoot(), { "nonesuch" });

    BAHAMUT_REQUIRE(outcome.loaded.empty(), "a missing module should not be loaded");
    BAHAMUT_REQUIRE((outcome.failed.size() == 1 && outcome.failed[0].rfind("nonesuch:", 0) == 0), "a listed module with no folder should be reported in failed");
}

TEST_CASE("Content module loader accepts a SQL-only module as data-only", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestDataOnlyModuleAccepted");
    fs::create_directories(temp.Path() / "seedpack" / "sql");
    {
        std::ofstream sql(temp.Path() / "seedpack" / "sql" / "rows.sql");
        sql << "SELECT 1;\n";
    }

    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadEnabledContentModules(host, temp.Path(), { "seedpack" });

    BAHAMUT_REQUIRE(outcome.failed.empty(), "a sql-only module should not be reported as failed");
    BAHAMUT_REQUIRE(outcome.loaded.empty(), "a sql-only module should not claim a Lua load");
    BAHAMUT_REQUIRE((outcome.dataOnly.size() == 1 && outcome.dataOnly[0] == "seedpack"), "a sql-only module should be reported as data-only");
}

TEST_CASE("Content module loader reports an empty listed module folder as failed", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestEmptyListedModuleReported");
    fs::create_directories(temp.Path() / "husk");

    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadEnabledContentModules(host, temp.Path(), { "husk" });

    BAHAMUT_REQUIRE(outcome.dataOnly.empty(), "an empty module folder is not data-only");
    BAHAMUT_REQUIRE((outcome.failed.size() == 1 && outcome.failed[0].rfind("husk:", 0) == 0), "a listed module with no init.lua and no content should be reported in failed");
}

TEST_CASE("Content module loader does not publish a module whose initial load fails", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestFailedInitialModuleDoesNotPublish");
    fs::create_directories(temp.Path() / "broken_folder");
    {
        std::ofstream init(temp.Path() / "broken_folder" / "init.lua");
        init << "local m = bahamut.module.new('broken_logical_name')\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 100 end)\n"
                "error('broken initial module')\n";
    }

    bahamut::lua::LuaHost       host(RealScriptsRoot());
    bahamut::lua::LuaHostStatus bootstrapStatus =
        host.ExecuteScriptFile(RealModulesRoot() / "module_utils.lua");

    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadEnabledContentModules(host, temp.Path(), { "broken_folder" });

    const std::optional<std::string> registeredName =
        host.GetGlobalString("bahamut.module._byName.broken_logical_name.name");
    const bahamut::lua::LuaHostStatus loadStatus =
        host.LoadScriptCached("actions/abilities/second_wind");
    sol::function resolved =
        host.ResolveFunctionFromScriptCache("actions/abilities/second_wind", "onAbilityPrepare");

    BAHAMUT_REQUIRE(bootstrapStatus.Succeeded(), "module_utils.lua bootstrap should execute");
    BAHAMUT_REQUIRE((outcome.loaded.empty() && outcome.failed.size() == 1), "a failed initial module should be reported only as failed");
    BAHAMUT_REQUIRE(!registeredName.has_value(), "a failed initial module must not publish its logical module object");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "the failed module's target should still load");
    // The script defines no Prepare hook, so an absent function means no override.
    BAHAMUT_REQUIRE(!resolved.valid(), "a failed initial module must not publish its partial override");
}

TEST_CASE("Content module manifest order controls override order", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestManifestOrderControlsOverrideOrder");
    fs::create_directories(temp.Path() / "first");
    fs::create_directories(temp.Path() / "second");
    {
        std::ofstream init(temp.Path() / "first" / "init.lua");
        init << "local m = bahamut.module.new('manifest_first')\n"
                "publishedDuringFirstLoad = bahamut.module._byName.manifest_first and 1 or 0\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 1 end)\n";
    }
    {
        std::ofstream init(temp.Path() / "second" / "init.lua");
        init << "local m = bahamut.module.new('manifest_second')\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() * 10 end)\n";
    }

    bahamut::lua::LuaHost       host(RealScriptsRoot());
    bahamut::lua::LuaHostStatus bootstrapStatus =
        host.ExecuteScriptFile(RealModulesRoot() / "module_utils.lua");
    const std::vector<std::string> names =
        bahamut::lua::ParseModuleManifest("first\nsecond\n");
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadEnabledContentModules(host, temp.Path(), names);
    const std::optional<double> publishedDuringFirstLoad =
        host.GetGlobalNumber("publishedDuringFirstLoad");

    const bahamut::lua::LuaHostStatus loadStatus =
        host.LoadScriptCached("actions/abilities/second_wind");
    sol::function resolved =
        host.ResolveFunctionFromScriptCache("actions/abilities/second_wind", "onAbilityPrepare");
    const bahamut::lua::LuaCallbackResult callResult =
        host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(bootstrapStatus.Succeeded(), "module_utils.lua bootstrap should execute");
    BAHAMUT_REQUIRE((outcome.failed.empty() && outcome.loaded == names), "Lua modules should publish in manifest order");
    BAHAMUT_REQUIRE((publishedDuringFirstLoad.has_value() && *publishedDuringFirstLoad == 0.0), "a module should remain private until its complete init.lua succeeds");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "the ordered override target should load");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 10.0), "manifest order should produce base, then +1, then *10");
}

TEST_CASE("Content module hot reload refuses an unlisted module", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestHotReloadRefusesUnlistedModule");
    const fs::path                                      scriptsRoot = temp.Path() / "scripts";
    const fs::path                                      modulesRoot = temp.Path() / "modules";
    fs::create_directories(scriptsRoot);
    fs::create_directories(modulesRoot / "unlisted");
    fs::copy_file(RealModulesRoot() / "module_utils.lua", modulesRoot / "module_utils.lua");
    {
        std::ofstream manifest(modulesRoot / "init.txt");
        manifest << "# nothing enabled\n";
    }
    const fs::path initPath = modulesRoot / "unlisted" / "init.lua";
    {
        std::ofstream init(initPath);
        init << "local m = bahamut.module.new('unlisted_logical')\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 7 end)\n"
                "m:override('actions/abilities/convert', 'onAbilityPrepare', function() return super() + 9 end)\n";
    }

    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadMapContentModules(host, scriptsRoot);

    // Cache one target before the events; the other stays unloaded for the lazy-load check.
    const bahamut::lua::LuaHostStatus cachedLoad =
        host.LoadScriptCached("actions/abilities/second_wind");
    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent addedEvent{ initPath, bahamut::lua::FileChangeKind::Added };
    bahamut::lua::FileChangeEvent modifiedEvent{ initPath, bahamut::lua::FileChangeKind::Modified };
    const auto                    addedResult    = reloader.ReloadFile(addedEvent);
    const auto                    modifiedResult = reloader.ReloadFile(modifiedEvent);

    const std::optional<std::string> registeredName =
        host.GetGlobalString("bahamut.module._byName.unlisted_logical.name");
    sol::function cached =
        host.ResolveFunctionFromScriptCache("actions/abilities/second_wind", "onAbilityPrepare");

    const bahamut::lua::LuaHostStatus lazyLoad =
        host.LoadScriptCached("actions/abilities/convert");
    sol::function lazy =
        host.ResolveFunctionFromScriptCache("actions/abilities/convert", "onAbilityPrepare");

    BAHAMUT_REQUIRE((outcome.loaded.empty() && outcome.failed.empty()), "an empty manifest should load nothing");
    BAHAMUT_REQUIRE((cachedLoad.Succeeded() && lazyLoad.Succeeded()), "the override target should load");
    BAHAMUT_REQUIRE(addedResult.action != bahamut::lua::LuaReloadAction::Reloaded, "an unlisted Added event must not report a reload");
    BAHAMUT_REQUIRE(modifiedResult.action != bahamut::lua::LuaReloadAction::Reloaded, "an unlisted Modified event must not report a reload");
    BAHAMUT_REQUIRE(!registeredName.has_value(), "an unlisted module must not register on hot reload");
    // Neither script defines a Prepare hook, so an absent function means no override.
    BAHAMUT_REQUIRE(!cached.valid(), "an unlisted module must not override an already cached target");
    BAHAMUT_REQUIRE(!lazy.valid(), "an unlisted module must not override a target first loaded after the events");
}

TEST_CASE("Content module hot reload applies to listed modules and keeps manifest edits restart-only", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestHotReloadKeepsListedModuleAndBoundaries");
    const fs::path                                      scriptsRoot = temp.Path() / "scripts";
    const fs::path                                      modulesRoot = temp.Path() / "modules";
    fs::create_directories(scriptsRoot);
    fs::create_directories(modulesRoot / "listed_folder");
    fs::create_directories(modulesRoot / "late_folder");
    fs::copy_file(RealModulesRoot() / "module_utils.lua", modulesRoot / "module_utils.lua");
    {
        std::ofstream manifest(modulesRoot / "init.txt");
        manifest << "listed_folder/  # enabled\n";
    }
    const fs::path listedInit = modulesRoot / "listed_folder" / "init.lua";
    const fs::path lateInit   = modulesRoot / "late_folder" / "init.lua";
    {
        std::ofstream init(listedInit);
        init << "local m = bahamut.module.new('listed_logical')\n"
                "m.revision = 'v1'\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 1 end)\n";
    }
    {
        std::ofstream init(lateInit);
        init << "local m = bahamut.module.new('late_logical')\n";
    }

    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadMapContentModules(host, scriptsRoot);
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);

    {
        std::ofstream manifest(modulesRoot / "init.txt", std::ios::trunc);
        manifest << "listed_folder\nlate_folder\n";
    }
    const auto manifestResult = reloader.ReloadFile({ modulesRoot / "init.txt", bahamut::lua::FileChangeKind::Modified });
    const auto lateResult     = reloader.ReloadFile({ lateInit, bahamut::lua::FileChangeKind::Modified });

    {
        std::ofstream init(listedInit, std::ios::trunc);
        init << "local m = bahamut.module.new('listed_logical')\n"
                "m.revision = 'v2'\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 2 end)\n";
    }
    const auto listedResult = reloader.ReloadFile({ listedInit, bahamut::lua::FileChangeKind::Modified });

    static_cast<void>(host.LoadScriptCached("actions/abilities/second_wind"));
    sol::function resolved =
        host.ResolveFunctionFromScriptCache("actions/abilities/second_wind", "onAbilityPrepare");
    const bahamut::lua::LuaCallbackResult callResult = host.CallFunctionWithResult(resolved, {});
    const std::optional<std::string>      revision   = host.GetGlobalString("bahamut.module._byName.listed_logical.revision");
    const std::optional<std::string>      lateName   = host.GetGlobalString("bahamut.module._byName.late_logical.name");

    const auto removedResult = reloader.ReloadFile({ listedInit, bahamut::lua::FileChangeKind::Removed });

    BAHAMUT_REQUIRE((outcome.loaded.size() == 1 && outcome.failed.empty()), "the listed module should load at startup");
    BAHAMUT_REQUIRE(manifestResult.action != bahamut::lua::LuaReloadAction::Reloaded, "a manifest edit must stay restart-only");
    BAHAMUT_REQUIRE((lateResult.action != bahamut::lua::LuaReloadAction::Reloaded && !lateName.has_value()), "a module listed after startup must not hot-load");
    BAHAMUT_REQUIRE(listedResult.action == bahamut::lua::LuaReloadAction::Reloaded, "a listed module should hot reload under a differing folder name");
    BAHAMUT_REQUIRE((revision.has_value() && *revision == "v2"), "a listed reload should publish the new module object");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 2.0), "a listed reload should replace its override");
    BAHAMUT_REQUIRE(removedResult.action == bahamut::lua::LuaReloadAction::Cleared, "removal should stay a restart-only clear");
}

TEST_CASE("Content module local manifest extends the module list and freezes later additions", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestLocalManifestExtendsListAndKeepsHotReloadFrozen");
    const fs::path                                      scriptsRoot = temp.Path() / "scripts";
    const fs::path                                      modulesRoot = temp.Path() / "modules";
    fs::create_directories(scriptsRoot);
    fs::create_directories(modulesRoot / "first_mod");
    fs::create_directories(modulesRoot / "second_mod");
    fs::create_directories(modulesRoot / "third_mod");
    fs::copy_file(RealModulesRoot() / "module_utils.lua", modulesRoot / "module_utils.lua");

    const std::vector<std::string> noManifests = bahamut::lua::ReadModuleList(modulesRoot);
    {
        std::ofstream manifest(modulesRoot / "init.txt");
        manifest << "first_mod"; // no final newline: the local file must not fuse with it
    }
    {
        std::ofstream manifest(modulesRoot / "init.local.txt");
        manifest << "second_mod\nfirst_mod\n";
    }
    const fs::path secondInit = modulesRoot / "second_mod" / "init.lua";
    const fs::path thirdInit  = modulesRoot / "third_mod" / "init.lua";
    {
        std::ofstream init(modulesRoot / "first_mod" / "init.lua");
        init << "local m = bahamut.module.new('first_logical')\n";
    }
    {
        std::ofstream init(secondInit);
        init << "local m = bahamut.module.new('second_logical')\n"
                "m.revision = 'v1'\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 1 end)\n";
    }
    {
        std::ofstream init(thirdInit);
        init << "local m = bahamut.module.new('third_logical')\n";
    }

    const std::vector<std::string> list = bahamut::lua::ReadModuleList(modulesRoot);

    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadMapContentModules(host, scriptsRoot);
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);

    {
        std::ofstream manifest(modulesRoot / "init.local.txt", std::ios::app);
        manifest << "third_mod\n";
    }
    const auto thirdResult = reloader.ReloadFile({ thirdInit, bahamut::lua::FileChangeKind::Modified });
    {
        std::ofstream init(secondInit, std::ios::trunc);
        init << "local m = bahamut.module.new('second_logical')\n"
                "m.revision = 'v2'\n"
                "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 2 end)\n";
    }
    const auto secondResult = reloader.ReloadFile({ secondInit, bahamut::lua::FileChangeKind::Modified });

    static_cast<void>(host.LoadScriptCached("actions/abilities/second_wind"));
    sol::function resolved =
        host.ResolveFunctionFromScriptCache("actions/abilities/second_wind", "onAbilityPrepare");
    const bahamut::lua::LuaCallbackResult callResult = host.CallFunctionWithResult(resolved, {});
    const std::optional<std::string>      revision   = host.GetGlobalString("bahamut.module._byName.second_logical.revision");
    const std::optional<std::string>      thirdName  = host.GetGlobalString("bahamut.module._byName.third_logical.name");

    BAHAMUT_REQUIRE(noManifests.empty(), "absent manifests should give an empty list");
    BAHAMUT_REQUIRE((list.size() == 2 && list[0] == "first_mod" && list[1] == "second_mod"), "the list should be tracked order then local entries, first occurrence kept");
    BAHAMUT_REQUIRE(outcome.failed.empty(), "each listed module should load");
    BAHAMUT_REQUIRE((outcome.loaded.size() == 2 && outcome.loaded[0] == "first_mod" && outcome.loaded[1] == "second_mod"), "each module should load once in effective list order");
    BAHAMUT_REQUIRE(secondResult.action == bahamut::lua::LuaReloadAction::Reloaded, "a module listed only locally should hot reload");
    BAHAMUT_REQUIRE((revision.has_value() && *revision == "v2"), "a local-manifest reload should publish the new module object");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 2.0), "a local-manifest reload should replace its override");
    BAHAMUT_REQUIRE((thirdResult.action != bahamut::lua::LuaReloadAction::Reloaded && !thirdName.has_value()), "a module added to the local manifest after startup must not hot-load");
}

TEST_CASE("Content module hot reload matches a listed module by its folder spelling", "[map][content-module-loader]")
{
    const bahamut::tests::harness::ProcessTempDirectory temp("content_module_loader_tests", "TestHotReloadMatchesManifestSpellingByFilesystem");
    const fs::path                                      scriptsRoot = temp.Path() / "scripts";
    const fs::path                                      modulesRoot = temp.Path() / "modules";
    fs::create_directories(scriptsRoot);
    fs::create_directories(modulesRoot / "case_folder");
    fs::copy_file(RealModulesRoot() / "module_utils.lua", modulesRoot / "module_utils.lua");
    {
        std::ofstream manifest(modulesRoot / "init.txt");
        manifest << "Case_Folder\n";
    }
    const fs::path initPath = modulesRoot / "case_folder" / "init.lua";
    {
        std::ofstream init(initPath);
        init << "local m = bahamut.module.new('case_logical')\n"
                "m.revision = 'v1'\n";
    }

    // A case-sensitive volume cannot enable the folder under another spelling.
    std::error_code errorCode;
    if (!fs::equivalent(modulesRoot / "Case_Folder", modulesRoot / "case_folder", errorCode))
    {
        return;
    }

    bahamut::lua::LuaHost                  host(RealScriptsRoot());
    bahamut::map::ContentModuleLoadOutcome outcome =
        bahamut::map::LoadMapContentModules(host, scriptsRoot);
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);

    {
        std::ofstream init(initPath, std::ios::trunc);
        init << "local m = bahamut.module.new('case_logical')\n"
                "m.revision = 'v2'\n";
    }
    const auto                       reloadResult = reloader.ReloadFile({ initPath, bahamut::lua::FileChangeKind::Modified });
    const std::optional<std::string> revision     = host.GetGlobalString("bahamut.module._byName.case_logical.revision");

    BAHAMUT_REQUIRE((outcome.loaded.size() == 1 && outcome.failed.empty()), "the manifest spelling should load the folder at startup");
    BAHAMUT_REQUIRE(reloadResult.action == bahamut::lua::LuaReloadAction::Reloaded, "an edit under the folder's own spelling should hot reload an enabled module");
    BAHAMUT_REQUIRE((revision.has_value() && *revision == "v2"), "the enabled module should publish the edited object");
}

} // namespace
