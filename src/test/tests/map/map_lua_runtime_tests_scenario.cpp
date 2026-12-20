#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"

#include "utils/charutils.h"

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <sol/sol.hpp>

using namespace bahamut::test::map_lua_runtime;

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::filesystem::path PartnerZoneScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_partner_zone";
}

static std::filesystem::path ScriptCacheScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_script_cache";
}

static bahamut::map::MapSession MakeNewCharacterSession()
{
    bahamut::map::MapSession session = MakeSession();
    session.character->playTime      = 0;
    return session;
}

static bahamut::map::MapSession MakeOpeningQuestSession()
{
    bahamut::map::MapSession session = MakeSession();
    session.zoneId                   = 193;
    session.character->currentZoneId = 193;
    return session;
}

static bahamut::map::MapSession MakeNoQuestNewOpeningSession(
    std::uint8_t  initialTown,
    std::uint32_t zoneId)
{
    bahamut::map::MapSession session = MakeSession();
    session.zoneId                   = zoneId;
    session.character->currentZoneId = zoneId;
    session.character->playTime      = 0;
    session.character->initialTown   = initialTown;
    session.character->guardian      = 1;
    session.character->scenarioQuests.clear();
    return session;
}

static bahamut::map::MapLuaStaticActorEntry MakeScriptCacheMobActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "TestMobChild",
        9999001,
        "chara/npc/monster/TestFamily/TestFamilyBase",
        "Monster"
    };
}

static bahamut::map::MapLuaRuntimeStatus DispatchPartnerZoneEventStarted(
    const bahamut::map::MapLuaStaticActorEntry& actor,
    std::uint32_t                               sessionZoneId,
    std::uint32_t                               partnerZoneId,
    bool                                        publishPartnerZoneName,
    std::optional<std::string>&                 hookSource)
{
    bahamut::lua::LuaHost                      host(PartnerZoneScriptsRoot());
    std::vector<bahamut::map::MapLuaZoneEntry> zones = {
        { sessionZoneId, 0, "sea0Field02" },
        { partnerZoneId, 0, publishPartnerZoneName ? "sea0Field01" : "" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{ actor },
        std::vector<bahamut::map::MapLuaItemEntry>{},
        std::move(zones));

    bahamut::map::MapSession session = MakeSession();
    session.zoneId                   = sessionZoneId;
    session.currentEventOwner        = actor.actorId;
    session.currentEventType         = 1;
    session.currentEventName         = "talkDefault";
    session.streamedActorIds.push_back(actor.actorId);

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallEventStartedHook(session, sessionZoneId, "sea0Field02");
    hookSource = host.GetGlobalString("HOOK_SOURCE");
    return status;
}

TEST_CASE("Lua host runtime resolves static actor records by name", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost                              host(ScriptsRoot());
    const std::vector<bahamut::map::StaticActorRecord> records = {
        { 0x00000010, "/Command/Default/DftFst" },
        { 0x000055F7, "/Command/Event/PlaceDrivenCommand" }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActorsFromRecords(records);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call login hook with static records");
    BAHAMUT_REQUIRE(login.runtimeActions.size() >= 5, "LuaHost map runtime should capture static actor record actions");
    BAHAMUT_REQUIRE(login.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should use static actor record action kind");
    BAHAMUT_REQUIRE(login.runtimeActions[4].textOwnerActorId == 0xA0F00010, "LuaHost map runtime should resolve static actor record by name");
    BAHAMUT_REQUIRE((login.runtimeActions[4].luaParams.size() == 1 && login.runtimeActions[4].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::ActorId && login.runtimeActions[4].luaParams[0].actorId == 0xA0F055F7), "LuaHost map runtime should resolve static actor record by id");
}

TEST_CASE("Lua host runtime calls the zone onZoneIn hook", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnZoneIn,
            session,
            23001,
            "sea0Field01");

    std::optional<double> zoneCalled   = host.GetGlobalNumber("ZONE_IN_CALLED");
    std::optional<double> playerNil    = host.GetGlobalNumber("ZONE_IN_PLAYER_WAS_NIL");
    std::optional<double> targetNil    = host.GetGlobalNumber("ZONE_IN_TARGET_WAS_NIL");
    std::optional<double> playerZoneId = host.GetGlobalNumber("ZONE_IN_PLAYER_ZONE_ID");
    std::optional<double> zoneId       = host.GetGlobalNumber("ZONE_IN_ZONE_ID");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call zone onZoneIn");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark onZoneIn executed");
    BAHAMUT_REQUIRE(status.scriptPath == "zones/Lower_La_Noscea/Zone", "LuaHost map runtime should resolve zone script path");
    BAHAMUT_REQUIRE(status.functionName == "onZoneIn", "LuaHost map runtime should preserve onZoneIn name");
    BAHAMUT_REQUIRE((zoneCalled.has_value() && *zoneCalled == 1.0), "LuaHost map runtime should execute zone fixture");
    BAHAMUT_REQUIRE((playerNil.has_value() && *playerNil == 0.0), "LuaHost map runtime should pass zone player argument");
    BAHAMUT_REQUIRE((targetNil.has_value() && *targetNil == 0.0), "LuaHost map runtime should pass zone target argument");
    BAHAMUT_REQUIRE((playerZoneId.has_value() && *playerZoneId == 23001.0), "LuaHost map runtime should expose zone player zone id");
    BAHAMUT_REQUIRE((zoneId.has_value() && *zoneId == 23001.0), "LuaHost map runtime should expose zone argument zone id");
}

TEST_CASE("Lua host runtime treats a missing zone script as optional", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnZoneIn,
            session,
            23002,
            "wil0Field03");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should allow missing optional zone script");
    BAHAMUT_REQUIRE(!status.executed, "LuaHost map runtime should mark missing optional zone script skipped");
    BAHAMUT_REQUIRE(status.scriptPath == "zones/Western_Thanalan/Zone", "LuaHost map runtime should report missing zone script path");
    BAHAMUT_REQUIRE(status.functionName == "onZoneIn", "LuaHost map runtime should report missing zone function name");
}

TEST_CASE("Lua host runtime calls Project player login hooks for an existing character", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus begin =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnBeginLogin,
            session,
            23001,
            "sea0Field01");
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(begin.Succeeded(), "LuaHost map runtime should call Project onBeginLogin for existing characters");
    BAHAMUT_REQUIRE(begin.executed, "LuaHost map runtime should mark Project onBeginLogin executed");
    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call Project onLogin for existing characters");
    BAHAMUT_REQUIRE(login.executed, "LuaHost map runtime should mark Project onLogin executed");
}

TEST_CASE("Lua host runtime calls Project player login hooks for a new character", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeNewCharacterSession();

    bahamut::map::MapLuaRuntimeStatus begin =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnBeginLogin,
            session,
            23001,
            "sea0Field01");
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(begin.Succeeded(), "LuaHost map runtime should call Project onBeginLogin for new characters");
    BAHAMUT_REQUIRE(begin.executed, "LuaHost map runtime should mark new-character onBeginLogin executed");
    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call Project onLogin for new characters");
    BAHAMUT_REQUIRE(login.executed, "LuaHost map runtime should mark new-character onLogin executed");
}

TEST_CASE("Lua host runtime calls the Project starter quest overlay for a no-quest login", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost                             host(ProjectScriptsRoot());
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { bahamut::map::kCharacterScenarioQuestPrefix | 110001U,
          "Man0l0",
          bahamut::map::StaticActorKind::Quest },
        { bahamut::map::kCharacterScenarioQuestPrefix | 110005U,
          "Man0g0",
          bahamut::map::StaticActorKind::Quest },
        { bahamut::map::kCharacterScenarioQuestPrefix | 110009U,
          "Man0u0",
          bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime quest overlay catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession gridaniaSession = MakeNoQuestNewOpeningSession(2, 166);

    bahamut::map::MapLuaRuntimeStatus gridaniaBegin =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnBeginLogin,
            gridaniaSession,
            166,
            "fst0Battle03");

    BAHAMUT_REQUIRE(gridaniaBegin.Succeeded(), "LuaHost map runtime should call Project no-quest Gridania starter login");
    BAHAMUT_REQUIRE(gridaniaBegin.executed, "LuaHost map runtime should mark no-quest Gridania starter login executed");
    BAHAMUT_REQUIRE(gridaniaBegin.scriptPath == "globals/player", "Project Gridania starter login should resolve player.lua");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions.size() == 14, "Project no-quest Gridania login should emit starter gear, quest, and director actions");
    BAHAMUT_REQUIRE((gridaniaBegin.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItems && gridaniaBegin.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::EquipmentSet && gridaniaBegin.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItems && gridaniaBegin.runtimeActions[2].batchItemIds == std::vector<std::uint32_t>{ 8040002, 8060002 } && gridaniaBegin.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::EquipmentSet && gridaniaBegin.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem && gridaniaBegin.runtimeActions[5].kind == bahamut::map::MapLuaRuntimeActionKind::EquipmentSet), "Project Gridania starter gear should be pending before quest and zone-in actions");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[6].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest, "Project quest-system Gridania login should add the starter quest");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[6].questId == 110005, "Project quest-system Gridania login should add Man0g0 quest id");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[6].questActorName == "Man0g0", "Project quest-system Gridania login should resolve Man0g0");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[7].kind == bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector, "Project quest-system Gridania login should create the opening director");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[7].directorPath == "OpeningDirector", "Project quest-system Gridania login should preserve opening director path");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[8].kind == bahamut::map::MapLuaRuntimeActionKind::AddDirector, "Project quest-system Gridania login should add the opening director");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[9].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector, "Project quest-system Gridania login should start the opening director");
    BAHAMUT_REQUIRE(!gridaniaBegin.runtimeActions[9].directorSpawnImmediate, "Project quest-system Gridania login should preserve Gridania start flag");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[10].kind == bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector, "Project quest-system Gridania login should set the login director");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[11].kind == bahamut::map::MapLuaRuntimeActionKind::KickEvent, "Project quest-system Gridania login should kick the notice event");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[11].eventName == "noticeEvent", "Project quest-system Gridania login should preserve notice event");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[12].kind == bahamut::map::MapLuaRuntimeActionKind::QuestClearData, "Project quest-system Gridania login should clear starter quest data");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[12].actorId == (bahamut::map::kCharacterScenarioQuestPrefix | 110005U), "Project quest-system Gridania login should clear Man0g0 quest data");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[13].kind == bahamut::map::MapLuaRuntimeActionKind::QuestClearFlags, "Project quest-system Gridania login should clear starter quest flags");
    BAHAMUT_REQUIRE(gridaniaBegin.runtimeActions[13].actorId == (bahamut::map::kCharacterScenarioQuestPrefix | 110005U), "Project quest-system Gridania login should clear Man0g0 quest flags");
    BAHAMUT_REQUIRE(gridaniaBegin.playerPosition.has_value(), "Project quest-system Gridania login should reposition through the opening director");
    BAHAMUT_REQUIRE(NearlyEqual(gridaniaBegin.playerPosition->x, 369.543), "Project quest-system Gridania login should capture positionX");
    BAHAMUT_REQUIRE(NearlyEqual(gridaniaBegin.playerPosition->y, 4.210), "Project quest-system Gridania login should capture positionY");
    BAHAMUT_REQUIRE(NearlyEqual(gridaniaBegin.playerPosition->z, -706.107), "Project quest-system Gridania login should capture positionZ");
    BAHAMUT_REQUIRE(NearlyEqual(gridaniaBegin.playerPosition->rotation, -1.267), "Project quest-system Gridania login should capture rotation");
}

