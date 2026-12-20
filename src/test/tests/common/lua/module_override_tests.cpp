#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <sol/sol.hpp>

#include "harness/require.h"
#include "lua/lua_host.h"

namespace
{
namespace fs = std::filesystem;

fs::path FixtureRoot()
{
    return fs::temp_directory_path() / "bahamut_lua_module_override_tests";
}

fs::path RealScriptsRoot()
{
    return fs::current_path() / "scripts";
}

fs::path RealModulesRoot()
{
    return fs::current_path() / "modules";
}

void WriteFile(const fs::path& path, std::string_view contents)
{
    std::error_code errorCode;
    fs::create_directories(path.parent_path(), errorCode);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

fs::path NewFixtureRoot(std::string_view caseName)
{
    const fs::path  root = FixtureRoot() / caseName;
    std::error_code errorCode;
    fs::remove_all(root, errorCode);
    fs::create_directories(root / "globals", errorCode);
    fs::copy_file(
        RealModulesRoot() / "module_utils.lua",
        root / "globals" / "module.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    return root;
}

fs::path ScratchScriptPath(std::string_view caseName, std::string_view fileName)
{
    return FixtureRoot() / "scratch" / caseName / fileName;
}

bool ResultEquals(const bahamut::lua::LuaCallbackResult& result, double expected)
{
    return result.Succeeded() && result.returnValues.size() == 1 && result.returnValues[0].numberValue == expected;
}

TEST_CASE("Module override pending registration applies on the first dispatch", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("pending_first_dispatch");
    WriteFile(root / "cached" / "target1.lua", "function getValue() return 1 end\n");

    const fs::path registerScript = ScratchScriptPath("pending_first_dispatch", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('pending_first_dispatch')\n"
        "m:override('cached/target1', 'getValue', function() return super() + 10 end)\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus     registerStatus = host.ExecuteScriptFile(registerScript);
    bahamut::lua::LuaHostStatus     loadStatus     = host.LoadScriptCached("cached/target1");
    sol::function                   resolved       = host.ResolveFunctionFromScriptCache("cached/target1", "getValue");
    bahamut::lua::LuaCallbackResult callResult     = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "module registration script should execute");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the base script");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find getValue");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 11.0), "pending override should chain onto the base value at first cache");
}

TEST_CASE("Module override registered after caching applies immediately", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("after_cache");
    WriteFile(root / "cached" / "target2.lua", "function getValue() return 1 end\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus loadStatus = host.LoadScriptCached("cached/target2");

    const fs::path registerScript = ScratchScriptPath("after_cache", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('after_cache')\n"
        "m:override('cached/target2', 'getValue', function() return super() + 10 end)\n");
    bahamut::lua::LuaHostStatus registerStatus = host.ExecuteScriptFile(registerScript);

    sol::function                   resolved   = host.ResolveFunctionFromScriptCache("cached/target2", "getValue");
    bahamut::lua::LuaCallbackResult callResult = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the base script");
    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration against an already-cached target should apply immediately");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find getValue after override");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 11.0), "override registered after caching should apply with no reload needed");
}

TEST_CASE("Module overrides chain in registration order", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("chain_order");
    WriteFile(root / "cached" / "target3.lua", "function getValue() return 1 end\n");

    const fs::path registerScript = ScratchScriptPath("chain_order", "register.lua");
    WriteFile(
        registerScript,
        "local first = bahamut.module.new('chain_first')\n"
        "first:override('cached/target3', 'getValue', function() return super() + 10 end)\n"
        "local second = bahamut.module.new('chain_second')\n"
        "second:override('cached/target3', 'getValue', function() return super() * 2 end)\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus     registerStatus = host.ExecuteScriptFile(registerScript);
    bahamut::lua::LuaHostStatus     loadStatus     = host.LoadScriptCached("cached/target3");
    sol::function                   resolved       = host.ResolveFunctionFromScriptCache("cached/target3", "getValue");
    bahamut::lua::LuaCallbackResult callResult     = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration script should execute");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the base script");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find getValue");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 22.0), "two overrides on the same target should chain in registration order");
}

