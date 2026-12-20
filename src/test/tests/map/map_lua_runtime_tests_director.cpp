#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "map_lua_runtime_tests_common.h"

using namespace bahamut::test::map_lua_runtime;

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::filesystem::path DirectorScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_directors";
}

static std::filesystem::path DirectorLookupScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_director_lookup";
}

static std::filesystem::path DirectorContentGroupScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_director_content_groups";
}

static std::filesystem::path GuildleveDirectorScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" /
           "fixtures" / "lua" / "map_runtime_guildleve_directors";
}

static std::filesystem::path ContentAreaScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_content_areas";
}

static bahamut::map::MapSession MakeContentRosterSession(const std::string& areaName)
{
    bahamut::map::MapSession session    = MakeSession();
    session.character->parameters.hp    = 1500;
    session.character->parameters.hpMax = 1500;
    session.character->actorState =
        static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStateActive);
    session.attackTarget        = bahamut::map::MakeNpcActorId(23001, 1);
    session.isAutoAttackEnabled = true;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0u001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaName        = areaName;
    contentArea.directorPath    = "Quest/QuestDirectorMan0u001";

    const auto pushActor = [&contentArea](
                               std::uint32_t number,
                               bool          isBattleNpc,
                               bool          isHostile,
                               bool          isDefeated,
                               std::uint16_t actorState,
                               std::uint32_t hp)
    {
        bahamut::map::MapContentActorState actor;
        actor.contentAreaId = 0;
        actor.actorNumber   = number;
        actor.actorId       = bahamut::map::MakeNpcActorId(23001, number);
        actor.isBattleNpc   = isBattleNpc;
        actor.isHostile     = isHostile;
        actor.isDefeated    = isDefeated;
        actor.actorState    = actorState;
        actor.combatEngaged =
            actorState == static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStateActive);
        actor.hp       = hp;
        actor.hpMax    = hp;
        actor.position = bahamut::map::CharacterPosition{ 1.000, 2.000, 3.000, 0.000 };
        contentArea.spawnedActorIds.push_back(actor.actorId);
        contentArea.spawnedActors.push_back(std::move(actor));
    };

    const std::uint16_t active = static_cast<std::uint16_t>(
        bahamut::protocol::map::kSetActorStateActive);
    const std::uint16_t dead = static_cast<std::uint16_t>(
        bahamut::protocol::map::kSetActorStateDead);
    pushActor(1, true, true, false, active, 250);  // live hostile
    pushActor(2, true, true, false, active, 250);  // live hostile
    pushActor(3, true, true, true, active, 250);   // defeated hostile (filtered)
    pushActor(4, true, false, false, active, 600); // live ally
    pushActor(5, true, false, false, dead, 500);   // dead-state ally (filtered)
    pushActor(6, false, false, false, active, 0);  // prop, never rostered

    session.contentAreas.push_back(std::move(contentArea));
    return session;
}

// A tick of the real SimpleContent30010 duty needs the run its onCreate began.
// Native creates that run before any tick, so a hand-built area begins it here
// on a throwaway session of the same runtime and then ticks under the same id.
static void BeginSimpleContent30010Run(bahamut::map::LuaHostMapRuntime& runtime, std::uint64_t runId)
{
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    session.zoneId                   = 166;
    session.character->currentZoneId = 166;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 166;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = runId;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 166;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "man0g01";
    contentArea.areaName        = "SimpleContent30010";
    contentArea.directorPath    = "Quest/QuestDirectorMan0g001";
    session.contentAreas.push_back(std::move(contentArea));

    const bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 166, "fst0Battle03", 0, "onCreate");
    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "SimpleContent30010 should begin its run before a tick");
}

TEST_CASE("Lua host runtime captures director actions", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(DirectorScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> missingWasNil =
        host.GetGlobalNumber("DIRECTOR_MISSING_WAS_NIL");
    std::optional<double> createdActorId =
        host.GetGlobalNumber("DIRECTOR_CREATED_ACTOR_ID");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call director action fixture");
    BAHAMUT_REQUIRE((missingWasNil.has_value() && *missingWasNil == 1.0), "LuaHost map runtime should return nil for missing directors");
    BAHAMUT_REQUIRE((createdActorId.has_value() && *createdActorId == static_cast<double>(directorActorId)), "LuaHost map runtime should expose created director actor id");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 5, "LuaHost map runtime should capture director action flow");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector, "LuaHost map runtime should capture createDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == directorActorId, "LuaHost map runtime should capture createDirector actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].directorPath == "OpeningDirector", "LuaHost map runtime should capture createDirector path");
    BAHAMUT_REQUIRE(!login.runtimeActions[0].directorHasContentGroup, "LuaHost map runtime should capture createDirector content group flag");
    BAHAMUT_REQUIRE(login.runtimeActions[0].luaParams.size() == 2, "LuaHost map runtime should capture createDirector extra params");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && login.runtimeActions[0].luaParams[0].numberValue == 17.0), "LuaHost map runtime should capture createDirector numeric param");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[1].type == bahamut::map::MapLuaRuntimeActionArgumentType::String && login.runtimeActions[0].luaParams[1].stringValue == "seed"), "LuaHost map runtime should capture createDirector string param");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::AddDirector, "LuaHost map runtime should capture addDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].actorId == directorActorId, "LuaHost map runtime should capture addDirector actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector, "LuaHost map runtime should capture startDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == directorActorId, "LuaHost map runtime should capture startDirector actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].directorSpawnImmediate, "LuaHost map runtime should capture startDirector spawn flag");
    BAHAMUT_REQUIRE((login.runtimeActions[2].luaParams.size() == 1 && login.runtimeActions[2].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::String && login.runtimeActions[2].luaParams[0].stringValue == "start"), "LuaHost map runtime should capture startDirector params");
    BAHAMUT_REQUIRE(login.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector, "LuaHost map runtime should capture setLoginDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[3].actorId == directorActorId, "LuaHost map runtime should capture setLoginDirector actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::KickEvent, "LuaHost map runtime should capture director KickEvent action");
    BAHAMUT_REQUIRE(login.runtimeActions[4].actorId == directorActorId, "LuaHost map runtime should capture director KickEvent actor id");
}

TEST_CASE("Lua host runtime captures Guildleve director actions", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost host(GuildleveDirectorScriptsRoot());
    BAHAMUT_REQUIRE(host.StartupSucceeded(), "Guildleve Director fixture should load its canonical framework dependencies");
    bahamut::map::MapLuaGuildleveEntry catalog;
    catalog.guildleveId = 120;
    bahamut::map::LuaHostMapRuntime runtime(host, {}, {}, {}, {}, {}, {}, { catalog });
    bahamut::map::MapSession        session = MakeSession();
    const std::uint32_t             directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    const bahamut::map::MapLuaRuntimeStatus login = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");

    const std::optional<double> createdActorId =
        host.GetGlobalNumber("GUILDLEVE_DIRECTOR_ACTOR_ID");
    const std::optional<double> guildleveId =
        host.GetGlobalNumber("GUILDLEVE_DIRECTOR_ID");
    const std::optional<double> difficulty =
        host.GetGlobalNumber("GUILDLEVE_DIRECTOR_DIFFICULTY");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call guildleve director fixture");
    BAHAMUT_REQUIRE(createdActorId == static_cast<double>(directorActorId), "LuaHost map runtime should return the guildleve director");
    BAHAMUT_REQUIRE(guildleveId == 120.0, "LuaHost map runtime should expose the guildleve id");
    BAHAMUT_REQUIRE(difficulty == 3.0, "LuaHost map runtime should expose the selected difficulty");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 11, "LuaHost map runtime should capture every guildleve action and invalid call");

    const auto& actions = login.runtimeActions;
    BAHAMUT_REQUIRE((actions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector && actions[0].actorId == directorActorId && actions[0].guildleveId == 120 && actions[0].guildleveDifficulty == 3 && actions[0].directorPath == "Guildleve/GuildleveCommon" && actions[0].memberActorId == 0x100), "LuaHost map runtime should capture createGuildleveDirector");
    BAHAMUT_REQUIRE(actions[1].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve, "LuaHost map runtime should capture startGuildleve");
    BAHAMUT_REQUIRE(actions[2].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorSyncGuildleve, "LuaHost map runtime should capture syncAllInfo");
    BAHAMUT_REQUIRE((actions[3].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorUpdateGuildleveAim && actions[3].guildleveIndex == 2 && actions[3].guildleveAimValue == 7), "LuaHost map runtime should capture updateAimNumNow");
    BAHAMUT_REQUIRE((actions[4].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorUpdateGuildleveMarkers && actions[4].guildleveIndex == 2 && actions[4].guildleveMarkerPosition.x == 1.5 && actions[4].guildleveMarkerPosition.y == 2.25 && actions[4].guildleveMarkerPosition.z == -3.5), "LuaHost map runtime should capture updateMarkers");
    BAHAMUT_REQUIRE((actions[5].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorUpdateGuildleveWork && actions[5].guildleveIndex == 2 && actions[5].guildleveWork == std::array<std::uint32_t, 2>{ 300, 1 }), "LuaHost map runtime should capture updateWork");
    BAHAMUT_REQUIRE((actions[6].kind == bahamut::map::MapLuaRuntimeActionKind::InvalidGuildleveCall && actions[6].actorId == 0), "LuaHost map runtime should fail malformed updateWork closed");
    BAHAMUT_REQUIRE((actions[7].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorEndGuildleve && actions[7].guildleveSucceeded), "LuaHost map runtime should capture endGuildleve");
    BAHAMUT_REQUIRE((actions[8].kind == bahamut::map::MapLuaRuntimeActionKind::InvalidGuildleveCall && actions[8].actorId == 0), "LuaHost map runtime should fail malformed endGuildleve closed");
    BAHAMUT_REQUIRE(actions[9].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAbandonGuildleve, "LuaHost map runtime should capture abandonGuildleve");
    BAHAMUT_REQUIRE(actions[10].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorEnd, "LuaHost map runtime should capture endDirector");
}

TEST_CASE("Lua host runtime returns modeled directors", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(DirectorLookupScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId = 0;
    director.actorId    = directorActorId;
    director.zoneId     = 23001;
    director.scriptPath = "OpeningDirector";
    director.isOwned    = true;
    session.directors.push_back(director);
    session.nextDirectorId = 1;

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> missingWasNil =
        host.GetGlobalNumber("DIRECTOR_LOOKUP_MISSING_WAS_NIL");
    std::optional<double> lookupActorId =
        host.GetGlobalNumber("DIRECTOR_LOOKUP_ACTOR_ID");
    std::optional<double> guildleveMethodsMissing =
        host.GetGlobalNumber("DIRECTOR_LOOKUP_GUILDLEVE_METHODS_MISSING");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call modeled director fixture");
    BAHAMUT_REQUIRE((missingWasNil.has_value() && *missingWasNil == 1.0), "LuaHost map runtime should return nil for missing modeled directors");
    BAHAMUT_REQUIRE((lookupActorId.has_value() && *lookupActorId == static_cast<double>(directorActorId)), "LuaHost map runtime should return modeled directors by script path");
    BAHAMUT_REQUIRE(guildleveMethodsMissing == 1.0, "LuaHost map runtime should keep guildleve methods off generic directors");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 1, "LuaHost map runtime should capture modeled director method calls");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector, "LuaHost map runtime should capture modeled director startDirector");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == directorActorId, "LuaHost map runtime should capture modeled director actor id");
    BAHAMUT_REQUIRE(!login.runtimeActions[0].directorSpawnImmediate, "LuaHost map runtime should capture modeled director spawn flag");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams.size() == 1 && login.runtimeActions[0].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::String && login.runtimeActions[0].luaParams[0].stringValue == "lookup"), "LuaHost map runtime should capture modeled director params");
}

TEST_CASE("Lua host runtime captures director content group actions", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(DirectorContentGroupScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> contentDirectorActorId =
        host.GetGlobalNumber("CONTENT_DIRECTOR_ACTOR_ID");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call director content group fixture");
    BAHAMUT_REQUIRE((contentDirectorActorId.has_value() && *contentDirectorActorId == static_cast<double>(directorActorId)), "LuaHost map runtime should expose content group director actor id");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 5, "LuaHost map runtime should capture director content group flow");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector, "LuaHost map runtime should capture content group createDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == directorActorId, "LuaHost map runtime should capture content group director actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].directorHasContentGroup, "LuaHost map runtime should capture content group flag");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams.size() == 1 && login.runtimeActions[0].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && login.runtimeActions[0].luaParams[0].numberValue == 30002.0), "LuaHost map runtime should capture content group createDirector params");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::AddDirector, "LuaHost map runtime should capture content group addDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].actorId == directorActorId, "LuaHost map runtime should capture content group addDirector actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture director addMember action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == directorActorId, "LuaHost map runtime should capture director addMember director id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].memberActorId == 0x100, "LuaHost map runtime should capture director addMember player id");
    BAHAMUT_REQUIRE(login.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture director self addMember action");
    BAHAMUT_REQUIRE(login.runtimeActions[3].actorId == directorActorId, "LuaHost map runtime should capture director self addMember director id");
    BAHAMUT_REQUIRE(login.runtimeActions[3].memberActorId == directorActorId, "LuaHost map runtime should capture director self addMember member id");
    BAHAMUT_REQUIRE(login.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup, "LuaHost map runtime should capture startContentGroup action");
    BAHAMUT_REQUIRE(login.runtimeActions[4].actorId == directorActorId, "LuaHost map runtime should capture startContentGroup director id");
}