TEST_CASE("Lua host runtime calls the Project opening quest login hook", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeOpeningQuestSession();

    bahamut::map::MapLuaRuntimeStatus begin =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnBeginLogin,
            session,
            193,
            "sea1Field01");

    BAHAMUT_REQUIRE(begin.Succeeded(), "LuaHost map runtime should call Project opening quest login hook");
    BAHAMUT_REQUIRE(begin.executed, "LuaHost map runtime should mark opening quest onBeginLogin executed");
    BAHAMUT_REQUIRE(begin.playerPosition.has_value(), "LuaHost map runtime should capture opening quest player position");
    BAHAMUT_REQUIRE(NearlyEqual(begin.playerPosition->x, 0.016), "LuaHost map runtime should capture opening quest positionX");
    BAHAMUT_REQUIRE(NearlyEqual(begin.playerPosition->y, 10.35), "LuaHost map runtime should capture opening quest positionY");
    BAHAMUT_REQUIRE(NearlyEqual(begin.playerPosition->z, -36.91), "LuaHost map runtime should capture opening quest positionZ");
    BAHAMUT_REQUIRE(NearlyEqual(begin.playerPosition->rotation, 0.025), "LuaHost map runtime should capture opening quest rotation");
}

TEST_CASE("Lua host runtime actor hook child script overrides the base script", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost                      host(ScriptCacheScriptsRoot());
    const bahamut::map::MapLuaStaticActorEntry actor =
        MakeScriptCacheMobActor(bahamut::map::MakeNpcActorId(23001, 1));
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus shared =
        runtime.CallActorHook(session, 23001, "sea0Field01", actor, "onSharedHook");
    std::optional<std::string> sharedSource = host.GetGlobalString("HOOK_SOURCE");

    bahamut::map::MapLuaRuntimeStatus baseOnly =
        runtime.CallActorHook(session, 23001, "sea0Field01", actor, "onBaseOnlyHook");
    std::optional<std::string> baseOnlySource = host.GetGlobalString("HOOK_SOURCE");

    BAHAMUT_REQUIRE(shared.Succeeded(), "LuaHost map runtime should call the shared actor hook");
    BAHAMUT_REQUIRE(shared.executed, "LuaHost map runtime should mark the shared actor hook executed");
    BAHAMUT_REQUIRE((sharedSource.has_value() && *sharedSource == "child"), "LuaHost map runtime child script should win over base for a shared function");
    BAHAMUT_REQUIRE(baseOnly.Succeeded(), "LuaHost map runtime should call the base-only actor hook");
    BAHAMUT_REQUIRE(baseOnly.executed, "LuaHost map runtime should mark the base-only actor hook executed");
    BAHAMUT_REQUIRE((baseOnlySource.has_value() && *baseOnlySource == "base_only"), "LuaHost map runtime should fall back to the base script when the child lacks the function");
}

TEST_CASE("Lua host runtime cached missing actor hook follows optional semantics", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost                      host(ScriptCacheScriptsRoot());
    const bahamut::map::MapLuaStaticActorEntry actor =
        MakeScriptCacheMobActor(bahamut::map::MakeNpcActorId(23001, 1));
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus optionalMiss =
        runtime.CallActorHook(session, 23001, "sea0Field01", actor, "onMissingHook", true);
    bahamut::map::MapLuaRuntimeStatus requiredMiss =
        runtime.CallActorHook(session, 23001, "sea0Field01", actor, "onMissingHook", false);

    BAHAMUT_REQUIRE(optionalMiss.Succeeded(), "LuaHost map runtime should not error for an optional missing cached function");
    BAHAMUT_REQUIRE(!optionalMiss.executed, "LuaHost map runtime should mark an optional missing cached function as not executed");
    BAHAMUT_REQUIRE(!requiredMiss.Succeeded(), "LuaHost map runtime should fail for a non-optional missing cached function");
    BAHAMUT_REQUIRE(requiredMiss.error == bahamut::map::MapLuaRuntimeError::HookFailed, "LuaHost map runtime should report HookFailed for a non-optional missing cached function");
    BAHAMUT_REQUIRE(!requiredMiss.executed, "LuaHost map runtime should mark a non-optional missing cached function as not executed");
}

TEST_CASE("Lua host runtime resolves a partner zone actor child script", "[map][map-lua-runtime-scenario]")
{
    constexpr std::uint32_t kSessionZoneId = 133;
    constexpr std::uint32_t kPartnerZoneId = 128;

    const bahamut::map::MapLuaStaticActorEntry actor = {
        bahamut::map::MakeNpcActorId(kPartnerZoneId, 7),
        "Partner_Npc",
        1000458,
        "chara/npc/populace/PopulaceStandard",
        "PopulaceStandard"
    };

    std::optional<std::string>              resolvedSource;
    std::optional<std::string>              unresolvedSource;
    const bahamut::map::MapLuaRuntimeStatus resolved = DispatchPartnerZoneEventStarted(
        actor, kSessionZoneId, kPartnerZoneId, true, resolvedSource);
    const bahamut::map::MapLuaRuntimeStatus unknown = DispatchPartnerZoneEventStarted(
        actor, kSessionZoneId, kPartnerZoneId, false, unresolvedSource);

    BAHAMUT_REQUIRE(resolved.Succeeded(), "partner-zone actor dispatch should not error");
    BAHAMUT_REQUIRE(resolved.executed, "partner-zone actor dispatch should run the owning zone's child script");
    BAHAMUT_REQUIRE(resolved.scriptPath == "zones/Lower_La_Noscea/npcs/Partner_Npc", "the child script path should be built under the actor's owning zone");
    BAHAMUT_REQUIRE((resolvedSource.has_value() && *resolvedSource == "partner_zone_child"), "the owning zone's child script should be the one that ran");
    BAHAMUT_REQUIRE((unresolvedSource.has_value() && *unresolvedSource == "base_template"), "without the owning zone's layout name the dispatch falls back to the base "
                                                                                            "template and the child never runs");
}

TEST_CASE("Lua host runtime partner zone preload does not clobber the base template", "[map][map-lua-runtime-scenario]")
{
    constexpr std::uint32_t kSessionZoneId = 133;
    constexpr std::uint32_t kPartnerZoneId = 128;

    const bahamut::map::MapLuaStaticActorEntry actor = {
        bahamut::map::MakeNpcActorId(kPartnerZoneId, 9),
        "No_Child_Npc",
        1000458,
        "chara/npc/populace/PopulaceStandard",
        "PopulaceStandard"
    };

    std::optional<std::string>              hookSource;
    const bahamut::map::MapLuaRuntimeStatus status = DispatchPartnerZoneEventStarted(
        actor, kSessionZoneId, kPartnerZoneId, true, hookSource);

    BAHAMUT_REQUIRE(status.Succeeded(), "child-less partner-zone dispatch should not error");
    BAHAMUT_REQUIRE(status.executed, "child-less partner-zone dispatch should still run the base template");
    BAHAMUT_REQUIRE((hookSource.has_value() && *hookSource == "base_template"), "the owning zone's old-style npcs must not clobber the base handler");
}

TEST_CASE("Mob auto-attack damages a player through the Lua runtime", "[map][map-lua-runtime-scenario]")
{
    // Login derives hpMax and clamps the legacy over-max creation hp before
    // combat so the client-visible bar moves and scripted-loss hp polls
    // (man0u101 coliseum) can ever reach the floor.
    bahamut::map::MapSession fixtureSession    = MakeSession();
    fixtureSession.character->parameters.hp    = 1900;
    fixtureSession.character->parameters.hpMax = 1000;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();

    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { bahamut::map::kCharacterScenarioQuestPrefix | 110001U,
          "Man0l0",
          bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "mob auto-attack static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));
    const std::array<std::uint8_t, 8> language{ 0, 0, 0, 0, 1, 0, 0, 0 };
    const auto                        login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login), 0x100, language);
    BAHAMUT_REQUIRE((login.has_value() && ProcessClientSubPacket(runtime, *login).Succeeded()), "mob auto-attack repro should complete login");
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "mob auto-attack repro should prime the session");
    BAHAMUT_REQUIRE(session->character->parameters.hp == session->character->parameters.hpMax, "mob auto-attack repro should clamp creation hp at login");
    const std::uint32_t characterId = session->character->id;

    const std::uint32_t     mobId = bahamut::map::MakeContentNpcActorId(23001, 13);
    bahamut::map::MobState& mob   = runtime.Mobs().GetOrCreate(mobId);
    mob.actorId                   = mobId;
    mob.classId                   = 8;
    mob.zoneId                    = 23001;
    mob.hp                        = 1000;
    mob.hpMax                     = 1000;
    mob.position                  = session->character->position;
    mob.enmity.AddEnmity(characterId, 30.0);

    // Two ticks promote Idle -> Aggro -> Engaged; later ticks pass the
    // auto-attack interval gate so each one swings (misses possible).
    static_cast<void>(runtime.TickMobAt(mobId, 1000));
    static_cast<void>(runtime.TickMobAt(mobId, 2000));
    for (std::uint64_t now = 5100; now <= 35100; now += 3100)
    {
        mob.enmity.AddEnmity(characterId, 30.0);
        static_cast<void>(runtime.TickMobAt(mobId, now));
    }

    const std::uint16_t hpAfter = session->character->parameters.hp;
    BAHAMUT_REQUIRE(hpAfter < session->character->parameters.hpMax, "mob auto-attack through the Lua runtime should pull the player below hpMax");
}

// Replaces math.random with a fixed prefix of draws, then 0.5 forever. The
// physical path draws hit, variance and crit in that order.
static void ForceRandomDraws(bahamut::lua::LuaHost& host, const std::string& draws)
{
    sol::state_view state(host.RawState());
    state.script(
        "local draws = { " + draws + " }; local index = 0; " +
        "math.random = function() index = index + 1; return draws[index] or 0.5 end");
}

namespace
{

struct MobMoveCase
{
    std::uint16_t mobLevel    = 30;
    std::uint16_t playerLevel = 27;
    std::uint64_t delayMs     = 4200;
    double        damageMult  = 1.0;
    bool          notorious   = false;
    const char*   critDraw    = "0.99";
    std::uint16_t basePotency = 100;
};

} // namespace