TEST_CASE("Module override inserts a stub for an undefined function", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("stub_insertion");
    WriteFile(root / "cached" / "target4.lua", "function unrelated() return 0 end\n");

    const fs::path registerScript = ScratchScriptPath("stub_insertion", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('stub_insertion')\n"
        "m:override('cached/target4', 'onMissingHook', function() super(); return 42 end)\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus     registerStatus = host.ExecuteScriptFile(registerScript);
    bahamut::lua::LuaHostStatus     loadStatus     = host.LoadScriptCached("cached/target4");
    sol::function                   resolved       = host.ResolveFunctionFromScriptCache("cached/target4", "onMissingHook");
    bahamut::lua::LuaCallbackResult callResult     = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration script should execute");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the base script");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find the stubbed-in override");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 42.0), "override on an undefined base function should get a no-op super() stub and still run");
}

TEST_CASE("Module override of a missing action Prepare hook gets a zero super", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("zero_super");
    WriteFile(root / "cached" / "target_zero.lua", "function unrelated() return 0 end\n");

    const fs::path registerScript = ScratchScriptPath("zero_super", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('zero_super')\n"
        "m:override('cached/target_zero', 'onAbilityPrepare', function() return super() + 5 end)\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus     registerStatus = host.ExecuteScriptFile(registerScript);
    bahamut::lua::LuaHostStatus     loadStatus     = host.LoadScriptCached("cached/target_zero");
    sol::function                   resolved       = host.ResolveFunctionFromScriptCache("cached/target_zero", "onAbilityPrepare");
    bahamut::lua::LuaCallbackResult callResult     = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration script should execute");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the base script");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find the override");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 5.0), "super() for an absent action Prepare hook should return 0");
}

std::array<bahamut::lua::LuaCallbackArgument, 3> BattleCommandArguments()
{
    return { bahamut::lua::LuaCallbackArgument::Number(1.0),
             bahamut::lua::LuaCallbackArgument::Number(2.0),
             bahamut::lua::LuaCallbackArgument::Number(3.0) };
}

constexpr std::string_view kFakeActionRunner =
    "bahamut.actions = { run = function(leaf, source, target, command) "
    "return leaf.tag + source + target + command end }\n";

TEST_CASE("Action leaves without a battle hook default to the shared runner", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("default_battle_hook");
    WriteFile(root / "actions" / "spells" / "probe.lua", "return { tag = 100 }\n");
    WriteFile(root / "actions" / "spells" / "default.lua", "return { tag = 300 }\n");
    WriteFile(root / "actions" / "mobskills" / "probe.lua", "return { tag = 200 }\n");
    WriteFile(root / "actions" / "mobskills" / "default.lua", "return { tag = 400 }\n");
    WriteFile(
        root / "actions" / "abilities" / "custom.lua",
        "local leaf = { tag = 500 }\nfunction leaf.onBattleCommand() return -1 end\nreturn leaf\n");

    const fs::path registerScript = ScratchScriptPath("default_battle_hook", "register.lua");
    WriteFile(registerScript, kFakeActionRunner);

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus registerStatus = host.ExecuteScriptFile(registerScript);
    for (const char* path : { "actions/spells/probe", "actions/spells/default", "actions/mobskills/probe", "actions/mobskills/default", "actions/abilities/custom" })
    {
        BAHAMUT_REQUIRE(host.LoadScriptCached(path).Succeeded(), "action leaves should load");
    }
    const auto arguments = BattleCommandArguments();

    sol::function player = host.ResolveFunctionFromScriptCache("actions/spells/probe", "onBattleCommand");
    sol::function mob    = host.ResolveFunctionFromScriptCache("actions/mobskills/probe", "onMobBattleCommand");
    sol::function mobDefault =
        host.ResolveFunctionFromScriptCache("actions/mobskills/default", "onMobBattleCommand");
    sol::function playerDefault = host.ResolveFunctionFromScriptCache("actions/spells/default", "onBattleCommand");
    sol::function custom        = host.ResolveFunctionFromScriptCache("actions/abilities/custom", "onBattleCommand");

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration script should execute");
    BAHAMUT_REQUIRE(player.valid(), "a spell leaf should get onBattleCommand");
    BAHAMUT_REQUIRE(ResultEquals(host.CallFunctionWithResult(player, arguments), 106.0), "the default player hook should pass the leaf, source, target and command to the runner");
    BAHAMUT_REQUIRE(mob.valid(), "a mob skill leaf should get onMobBattleCommand");
    BAHAMUT_REQUIRE(ResultEquals(host.CallFunctionWithResult(mob, arguments), 206.0), "the default mob hook should pass the leaf, source, target and command to the runner");
    BAHAMUT_REQUIRE(mobDefault.valid(), "the mob skill default leaf is a real leaf and gets the hook");
    BAHAMUT_REQUIRE(ResultEquals(host.CallFunctionWithResult(mobDefault, arguments), 406.0), "the mob skill default leaf should run through the shared runner");
    BAHAMUT_REQUIRE(!playerDefault.valid(), "the player fallback script stays hookless");
    BAHAMUT_REQUIRE(ResultEquals(host.CallFunctionWithResult(custom, arguments), -1.0), "a leaf that defines its own hook keeps it");
}