TEST_CASE("Lua host runtime captures direct content group add member", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost host(DirectorContentGroupScriptsRoot());
    const std::uint32_t   directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t scriptActorId =
        bahamut::map::MakeNpcActorId(23001, 1);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { scriptActorId, "Papalymo" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        scriptActorEntries);

    bahamut::map::MapSession       session = MakeSession();
    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "OpeningDirector";
    director.contentGroupId  = bahamut::map::kFirstContentGroupId;
    director.hasContentGroup = true;
    director.isOwned         = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallDirectorHook(
            session,
            23001,
            "sea0Field01",
            directorActorId);

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call director content group main");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute director content group main");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Director, "LuaHost map runtime should report director hook");
    BAHAMUT_REQUIRE(status.scriptPath == "directors/OpeningDirector", "LuaHost map runtime should report director script path");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 3, "LuaHost map runtime should capture direct contentGroup addMember calls");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should route player contentGroup addMember");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == directorActorId, "LuaHost map runtime should preserve content group director id");
    BAHAMUT_REQUIRE(status.runtimeActions[0].memberActorId == 0x100, "LuaHost map runtime should capture player member");
    BAHAMUT_REQUIRE(status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should route director contentGroup addMember");
    BAHAMUT_REQUIRE(status.runtimeActions[1].actorId == directorActorId, "LuaHost map runtime should preserve director member owner");
    BAHAMUT_REQUIRE(status.runtimeActions[1].memberActorId == directorActorId, "LuaHost map runtime should capture director member");
    BAHAMUT_REQUIRE(status.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should route script actor contentGroup addMember");
    BAHAMUT_REQUIRE(status.runtimeActions[2].actorId == directorActorId, "LuaHost map runtime should preserve script actor member owner");
    BAHAMUT_REQUIRE(status.runtimeActions[2].memberActorId == scriptActorId, "LuaHost map runtime should capture script actor member");
}

TEST_CASE("Lua host runtime calls the quest director Man0g001 main", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.contentGroupId  = bahamut::map::kFirstContentGroupId;
    director.hasContentGroup = true;
    director.isOwned         = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallDirectorHook(
            session,
            23001,
            "sea0Field01",
            directorActorId);

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call QuestDirectorMan0g001 main");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute QuestDirectorMan0g001 main");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Director, "LuaHost map runtime should report director hook");
    BAHAMUT_REQUIRE(status.scriptPath == "directors/Quest/QuestDirectorMan0g001", "LuaHost map runtime should report QuestDirectorMan0g001 script path");
    BAHAMUT_REQUIRE(status.functionName == "main", "LuaHost map runtime should report director main");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 1, "LuaHost map runtime should capture QuestDirectorMan0g001 action flow");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup, "LuaHost map runtime should capture QuestDirectorMan0g001 startContentGroup");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == directorActorId, "LuaHost map runtime should preserve QuestDirectorMan0g001 director id");
}

TEST_CASE("Lua host runtime captures content area actions", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t contentActorId =
        bahamut::map::MakeContentSpawnActorId(23001, 0, 1);

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> contentAreaDirectorActorId =
        host.GetGlobalNumber("CONTENT_AREA_DIRECTOR_ACTOR_ID");
    std::optional<double> contentAreaActorId =
        host.GetGlobalNumber("CONTENT_AREA_ACTOR_ID");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call content area fixture");
    BAHAMUT_REQUIRE((contentAreaDirectorActorId.has_value() && *contentAreaDirectorActorId == static_cast<double>(directorActorId)), "LuaHost map runtime should expose content area director actor id");
    BAHAMUT_REQUIRE((contentAreaActorId.has_value() && *contentAreaActorId == static_cast<double>(contentActorId)), "LuaHost map runtime should expose spawned content actor id");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 7, "LuaHost map runtime should capture content area action flow");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea, "LuaHost map runtime should capture createContentArea action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == directorActorId, "LuaHost map runtime should capture content area director id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].memberActorId == 0x100, "LuaHost map runtime should capture content area starter player");
    BAHAMUT_REQUIRE(login.runtimeActions[0].contentAreaClassPath == "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent", "LuaHost map runtime should capture content area class path");
    BAHAMUT_REQUIRE(login.runtimeActions[0].contentAreaContentScript == "man0u01", "LuaHost map runtime should capture content area content script");
    BAHAMUT_REQUIRE(login.runtimeActions[0].contentAreaName == "SimpleContent30079", "LuaHost map runtime should capture content area name");
    BAHAMUT_REQUIRE(login.runtimeActions[0].directorPath == "Quest/QuestDirectorMan0u001", "LuaHost map runtime should capture content area director path");
    BAHAMUT_REQUIRE(login.runtimeActions[0].destinationZoneId == 23001, "LuaHost map runtime should capture the explicit content zone");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams.size() == 1 && login.runtimeActions[0].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && login.runtimeActions[0].luaParams[0].numberValue == 99.0), "LuaHost map runtime should capture content area extra params");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor, "LuaHost map runtime should capture content actor spawn action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].contentAreaId == 0, "LuaHost map runtime should capture content actor spawn area id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].actorId == contentActorId, "LuaHost map runtime should capture content actor spawn actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].contentActorClassId == 2290003, "LuaHost map runtime should capture content actor spawn class id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].contentActorUniqueId == "Niellefresne", "LuaHost map runtime should capture content actor spawn unique id");
    BAHAMUT_REQUIRE((NearlyEqual(login.runtimeActions[1].contentActorPosition.x, -11.86) && NearlyEqual(login.runtimeActions[1].contentActorPosition.y, 192.0) && NearlyEqual(login.runtimeActions[1].contentActorPosition.z, 35.06) && NearlyEqual(login.runtimeActions[1].contentActorPosition.rotation, -0.8)), "LuaHost map runtime should capture content actor spawn position");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::AddDirector, "LuaHost map runtime should capture content area addDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == directorActorId, "LuaHost map runtime should capture content area addDirector id");
    BAHAMUT_REQUIRE(login.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture content actor addMember action");
    BAHAMUT_REQUIRE(login.runtimeActions[3].actorId == directorActorId, "LuaHost map runtime should capture content actor addMember director id");
    BAHAMUT_REQUIRE(login.runtimeActions[3].memberActorId == contentActorId, "LuaHost map runtime should capture content actor addMember actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector, "LuaHost map runtime should capture content area startDirector action");
    BAHAMUT_REQUIRE(login.runtimeActions[4].actorId == directorActorId, "LuaHost map runtime should capture content area startDirector id");
    BAHAMUT_REQUIRE(!login.runtimeActions[4].directorSpawnImmediate, "LuaHost map runtime should capture content area startDirector spawn flag");
    BAHAMUT_REQUIRE((login.runtimeActions[4].luaParams.size() == 1 && login.runtimeActions[4].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::String && login.runtimeActions[4].luaParams[0].stringValue == "content-start"), "LuaHost map runtime should capture content area startDirector params");
    BAHAMUT_REQUIRE(login.runtimeActions[5].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent, "LuaHost map runtime should capture content area zone change action");
    BAHAMUT_REQUIRE(login.runtimeActions[5].actorId == 0x100, "LuaHost map runtime should capture content area zone change actor id");
    BAHAMUT_REQUIRE((login.runtimeActions[5].hasContentAreaId && login.runtimeActions[5].contentAreaId == 0), "LuaHost map runtime should capture content area zone change id");
    BAHAMUT_REQUIRE(login.runtimeActions[5].spawnType == 16, "LuaHost map runtime should capture content area zone change spawn type");
    BAHAMUT_REQUIRE((NearlyEqual(login.runtimeActions[5].destinationPosition.x, -24.34) && NearlyEqual(login.runtimeActions[5].destinationPosition.y, 192.0) && NearlyEqual(login.runtimeActions[5].destinationPosition.z, 34.22) && NearlyEqual(login.runtimeActions[5].destinationPosition.rotation, 0.78)), "LuaHost map runtime should capture content area zone change position");
    BAHAMUT_REQUIRE(login.runtimeActions[6].kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished, "LuaHost map runtime should capture content area finished action");
    BAHAMUT_REQUIRE(login.runtimeActions[6].contentAreaId == 0, "LuaHost map runtime should capture content area finished id");
}

TEST_CASE("Lua host runtime calls content area OnCreate", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t contentActorId =
        bahamut::map::MakeContentSpawnActorId(23001, 0, 1);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0u001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "man0u01";
    contentArea.areaName        = "SimpleContent30079";
    contentArea.directorPath    = "Quest/QuestDirectorMan0u001";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            23001,
            "wil0Battle01",
            0,
            "onCreate");

    std::optional<double> starterActorId =
        host.GetGlobalNumber("CONTENT_ON_CREATE_STARTER_ACTOR_ID");
    std::optional<double> areaId =
        host.GetGlobalNumber("CONTENT_ON_CREATE_AREA_ID");
    std::optional<double> directorGlobalActorId =
        host.GetGlobalNumber("CONTENT_ON_CREATE_DIRECTOR_ACTOR_ID");
    std::optional<double> directorFromAreaActorId =
        host.GetGlobalNumber("CONTENT_ON_CREATE_AREA_DIRECTOR_ACTOR_ID");
    std::optional<double> spawnedActorId =
        host.GetGlobalNumber("CONTENT_ON_CREATE_ACTOR_ID");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call content onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute content onCreate");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Content, "LuaHost map runtime should report content hook");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/Uldah/Flowers_for_All", "LuaHost map runtime should report content script path");
    BAHAMUT_REQUIRE(status.functionName == "onCreate", "LuaHost map runtime should report content function");
    BAHAMUT_REQUIRE((starterActorId.has_value() && *starterActorId == 0x100), "LuaHost map runtime should expose onCreate starter player");
    BAHAMUT_REQUIRE((areaId.has_value() && *areaId == 0.0), "LuaHost map runtime should expose onCreate content area");
    BAHAMUT_REQUIRE((directorGlobalActorId.has_value() && *directorGlobalActorId == static_cast<double>(directorActorId)), "LuaHost map runtime should expose onCreate director argument");
    BAHAMUT_REQUIRE((directorFromAreaActorId.has_value() && *directorFromAreaActorId == static_cast<double>(directorActorId)), "LuaHost map runtime should expose content-area director lookup");
    BAHAMUT_REQUIRE((spawnedActorId.has_value() && *spawnedActorId == static_cast<double>(contentActorId)), "LuaHost map runtime should expose spawned content actor");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 5, "LuaHost map runtime should capture content onCreate action flow");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor, "LuaHost map runtime should capture onCreate spawned actor");
    BAHAMUT_REQUIRE(status.runtimeActions[0].contentAreaId == 0, "LuaHost map runtime should preserve onCreate content area id");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == contentActorId, "LuaHost map runtime should preserve onCreate generated actor id");
    BAHAMUT_REQUIRE(status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture onCreate starter member");
    BAHAMUT_REQUIRE(status.runtimeActions[1].actorId == directorActorId, "LuaHost map runtime should preserve starter member director");
    BAHAMUT_REQUIRE(status.runtimeActions[1].memberActorId == 0x100, "LuaHost map runtime should preserve starter member actor");
    BAHAMUT_REQUIRE(status.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture onCreate director member");
    BAHAMUT_REQUIRE(status.runtimeActions[2].memberActorId == directorActorId, "LuaHost map runtime should preserve director member actor");
    BAHAMUT_REQUIRE(status.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture onCreate content actor member");
    BAHAMUT_REQUIRE(status.runtimeActions[3].memberActorId == contentActorId, "LuaHost map runtime should preserve content actor member");
    BAHAMUT_REQUIRE(status.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup, "LuaHost map runtime should capture onCreate content group start");
    BAHAMUT_REQUIRE(status.runtimeActions[4].actorId == directorActorId, "LuaHost map runtime should preserve content group director id");
}

TEST_CASE("Lua host runtime exposes the player current area", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session =
        MakeContentRosterSession("CurrentAreaProbe");

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "wil0Battle01", 0, "onCreate");

    std::optional<double> present = host.GetGlobalNumber("CURRENT_AREA_PRESENT");
    std::optional<double> areaCid = host.GetGlobalNumber("CURRENT_AREA_CREATE_ID");
    std::optional<double> zoneCid = host.GetGlobalNumber("GET_ZONE_CREATE_ID");

    BAHAMUT_REQUIRE(status.Succeeded(), "currentArea probe onCreate should succeed");
    BAHAMUT_REQUIRE((present.has_value() && *present == 1.0), "player.currentArea should be present");
    BAHAMUT_REQUIRE((areaCid.has_value() && zoneCid.has_value() && *areaCid == *zoneCid), "currentArea:createContentArea should match getZone():createContentArea");
}

TEST_CASE("Lua host runtime content roster treats a weapon-drawn player with only a soft target as not engaged", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session =
        MakeContentRosterSession("RosterProbe");
    session.currentTarget       = bahamut::map::MakeNpcActorId(23001, 1);
    session.attackTarget        = bahamut::protocol::map::kSetTargetNoAttackTarget;
    session.isAutoAttackEnabled = false;

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "wil0Battle01", 0, "onUpdate");

    std::optional<double> playerEngaged = host.GetGlobalNumber("PLAYER_ENGAGED");

    BAHAMUT_REQUIRE(status.Succeeded(), "soft-target roster probe should succeed");
    BAHAMUT_REQUIRE((playerEngaged.has_value() && *playerEngaged == 0.0), "a weapon-drawn player with only a soft target must not read as engaged");
}

