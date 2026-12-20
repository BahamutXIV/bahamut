#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include <sol/sol.hpp>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "lua/lua_cache.h"
#include "lua/lua_filewatcher.h"
#include "lua/lua_host.h"
#include "lua/lua_reloader.h"
#include "settings.h"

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

void WriteFile(const fs::path& path, std::string_view contents)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

bool SetupFixture(const fs::path& fixtureRoot)
{
    std::error_code errorCode;
    fs::remove_all(fixtureRoot, errorCode);
    const fs::path scriptsRoot = fixtureRoot / "scripts";
    fs::create_directories(scriptsRoot / "enum", errorCode);
    fs::create_directories(scriptsRoot / "globals", errorCode);
    if (errorCode)
    {
        std::cerr << "fixture create_directories failed: " << errorCode.message() << '\n';
        return false;
    }

    WriteFile(
        scriptsRoot / "enum" / "default_actor.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.defaultActor = { TEST = \"TestActor\" }\n");

    const fs::path realGlobals = RealScriptsRoot() / "globals";
    fs::copy_file(
        realGlobals / "npc_registry.lua",
        scriptsRoot / "globals" / "npc_registry.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    if (errorCode)
    {
        std::cerr << "copy npc_registry.lua failed: " << errorCode.message() << '\n';
        return false;
    }
    fs::create_directories(scriptsRoot / "globals" / "interaction", errorCode);
    fs::create_directories(scriptsRoot / "globals" / "interaction" / "actions", errorCode);
    for (const auto dependency : { "container.lua", "vars.lua", "action_parser.lua", "actions/action.lua", "actions/event.lua", "actions/message.lua", "actions/noaction.lua", "actions/lambdaaction.lua", "actions/sequence.lua" })
    {
        fs::copy_file(realGlobals / "interaction" / dependency,
                      scriptsRoot / "globals" / "interaction" / dependency,
                      fs::copy_options::overwrite_existing,
                      errorCode);
        if (errorCode)
        {
            return false;
        }
    }
    fs::copy_file(
        realGlobals / "interaction" / "actor_base.lua",
        scriptsRoot / "globals" / "interaction" / "actor_base.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    fs::copy_file(
        realGlobals / "director.lua",
        scriptsRoot / "globals" / "director.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    fs::copy_file(
        realGlobals / "interaction" / "quest.lua",
        scriptsRoot / "globals" / "interaction" / "quest.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    if (errorCode)
    {
        std::cerr << "copy quest interaction globals failed: " << errorCode.message() << '\n';
        return false;
    }

    return true;
}

void TeardownFixture(const fs::path& fixtureRoot)
{
    std::error_code errorCode;
    fs::remove_all(fixtureRoot, errorCode);
}

TEST_CASE("Lua file watcher detects add modify and remove", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestFilewatcherDetectsAddModifyRemove");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    std::error_code errorCode;
    const fs::path  watchRoot = fixtureRoot / "watcher_scripts";
    fs::remove_all(watchRoot, errorCode);
    fs::create_directories(watchRoot / "zones" / "Watched", errorCode);

    bahamut::lua::LuaFilewatcher watcher(std::vector<fs::path>{ watchRoot });

    watcher.PollOnce();
    auto       seed      = watcher.DrainEvents();
    const bool seedClean = seed.empty();

    const fs::path target = watchRoot / "zones" / "Watched" / "DefaultActions.lua";
    WriteFile(target, "-- v1\n");
    watcher.PollOnce();
    auto       added = watcher.DrainEvents();
    const bool detectedAdd =
        added.size() == 1 && added[0].kind == bahamut::lua::FileChangeKind::Added && added[0].path == target;

    WriteFile(target, "-- v2\n");
    const auto bumped =
        fs::last_write_time(target) + std::chrono::seconds(2);
    fs::last_write_time(target, bumped, errorCode);
    watcher.PollOnce();
    auto       modified = watcher.DrainEvents();
    const bool detectedModify =
        modified.size() == 1 && modified[0].kind == bahamut::lua::FileChangeKind::Modified;

    fs::remove(target, errorCode);
    watcher.PollOnce();
    auto       removed = watcher.DrainEvents();
    const bool detectedRemove =
        removed.size() == 1 && removed[0].kind == bahamut::lua::FileChangeKind::Removed;

    fs::remove_all(watchRoot, errorCode);

    BAHAMUT_REQUIRE(seedClean, "Filewatcher should not emit events for initial snapshot");
    BAHAMUT_REQUIRE(detectedAdd, "Filewatcher should report Added on new file");
    BAHAMUT_REQUIRE(detectedModify, "Filewatcher should report Modified on mtime change");
    BAHAMUT_REQUIRE(detectedRemove, "Filewatcher should report Removed on deletion");
}

TEST_CASE("Lua reloader cancels parked coroutines", "[common][lua-hot-reload]")
{
    const fs::path                                         scriptsRoot = RealScriptsRoot();
    bahamut::lua::LuaHost                                  host(scriptsRoot);
    const std::array<bahamut::lua::LuaCallbackArgument, 1> waitArguments = {
        bahamut::lua::LuaCallbackArgument::Number(1.0)
    };
    const bahamut::lua::LuaCoroutineResult started =
        host.StartGlobalCoroutine("wait", waitArguments);
    BAHAMUT_REQUIRE((started.Succeeded() && !started.completed && started.coroutineId != 0), "reloader cancellation fixture should park a coroutine");

    bahamut::lua::LuaReloader           reloader(host, scriptsRoot);
    const bahamut::lua::FileChangeEvent event{
        scriptsRoot / "globals" / "npc_registry.lua",
        bahamut::lua::FileChangeKind::Modified
    };
    const bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    std::size_t       secondCancellationCallbacks = 0;
    const std::size_t secondCancellation          = host.CancelCoroutinesBeforeGeneration(
        host.ScriptGeneration() + 1,
        [&](std::uint64_t, std::string_view)
        {
            ++secondCancellationCallbacks;
        });
    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Reloaded, "reloader cancellation fixture should reload the changed script");
    BAHAMUT_REQUIRE(!host.HasCoroutine(started.coroutineId), "reloading should cancel every parked coroutine");
    BAHAMUT_REQUIRE((secondCancellation == 0 && secondCancellationCallbacks == 0), "a reloaded coroutine should be cancelled exactly once");
}

TEST_CASE("Lua reloader refreshes zone defaults", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderRefreshesZoneDefaults");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    const fs::path  zoneDir     = scriptsRoot / "zones" / "Reload_Town";
    std::error_code errorCode;
    fs::create_directories(zoneDir, errorCode);
    const fs::path defaultsPath = zoneDir / "DefaultActions.lua";

    WriteFile(
        defaultsPath,
        "bahamut.npc.loadZoneDefaults({\n"
        "    zoneIds = { 133 },\n"
        "    actor = bahamut.defaultActor.TEST,\n"
        "    talk = { Original = \"defaultTalkWithOriginal_001\" },\n"
        "})\n");

    bahamut::lua::LuaHost host(scriptsRoot);
    static_cast<void>(host.EnsureZoneLoaded("Reload_Town"));

    std::optional<std::string> originalBefore = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].original.defaultTalk.eventName");

    WriteFile(
        defaultsPath,
        "bahamut.npc.loadZoneDefaults({\n"
        "    zoneIds = { 133 },\n"
        "    actor = bahamut.defaultActor.TEST,\n"
        "    talk = { Renamed = \"defaultTalkWithRenamed_001\" },\n"
        "})\n");

    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent event{
        defaultsPath, bahamut::lua::FileChangeKind::Modified
    };
    bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    std::optional<std::string> originalAfter = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].original.defaultTalk.eventName");
    std::optional<std::string> renamedAfter = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].renamed.defaultTalk.eventName");

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE((originalBefore.has_value() && *originalBefore == "defaultTalkWithOriginal_001"), "Initial DefaultActions.lua should register Original entry");
    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Reloaded, "Reloader should report Reloaded action for modified DefaultActions.lua");
    BAHAMUT_REQUIRE(result.sourcePath == "scripts/zones/Reload_Town/DefaultActions.lua", "Reloader result should carry repo-relative source path");
    BAHAMUT_REQUIRE(!originalAfter.has_value(), "Original entry should disappear after reload of edited DefaultActions.lua");
    BAHAMUT_REQUIRE((renamedAfter.has_value() && *renamedAfter == "defaultTalkWithRenamed_001"), "Renamed entry should appear after reload");
}