TEST_CASE("Module override of a missing action battle hook gets the shared runner as super", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("default_battle_hook_super");
    WriteFile(root / "actions" / "spells" / "probe.lua", "return { tag = 100 }\n");

    const fs::path registerScript = ScratchScriptPath("default_battle_hook_super", "register.lua");
    WriteFile(
        registerScript,
        std::string(kFakeActionRunner) +
            "local m = bahamut.module.new('default_battle_hook_super')\n"
            "m:override('actions/spells/probe', 'onBattleCommand', "
            "function(source, target, command) return super(source, target, command) + 1000 end)\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus registerStatus = host.ExecuteScriptFile(registerScript);
    bahamut::lua::LuaHostStatus loadStatus     = host.LoadScriptCached("actions/spells/probe");
    const auto                  arguments      = BattleCommandArguments();
    sol::function               resolved       = host.ResolveFunctionFromScriptCache("actions/spells/probe", "onBattleCommand");

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration script should execute");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the leaf");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find the override");
    BAHAMUT_REQUIRE(ResultEquals(host.CallFunctionWithResult(resolved, arguments), 1106.0), "super() for an absent battle hook should run the shared runner");
}

TEST_CASE("Module override environment fallback reads the base file-level value", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("env_fallback");
    WriteFile(
        root / "cached" / "target5.lua",
        "multiplier = 7\n"
        "function getValue() return multiplier end\n");

    const fs::path registerScript = ScratchScriptPath("env_fallback", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('env_fallback')\n"
        "m:override('cached/target5', 'getValue', function() return multiplier end)\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus     registerStatus = host.ExecuteScriptFile(registerScript);
    bahamut::lua::LuaHostStatus     loadStatus     = host.LoadScriptCached("cached/target5");
    sol::function                   resolved       = host.ResolveFunctionFromScriptCache("cached/target5", "getValue");
    bahamut::lua::LuaCallbackResult callResult     = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration script should execute");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the base script");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find the override");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 7.0), "override body should see the base script's file-level value via the env fallback");
}