TEST_CASE("Lua host runtime content roster filters dead members", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session =
        MakeContentRosterSession("RosterProbe");

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "wil0Battle01", 0, "onUpdate");

    std::optional<double> players       = host.GetGlobalNumber("ROSTER_PLAYERS");
    std::optional<double> mobs          = host.GetGlobalNumber("ROSTER_MOBS");
    std::optional<double> allies        = host.GetGlobalNumber("ROSTER_ALLIES");
    std::optional<double> mobHp         = host.GetGlobalNumber("MOB1_HP");
    std::optional<double> mobMaxHp      = host.GetGlobalNumber("MOB1_MAXHP");
    std::optional<double> mobEngaged    = host.GetGlobalNumber("MOB1_ENGAGED");
    std::optional<double> playerHp      = host.GetGlobalNumber("PLAYER_HP");
    std::optional<double> playerMaxHp   = host.GetGlobalNumber("PLAYER_MAXHP");
    std::optional<double> playerEngaged = host.GetGlobalNumber("PLAYER_ENGAGED");

    const std::uint32_t mob1ActorId   = bahamut::map::MakeNpcActorId(23001, 1);
    const std::uint32_t mob2ActorId   = bahamut::map::MakeNpcActorId(23001, 2);
    const std::uint32_t playerActorId = session.character->id;
    const auto          findAction    = [&status](
                                            bahamut::map::MapLuaRuntimeActionKind kind,
                                            std::uint32_t                         actorId)
        -> const bahamut::map::MapLuaRuntimeAction*
    {
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == kind && action.actorId == actorId)
            {
                return &action;
            }
        }
        return nullptr;
    };

    const bahamut::map::MapLuaRuntimeAction* mobSetHp =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorSetHp, mob1ActorId);
    const bahamut::map::MapLuaRuntimeAction* mobMoveTo =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorMoveTo, mob1ActorId);
    const bahamut::map::MapLuaRuntimeAction* mobEnmity =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorAddBaseEnmity, mob1ActorId);
    const bahamut::map::MapLuaRuntimeAction* playerSetHp =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorSetHp, playerActorId);
    const bahamut::map::MapLuaRuntimeAction* mobUnattackable =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorSetAttackable, mob2ActorId);
    const bahamut::map::MapLuaRuntimeAction* mobGroundSkill =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorUseSkillAt, mob1ActorId);
    const bahamut::map::MapLuaRuntimeAction* mobSubStatMode =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorSetSubStatMode, mob2ActorId);
    const bahamut::map::MapLuaRuntimeAction* mobPlayAction =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorPlayAction, mob1ActorId);

    BAHAMUT_REQUIRE(status.Succeeded(), "roster onUpdate should succeed");
    BAHAMUT_REQUIRE(status.executed, "roster onUpdate should execute");
    BAHAMUT_REQUIRE((players.has_value() && *players == 1.0), "getPlayers should yield the single live player");
    BAHAMUT_REQUIRE((mobs.has_value() && *mobs == 2.0), "getMobs should drop the defeated hostile (2 of 3 live)");
    BAHAMUT_REQUIRE((allies.has_value() && *allies == 1.0), "getAllies should drop the dead-state ally (1 of 2 live)");
    BAHAMUT_REQUIRE((mobEngaged.has_value() && *mobEngaged == 1.0), "roster BattleNpc isEngaged should reflect the engagement mirror");
    BAHAMUT_REQUIRE((mobHp.has_value() && *mobHp == 250.0 && mobMaxHp.has_value() && *mobMaxHp == 250.0), "roster BattleNpc getHP/getMaxHP should read the content-actor HP mirror");
    BAHAMUT_REQUIRE((playerHp.has_value() && *playerHp == 1500.0 && playerMaxHp.has_value() && *playerMaxHp == 1500.0), "roster player getHP/getMaxHP should read the character HP");
    BAHAMUT_REQUIRE((playerEngaged.has_value() && *playerEngaged == 1.0), "roster player isEngaged should reflect the active-attack engage");
    BAHAMUT_REQUIRE((mobSetHp != nullptr && mobSetHp->hpValue == 7), "setHP on a mob should drain to a routed ContentActorSetHp action");
    BAHAMUT_REQUIRE((mobMoveTo != nullptr && NearlyEqual(mobMoveTo->destinationPosition.x, 1.0) && NearlyEqual(mobMoveTo->destinationPosition.z, 3.0) && mobMoveTo->actorState == 2), "moveTo on a mob should drain to a routed ContentActorMoveTo action");
    BAHAMUT_REQUIRE((mobEnmity != nullptr && mobEnmity->targetActorId == playerActorId), "addBaseEnmity on a mob should drain to a routed ContentActorAddBaseEnmity targeting the player");
    BAHAMUT_REQUIRE((playerSetHp != nullptr && playerSetHp->hpValue == 99), "setHP on the player member should route by the player actor id");
    BAHAMUT_REQUIRE((mobUnattackable != nullptr && mobUnattackable->modifierValue == 0), "setAttackable(false) on a mob should drain to a routed ContentActorSetAttackable action");
    BAHAMUT_REQUIRE((mobGroundSkill != nullptr && mobGroundSkill->skillCommandId == 23224U && NearlyEqual(mobGroundSkill->contentActorPosition.x, 5.0) && NearlyEqual(mobGroundSkill->contentActorPosition.y, 0.0) && NearlyEqual(mobGroundSkill->contentActorPosition.z, 7.0) && mobGroundSkill->skillWindupMillis == 8000U), "useSkillAt on a mob should drain to a routed ContentActorUseSkillAt action");
    BAHAMUT_REQUIRE((mobSubStatMode != nullptr && mobSubStatMode->subStatMode == 0x40U), "setSubStatMode on a mob should drain to a routed ContentActorSetSubStatMode action");
    BAHAMUT_REQUIRE((mobPlayAction != nullptr && mobPlayAction->actionCommandId == 23369U && mobPlayAction->animationId == 0x2100F000U && mobPlayAction->textId == 34241U && mobPlayAction->actionEffectId == 1U), "playAction on a mob should drain to a routed ContentActorPlayAction action");
}

TEST_CASE("Lua host runtime content area routes each trust hint call to its action", "[map][map-lua-runtime-director]")
{
    using bahamut::map::ContentTrustHintKind;
    using bahamut::map::MapLuaRuntimeActionKind;

    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeContentRosterSession("TrustHintsProbe");
    session.RegisterContentArea(session.contentAreas.front());
    const std::uint64_t areaGeneration = session.contentAreas.front().registrationGeneration;
    BAHAMUT_REQUIRE(areaGeneration != 0, "the probe area should be registered");

    const bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "wil0Battle01", 0, "onUpdate");
    BAHAMUT_REQUIRE(status.Succeeded(), "trust hint probe onUpdate should succeed");

    std::vector<const bahamut::map::MapLuaRuntimeAction*> hints;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind == MapLuaRuntimeActionKind::ContentAreaTrustHint)
        {
            hints.push_back(&action);
        }
    }
    BAHAMUT_REQUIRE(hints.size() == 12U, "each of the twelve hint calls should route one action");
    for (const auto* hint : hints)
    {
        BAHAMUT_REQUIRE((hint->contentAreaId == 0U && hint->trustHintAreaGeneration == areaGeneration), "a hint should carry its area and generation");
    }

    BAHAMUT_REQUIRE((hints[0]->trustHintKind == ContentTrustHintKind::SetArena && NearlyEqual(hints[0]->trustHintX1, 10.0) && NearlyEqual(hints[0]->trustHintZ1, 20.0) && NearlyEqual(hints[0]->trustHintRadius, 22.0)), "setTrustArena should carry the centre and radius");
    BAHAMUT_REQUIRE((hints[1]->trustHintKind == ContentTrustHintKind::SetBossRing && NearlyEqual(hints[1]->trustHintRadius, 10.0)), "setTrustBossRing should carry the radius");
    BAHAMUT_REQUIRE((hints[2]->trustHintKind == ContentTrustHintKind::AddHazard && hints[2]->trustHintKey == "erupt1" && NearlyEqual(hints[2]->trustHintX1, 1.0) && NearlyEqual(hints[2]->trustHintZ1, 2.0) && NearlyEqual(hints[2]->trustHintRadius, 7.5) && NearlyEqual(hints[2]->trustHintSeconds, 4.0)), "addTrustHazard should carry key, centre, radius and seconds");
    BAHAMUT_REQUIRE((hints[3]->trustHintKind == ContentTrustHintKind::AddHazardLine && hints[3]->trustHintKey == "cyclone" && NearlyEqual(hints[3]->trustHintX2, 3.0) && NearlyEqual(hints[3]->trustHintZ2, 4.0) && NearlyEqual(hints[3]->trustHintRadius, 5.0) && NearlyEqual(hints[3]->trustHintSeconds, 6.0)), "addTrustHazardLine should carry both ends, half width and seconds");
    BAHAMUT_REQUIRE((hints[4]->trustHintKind == ContentTrustHintKind::ClearHazard && hints[4]->trustHintKey == "erupt1"), "clearTrustHazard should carry the key");
    BAHAMUT_REQUIRE((hints[5]->trustHintKind == ContentTrustHintKind::SetPriorityTarget && hints[5]->trustHintId == bahamut::map::MakeNpcActorId(23001, 1) && hints[5]->trustHintEnabled), "setTrustPriorityTarget should carry the actor id and flag");
    BAHAMUT_REQUIRE((hints[6]->trustHintKind == ContentTrustHintKind::SetRetreat && NearlyEqual(hints[6]->trustHintRadius, 17.0) && NearlyEqual(hints[6]->trustHintSeconds, 10.0)), "setTrustRetreat should carry radius and seconds");
    BAHAMUT_REQUIRE(hints[7]->trustHintKind == ContentTrustHintKind::ClearRetreat, "clearTrustRetreat should route its kind");
    BAHAMUT_REQUIRE((hints[8]->trustHintKind == ContentTrustHintKind::SetGather && NearlyEqual(hints[8]->trustHintSeconds, 10.0)), "setTrustGather should carry seconds");
    BAHAMUT_REQUIRE((hints[9]->trustHintKind == ContentTrustHintKind::SetRecover && NearlyEqual(hints[9]->trustHintSeconds, 7.0)), "setTrustRecover should carry seconds");
    BAHAMUT_REQUIRE(hints[10]->trustHintKind == ContentTrustHintKind::ClearGather, "clearTrustGather should route its kind");
    BAHAMUT_REQUIRE((hints[11]->trustHintKind == ContentTrustHintKind::AvoidCommand && hints[11]->trustHintId == 27310U), "avoidTrustCommand should carry the command id");
}

TEST_CASE("Lua host runtime content area ignores trust hints until the area is registered", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeContentRosterSession("TrustHintsProbe");

    const bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "wil0Battle01", 0, "onUpdate");
    BAHAMUT_REQUIRE(status.Succeeded(), "trust hint probe onUpdate should succeed unregistered");
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        BAHAMUT_REQUIRE(action.kind != bahamut::map::MapLuaRuntimeActionKind::ContentAreaTrustHint, "an unregistered area should route no hint");
    }
}

TEST_CASE("Lua host runtime drives SimpleContent30010 OnUpdate with two allies", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    BeginSimpleContent30010Run(runtime, 1);

    bahamut::map::MapSession session = MakeSession();
    session.character->actorState =
        static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStateActive);

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaName        = "SimpleContent30010";
    contentArea.directorPath    = "Quest/QuestDirectorMan0g001";

    const std::uint16_t active = static_cast<std::uint16_t>(
        bahamut::protocol::map::kSetActorStateActive);
    const auto pushAlly = [&contentArea, active](std::uint32_t number)
    {
        bahamut::map::MapContentActorState ally;
        ally.contentAreaId = 0;
        ally.actorNumber   = number;
        ally.actorId       = bahamut::map::MakeNpcActorId(23001, number);
        ally.isBattleNpc   = true;
        ally.isHostile     = false;
        ally.actorState    = active; // engaged: takes the already-engaged skip path
        ally.hp            = 600;
        ally.hpMax         = 600;
        ally.position      = bahamut::map::CharacterPosition{ 1.000, 2.000, 3.000, 0.000 };
        contentArea.spawnedActorIds.push_back(ally.actorId);
        contentArea.spawnedActors.push_back(std::move(ally));
    };
    pushAlly(1);
    pushAlly(2);

    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");

    BAHAMUT_REQUIRE(status.Succeeded(), "SimpleContent30010 onUpdate should run over the two-ally roster");
    BAHAMUT_REQUIRE(status.executed, "SimpleContent30010 onUpdate should execute");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/Central_Shroud/Sundered_Skies", "SimpleContent30010 onUpdate should resolve the real script path");
    BAHAMUT_REQUIRE(status.functionName == "onUpdate", "SimpleContent30010 hook should report onUpdate");
}

TEST_CASE("Lua host runtime drives SimpleContent30010 OnUpdate in the not engaged branch", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    BeginSimpleContent30010Run(runtime, 1);

    bahamut::map::MapSession session = MakeSession();
    session.character->actorState =
        static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStateActive);

    const std::uint32_t wolfActorId = bahamut::map::MakeNpcActorId(23001, 2);
    session.currentTarget           = wolfActorId;
    session.attackTarget            = wolfActorId;
    session.isAutoAttackEnabled     = true;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaName        = "SimpleContent30010";
    contentArea.directorPath    = "Quest/QuestDirectorMan0g001";

    const std::uint32_t                allyActorId = bahamut::map::MakeNpcActorId(23001, 1);
    bahamut::map::MapContentActorState ally;
    ally.contentAreaId = 0;
    ally.actorNumber   = 1;
    ally.actorId       = allyActorId;
    ally.isBattleNpc   = true;
    ally.isHostile     = false;
    ally.actorState    = static_cast<std::uint16_t>(
        bahamut::protocol::map::kSetActorStatePassive);
    ally.hp       = 600;
    ally.hpMax    = 600;
    ally.position = bahamut::map::CharacterPosition{ 1.000, 2.000, 3.000, 0.000 };
    contentArea.spawnedActorIds.push_back(ally.actorId);
    contentArea.spawnedActors.push_back(std::move(ally));

    bahamut::map::MapContentActorState wolf;
    wolf.contentAreaId = 0;
    wolf.actorNumber   = 2;
    wolf.actorId       = wolfActorId;
    wolf.isBattleNpc   = true;
    wolf.isHostile     = true;
    wolf.actorState    = static_cast<std::uint16_t>(
        bahamut::protocol::map::kSetActorStatePassive);
    wolf.hp       = 250;
    wolf.hpMax    = 250;
    wolf.position = bahamut::map::CharacterPosition{ 4.000, 2.000, 3.000, 0.000 };
    contentArea.spawnedActorIds.push_back(wolf.actorId);
    contentArea.spawnedActors.push_back(std::move(wolf));

    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");

    const auto findAction = [&status](
                                bahamut::map::MapLuaRuntimeActionKind kind,
                                std::uint32_t                         actorId)
        -> const bahamut::map::MapLuaRuntimeAction*
    {
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == kind && action.actorId == actorId)
            {
                return &action;
            }
        }
        return nullptr;
    };

    const bahamut::map::MapLuaRuntimeAction* allyEngage =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorEngage, allyActorId);
    const bahamut::map::MapLuaRuntimeAction* allyEnmity =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorAddBaseEnmity, allyActorId);
    const bahamut::map::MapLuaRuntimeAction* wolfEngage =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorEngage, wolfActorId);
    const bahamut::map::MapLuaRuntimeAction* wolfEnmity =
        findAction(bahamut::map::MapLuaRuntimeActionKind::ContentActorAddBaseEnmity, wolfActorId);

    std::size_t setModCount = 0;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod)
        {
            ++setModCount;
        }
    }

    const auto mobModValue = [&status, allyActorId](std::uint32_t modifierId) -> std::optional<std::int64_t>
    {
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMobMod &&
                action.actorId == allyActorId && action.modifierId == modifierId)
            {
                return static_cast<std::int64_t>(action.modifierValue);
            }
        }
        return std::nullopt;
    };

    const auto findAllyMod = [&status, allyActorId](std::uint32_t modifierId) -> const bahamut::map::MapLuaRuntimeAction*
    {
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod &&
                action.actorId == allyActorId && action.modifierId == modifierId)
            {
                return &action;
            }
        }
        return nullptr;
    };
    const bahamut::map::MapLuaRuntimeAction* setMod        = findAllyMod(61);
    const bahamut::map::MapLuaRuntimeAction* allyDamageMod = findAllyMod(132);
    const bahamut::map::MapLuaRuntimeAction* allyHpLock    = findAllyMod(114);

    BAHAMUT_REQUIRE(status.Succeeded(), "SimpleContent30010 not-engaged branches should run");
    BAHAMUT_REQUIRE(status.executed, "SimpleContent30010 not-engaged branches should execute");
    BAHAMUT_REQUIRE((setMod != nullptr && setMod->modifierId == 61 && setMod->modifierValue == 8), "the closing ally should pin its MOVEMENT_SPEED to 8");
    BAHAMUT_REQUIRE((allyEngage != nullptr && allyEngage->targetActorId == wolfActorId), "the closing ally should engage the player's target");
    BAHAMUT_REQUIRE(allyEnmity == nullptr, "the closing ally should not seed extra enmity");
    BAHAMUT_REQUIRE(mobModValue(27) == std::optional<std::int64_t>(1), "the ally should hold its swings until the player hits");
    BAHAMUT_REQUIRE(mobModValue(32) == std::optional<std::int64_t>(1), "the ally should hold its spells until the player hits");
    BAHAMUT_REQUIRE(mobModValue(33) == std::optional<std::int64_t>(6), "the ally caster should close to a 6 yalm ring");
    BAHAMUT_REQUIRE((wolfEngage == nullptr && wolfEnmity == nullptr), "an unhit wolf should stay out of the fight");
    BAHAMUT_REQUIRE(setModCount == 3, "the ally should take its damage and HP floor rules and the speed pin, and the engage paths no more");
    BAHAMUT_REQUIRE((allyDamageMod != nullptr && allyDamageMod->modifierValue == -50), "an opening ally should deal half damage");
    BAHAMUT_REQUIRE((allyHpLock != nullptr && allyHpLock->modifierValue == 1), "an opening ally should not fall below 1 HP");
}