TEST_CASE("Lua reloader clears zone defaults when the file is removed", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderClearsZoneOnRemove");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    const fs::path  zoneDir     = scriptsRoot / "zones" / "Reload_Town";
    std::error_code errorCode;
    fs::create_directories(zoneDir, errorCode);
    const fs::path defaultsPath = zoneDir / "DefaultActions.lua";

    WriteFile(
        defaultsPath,
        "bahamut.npc.loadZoneDefaults({\n"
        "    zoneIds = { 133 },\n"
        "    actor = bahamut.defaultActor.TEST,\n"
        "    talk = { Doomed = \"defaultTalkWithDoomed_001\" },\n"
        "})\n");

    bahamut::lua::LuaHost host(scriptsRoot);
    static_cast<void>(host.EnsureZoneLoaded("Reload_Town"));

    std::optional<std::string> doomedBefore = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].doomed.defaultTalk.eventName");

    fs::remove(defaultsPath, errorCode);

    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent event{
        defaultsPath, bahamut::lua::FileChangeKind::Removed
    };
    bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    std::optional<std::string> doomedAfter = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].doomed.defaultTalk.eventName");

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE((doomedBefore.has_value() && *doomedBefore == "defaultTalkWithDoomed_001"), "Initial DefaultActions.lua should register Doomed entry");
    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Cleared, "Reloader should report Cleared action on file removal");
    BAHAMUT_REQUIRE(!doomedAfter.has_value(), "Removed DefaultActions.lua should drop Doomed from registry");
}

TEST_CASE("Lua reloader failure clears the quest routes and zone defaults", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderFailureClearsQuestAndZoneDefaults");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot     = fixtureRoot / "scripts";
    const fs::path  interactionRoot = scriptsRoot / "globals" / "interaction";
    const fs::path  failedQuestPath = scriptsRoot / "quests" / "reload_failure.lua";
    std::error_code errorCode;
    fs::create_directories(interactionRoot, errorCode);
    fs::create_directories(failedQuestPath.parent_path(), errorCode);
    fs::copy_file(
        RealScriptsRoot() / "globals" / "interaction" / "quest_dispatch.lua",
        interactionRoot / "quest_dispatch.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    {
        INFO("copy quest_dispatch.lua failed: " << errorCode.message());
        REQUIRE(!errorCode);
    }

    WriteFile(failedQuestPath, "-- initially empty\n");
    bahamut::lua::LuaHost host(scriptsRoot);

    WriteFile(
        failedQuestPath,
        "local quest = Quest:new(990010, 'ReloadFailureDirector')\n"
        "bahamut.questDispatch.registerSection(quest, { priority = bahamut.questPriority.DEFAULT }, 133, "
        "'ReloadFailureQuestNpc', {})\n"
        "bahamut.npc.loadZoneDefaults({\n"
        "    zoneIds = { 133 },\n"
        "    actor = bahamut.defaultActor.TEST,\n"
        "    talk = { ReloadFailureDefault = "
        "\"defaultTalkWithReloadFailure_001\" },\n"
        "})\n"
        "error('reload failure cleanup probe')\n");

    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent event{
        failedQuestPath, bahamut::lua::FileChangeKind::Modified
    };
    bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    const std::optional<std::string> routeSource = host.GetGlobalString(
        "bahamut.questDispatch._sections[133].reloadfailurequestnpc[1]._source");
    const std::optional<std::string> defaultEvent = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].reloadfailuredefault.defaultTalk.eventName");
    const std::optional<double> questId = host.GetGlobalNumber(
        "bahamut.quest._byQuestId[990010].questId");
    const std::optional<std::string> directorPath = host.GetGlobalString(
        "bahamut.director._byClassPath.ReloadFailureDirector.directorClassPath");

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Failed, "A failed quest reload should report Failed");
    BAHAMUT_REQUIRE(!routeSource.has_value(), "A failed quest reload should clear all quest routes from its source");
    BAHAMUT_REQUIRE(!defaultEvent.has_value(), "A failed quest reload should clear all zone defaults from its source");
    BAHAMUT_REQUIRE(!questId.has_value(), "A failed quest reload should clear its quest id index");
    BAHAMUT_REQUIRE(!directorPath.has_value(), "A failed quest reload should clear its director index");
}

TEST_CASE("Lua reloader skips command files", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderSkipsCommandFiles");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    std::error_code errorCode;
    fs::create_directories(scriptsRoot / "commands", errorCode);
    const fs::path commandPath = scriptsRoot / "commands" / "TestCommand.lua";

    WriteFile(commandPath, "-- placeholder command\n");

    bahamut::lua::LuaHost         host(scriptsRoot);
    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent event{
        commandPath, bahamut::lua::FileChangeKind::Modified
    };
    bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Skipped, "Reloader should skip commands/* files (lazy at runtime)");
}