TEST_CASE("Module override is reapplied after the base file hot reloads", "[common][module-override]")
{
    const fs::path root       = NewFixtureRoot("base_hot_reload");
    const fs::path targetPath = root / "cached" / "target6.lua";
    WriteFile(targetPath, "function getValue() return 1 end\n");

    const fs::path registerScript = ScratchScriptPath("base_hot_reload", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('base_hot_reload')\n"
        "m:override('cached/target6', 'getValue', function() return super() + 10 end)\n");

    const fs::path probeScript = ScratchScriptPath("base_hot_reload", "probe.lua");
    WriteFile(probeScript, "pendingCount = #bahamut.module._pendingOverrides()\n");

    bahamut::lua::LuaHost host(root);

    static_cast<void>(host.ExecuteScriptFile(registerScript));
    static_cast<void>(host.LoadScriptCached("cached/target6"));
    sol::function                   firstResolved = host.ResolveFunctionFromScriptCache("cached/target6", "getValue");
    bahamut::lua::LuaCallbackResult firstCall     = host.CallFunctionWithResult(firstResolved, {});

    static_cast<void>(host.ExecuteScriptFile(probeScript));
    const std::optional<double> pendingWhileApplied = host.GetGlobalNumber("pendingCount");

    host.ClearScriptCacheEntry("cached/target6");
    WriteFile(targetPath, "function getValue() return 5 end\n");

    static_cast<void>(host.ExecuteScriptFile(probeScript));
    const std::optional<double> pendingAfterClear = host.GetGlobalNumber("pendingCount");

    bahamut::lua::LuaHostStatus     reloadStatus   = host.LoadScriptCached("cached/target6");
    sol::function                   secondResolved = host.ResolveFunctionFromScriptCache("cached/target6", "getValue");
    bahamut::lua::LuaCallbackResult secondCall     = host.CallFunctionWithResult(secondResolved, {});

    BAHAMUT_REQUIRE(ResultEquals(firstCall, 11.0), "first dispatch should chain the override onto base value 1");
    BAHAMUT_REQUIRE((pendingWhileApplied.has_value() && *pendingWhileApplied == 0.0), "an applied override should not be listed as pending");
    BAHAMUT_REQUIRE((pendingAfterClear.has_value() && *pendingAfterClear == 1.0), "_onScriptCleared should reset the record to pending after a cache clear");
    BAHAMUT_REQUIRE(reloadStatus.Succeeded(), "LoadScriptCached should re-read the mutated base file after ClearScriptCacheEntry");
    BAHAMUT_REQUIRE(secondResolved.valid(), "ResolveFunctionFromScriptCache should find getValue after reload");
    BAHAMUT_REQUIRE(ResultEquals(secondCall, 15.0), "reload should rebuild the chain with both the new base value and the reapplied override");
}

TEST_CASE("Module hot reload replaces the override and never stacks", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("module_hot_reload");
    WriteFile(root / "cached" / "target7.lua", "function getValue() return 1 end\n");

    const fs::path firstScript = ScratchScriptPath("module_hot_reload", "register_v1.lua");
    WriteFile(
        firstScript,
        "local m = bahamut.module.new('reload_target_module')\n"
        "m:override('cached/target7', 'getValue', function() return super() + 10 end)\n");

    bahamut::lua::LuaHost host(root);
    static_cast<void>(host.ExecuteScriptFile(firstScript));
    static_cast<void>(host.LoadScriptCached("cached/target7"));
    sol::function                   firstResolved = host.ResolveFunctionFromScriptCache("cached/target7", "getValue");
    bahamut::lua::LuaCallbackResult firstCall     = host.CallFunctionWithResult(firstResolved, {});

    const fs::path secondScript = ScratchScriptPath("module_hot_reload", "register_v2.lua");
    WriteFile(
        secondScript,
        "local m = bahamut.module.new('reload_target_module')\n"
        "m:override('cached/target7', 'getValue', function() return super() + 100 end)\n");
    static_cast<void>(host.ExecuteScriptFile(secondScript));

    const std::size_t drained = host.DrainModuleDirtyTargets();

    static_cast<void>(host.LoadScriptCached("cached/target7"));
    sol::function                   secondResolved = host.ResolveFunctionFromScriptCache("cached/target7", "getValue");
    bahamut::lua::LuaCallbackResult secondCall     = host.CallFunctionWithResult(secondResolved, {});

    BAHAMUT_REQUIRE(ResultEquals(firstCall, 11.0), "first module registration should apply its +10 override");
    BAHAMUT_REQUIRE(drained >= 1, "re-registering the same module name should mark its old scriptCache target dirty");
    BAHAMUT_REQUIRE(ResultEquals(secondCall, 101.0), "reload should apply only the new +100 override exactly once, not stack with the old +10");
}