// Runs one mob TP move through TickMobAt with the production Lua runtime and
// returns the HP the undefended player lost, or -1 when the setup failed.
static int RunMobWeaponSkillTick(const MobMoveCase& moveCase)
{
    bahamut::map::MapSession fixtureSession = MakeSession();

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();

    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { bahamut::map::kCharacterScenarioQuestPrefix | 110001U,
          "Man0l0",
          bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    if (!staticActors.Succeeded())
    {
        return -1;
    }

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));
    const std::array<std::uint8_t, 8> language{ 0, 0, 0, 0, 1, 0, 0, 0 };
    const auto                        login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login), 0x100, language);
    if (!login.has_value() || !ProcessClientSubPacket(runtime, *login).Succeeded())
    {
        return -1;
    }
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr || !session->character.has_value())
    {
        return -1;
    }

    // An undefended, even-evasion player so the Lua amount is the HP lost.
    session->character->parameters.mainSkillLevel = moveCase.playerLevel;
    session->character->parameters.hpMax          = 5000;
    session->character->parameters.hp             = 5000;
    session->defense                              = 0;
    session->vitality                             = 0;
    session->evasion                              = 100;
    const std::uint32_t characterId               = session->character->id;
    const std::uint16_t hpBefore                  = session->character->parameters.hp;

    constexpr std::uint32_t           kMobSkillId = 23144U;
    bahamut::map::MobSkillListCatalog skillLists;
    skillLists.Add(2U, kMobSkillId);
    runtime.SetMobSkillLists(std::move(skillLists));
    bahamut::map::BattleCommandSpec spec;
    spec.commandType   = bahamut::map::BattleCommandType::WeaponSkill;
    spec.scriptName    = "actions/mobskills/default";
    spec.animationId   = 0x13004000U;
    spec.recastSeconds = 3U;
    spec.castTimeMs    = 1000U;
    spec.range         = 6U;
    spec.rangeHeight   = 10U;
    spec.basePotency   = moveCase.basePotency;
    spec.actionType    = 1U;
    runtime.BattleCommands().Register(kMobSkillId, spec);

    const std::uint32_t     mobId = bahamut::map::MakeContentNpcActorId(23001, 13);
    bahamut::map::MobState& mob   = runtime.Mobs().GetOrCreate(mobId);
    mob.actorId                   = mobId;
    mob.classId                   = 2201407U;
    mob.zoneId                    = 23001U;
    mob.level                     = moveCase.mobLevel;
    mob.hpMax                     = 5000U;
    mob.hp                        = 5000U;
    mob.accuracy                  = 100;
    mob.position                  = session->character->position;
    mob.position.x += 2.000;
    mob.homePosition           = mob.position;
    mob.isHostile              = true;
    mob.isNotorious            = moveCase.notorious;
    mob.skillListId            = 2U;
    mob.combatDelayMs          = moveCase.delayMs;
    mob.combatDamageMultiplier = moveCase.damageMult;
    mob.currentAIState         = bahamut::map::MobAIState::Engaged;
    mob.enmity.AddEnmity(characterId, 100.0);
    mob.activeBattleCommand.MarkAttacked(3000U);

    ForceRandomDraws(host, std::string("0.10, 0.50, ") + moveCase.critDraw);
    static_cast<void>(runtime.TickMobAt(mobId, 4000U));
    static_cast<void>(runtime.TickMobAt(mobId, 5000U));

    return static_cast<int>(hpBefore) - static_cast<int>(session->character->parameters.hp);
}

TEST_CASE("Mob weapon skill loss matches the weapon model through the Lua runtime", "[map][map-lua-runtime-scenario]")
{
    MobMoveCase baseline;
    MobMoveCase halved;
    halved.damageMult = 0.5;
    MobMoveCase quick;
    quick.delayMs = 3000;
    MobMoveCase normalCrit;
    normalCrit.mobLevel       = 58;
    normalCrit.playerLevel    = 50;
    normalCrit.critDraw       = "0.0";
    MobMoveCase notoriousCrit = normalCrit;
    notoriousCrit.notorious   = true;

    // A Lv30 mob swings a (7 + level) weapon at its 4.2 s delay: 155 on an
    // undefended Lv27 player. The player keeps a few points of live Defense, so
    // the loss may sit up to one percent under the model value. A flat row
    // potency of 100 would miss it, and a level delta applied again in C++
    // would add about a tenth on top.
    const auto expectLoss = [](const MobMoveCase& moveCase, int model, const std::string& what)
    {
        const int loss = RunMobWeaponSkillTick(moveCase);
        BAHAMUT_REQUIRE((loss <= model && loss >= model - std::max(1, model / 100)), what + " (model " + std::to_string(model) + ", lost " + std::to_string(loss) + ")");
    };

    expectLoss(baseline, 155, "a Lv30 mob TP move should use the weapon model");
    expectLoss(halved, 77, "the pool combat_dmg_mult should halve a mob TP move");
    expectLoss(quick, 170, "the mob swing delay should key the mob TP move");
    expectLoss(normalCrit, 480, "a normal Lv58 mob should crit a Lv50 player");
    expectLoss(notoriousCrit, 331, "a notorious Lv58 mob should not crit a Lv50 player");
}

TEST_CASE("Notorious monster auto-attack never crits a lower-level player", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MobState mob;
    mob.actorId = bahamut::map::MakeContentNpcActorId(23001, 13);
    mob.classId = 2201407U;
    mob.hp      = 100U;
    mob.hpMax   = 100U;

    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = mob.actorId;
    request.targetActorId = 0x100U;
    request.commandType   = bahamut::map::BattleCommandType::AutoAttack;

    const auto swing = [&](bool notorious, std::uint16_t playerLevel)
    {
        bahamut::map::BattleCommandDispatchStats stats;
        stats.sourceAccuracy      = 100U;
        stats.targetEvasion       = 100U;
        stats.sourceLevel         = 58U;
        stats.targetLevel         = playerLevel;
        stats.sourceWeaponDelayMs = 4200U;
        stats.hitDirection        = 4U;
        stats.sourceIsNotorious   = notorious;
        // Hit, variance, then a crit draw that crits whenever the rate is above zero.
        ForceRandomDraws(host, "0.10, 0.50, 0.0");
        return runtime.FireMobBattleCommand(
            mob, 23001U, "sea0Field01", request, stats);
    };

    const bahamut::map::MapLuaRuntimeStatus normal     = swing(false, 50U);
    const bahamut::map::MapLuaRuntimeStatus notorious  = swing(true, 50U);
    const bahamut::map::MapLuaRuntimeStatus equalLevel = swing(true, 58U);

    BAHAMUT_REQUIRE((normal.Succeeded() && normal.runtimeActions.size() == 1U && normal.runtimeActions.front().actionWasCrit), "a normal mob auto-attack should crit a lower-level player");
    BAHAMUT_REQUIRE((notorious.Succeeded() && notorious.runtimeActions.size() == 1U && !notorious.runtimeActions.front().actionWasCrit && notorious.runtimeActions.front().actionAmount < normal.runtimeActions.front().actionAmount), "a notorious monster auto-attack should not crit a lower-level player");
    BAHAMUT_REQUIRE((equalLevel.Succeeded() && equalLevel.runtimeActions.size() == 1U && equalLevel.runtimeActions.front().actionWasCrit), "a notorious monster auto-attack should still crit an equal-level player");
}

TEST_CASE("Lua host runtime dispatches a mob weapon skill", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MobState mob;
    mob.actorId = bahamut::map::MakeContentNpcActorId(23001, 13);
    mob.classId = 2201407U;
    mob.hp      = 100U;
    mob.hpMax   = 100U;

    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = mob.actorId;
    request.targetActorId = 0x100U;
    request.commandType   = bahamut::map::BattleCommandType::WeaponSkill;
    request.commandId     = 23144U;

    const bahamut::map::MapLuaRuntimeStatus status =
        runtime.FireMobBattleCommand(
            mob,
            23001U,
            "sea0Field01",
            request,
            bahamut::map::BattleCommandDispatchStats{});
    const auto action = std::find_if(
        status.runtimeActions.begin(),
        status.runtimeActions.end(),
        [](const bahamut::map::MapLuaRuntimeAction& candidate)
        {
            return candidate.kind ==
                       bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   candidate.targetActorId == 0x100U;
        });

    BAHAMUT_REQUIRE(status.Succeeded(), "mob WeaponSkill production dispatch should succeed");
    BAHAMUT_REQUIRE(status.executed, "mob WeaponSkill production dispatch should execute its handler");
    BAHAMUT_REQUIRE(status.scriptPath == "actions/mobskills/default", "mob WeaponSkill production dispatch should resolve the mobskills path");
    BAHAMUT_REQUIRE(action != status.runtimeActions.end(), "mob WeaponSkill production dispatch should return its action result");
}