TEST_CASE("Lua reloader skips action files", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderSkipsActionFiles");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    std::error_code errorCode;
    fs::create_directories(scriptsRoot / "actions", errorCode);
    const fs::path actionPath = scriptsRoot / "actions" / "TestAction.lua";

    WriteFile(actionPath, "-- placeholder action\n");

    bahamut::lua::LuaHost         host(scriptsRoot);
    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent event{
        actionPath, bahamut::lua::FileChangeKind::Modified
    };
    bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Skipped, "Reloader should skip actions/* files (lazy at runtime)");
}

TEST_CASE("Lua reloader refuses mob behavior declarations until restart", "[common][lua-hot-reload][mob-behavior]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderRefusesMobBehaviors");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    std::error_code errorCode;
    fs::create_directories(scriptsRoot / "data", errorCode);
    fs::create_directories(scriptsRoot / "globals" / "mobs", errorCode);
    const fs::path dataPath     = scriptsRoot / "data" / "mob_behaviors.lua";
    const fs::path behaviorPath = scriptsRoot / "globals" / "mobs" / "behavior.lua";
    WriteFile(dataPath, "bahamut = bahamut or {}\n");
    WriteFile(behaviorPath, "bahamut = bahamut or {}\n");

    bahamut::lua::LuaHost     host(scriptsRoot);
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);
    const auto                dataResult     = reloader.ReloadFile({ dataPath, bahamut::lua::FileChangeKind::Modified });
    const auto                behaviorResult = reloader.ReloadFile({ behaviorPath, bahamut::lua::FileChangeKind::Modified });

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE(dataResult.action == bahamut::lua::LuaReloadAction::Skipped, "Mob behavior data is read once at startup");
    BAHAMUT_REQUIRE(behaviorResult.action == bahamut::lua::LuaReloadAction::Skipped, "Mob behavior registrations are read once at startup");
    CHECK(dataResult.detail.find("restart") != std::string::npos);
}

TEST_CASE("Lua host tick applies file changes when hot reload is enabled", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestHostTickAppliesFileChanges");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    const fs::path  zoneDir     = scriptsRoot / "zones" / "Tick_Town";
    std::error_code errorCode;
    fs::create_directories(zoneDir, errorCode);
    const fs::path defaultsPath = zoneDir / "DefaultActions.lua";

    WriteFile(
        defaultsPath,
        "bahamut.npc.loadZoneDefaults({\n"
        "    zoneIds = { 133 },\n"
        "    actor = bahamut.defaultActor.TEST,\n"
        "    talk = { TickV1 = \"defaultTalkWithTickV1_001\" },\n"
        "})\n");

    bahamut::lua::LuaHost host(scriptsRoot);
    static_cast<void>(host.EnsureZoneLoaded("Tick_Town"));

    const bool initialDisabled = !host.IsHotReloadEnabled();

    host.EnableHotReload(true);
    const bool nowEnabled = host.IsHotReloadEnabled();

    const std::size_t emptyTick = host.Tick();

    WriteFile(
        defaultsPath,
        "bahamut.npc.loadZoneDefaults({\n"
        "    zoneIds = { 133 },\n"
        "    actor = bahamut.defaultActor.TEST,\n"
        "    talk = { TickV2 = \"defaultTalkWithTickV2_001\" },\n"
        "})\n");
    const auto bumped =
        fs::last_write_time(defaultsPath) + std::chrono::seconds(2);
    fs::last_write_time(defaultsPath, bumped, errorCode);

    std::size_t applied = 0;
    const auto  deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);
    while (applied == 0 && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        applied = host.Tick();
    }

    std::optional<std::string> v1After = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].tickv1.defaultTalk.eventName");
    std::optional<std::string> v2After = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].tickv2.defaultTalk.eventName");

    host.EnableHotReload(false);
    const bool offAfterDisable = !host.IsHotReloadEnabled();

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE(initialDisabled, "Hot reload should be disabled by default");
    BAHAMUT_REQUIRE(nowEnabled, "EnableHotReload(true) should turn the watcher on");
    BAHAMUT_REQUIRE(emptyTick == 0, "Tick with no pending changes should be a no-op");
    BAHAMUT_REQUIRE(applied >= 1, "Tick should drain the modify event after the watcher poll");
    BAHAMUT_REQUIRE(!v1After.has_value(), "Hot-reload should clear the pre-edit TickV1 entry");
    BAHAMUT_REQUIRE((v2After.has_value() && *v2After == "defaultTalkWithTickV2_001"), "Hot-reload should install the post-edit TickV2 entry");
    BAHAMUT_REQUIRE(offAfterDisable, "EnableHotReload(false) should stop the watcher");
}

TEST_CASE("Lua file watcher watches multiple roots", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestFilewatcherWatchesMultipleRoots");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    std::error_code errorCode;
    const fs::path  rootA = fixtureRoot / "multi_root_a";
    const fs::path  rootB = fixtureRoot / "multi_root_b";
    fs::remove_all(rootA, errorCode);
    fs::remove_all(rootB, errorCode);
    fs::create_directories(rootA, errorCode);
    fs::create_directories(rootB, errorCode);

    bahamut::lua::LuaFilewatcher watcher(std::vector<fs::path>{ rootA, rootB });

    watcher.PollOnce();
    auto       seed      = watcher.DrainEvents();
    const bool seedClean = seed.empty();

    const fs::path target = rootB / "second_root_file.lua";
    WriteFile(target, "-- second root\n");
    watcher.PollOnce();
    auto       added = watcher.DrainEvents();
    const bool detectedAddInSecondRoot =
        added.size() == 1 && added[0].kind == bahamut::lua::FileChangeKind::Added && added[0].path == target;

    WriteFile(target, "-- second root v2\n");
    const auto bumped = fs::last_write_time(target) + std::chrono::seconds(2);
    fs::last_write_time(target, bumped, errorCode);
    watcher.PollOnce();
    auto       modified = watcher.DrainEvents();
    const bool detectedModifyInSecondRoot =
        modified.size() == 1 && modified[0].kind == bahamut::lua::FileChangeKind::Modified && modified[0].path == target;

    fs::remove_all(rootA, errorCode);
    fs::remove_all(rootB, errorCode);

    BAHAMUT_REQUIRE(seedClean, "Multi-root filewatcher should not emit events for initial empty snapshot");
    BAHAMUT_REQUIRE(detectedAddInSecondRoot, "Multi-root filewatcher should report Added for a file in the second root");
    BAHAMUT_REQUIRE(detectedModifyInSecondRoot, "Multi-root filewatcher should report Modified for a file in the second root");
}