TEST_CASE("Module override applies immediately to a cached actor template", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("actor_template");
    WriteFile(
        root / "actor_templates" / "populace" / "TestTemplate.lua",
        "local t = {}\n"
        "function t.getGreeting() return 5 end\n"
        "return t\n");

    bahamut::lua::LuaHost host(root);

    const fs::path registerScript = ScratchScriptPath("actor_template", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('actor_template')\n"
        "m:override('actor_templates/populace/TestTemplate', 'getGreeting', function() return super() + 10 end)\n");
    bahamut::lua::LuaHostStatus registerStatus = host.ExecuteScriptFile(registerScript);

    sol::function resolved =
        host.ResolveFunctionFromActorTemplate("actor_templates/populace/TestTemplate", "getGreeting");
    bahamut::lua::LuaCallbackResult callResult = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration against an already-cached actor template should apply immediately");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromActorTemplate should find the overridden function");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 15.0), "actor template override should chain onto the base entity function immediately");
}

TEST_CASE("Unresolved module override targets report only the bad paths", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("unresolved_targets");
    WriteFile(root / "cached" / "target9.lua", "function getValue() return 1 end\n");

    const fs::path registerScript = ScratchScriptPath("unresolved_targets", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('unresolved_targets')\n"
        "m:override('cached/target9', 'getValue', function() return super() end)\n"
        "m:override('cached/does_not_exist_anywhere', 'getValue', function() return super() end)\n");

    bahamut::lua::LuaHost       host(root);
    bahamut::lua::LuaHostStatus registerStatus = host.ExecuteScriptFile(registerScript);

    std::vector<std::string> unknown = host.UnresolvedModuleOverrideTargets();

    const bool reportsOnlyBadPath =
        unknown.size() == 1 &&
        unknown[0] == "unresolved_targets: cached/does_not_exist_anywhere";

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration script should execute");
    BAHAMUT_REQUIRE(reportsOnlyBadPath, "UnresolvedModuleOverrideTargets should report only the path that never resolves, not the pending-but-resolvable one");
}

TEST_CASE("Module override chains onto a production command in the real scripts tree", "[common][module-override]")
{
    bahamut::lua::LuaHost host(RealScriptsRoot());

    bahamut::lua::LuaHostStatus bootstrapStatus =
        host.ExecuteScriptFile(RealModulesRoot() / "module_utils.lua");

    const fs::path registerScript = ScratchScriptPath("real_scripts_tree", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('real_scripts_tree_test')\n"
        "m:override('actions/abilities/second_wind', 'onAbilityPrepare', function() return super() + 100 end)\n");

    bahamut::lua::LuaHostStatus registerStatus = host.ExecuteScriptFile(registerScript);
    bahamut::lua::LuaHostStatus loadStatus     = host.LoadScriptCached("actions/abilities/second_wind");
    sol::function               resolved =
        host.ResolveFunctionFromScriptCache("actions/abilities/second_wind", "onAbilityPrepare");
    bahamut::lua::LuaCallbackResult callResult = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(bootstrapStatus.Succeeded(), "module_utils.lua bootstrap should execute against the real scripts tree");
    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "registration against the real scripts tree should execute");
    BAHAMUT_REQUIRE(loadStatus.Succeeded(), "LoadScriptCached should load the real SecondWind command script");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromScriptCache should find the overridden onAbilityPrepare");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 100.0), "override should chain super() (base returns 0) + 100 onto the real production script");
}

TEST_CASE("Module override registration rejects bad calls", "[common][module-override]")
{
    const fs::path        root = NewFixtureRoot("validation");
    bahamut::lua::LuaHost host(root);

    const fs::path nilNameScript = ScratchScriptPath("validation", "nil_name.lua");
    WriteFile(nilNameScript, "bahamut.module.new(nil)\n");

    const fs::path badFunctionNameScript = ScratchScriptPath("validation", "bad_function_name.lua");
    WriteFile(
        badFunctionNameScript,
        "local m = bahamut.module.new('validation_bad_function_name')\n"
        "m:override('cached/target_v', 123, function() end)\n");

    const fs::path badFnScript = ScratchScriptPath("validation", "bad_fn.lua");
    WriteFile(
        badFnScript,
        "local m = bahamut.module.new('validation_bad_fn')\n"
        "m:override('cached/target_v', 'getValue', 'not_a_function')\n");

    const fs::path badPathScript = ScratchScriptPath("validation", "bad_path.lua");
    WriteFile(
        badPathScript,
        "local m = bahamut.module.new('validation_bad_path')\n"
        "m:override('../evil', 'getValue', function() end)\n");

    bahamut::lua::LuaHostStatus nilNameStatus     = host.ExecuteScriptFile(nilNameScript);
    bahamut::lua::LuaHostStatus badFunctionStatus = host.ExecuteScriptFile(badFunctionNameScript);
    bahamut::lua::LuaHostStatus badFnStatus       = host.ExecuteScriptFile(badFnScript);
    bahamut::lua::LuaHostStatus badPathStatus     = host.ExecuteScriptFile(badPathScript);

    BAHAMUT_REQUIRE(!nilNameStatus.Succeeded(), "bahamut.module.new(nil) should error loudly");
    BAHAMUT_REQUIRE(!badFunctionStatus.Succeeded(), "override with a non-string functionName should error loudly");
    BAHAMUT_REQUIRE(!badFnStatus.Succeeded(), "override with a non-function replacement should error loudly");
    BAHAMUT_REQUIRE(!badPathStatus.Succeeded(), "override with a path escaping the script tree should error loudly");
}