TEST_CASE("Lua host runtime SimpleContent30010 first hit pulls wolves onto the tank", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    BeginSimpleContent30010Run(runtime, 1);

    bahamut::map::MapSession session = MakeSession();
    session.character->actorState =
        static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStateActive);

    const std::uint32_t hitWolfActorId = bahamut::map::MakeNpcActorId(23001, 2);
    session.currentTarget              = hitWolfActorId;
    session.attackTarget               = hitWolfActorId;
    session.isAutoAttackEnabled        = true;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaName        = "SimpleContent30010";
    contentArea.directorPath    = "Quest/QuestDirectorMan0g001";

    const auto pushMember = [&contentArea](std::uint32_t number, bool hostile, std::uint32_t classId, std::uint32_t hp, std::uint32_t hpMax)
    {
        bahamut::map::MapContentActorState member;
        member.contentAreaId = 0;
        member.actorNumber   = number;
        member.actorId       = bahamut::map::MakeNpcActorId(23001, number);
        member.actorClassId  = classId;
        member.isBattleNpc   = true;
        member.isHostile     = hostile;
        member.actorState    = static_cast<std::uint16_t>(
            bahamut::protocol::map::kSetActorStatePassive);
        member.hp       = hp;
        member.hpMax    = hpMax;
        member.position = bahamut::map::CharacterPosition{ 1.000, 2.000, 3.000, 0.000 };
        contentArea.spawnedActorIds.push_back(member.actorId);
        contentArea.spawnedActors.push_back(std::move(member));
    };
    // Yda tanks. The player has hit wolf 2 and not yet wolf 3.
    pushMember(1, false, 2290006, 600, 600);
    pushMember(2, true, 2201407, 40, 61);
    pushMember(3, true, 2201407, 61, 61);

    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");

    const std::uint32_t tankActorId  = bahamut::map::MakeNpcActorId(23001, 1);
    const auto          enmityOnTank = [&status, tankActorId](std::uint32_t mobActorId) -> std::optional<std::uint32_t>
    {
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorAddBaseEnmity &&
                action.actorId == mobActorId && action.targetActorId == tankActorId)
            {
                return action.actionAmount;
            }
        }
        return std::nullopt;
    };
    const auto lastHold = [&status, tankActorId](std::uint32_t modifierId) -> std::optional<std::int64_t>
    {
        std::optional<std::int64_t> value;
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMobMod &&
                action.actorId == tankActorId && action.modifierId == modifierId)
            {
                value = static_cast<std::int64_t>(action.modifierValue);
            }
        }
        return value;
    };

    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "SimpleContent30010 first-hit tick should run");
    BAHAMUT_REQUIRE(enmityOnTank(hitWolfActorId) == std::optional<std::uint32_t>(5000), "the hit wolf should turn on the tank");
    BAHAMUT_REQUIRE(enmityOnTank(bahamut::map::MakeNpcActorId(23001, 3)) == std::optional<std::uint32_t>(5000), "an unhit wolf should join the fight on the tank");
    BAHAMUT_REQUIRE(lastHold(27) == std::optional<std::int64_t>(0), "the tank should swing once the player hits");
    BAHAMUT_REQUIRE(lastHold(32) == std::optional<std::int64_t>(0), "the tank should cast once the player hits");
}

// The pack goes to the tank at once, and the hit wolf turns fully onto the tank
// only after the pull delay, read off the run clock.
TEST_CASE("Lua host runtime SimpleContent30010 taunt lands after the pull delay", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    BeginSimpleContent30010Run(runtime, 1);

    bahamut::map::MapSession session = MakeSession();
    session.character->actorState =
        static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStateActive);

    const std::uint32_t hitWolfActorId = bahamut::map::MakeNpcActorId(23001, 2);
    session.currentTarget              = hitWolfActorId;
    session.attackTarget               = hitWolfActorId;
    session.isAutoAttackEnabled        = true;

    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaName        = "SimpleContent30010";
    contentArea.directorPath    = "Quest/QuestDirectorMan0g001";

    const auto pushMember = [&contentArea](std::uint32_t number, bool hostile, std::uint32_t classId, std::uint32_t hp, std::uint32_t hpMax)
    {
        bahamut::map::MapContentActorState member;
        member.contentAreaId = 0;
        member.actorNumber   = number;
        member.actorId       = bahamut::map::MakeNpcActorId(23001, number);
        member.actorClassId  = classId;
        member.isBattleNpc   = true;
        member.isHostile     = hostile;
        member.actorState    = static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStatePassive);
        member.hp            = hp;
        member.hpMax         = hpMax;
        member.position      = bahamut::map::CharacterPosition{ 1.000, 2.000, 3.000, 0.000 };
        contentArea.spawnedActorIds.push_back(member.actorId);
        contentArea.spawnedActors.push_back(std::move(member));
    };
    pushMember(1, false, 2290006, 600, 600);
    pushMember(2, true, 2201407, 40, 61);
    pushMember(3, true, 2201407, 61, 61);
    session.contentAreas.push_back(std::move(contentArea));

    const std::uint32_t tankActorId  = bahamut::map::MakeNpcActorId(23001, 1);
    const auto          enmityOnTank = [tankActorId](const bahamut::map::MapLuaRuntimeStatus& status, std::uint32_t mobActorId)
    {
        std::vector<std::uint32_t> amounts;
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorAddBaseEnmity &&
                action.actorId == mobActorId && action.targetActorId == tankActorId)
            {
                amounts.push_back(static_cast<std::uint32_t>(action.actionAmount));
            }
        }
        return amounts;
    };

    const bahamut::map::MapLuaRuntimeStatus early =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");
    session.contentAreas[0].runElapsedMillis = 1000;
    const bahamut::map::MapLuaRuntimeStatus beforeDelay =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");
    session.contentAreas[0].runElapsedMillis = 2000;
    const bahamut::map::MapLuaRuntimeStatus afterDelay =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");

    const auto hasTaunt = [&](const bahamut::map::MapLuaRuntimeStatus& status)
    {
        const std::vector<std::uint32_t> amounts = enmityOnTank(status, hitWolfActorId);
        return std::find(amounts.begin(), amounts.end(), 20000U) != amounts.end();
    };
    BAHAMUT_REQUIRE((early.Succeeded() && beforeDelay.Succeeded() && afterDelay.Succeeded()), "taunt ticks should run");
    BAHAMUT_REQUIRE(!hasTaunt(early), "the pull tick should not taunt yet");
    BAHAMUT_REQUIRE(!hasTaunt(beforeDelay), "a tick inside the pull delay should not taunt");
    BAHAMUT_REQUIRE(hasTaunt(afterDelay), "a tick past the pull delay should raise the hit wolf's enmity on the tank to 20000");
    const std::vector<std::uint32_t> unhit = enmityOnTank(afterDelay, bahamut::map::MakeNpcActorId(23001, 3));
    BAHAMUT_REQUIRE(std::find(unhit.begin(), unhit.end(), 20000U) == unhit.end(), "the unhit wolf should not get the taunt");
}

TEST_CASE("Lua host runtime content count drop does not award experience", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    BeginSimpleContent30010Run(runtime, 1);

    bahamut::map::MapSession session = MakeSession();
    session.character->actorState =
        static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStateActive);
    session.currentTarget       = bahamut::map::MakeNpcActorId(23001, 2);
    session.attackTarget        = bahamut::map::MakeNpcActorId(23001, 2);
    session.isAutoAttackEnabled = true;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaName        = "SimpleContent30010";
    contentArea.directorPath    = "Quest/QuestDirectorMan0g001";

    const std::uint16_t active = static_cast<std::uint16_t>(
        bahamut::protocol::map::kSetActorStateActive);
    const auto pushMember = [&contentArea, active](std::uint32_t number, bool hostile, std::uint32_t hp)
    {
        bahamut::map::MapContentActorState member;
        member.contentAreaId = 0;
        member.actorNumber   = number;
        member.actorId       = bahamut::map::MakeNpcActorId(23001, number);
        member.isBattleNpc   = true;
        member.isHostile     = hostile;
        member.actorState    = active;
        member.hp            = hp;
        member.hpMax         = hp;
        member.position      = bahamut::map::CharacterPosition{ 1.000, 2.000, 3.000, 0.000 };
        contentArea.spawnedActorIds.push_back(member.actorId);
        contentArea.spawnedActors.push_back(std::move(member));
    };
    pushMember(1, false, 600); // ally
    pushMember(2, true, 250);  // wolves
    pushMember(3, true, 250);
    pushMember(4, true, 250);

    session.contentAreas.push_back(std::move(contentArea));

    const auto countAddExp = [](const bahamut::map::MapLuaRuntimeStatus& status)
    {
        std::size_t count = 0;
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp)
            {
                ++count;
            }
        }
        return count;
    };

    bahamut::map::MapLuaRuntimeStatus firstTick =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");
    const std::size_t firstTickGrants = countAddExp(firstTick);

    session.contentAreas[0].spawnedActors[2].isDefeated = true;
    session.contentAreas[0].spawnedActors[3].isDefeated = true;

    bahamut::map::MapLuaRuntimeStatus secondTick =
        runtime.CallContentHook(session, 23001, "fst0Battle01", 0, "onUpdate");

    BAHAMUT_REQUIRE((firstTick.Succeeded() && firstTick.executed), "kill-EXP tick one should run the real content script");
    BAHAMUT_REQUIRE(firstTickGrants == 0, "no EXP should be granted while all wolves are alive");
    BAHAMUT_REQUIRE((secondTick.Succeeded() && secondTick.executed), "kill-EXP tick two should run the real content script");
    BAHAMUT_REQUIRE(countAddExp(secondTick) == 0, "a roster count decrease cannot supply credited kill EXP");
}