TEST_CASE("Lua reloader re-executes a modified module and drains its overrides", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderModulesBranchReexecutesAndDrains");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    std::error_code errorCode;
    const fs::path  repoRoot = fixtureRoot / "modules_branch_repo";
    fs::remove_all(repoRoot, errorCode);
    const fs::path scriptsRoot = repoRoot / "scripts";
    const fs::path modulesRoot = repoRoot / "modules";
    fs::create_directories(scriptsRoot / "globals", errorCode);
    fs::create_directories(scriptsRoot / "cached", errorCode);
    fs::create_directories(modulesRoot / "mymod", errorCode);

    fs::copy_file(
        RealModulesRoot() / "module_utils.lua",
        scriptsRoot / "globals" / "module.lua",
        fs::copy_options::overwrite_existing,
        errorCode);

    WriteFile(scriptsRoot / "cached" / "target.lua", "function getValue() return 1 end\n");

    const fs::path initPath = modulesRoot / "mymod" / "init.lua";
    WriteFile(
        initPath,
        "local m = bahamut.module.new('mymod')\n"
        "m:override('cached/target', 'getValue', function() return super() + 10 end)\n");

    WriteFile(modulesRoot / "init.txt", "mymod\n");

    bahamut::lua::LuaHost     host(scriptsRoot);
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);

    bahamut::lua::FileChangeEvent modifiedEvent{ initPath, bahamut::lua::FileChangeKind::Modified };
    bahamut::lua::LuaReloadResult modifiedResult = reloader.ReloadFile(modifiedEvent);

    static_cast<void>(host.LoadScriptCached("cached/target"));
    sol::function                   getValueFn = host.ResolveFunctionFromScriptCache("cached/target", "getValue");
    bahamut::lua::LuaCallbackResult callResult = host.CallFunctionWithResult(getValueFn, {});

    const fs::path dataPath = modulesRoot / "mymod" / "init.txt";
    WriteFile(dataPath, "not lua\n");
    bahamut::lua::FileChangeEvent dataEvent{ dataPath, bahamut::lua::FileChangeKind::Modified };
    bahamut::lua::LuaReloadResult dataResult = reloader.ReloadFile(dataEvent);

    bahamut::lua::FileChangeEvent removedEvent{ initPath, bahamut::lua::FileChangeKind::Removed };
    bahamut::lua::LuaReloadResult removedResult = reloader.ReloadFile(removedEvent);

    fs::remove_all(repoRoot, errorCode);

    BAHAMUT_REQUIRE(modifiedResult.action == bahamut::lua::LuaReloadAction::Reloaded, "modules/*.lua Modified event should report Reloaded");
    BAHAMUT_REQUIRE((callResult.Succeeded() && callResult.returnValues.size() == 1 && callResult.returnValues[0].numberValue == 11.0), "re-executed module init.lua should re-register and reapply its override");
    BAHAMUT_REQUIRE(dataResult.action == bahamut::lua::LuaReloadAction::Skipped, "non-.lua file under modules/ should be a no-op (default Skipped action)");
    BAHAMUT_REQUIRE(dataResult.detail == "module data or manifest changed; restart to apply", "non-.lua file under modules/ should carry the restart-required detail");
    BAHAMUT_REQUIRE(removedResult.action == bahamut::lua::LuaReloadAction::Cleared, "modules/*.lua Removed event should report Cleared");
    BAHAMUT_REQUIRE(removedResult.detail == "module file removed; restart to unload", "modules/*.lua Removed event should carry the restart-required detail");
}

TEST_CASE("Lua reloader rolls back a failed module re-execution", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderModuleFailureRollsBack");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    std::error_code errorCode;
    const fs::path  repoRoot = fixtureRoot / "modules_rollback_repo";
    fs::remove_all(repoRoot, errorCode);
    const fs::path scriptsRoot = repoRoot / "scripts";
    const fs::path modulesRoot = repoRoot / "modules";
    fs::create_directories(scriptsRoot / "globals", errorCode);
    fs::create_directories(scriptsRoot / "cached", errorCode);
    fs::create_directories(modulesRoot / "rbmod", errorCode);

    fs::copy_file(
        RealModulesRoot() / "module_utils.lua",
        scriptsRoot / "globals" / "module.lua",
        fs::copy_options::overwrite_existing,
        errorCode);

    WriteFile(scriptsRoot / "cached" / "rb_target.lua", "function getValue() return 1 end\n");
    WriteFile(scriptsRoot / "cached" / "rb_new_target.lua", "function getValue() return 2 end\n");

    const fs::path initPath = modulesRoot / "rbmod" / "init.lua";
    WriteFile(
        initPath,
        "local m = bahamut.module.new('rb_logical_name')\n"
        "m.revision = 'v1'\n"
        "m:override('cached/rb_target', 'getValue', function() return super() + 10 end)\n");

    WriteFile(modulesRoot / "init.txt", "rbmod\n");

    bahamut::lua::LuaHost     host(scriptsRoot);
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);

    bahamut::lua::FileChangeEvent initialEvent{ initPath, bahamut::lua::FileChangeKind::Modified };
    bahamut::lua::LuaReloadResult initialResult = reloader.ReloadFile(initialEvent);

    static_cast<void>(host.LoadScriptCached("cached/rb_target"));
    sol::function                    rbGetValueFn  = host.ResolveFunctionFromScriptCache("cached/rb_target", "getValue");
    bahamut::lua::LuaCallbackResult  beforeFailure = host.CallFunctionWithResult(rbGetValueFn, {});
    const std::optional<std::string> revisionBeforeFailure =
        host.GetGlobalString("bahamut.module._byName.rb_logical_name.revision");

    WriteFile(
        initPath,
        "local m = bahamut.module.new('rb_logical_name')\n"
        "m.revision = 'v2'\n"
        "m:override('cached/rb_target', 'getValue', function() return super() + 100 end)\n"
        "m:override('cached/rb_new_target', 'getValue', function() return super() + 1000 end)\n"
        "error('rbmod broken revision')\n");
    bahamut::lua::FileChangeEvent brokenEvent{ initPath, bahamut::lua::FileChangeKind::Modified };
    bahamut::lua::LuaReloadResult brokenResult = reloader.ReloadFile(brokenEvent);

    static_cast<void>(host.LoadScriptCached("cached/rb_target"));
    sol::function                    rbGetValueFnAfter = host.ResolveFunctionFromScriptCache("cached/rb_target", "getValue");
    bahamut::lua::LuaCallbackResult  afterFailure      = host.CallFunctionWithResult(rbGetValueFnAfter, {});
    const std::optional<std::string> revisionAfterFailure =
        host.GetGlobalString("bahamut.module._byName.rb_logical_name.revision");

    static_cast<void>(host.LoadScriptCached("cached/rb_new_target"));
    sol::function rbNewGetValueFn =
        host.ResolveFunctionFromScriptCache("cached/rb_new_target", "getValue");
    bahamut::lua::LuaCallbackResult newTargetAfterFailure =
        host.CallFunctionWithResult(rbNewGetValueFn, {});

    fs::remove_all(repoRoot, errorCode);

    BAHAMUT_REQUIRE(initialResult.action == bahamut::lua::LuaReloadAction::Reloaded, "initial module load should report Reloaded");
    BAHAMUT_REQUIRE((beforeFailure.Succeeded() && beforeFailure.returnValues.size() == 1 && beforeFailure.returnValues[0].numberValue == 11.0), "working revision should apply its +10 override");
    BAHAMUT_REQUIRE((revisionBeforeFailure.has_value() && *revisionBeforeFailure == "v1"), "working revision should publish its module object");
    BAHAMUT_REQUIRE(brokenResult.action == bahamut::lua::LuaReloadAction::Failed, "a failed module re-exec should report Failed, not Reloaded");
    BAHAMUT_REQUIRE((!brokenResult.detail.empty() && brokenResult.detail.find("rbmod broken revision") != std::string::npos), "the Failed result should carry the script error in detail");
    BAHAMUT_REQUIRE((afterFailure.Succeeded() && afterFailure.returnValues.size() == 1 && afterFailure.returnValues[0].numberValue == 11.0), "after a failed reload the pre-reload +10 override must still be effective, not the partial +100 and not bare base");
    BAHAMUT_REQUIRE((revisionAfterFailure.has_value() && *revisionAfterFailure == "v1"), "a failed reload must preserve the previous logical module object even when its folder name differs");
    BAHAMUT_REQUIRE((newTargetAfterFailure.Succeeded() && newTargetAfterFailure.returnValues.size() == 1 && newTargetAfterFailure.returnValues[0].numberValue == 2.0), "a failed reload must not publish an override for a newly introduced target");
}