TEST_CASE("Lua host runtime dispatches Drain Aspir Absorb and mob skill combat actions", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session = MakeSession();
    session.character->parameters.hp        = 99U;
    session.character->parameters.hpMax     = 100U;
    session.character->parameters.mp        = 95U;
    session.character->parameters.mpMax     = 100U;
    session.character->parameters.tp        = 2995U;
    const std::uint32_t kMobActorId =
        bahamut::map::MakeContentNpcActorId(23001U, 13U);

    const auto findSeed = [&](const auto& predicate) -> std::optional<std::uint64_t>
    {
        sol::state_view state(host.RawState());
        for (std::uint64_t seed = 1; seed < 10000; ++seed)
        {
            host.ReseedRandomForTesting(seed);
            sol::protected_function_result draws = state.safe_script(
                "return math.random(), math.random(), math.random(), math.random()",
                sol::script_pass_on_error);
            if (!draws.valid())
            {
                return std::nullopt;
            }
            const std::array<double, 4> values = {
                draws.get<double>(0), draws.get<double>(1), draws.get<double>(2), draws.get<double>(3)
            };
            if (predicate(values))
            {
                return seed;
            }
        }
        return std::nullopt;
    };
    const auto findLandAndStatusSeed = [&](double resistChance, double statusChance)
    {
        return findSeed([&](const std::array<double, 4>& draws)
                        {
                            return draws[0] > resistChance && draws[1] < statusChance;
                        });
    };
    const auto actionFor = [](
                               const bahamut::map::MapLuaRuntimeStatus& status,
                               bahamut::map::MapLuaRuntimeActionKind    kind,
                               std::uint32_t                            actorId)
        -> const bahamut::map::MapLuaRuntimeAction*
    {
        const auto found = std::find_if(
            status.runtimeActions.begin(), status.runtimeActions.end(), [kind, actorId](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == kind && action.actorId == actorId;
            });
        return found == status.runtimeActions.end() ? nullptr : &*found;
    };

    const std::optional<std::uint64_t> magicHitSeed =
        findLandAndStatusSeed(0.05, 0.75);
    BAHAMUT_REQUIRE(magicHitSeed.has_value(), "a deterministic magic hit/status seed should exist");
    const auto dispatchSpell = [&, kMobActorId](
                                   std::uint32_t                                   commandId,
                                   std::string_view                                scriptName,
                                   const bahamut::map::BattleCommandDispatchStats& stats)
    {
        bahamut::map::BattleCommandRequest request;
        request.sourceActorId = session.ActorId();
        request.targetActorId = kMobActorId;
        request.commandType   = bahamut::map::BattleCommandType::Magic;
        request.commandId     = commandId;
        request.scriptName    = std::string(scriptName);
        host.ReseedRandomForTesting(*magicHitSeed);
        return runtime.FireBattleCommand(session, 23001U, "sea0Field01", request, stats);
    };
    const auto defaultMagicStats = []
    {
        bahamut::map::BattleCommandDispatchStats stats;
        stats.sourceMagicAccuracy      = 1000U;
        stats.sourceAttackMagicPotency = 100U;
        stats.sourceLevel              = 20U;
        stats.targetLevel              = 20U;
        stats.skillBasePotency         = 100U;
        stats.skillActionType          = 2U;
        return stats;
    };

    bahamut::map::BattleCommandDispatchStats drainStats = defaultMagicStats();
    const bahamut::map::MapLuaRuntimeStatus  drain =
        dispatchSpell(28610U, "actions/spells/drain", drainStats);
    const auto damageRow = std::find_if(
        drain.runtimeActions.begin(), drain.runtimeActions.end(), [kMobActorId](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   action.targetActorId == kMobActorId;
        });
    const auto healRow = std::find_if(
        drain.runtimeActions.begin(), drain.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   action.targetActorId == session.ActorId();
        });
    BAHAMUT_REQUIRE((drain.Succeeded() && drain.executed && damageRow != drain.runtimeActions.end() && damageRow->actionAmount > 0U && healRow != drain.runtimeActions.end() && healRow->actionAmount == 1U && healRow->actionHpAbsorb), "Drain should heal only after landed damage and cap its caster heal at missing HP");

    bahamut::map::BattleCommandDispatchStats aspirStats = defaultMagicStats();
    aspirStats.skillActionType                          = 4U;
    aspirStats.skillStatusId                            = 230119U;
    aspirStats.skillStatusChance                        = 0.75F;
    aspirStats.targetMp                                 = 60U;
    aspirStats.targetMpMax                              = 60U;
    const bahamut::map::MapLuaRuntimeStatus aspir =
        dispatchSpell(28614U, "actions/spells/aspir", aspirStats);
    const auto aspirTargetMp = actionFor(
        aspir, bahamut::map::MapLuaRuntimeActionKind::PlayerSetMp, kMobActorId);
    const auto aspirCasterMp = actionFor(
        aspir, bahamut::map::MapLuaRuntimeActionKind::PlayerSetMp, session.ActorId());
    BAHAMUT_REQUIRE((aspir.Succeeded() && aspir.executed), "Aspir production dispatch should execute successfully");
    BAHAMUT_REQUIRE((aspirTargetMp != nullptr && aspirTargetMp->mpValue == 55U), "Aspir should debit target MP to 55; actual=" + (aspirTargetMp == nullptr ? std::string("missing") : std::to_string(aspirTargetMp->mpValue)));
    BAHAMUT_REQUIRE((aspirCasterMp != nullptr && aspirCasterMp->mpValue == 100U), "Aspir should cap caster MP at 100; actual=" + (aspirCasterMp == nullptr ? std::string("missing") : std::to_string(aspirCasterMp->mpValue)));
    BAHAMUT_REQUIRE(actionFor(aspir, bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd, kMobActorId) == nullptr, "the per-cast marker must not become a lasting status");

    bahamut::map::MobState mob;
    mob.actorId = bahamut::map::MakeContentNpcActorId(23001U, 13U);
    mob.classId = 2201407U;
    mob.hp      = 100U;
    mob.hpMax   = 100U;
    bahamut::map::BattleCommandRequest attackRequest;
    attackRequest.sourceActorId = mob.actorId;
    attackRequest.targetActorId = session.ActorId();
    attackRequest.commandType   = bahamut::map::BattleCommandType::WeaponSkill;
    attackRequest.commandId     = 23144U;
    bahamut::map::BattleCommandDispatchStats attackStats;
    attackStats.sourceAccuracy                       = 1000U;
    attackStats.sourceAttackMagicPotency             = 100U;
    attackStats.sourceLevel                          = 20U;
    attackStats.targetLevel                          = 20U;
    attackStats.skillBasePotency                     = 100U;
    attackStats.skillActionType                      = 1U;
    const std::optional<std::uint64_t> attackHitSeed = findSeed(
        [](const std::array<double, 4>& draws)
        {
            return draws[0] < 0.90;
        });
    BAHAMUT_REQUIRE(attackHitSeed.has_value(), "a deterministic Attack modifier hit seed should exist");
    const auto dispatchAttack = [&](std::int32_t attackModifier)
    {
        attackStats.sourceAttackModifier = attackModifier;
        host.ReseedRandomForTesting(*attackHitSeed);
        return runtime.FireMobBattleCommand(
            mob, 23001U, "sea0Field01", attackRequest, attackStats);
    };
    const bahamut::map::MapLuaRuntimeStatus unmodifiedAttack = dispatchAttack(0);
    const bahamut::map::MapLuaRuntimeStatus absorbedAttack   = dispatchAttack(20);
    const auto                              attackDamage     = [&](const bahamut::map::MapLuaRuntimeStatus& status)
        -> const bahamut::map::MapLuaRuntimeAction*
    {
        const auto row = std::find_if(
            status.runtimeActions.begin(), status.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                       action.targetActorId == session.ActorId();
            });
        return row == status.runtimeActions.end() ? nullptr : &*row;
    };
    const auto* baseAttackRow    = attackDamage(unmodifiedAttack);
    const auto* boostedAttackRow = attackDamage(absorbedAttack);
    BAHAMUT_REQUIRE((unmodifiedAttack.Succeeded() && absorbedAttack.Succeeded() && baseAttackRow != nullptr && boostedAttackRow != nullptr && boostedAttackRow->actionAmount == baseAttackRow->actionAmount), "Attack +20 should leave the same seeded mob weaponskill damage unchanged");
    const std::optional<std::uint64_t> mobHitSeed = findSeed(
        [](const std::array<double, 4>& draws)
        {
            return draws[0] > 0.05;
        });
    BAHAMUT_REQUIRE(mobHitSeed.has_value(), "a deterministic mob skill hit seed should exist");
    constexpr std::array<std::uint32_t, 3> kLiveDamageSkills = {
        23144U, 23311U, 23312U
    };
    for (const std::uint32_t commandId : kLiveDamageSkills)
    {
        bahamut::map::BattleCommandRequest request;
        request.sourceActorId = mob.actorId;
        request.targetActorId = session.ActorId();
        request.commandType   = bahamut::map::BattleCommandType::WeaponSkill;
        request.commandId     = commandId;
        bahamut::map::BattleCommandDispatchStats stats;
        stats.sourceMagicAccuracy      = 1000U;
        stats.sourceAttackMagicPotency = 100U;
        stats.sourceLevel              = 20U;
        stats.targetLevel              = 20U;
        stats.skillBasePotency         = 100U;
        stats.skillActionType          = 2U;
        host.ReseedRandomForTesting(*mobHitSeed);
        const bahamut::map::MapLuaRuntimeStatus result = runtime.FireMobBattleCommand(
            mob, 23001U, "sea0Field01", request, stats);
        const auto damage = std::find_if(
            result.runtimeActions.begin(), result.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                       action.targetActorId == session.ActorId();
            });
        BAHAMUT_REQUIRE((result.Succeeded() && result.executed && damage != result.runtimeActions.end() && damage->actionAmount > 0U), "live Foul Bite and Bomb Toss commands should resolve catalog damage through the default route");
    }

    sol::state_view                      state(host.RawState());
    const sol::protected_function_result installBadBreathRandom = state.safe_script(
        "bahamut_test_saved_random = math.random\n"
        "bahamut_test_reset_random = function()\n"
        "  math.random = function() return 0.60 end\n"
        "end",
        sol::script_pass_on_error);
    BAHAMUT_REQUIRE(installBadBreathRandom.valid(), "Bad Breath should install its deterministic random sequence");
    bahamut::map::BattleCommandRequest badBreathRequest;
    badBreathRequest.sourceActorId = mob.actorId;
    badBreathRequest.targetActorId = session.ActorId();
    badBreathRequest.commandType   = bahamut::map::BattleCommandType::WeaponSkill;
    badBreathRequest.commandId     = 23285U;
    badBreathRequest.scriptName    = "actions/mobskills/bad_breath";
    bahamut::map::BattleCommandDispatchStats badBreathStats;
    badBreathStats.sourceMagicAccuracy      = 1000U;
    badBreathStats.sourceAttackMagicPotency = 100U;
    badBreathStats.sourceLevel              = 20U;
    badBreathStats.targetLevel              = 20U;
    badBreathStats.skillBasePotency         = 100U;
    badBreathStats.skillActionType          = 2U;
    const auto dispatchBadBreath            = [&](bool sourceIsNotorious)
    {
        badBreathStats.sourceIsNotorious = sourceIsNotorious;
        static_cast<void>(state.safe_script("bahamut_test_reset_random()", sol::script_pass_on_error));
        return runtime.FireMobBattleCommand(
            mob, 23001U, "sea0Field01", badBreathRequest, badBreathStats);
    };
    const bahamut::map::MapLuaRuntimeStatus normalBadBreath    = dispatchBadBreath(false);
    const bahamut::map::MapLuaRuntimeStatus notoriousBadBreath = dispatchBadBreath(true);
    const auto                              paralysisStatus    = [&](const bahamut::map::MapLuaRuntimeStatus& status)
        -> const bahamut::map::MapLuaRuntimeAction*
    {
        const auto found = std::find_if(
            status.runtimeActions.begin(), status.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd &&
                       action.actorId == session.ActorId() &&
                       action.statusEffectId == 223005U;
            });
        return found == status.runtimeActions.end() ? nullptr : &*found;
    };
    const auto        normalBadBreathStatus      = paralysisStatus(normalBadBreath);
    const auto        notoriousBadBreathStatus   = paralysisStatus(notoriousBadBreath);
    const std::size_t normalBadBreathStatuses    = static_cast<std::size_t>(std::count_if(
        normalBadBreath.runtimeActions.begin(), normalBadBreath.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd &&
                   action.actorId == session.ActorId();
        }));
    const std::size_t notoriousBadBreathStatuses = static_cast<std::size_t>(std::count_if(
        notoriousBadBreath.runtimeActions.begin(), notoriousBadBreath.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd &&
                   action.actorId == session.ActorId();
        }));
    const auto        summarizeBadBreath         = [](const bahamut::map::MapLuaRuntimeStatus& status)
    {
        std::string summary = "path=" + status.scriptPath + " executed=" +
                              (status.executed ? "true" : "false") + " ids=";
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd)
            {
                summary += std::to_string(action.statusEffectId) + ",";
            }
            else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult)
            {
                summary += "push:" + std::to_string(action.targetActorId) + ":" +
                           std::to_string(action.actionAmount) + ",";
            }
        }
        return summary;
    };
    static_cast<void>(state.safe_script(
        "math.random = bahamut_test_saved_random\n"
        "bahamut_test_saved_random = nil\n"
        "bahamut_test_reset_random = nil",
        sol::script_pass_on_error));
    BAHAMUT_REQUIRE((normalBadBreath.Succeeded() && normalBadBreath.executed && normalBadBreathStatus == nullptr && notoriousBadBreath.Succeeded() && notoriousBadBreath.executed && notoriousBadBreathStatus != nullptr && notoriousBadBreathStatus->statusEffectId == 223005U && notoriousBadBreathStatus->statusDuration == 20U && normalBadBreathStatuses == 5U && notoriousBadBreathStatuses == 6U), "the synthetic Bad Breath route should apply only NM-boosted Paralysis; normal{" + summarizeBadBreath(normalBadBreath) + "} notorious{" + summarizeBadBreath(notoriousBadBreath) + "}");

    bahamut::map::BattleCommandDispatchStats tpStats = defaultMagicStats();
    tpStats.skillActionType                          = 4U;
    tpStats.skillStatusId                            = 230119U;
    tpStats.skillStatusChance                        = 0.75F;
    tpStats.targetTp                                 = 2500U;
    const bahamut::map::MapLuaRuntimeStatus absorbTp =
        dispatchSpell(28657U, "actions/spells/absorb_tp", tpStats);
    const auto targetTp = actionFor(
        absorbTp, bahamut::map::MapLuaRuntimeActionKind::PlayerSetTp, kMobActorId);
    const auto casterTp = actionFor(
        absorbTp, bahamut::map::MapLuaRuntimeActionKind::PlayerSetTp, session.ActorId());
    BAHAMUT_REQUIRE((absorbTp.Succeeded() && absorbTp.executed && targetTp != nullptr && targetTp->tpValue == 2495U && casterTp != nullptr && casterTp->tpValue == 3000U), "Absorb TP should debit target TP and stop at the 3000 caster cap");

    constexpr std::array<std::array<std::uint32_t, 3>, 4> kStatAbsorbs = { {
        { 28645U, 223139U, 223143U },
        { 28648U, 223140U, 223144U },
        { 28651U, 223141U, 223145U },
        { 28654U, 223142U, 223146U },
    } };
    for (const auto& fields : kStatAbsorbs)
    {
        bahamut::map::BattleCommandDispatchStats stats = defaultMagicStats();
        stats.skillActionType                          = 4U;
        stats.skillStatusId                            = fields[0] == 28651U ? 230119U : 0U;
        stats.skillStatusChance                        = fields[0] == 28651U ? 0.75F : 0.0F;
        const bahamut::map::MapLuaRuntimeStatus status = dispatchSpell(
            fields[0], "actions/spells/" + std::string(fields[0] == 28645U ? "absorb_atk" : fields[0] == 28648U ? "absorb_def"
                                                                                        : fields[0] == 28651U   ? "absorb_acc"
                                                                                                                : "absorb_eva"),
            stats);
        const auto targetDown = actionFor(
            status, bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd, kMobActorId);
        const auto casterUp = actionFor(
            status, bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd, session.ActorId());
        std::string pairDetails = "command=" + std::to_string(fields[0]) +
                                  " hook=" + status.functionName + " executed=" +
                                  (status.executed ? "true" : "false") + " error=" +
                                  std::to_string(static_cast<int>(status.error)) + " message=" + status.message +
                                  " actions=";
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd)
            {
                pairDetails += std::to_string(action.actorId) + ":" +
                               std::to_string(action.statusEffectId) + ":" +
                               std::to_string(action.statusMagnitude) + ":" +
                               std::to_string(action.statusDuration) + ",";
            }
        }
        BAHAMUT_REQUIRE((status.Succeeded() && status.executed && targetDown != nullptr && targetDown->statusEffectId == fields[1] && targetDown->statusMagnitude == 20U && targetDown->statusDuration == 30U && casterUp != nullptr && casterUp->statusEffectId == fields[2] && casterUp->statusMagnitude == 20U && casterUp->statusDuration == 30U), "each Absorb stat spell should return its target-down/caster-up status pair; " + pairDetails);
    }

    const std::optional<std::uint64_t> physicalHitSeed = findSeed(
        [](const std::array<double, 4>& draws)
        {
            return draws[0] < 0.95 && draws[1] < 0.35;
        });
    BAHAMUT_REQUIRE(physicalHitSeed.has_value(), "a deterministic Firecracker hit/status seed should exist");
    bahamut::map::BattleCommandRequest firecrackerRequest;
    firecrackerRequest.sourceActorId = mob.actorId;
    firecrackerRequest.targetActorId = 0x100U;
    firecrackerRequest.commandType   = bahamut::map::BattleCommandType::WeaponSkill;
    firecrackerRequest.commandId     = 23315U;
    bahamut::map::BattleCommandDispatchStats firecrackerStats;
    firecrackerStats.sourceAccuracy      = 1000U;
    firecrackerStats.sourceLevel         = 20U;
    firecrackerStats.targetLevel         = 20U;
    firecrackerStats.skillBasePotency    = 100U;
    firecrackerStats.skillActionType     = 4U;
    firecrackerStats.skillStatusId       = 223015U;
    firecrackerStats.skillStatusDuration = 5U;
    firecrackerStats.skillStatusChance   = 0.35F;
    host.ReseedRandomForTesting(*physicalHitSeed);
    const bahamut::map::MapLuaRuntimeStatus firecracker = runtime.FireMobBattleCommand(
        mob, 23001U, "sea0Field01", firecrackerRequest, firecrackerStats);
    const auto stun = actionFor(
        firecracker, bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd, 0x100U);
    const auto stunRow = std::find_if(
        firecracker.runtimeActions.begin(), firecracker.runtimeActions.end(), [](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   action.targetActorId == 0x100U;
        });
    BAHAMUT_REQUIRE((firecracker.Succeeded() && firecracker.executed && stun != nullptr && stun->statusEffectId == 223015U && stun->statusDuration == 5U && stunRow != firecracker.runtimeActions.end() && stunRow->actionAmount == 0U), "Firecracker Shower should dispatch a zero-damage Stun from skill metadata");

    firecrackerStats.sourceAccuracy                     = 0U;
    firecrackerStats.targetEvasion                      = 65535U;
    const std::optional<std::uint64_t> physicalMissSeed = findSeed(
        [](const std::array<double, 4>& draws)
        {
            return draws[0] > 0.20;
        });
    BAHAMUT_REQUIRE(physicalMissSeed.has_value(), "a deterministic Firecracker miss seed should exist");
    host.ReseedRandomForTesting(*physicalMissSeed);
    const bahamut::map::MapLuaRuntimeStatus resistedFirecracker = runtime.FireMobBattleCommand(
        mob, 23001U, "sea0Field01", firecrackerRequest, firecrackerStats);
    const auto resistedStun = actionFor(
        resistedFirecracker, bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd, 0x100U);
    const auto resistedRow = std::find_if(
        resistedFirecracker.runtimeActions.begin(), resistedFirecracker.runtimeActions.end(), [](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   action.targetActorId == 0x100U;
        });
    BAHAMUT_REQUIRE((resistedFirecracker.Succeeded() && resistedFirecracker.executed && resistedStun == nullptr && resistedRow != resistedFirecracker.runtimeActions.end() && resistedRow->actionAmount == 0U), "a resisted Firecracker contest should return zero and apply no Stun");
}

