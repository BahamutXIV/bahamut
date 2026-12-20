#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "lua/lua_host.h"

namespace
{
namespace fs = std::filesystem;

void WriteFile(const fs::path& path, std::string_view contents)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

fs::path ResetEnumRoot(const fs::path& fixtureRoot)
{
    std::error_code errorCode;
    fs::remove_all(fixtureRoot, errorCode);
    const fs::path scriptsRoot = fixtureRoot / "scripts";
    fs::create_directories(scriptsRoot / "enum", errorCode);
    return scriptsRoot;
}

fs::path ResetQuestRoot(const fs::path& fixtureRoot)
{
    const fs::path  scriptsRoot = ResetEnumRoot(fixtureRoot);
    std::error_code errorCode;
    fs::create_directories(scriptsRoot / "globals", errorCode);
    fs::create_directories(scriptsRoot / "quests", errorCode);
    fs::copy_file(
        fs::current_path() / "scripts" / "globals" / "npc_registry.lua",
        scriptsRoot / "globals" / "npc_registry.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    fs::create_directories(scriptsRoot / "globals" / "interaction", errorCode);
    fs::create_directories(scriptsRoot / "globals" / "interaction" / "actions", errorCode);
    for (const auto dependency : { "container.lua", "vars.lua", "action_parser.lua", "actions/action.lua", "actions/event.lua", "actions/message.lua", "actions/noaction.lua", "actions/lambdaaction.lua", "actions/sequence.lua" })
    {
        fs::copy_file(fs::current_path() / "scripts" / "globals" / "interaction" / dependency,
                      scriptsRoot / "globals" / "interaction" / dependency,
                      fs::copy_options::overwrite_existing,
                      errorCode);
        if (errorCode)
        {
            throw std::runtime_error("copy interaction dependency failed: " + errorCode.message());
        }
    }
    fs::copy_file(
        fs::current_path() / "scripts" / "globals" / "interaction" /
            "actor_base.lua",
        scriptsRoot / "globals" / "interaction" / "actor_base.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    fs::copy_file(
        fs::current_path() / "scripts" / "globals" / "director.lua",
        scriptsRoot / "globals" / "director.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    fs::copy_file(
        fs::current_path() / "scripts" / "globals" / "interaction" /
            "quest.lua",
        scriptsRoot / "globals" / "interaction" / "quest.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    fs::copy_file(
        fs::current_path() / "scripts" / "globals" / "interaction" /
            "quest_dispatch.lua",
        scriptsRoot / "globals" / "quest_dispatch.lua",
        fs::copy_options::overwrite_existing,
        errorCode);
    return scriptsRoot;
}

TEST_CASE("Lua startup reports no failures for a valid tree", "[common][lua-startup-status]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_startup_status_tests", "TestValidStartupReportsNoFailures");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const fs::path scriptsRoot = ResetEnumRoot(fixtureRoot);
    WriteFile(
        scriptsRoot / "enum" / "ok.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.d9Ok = true\n");

    bahamut::lua::LuaHost host(scriptsRoot);

    BAHAMUT_REQUIRE(host.StartupSucceeded(), "a valid startup tree should report StartupSucceeded");
    BAHAMUT_REQUIRE(host.StartupLoadFailures().empty(), "a valid startup tree should list no failed paths");

    std::error_code errorCode;
    fs::remove_all(fixtureRoot, errorCode);
}

TEST_CASE("Lua startup reports a broken startup script", "[common][lua-startup-status]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_startup_status_tests", "TestBrokenStartupScriptIsReported");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const fs::path scriptsRoot = ResetEnumRoot(fixtureRoot);
    WriteFile(
        scriptsRoot / "enum" / "ok.lua",
        "bahamut = bahamut or {}\n");
    WriteFile(
        scriptsRoot / "enum" / "broken.lua",
        ")))not valid lua(((\n");

    bahamut::lua::LuaHost host(scriptsRoot);

    bool sawBroken = false;
    for (const std::string& failed : host.StartupLoadFailures())
    {
        if (failed.find("broken") != std::string::npos)
        {
            sawBroken = true;
        }
    }