TEST_CASE("Lua host runtime calls SimpleContent30002 OnCreate", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(193, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 193;
    director.scriptPath      = "Quest/QuestDirectorMan0l001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 193;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "man0l01";
    contentArea.areaName        = "SimpleContent30002";
    contentArea.directorPath    = "Quest/QuestDirectorMan0l001";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            193,
            "ocn0Battle02",
            0,
            "onCreate");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call SimpleContent30002 onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute SimpleContent30002 onCreate");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Content, "LuaHost map runtime should report SimpleContent30002 content hook");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/Rhotano_Sea/Shapeless_Melody", "LuaHost map runtime should report SimpleContent30002 script path");
    BAHAMUT_REQUIRE(status.functionName == "onCreate", "LuaHost map runtime should report SimpleContent30002 function");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 20, "LuaHost map runtime should capture SimpleContent30002 action flow");

    struct ExpectedSpawn
    {
        std::uint32_t                   battleNpcId     = 0;
        std::uint32_t                   battleNpcPoolId = 0;
        std::uint32_t                   actorClassId    = 0;
        std::string_view                uniqueId;
        bahamut::map::CharacterPosition position;
    };

    const std::array<ExpectedSpawn, 5> expectedSpawns = { { { 193003, 6, 2290002, "Stahlmann", { 0.000, 16.350, 22.000, 3.000 } },
                                                            { 193004, 7, 2290001, "Yshtola", { -8.000, 16.350, 6.000, 0.500 } },
                                                            { 193000, 5, 2205403, "Mob1", { -0.020, 17.350, 14.240, -2.810 } },
                                                            { 193001, 5, 2205403, "Mob2", { -3.020, 17.350, 14.240, -2.810 } },
                                                            { 193002, 5, 2205403, "Mob3", { -6.020, 17.350, 14.240, -2.810 } } } };

    for (std::size_t i = 0; i < expectedSpawns.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action   = status.runtimeActions[i];
        const ExpectedSpawn&                     expected = expectedSpawns[i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc, "LuaHost map runtime should capture SimpleContent30002 battle spawn");
        BAHAMUT_REQUIRE(action.contentAreaId == 0, "LuaHost map runtime should preserve SimpleContent30002 area id");
        BAHAMUT_REQUIRE(action.battleNpcId == expected.battleNpcId, "LuaHost map runtime should preserve SimpleContent30002 battle npc id");
        BAHAMUT_REQUIRE(action.battleNpcPoolId == expected.battleNpcPoolId, "LuaHost map runtime should preserve SimpleContent30002 pool id");
        BAHAMUT_REQUIRE(action.actorId == bahamut::map::MakeContentBattleNpcActorId(193, 0, expected.battleNpcId), "LuaHost map runtime should generate SimpleContent30002 actor id");
        BAHAMUT_REQUIRE(action.contentActorClassId == expected.actorClassId, "LuaHost map runtime should preserve SimpleContent30002 actor class");
        BAHAMUT_REQUIRE(action.contentActorUniqueId == expected.uniqueId, "LuaHost map runtime should preserve SimpleContent30002 unique id");
        BAHAMUT_REQUIRE((NearlyEqual(action.contentActorPosition.x, expected.position.x) && NearlyEqual(action.contentActorPosition.y, expected.position.y) && NearlyEqual(action.contentActorPosition.z, expected.position.z) && NearlyEqual(action.contentActorPosition.rotation, expected.position.rotation)), "LuaHost map runtime should preserve SimpleContent30002 spawn position");
    }

    const std::uint32_t                stahlmannActorId     = bahamut::map::MakeContentBattleNpcActorId(193, 0, 193003);
    const std::uint32_t                yshtolaActorId       = bahamut::map::MakeContentBattleNpcActorId(193, 0, 193004);
    const std::array<std::uint32_t, 2> expectedPartyMembers = {
        yshtolaActorId,
        stahlmannActorId
    };
    for (std::size_t i = 0; i < expectedPartyMembers.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[5 + i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember, "LuaHost map runtime should capture SimpleContent30002 party add");
        BAHAMUT_REQUIRE(action.memberActorId == expectedPartyMembers[i], "LuaHost map runtime should preserve SimpleContent30002 party member");
    }

    BAHAMUT_REQUIRE(status.runtimeActions[7].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod, "LuaHost map runtime should capture SimpleContent30002 MinimumHpLock");

    // Story allies deal half damage and sit on a 1 HP floor, yshtola then stahlmann.
    for (std::size_t i = 0; i < 2; ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& damage = status.runtimeActions[8 + i * 2];
        const bahamut::map::MapLuaRuntimeAction& floor  = status.runtimeActions[9 + i * 2];
        BAHAMUT_REQUIRE((damage.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod && damage.actorId == expectedPartyMembers[i] && damage.modifierId == 132 && damage.modifierValue == -50), "LuaHost map runtime should halve SimpleContent30002 ally damage");
        BAHAMUT_REQUIRE((floor.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod && floor.actorId == expectedPartyMembers[i] && floor.modifierId == 114 && floor.modifierValue == 1), "LuaHost map runtime should floor SimpleContent30002 ally HP");
    }

    const std::array<std::uint32_t, 7> expectedMembers = {
        0x100,
        directorActorId,
        yshtolaActorId,
        stahlmannActorId,
        bahamut::map::MakeContentBattleNpcActorId(193, 0, 193000),
        bahamut::map::MakeContentBattleNpcActorId(193, 0, 193001),
        bahamut::map::MakeContentBattleNpcActorId(193, 0, 193002)
    };
    for (std::size_t i = 0; i < expectedMembers.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[12 + i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture SimpleContent30002 addMember");
        BAHAMUT_REQUIRE(action.actorId == directorActorId, "LuaHost map runtime should preserve SimpleContent30002 director id");
        BAHAMUT_REQUIRE(action.memberActorId == expectedMembers[i], "LuaHost map runtime should preserve SimpleContent30002 member id");
    }

    BAHAMUT_REQUIRE(status.runtimeActions[19].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup, "LuaHost map runtime should capture SimpleContent30002 startContentGroup");
    BAHAMUT_REQUIRE(status.runtimeActions[19].actorId == directorActorId, "LuaHost map runtime should preserve SimpleContent30002 group director");
}

// spawnBattleNpcById handles must carry the mutators content onCreate drives
// before any roster exists; a nil method there kills the hook outright.
TEST_CASE("Lua host runtime SpawnBattleNpc handle carries mutators", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(209, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 209;
    director.scriptPath      = "Quest/QuestDirectorMan0u101";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 209;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "Man0u101";
    contentArea.areaName        = "SimpleContentMan0u101";
    contentArea.directorPath    = "Quest/QuestDirectorMan0u101";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            209,
            "wil0Town01a",
            0,
            "onCreate");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call SimpleContentMan0u101 onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute SimpleContentMan0u101 onCreate");

    const std::uint32_t gladiatorActorId =
        bahamut::map::MakeContentBattleNpcActorId(209, 0, 209000);

    const bahamut::map::MapLuaRuntimeAction* spawn       = nullptr;
    const bahamut::map::MapLuaRuntimeAction* changeState = nullptr;
    const bahamut::map::MapLuaRuntimeAction* setMod      = nullptr;
    std::size_t                              spawnIndex  = 0;
    std::size_t                              stateIndex  = 0;
    std::size_t                              setModIndex = 0;
    for (std::size_t i = 0; i < status.runtimeActions.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[i];
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc &&
            action.actorId == gladiatorActorId)
        {
            spawn      = &action;
            spawnIndex = i;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ActorChangeState &&
                 action.actorId == gladiatorActorId)
        {
            changeState = &action;
            stateIndex  = i;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod &&
                 action.actorId == gladiatorActorId)
        {
            setMod      = &action;
            setModIndex = i;
        }
    }

    BAHAMUT_REQUIRE(spawn != nullptr, "SimpleContentMan0u101 onCreate should spawn the tourney gladiator");
    BAHAMUT_REQUIRE((spawn->battleNpcId == 209000 && spawn->contentActorUniqueId == "Tourney_Gladiator"), "SimpleContentMan0u101 spawn should resolve the gladiator spawn point");
    BAHAMUT_REQUIRE(changeState != nullptr, "gladiator handle changeState should reach the engine");
    BAHAMUT_REQUIRE(changeState->actorState == 2, "gladiator handle changeState should carry the battle stance");
    BAHAMUT_REQUIRE(setMod != nullptr, "gladiator handle setMod should reach the engine");
    BAHAMUT_REQUIRE(setMod->modifierValue == 1, "gladiator handle setMod should carry the MinimumHpLock value");
    BAHAMUT_REQUIRE((spawnIndex < stateIndex && spawnIndex < setModIndex), "gladiator handle mutators should follow the spawn that created the actor");
}

// spawnBattleNpcById's trailing class override and display name land after the
// actor id the resolver routes; an override outside the companion band yields
// nil and records nothing, so the script's nil guard sees the dropped spawn.
TEST_CASE("Lua host runtime SpawnBattleNpcById reads the companion override", "[map][map-lua-runtime-director]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestLuaHostRuntimeSpawnBattleNpcByIdReadsCompanionOverride");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "globals", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "companion override fixture should create its script directory");

    {
        std::ofstream playerScript(scriptsRoot / "globals" / "player.lua");
        playerScript << R"LUA(
function onLogin(player)
    getWorldManager().spawnBattleNpcById(151000, 0)
    return getWorldManager().spawnBattleNpcById(151008, 0, 1070053, 'Oof') ~= nil
end

function onBeginLogin(player)
    return getWorldManager().spawnBattleNpcById(151008, 0, 2280004, 'Oof') == nil
end
)LUA";
        BAHAMUT_REQUIRE(playerScript.good(), "companion override fixture should write its player script");
    }

    bahamut::map::MapContentBattleSpawnPoint sentry;
    sentry.zoneId          = 151;
    sentry.contentAreaName = "SimpleContentMan20601";
    sentry.battleNpcId     = 151000;
    sentry.battleNpcPoolId = 83;
    sentry.actorClassId    = 2280004;
    sentry.uniqueId        = "Man206_North_Retiarius_1";
    sentry.isHostile       = true;

    bahamut::map::MapContentBattleSpawnPoint companion;
    companion.zoneId          = 151;
    companion.contentAreaName = "SimpleContentMan20601";
    companion.battleNpcId     = 151008;
    companion.battleNpcPoolId = 87;
    companion.actorClassId    = 1070001;
    companion.uniqueId        = "Path_Companion";

    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(bahamut::map::MobSpawnPoints({ sentry, companion }));

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 151;
    contentArea.privateAreaType = 1;
    contentArea.areaName        = "SimpleContentMan20601";
    session.contentAreas.push_back(std::move(contentArea));

    const bahamut::map::MapLuaRuntimeStatus accepted = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");
    const bahamut::map::MapLuaRuntimeStatus rejected = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnBeginLogin,
        session,
        23001,
        "sea0Field01");

    const auto returnedTrue = [](const bahamut::map::MapLuaRuntimeStatus& status)
    {
        return status.returnValues.size() == 1 &&
               status.returnValues[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean &&
               status.returnValues[0].boolValue;
    };

    std::vector<const bahamut::map::MapLuaRuntimeAction*> spawns;
    for (const bahamut::map::MapLuaRuntimeAction& action : accepted.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc)
        {
            spawns.push_back(&action);
        }
    }
    const bool rejectedSpawn = std::any_of(
        rejected.runtimeActions.begin(),
        rejected.runtimeActions.end(),
        [](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
        });
    const bool rejectedRecorded = std::any_of(
        rejected.resolverIntents.begin(),
        rejected.resolverIntents.end(),
        [](const bahamut::map::MapLuaResolverRuntimeIntent& intent)
        {
            return intent.recordedCall.name == "spawnBattleNpcById";
        });

    BAHAMUT_REQUIRE((accepted.Succeeded() && rejected.Succeeded() && accepted.executed && rejected.executed), "companion override fixture hooks should execute");
    BAHAMUT_REQUIRE(spawns.size() == 2, "both in-band spawn calls should become spawn actions");
    BAHAMUT_REQUIRE((spawns.size() == 2 && spawns[0]->battleNpcId == 151000 && spawns[0]->contentActorClassOverride == 0 && spawns[0]->contentActorDisplayName.empty()), "a spawn without trailing arguments should keep the pool's class and name");
    BAHAMUT_REQUIRE((spawns.size() == 2 && spawns[1]->battleNpcId == 151008 && spawns[1]->contentActorClassId == 1070001 && spawns[1]->contentActorClassOverride == 1070053 && spawns[1]->contentActorDisplayName == "Oof"), "the trailing arguments should become the class override and display name");
    BAHAMUT_REQUIRE((spawns.size() == 2 && spawns[1]->actorId == bahamut::map::MakeContentBattleNpcActorId(151, 0, 151008)), "the override call should keep the routed actor id");
    BAHAMUT_REQUIRE(returnedTrue(accepted), "an in-band override should hand the script a handle");
    BAHAMUT_REQUIRE(returnedTrue(rejected), "an override outside the companion band should hand the script nil");
    BAHAMUT_REQUIRE(!rejectedRecorded, "an override outside the companion band should record no call");
    BAHAMUT_REQUIRE(!rejectedSpawn, "an override outside the companion band should drop the spawn");
}

// Without a resolver no actor id is routed at index 2, so the class override
// and display name follow the content area directly.
TEST_CASE("Lua host runtime SpawnBattleNpcById applies an override without a resolver", "[map][map-lua-runtime-director]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestLuaHostRuntimeSpawnBattleNpcByIdOverrideWithoutResolver");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "updaters", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "no-resolver override fixture should create its script directory");

    {
        std::ofstream updateScript(scriptsRoot / "updaters" / "companion.lua");
        updateScript << R"LUA(
function onUpdate(updatable)
    getWorldManager().spawnBattleNpcById(151008, 0, 1070053, 'Oof')
end
)LUA";
        BAHAMUT_REQUIRE(updateScript.good(), "no-resolver override fixture should write its update script");
    }

    bahamut::map::MapContentBattleSpawnPoint companion;
    companion.zoneId          = 151;
    companion.contentAreaName = "SimpleContentMan20601";
    companion.battleNpcId     = 151008;
    companion.battleNpcPoolId = 87;
    companion.actorClassId    = 1070001;
    companion.uniqueId        = "Path_Companion";

    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(bahamut::map::MobSpawnPoints({ companion }));

    const bahamut::map::MapLuaRuntimeStatus status = runtime.FireUpdate(
        0x44d00001,
        0,
        151,
        "fst0Field02",
        "updaters/companion",
        bahamut::map::CharacterPosition{ 0.000, 0.000, 0.000, 0.000 },
        0.0);

    const auto spawn = std::find_if(
        status.runtimeActions.begin(),
        status.runtimeActions.end(),
        [](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
        });

    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "no-resolver override fixture onUpdate should execute");
    BAHAMUT_REQUIRE(spawn != status.runtimeActions.end(), "a no-resolver override call should become a spawn action");
    BAHAMUT_REQUIRE((spawn != status.runtimeActions.end() && spawn->contentActorClassOverride == 1070053 && spawn->contentActorDisplayName == "Oof"), "without a routed actor id the override should be read from index 2");
    BAHAMUT_REQUIRE((spawn != status.runtimeActions.end() && spawn->actorId == bahamut::map::MakeContentBattleNpcActorId(151, 0, 151008)), "the no-resolver fallback should derive the slot-0 actor id");
}

// The fifth spawn argument is a level. Nil keeps the row's, an oversize value
// clamps to the level cap, and a non-number drops the spawn.
TEST_CASE("Lua host runtime SpawnBattleNpcById reads a level override", "[map][map-lua-runtime-director]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestLuaHostRuntimeSpawnBattleNpcByIdLevelOverride");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "updaters", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "level override fixture should create its script directory");

    {
        std::ofstream updateScript(scriptsRoot / "updaters" / "levels.lua");
        updateScript << R"LUA(
function onUpdate(updatable)
    local world = getWorldManager()
    world.spawnBattleNpcById(151008, 0, nil, nil, 7)
    world.spawnBattleNpcById(151008, 0, nil, nil, 99)
    world.spawnBattleNpcById(151008, 0)
    world.spawnBattleNpcById(151008, 0, nil, nil, 'high')
end
)LUA";
        BAHAMUT_REQUIRE(updateScript.good(), "level override fixture should write its update script");
    }

    bahamut::map::MapContentBattleSpawnPoint row;
    row.zoneId          = 151;
    row.contentAreaName = "SimpleContentMan20601";
    row.battleNpcId     = 151008;
    row.battleNpcPoolId = 87;
    row.actorClassId    = 1070001;
    row.uniqueId        = "Path_Companion";

    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(bahamut::map::MobSpawnPoints({ row }));

    const bahamut::map::MapLuaRuntimeStatus status = runtime.FireUpdate(
        0x44d00001,
        0,
        151,
        "fst0Field02",
        "updaters/levels",
        bahamut::map::CharacterPosition{ 0.000, 0.000, 0.000, 0.000 },
        0.0);

    std::vector<std::uint16_t> levels;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc)
        {
            levels.push_back(action.contentActorLevelOverride);
        }
    }

    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "level override fixture onUpdate should execute");
    BAHAMUT_REQUIRE((levels == std::vector<std::uint16_t>{ 7, 50, 0 }), "levels should read as 7, clamp 99 to 50, keep the row's on omission, and drop a non-number spawn");
}