// The dispatch carries the attacker's class and live attributes; an
// expected character for the class and level stands in for the scenario player.
static bahamut::map::BattleCommandDispatchStats ExpectedPlayerStats(
    std::uint8_t                             classId,
    std::uint16_t                            level,
    bahamut::map::BattleCommandDispatchStats stats)
{
    const bahamut::map::ExpectedStats expected = bahamut::map::CalculateExpectedStats(bahamut::ClassIdFromValue(classId), level);
    stats.sourceClassId                        = classId;
    stats.sourceLevel                          = level;
    stats.sourceStrength                       = static_cast<std::uint16_t>(expected.strength);
    stats.sourceVitality                       = static_cast<std::uint16_t>(expected.vitality);
    stats.sourceDexterity                      = static_cast<std::uint16_t>(expected.dexterity);
    stats.sourceIntelligence                   = static_cast<std::uint16_t>(expected.intelligence);
    stats.sourceMind                           = static_cast<std::uint16_t>(expected.mind);
    stats.sourcePiety                          = static_cast<std::uint16_t>(expected.piety);
    stats.sourceAttack                         = static_cast<std::uint16_t>(std::floor(
        expected.attack - expected.strength * 2.0 / 3.0 + 0.5));
    return stats;
}

static bool AdvanceToDiscriminatingHitRateDraw(bahamut::lua::LuaHost& host)
{
    sol::state_view                state(host.RawState());
    sol::protected_function_result result = state.safe_script(
        "return math.random(), math.random()",
        sol::script_pass_on_error);
    return result.valid() &&
           NearlyEqual(result.get<double>(0), 0.19316539637479802) &&
           NearlyEqual(result.get<double>(1), 0.95139259309356816);
}

TEST_CASE("Lua host runtime dispatches player auto-attack hit rate", "[map][map-lua-runtime-scenario]")
{
    constexpr std::uint64_t kRandomSeed = 0x0123456789abcdefULL;

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session      = MakeSession();
    session.character->parameters.mainSkill      = bahamut::ClassId::Gla;
    session.character->parameters.mainSkillLevel = 1;

    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = session.character->id;
    request.targetActorId = session.character->id;
    request.commandType   = bahamut::map::BattleCommandType::AutoAttack;

    host.ReseedRandomForTesting(kRandomSeed);
    const bahamut::map::MapLuaRuntimeStatus hit = runtime.FireBattleCommand(
        session,
        23001U,
        "sea0Field01",
        request,
        ExpectedPlayerStats(3U, 1U, bahamut::map::BattleCommandDispatchStats{ 100U, 100U, 0U, 4U, 6U }));

    host.ReseedRandomForTesting(kRandomSeed);
    BAHAMUT_REQUIRE(AdvanceToDiscriminatingHitRateDraw(host), "player auto-attack integration should reach the discriminating seeded draw");
    const bahamut::map::MapLuaRuntimeStatus miss = runtime.FireBattleCommand(
        session,
        23001U,
        "sea0Field01",
        request,
        ExpectedPlayerStats(3U, 1U, bahamut::map::BattleCommandDispatchStats{ 0U, 1000U }));

    // Force the crit roll so the production handler pushes its crit flag.
    sol::state_view state(host.RawState());
    state.script("bahamut.combat.criticalHitRate.calculate = function() return 100 end");
    host.ReseedRandomForTesting(kRandomSeed);
    const bahamut::map::MapLuaRuntimeStatus crit = runtime.FireBattleCommand(
        session,
        23001U,
        "sea0Field01",
        request,
        ExpectedPlayerStats(3U, 1U, bahamut::map::BattleCommandDispatchStats{ 100U, 100U, 0U, 4U, 6U }));

    // The 11 is the Lv1 GLA expected-stat ratio with the fist baseline .
    BAHAMUT_REQUIRE((hit.Succeeded() && hit.executed && hit.runtimeActions.size() == 1U), "player auto-attack integration should execute the production handler");
    BAHAMUT_REQUIRE(!hit.runtimeActions.front().actionWasCrit, "a plain player auto-attack hit should not flag a crit");
    BAHAMUT_REQUIRE((crit.Succeeded() && crit.runtimeActions.size() == 1U && crit.runtimeActions.front().actionWasCrit && crit.runtimeActions.front().actionAmount > hit.runtimeActions.front().actionAmount), "a critical player auto-attack should flag the crit on its row");
    BAHAMUT_REQUIRE((hit.runtimeActions.front().kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult && hit.runtimeActions.front().targetActorId == session.character->id && hit.runtimeActions.front().actionAmount == 11U), "player auto-attack hit should return the mitigated production damage action");
    BAHAMUT_REQUIRE((miss.Succeeded() && miss.executed && miss.runtimeActions.size() == 1U), "player auto-attack miss should execute the production handler");
    BAHAMUT_REQUIRE((miss.runtimeActions.front().kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult && miss.runtimeActions.front().targetActorId == session.character->id && miss.runtimeActions.front().actionAmount == 0U), "player auto-attack rating miss should return zero damage, not fallback damage");
}