TEST_CASE("Lua file watcher all-files root emits non-Lua events", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestFilewatcherAllFilesRootEmitsNonLua");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    std::error_code errorCode;
    const fs::path  luaRoot = fixtureRoot / "allfiles_lua_root";
    const fs::path  allRoot = fixtureRoot / "allfiles_all_root";
    fs::remove_all(luaRoot, errorCode);
    fs::remove_all(allRoot, errorCode);
    fs::create_directories(luaRoot, errorCode);
    fs::create_directories(allRoot, errorCode);

    bahamut::lua::LuaFilewatcher watcher(
        std::vector<bahamut::lua::WatchRoot>{
            bahamut::lua::WatchRoot{ luaRoot, false },
            bahamut::lua::WatchRoot{ allRoot, true } });

    watcher.PollOnce();
    static_cast<void>(watcher.DrainEvents());

    WriteFile(luaRoot / "ignored.txt", "not lua\n");
    WriteFile(allRoot / "init.txt", "mymod\n");
    watcher.PollOnce();
    auto events = watcher.DrainEvents();

    const bool onlyManifestEvent =
        events.size() == 1 &&
        events[0].kind == bahamut::lua::FileChangeKind::Added &&
        events[0].path == allRoot / "init.txt";

    fs::remove_all(luaRoot, errorCode);
    fs::remove_all(allRoot, errorCode);

    BAHAMUT_REQUIRE(onlyManifestEvent, "an all-files root should emit non-.lua events while a lua-only root stays filtered");
}

TEST_CASE("Lua reloader refreshes a settings file and clears the cache", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestReloaderRefreshesSettingsFileAndClearsCache");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    std::error_code errorCode;
    const fs::path  root = fixtureRoot / "settings_reload_repo";
    fs::remove_all(root, errorCode);
    const fs::path scriptsRoot = root / "scripts";
    fs::create_directories(scriptsRoot / "enum", errorCode);
    fs::create_directories(root / "settings" / "default", errorCode);

    const fs::path settingsFile = root / "settings" / "default" / "example.lua";
    WriteFile(
        settingsFile,
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.example = { VALUE = 1 }\n");

    bahamut::settings::Init(root);

    bahamut::lua::LuaHost host(scriptsRoot);
    bahamut::settings::Publish(host.RawState());

    sol::state_view stateView(host.RawState());
    stateView.script(
        "function settingsReloadWait(seconds) "
        "return coroutine.yield('_WAIT_TIME', seconds) end");

    const std::array<bahamut::lua::LuaCallbackArgument, 1> waitArguments = {
        bahamut::lua::LuaCallbackArgument::Number(1.0)
    };
    const bahamut::lua::LuaCoroutineResult parked =
        host.StartGlobalCoroutine("settingsReloadWait", waitArguments);

    sol::table exampleTableBeforeReload = stateView["bahamut"]["settings"]["example"];

    bahamut::lua::LuaCache cache;
    sol::function          probeFunction = stateView.script("return function() return 1 end");
    cache.Store("probe::key", sol::reference(probeFunction));

    bool                      callbackFired = false;
    bahamut::lua::LuaReloader reloader(
        host,
        scriptsRoot,
        &cache,
        [&callbackFired]()
        {
            callbackFired = true;
        });

    WriteFile(
        settingsFile,
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.example = { VALUE = 2 }\n");

    bahamut::lua::FileChangeEvent event{ settingsFile, bahamut::lua::FileChangeKind::Modified };
    bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    const bool settingsMapSawEdit = bahamut::settings::Get<double>("example.VALUE") == 2.0;
    const bool tableUpdatedInPlace =
        exampleTableBeforeReload.valid() &&
        exampleTableBeforeReload.get<double>("VALUE") == 2.0;
    const bool cacheCleared = cache.FindEntry("probe::key") == nullptr;
    const bool parkedSurvived =
        parked.Succeeded() && !parked.completed && parked.coroutineId != 0 &&
        host.HasCoroutine(parked.coroutineId);
    if (parked.coroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(parked.coroutineId));
    }

    fs::remove_all(root, errorCode);

    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Reloaded, "settings/ reload should report Reloaded");
    BAHAMUT_REQUIRE(settingsMapSawEdit, "settings::Get should see the edited value after a settings/ reload");
    BAHAMUT_REQUIRE(tableUpdatedInPlace, "the published domain table held before reload should reflect the edit in place");
    BAHAMUT_REQUIRE(cacheCleared, "an installed LuaCache should be cleared by a settings/ reload");
    BAHAMUT_REQUIRE(parkedSurvived, "settings reload should not cancel parked Lua coroutines");
    BAHAMUT_REQUIRE(callbackFired, "the onSettingsReloaded callback should fire after a settings/ reload");
}