    BAHAMUT_REQUIRE(!host.StartupSucceeded(), "a broken startup script should make StartupSucceeded false");
    BAHAMUT_REQUIRE(host.StartupLoadFailures().size() == 1, "only the broken script should be listed as a failure");
    BAHAMUT_REQUIRE(sawBroken, "the failed path list should name the broken script");

    std::error_code errorCode;
    fs::remove_all(fixtureRoot, errorCode);
}

TEST_CASE("Lua startup leaves no partial registrations for a broken quest", "[common][lua-startup-status]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_startup_status_tests", "TestBrokenQuestLeavesNoPartialRegistrations");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const fs::path scriptsRoot = ResetQuestRoot(fixtureRoot);
    WriteFile(
        scriptsRoot / "quests" / "a_good_quest.lua",
        "local quest = { questId = 990000 }\n"
        "bahamut.questDispatch.registerOffer(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Survivor', { marker = 'survivor' })\n");
    // NPC collisions are enforced at match time only, so two quests sharing an
    // NPC/zone/tier do not fail the load. The fixture raises its own explicit
    // error to exercise partial-registration cleanup on a broken quest file.
    WriteFile(
        scriptsRoot / "quests" / "broken_quest.lua",
        "local quest = Quest:new(990001, 'BrokenStartupDirector')\n"
        "bahamut.questDispatch.registerOffer(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Kept', { marker = 'partial' })\n"
        "bahamut.questDispatch.registerSection(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Section', { marker = 'partial' })\n"
        "bahamut.questDispatch.registerOffer(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Clash', { marker = 'partial' })\n"
        "bahamut.npc.loadZoneDefaults({ zoneIds = { 133 }, actor = 'TestActor', talk = { BrokenStartupDefault = 'broken_startup_event' } })\n"
        "Director:new('BrokenStandaloneDirector')\n"
        "local clashQuest = { questId = 990002 }\n"
        "bahamut.questDispatch.registerOffer(clashQuest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Clash', {})\n"
        "error('broken quest')\n");

    bahamut::lua::LuaHost            host(scriptsRoot);
    const std::optional<std::string> partial = host.GetGlobalString(
        "bahamut.questDispatch._offers[133].kept[1].npc.marker");
    const std::optional<std::string> clash = host.GetGlobalString(
        "bahamut.questDispatch._offers[133].clash[1].npc.marker");
    const std::optional<std::string> section = host.GetGlobalString(
        "bahamut.questDispatch._sections[133].section[1].npc.marker");
    const std::optional<std::string> defaultEvent = host.GetGlobalString(
        "bahamut.npc._byZoneId[133].brokenstartupdefault.defaultTalk.eventName");
    const std::optional<double> questId = host.GetGlobalNumber(
        "bahamut.quest._byQuestId[990001].questId");
    const std::optional<std::string> directorPath = host.GetGlobalString(
        "bahamut.director._byClassPath.BrokenStartupDirector.directorClassPath");
    const std::optional<std::string> standaloneDirector = host.GetGlobalString(
        "bahamut.director._byClassPath.BrokenStandaloneDirector.classPath");
    const std::optional<std::string> survivor = host.GetGlobalString(
        "bahamut.questDispatch._offers[133].survivor[1].npc.marker");

    BAHAMUT_REQUIRE(!host.StartupSucceeded(), "a broken quest file should fail startup");
    BAHAMUT_REQUIRE((!partial.has_value() && !clash.has_value() && !section.has_value()), "a failed quest file should leave no partial routes");
    BAHAMUT_REQUIRE(!defaultEvent.has_value(), "a failed quest file should leave no zone defaults");
    BAHAMUT_REQUIRE(!questId.has_value(), "a failed quest file should clear its quest id index");
    BAHAMUT_REQUIRE(!directorPath.has_value(), "a failed quest file should clear its director index");
    BAHAMUT_REQUIRE(!standaloneDirector.has_value(), "a failed quest file should clear a standalone director index");
    BAHAMUT_REQUIRE((survivor.has_value() && *survivor == "survivor"), "startup cleanup should preserve other quest sources");

    std::error_code errorCode;
    fs::remove_all(fixtureRoot, errorCode);
}