TEST_CASE("Lua host runtime dispatches Conjurer Cure from parameters", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    ForceRandomDraws(host, "0.5");
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session           = MakeSession();
    session.character->parameters.mainSkill           = bahamut::ClassId::Cnj;
    session.character->parameters.mainSkillLevel      = 50;
    session.character->parameters.healingMagicPotency = 484;
    session.character->parameters.mind                = 303;
    session.character->parameters.vitality            = 20;
    session.character->parameters.hp                  = 100;
    session.character->parameters.hpMax               = 2000;

    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = session.character->id;
    request.targetActorId = session.character->id;
    request.commandType   = bahamut::map::BattleCommandType::Magic;
    request.commandId     = 27346U;
    request.scriptName    = "actions/spells/cure";
    bahamut::map::BattleCommandDispatchStats stats;
    stats.skillBasePotency = 1000U;

    const bahamut::map::MapLuaRuntimeStatus status = runtime.FireBattleCommand(
        session, 23001U, "sea0Field01", request, stats);
    const auto row = std::find_if(
        status.runtimeActions.begin(), status.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   action.targetActorId == session.character->id;
        });
    // CNJ Cure at magnitude 1000 reads HMP 484, MND 303 and VIT 20 from the
    // character projection: 1.15 * 484 + 0.25 * 303 + 0.1 * 20 = 634.35, a
    // noncritical self heal that rounds to 634.
    BAHAMUT_REQUIRE((status.Succeeded() && status.executed && row != status.runtimeActions.end()), "CNJ Cure should execute and push a self heal row");
    BAHAMUT_REQUIRE((row->actionAmount == 634U && !row->actionWasCrit && !row->actionHpAbsorb), "CNJ Cure should heal from projected HMP and MND");
}

TEST_CASE("Lua host runtime dispatches Provoke enmity", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session      = MakeSession();
    session.character->parameters.mainSkillLevel = 25;

    constexpr std::uint32_t            kMobActorId = 0x500U;
    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = session.character->id;
    request.targetActorId = kMobActorId;
    request.commandType   = bahamut::map::BattleCommandType::Ability;
    request.commandId     = 27180U;
    request.scriptName    = "actions/abilities/provoke";

    const bahamut::map::MapLuaRuntimeStatus status = runtime.FireBattleCommand(
        session,
        23001U,
        "sea0Field01",
        request,
        bahamut::map::BattleCommandDispatchStats{});

    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "Provoke production dispatch should execute its handler");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 1U, "Provoke should produce one enmity action");
    BAHAMUT_REQUIRE((status.runtimeActions.front().kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorAddBaseEnmity && status.runtimeActions.front().actorId == kMobActorId && status.runtimeActions.front().targetActorId == session.character->id && status.runtimeActions.front().actionAmount == 550U), "Provoke should add 550 enmity from its target toward its caster");
}

TEST_CASE("Lua host runtime dispatches mob auto-attack hit rate", "[map][map-lua-runtime-scenario]")
{
    constexpr std::uint64_t kRandomSeed = 0x0123456789abcdefULL;

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MobState          mob;
    mob.actorId = bahamut::map::MakeContentNpcActorId(23001U, 13U);
    mob.classId = 2201407U;
    mob.hp      = 100U;
    mob.hpMax   = 100U;

    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = mob.actorId;
    request.targetActorId = 0x100U;
    request.commandType   = bahamut::map::BattleCommandType::AutoAttack;

    host.ReseedRandomForTesting(kRandomSeed);
    const bahamut::map::MapLuaRuntimeStatus hit = runtime.FireMobBattleCommand(
        mob,
        23001U,
        "sea0Field01",
        request,
        bahamut::map::BattleCommandDispatchStats{ 100U, 100U, 0U, 4U, 6U });

    host.ReseedRandomForTesting(kRandomSeed);
    BAHAMUT_REQUIRE(AdvanceToDiscriminatingHitRateDraw(host), "mob auto-attack integration should reach the discriminating seeded draw");
    const bahamut::map::MapLuaRuntimeStatus miss = runtime.FireMobBattleCommand(
        mob,
        23001U,
        "sea0Field01",
        request,
        bahamut::map::BattleCommandDispatchStats{ 0U, 1000U });

    // The hit deals 15 damage after the multiplicative player-defender cut.
    BAHAMUT_REQUIRE((hit.Succeeded() && hit.executed && hit.runtimeActions.size() == 1U), "mob auto-attack integration should execute the production handler");
    BAHAMUT_REQUIRE((hit.runtimeActions.front().kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult && hit.runtimeActions.front().targetActorId == 0x100U && hit.runtimeActions.front().actionAmount == 15U), "mob auto-attack hit should return the mitigated production damage action");
    BAHAMUT_REQUIRE((miss.Succeeded() && miss.executed && miss.runtimeActions.size() == 1U), "mob auto-attack miss should execute the production handler");
    BAHAMUT_REQUIRE((miss.runtimeActions.front().kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult && miss.runtimeActions.front().targetActorId == 0x100U && miss.runtimeActions.front().actionAmount == 0U), "mob auto-attack rating miss should return zero damage, not fallback damage");
}

TEST_CASE("Lua host runtime scales a player weaponskill by weapon", "[map][map-lua-runtime-scenario]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session      = MakeSession();
    session.character->parameters.mainSkill      = bahamut::ClassId::Gla;
    session.character->parameters.mainSkillLevel = 27;
    const std::uint32_t kMobActorId              = bahamut::map::MakeContentNpcActorId(23001U, 13U);

    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = session.character->id;
    request.targetActorId = kMobActorId;
    request.commandType   = bahamut::map::BattleCommandType::WeaponSkill;
    request.commandId     = 27150U;
    request.scriptName    = "actions/weaponskills/fast_blade";

    bahamut::map::BattleCommandDispatchStats stats;
    stats.sourceAccuracy          = 1000U;
    stats.sourceWeaponDamagePower = 23U;
    stats.sourceWeaponDelayMs     = 2500U;
    stats.targetLevel             = 30U;
    stats.targetDefense           = 136U;
    stats.targetVitality          = 108U;
    stats.skillBasePotency        = 105U;
    stats                         = ExpectedPlayerStats(3U, 27U, stats);

    sol::state_view state(host.RawState());
    state.script("math.random = function() return 0.5 end");
    const bahamut::map::MapLuaRuntimeStatus status = runtime.FireBattleCommand(
        session, 23001U, "sea0Field01", request, stats);
    const auto row = std::find_if(
        status.runtimeActions.begin(), status.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   action.targetActorId == kMobActorId;
        });
    // An expected Lv27 GLA dispatch puts the median Fast Blade at 60, in the A12 band (56-65).
    BAHAMUT_REQUIRE((status.Succeeded() && status.executed && row != status.runtimeActions.end()), "Fast Blade should execute and push a damage row");
    BAHAMUT_REQUIRE(row->actionAmount == 60U, "Fast Blade should scale its potency ratio by weapon DPS and delay");
}

// Runs one Cure-family spell on the production dispatch path and returns the
// heal row that landed on the given target.
static std::optional<std::uint32_t> RunHealSpell(
    bahamut::map::MapSession&                       session,
    std::uint32_t                                   commandId,
    const char*                                     scriptName,
    std::uint32_t                                   targetActorId,
    const bahamut::map::BattleCommandDispatchStats& stats)
{
    bahamut::lua::LuaHost              host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime    runtime(host);
    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = session.character->id;
    request.targetActorId = targetActorId;
    request.commandType   = bahamut::map::BattleCommandType::Magic;
    request.commandId     = commandId;
    request.scriptName    = scriptName;
    sol::state_view state(host.RawState());
    state.script("math.random = function() return 0.5 end");
    const bahamut::map::MapLuaRuntimeStatus status = runtime.FireBattleCommand(
        session, 23001U, "sea0Field01", request, stats);
    const auto row = std::find_if(
        status.runtimeActions.begin(), status.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                   action.targetActorId == targetActorId;
        });
    if (!status.Succeeded() || !status.executed || row == status.runtimeActions.end())
    {
        return std::nullopt;
    }
    return row->actionAmount;
}