TEST_CASE("Explicit global reload stays contained to the globals directory", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestExplicitGlobalReloadStaysContained");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path scriptsRoot = fixtureRoot / "scripts";
    const fs::path globalsRoot = scriptsRoot / "globals";
    const fs::path probePath   = globalsRoot / "reload_probe.lua";
    WriteFile(probePath, "explicitReloadProbe = 1\n");

    bahamut::lua::LuaHost host(scriptsRoot);
    WriteFile(probePath, "explicitReloadProbe = 2\n");
    const bahamut::lua::LuaHostStatus valid =
        host.ReloadScriptFile("globals/reload_probe.lua");
    const std::optional<double> reloaded = host.GetGlobalNumber("explicitReloadProbe");

    std::error_code errorCode;
    const fs::path  outsidePath = fixtureRoot / "outside.lua";
    WriteFile(outsidePath, "explicitReloadEscape = true\n");
    fs::create_directories(globalsRoot / "nested", errorCode);
    WriteFile(globalsRoot / "nested" / "probe.lua", "explicitReloadEscape = true\n");
    fs::create_symlink(outsidePath, globalsRoot / "linked.lua", errorCode);
    const bool symlinkCreated = !errorCode;

    const auto rejected = [&host](std::string_view path)
    {
        const bahamut::lua::LuaHostStatus status = host.ReloadScriptFile(path);
        return status.error == bahamut::lua::LuaHostError::ScriptResolveFailed &&
               status.resolveError == bahamut::lua::LuaScriptResolveError::UnsafePath;
    };

    const bool parentRejected   = rejected("globals/../outside.lua");
    const bool absoluteRejected = rejected(outsidePath.generic_string());
    const bool nestedRejected   = rejected("globals/nested/probe.lua");
    const bool caseRejected     = rejected("Globals/reload_probe.lua");
    const bool symlinkRejected  = !symlinkCreated || rejected("globals/linked.lua");

    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE(valid.Succeeded(), "A direct scripts/globals file should reload");
    BAHAMUT_REQUIRE((reloaded.has_value() && *reloaded == 2.0), "Explicit reload should execute the requested direct globals file");
    BAHAMUT_REQUIRE(parentRejected, "Explicit reload should reject parent traversal");
    BAHAMUT_REQUIRE(absoluteRejected, "Explicit reload should reject absolute paths");
    BAHAMUT_REQUIRE(nestedRejected, "Explicit reload should reject nested globals paths");
    BAHAMUT_REQUIRE(caseRejected, "Explicit reload should reject a case-variant globals root");
    BAHAMUT_REQUIRE(symlinkRejected, "Explicit reload should reject a symlink escape");
}