// removeEnmity on a content-roster handle records the owner the resolver prepends
// and the entity the script names.
TEST_CASE("Lua host runtime content actor RemoveEnmity records owner and target", "[map][map-lua-runtime-director]")
{
    const std::uint32_t sentryActorId    = bahamut::map::MakeContentBattleNpcActorId(151, 0, 151000);
    const std::uint32_t companionActorId = bahamut::map::MakeContentBattleNpcActorId(151, 0, 151008);

    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestLuaHostRuntimeContentActorRemoveEnmityRecordsOwnerAndTarget");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "globals", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "removeEnmity fixture should create its script directory");

    {
        std::ofstream playerScript(scriptsRoot / "globals" / "player.lua");
        playerScript << "function onLogin(player)\n"
                     << "    local sentry = player:getActorInInstance(" << sentryActorId << ")\n"
                     << "    sentry:removeEnmity(" << companionActorId << ")\n"
                     << "    return sentry ~= nil\n"
                     << "end\n";
        BAHAMUT_REQUIRE(playerScript.good(), "removeEnmity fixture should write its player script");
    }

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 151;
    contentArea.privateAreaType = 1;
    contentArea.areaName        = "SimpleContentMan20601";

    bahamut::map::MapContentActorState sentry;
    sentry.contentAreaId = 0;
    sentry.actorNumber   = 151000;
    sentry.actorId       = sentryActorId;
    sentry.actorClassId  = 2280004;
    sentry.isBattleNpc   = true;
    sentry.isHostile     = true;
    sentry.uniqueId      = "Man206_North_Retiarius_1";
    sentry.hp            = 700;
    sentry.hpMax         = 700;
    contentArea.spawnedActorIds.push_back(sentry.actorId);
    contentArea.spawnedActors.push_back(std::move(sentry));
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::lua::LuaHost                   host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime         runtime(host);
    const bahamut::map::MapLuaRuntimeStatus status = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        151,
        "fst0Field02");

    const auto removeEnmity = std::find_if(
        status.runtimeActions.begin(),
        status.runtimeActions.end(),
        [](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorRemoveEnmity;
        });

    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "removeEnmity fixture onLogin should execute");
    BAHAMUT_REQUIRE(removeEnmity != status.runtimeActions.end(), "removeEnmity on a content-roster handle should become a ContentActorRemoveEnmity action");
    BAHAMUT_REQUIRE((removeEnmity != status.runtimeActions.end() && removeEnmity->actorId == sentryActorId), "removeEnmity should carry the handle's owner as its actor id");
    BAHAMUT_REQUIRE((removeEnmity != status.runtimeActions.end() && removeEnmity->targetActorId == companionActorId), "removeEnmity should carry its argument as the target actor id");
}

// The deck duel onCreate spawns both duelists in battle stance and locks the
// player's hp floor; the journal belongs to the quest file, so no phase write
// may leave this hook.
TEST_CASE("Lua host runtime calls SimpleContentMan2l001 OnCreate", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(192, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 192;
    director.scriptPath      = "Quest/QuestDirectorMan2l001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 192;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "Man2l001";
    contentArea.areaName        = "SimpleContentMan2l001";
    contentArea.directorPath    = "Quest/QuestDirectorMan2l001";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            192,
            "ocn1Battle01",
            0,
            "onCreate");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call SimpleContentMan2l001 onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute SimpleContentMan2l001 onCreate");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/Rhotano_Sea/Never_the_Twain_Shall_Meet", "LuaHost map runtime should report SimpleContentMan2l001 script path");

    bool playerHpLocked = false;
    bool journalMoved   = false;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod &&
            action.modifierId == 114 && action.modifierValue == 1)
        {
            playerHpLocked = true;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase)
        {
            journalMoved = true;
        }
    }
    BAHAMUT_REQUIRE(playerHpLocked, "SimpleContentMan2l001 onCreate should lock the player's MinimumHpLock floor");
    BAHAMUT_REQUIRE(!journalMoved, "SimpleContentMan2l001 onCreate should never move the journal");

    struct ExpectedDuelist
    {
        std::uint32_t    battleNpcId = 0;
        std::string_view uniqueId;
    };

    const std::array<ExpectedDuelist, 2> expectedDuelists = { { { 192000, "Emerick" },
                                                                { 192001, "Merodaulyn" } } };

    for (const ExpectedDuelist& expected : expectedDuelists)
    {
        const std::uint32_t duelistActorId =
            bahamut::map::MakeContentBattleNpcActorId(192, 0, expected.battleNpcId);

        const bahamut::map::MapLuaRuntimeAction* spawn       = nullptr;
        const bahamut::map::MapLuaRuntimeAction* changeState = nullptr;
        std::size_t                              spawnIndex  = 0;
        std::size_t                              stateIndex  = 0;
        for (std::size_t i = 0; i < status.runtimeActions.size(); ++i)
        {
            const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[i];
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc &&
                action.actorId == duelistActorId)
            {
                spawn      = &action;
                spawnIndex = i;
            }
            else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ActorChangeState &&
                     action.actorId == duelistActorId)
            {
                changeState = &action;
                stateIndex  = i;
            }
        }

        BAHAMUT_REQUIRE(spawn != nullptr, "SimpleContentMan2l001 onCreate should spawn both duelists");
        BAHAMUT_REQUIRE((spawn->battleNpcId == expected.battleNpcId && spawn->contentActorUniqueId == expected.uniqueId), "SimpleContentMan2l001 spawn should resolve the duelist spawn point");
        BAHAMUT_REQUIRE(changeState != nullptr, "duelist handle changeState should reach the engine");
        BAHAMUT_REQUIRE(changeState->actorState == 2, "duelist handle changeState should carry the battle stance");
        BAHAMUT_REQUIRE(spawnIndex < stateIndex, "the duelist stance should follow the spawn that created the actor");
    }
}

// The Spirit of the Wood onCreate spawns the three allies, the elemental and
// O-App-Pesi in roster order; the four combatants take battle stance while
// O-App-Pesi stays civilian, and he is a battle NPC rather than a simple
// content actor. The journal belongs to the quest file, so no phase write may
// leave this hook.
TEST_CASE("Lua host runtime calls SimpleContentMan2g001 OnCreate", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(153, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 153;
    director.scriptPath      = "Quest/QuestDirectorMan2g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 153;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "Man2g001";
    contentArea.areaName        = "SimpleContentMan2g001";
    contentArea.directorPath    = "Quest/QuestDirectorMan2g001";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            153,
            "fst0Field04",
            0,
            "onCreate");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call SimpleContentMan2g001 onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute SimpleContentMan2g001 onCreate");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/West_Shroud/Beckon_of_the_Elementals", "LuaHost map runtime should report SimpleContentMan2g001 script path");

    bool        playerHpLocked     = false;
    bool        journalMoved       = false;
    bool        simpleActorSpawned = false;
    std::size_t battleSpawnCount   = 0;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod &&
            action.modifierId == 114 && action.modifierValue == 1)
        {
            playerHpLocked = true;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase)
        {
            journalMoved = true;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc)
        {
            ++battleSpawnCount;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor)
        {
            simpleActorSpawned = true;
        }
    }
    BAHAMUT_REQUIRE(playerHpLocked, "SimpleContentMan2g001 onCreate should lock the player's MinimumHpLock floor");
    BAHAMUT_REQUIRE(!journalMoved, "SimpleContentMan2g001 onCreate should never move the journal");
    BAHAMUT_REQUIRE(!simpleActorSpawned, "SimpleContentMan2g001 onCreate should spawn no simple content actor");
    BAHAMUT_REQUIRE(battleSpawnCount == 5, "SimpleContentMan2g001 onCreate should spawn exactly the five battle NPCs");

    struct ExpectedCombatant
    {
        std::uint32_t    battleNpcId = 0;
        std::string_view uniqueId;
        std::uint32_t    actorState = 0;
    };

    // The script never engages O-App-Pesi, so he stays in civilian state 0
    // while the four combatants draw.
    const std::array<ExpectedCombatant, 5> expectedCombatants = { { { 153000, "Grinnaux", 2 },
                                                                    { 153001, "Handeloup", 2 },
                                                                    { 153002, "Tkebbe", 2 },
                                                                    { 153003, "Spirit_Of_The_Wood", 2 },
                                                                    { 153007, "Oapppesi", 0 } } };

    std::size_t previousSpawnIndex = 0;
    bool        hasPreviousSpawn   = false;
    for (const ExpectedCombatant& expected : expectedCombatants)
    {
        const std::uint32_t combatantActorId =
            bahamut::map::MakeContentBattleNpcActorId(153, 0, expected.battleNpcId);

        const bahamut::map::MapLuaRuntimeAction* spawn       = nullptr;
        const bahamut::map::MapLuaRuntimeAction* changeState = nullptr;
        std::size_t                              spawnIndex  = 0;
        std::size_t                              stateIndex  = 0;
        for (std::size_t i = 0; i < status.runtimeActions.size(); ++i)
        {
            const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[i];
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc &&
                action.actorId == combatantActorId)
            {
                spawn      = &action;
                spawnIndex = i;
            }
            else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ActorChangeState &&
                     action.actorId == combatantActorId)
            {
                changeState = &action;
                stateIndex  = i;
            }
        }

        BAHAMUT_REQUIRE(spawn != nullptr, "SimpleContentMan2g001 onCreate should spawn every roster combatant");
        BAHAMUT_REQUIRE((spawn->battleNpcId == expected.battleNpcId && spawn->contentActorUniqueId == expected.uniqueId), "SimpleContentMan2g001 spawn should resolve the combatant spawn point");
        BAHAMUT_REQUIRE(changeState != nullptr, "combatant handle changeState should reach the engine");
        BAHAMUT_REQUIRE(changeState->actorState == expected.actorState, "combatant handle changeState should carry the roster stance");
        BAHAMUT_REQUIRE(spawnIndex < stateIndex, "the combatant stance should follow the spawn that created the actor");
        BAHAMUT_REQUIRE((!hasPreviousSpawn || previousSpawnIndex < spawnIndex), "SimpleContentMan2g001 onCreate should preserve zone 153 roster order");

        previousSpawnIndex = spawnIndex;
        hasPreviousSpawn   = true;
    }

    // Template 153004's allegiance keeps O-App-Pesi off the hostile roster: the ward
    // gate finds him through getAllies(), which a hostile flag would empty.
    const bahamut::map::MapContentBattleSpawnPoint* oAppPesi =
        ProductionMobSpawnPoints().Find(153, "SimpleContentMan2g001", 153007);
    BAHAMUT_REQUIRE(oAppPesi != nullptr, "the production catalog should project spawn 153007 into SimpleContentMan2g001");
    BAHAMUT_REQUIRE(!oAppPesi->isHostile, "spawn 153007 should be an ally spawn point, not a hostile one");
}

// The minemite fight onCreate spawns the two allies in roster order, drops the
// two bystanders in as simple content actors, and locks the player's HP floor.
// The journal belongs to the quest file, so no phase write may leave this hook.
TEST_CASE("Lua host runtime calls SimpleContentMan2u001 OnCreate", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(170, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 170;
    director.scriptPath      = "Quest/QuestDirectorMan2u001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 170;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "Man2u001";
    contentArea.areaName        = "SimpleContentMan2u001";
    contentArea.directorPath    = "Quest/QuestDirectorMan2u001";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            170,
            "wil0Field01",
            0,
            "onCreate");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call SimpleContentMan2u001 onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute SimpleContentMan2u001 onCreate");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/Central_Thanalan/Calamity_Cometh", "LuaHost map runtime should report SimpleContentMan2u001 script path");

    bool        playerHpLocked   = false;
    bool        journalMoved     = false;
    std::size_t battleSpawnCount = 0;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod &&
            action.modifierId == 114 && action.modifierValue == 1)
        {
            playerHpLocked = true;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase)
        {
            journalMoved = true;
        }
        else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc)
        {
            ++battleSpawnCount;
        }
    }
    BAHAMUT_REQUIRE(playerHpLocked, "SimpleContentMan2u001 onCreate should lock the player's MinimumHpLock floor");
    BAHAMUT_REQUIRE(!journalMoved, "SimpleContentMan2u001 onCreate should never move the journal");
    BAHAMUT_REQUIRE(battleSpawnCount == 2, "SimpleContentMan2u001 onCreate should spawn only the two allies; the minemites arrive in waves");

    struct ExpectedAlly
    {
        std::uint32_t    battleNpcId = 0;
        std::string_view uniqueId;
        std::uint32_t    actorState = 0;
    };

    // Niellefresne carries no main hand, so he holds the civilian stance while
    // Greinfarr, the only ally who fights, draws.
    const std::array<ExpectedAlly, 2> expectedAllies = { { { 170010, "Niellefresne", 0 },
                                                           { 170011, "Greinfarr", 2 } } };

    std::size_t previousSpawnIndex = 0;
    bool        hasPreviousSpawn   = false;
    for (const ExpectedAlly& expected : expectedAllies)
    {
        const std::uint32_t allyActorId =
            bahamut::map::MakeContentBattleNpcActorId(170, 0, expected.battleNpcId);

        const bahamut::map::MapLuaRuntimeAction* spawn       = nullptr;
        const bahamut::map::MapLuaRuntimeAction* changeState = nullptr;
        std::size_t                              spawnIndex  = 0;
        std::size_t                              stateIndex  = 0;
        for (std::size_t i = 0; i < status.runtimeActions.size(); ++i)
        {
            const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[i];
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc &&
                action.actorId == allyActorId)
            {
                spawn      = &action;
                spawnIndex = i;
            }
            else if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ActorChangeState &&
                     action.actorId == allyActorId)
            {
                changeState = &action;
                stateIndex  = i;
            }
        }

        BAHAMUT_REQUIRE(spawn != nullptr, "SimpleContentMan2u001 onCreate should spawn both allies");
        BAHAMUT_REQUIRE((spawn->battleNpcId == expected.battleNpcId && spawn->contentActorUniqueId == expected.uniqueId), "SimpleContentMan2u001 spawn should resolve the ally spawn point");
        BAHAMUT_REQUIRE(changeState != nullptr, "ally handle changeState should reach the engine");
        BAHAMUT_REQUIRE(changeState->actorState == expected.actorState, "ally handle changeState should carry the roster stance");
        BAHAMUT_REQUIRE(spawnIndex < stateIndex, "the ally stance should follow the spawn that created the actor");
        BAHAMUT_REQUIRE((!hasPreviousSpawn || previousSpawnIndex < spawnIndex), "SimpleContentMan2u001 onCreate should spawn Niellefresne before Greinfarr");

        previousSpawnIndex = spawnIndex;
        hasPreviousSpawn   = true;
    }

    struct ExpectedBystander
    {
        std::string_view                uniqueId;
        std::uint32_t                   actorClassId = 0;
        bahamut::map::CharacterPosition position;
        std::uint32_t                   animationId = 0;
    };

    // F'lhaminn and Ascilia have no mob row, so they are simple content
    // actors the minemites never reach. Motion pack 1001 lays F'lhaminn on her
    // front and 1077 kneels Ascilia beside Niellefresne.
    const std::array<ExpectedBystander, 2> expectedBystanders = {
        { { "Flhaminn", 1000038, { -120.300, 215.704, -770.100, 1.192 }, 1001 },
          { "Ascilia", 1000042, { -120.000, 216.016, -771.900, -0.360 }, 1077 } }
    };
    for (const ExpectedBystander& expected : expectedBystanders)
    {
        const bahamut::map::MapLuaRuntimeAction* spawn = nullptr;
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor &&
                action.contentActorUniqueId == expected.uniqueId)
            {
                spawn = &action;
            }
        }

        BAHAMUT_REQUIRE(spawn != nullptr, "SimpleContentMan2u001 onCreate should spawn both bystanders as simple content actors");
        BAHAMUT_REQUIRE(spawn->contentActorClassId == expected.actorClassId, "a bystander spawn should carry its populace actor class");
        BAHAMUT_REQUIRE((NearlyEqual(spawn->contentActorPosition.x, expected.position.x) && NearlyEqual(spawn->contentActorPosition.y, expected.position.y) && NearlyEqual(spawn->contentActorPosition.z, expected.position.z) && NearlyEqual(spawn->contentActorPosition.rotation, expected.position.rotation)), "a bystander spawn should carry its mark on the ground");
        BAHAMUT_REQUIRE(spawn->contentActorAnimationId == expected.animationId, "a bystander spawn should carry its downed motion pack");
    }

    // Zone 170 also holds the escort area, so this is the assertion that the
    // minemite group's private_area_name selects its own area.
    const bahamut::map::MapContentBattleSpawnPoint* minemite =
        ProductionMobSpawnPoints().Find(170, "SimpleContentMan2u001", 170012);
    BAHAMUT_REQUIRE(minemite != nullptr, "the production catalog should project the first Minemite into SimpleContentMan2u001");
    BAHAMUT_REQUIRE(minemite->isHostile, "the first Minemite should be a hostile spawn point");
}