TEST_CASE("Lua host runtime shares the Curaga pool across targets", "[map][map-lua-runtime-scenario]")
{
    bahamut::map::MapSession session                  = MakeSession();
    session.character->parameters.mainSkill           = bahamut::ClassId::Cnj;
    session.character->parameters.mainSkillLevel      = 50;
    session.character->parameters.healingMagicPotency = 484;
    session.character->parameters.mind                = 303;
    session.character->parameters.vitality            = 20;
    session.character->parameters.hp                  = 100;
    session.character->parameters.hpMax               = 2000;

    // The cast's variance is 0.9711311: floor(634.35 * 3.4 * variance) = 2094.
    bahamut::map::BattleCommandDispatchStats stats;
    stats.skillBasePotency = 3400U;

    // The dispatch carries every member's pre-cast HP; the target under test
    // is the member at the 1-based index.
    const auto heal = [&](std::vector<std::uint32_t> hps, std::uint16_t index)
    {
        stats.aoeTargetHp    = hps;
        stats.aoeTargetMaxHp = std::vector<std::uint32_t>(hps.size(), 5000U);
        stats.aoeTargetIndex = index;
        stats.targetCount    = static_cast<std::uint16_t>(hps.size());
        return RunHealSpell(session, 27348U, "actions/spells/curaga", session.character->id, stats);
    };
    const std::optional<std::uint32_t> two  = heal({ 1000U, 1000U }, 1U);
    const std::optional<std::uint32_t> four = heal({ 1000U, 1000U, 1000U, 1000U }, 3U);
    const std::optional<std::uint32_t> one  = heal({ 1000U }, 1U);
    // One nearly full member (120 missing) and three hurt ones (700, 700 and
    // 500 missing): the pool of 2094 covers them all, so the nearly full
    // member takes only its 120 and the rest take their own missing HP.
    const std::vector<std::uint32_t>   uneven{ 4880U, 4300U, 4300U, 4500U };
    const std::optional<std::uint32_t> nearlyFull = heal(uneven, 1U);
    const std::optional<std::uint32_t> hurt       = heal(uneven, 2U);
    const std::optional<std::uint32_t> lastHurt   = heal(uneven, 4U);
    // Without a snapshot the lone dispatch is capped at half of the pool.
    stats                  = bahamut::map::BattleCommandDispatchStats{};
    stats.skillBasePotency = 3400U;
    const std::optional<std::uint32_t> unlisted =
        RunHealSpell(session, 27348U, "actions/spells/curaga", session.character->id, stats);

    BAHAMUT_REQUIRE((two.has_value() && four.has_value() && one.has_value() && nearlyFull.has_value() && hurt.has_value() && lastHurt.has_value() && unlisted.has_value()), "Curaga should push a heal row for every member layout");
    BAHAMUT_REQUIRE(*two == 1047U, "two Curaga members should each take half of the pool");
    BAHAMUT_REQUIRE((*four >= 522U && *four <= 523U), "four Curaga members should each take a quarter of the pool");
    BAHAMUT_REQUIRE(*one == 1047U, "a lone Curaga member is capped at half of the pool");
    BAHAMUT_REQUIRE(*nearlyFull == 120U, "a nearly full Curaga member takes only its missing HP");
    BAHAMUT_REQUIRE((*hurt == 700U && *lastHurt == 500U), "the Curaga remainder flows to the hurt members");
    BAHAMUT_REQUIRE(*unlisted == 1047U, "a Curaga dispatch without a snapshot takes half of the pool");
}

TEST_CASE("Lua host runtime heals a naked Gladiator with cross-class Cure", "[map][map-lua-runtime-scenario]")
{
    bahamut::map::MapSession     session   = MakeSession();
    bahamut::map::CharacterCore& character = *session.character;
    character.tribe                        = 1;
    character.parameters.mainSkill         = bahamut::ClassId::Gla;
    character.classLevels.gla              = 27;
    BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(character), "the Lv27 GLA should recalculate");
    character.parameters.hp    = 100;
    character.parameters.hpMax = 2000;

    // HMP rounds 4.8 * 27 + MND 92 / 4 to 153; 1.10 * 153 + 0.1 * VIT 91 rounds to 177.
    bahamut::map::BattleCommandDispatchStats stats;
    stats.skillBasePotency = 1000U;
    const std::optional<std::uint32_t> heal =
        RunHealSpell(session, 27346U, "actions/spells/cure", character.id, stats);
    BAHAMUT_REQUIRE(heal.has_value(), "a cross-class Cure should push a heal row");
    BAHAMUT_REQUIRE(*heal == 177U, "a naked Lv27 GLA Cure should heal near the retail 179");
}

TEST_CASE("Lua host runtime adds bow ammo to Heavy Shot only", "[map][map-lua-runtime-scenario]")
{
    const auto shoot = [](std::uint32_t                   commandId,
                          bahamut::map::BattleCommandType type,
                          const char*                     scriptName,
                          std::uint16_t                   ammo) -> std::optional<std::uint32_t>
    {
        bahamut::lua::LuaHost           host(ProjectScriptsRoot());
        bahamut::map::LuaHostMapRuntime runtime(host);
        bahamut::map::MapSession        session      = MakeSession();
        session.character->parameters.mainSkill      = bahamut::ClassId::Arc;
        session.character->parameters.mainSkillLevel = 20;
        const std::uint32_t kMobActorId              = bahamut::map::MakeContentNpcActorId(23001U, 13U);

        bahamut::map::BattleCommandRequest request;
        request.sourceActorId = session.character->id;
        request.targetActorId = kMobActorId;
        request.commandType   = type;
        request.commandId     = commandId;
        request.scriptName    = scriptName;

        bahamut::map::BattleCommandDispatchStats stats;
        stats.sourceAccuracy              = 1000U;
        stats.sourceWeaponDamagePower     = 46U;
        stats.sourceWeaponAmmoDamagePower = ammo;
        stats.sourceWeaponDelayMs         = 3000U;
        stats.targetLevel                 = 20U;
        stats.targetDefense               = 100U;
        stats.targetVitality              = 70U;
        stats.skillBasePotency            = 100U;
        stats                             = ExpectedPlayerStats(7U, 20U, stats);

        sol::state_view state(host.RawState());
        state.script("math.random = function() return 0.5 end");
        const bahamut::map::MapLuaRuntimeStatus status = runtime.FireBattleCommand(
            session, 23001U, "sea0Field01", request, stats);
        const auto row = std::find_if(
            status.runtimeActions.begin(), status.runtimeActions.end(), [&](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::PushActionResult &&
                       action.targetActorId == kMobActorId;
            });
        if (!status.Succeeded() || !status.executed || row == status.runtimeActions.end())
        {
            return std::nullopt;
        }
        return row->actionAmount;
    };

    const auto heavyBare   = shoot(27228U, bahamut::map::BattleCommandType::WeaponSkill, "actions/weaponskills/heavy_shot", 0U);
    const auto heavyLoaded = shoot(27228U, bahamut::map::BattleCommandType::WeaponSkill, "actions/weaponskills/heavy_shot", 23U);
    const auto lightBare   = shoot(27259U, bahamut::map::BattleCommandType::Ability, "actions/abilities/light_shot", 0U);
    const auto lightLoaded = shoot(27259U, bahamut::map::BattleCommandType::Ability, "actions/abilities/light_shot", 23U);
    BAHAMUT_REQUIRE((heavyBare && heavyLoaded && lightBare && lightLoaded), "Heavy Shot and Light Shot should each push a damage row");
    const double ratio = static_cast<double>(*heavyLoaded) / static_cast<double>(*heavyBare);
    BAHAMUT_REQUIRE((*heavyLoaded > *heavyBare && ratio > 1.4 && ratio < 1.6), "bow ammunition should lift a Heavy Shot by about half");
    BAHAMUT_REQUIRE(*lightBare == *lightLoaded, "bow ammunition should leave Light Shot alone");
}

// The full coliseum loss loop against the real content script: the pin at
// 1 hp must run finishRound to completion - pacify, hp restore, signal -
// through the engine's own tick order. Guards the roster changeState
// surface the offline spec stubs cannot see.
TEST_CASE("Coliseum pinned loss completes through the real content script", "[map][map-lua-runtime-scenario]")
{
    bahamut::map::MapSession fixtureSession    = MakeSession();
    fixtureSession.zoneId                      = 209;
    fixtureSession.character->currentZoneId    = 209;
    fixtureSession.character->parameters.hp    = 31;
    fixtureSession.character->parameters.hpMax = 1000;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition uldah;
    uldah.id        = 209;
    uldah.zoneName  = "wil0Town01a";
    uldah.regionId  = 107;
    uldah.classPath = "/Area/Zone/ZoneMasterTownWilW0";
    (void)zoneRegistry.AddZone(std::move(uldah));

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "coliseum loss repro should prime the session");
    const std::uint32_t characterId      = session->character->id;
    session->character->parameters.hp    = 31;
    session->character->parameters.hpMax = 1000;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(209, 0);
    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 209;
    director.scriptPath      = "Quest/QuestDirectorMan0u101";
    director.hasContentGroup = true;
    session->directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session->sessionId;
    contentArea.starterActorId  = characterId;
    contentArea.parentZoneId    = 209;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "Man0u101";
    contentArea.areaName        = "SimpleContentMan0u101";
    contentArea.directorPath    = "Quest/QuestDirectorMan0u101";
    session->contentAreas.push_back(std::move(contentArea));

    // Real onCreate populates the script's arenaState upvalue in the shared
    // Lua VM; its spawn/lock effects are mirrored manually below because the
    // engine's action-apply layer is not reachable from here.
    bahamut::map::MapLuaRuntimeStatus onCreate =
        luaRuntime.CallContentHook(*session, 209, "wil0Town01a", 0, "onCreate");
    BAHAMUT_REQUIRE((onCreate.Succeeded() && onCreate.executed), "coliseum loss repro onCreate should run");

    // Live arena coordinates: the gladiator spawns ~29y from the player and
    // must walk in before the first swing lands.
    session->character->position = { -199.878, 175.024, 160.217, 1.549 };

    const std::uint32_t     gladiatorId = bahamut::map::MakeContentBattleNpcActorId(209, 0, 209000);
    bahamut::map::MobState& gladiator   = runtime.Mobs().GetOrCreate(gladiatorId);
    gladiator.actorId                   = gladiatorId;
    gladiator.classId                   = 2280157;
    gladiator.zoneId                    = 209;
    gladiator.hp                        = 1000;
    gladiator.hpMax                     = 1000;
    gladiator.position                  = { -170.794, 174.984, 160.326, -1.580 };
    gladiator.homePosition              = gladiator.position;
    gladiator.roamRadius                = 0.0;
    gladiator.minimumHpLock             = true;

    bahamut::map::MapContentActorState gladiatorActor;
    gladiatorActor.contentAreaId   = 0;
    gladiatorActor.actorNumber     = 36;
    gladiatorActor.actorId         = gladiatorId;
    gladiatorActor.actorClassId    = 2280157;
    gladiatorActor.battleNpcId     = 209000;
    gladiatorActor.battleNpcPoolId = 16;
    gladiatorActor.actorState      = 2;
    gladiatorActor.isBattleNpc     = true;
    gladiatorActor.isHostile       = true;
    gladiatorActor.uniqueId        = "Tourney_Gladiator";
    gladiatorActor.position        = gladiator.position;
    session->contentAreas[0].spawnedActors.push_back(std::move(gladiatorActor));

    session->actorModifiers.push_back({ characterId, 114, 1 });

    // The player fights back, so the loop also proves the pacify holds
    // against the re-aggro a live player's own swings would seed.
    static_cast<void>(runtime.EngagePlayer(0x100, gladiatorId));

    // One-second engine steps in scheduler order. The gladiator closes the
    // gap in a few seconds, then swings every 3s at ~10 damage with a 20%
    // miss roll; 31 hp needs 3 landed hits, so ~85 swing chances make a
    // never-pinned run vanishingly unlikely, and the remaining ticks prove
    // the loss beat holds after it fires.
    for (std::uint64_t now = 1000; now <= 90000; now += 1000)
    {
        static_cast<void>(runtime.TickBattleCommandsAt(0x100, now));
        static_cast<void>(runtime.TickMobAt(gladiatorId, now));
        runtime.TickContentUpdate(now);
    }

    const bahamut::map::MapContentActorState* rosterGladiator = nullptr;
    for (const bahamut::map::MapContentActorState& actor :
         session->contentAreas[0].spawnedActors)
    {
        if (actor.actorId == gladiatorId)
        {
            rosterGladiator = &actor;
        }
    }
    const bahamut::map::MobState* finalGladiator =
        runtime.Mobs().Get(gladiatorId);

    BAHAMUT_REQUIRE(session->character->parameters.hp == 1000, "the pinned loss should restore the player to full hp");
    BAHAMUT_REQUIRE((rosterGladiator != nullptr && rosterGladiator->actorState == 0), "the pinned loss should pacify the gladiator");
    BAHAMUT_REQUIRE((finalGladiator == nullptr || finalGladiator->currentAIState != bahamut::map::MobAIState::Engaged), "the pacified gladiator should drop out of Engaged");
    BAHAMUT_REQUIRE((session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget && !session->isAutoAttackEnabled), "the loss beat should sheathe the fighting player");
}