TEST_CASE("Explicit content reload stays contained to the content directories", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestExplicitContentReloadStaysContained");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));

    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    std::error_code errorCode;
    fs::copy_file(
        RealScriptsRoot() / "globals" / "interaction" / "quest_dispatch.lua",
        scriptsRoot / "globals" / "interaction" / "quest_dispatch.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    {
        INFO("copy quest_dispatch.lua failed: " << errorCode.message());
        REQUIRE(!errorCode);
    }

    const fs::path questPath    = scriptsRoot / "quests" / "nested" / "reload_ok.lua";
    const fs::path instancePath = scriptsRoot / "instances" / "quests" / "Zone" / "probe.lua";
    const fs::path directorPath = scriptsRoot / "directors" / "Sub" / "probe.lua";
    for (const fs::path& path : { questPath, instancePath, directorPath })
    {
        fs::create_directories(path.parent_path(), errorCode);
        REQUIRE(!errorCode);
    }
    WriteFile(questPath, "-- initially empty\n");
    // Returned-table scripts, cached the way a content run loads them.
    WriteFile(instancePath, "return { value = function() return 1 end }\n");
    WriteFile(directorPath, "return { value = function() return 1 end }\n");

    bahamut::lua::LuaHost host(scriptsRoot);

    // A quest reload clears what the old file registered and registers the new one.
    WriteFile(questPath, "Quest:new(990020, 'ReloadQuestOld')\n");
    const bahamut::lua::LuaHostStatus firstQuest = host.ReloadScriptFile("quests/nested/reload_ok.lua");
    WriteFile(questPath, "Quest:new(990020, 'ReloadQuestNew')\n");
    const bahamut::lua::LuaHostStatus secondQuest   = host.ReloadScriptFile("quests/nested/reload_ok.lua");
    const std::optional<double>       routedId      = host.GetGlobalNumber("bahamut.quest._byQuestId[990020].questId");
    const std::optional<std::string>  newDefinition = host.GetGlobalString(
        "bahamut.quest._byQuestId[990020].directorClassPath");

    // A cached call returns the old value until the reload, then the edited file's value.
    const auto cachedValue = [&host](std::string_view scriptPath) -> std::optional<double>
    {
        if (!host.LoadScriptCached(scriptPath).Succeeded())
        {
            return std::nullopt;
        }
        const sol::function value = host.ResolveFunctionFromScriptCache(scriptPath, "value");
        if (!value.valid())
        {
            return std::nullopt;
        }
        const sol::protected_function_result result = value();
        return result.valid() ? std::optional<double>(result.get<double>()) : std::nullopt;
    };
    const std::optional<double> instanceBefore = cachedValue("instances/quests/Zone/probe");
    const std::optional<double> directorBefore = cachedValue("directors/Sub/probe");
    WriteFile(instancePath, "return { value = function() return 2 end }\n");
    WriteFile(directorPath, "return { value = function() return 2 end }\n");
    const bahamut::lua::LuaHostStatus instance      = host.ReloadScriptFile("instances/quests/Zone/probe.lua");
    const bahamut::lua::LuaHostStatus director      = host.ReloadScriptFile("directors/Sub/probe.lua");
    const std::optional<double>       instanceProbe = cachedValue("instances/quests/Zone/probe");
    const std::optional<double>       directorProbe = cachedValue("directors/Sub/probe");

    const fs::path outsidePath = fixtureRoot / "outside.lua";
    WriteFile(outsidePath, "explicitReloadEscape = true\n");
    const fs::path elsewhere = fixtureRoot / "elsewhere";
    fs::create_directories(elsewhere, errorCode);
    WriteFile(elsewhere / "escape.lua", "explicitReloadEscape = true\n");
    fs::create_directory_symlink(elsewhere, scriptsRoot / "quests" / "linked_dir", errorCode);
    const bool symlinkCreated = !errorCode;
    if (!symlinkCreated)
    {
        WARN("directory symlink could not be created (" << errorCode.message() << "); the symlink escape was not tested");
    }

    // A directory junction is a second way out of the root, and it needs no privilege on Windows.
    bool junctionCreated = false;
#ifdef _WIN32
    {
        const std::string junctionCommand = "mklink /J \"" + (scriptsRoot / "quests" / "junction_dir").string() +
                                            "\" \"" + elsewhere.string() + "\" > NUL 2>&1";
        junctionCreated                   = std::system(junctionCommand.c_str()) == 0;
        if (!junctionCreated)
        {
            WARN("directory junction could not be created; the junction escape was not tested");
        }
    }
#endif
    fs::create_directories(scriptsRoot / "globals" / "nested", errorCode);
    WriteFile(scriptsRoot / "globals" / "nested" / "probe.lua", "explicitReloadEscape = true\n");

    const auto rejected = [&host](std::string_view path)
    {
        const bahamut::lua::LuaHostStatus status = host.ReloadScriptFile(path);
        return status.error == bahamut::lua::LuaHostError::ScriptResolveFailed &&
               status.resolveError == bahamut::lua::LuaScriptResolveError::UnsafePath;
    };

    const bool                nestedParentRejected = rejected("quests/nested/../../outside.lua") &&
                                                     rejected("instances/../outside.lua");
    const bool                absoluteRejected     = rejected(outsidePath.generic_string());
    const bool                otherRootsRejected   = rejected("commands/reload_probe.lua") &&
                                                     rejected("data/reload_probe.lua");
    const bool                caseRejected         = rejected("Quests/nested/reload_ok.lua") &&
                                                     rejected("Instances/quests/Zone/probe.lua") &&
                                                     rejected("Directors/Sub/probe.lua");
    const bool                symlinkDirRejected   = !symlinkCreated || rejected("quests/linked_dir/escape.lua");
    const bool                junctionRejected     = !junctionCreated || rejected("quests/junction_dir/escape.lua");
    const bool                nestedGlobalRejected = rejected("globals/nested/probe.lua");
    const bool                missingRefused       = !host.ReloadScriptFile("quests/nested/missing.lua").Succeeded();
    const std::optional<bool> escaped              = host.GetGlobalBoolean("explicitReloadEscape");

#ifdef _WIN32
    // Unlink the junction itself; removing it as a tree would follow it into its target.
    if (junctionCreated)
    {
        fs::remove(scriptsRoot / "quests" / "junction_dir", errorCode);
    }
#endif
    TeardownFixture(fixtureRoot);

    BAHAMUT_REQUIRE(firstQuest.Succeeded(), "A nested quests file should reload");
    BAHAMUT_REQUIRE(secondQuest.Succeeded(), "A nested quests file should reload again");
    BAHAMUT_REQUIRE((routedId.has_value() && *routedId == 990020.0), "A reloaded quest should keep its id routed");
    BAHAMUT_REQUIRE((newDefinition.has_value() && *newDefinition == "ReloadQuestNew"), "A quest reload should replace the registered definition");
    BAHAMUT_REQUIRE((instanceBefore.has_value() && *instanceBefore == 1.0), "A cached instances script should run before the reload");
    BAHAMUT_REQUIRE(instance.Succeeded(), "A nested instances file should reload");
    BAHAMUT_REQUIRE((instanceProbe.has_value() && *instanceProbe == 2.0), "A cached instances script should run the edited file after the reload");
    BAHAMUT_REQUIRE((directorBefore.has_value() && *directorBefore == 1.0), "A cached directors script should run before the reload");
    BAHAMUT_REQUIRE(director.Succeeded(), "A nested directors file should reload");
    BAHAMUT_REQUIRE((directorProbe.has_value() && *directorProbe == 2.0), "A cached directors script should run the edited file after the reload");
    BAHAMUT_REQUIRE(nestedParentRejected, "Explicit reload should reject a nested parent escape");
    BAHAMUT_REQUIRE(absoluteRejected, "Explicit reload should reject absolute paths");
    BAHAMUT_REQUIRE(otherRootsRejected, "Explicit reload should reject roots outside the allowed set");
    BAHAMUT_REQUIRE(caseRejected, "Explicit reload should reject case-variant roots");
    BAHAMUT_REQUIRE(symlinkDirRejected, "Explicit reload should reject a symlinked directory below the root");
    BAHAMUT_REQUIRE(junctionRejected, "Explicit reload should reject a directory junction below the root");
    BAHAMUT_REQUIRE(nestedGlobalRejected, "Explicit reload should keep globals one level deep");
    BAHAMUT_REQUIRE(missingRefused, "Explicit reload should refuse a missing file");
    BAHAMUT_REQUIRE(!escaped.has_value(), "No refused path may have executed");
}