TEST_CASE("Module override path normalizes to a lowercase key and raw path", "[common][module-override]")
{
    const fs::path        root = NewFixtureRoot("path_normalization");
    bahamut::lua::LuaHost host(root);

    const fs::path script = ScratchScriptPath("path_normalization", "register.lua");
    WriteFile(
        script,
        R"(local key, raw = bahamut.normalizeScriptPath('./scripts/Cached\\Target1.lua')
assert(key == 'cached/target1', key)
assert(raw == 'Cached/Target1', raw)
local m = bahamut.module.new('path_normalization')
m:override('./scripts/Cached\\Target1.lua', 'getValue', function() end)
local records = bahamut.module._overridesByKey['cached/target1']
assert(records and #records == 1, 'override should register under the lowercase key')
assert(records[1].key == 'cached/target1', records[1].key)
assert(records[1].rawPath == 'Cached/Target1', records[1].rawPath)
)");

    bahamut::lua::LuaHostStatus status = host.ExecuteScriptFile(script);

    BAHAMUT_REQUIRE(status.Succeeded(), "normalized key and raw path should match the pinned values");
}

TEST_CASE("Module name key binding follows the native name rule", "[common][module-override]")
{
    const fs::path        root = NewFixtureRoot("name_key");
    bahamut::lua::LuaHost host(root);

    const fs::path script = ScratchScriptPath("name_key", "check.lua");
    WriteFile(
        script,
        R"(local nameKey = bahamut.nameKey
assert(nameKey('Limsa Lominsa') == 'LIMSA_LOMINSA')
assert(nameKey('Limsa_Lominsa') == 'LIMSA_LOMINSA')
assert(nameKey("Ul'dah") == 'ULDAH')
assert(nameKey("  limsa   lominsa\t") == 'LIMSA_LOMINSA', 'trim and separator runs')
assert(nameKey('limsa _ lominsa') == 'LIMSA_LOMINSA', 'mixed separator run')
assert(nameKey('_limsa_lominsa_') == 'LIMSA_LOMINSA', 'outer separators')
assert(nameKey('Fire-Crystal') == 'FIRE-CRYSTAL', 'a hyphen is not a separator')
assert(nameKey('') == '' and nameKey("'") == '', 'empty and apostrophe-only input')
)");

    bahamut::lua::LuaHostStatus status = host.ExecuteScriptFile(script);

    BAHAMUT_REQUIRE(status.Succeeded(), "bahamut.nameKey should return the native lookup key");
}

TEST_CASE("Module override rejects invalid paths with a module error", "[common][module-override]")
{
    const fs::path        root = NewFixtureRoot("path_invalid");
    bahamut::lua::LuaHost host(root);

    const std::vector<std::string> invalidPaths = { "/abs/target", "C:/target", "../evil", "a/../b", "" };
    for (const std::string& invalidPath : invalidPaths)
    {
        const fs::path script = ScratchScriptPath("path_invalid", "register.lua");
        WriteFile(
            script,
            "local m = bahamut.module.new('path_invalid')\n"
            "m:override('" +
                invalidPath + "', 'getValue', function() end)\n");

        bahamut::lua::LuaHostStatus status = host.ExecuteScriptFile(script);

        const std::string expected =
            "bahamut.module 'path_invalid': invalid override path '" + invalidPath + "'";
        BAHAMUT_REQUIRE(!status.Succeeded(), "an invalid override path should raise an error");
        BAHAMUT_REQUIRE(
            status.message.find(expected) != std::string::npos,
            "the error should name the module and the invalid path");
    }
}

TEST_CASE("Module reload preserves override precedence", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("reload_precedence");
    WriteFile(root / "cached" / "target_p.lua", "function getValue() return 1 end\n");

    const fs::path moduleAScript = ScratchScriptPath("reload_precedence", "module_a.lua");
    WriteFile(
        moduleAScript,
        "local m = bahamut.module.new('precedence_a')\n"
        "m:override('cached/target_p', 'getValue', function() return super() * 2 end)\n");
    const fs::path moduleBScript = ScratchScriptPath("reload_precedence", "module_b.lua");
    WriteFile(
        moduleBScript,
        "local m = bahamut.module.new('precedence_b')\n"
        "m:override('cached/target_p', 'getValue', function() return super() + 5 end)\n");

    bahamut::lua::LuaHost host(root);
    static_cast<void>(host.ExecuteScriptFile(moduleAScript));
    static_cast<void>(host.ExecuteScriptFile(moduleBScript));
    static_cast<void>(host.LoadScriptCached("cached/target_p"));
    sol::function                   beforeResolved = host.ResolveFunctionFromScriptCache("cached/target_p", "getValue");
    bahamut::lua::LuaCallbackResult beforeReload   = host.CallFunctionWithResult(beforeResolved, {});

    static_cast<void>(host.ExecuteScriptFile(moduleAScript));
    static_cast<void>(host.DrainModuleDirtyTargets());
    static_cast<void>(host.LoadScriptCached("cached/target_p"));
    sol::function                   afterResolved = host.ResolveFunctionFromScriptCache("cached/target_p", "getValue");
    bahamut::lua::LuaCallbackResult afterReload   = host.CallFunctionWithResult(afterResolved, {});

    BAHAMUT_REQUIRE(ResultEquals(beforeReload, 7.0), "initial chain should evaluate base -> A(*2) -> B(+5) = 7");
    BAHAMUT_REQUIRE(ResultEquals(afterReload, 7.0), "reloading module A must keep its original chain position, not append it after B");
}

TEST_CASE("Module override rejects reusing one function object", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("fn_reuse");
    WriteFile(root / "cached" / "target_r1.lua", "function getValue() return 1 end\n");
    WriteFile(root / "cached" / "target_r2.lua", "function getValue() return 2 end\n");

    const fs::path reuseScript = ScratchScriptPath("fn_reuse", "reuse.lua");
    WriteFile(
        reuseScript,
        "local m = bahamut.module.new('fn_reuse')\n"
        "local shared = function() return super() + 10 end\n"
        "m:override('cached/target_r1', 'getValue', shared)\n"
        "m:override('cached/target_r2', 'getValue', shared)\n");

    bahamut::lua::LuaHost       host(root);
    bahamut::lua::LuaHostStatus status = host.ExecuteScriptFile(reuseScript);

    BAHAMUT_REQUIRE(!status.Succeeded(), "passing one function object to two override calls should error loudly");
    BAHAMUT_REQUIRE(status.message.find("fresh function") != std::string::npos, "the reuse error should tell the author to pass a fresh function per override");
}

TEST_CASE("Module override applies to an actor template path in any case", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("actor_template_case");
    WriteFile(
        root / "actor_templates" / "populace" / "CasedTemplate.lua",
        "local t = {}\n"
        "function t.getGreeting() return 5 end\n"
        "return t\n");

    bahamut::lua::LuaHost host(root);

    const fs::path registerScript = ScratchScriptPath("actor_template_case", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('actor_template_case')\n"
        "m:override('actor_templates/populace/casedtemplate', 'getGreeting', function() return super() + 10 end)\n");
    bahamut::lua::LuaHostStatus registerStatus = host.ExecuteScriptFile(registerScript);

    sol::function resolved =
        host.ResolveFunctionFromActorTemplate("actor_templates/populace/CasedTemplate", "getGreeting");
    bahamut::lua::LuaCallbackResult callResult = host.CallFunctionWithResult(resolved, {});

    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "lowercased actor-template path should register without error");
    BAHAMUT_REQUIRE(resolved.valid(), "ResolveFunctionFromActorTemplate should find the overridden function");
    BAHAMUT_REQUIRE(ResultEquals(callResult, 15.0), "a differently-cased override path must still chain onto the case-preserved template");
}