TEST_CASE("Lua host runtime calls SimpleContent30079 OnCreate", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(184, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 184;
    director.scriptPath      = "Quest/QuestDirectorMan0u001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 184;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "man0u01";
    contentArea.areaName        = "SimpleContent30079";
    contentArea.directorPath    = "Quest/QuestDirectorMan0u001";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            184,
            "wil0Battle01",
            0,
            "onCreate");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call SimpleContent30079 onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute SimpleContent30079 onCreate");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Content, "LuaHost map runtime should report SimpleContent30079 content hook");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/Uldah/Flowers_for_All", "LuaHost map runtime should report SimpleContent30079 script path");
    BAHAMUT_REQUIRE(status.functionName == "onCreate", "LuaHost map runtime should report SimpleContent30079 function");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 16, "LuaHost map runtime should capture SimpleContent30079 action flow");

    struct ExpectedSpawn
    {
        std::uint32_t                   battleNpcId     = 0;
        std::uint32_t                   battleNpcPoolId = 0;
        std::uint32_t                   actorClassId    = 0;
        std::string_view                uniqueId;
        bahamut::map::CharacterPosition position;
    };

    const std::array<ExpectedSpawn, 3> expectedSpawns = { { { 184001, 9, 2290004, "Thancred", { -26.410, 192.000, 39.520, 1.200 } },
                                                            { 184002, 10, 2290003, "Niellefresne", { -11.860, 192.000, 35.060, -0.800 } },
                                                            { 184000, 8, 2203301, "Mob1", { -6.193, 192.000, 47.658, -2.224 } } } };

    for (std::size_t i = 0; i < expectedSpawns.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action   = status.runtimeActions[i];
        const ExpectedSpawn&                     expected = expectedSpawns[i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc, "LuaHost map runtime should capture SimpleContent30079 battle spawn");
        BAHAMUT_REQUIRE(action.contentAreaId == 0, "LuaHost map runtime should preserve SimpleContent30079 area id");
        BAHAMUT_REQUIRE(action.battleNpcId == expected.battleNpcId, "LuaHost map runtime should preserve SimpleContent30079 battle npc id");
        BAHAMUT_REQUIRE(action.battleNpcPoolId == expected.battleNpcPoolId, "LuaHost map runtime should preserve SimpleContent30079 pool id");
        BAHAMUT_REQUIRE(action.actorId == bahamut::map::MakeContentBattleNpcActorId(184, 0, expected.battleNpcId), "LuaHost map runtime should generate SimpleContent30079 actor id");
        BAHAMUT_REQUIRE(action.contentActorClassId == expected.actorClassId, "LuaHost map runtime should preserve SimpleContent30079 actor class");
        BAHAMUT_REQUIRE(action.contentActorUniqueId == expected.uniqueId, "LuaHost map runtime should preserve SimpleContent30079 unique id");
        BAHAMUT_REQUIRE((NearlyEqual(action.contentActorPosition.x, expected.position.x) && NearlyEqual(action.contentActorPosition.y, expected.position.y) && NearlyEqual(action.contentActorPosition.z, expected.position.z) && NearlyEqual(action.contentActorPosition.rotation, expected.position.rotation)), "LuaHost map runtime should preserve SimpleContent30079 spawn position");
    }

    const std::uint32_t thancredActorId     = bahamut::map::MakeContentBattleNpcActorId(184, 0, 184001);
    const std::uint32_t niellefresneActorId = bahamut::map::MakeContentBattleNpcActorId(184, 0, 184002);
    const std::uint32_t goobbueActorId      = bahamut::map::MakeContentBattleNpcActorId(184, 0, 184000);

    const std::array<std::uint32_t, 2> expectedPartyMembers = {
        niellefresneActorId,
        thancredActorId
    };
    for (std::size_t i = 0; i < expectedPartyMembers.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[3 + i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember, "LuaHost map runtime should capture SimpleContent30079 party add");
        BAHAMUT_REQUIRE(action.memberActorId == expectedPartyMembers[i], "LuaHost map runtime should preserve SimpleContent30079 party member");
    }

    BAHAMUT_REQUIRE(status.runtimeActions[5].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod, "LuaHost map runtime should capture SimpleContent30079 MinimumHpLock");

    // Story allies deal half damage and sit on a 1 HP floor.
    for (std::size_t i = 0; i < 2; ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& damage = status.runtimeActions[6 + i * 2];
        const bahamut::map::MapLuaRuntimeAction& floor  = status.runtimeActions[6 + 1 + i * 2];
        BAHAMUT_REQUIRE((damage.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod && damage.actorId == expectedPartyMembers[i] && damage.modifierId == 132 && damage.modifierValue == -50), "LuaHost map runtime should halve SimpleContent30079 ally damage");
        BAHAMUT_REQUIRE((floor.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod && floor.actorId == expectedPartyMembers[i] && floor.modifierId == 114 && floor.modifierValue == 1), "LuaHost map runtime should floor SimpleContent30079 ally HP");
    }

    const std::array<std::uint32_t, 5> expectedMembers = {
        0x100,
        directorActorId,
        niellefresneActorId,
        thancredActorId,
        goobbueActorId
    };
    for (std::size_t i = 0; i < expectedMembers.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[10 + i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture SimpleContent30079 addMember");
        BAHAMUT_REQUIRE(action.actorId == directorActorId, "LuaHost map runtime should preserve SimpleContent30079 director id");
        BAHAMUT_REQUIRE(action.memberActorId == expectedMembers[i], "LuaHost map runtime should preserve SimpleContent30079 member id");
    }

    BAHAMUT_REQUIRE(status.runtimeActions[15].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup, "LuaHost map runtime should capture SimpleContent30079 startContentGroup");
    BAHAMUT_REQUIRE(status.runtimeActions[15].actorId == directorActorId, "LuaHost map runtime should preserve SimpleContent30079 group director");
}

TEST_CASE("Lua host runtime calls SimpleContent30010 OnCreate", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::MapSession session = MakeSession();
    session.zoneId                   = 166;
    session.character->currentZoneId = 166;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 166;
    director.scriptPath      = "Quest/QuestDirectorMan0g001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.runId           = 1;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 166;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "man0g01";
    contentArea.areaName        = "SimpleContent30010";
    contentArea.directorPath    = "Quest/QuestDirectorMan0g001";
    session.contentAreas.push_back(std::move(contentArea));

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallContentHook(
            session,
            166,
            "fst0Battle03",
            0,
            "onCreate");

    if (status.runtimeActions.size() != 20)
    {
        std::cerr << "SimpleContent30010 action count: "
                  << status.runtimeActions.size() << '\n';
        for (std::size_t index = 0; index < status.runtimeActions.size(); ++index)
        {
            const bahamut::map::MapLuaRuntimeAction& action =
                status.runtimeActions[index];
            std::cerr << " [" << index << "] kind="
                      << static_cast<int>(action.kind)
                      << " actor=" << action.actorId
                      << " member=" << action.memberActorId
                      << " battle=" << action.battleNpcId
                      << " modifier=" << action.modifierId << '\n';
        }
    }

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call SimpleContent30010 onCreate");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute SimpleContent30010 onCreate");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Content, "LuaHost map runtime should report SimpleContent30010 content hook");
    BAHAMUT_REQUIRE(status.scriptPath == "instances/quests/Central_Shroud/Sundered_Skies", "LuaHost map runtime should report SimpleContent30010 script path");
    BAHAMUT_REQUIRE(status.functionName == "onCreate", "LuaHost map runtime should report SimpleContent30010 function");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 20, "LuaHost map runtime should capture SimpleContent30010 action flow");

    struct ExpectedBattleSpawn
    {
        std::uint32_t                   battleNpcId  = 0;
        std::uint32_t                   poolId       = 0;
        std::uint32_t                   actorClassId = 0;
        std::string_view                uniqueId;
        bahamut::map::CharacterPosition position;
    };

    const std::array<ExpectedBattleSpawn, 5> expectedBattleSpawns = { { { 166003, 3, 2290006, "Yda", { 365.266, 4.122, -700.730, 1.566 } },
                                                                        { 166004, 4, 2290005, "Papalymo", { 365.890, 4.094, -706.720, -0.718 } },
                                                                        { 166000, 2, 2201407, "Mob1", { 374.427, 4.400, -698.711, -1.942 } },
                                                                        { 166001, 2, 2201407, "Mob2", { 375.377, 4.400, -700.247, -1.992 } },
                                                                        { 166002, 2, 2201407, "Mob3", { 375.125, 4.400, -703.591, -1.540 } } } };

    for (std::size_t i = 0; i < expectedBattleSpawns.size(); ++i)
    {
        const ExpectedBattleSpawn&               expected = expectedBattleSpawns[i];
        const bahamut::map::MapLuaRuntimeAction& action   = status.runtimeActions[i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc, "LuaHost map runtime should capture SimpleContent30010 battle spawn");
        BAHAMUT_REQUIRE(action.contentAreaId == 0, "LuaHost map runtime should preserve SimpleContent30010 area id");
        BAHAMUT_REQUIRE(action.battleNpcId == expected.battleNpcId, "LuaHost map runtime should preserve SimpleContent30010 battle id");
        BAHAMUT_REQUIRE(action.battleNpcPoolId == expected.poolId, "LuaHost map runtime should preserve SimpleContent30010 pool id");
        BAHAMUT_REQUIRE(action.actorId == bahamut::map::MakeContentBattleNpcActorId(166, 0, expected.battleNpcId), "LuaHost map runtime should derive SimpleContent30010 actor id");
        BAHAMUT_REQUIRE(action.contentActorClassId == expected.actorClassId, "LuaHost map runtime should preserve SimpleContent30010 actor class");
        BAHAMUT_REQUIRE(action.contentActorUniqueId == expected.uniqueId, "LuaHost map runtime should preserve SimpleContent30010 unique id");
        BAHAMUT_REQUIRE((NearlyEqual(action.contentActorPosition.x, expected.position.x) && NearlyEqual(action.contentActorPosition.y, expected.position.y) && NearlyEqual(action.contentActorPosition.z, expected.position.z) && NearlyEqual(action.contentActorPosition.rotation, expected.position.rotation)), "LuaHost map runtime should preserve SimpleContent30010 battle position");
    }

    const std::uint32_t ydaActorId      = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166003);
    const std::uint32_t papalymoActorId = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166004);
    const std::uint32_t mob1ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000);
    const std::uint32_t mob2ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166001);
    const std::uint32_t mob3ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166002);
    const std::uint32_t openingStoperActorId =
        bahamut::map::MakeContentSpawnActorId(166, 0, 1);

    const bahamut::map::MapLuaRuntimeAction& openingStoper = status.runtimeActions[12];
    BAHAMUT_REQUIRE(openingStoper.kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor, "LuaHost map runtime should capture SimpleContent30010 openingstoper");
    BAHAMUT_REQUIRE(openingStoper.actorId == openingStoperActorId, "LuaHost map runtime should preserve openingstoper generated actor id");
    BAHAMUT_REQUIRE(openingStoper.contentActorClassId == 1090384, "LuaHost map runtime should preserve openingstoper actor class");
    BAHAMUT_REQUIRE(openingStoper.contentActorUniqueId == "Opening_Stoper", "LuaHost map runtime should preserve openingstoper unique id");

    BAHAMUT_REQUIRE(status.runtimeActions[5].kind == bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember, "LuaHost map runtime should capture Papalymo current-party add");
    BAHAMUT_REQUIRE(status.runtimeActions[5].memberActorId == papalymoActorId, "LuaHost map runtime should preserve Papalymo current-party id");
    BAHAMUT_REQUIRE(status.runtimeActions[6].kind == bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember, "LuaHost map runtime should capture Yda current-party add");
    BAHAMUT_REQUIRE(status.runtimeActions[6].memberActorId == ydaActorId, "LuaHost map runtime should preserve Yda current-party id");
    BAHAMUT_REQUIRE(status.runtimeActions[7].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod, "LuaHost map runtime should capture MinimumHpLock");
    BAHAMUT_REQUIRE(status.runtimeActions[7].modifierId == 114, "LuaHost map runtime should preserve MinimumHpLock id");
    BAHAMUT_REQUIRE(status.runtimeActions[7].modifierValue == 1, "LuaHost map runtime should preserve MinimumHpLock value");

    const std::array<std::uint32_t, 2> allyIds = { papalymoActorId, ydaActorId };
    // Story allies deal half damage and sit on a 1 HP floor.
    for (std::size_t i = 0; i < 2; ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& damage = status.runtimeActions[8 + i * 2];
        const bahamut::map::MapLuaRuntimeAction& floor  = status.runtimeActions[8 + 1 + i * 2];
        BAHAMUT_REQUIRE((damage.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod && damage.actorId == allyIds[i] && damage.modifierId == 132 && damage.modifierValue == -50), "LuaHost map runtime should halve SimpleContent30010 ally damage");
        BAHAMUT_REQUIRE((floor.kind == bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod && floor.actorId == allyIds[i] && floor.modifierId == 114 && floor.modifierValue == 1), "LuaHost map runtime should floor SimpleContent30010 ally HP");
    }

    const std::array<std::uint32_t, 7> expectedMembers = {
        0x100,
        directorActorId,
        papalymoActorId,
        ydaActorId,
        mob1ActorId,
        mob2ActorId,
        mob3ActorId
    };
    for (std::size_t i = 0; i < expectedMembers.size(); ++i)
    {
        const bahamut::map::MapLuaRuntimeAction& action = status.runtimeActions[13 + i];
        BAHAMUT_REQUIRE(action.kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember, "LuaHost map runtime should capture SimpleContent30010 addMember");
        BAHAMUT_REQUIRE(action.actorId == directorActorId, "LuaHost map runtime should preserve SimpleContent30010 director id");
        BAHAMUT_REQUIRE(action.memberActorId == expectedMembers[i], "LuaHost map runtime should preserve SimpleContent30010 member id");
    }

    const bool hasStartContentGroup =
        std::any_of(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
            });
    BAHAMUT_REQUIRE(!hasStartContentGroup, "LuaHost map runtime should keep SimpleContent30010 startContentGroup commented out");
}