// The full deck duel against the real content script: both duelists
// auto-attack each other through the engine's own tick order until one
// falls, and the survivor tick must record the winner, pacify the survivor,
// restore the player and raise the duel signal. The Signal park on an
// unrelated name is a probe: with no waiter the runtime drops a signal, with
// a mismatched park it stashes it, which is the only observable here.
TEST_CASE("Deck duel survivor completes through the real content script", "[map][map-lua-runtime-scenario]")
{
    bahamut::map::MapSession fixtureSession    = MakeSession();
    fixtureSession.zoneId                      = 192;
    fixtureSession.character->currentZoneId    = 192;
    fixtureSession.character->parameters.hp    = 400;
    fixtureSession.character->parameters.hpMax = 1000;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition rhotanoSea;
    rhotanoSea.id        = 192;
    rhotanoSea.zoneName  = "ocn1Battle01";
    rhotanoSea.regionId  = 112;
    rhotanoSea.classPath = "/Area/Zone/ZoneMasterBattleOcnO1";
    (void)zoneRegistry.AddZone(std::move(rhotanoSea));

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "deck duel repro should prime the session");
    const std::uint32_t characterId      = session->character->id;
    session->character->parameters.hp    = 400;
    session->character->parameters.hpMax = 1000;
    // The duty runs at journal 20 with Prog 20; the win path moves neither,
    // so this is the live shape rather than a precondition of the loop.
    session->character->scenarioQuests.push_back({ 3, 110004, "{}", 0, 20 });
    session->character->vars.push_back({ "Quest[110004]Prog", 20, 0 });

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(192, 0);
    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 192;
    director.scriptPath      = "Quest/QuestDirectorMan2l001";
    director.hasContentGroup = true;
    session->directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session->sessionId;
    contentArea.starterActorId  = characterId;
    contentArea.parentZoneId    = 192;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "Man2l001";
    contentArea.areaName        = "SimpleContentMan2l001";
    contentArea.directorPath    = "Quest/QuestDirectorMan2l001";
    session->contentAreas.push_back(std::move(contentArea));

    // Real onCreate populates the script's run state upvalue in the shared
    // Lua VM; its spawn and lock effects are mirrored manually below because
    // the engine's action-apply layer is not reachable from here.
    bahamut::map::MapLuaRuntimeStatus onCreate =
        luaRuntime.CallContentHook(*session, 192, "ocn1Battle01", 0, "onCreate");
    BAHAMUT_REQUIRE((onCreate.Succeeded() && onCreate.executed), "deck duel repro onCreate should run");

    // The open top deck landing the quest warps to; the player stands back.
    session->character->position = { 1829.296, 16.347, 1825.281, -0.023 };

    struct DuelistSpec
    {
        std::uint32_t                   battleNpcId  = 0;
        std::uint32_t                   poolId       = 0;
        std::uint32_t                   actorClassId = 0;
        std::string_view                uniqueId;
        bahamut::map::CharacterPosition position;
    };

    // 2.05 yalms apart on the open top deck, inside the 3.0 melee reach, so
    // neither duelist has to walk before the first swing.
    const std::array<DuelistSpec, 2> duelists = {
        { { 192000, 22, 2290011, "Emerick", { 1823.832, 16.352, 1841.809, 0.004 } },
          { 192001, 23, 2290012, "Merodaulyn", { 1823.838, 16.352, 1843.863, -3.137 } } }
    };
    std::array<std::uint32_t, 2> duelistIds{};
    for (std::size_t index = 0; index < duelists.size(); ++index)
    {
        const DuelistSpec&  spec = duelists[index];
        const std::uint32_t actorId =
            bahamut::map::MakeContentBattleNpcActorId(192, 0, spec.battleNpcId);
        duelistIds[index] = actorId;

        // 60 hp against the NPC auto-attack roll ends the duel well inside
        // the tick cap below without any scripted hit.
        bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(actorId);
        mob.actorId                 = actorId;
        mob.classId                 = spec.actorClassId;
        mob.zoneId                  = 192;
        mob.hp                      = 60;
        mob.hpMax                   = 60;
        mob.position                = spec.position;
        mob.homePosition            = spec.position;
        mob.roamRadius              = 0.0;
        mob.minimumHpLock           = false;

        bahamut::map::MapContentActorState actor;
        actor.contentAreaId   = 0;
        actor.actorNumber     = spec.battleNpcId;
        actor.actorId         = actorId;
        actor.actorClassId    = spec.actorClassId;
        actor.battleNpcId     = spec.battleNpcId;
        actor.battleNpcPoolId = spec.poolId;
        actor.actorState      = 2;
        actor.isBattleNpc     = true;
        actor.isHostile       = true;
        actor.uniqueId        = std::string(spec.uniqueId);
        actor.position        = spec.position;
        session->contentAreas[0].spawnedActors.push_back(std::move(actor));
    }

    session->actorModifiers.push_back({ characterId, 114, 1 });

    bahamut::map::MapEventCoroutineWait signalProbe;
    signalProbe.waitKind             = bahamut::map::MapCoroutineWaitKind::Signal;
    signalProbe.signalName           = "deckDuelProbe";
    session->backgroundCoroutineWait = signalProbe;

    const std::string winnerVarName = "Quest[110004]DuelWinner";
    const auto        findWinnerVar = [&session, &winnerVarName]() -> const bahamut::map::CharacterVar*
    {
        for (const bahamut::map::CharacterVar& var : session->character->vars)
        {
            if (var.name == winnerVarName)
            {
                return &var;
            }
        }
        return nullptr;
    };

    // One-second engine steps in scheduler order. The player never engages, so
    // the script opens the fight after its 60s idle grace; the mutual engage
    // then takes two mob ticks to reach Engaged and each duelist swings
    // every 3s with a 20% miss roll, so 60 hp falls within a minute more; the
    // cap leaves room for a long miss streak on both sides.
    for (std::uint64_t now = 1000; now <= 300000 && findWinnerVar() == nullptr; now += 1000)
    {
        for (const std::uint32_t actorId : duelistIds)
        {
            static_cast<void>(runtime.TickMobAt(actorId, now));
        }
        runtime.TickContentUpdate(now);
    }

    const bahamut::map::MapContentActorState* survivor = nullptr;
    std::size_t                               standing = 0;
    for (const bahamut::map::MapContentActorState& actor :
         session->contentAreas[0].spawnedActors)
    {
        if (!actor.isDefeated)
        {
            survivor = &actor;
            ++standing;
        }
    }
    const bahamut::map::CharacterVar* winner = findWinnerVar();
    BAHAMUT_REQUIRE((standing == 1 && survivor != nullptr), "the duel should end with exactly one duelist standing");
    BAHAMUT_REQUIRE(winner != nullptr, "the survivor tick should record the DuelWinner var");

    const std::int32_t            expectedWinner = survivor->actorClassId == 2290011 ? 1 : 2;
    const bahamut::map::MobState* finalSurvivor  = runtime.Mobs().Get(survivor->actorId);

    BAHAMUT_REQUIRE(winner->value == expectedWinner, "DuelWinner should name the survivor: 1 for Emerick, 2 for Merodaulyn");
    BAHAMUT_REQUIRE(survivor->actorState == 0, "the survivor tick should pacify the survivor");
    BAHAMUT_REQUIRE((finalSurvivor == nullptr || finalSurvivor->currentAIState != bahamut::map::MobAIState::Engaged), "the pacified survivor should drop out of Engaged");
    BAHAMUT_REQUIRE(session->character->parameters.hp == 1000, "the survivor tick should restore the player to full hp");
    BAHAMUT_REQUIRE(std::find(session->pendingLuaSignals.begin(), session->pendingLuaSignals.end(), "duelFought") != session->pendingLuaSignals.end(), "the survivor tick should raise the duelFought signal");
}

TEST_CASE("Fixed enmity is flat at every level", "[map][lua][enmity][map-lua-runtime-scenario]")
{
    using namespace bahamut::map;
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    LuaHostMapRuntime     runtime(host);
    auto                  session = MakeSession();

    struct Row
    {
        std::uint16_t    commandId;
        std::string_view scriptName;
        std::uint16_t    level;
        std::uint32_t    expected;
    };

    for (const Row row : {
             Row{ 27180U, "actions/abilities/provoke", 50U, 550U },
             Row{ 27180U, "actions/abilities/provoke", 40U, 550U },
             Row{ 27180U, "actions/abilities/provoke", 25U, 550U },
             Row{ 27142U, "actions/abilities/rampart", 50U, 190U },
             Row{ 27142U, "actions/abilities/rampart", 40U, 190U },
             Row{ 27142U, "actions/abilities/rampart", 25U, 190U },
             Row{ 27145U, "actions/abilities/flash", 50U, 380U },
             Row{ 27145U, "actions/abilities/flash", 40U, 380U },
             Row{ 27145U, "actions/abilities/flash", 25U, 380U } })
    {
        CAPTURE(row.commandId, row.level);
        session.character->parameters.mainSkillLevel = row.level;
        BattleCommandRequest request;
        request.sourceActorId = session.character->id;
        request.targetActorId = 0x500U;
        request.commandType   = BattleCommandType::Ability;
        request.commandId     = row.commandId;
        request.scriptName    = row.scriptName;
        const auto status     = runtime.FireBattleCommand(
            session, 23001U, "sea0Field01", request, BattleCommandDispatchStats{});
        REQUIRE(status.Succeeded());
        REQUIRE(status.executed);
        const auto enmity = std::find_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
                                         {
                                             return action.kind == MapLuaRuntimeActionKind::ContentActorAddBaseEnmity;
                                         });
        REQUIRE(enmity != status.runtimeActions.end());
        CHECK(enmity->actorId == request.targetActorId);
        CHECK(enmity->targetActorId == request.sourceActorId);
        CHECK(enmity->actionAmount == row.expected);
    }
}