TEST_CASE("Module override actor template commit failure restores the earlier target", "[common][module-override]")
{
    const fs::path root = NewFixtureRoot("actor_commit_failure");
    WriteFile(
        root / "actor_templates" / "populace" / "FirstTemplate.lua",
        "local t = {}\n"
        "function t.getValue() return 1 end\n"
        "return t\n");
    WriteFile(
        root / "actor_templates" / "populace" / "LockedTemplate.lua",
        "local base = { getValue = function() return 2 end }\n"
        "return setmetatable({}, {\n"
        "    __index = base,\n"
        "    __newindex = function(t, key, value)\n"
        "        rawset(t, key, value)\n"
        "        error('locked actor template')\n"
        "    end,\n"
        "})\n");

    const fs::path registerScript = ScratchScriptPath("actor_commit_failure", "register.lua");
    WriteFile(
        registerScript,
        "local m = bahamut.module.new('actor_commit_failure')\n"
        "m:override('actor_templates/populace/FirstTemplate', 'getValue', function() return super() + 10 end)\n"
        "m:override('actor_templates/populace/LockedTemplate', 'getValue', function() return super() + 20 end)\n");

    bahamut::lua::LuaHost             host(root);
    const bahamut::lua::LuaHostStatus beginStatus =
        host.BeginModuleReload("actor_commit_failure_scope");
    const bahamut::lua::LuaHostStatus registerStatus =
        host.ExecuteScriptFile(registerScript);
    const bahamut::lua::LuaHostStatus commitStatus =
        host.CommitModuleReload("actor_commit_failure_scope");
    const bahamut::lua::LuaHostStatus abortStatus =
        host.AbortModuleReload("actor_commit_failure_scope");
    const bahamut::lua::LuaHostStatus followupBeginStatus =
        host.BeginModuleReload("actor_commit_followup");
    const bahamut::lua::LuaHostStatus followupAbortStatus =
        host.AbortModuleReload("actor_commit_followup");

    sol::function firstResolved = host.ResolveFunctionFromActorTemplate(
        "actor_templates/populace/FirstTemplate", "getValue");
    sol::function lockedResolved = host.ResolveFunctionFromActorTemplate(
        "actor_templates/populace/LockedTemplate", "getValue");
    const bahamut::lua::LuaCallbackResult firstResult =
        host.CallFunctionWithResult(firstResolved, {});
    const bahamut::lua::LuaCallbackResult lockedResult =
        host.CallFunctionWithResult(lockedResolved, {});
    const std::optional<std::string> registeredName =
        host.GetGlobalString("bahamut.module._byName.actor_commit_failure.name");

    BAHAMUT_REQUIRE(beginStatus.Succeeded(), "actor-template transaction should begin");
    BAHAMUT_REQUIRE(registerStatus.Succeeded(), "actor-template registrations should stage");
    BAHAMUT_REQUIRE((!commitStatus.Succeeded() && commitStatus.message.find("locked actor template") != std::string::npos), "a commit-time actor-template failure should be reported");
    BAHAMUT_REQUIRE(abortStatus.Succeeded(), "the failed actor-template transaction should abort");
    BAHAMUT_REQUIRE((followupBeginStatus.Succeeded() && followupAbortStatus.Succeeded()), "abort should clear the failed transaction stage");
    BAHAMUT_REQUIRE(ResultEquals(firstResult, 1.0), "a commit failure should restore an earlier actor-template target");
    BAHAMUT_REQUIRE(ResultEquals(lockedResult, 2.0), "a commit failure should leave the rejecting actor-template target unchanged");
    BAHAMUT_REQUIRE(!registeredName.has_value(), "a commit failure should not publish the staged module object");
}

} // namespace