TEST_CASE("Lua host runtime treats missing content hooks as optional", "[map][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    const std::uint32_t      directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0u001";
    director.hasContentGroup = true;
    session.directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = "man0u01";
    contentArea.areaName        = "SimpleContent30079";
    contentArea.directorPath    = "Quest/QuestDirectorMan0u001";
    session.contentAreas.push_back(contentArea);

    bahamut::map::MapLuaRuntimeStatus missingFunction =
        runtime.CallContentHook(
            session,
            23001,
            "wil0Battle01",
            0,
            "onFinish");

    session.contentAreas[0].areaName = "MissingContentAreaScript";
    bahamut::map::MapLuaRuntimeStatus missingScript =
        runtime.CallContentHook(
            session,
            23001,
            "wil0Battle01",
            0,
            "onCreate");

    std::optional<double> onCreateCalled =
        host.GetGlobalNumber("CONTENT_ON_CREATE_STARTER_ACTOR_ID");

    BAHAMUT_REQUIRE(missingFunction.Succeeded(), "LuaHost map runtime should allow missing optional content function");
    BAHAMUT_REQUIRE(!missingFunction.executed, "LuaHost map runtime should mark missing content function skipped");
    BAHAMUT_REQUIRE(missingFunction.hook == bahamut::map::MapLuaHookKind::Content, "LuaHost map runtime should report missing function content hook");
    BAHAMUT_REQUIRE(missingFunction.scriptPath == "instances/quests/Uldah/Flowers_for_All", "LuaHost map runtime should preserve missing function script path");
    BAHAMUT_REQUIRE(missingFunction.functionName == "onFinish", "LuaHost map runtime should preserve missing content function name");
    BAHAMUT_REQUIRE(missingFunction.runtimeActions.empty(), "LuaHost map runtime should not capture missing content function actions");
    BAHAMUT_REQUIRE(missingScript.Succeeded(), "LuaHost map runtime should allow missing optional content script");
    BAHAMUT_REQUIRE(!missingScript.executed, "LuaHost map runtime should mark missing content script skipped");
    BAHAMUT_REQUIRE(missingScript.scriptPath == "instances/quests/Uldah/MissingContentAreaScript", "LuaHost map runtime should preserve missing content script path");
    BAHAMUT_REQUIRE(missingScript.functionName == "onCreate", "LuaHost map runtime should preserve missing content script function");
    BAHAMUT_REQUIRE(missingScript.runtimeActions.empty(), "LuaHost map runtime should not capture missing content script actions");
    BAHAMUT_REQUIRE(!onCreateCalled.has_value(), "LuaHost map runtime should not run content onCreate for skipped hooks");
}

namespace
{

constexpr std::string_view kExplicitContentPath  = "instances/quests/Probe/ExplicitContent";
constexpr std::string_view kFallbackContentPath  = "instances/quests/Probe/FallbackContent";
constexpr std::string_view kExplicitProbeArea    = "ExplicitProbeArea";
constexpr std::string_view kExplicitContentField = "Probe/ExplicitContent";

// Adds one normal content area and its director; the area id doubles as the
// director number so several areas stay independent.
void AddExplicitContentArea(
    bahamut::map::MapSession& session,
    std::uint32_t             contentAreaId,
    std::string_view          contentScript,
    std::string_view          areaName)
{
    bahamut::map::MapDirectorState director;
    director.directorId      = contentAreaId;
    director.actorId         = bahamut::map::MakeDirectorActorId(23001, contentAreaId);
    director.zoneId          = 23001;
    director.scriptPath      = "Quest/QuestDirectorMan0u001";
    director.hasContentGroup = true;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = contentAreaId;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = 23001;
    contentArea.privateAreaType = 1;
    contentArea.directorActorId = director.actorId;
    contentArea.areaClassPath   = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    contentArea.contentScript   = std::string(contentScript);
    contentArea.areaName        = std::string(areaName);
    contentArea.directorPath    = director.scriptPath;

    session.directors.push_back(std::move(director));
    session.contentAreas.push_back(std::move(contentArea));
}

bahamut::map::MapLuaRuntimeStatus CallExplicitContentHook(
    bahamut::map::LuaHostMapRuntime& runtime,
    const bahamut::map::MapSession&  session,
    std::uint32_t                    contentAreaId,
    std::string_view                 functionName)
{
    return runtime.CallContentHook(session, 23001, "wil0Battle01", contentAreaId, functionName);
}

} // namespace

TEST_CASE("Normal content selects its explicit script before the area-name route", "[map][lua][content][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session = MakeSession();
    AddExplicitContentArea(session, 0, kExplicitContentField, kExplicitProbeArea);

    const bahamut::map::MapLuaRuntimeStatus created =
        CallExplicitContentHook(runtime, session, 0, "onCreate");
    CHECK(created.Succeeded());
    CHECK(created.executed);
    CHECK(created.scriptPath == kExplicitContentPath);
    CHECK(host.GetGlobalNumber("EXPLICIT_ON_CREATE_AREA_0") ==
          static_cast<double>(bahamut::map::MakeDirectorActorId(23001, 0)));

    // The explicit script has no onFinish; the area-name script does.
    const bahamut::map::MapLuaRuntimeStatus finished =
        CallExplicitContentHook(runtime, session, 0, "onFinish");
    CHECK(finished.Succeeded());
    CHECK_FALSE(finished.executed);
    CHECK(finished.scriptPath == kExplicitContentPath);
    CHECK_FALSE(host.GetGlobalNumber("FALLBACK_CALLED").has_value());
}

TEST_CASE("Differently named areas share one explicit content script", "[map][lua][content][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session = MakeSession();
    AddExplicitContentArea(session, 0, kExplicitContentField, kExplicitProbeArea);
    AddExplicitContentArea(session, 1, kExplicitContentField, "ExplicitProbeOther");

    const bahamut::map::MapLuaRuntimeStatus first =
        CallExplicitContentHook(runtime, session, 0, "onCreate");
    const bahamut::map::MapLuaRuntimeStatus second =
        CallExplicitContentHook(runtime, session, 1, "onCreate");

    CHECK(first.Succeeded());
    CHECK(first.executed);
    CHECK(first.scriptPath == kExplicitContentPath);
    CHECK(second.Succeeded());
    CHECK(second.executed);
    CHECK(second.scriptPath == kExplicitContentPath);
    CHECK(host.GetGlobalNumber("EXPLICIT_ON_CREATE_COUNT") == 2.0);
    CHECK(host.GetGlobalNumber("EXPLICIT_ON_CREATE_AREA_0") ==
          static_cast<double>(bahamut::map::MakeDirectorActorId(23001, 0)));
    CHECK(host.GetGlobalNumber("EXPLICIT_ON_CREATE_AREA_1") ==
          static_cast<double>(bahamut::map::MakeDirectorActorId(23001, 1)));
    CHECK_FALSE(host.GetGlobalNumber("FALLBACK_CALLED").has_value());
}

TEST_CASE("Normal content falls back only for an empty or absent explicit script", "[map][lua][content][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session = MakeSession();

    SECTION("an empty field keeps the lookup route")
    {
        AddExplicitContentArea(session, 0, "", kExplicitProbeArea);
        const bahamut::map::MapLuaRuntimeStatus status =
            CallExplicitContentHook(runtime, session, 0, "onCreate");
        CHECK(status.Succeeded());
        CHECK(status.executed);
        CHECK(status.scriptPath == kFallbackContentPath);
        CHECK(host.GetGlobalNumber("FALLBACK_CALLED") == 1.0);
    }

    SECTION("an absent explicit file keeps the lookup route")
    {
        AddExplicitContentArea(session, 0, "Probe/MissingExplicitContent", kExplicitProbeArea);
        const bahamut::map::MapLuaRuntimeStatus status =
            CallExplicitContentHook(runtime, session, 0, "onCreate");
        CHECK(status.Succeeded());
        CHECK(status.executed);
        CHECK(status.scriptPath == kFallbackContentPath);
        CHECK(host.GetGlobalNumber("FALLBACK_CALLED") == 1.0);
    }

    SECTION("an absent explicit file keeps the zone-layout route")
    {
        AddExplicitContentArea(session, 0, "Probe/MissingExplicitContent", "ZoneFallbackProbe");
        const bahamut::map::MapLuaRuntimeStatus status =
            CallExplicitContentHook(runtime, session, 0, "onCreate");
        CHECK(status.Succeeded());
        CHECK(status.executed);
        CHECK(status.scriptPath == "instances/quests/Uldah/ZoneFallbackProbe");
        CHECK(host.GetGlobalNumber("ZONE_FALLBACK_CALLED") == 1.0);
    }
}

TEST_CASE("A present explicit content script keeps its own failure", "[map][lua][content][map-lua-runtime-director]")
{
    bahamut::map::MapSession session = MakeSession();

    SECTION("a script that fails to load")
    {
        bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
        bahamut::map::LuaHostMapRuntime runtime(host);
        AddExplicitContentArea(session, 0, "Probe/ExplicitBroken", kExplicitProbeArea);
        const bahamut::map::MapLuaRuntimeStatus status =
            CallExplicitContentHook(runtime, session, 0, "onCreate");
        CHECK_FALSE(status.Succeeded());
        CHECK(status.error == bahamut::map::MapLuaRuntimeError::HookFailed);
        CHECK(status.scriptPath == "instances/quests/Probe/ExplicitBroken");
        CHECK_FALSE(host.GetGlobalNumber("FALLBACK_CALLED").has_value());
    }

    SECTION("a hook that raises")
    {
        bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
        bahamut::map::LuaHostMapRuntime runtime(host);
        AddExplicitContentArea(session, 0, kExplicitContentField, kExplicitProbeArea);
        const bahamut::map::MapLuaRuntimeStatus status =
            CallExplicitContentHook(runtime, session, 0, "onUpdate");
        CHECK_FALSE(status.Succeeded());
        CHECK(status.error == bahamut::map::MapLuaRuntimeError::HookFailed);
        CHECK(status.scriptPath == kExplicitContentPath);
        CHECK(status.message.find("explicit content onUpdate failed") != std::string::npos);
        CHECK_FALSE(host.GetGlobalNumber("FALLBACK_CALLED").has_value());
    }

    SECTION("an unsafe explicit path")
    {
        bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
        bahamut::map::LuaHostMapRuntime runtime(host);
        AddExplicitContentArea(session, 0, "../Probe/ExplicitContent", kExplicitProbeArea);
        const bahamut::map::MapLuaRuntimeStatus status =
            CallExplicitContentHook(runtime, session, 0, "onCreate");
        CHECK_FALSE(status.Succeeded());
        CHECK(status.error == bahamut::map::MapLuaRuntimeError::HookFailed);
        CHECK(status.scriptPath == "instances/quests/../Probe/ExplicitContent");
        CHECK_FALSE(host.GetGlobalNumber("EXPLICIT_ON_CREATE_COUNT").has_value());
        CHECK_FALSE(host.GetGlobalNumber("FALLBACK_CALLED").has_value());
    }

    SECTION("a missing scripts root")
    {
        bahamut::lua::LuaHost           host(ContentAreaScriptsRoot() / "missing_scripts_root");
        bahamut::map::LuaHostMapRuntime runtime(host);
        AddExplicitContentArea(session, 0, kExplicitContentField, kExplicitProbeArea);
        const bahamut::map::MapLuaRuntimeStatus status =
            CallExplicitContentHook(runtime, session, 0, "onCreate");
        CHECK_FALSE(status.Succeeded());
        CHECK(status.error == bahamut::map::MapLuaRuntimeError::HookFailed);
        CHECK(status.scriptPath == kExplicitContentPath);
    }
}

TEST_CASE("An unmatched Guildleve area never enters normal content dispatch", "[map][lua][content][guildleve][map-lua-runtime-director]")
{
    bahamut::lua::LuaHost           host(ContentAreaScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session = MakeSession();
    AddExplicitContentArea(session, 0, kExplicitContentField, kExplicitProbeArea);
    session.contentAreas[0].guildleveId = 4242;

    const bahamut::map::MapLuaRuntimeStatus status =
        CallExplicitContentHook(runtime, session, 0, "onCreate");
    CHECK_FALSE(status.Succeeded());
    CHECK(status.error == bahamut::map::MapLuaRuntimeError::HookFailed);
    CHECK(status.scriptPath.empty());
    CHECK_FALSE(host.GetGlobalNumber("EXPLICIT_ON_CREATE_COUNT").has_value());
    CHECK_FALSE(host.GetGlobalNumber("FALLBACK_CALLED").has_value());
}