TEST_CASE("Ordinary stock reload stages validation and removal", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestOrdinaryStockReloadStagesValidationAndRemoval");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));
    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    std::error_code errorCode;
    fs::create_directories(scriptsRoot / "data", errorCode);
    fs::copy_file(RealScriptsRoot() / "globals/shop.lua", scriptsRoot / "globals/shop.lua", fs::copy_options::overwrite_existing, errorCode);
    REQUIRE(!errorCode);
    const fs::path    dataPath = scriptsRoot / "data/shops.lua";
    const std::string record   = "return { [101] = { [101001] = { itemId = 13000001, itemQuality = 1, price = 6000 } } }\n";
    WriteFile(dataPath, record);
    WriteFile(scriptsRoot / "data/gc_seal_shop_items.lua", "return {}\n");
    bahamut::lua::LuaHost     host(scriptsRoot);
    sol::state_view           state(host.RawState());
    const bool                initial = state.safe_script(
                                                 "shopFactory = package.loaded['globals/shop']; heldShopView = shopFactory.shopView(true); "
                                                 "assert(heldShopView(101001).price == 6000)",
                                                 sol::script_pass_on_error)
                                            .valid();
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);
    WriteFile(dataPath, "return { [101] = { [101001] = {} } }\n");
    const auto  invalid   = reloader.ReloadFile({ dataPath, bahamut::lua::FileChangeKind::Modified });
    const bool  preserved = state.safe_script(
                                     "assert(package.loaded['data/shops'][101][101001].price == 6000); "
                                     "assert(shopFactory.shopView(true)(101001).price == 6000 and heldShopView(101001).price == 6000)",
                                     sol::script_pass_on_error)
                                .valid();
    std::string changed   = record;
    changed.replace(changed.find("price = 6000"), std::string("price = 6000").size(), "price = 25");
    WriteFile(dataPath, changed);
    const auto     valid         = reloader.ReloadFile({ dataPath, bahamut::lua::FileChangeKind::Modified });
    const bool     replaced      = state.safe_script(
                                            "assert(shopFactory.shopView(true)(101001).price == 25 and heldShopView(101001).price == 6000)",
                                            sol::script_pass_on_error)
                                       .valid();
    const fs::path helperPath    = scriptsRoot / "globals/shop.lua";
    const bool     savedPurchase = state.safe_script("heldShopPurchase = bahamut.shop.purchaseItem", sol::script_pass_on_error).valid();
    WriteFile(helperPath,
              "bahamut.shop.purchaseItem = function() error('rejected purchase') end; "
              "return { shopView = function() error('rejected normal factory') end }\n");
    const auto invalidHelper   = reloader.ReloadFile({ helperPath, bahamut::lua::FileChangeKind::Modified });
    const bool helperPreserved = state.safe_script(
                                          "assert(package.loaded['globals/shop'] == shopFactory and bahamut.shop.purchaseItem == heldShopPurchase); "
                                          "assert(shopFactory.shopView(true)(101001).price == 25 and heldShopView(101001).price == 6000)",
                                          sol::script_pass_on_error)
                                     .valid();
    fs::copy_file(RealScriptsRoot() / "globals/shop.lua", helperPath, fs::copy_options::overwrite_existing, errorCode);
    const auto validHelper    = reloader.ReloadFile({ helperPath, bahamut::lua::FileChangeKind::Modified });
    const bool helperReplaced = state.safe_script(
                                         "assert(package.loaded['globals/shop'].shopView(true)(101001).price == 25 and heldShopView(101001).price == 6000)",
                                         sol::script_pass_on_error)
                                    .valid();
    const auto removed        = reloader.ReloadFile({ dataPath, bahamut::lua::FileChangeKind::Removed });
    const bool missing        = state.safe_script(
                                         "assert(package.loaded['data/shops'] == nil); assert(not pcall(shopFactory.shopView, true)); "
                                         "assert(shopFactory.shopView(false) == nil)",
                                         sol::script_pass_on_error)
                                    .valid();
    TeardownFixture(fixtureRoot);
    BAHAMUT_REQUIRE(initial, "normal stock should load from the startup data tier");
    BAHAMUT_REQUIRE((invalid.action == bahamut::lua::LuaReloadAction::Failed && preserved), "invalid normal stock reload should retain the accepted source and held view");
    BAHAMUT_REQUIRE((valid.action == bahamut::lua::LuaReloadAction::Reloaded && replaced), "valid normal stock reload should replace only fresh lookup views");
    BAHAMUT_REQUIRE((savedPurchase && invalidHelper.action == bahamut::lua::LuaReloadAction::Failed && helperPreserved), "failed shop helper reload should retain the accepted factory and transaction function");
    BAHAMUT_REQUIRE((!errorCode && validHelper.action == bahamut::lua::LuaReloadAction::Reloaded && helperReplaced), "valid shop helper reload should preserve retained rows and publish fresh stock views");
    BAHAMUT_REQUIRE((removed.action == bahamut::lua::LuaReloadAction::Cleared && missing), "removed normal stock must be unavailable to required setup");
}

TEST_CASE("GC stock reload stages validation and removal", "[common][lua-hot-reload]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_hot_reload_tests", "TestGcStockReloadStagesValidationAndRemoval");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    REQUIRE(SetupFixture(fixtureRoot));
    const fs::path  scriptsRoot = fixtureRoot / "scripts";
    std::error_code errorCode;
    fs::create_directories(scriptsRoot / "data", errorCode);
    fs::copy_file(RealScriptsRoot() / "globals/shop.lua", scriptsRoot / "globals/shop.lua", fs::copy_options::overwrite_existing, errorCode);
    REQUIRE(!errorCode);
    const fs::path    dataPath = scriptsRoot / "data/gc_seal_shop_items.lua";
    const std::string record =
        "return { [101022] = { shopRowId = 101022, itemId = 8013201, itemQuality = 1, "
        "itemQuantity = 1, sealCost = 1000, rankRequirement = 11, companyId = 1, "
        "eventFlagRequirement = 0, itemCategory = 2 } }\n";
    WriteFile(dataPath, record);
    bahamut::lua::LuaHost     host(scriptsRoot);
    sol::state_view           state(host.RawState());
    const bool                initial = state.safe_script(
                                                 "gcFactory = package.loaded['globals/shop']; "
                                                 "gcHeldView = gcFactory.gcSealShopView(true); "
                                                 "assert(gcHeldView(101022).sealCost == 1000)",
                                                 sol::script_pass_on_error)
                                            .valid();
    bahamut::lua::LuaReloader reloader(host, scriptsRoot);
    WriteFile(dataPath, "return { [101022] = {} }\n");
    const auto  invalid   = reloader.ReloadFile({ dataPath, bahamut::lua::FileChangeKind::Modified });
    const bool  preserved = state.safe_script(
                                     "assert(package.loaded['data/gc_seal_shop_items'][101022].sealCost == 1000); "
                                     "assert(gcFactory.gcSealShopView(true)(101022).sealCost == 1000); "
                                     "assert(gcHeldView(101022).sealCost == 1000)",
                                     sol::script_pass_on_error)
                                .valid();
    std::string changed   = record;
    changed.replace(changed.find("sealCost = 1000"), std::string("sealCost = 1000").size(), "sealCost = 25");
    WriteFile(dataPath, changed);
    const auto valid    = reloader.ReloadFile({ dataPath, bahamut::lua::FileChangeKind::Modified });
    const bool replaced = state.safe_script(
                                   "assert(gcFactory.gcSealShopView(true)(101022).sealCost == 25); "
                                   "assert(gcHeldView(101022).sealCost == 1000)",
                                   sol::script_pass_on_error)
                              .valid();
    const auto removed  = reloader.ReloadFile({ dataPath, bahamut::lua::FileChangeKind::Removed });
    const bool missing  = state.safe_script(
                                   "assert(package.loaded['data/gc_seal_shop_items'] == nil); "
                                   "assert(not pcall(gcFactory.gcSealShopView, true)); "
                                   "assert(gcFactory.gcSealShopView(false) == nil)",
                                   sol::script_pass_on_error)
                              .valid();
    TeardownFixture(fixtureRoot);
    BAHAMUT_REQUIRE(initial, "GC stock should load from the startup data tier");
    BAHAMUT_REQUIRE((invalid.action == bahamut::lua::LuaReloadAction::Failed && preserved), "invalid GC stock reload should retain the accepted source and held view");
    BAHAMUT_REQUIRE((valid.action == bahamut::lua::LuaReloadAction::Reloaded && replaced), "valid GC stock reload should replace only fresh lookup views");
    BAHAMUT_REQUIRE((removed.action == bahamut::lua::LuaReloadAction::Cleared && missing), "removed GC stock must be unavailable to required setup");
}

} // namespace