void TestBrokenZoneScriptLeavesNoPartialRegistrations(
    const fs::path&  fixtureRoot,
    std::string_view zoneName,
    std::string_view relativePath,
    int              questId,
    std::string_view directorPath,
    std::string_view npcName)
{
    const fs::path  scriptsRoot = ResetQuestRoot(fixtureRoot);
    const fs::path  scriptPath  = scriptsRoot / "zones" / zoneName / relativePath;
    std::error_code errorCode;
    fs::create_directories(scriptPath.parent_path(), errorCode);

    const std::string script =
        "local quest = Quest:new(" + std::to_string(questId) +
        ", '" + std::string(directorPath) + "')\n" +
        "bahamut.questDispatch.registerOffer(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'BrokenZoneRoute', {})\n" +
        "bahamut.npc.loadZoneDefaults({ zoneIds = { 133 }, actor = 'TestActor', talk = { " +
        std::string(npcName) + " = 'broken_zone_event' } })\n" +
        "error('broken zone script')\n";
    WriteFile(scriptPath, script);

    bahamut::lua::LuaHost host(scriptsRoot);
    static_cast<void>(host.EnsureZoneLoaded(zoneName));

    const std::optional<double> routeQuestId = host.GetGlobalNumber(
        "bahamut.questDispatch._offers[133].brokenzoneroute[1].quest.questId");
    const std::optional<std::string> defaultEvent = host.GetGlobalString(
        "bahamut.npc._byZoneId[133]." + std::string(npcName) +
        ".defaultTalk.eventName");
    const std::optional<double> cachedQuestId = host.GetGlobalNumber(
        "bahamut.quest._byQuestId[" + std::to_string(questId) + "].questId");
    const std::optional<std::string> cachedDirector = host.GetGlobalString(
        "bahamut.director._byClassPath." + std::string(directorPath) +
        ".directorClassPath");

    BAHAMUT_REQUIRE(!routeQuestId.has_value(), "a failed zone script should clear quest routes");
    BAHAMUT_REQUIRE(!defaultEvent.has_value(), "a failed zone script should clear NPC defaults");
    BAHAMUT_REQUIRE(!cachedQuestId.has_value(), "a failed zone script should clear its quest id index");
    BAHAMUT_REQUIRE(!cachedDirector.has_value(), "a failed zone script should clear its director index");

    fs::remove_all(fixtureRoot, errorCode);
}

TEST_CASE("Lua startup leaves no partial registrations for a broken default actions file", "[common][lua-startup-status]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_startup_status_tests", "TestBrokenDefaultActionsLeavesNoPartialRegistrations");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    TestBrokenZoneScriptLeavesNoPartialRegistrations(fixtureRoot, "Broken_Defaults", "DefaultActions.lua", 990003, "BrokenDefaultsDirector", "brokendefaultsnpc");
}

TEST_CASE("Lua startup leaves no partial registrations for a broken NPC file", "[common][lua-startup-status]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_startup_status_tests", "TestBrokenNpcFileLeavesNoPartialRegistrations");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    TestBrokenZoneScriptLeavesNoPartialRegistrations(fixtureRoot, "Broken_Npc", "npcs/BrokenNpc.lua", 990004, "BrokenNpcDirector", "brokenfilenpc");
}

// A registration collision (for example two quests claiming one NPC at the
// same dispatch tier) fails only the colliding file's load, so the suite can
// stay green while a live boot loses that quest. Booting the shipped tree is
// the check that mirrors the live failure mode.
TEST_CASE("Lua startup succeeds on the real script tree", "[common][lua-startup-status]")
{
    bahamut::lua::LuaHost host(fs::current_path() / "scripts");

    std::string startupFailures;
    for (const std::string& failed : host.StartupLoadFailures())
    {
        startupFailures += "startup load failure: " + failed + '\n';
    }
    {
        INFO(startupFailures);
        BAHAMUT_REQUIRE(host.StartupSucceeded(), "the shipped script tree should boot with no load failures");
    }
}

} // namespace
