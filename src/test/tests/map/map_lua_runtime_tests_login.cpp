#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "map_lua_runtime_tests_common.h"

using namespace bahamut::test::map_lua_runtime;

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::filesystem::path WorldManagerActionsScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_world_manager_actions";
}

static std::filesystem::path ReloadScriptScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_reload_script";
}

static std::filesystem::path EventScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_events";
}

static std::filesystem::path MsqSurfaceScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_msq_surface";
}

TEST_CASE("Lua host runtime finds a world script actor with exact area scope", "[map][map-lua-runtime-login]")
{
    constexpr std::uint32_t kZoneId = 133;

    bahamut::map::MapLuaStaticActorEntry publicActor;
    publicActor.actorId   = bahamut::map::MakeNpcActorId(kZoneId, 1);
    publicActor.actorName = "SharedNpc";

    bahamut::map::MapLuaStaticActorEntry privateActor = publicActor;
    privateActor.actorId                              = bahamut::map::MakeNpcActorId(kZoneId, 2);
    privateActor.privateAreaName                      = "PrivateAreaMasterPast";
    privateActor.privateAreaLevel                     = 2;

    bahamut::map::MapLuaStaticActorEntry otherLevelActor = privateActor;
    otherLevelActor.actorId                              = bahamut::map::MakeNpcActorId(kZoneId, 3);
    otherLevelActor.privateAreaLevel                     = 1;

    bahamut::map::MapLuaStaticActorEntry paOnlyActor;
    paOnlyActor.actorId          = bahamut::map::MakeNpcActorId(kZoneId, 4);
    paOnlyActor.actorName        = "PaOnlyNpc";
    paOnlyActor.privateAreaName  = "PrivateAreaMasterPast";
    paOnlyActor.privateAreaLevel = 5;

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        { publicActor, privateActor, otherLevelActor, paOnlyActor });

    BAHAMUT_REQUIRE(runtime.FindWorldScriptActorId(kZoneId, "SharedNpc") == publicActor.actorId, "public world-actor lookup should resolve only the public row");
    BAHAMUT_REQUIRE(runtime.FindWorldScriptActorId(kZoneId, "SharedNpc", "PrivateAreaMasterPast", 2) == privateActor.actorId, "private world-actor lookup should resolve the matching area level");
    BAHAMUT_REQUIRE(runtime.FindWorldScriptActorId(kZoneId, "SharedNpc", "PrivateAreaMasterPast", 3) == publicActor.actorId, "a PA-scoped miss should fall back to the zone's public row");
    BAHAMUT_REQUIRE(runtime.FindWorldScriptActorId(230, "SharedNpc", "PrivateAreaMasterPast", 2) == 0, "private world-actor lookup should reject an actor from another zone");
    BAHAMUT_REQUIRE(runtime.FindWorldScriptActorId(kZoneId, "PaOnlyNpc") == 0, "a public-session lookup must never resolve a PA-only row "
                                                                               "(fallback is PA-to-public only, never the reverse)");
    BAHAMUT_REQUIRE(runtime.FindWorldScriptActorId(kZoneId, "PaOnlyNpc", "PrivateAreaMasterPast", 9) == 0, "a PA-scoped miss with no public row anywhere should still "
                                                                                                           "resolve to nothing, not the first unrelated PA row found");
}

// Same rows and area-scope rules as the sibling FindWorldScriptActorId test
// above, but resolved through the streamed set with no zone predicate at
// all: membership in the caller-supplied streamed ids is the sole authority
// in place of a zone check.
TEST_CASE("Lua host runtime finds streamed script actor ids by membership and area scope", "[map][map-lua-runtime-login]")
{
    constexpr std::uint32_t kOtherZoneId = 206;

    bahamut::map::MapLuaStaticActorEntry publicActor;
    publicActor.actorId   = bahamut::map::MakeNpcActorId(kOtherZoneId, 1);
    publicActor.actorName = "SharedNpc";

    bahamut::map::MapLuaStaticActorEntry privateActor = publicActor;
    privateActor.actorId                              = bahamut::map::MakeNpcActorId(kOtherZoneId, 2);
    privateActor.privateAreaName                      = "PrivateAreaMasterPast";
    privateActor.privateAreaLevel                     = 2;

    bahamut::map::MapLuaStaticActorEntry otherLevelActor = privateActor;
    otherLevelActor.actorId                              = bahamut::map::MakeNpcActorId(kOtherZoneId, 3);
    otherLevelActor.privateAreaLevel                     = 1;

    bahamut::map::MapLuaStaticActorEntry paOnlyActor;
    paOnlyActor.actorId          = bahamut::map::MakeNpcActorId(kOtherZoneId, 4);
    paOnlyActor.actorName        = "PaOnlyNpc";
    paOnlyActor.privateAreaName  = "PrivateAreaMasterPast";
    paOnlyActor.privateAreaLevel = 5;

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        { publicActor, privateActor, otherLevelActor, paOnlyActor });

    const std::vector<std::uint32_t> streamed{
        publicActor.actorId, privateActor.actorId, otherLevelActor.actorId, paOnlyActor.actorId
    };
    const std::vector<std::uint32_t> nothingStreamed{};

    const std::vector<std::uint32_t> publicHit =
        runtime.FindStreamedScriptActorIds(streamed, "SharedNpc");
    const std::vector<std::uint32_t> privateHit = runtime.FindStreamedScriptActorIds(
        streamed, "SharedNpc", "PrivateAreaMasterPast", 2);
    const std::vector<std::uint32_t> paMissFallback = runtime.FindStreamedScriptActorIds(
        streamed, "SharedNpc", "PrivateAreaMasterPast", 3);
    const std::vector<std::uint32_t> paOnlyRejectedForPublic =
        runtime.FindStreamedScriptActorIds(streamed, "PaOnlyNpc");
    const std::vector<std::uint32_t> paOnlyWrongLevelMiss = runtime.FindStreamedScriptActorIds(
        streamed, "PaOnlyNpc", "PrivateAreaMasterPast", 9);
    const std::vector<std::uint32_t> unstreamedMiss =
        runtime.FindStreamedScriptActorIds(nothingStreamed, "SharedNpc");

    BAHAMUT_REQUIRE((publicHit.size() == 1 && publicHit.front() == publicActor.actorId), "a streamed public row should resolve regardless of the actor's own zone");
    BAHAMUT_REQUIRE((privateHit.size() == 1 && privateHit.front() == privateActor.actorId), "a streamed PA-scoped row should resolve the matching area level");
    BAHAMUT_REQUIRE((paMissFallback.size() == 1 && paMissFallback.front() == publicActor.actorId), "a PA-scoped miss should fall back to the streamed public row");
    BAHAMUT_REQUIRE(paOnlyRejectedForPublic.empty(), "a public-session lookup must never resolve a PA-only streamed row");
    BAHAMUT_REQUIRE(paOnlyWrongLevelMiss.empty(), "a PA-scoped miss with no public row should resolve to nothing, "
                                                  "not the nearest unrelated PA row");
    BAHAMUT_REQUIRE(unstreamedMiss.empty(), "membership in the streamed set is required even when name and scope match");
}

TEST_CASE("Lua host runtime seeds the starter gear on first login", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});

    const auto runHookWithPlayTime =
        [&runtime](
            bahamut::map::MapLuaHookKind hook,
            std::uint32_t                playTime) -> bahamut::map::MapLuaRuntimeStatus
    {
        bahamut::map::MapSession session        = MakeSession();
        session.character->playTime             = playTime;
        session.character->guardian             = 1; // Halone
        session.character->parameters.mainSkill = bahamut::ClassId::Gla;
        bahamut::map::CharacterItemPackage normalPackage;
        normalPackage.packageId = bahamut::map::kCharacterItemPackageNormal;
        session.character->itemPackages.push_back(std::move(normalPackage));
        return runtime.CallPlayerHook(
            hook,
            session,
            23001,
            "sea0Field01");
    };

    const auto seedsGladiatorStarterGear =
        [](const bahamut::map::MapLuaRuntimeStatus& status) -> bool
    {
        bool classEquip    = false;
        bool classMainHand = false;
        bool guardianRing  = false;
        bool ringEquip     = false;
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::EquipmentSet && action.sourceItemPackageId == 0 && action.equipmentSlots == std::vector<std::uint16_t>{ 0, 10, 12, 14, 15 } && action.equipmentSourceSlots == std::vector<std::uint16_t>{ 0, 1, 2, 3, 4 })
            {
                classEquip = true;
            }
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItems && std::find(
                                                                                                 action.batchItemIds.begin(),
                                                                                                 action.batchItemIds.end(),
                                                                                                 4030010U) != action.batchItemIds.end())
            {
                classMainHand = true;
            }
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem && action.itemId == 9050081U)
            {
                guardianRing = true;
            }
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::EquipmentSet && action.sourceItemPackageId == 0 && action.equipmentSlots == std::vector<std::uint16_t>{ 21 } && action.equipmentSourceSlots == std::vector<std::uint16_t>{ 7 })
            {
                ringEquip = true;
            }
        }
        return classEquip && classMainHand && guardianRing && ringEquip;
    };

    const auto seedsAnyEquipment =
        [](const bahamut::map::MapLuaRuntimeStatus& status) -> bool
    {
        for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::EquipmentSet)
            {
                return true;
            }
        }
        return false;
    };

    bahamut::map::MapLuaRuntimeStatus freshBegin = runHookWithPlayTime(
        bahamut::map::MapLuaHookKind::OnBeginLogin,
        0);
    bahamut::map::MapLuaRuntimeStatus freshLogin = runHookWithPlayTime(
        bahamut::map::MapLuaHookKind::OnLogin,
        0);
    bahamut::map::MapLuaRuntimeStatus returningBegin = runHookWithPlayTime(
        bahamut::map::MapLuaHookKind::OnBeginLogin,
        900);

    BAHAMUT_REQUIRE(freshBegin.Succeeded(), "first-login starter-gear seed should run onBeginLogin without error");
    BAHAMUT_REQUIRE(seedsGladiatorStarterGear(freshBegin), "onBeginLogin should equip the GLA starter gear and guardian ring before zone-in");
    BAHAMUT_REQUIRE(freshLogin.Succeeded(), "first-login onLogin should run without error");
    BAHAMUT_REQUIRE(!seedsAnyEquipment(freshLogin), "onLogin should not seed the starter gear after zone-in");
    BAHAMUT_REQUIRE(returningBegin.Succeeded(), "returning-player onBeginLogin should run without error");
    BAHAMUT_REQUIRE(!seedsAnyEquipment(returningBegin), "returning player (playTime > 0) should not re-seed the starter gear");
}

// The login hook's setHomePoint lands on the session character, and a home
// point implies attunement so Return can reach it.
TEST_CASE("Lua host runtime login hook sets and attunes the home point", "[map][map-lua-runtime-login]")
{
    constexpr std::uint32_t kLimsaAetheryteId = 1280001;

    bahamut::map::MapSession session = MakeSession();
    session.character->initialTown   = 1;
    session.character->playTime      = 900;
    session.character->homepoint     = 0;
    session.character->unlockedAetherytes.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});

    const bahamut::map::MapLuaRuntimeStatus status = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnBeginLogin,
        session,
        133,
        "sea0Town01");

    const std::vector<std::uint32_t>& unlocked = session.character->unlockedAetherytes;
    BAHAMUT_REQUIRE(status.Succeeded(), "onBeginLogin without a home point should run without error");
    BAHAMUT_REQUIRE(session.character->homepoint == kLimsaAetheryteId, "onBeginLogin should default the home point to the home city aetheryte");
    BAHAMUT_REQUIRE(std::find(unlocked.begin(), unlocked.end(), kLimsaAetheryteId) != unlocked.end(), "setting the home point should attune its aetheryte");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveHomePointSql).size() == 1, "the home point should persist once");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterAetheryteSql).size() == 1, "the attunement should persist once");
}

TEST_CASE("Lua host runtime calls player login hooks", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost                             host(ScriptsRoot());
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { 0xA0F00010, "DftFst", bahamut::map::StaticActorKind::Command },
        { 0xA0F055F7, "PlaceDrivenCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime static actor catalog should build");

    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { bahamut::map::MakeNpcActorId(155, 1),
          "Pfarahr",
          1000458,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        scriptActorEntries);

    bahamut::map::MapSession session             = MakeSession();
    session.character->gcCurrent                 = 3;
    session.character->parameters.mainSkillLevel = 50;
    session.character->classLevels.gla           = 17;
    session.character->classLevels.thm           = 44;
    session.character->position =
        bahamut::map::CharacterPosition{ 12.500, -3.250, 48.750, 1.500 };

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
    std::optional<double> beginCalled      = host.GetGlobalNumber("BEGIN_LOGIN_CALLED");
    std::optional<double> beginPlayerNil   = host.GetGlobalNumber("BEGIN_LOGIN_PLAYER_WAS_NIL");
    std::optional<double> beginTargetNil   = host.GetGlobalNumber("BEGIN_LOGIN_TARGET_WAS_NIL");
    std::optional<double> beginZoneId      = host.GetGlobalNumber("BEGIN_LOGIN_ZONE_ID");
    std::optional<double> beginPlayTime    = host.GetGlobalNumber("BEGIN_LOGIN_PLAY_TIME");
    std::optional<double> beginInitialTown = host.GetGlobalNumber("BEGIN_LOGIN_INITIAL_TOWN");
    std::optional<double> beginHasQuest    = host.GetGlobalNumber("BEGIN_LOGIN_HAS_QUEST");
    std::optional<double> beginHasOtherQuest =
        host.GetGlobalNumber("BEGIN_LOGIN_HAS_OTHER_QUEST");
    std::optional<double> beginPosX      = host.GetGlobalNumber("BEGIN_LOGIN_POS_X");
    std::optional<double> beginPosY      = host.GetGlobalNumber("BEGIN_LOGIN_POS_Y");
    std::optional<double> beginPosZ      = host.GetGlobalNumber("BEGIN_LOGIN_POS_Z");
    std::optional<double> beginPosRot    = host.GetGlobalNumber("BEGIN_LOGIN_POS_ROT");
    std::optional<double> beginPosZone   = host.GetGlobalNumber("BEGIN_LOGIN_POS_ZONE");
    std::optional<double> loginCalled    = host.GetGlobalNumber("LOGIN_CALLED");
    std::optional<double> loginPlayerNil = host.GetGlobalNumber("LOGIN_PLAYER_WAS_NIL");
    std::optional<double> loginTargetNil = host.GetGlobalNumber("LOGIN_TARGET_WAS_NIL");
    std::optional<double> loginZoneId    = host.GetGlobalNumber("LOGIN_ZONE_ID");
    std::optional<double> loginPlayTime  = host.GetGlobalNumber("LOGIN_PLAY_TIME");
    std::optional<double> loginMainSkill = host.GetGlobalNumber("LOGIN_MAIN_SKILL");
    std::optional<double> loginActiveClassLevel =
        host.GetGlobalNumber("LOGIN_ACTIVE_CLASS_LEVEL");
    std::optional<double> loginNamedClassLevel =
        host.GetGlobalNumber("LOGIN_NAMED_CLASS_LEVEL");
    std::optional<double> loginTribe     = host.GetGlobalNumber("LOGIN_TRIBE");
    std::optional<double> loginGcCurrent = host.GetGlobalNumber("LOGIN_GC_CURRENT");
    std::optional<double> loginWorldMaster =
        host.GetGlobalNumber("LOGIN_WORLD_MASTER_ACTOR_ID");
    std::optional<double> loginStaticName =
        host.GetGlobalNumber("LOGIN_STATIC_NAME_ACTOR_ID");
    std::optional<double> loginStaticId =
        host.GetGlobalNumber("LOGIN_STATIC_ID_ACTOR_ID");
    std::optional<double> loginWorldManagerActor =
        host.GetGlobalNumber("LOGIN_WORLD_MANAGER_ACTOR_ID");
    std::optional<double> loginScriptActor =
        host.GetGlobalNumber("LOGIN_SCRIPT_ACTOR_ID");
    std::optional<double> loginScriptActorClassId =
        host.GetGlobalNumber("LOGIN_SCRIPT_ACTOR_CLASS_ID");
    std::optional<double> loginMissingDirectorNil =
        host.GetGlobalNumber("LOGIN_MISSING_DIRECTOR_WAS_NIL");
    std::optional<double> loginMissingScriptActorNil =
        host.GetGlobalNumber("LOGIN_MISSING_SCRIPT_ACTOR_WAS_NIL");
    std::optional<double> loginHasStatus = host.GetGlobalNumber("LOGIN_HAS_STATUS");
    std::optional<double> loginHasOtherStatus =
        host.GetGlobalNumber("LOGIN_HAS_OTHER_STATUS");
    std::optional<double> loginHasStatusFlag =
        host.GetGlobalNumber("LOGIN_HAS_STATUS_FLAG");
    std::optional<double> loginStatusEffectId =
        host.GetGlobalNumber("LOGIN_STATUS_EFFECT_ID");
    std::optional<double> loginStatusId =
        host.GetGlobalNumber("LOGIN_STATUS_ID");
    std::optional<double> loginStatusTier =
        host.GetGlobalNumber("LOGIN_STATUS_TIER");
    std::optional<double> loginStatusMagnitude =
        host.GetGlobalNumber("LOGIN_STATUS_MAGNITUDE");
    std::optional<double> loginStatusExtra =
        host.GetGlobalNumber("LOGIN_STATUS_EXTRA");
    std::optional<double> loginTableMethods = host.GetGlobalNumber("LOGIN_TABLE_METHODS_CALLED");

    BAHAMUT_REQUIRE((loginActiveClassLevel.has_value() && *loginActiveClassLevel == 50.0), "LuaHost map runtime should expose mainSkillLevel as the active class's own "
                                                                                           "level for getClassLevel(), not the per-class classLevels entry");
    BAHAMUT_REQUIRE((loginNamedClassLevel.has_value() && *loginNamedClassLevel == 44.0), "LuaHost map runtime should expose a named class's level regardless of the active class");

    BAHAMUT_REQUIRE(begin.Succeeded(), "LuaHost map runtime should call onBeginLogin");
    BAHAMUT_REQUIRE(begin.executed, "LuaHost map runtime should mark onBeginLogin executed");
    BAHAMUT_REQUIRE(begin.scriptPath == "globals/player", "LuaHost map runtime should load player script");
    BAHAMUT_REQUIRE(begin.functionName == "onBeginLogin", "LuaHost map runtime should preserve onBeginLogin name");
    BAHAMUT_REQUIRE(begin.characterId == 0x100, "LuaHost map runtime should preserve character id");
    BAHAMUT_REQUIRE(begin.zoneName == "sea0Field01", "LuaHost map runtime should preserve zone name");
    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call onLogin");
    BAHAMUT_REQUIRE(login.executed, "LuaHost map runtime should mark onLogin executed");
    BAHAMUT_REQUIRE(login.functionName == "onLogin", "LuaHost map runtime should preserve onLogin name");
    BAHAMUT_REQUIRE((beginCalled.has_value() && *beginCalled == 1.0), "LuaHost map runtime should execute onBeginLogin fixture");
    BAHAMUT_REQUIRE((beginPlayerNil.has_value() && *beginPlayerNil == 0.0), "LuaHost map runtime should pass player argument");
    BAHAMUT_REQUIRE((beginTargetNil.has_value() && *beginTargetNil == 0.0), "LuaHost map runtime should pass target argument");
    BAHAMUT_REQUIRE((beginZoneId.has_value() && *beginZoneId == 23001.0), "LuaHost map runtime should expose player zone id");
    BAHAMUT_REQUIRE((beginPlayTime.has_value() && *beginPlayTime == 900.0), "LuaHost map runtime should expose player play time");
    BAHAMUT_REQUIRE((beginInitialTown.has_value() && *beginInitialTown == 2.0), "LuaHost map runtime should expose player initial town");
    BAHAMUT_REQUIRE((beginHasQuest.has_value() && *beginHasQuest == 1.0), "LuaHost map runtime should expose player scenario quest state");
    BAHAMUT_REQUIRE((beginHasOtherQuest.has_value() && *beginHasOtherQuest == 0.0), "LuaHost map runtime should reject missing scenario quests");
    BAHAMUT_REQUIRE((beginPosX.has_value() && *beginPosX == 12.5), "LuaHost map runtime should expose player:GetPos() x at slot 0");
    BAHAMUT_REQUIRE((beginPosY.has_value() && *beginPosY == -3.25), "LuaHost map runtime should expose player:GetPos() y at slot 1");
    BAHAMUT_REQUIRE((beginPosZ.has_value() && *beginPosZ == 48.75), "LuaHost map runtime should expose player:GetPos() z at slot 2");
    BAHAMUT_REQUIRE((beginPosRot.has_value() && *beginPosRot == 1.5), "LuaHost map runtime should expose player:GetPos() rotation at slot 3");
    BAHAMUT_REQUIRE((beginPosZone.has_value() && *beginPosZone == 23001.0), "LuaHost map runtime should expose player:GetPos() zone id at slot 4");
    BAHAMUT_REQUIRE((loginCalled.has_value() && *loginCalled == 1.0), "LuaHost map runtime should execute onLogin fixture");
    BAHAMUT_REQUIRE((loginPlayerNil.has_value() && *loginPlayerNil == 0.0), "LuaHost map runtime should pass login player argument");
    BAHAMUT_REQUIRE((loginTargetNil.has_value() && *loginTargetNil == 0.0), "LuaHost map runtime should pass login target argument");
    BAHAMUT_REQUIRE((loginZoneId.has_value() && *loginZoneId == 23001.0), "LuaHost map runtime should expose login player zone id");
    BAHAMUT_REQUIRE((loginPlayTime.has_value() && *loginPlayTime == 900.0), "LuaHost map runtime should expose login player play time");
    BAHAMUT_REQUIRE((loginMainSkill.has_value() && *loginMainSkill == 3.0), "LuaHost map runtime should expose login player main skill");
    BAHAMUT_REQUIRE((loginTribe.has_value() && *loginTribe == 2.0), "LuaHost map runtime should expose login player tribe");
    BAHAMUT_REQUIRE((loginGcCurrent.has_value() && *loginGcCurrent == 3.0), "LuaHost map runtime should expose login player grand company");
    BAHAMUT_REQUIRE((loginWorldMaster.has_value() && *loginWorldMaster == static_cast<double>(bahamut::map::kWorldMasterActorId)), "LuaHost map runtime should expose GetWorldMaster actor id");
    BAHAMUT_REQUIRE((loginStaticName.has_value() && *loginStaticName == 0xA0F00010), "LuaHost map runtime should expose GetStaticActor actor id");
    BAHAMUT_REQUIRE((loginStaticId.has_value() && *loginStaticId == 0xA0F055F7), "LuaHost map runtime should expose GetStaticActorById actor id");
    BAHAMUT_REQUIRE((loginWorldManagerActor.has_value() && *loginWorldManagerActor == 0xA0F00010), "LuaHost map runtime should expose WorldManager actor lookup");
    BAHAMUT_REQUIRE((loginScriptActor.has_value() && *loginScriptActor == bahamut::map::MakeNpcActorId(155, 1)), "LuaHost map runtime should expose script actor lookup");
    BAHAMUT_REQUIRE((loginScriptActorClassId.has_value() && *loginScriptActorClassId == 1000458.0), "LuaHost map runtime should expose script actor class id");
    BAHAMUT_REQUIRE((loginMissingDirectorNil.has_value() && *loginMissingDirectorNil == 1.0), "LuaHost map runtime should return nil for missing directors");
    BAHAMUT_REQUIRE((loginMissingScriptActorNil.has_value() && *loginMissingScriptActorNil == 1.0), "LuaHost map runtime should return nil for missing script actors");
    BAHAMUT_REQUIRE((loginHasStatus.has_value() && *loginHasStatus == 1.0), "LuaHost map runtime should expose existing status effects");
    BAHAMUT_REQUIRE((loginHasOtherStatus.has_value() && *loginHasOtherStatus == 0.0), "LuaHost map runtime should reject missing status effects");
    BAHAMUT_REQUIRE((loginHasStatusFlag.has_value() && *loginHasStatusFlag == 0.0), "LuaHost map runtime should stub status flag queries");
    BAHAMUT_REQUIRE((loginStatusEffectId.has_value() && *loginStatusEffectId == 223129.0), "LuaHost map runtime should expose status effect raw id");
    BAHAMUT_REQUIRE((loginStatusId.has_value() && *loginStatusId == 23129.0), "LuaHost map runtime should expose status client id");
    BAHAMUT_REQUIRE((loginStatusTier.has_value() && *loginStatusTier == 2.0), "LuaHost map runtime should expose status tier");
    BAHAMUT_REQUIRE((loginStatusMagnitude.has_value() && *loginStatusMagnitude == 42.0), "LuaHost map runtime should expose status magnitude");
    BAHAMUT_REQUIRE((loginStatusExtra.has_value() && *loginStatusExtra == 7.0), "LuaHost map runtime should expose status extra");
    BAHAMUT_REQUIRE((loginTableMethods.has_value() && *loginTableMethods == 1.0), "LuaHost map runtime should expose table-returning player methods");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 25, "LuaHost map runtime should capture message, item, status, world-manager, actor, event, and equipment runtime actions");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should capture actor game message action kind");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == 0x100, "LuaHost map runtime should capture actor game message actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].textOwnerActorId == 0x100, "LuaHost map runtime should capture actor game message text owner");
    BAHAMUT_REQUIRE(login.runtimeActions[0].textId == 25061, "LuaHost map runtime should capture actor game message text id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].log == 0x20, "LuaHost map runtime should capture actor game message log");
    BAHAMUT_REQUIRE(login.runtimeActions[0].luaParams.size() == 4, "LuaHost map runtime should capture actor game message Lua params");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && login.runtimeActions[0].luaParams[0].numberValue == 8040001.0), "LuaHost map runtime should capture first actor game message Lua param");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessageCustomSender, "LuaHost map runtime should capture custom sender game message action kind");
    BAHAMUT_REQUIRE(login.runtimeActions[1].textOwnerActorId == 0x100, "LuaHost map runtime should capture custom sender text owner");
    BAHAMUT_REQUIRE(login.runtimeActions[1].textId == 25075, "LuaHost map runtime should capture custom sender text id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].log == 0x20, "LuaHost map runtime should capture custom sender log");
    BAHAMUT_REQUIRE(login.runtimeActions[1].customSender == "custom", "LuaHost map runtime should capture custom sender");
    BAHAMUT_REQUIRE((login.runtimeActions[1].luaParams.size() == 1 && login.runtimeActions[1].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && login.runtimeActions[1].luaParams[0].numberValue == 8040001.0), "LuaHost map runtime should capture custom sender Lua params");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessageDisplayIdSender, "LuaHost map runtime should capture display id game message action kind");
    BAHAMUT_REQUIRE(login.runtimeActions[2].textOwnerActorId == 0x100, "LuaHost map runtime should capture display id text owner");
    BAHAMUT_REQUIRE(login.runtimeActions[2].textId == 25071, "LuaHost map runtime should capture display id text id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].log == 0x20, "LuaHost map runtime should capture display id log");
    BAHAMUT_REQUIRE(login.runtimeActions[2].senderDisplayNameId == 12345, "LuaHost map runtime should capture display id sender");
    BAHAMUT_REQUIRE((login.runtimeActions[2].luaParams.size() == 1 && login.runtimeActions[2].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && login.runtimeActions[2].luaParams[0].numberValue == 8040001.0), "LuaHost map runtime should capture display id Lua params");
    BAHAMUT_REQUIRE(login.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should capture world-master game message action kind");
    BAHAMUT_REQUIRE(login.runtimeActions[3].actorId == 0x100, "LuaHost map runtime should capture world-master game message actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[3].textOwnerActorId == bahamut::map::kWorldMasterActorId, "LuaHost map runtime should capture world-master text owner");
    BAHAMUT_REQUIRE(login.runtimeActions[3].textId == 50014, "LuaHost map runtime should capture world-master text id");
    BAHAMUT_REQUIRE(login.runtimeActions[3].log == 0x20, "LuaHost map runtime should capture world-master log");
    BAHAMUT_REQUIRE((login.runtimeActions[3].luaParams.size() == 1 && login.runtimeActions[3].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::ActorId && login.runtimeActions[3].luaParams[0].actorId == 0x100), "LuaHost map runtime should capture actor-valued world-master Lua params");
    BAHAMUT_REQUIRE(login.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should capture static actor game message action kind");
    BAHAMUT_REQUIRE(login.runtimeActions[4].actorId == 0x100, "LuaHost map runtime should capture static actor game message actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[4].textOwnerActorId == 0xA0F00010, "LuaHost map runtime should capture static actor text owner");
    BAHAMUT_REQUIRE(login.runtimeActions[4].textId == 50015, "LuaHost map runtime should capture static actor text id");
    BAHAMUT_REQUIRE(login.runtimeActions[4].log == 0x20, "LuaHost map runtime should capture static actor log");
    BAHAMUT_REQUIRE((login.runtimeActions[4].luaParams.size() == 1 && login.runtimeActions[4].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::ActorId && login.runtimeActions[4].luaParams[0].actorId == 0xA0F055F7), "LuaHost map runtime should capture actor-valued static actor Lua params");
    BAHAMUT_REQUIRE(login.runtimeActions[5].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem, "LuaHost map runtime should capture item package add actions");
    BAHAMUT_REQUIRE(login.runtimeActions[5].itemPackageId == 0, "LuaHost map runtime should capture add item package id");
    BAHAMUT_REQUIRE(login.runtimeActions[5].itemId == 8040001, "LuaHost map runtime should capture add item id");
    BAHAMUT_REQUIRE(login.runtimeActions[5].quantity == 1, "LuaHost map runtime should default add quantity");
    BAHAMUT_REQUIRE(login.runtimeActions[5].quality == 1, "LuaHost map runtime should default add quality");
    BAHAMUT_REQUIRE(login.runtimeActions[6].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItems, "LuaHost map runtime should capture AddItems as one atomic batch action");
    BAHAMUT_REQUIRE(login.runtimeActions[6].itemPackageId == 0, "LuaHost map runtime should capture AddItems batch package id");
    BAHAMUT_REQUIRE((login.runtimeActions[6].batchItemIds == std::vector<std::uint32_t>{ 8040002, 8060002 }), "LuaHost map runtime should capture AddItems batch item ids");
    BAHAMUT_REQUIRE((login.runtimeActions[6].batchQuantities == std::vector<std::uint32_t>{ 1, 1 }), "LuaHost map runtime should default AddItems batch quantities");
    BAHAMUT_REQUIRE((login.runtimeActions[6].batchQualities == std::vector<std::uint16_t>{ 1, 1 }), "LuaHost map runtime should default AddItems batch qualities");
    BAHAMUT_REQUIRE(login.runtimeActions[7].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItem, "LuaHost map runtime should capture remove item actions");
    BAHAMUT_REQUIRE(login.runtimeActions[7].itemPackageId == 0, "LuaHost map runtime should capture remove item package id");
    BAHAMUT_REQUIRE(login.runtimeActions[7].itemId == 8040001, "LuaHost map runtime should capture remove item id");
    BAHAMUT_REQUIRE(login.runtimeActions[7].quantity == 1, "LuaHost map runtime should capture remove item quantity");
    BAHAMUT_REQUIRE(login.runtimeActions[7].quality == 1, "LuaHost map runtime should default remove item quality");
    BAHAMUT_REQUIRE(login.runtimeActions[8].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot, "LuaHost map runtime should capture remove item at slot actions");
    BAHAMUT_REQUIRE(login.runtimeActions[8].itemPackageId == 0, "LuaHost map runtime should capture remove slot package id");
    BAHAMUT_REQUIRE(login.runtimeActions[8].inventorySlot == 5, "LuaHost map runtime should capture remove slot index");
    BAHAMUT_REQUIRE(login.runtimeActions[8].quantity == 1, "LuaHost map runtime should capture remove slot quantity");
    BAHAMUT_REQUIRE(login.runtimeActions[9].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItem, "LuaHost map runtime should capture lowercase remove item actions");
    BAHAMUT_REQUIRE(login.runtimeActions[9].itemPackageId == 99, "LuaHost map runtime should capture lowercase remove item package id");
    BAHAMUT_REQUIRE(login.runtimeActions[9].itemId == 1000001, "LuaHost map runtime should capture lowercase remove item id");
    BAHAMUT_REQUIRE(login.runtimeActions[9].quantity == 25, "LuaHost map runtime should capture lowercase remove item quantity");
    BAHAMUT_REQUIRE(login.runtimeActions[9].quality == 1, "LuaHost map runtime should default lowercase remove item quality");
    BAHAMUT_REQUIRE(login.runtimeActions[10].kind == bahamut::map::MapLuaRuntimeActionKind::SendMessage, "LuaHost map runtime should capture send message actions");
    BAHAMUT_REQUIRE(login.runtimeActions[10].actorId == 0x100, "LuaHost map runtime should capture send message actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[10].messageType == 0x20, "LuaHost map runtime should capture send message type");
    BAHAMUT_REQUIRE(login.runtimeActions[10].messageSender.empty(), "LuaHost map runtime should capture send message sender");
    BAHAMUT_REQUIRE(login.runtimeActions[10].message == "[DEBUG] Server Error on adding item.", "LuaHost map runtime should capture send message text");
    BAHAMUT_REQUIRE(login.runtimeActions[11].kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectReplace, "LuaHost map runtime should capture status replace actions");
    BAHAMUT_REQUIRE(login.runtimeActions[11].statusEffectId == 223129, "LuaHost map runtime should capture replaced status id");
    BAHAMUT_REQUIRE(login.runtimeActions[11].replacementStatusEffectId == 223131, "LuaHost map runtime should capture replacement status id");
    BAHAMUT_REQUIRE(login.runtimeActions[11].statusTier == 3, "LuaHost map runtime should capture replacement status tier");
    BAHAMUT_REQUIRE(login.runtimeActions[11].statusMagnitude == 88, "LuaHost map runtime should capture replacement status magnitude");
    BAHAMUT_REQUIRE(login.runtimeActions[11].statusDuration == 120, "LuaHost map runtime should capture replacement status duration");
    BAHAMUT_REQUIRE(login.runtimeActions[12].kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectRemove, "LuaHost map runtime should capture status remove actions");
    BAHAMUT_REQUIRE(login.runtimeActions[12].statusEffectId == 223140, "LuaHost map runtime should capture removed status id from object");
    BAHAMUT_REQUIRE(login.runtimeActions[13].kind == bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd, "LuaHost map runtime should capture status add actions");
    BAHAMUT_REQUIRE(login.runtimeActions[13].statusEffectId == 223130, "LuaHost map runtime should capture added status id");
    BAHAMUT_REQUIRE(login.runtimeActions[13].statusTier == 2, "LuaHost map runtime should capture added status tier");
    BAHAMUT_REQUIRE(login.runtimeActions[13].statusMagnitude == 75, "LuaHost map runtime should capture added status magnitude");
    BAHAMUT_REQUIRE(login.runtimeActions[13].statusDuration == 60, "LuaHost map runtime should capture added status duration");
    BAHAMUT_REQUIRE(login.runtimeActions[13].statusTick == 3000, "LuaHost map runtime should capture added status tick");
    BAHAMUT_REQUIRE(login.runtimeActions[14].kind == bahamut::map::MapLuaRuntimeActionKind::SetEventStatus, "LuaHost map runtime should capture player event status actions");
    BAHAMUT_REQUIRE(login.runtimeActions[14].actorId == bahamut::map::MakeNpcActorId(155, 1), "LuaHost map runtime should capture event status actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[14].eventConditionName == "pushDefault", "LuaHost map runtime should capture event status condition");
    BAHAMUT_REQUIRE(login.runtimeActions[14].eventEnabled, "LuaHost map runtime should capture event status enabled flag");
    BAHAMUT_REQUIRE(login.runtimeActions[14].eventType == 0x2, "LuaHost map runtime should capture event status type");
    BAHAMUT_REQUIRE(login.runtimeActions[15].kind == bahamut::map::MapLuaRuntimeActionKind::EquipmentSet, "LuaHost map runtime should capture equipment set actions");
    BAHAMUT_REQUIRE(login.runtimeActions[15].sourceItemPackageId == 0, "LuaHost map runtime should capture equipment source package");
    BAHAMUT_REQUIRE(login.runtimeActions[15].equipmentSlots.size() == 2, "LuaHost map runtime should capture equipment slot count");
    BAHAMUT_REQUIRE(login.runtimeActions[15].equipmentSlots[0] == 9, "LuaHost map runtime should capture first equipment slot");
    BAHAMUT_REQUIRE(login.runtimeActions[15].equipmentSlots[1] == 11, "LuaHost map runtime should capture second equipment slot");
    BAHAMUT_REQUIRE(login.runtimeActions[15].equipmentSourceSlots.size() == 2, "LuaHost map runtime should capture equipment source slot count");
    BAHAMUT_REQUIRE(login.runtimeActions[15].equipmentSourceSlots[0] == 5, "LuaHost map runtime should capture first equipment source slot");
    BAHAMUT_REQUIRE(login.runtimeActions[15].equipmentSourceSlots[1] == 6, "LuaHost map runtime should capture second equipment source slot");
    BAHAMUT_REQUIRE(login.runtimeActions[16].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoPlayerMoveInZone, "LuaHost map runtime should capture WorldManager move-in-zone actions");
    BAHAMUT_REQUIRE(login.runtimeActions[16].actorId == 0x100, "LuaHost map runtime should capture WorldManager move actor");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[16].destinationPosition.x, 10.5), "LuaHost map runtime should capture WorldManager move x");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[16].destinationPosition.y, 20.25), "LuaHost map runtime should capture WorldManager move y");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[16].destinationPosition.z, -30.75), "LuaHost map runtime should capture WorldManager move z");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[16].destinationPosition.rotation, 1.25), "LuaHost map runtime should capture WorldManager move rotation");
    BAHAMUT_REQUIRE(login.runtimeActions[16].spawnType == 0, "LuaHost map runtime should capture WorldManager move spawn type");
    BAHAMUT_REQUIRE(login.runtimeActions[17].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoPlayerMoveInZone, "LuaHost map runtime should capture WorldManager entrance move actions");
    BAHAMUT_REQUIRE(login.runtimeActions[17].actorId == 0x100, "LuaHost map runtime should capture WorldManager entrance move actor");
    BAHAMUT_REQUIRE((login.runtimeActions[17].zoneEntranceId.has_value() && *login.runtimeActions[17].zoneEntranceId == 18), "LuaHost map runtime should capture WorldManager move entrance id");
    BAHAMUT_REQUIRE(login.runtimeActions[18].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange, "LuaHost map runtime should capture WorldManager zone-change actions");
    BAHAMUT_REQUIRE(login.runtimeActions[18].destinationZoneId == 24002, "LuaHost map runtime should capture WorldManager destination zone");
    BAHAMUT_REQUIRE(!login.runtimeActions[18].destinationPrivateArea.has_value(), "LuaHost map runtime should preserve nil WorldManager private area");
    BAHAMUT_REQUIRE(login.runtimeActions[18].destinationPrivateAreaType == 0, "LuaHost map runtime should capture WorldManager private area type");
    BAHAMUT_REQUIRE(login.runtimeActions[18].spawnType == 2, "LuaHost map runtime should capture WorldManager zone-change spawn type");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[18].destinationPosition.rotation, 1.5), "LuaHost map runtime should capture WorldManager zone-change rotation");
    BAHAMUT_REQUIRE(login.runtimeActions[19].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange, "LuaHost map runtime should capture WorldManager zone-change entrance actions");
    BAHAMUT_REQUIRE(login.runtimeActions[19].actorId == 0x100, "LuaHost map runtime should capture WorldManager zone entrance actor");
    BAHAMUT_REQUIRE((login.runtimeActions[19].zoneEntranceId.has_value() && *login.runtimeActions[19].zoneEntranceId == 8), "LuaHost map runtime should capture WorldManager zone entrance id");
    BAHAMUT_REQUIRE(login.runtimeActions[20].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent, "LuaHost map runtime should capture WorldManager content zone-change actions");
    BAHAMUT_REQUIRE(login.runtimeActions[20].actorId == 0x100, "LuaHost map runtime should capture WorldManager content actor");
    BAHAMUT_REQUIRE(!login.runtimeActions[20].hasContentAreaId, "LuaHost map runtime should preserve missing WorldManager content area");
    BAHAMUT_REQUIRE(login.runtimeActions[20].spawnType == 16, "LuaHost map runtime should capture WorldManager content spawn type");
    BAHAMUT_REQUIRE(login.runtimeActions[21].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerWarpToPrivateArea, "LuaHost map runtime should capture WorldManager warp-to-private-area actions");
    BAHAMUT_REQUIRE(login.runtimeActions[21].actorId == 0x100, "LuaHost map runtime should capture WarpToPrivateArea actor id");
    BAHAMUT_REQUIRE((login.runtimeActions[21].destinationPrivateArea.has_value() && *login.runtimeActions[21].destinationPrivateArea == "PrivateAreaMasterPast"), "LuaHost map runtime should capture WarpToPrivateArea private area name");
    BAHAMUT_REQUIRE(login.runtimeActions[21].destinationPrivateAreaType == 5, "LuaHost map runtime should capture WarpToPrivateArea private area type");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[21].destinationPosition.x, -33.7), "LuaHost map runtime should capture WarpToPrivateArea x");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[21].destinationPosition.y, 7.8), "LuaHost map runtime should capture WarpToPrivateArea y");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[21].destinationPosition.z, -1272.3), "LuaHost map runtime should capture WarpToPrivateArea z");
    BAHAMUT_REQUIRE(NearlyEqual(login.runtimeActions[21].destinationPosition.rotation, -0.8), "LuaHost map runtime should capture WarpToPrivateArea rotation");
    BAHAMUT_REQUIRE(login.runtimeActions[21].spawnType == 15, "LuaHost map runtime should default WarpToPrivateArea spawn type");
    BAHAMUT_REQUIRE(login.runtimeActions[21].hasDestinationPosition, "LuaHost map runtime should mark coordinate-bearing WarpToPrivateArea position set");
    BAHAMUT_REQUIRE(login.runtimeActions[22].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerWarpToPrivateArea, "LuaHost map runtime should capture bare WorldManager warp-to-private-area actions");
    BAHAMUT_REQUIRE(login.runtimeActions[22].actorId == 0x100, "LuaHost map runtime should capture bare WarpToPrivateArea actor id");
    BAHAMUT_REQUIRE((login.runtimeActions[22].destinationPrivateArea.has_value() && *login.runtimeActions[22].destinationPrivateArea == "PrivateAreaMasterPast"), "LuaHost map runtime should capture bare WarpToPrivateArea private area name");
    BAHAMUT_REQUIRE(login.runtimeActions[22].destinationPrivateAreaType == 7, "LuaHost map runtime should capture bare WarpToPrivateArea private area type");
    BAHAMUT_REQUIRE(login.runtimeActions[22].spawnType == 15, "LuaHost map runtime should default bare WarpToPrivateArea spawn type");
    BAHAMUT_REQUIRE(!login.runtimeActions[22].hasDestinationPosition, "LuaHost map runtime should leave bare WarpToPrivateArea position unset");
    BAHAMUT_REQUIRE(login.runtimeActions[23].kind == bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic, "LuaHost map runtime should capture actor quest graphic actions");
    BAHAMUT_REQUIRE(login.runtimeActions[23].actorId == bahamut::map::MakeNpcActorId(155, 1), "LuaHost map runtime should capture quest graphic actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[23].questGraphic == 0x2, "LuaHost map runtime should capture quest graphic icon");
    BAHAMUT_REQUIRE((login.runtimeActions[24].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment && !login.runtimeActions[24].hasSourceItem && login.runtimeActions[24].inventorySlot == 12), "LuaHost map runtime should capture unequip actions");
}

// The first character on a fresh install has database id 1; a synthetic
// handle sentinel on a low integer would shadow it and turn every player
// method nil during onBeginLogin, softlocking login.
TEST_CASE("Lua host runtime resolves the first database character as the player", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost                             host(ScriptsRoot());
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { 0xA0F00010, "DftFst", bahamut::map::StaticActorKind::Command },
        { 0xA0F055F7, "PlaceDrivenCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "first-character fixture static actor catalog should build");

    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { bahamut::map::MakeNpcActorId(155, 1),
          "Pfarahr",
          1000458,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        scriptActorEntries);

    bahamut::map::MapSession session = MakeSession();
    session.sessionId                = 1;
    session.character->id            = 1;

    const bahamut::map::MapLuaRuntimeStatus begin =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnBeginLogin,
            session,
            23001,
            "sea0Field01");
    const bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    const std::optional<double> beginPlayerNil =
        host.GetGlobalNumber("BEGIN_LOGIN_PLAYER_WAS_NIL");
    const std::optional<double> beginInitialTown =
        host.GetGlobalNumber("BEGIN_LOGIN_INITIAL_TOWN");
    const std::optional<double> loginWorldManagerActor =
        host.GetGlobalNumber("LOGIN_WORLD_MANAGER_ACTOR_ID");

    BAHAMUT_REQUIRE(begin.Succeeded(), "character id 1 should run onBeginLogin without a nil player method");
    BAHAMUT_REQUIRE((beginPlayerNil.has_value() && *beginPlayerNil == 0.0), "character id 1 should receive a resolvable player argument");
    BAHAMUT_REQUIRE((beginInitialTown.has_value() && *beginInitialTown == 2.0), "character id 1 should resolve getInitialTown through the player branch");
    BAHAMUT_REQUIRE(login.Succeeded(), "character id 1 should run onLogin");
    BAHAMUT_REQUIRE((loginWorldManagerActor.has_value() && *loginWorldManagerActor == 0xA0F00010), "getWorldManager must still resolve while a real character holds id 1");
}

TEST_CASE("Lua host runtime captures world manager operator actions", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost           host(WorldManagerActionsScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});

    runtime.SetPlayersInWorld({ { "Aldric", 0x100 }, { "Naoki", 0x200 } });
    bahamut::map::MapSession session = MakeSession();

    const bahamut::map::MapLuaRuntimeStatus status = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");
    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost operator action fixture should execute");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 4, "LuaHost operator action fixture should capture four actions");

    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerMovePlayerToActor, "LuaHost should capture movePlayerToActor");
    BAHAMUT_REQUIRE((status.runtimeActions[0].actorId == 0x100 && status.runtimeActions[0].targetActorId == 0x200), "LuaHost should preserve movePlayerToActor actor ids");
    BAHAMUT_REQUIRE((status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerRaise && status.runtimeActions[1].actorId == 0x200), "LuaHost should route parameterless raise to the named player");
    BAHAMUT_REQUIRE((status.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerSpawnAmbientMob && status.runtimeActions[2].battleNpcId == 123), "LuaHost should capture spawnAmbientMob identity");
    BAHAMUT_REQUIRE((status.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnAmbientMob && status.runtimeActions[3].battleNpcId == 123), "LuaHost should capture despawnAmbientMob identity");
}

TEST_CASE("Lua host runtime reads an item raise chance and never drops a malformed raise", "[map][raise][map-lua-runtime-login]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestLuaHostRuntimeRaiseChance");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "globals", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "raise chance fixture should create its script directory");
    {
        std::ofstream playerScript(scriptsRoot / "globals" / "player.lua");
        playerScript << R"LUA(
function onLogin(player)
    player:raise(0x200, 0.6)
    player:raise(0x200, 1)
    player:raise(0x200)
    player:raise()
    player:raise(0x200, 'high')
    player:raise(0x200, 0)
    player:raise(0x200, 1.5)
    player:raise(0x200, nil)
    player:raise(0x200, 0.6, 1)
    player:raise('someone')
    player:resetRecasts(0x200, 0.6)
end
)LUA";
    }
    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});
    bahamut::map::MapSession session = MakeSession();
    const auto               status  = runtime.CallPlayerHook(bahamut::map::MapLuaHookKind::OnLogin, session, 23001, "sea0Field01");
    BAHAMUT_REQUIRE(status.Succeeded(), "raise chance fixture should execute");
    // resetRecasts keeps its contract and still drops the malformed call.
    REQUIRE(status.runtimeActions.size() == 10U);
    for (const auto& action : status.runtimeActions)
    {
        CHECK(action.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerRaise);
    }
    CHECK(status.runtimeActions[0].actorId == 0x200U);
    CHECK(status.runtimeActions[0].raiseSuccessChance == 0.6);
    CHECK(status.runtimeActions[1].actorId == 0x200U);
    CHECK(status.runtimeActions[1].raiseSuccessChance == 1.0);
    CHECK(status.runtimeActions[2].actorId == 0x200U);
    CHECK(status.runtimeActions[2].raiseSuccessChance == 1.0);
    CHECK(status.runtimeActions[3].actorId == session.ActorId());
    CHECK(status.runtimeActions[3].raiseSuccessChance == 1.0);
    // Actor 0 is refused on apply, which also stops the item debit.
    for (std::size_t index = 4U; index < status.runtimeActions.size(); ++index)
    {
        CAPTURE(index);
        CHECK(status.runtimeActions[index].actorId == 0U);
    }
}

TEST_CASE("Lua host runtime reload script is a GM command only", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost           host(ReloadScriptScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});

    bahamut::map::MapSession                session = MakeSession();
    const bahamut::map::MapLuaRuntimeStatus status  = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");

    // The login hook calls reloadScript, then reloadGlobal. Only reloadGlobal
    // becomes an action, and it carries no command name.
    BAHAMUT_REQUIRE(status.Succeeded(), "a login hook calling reloadScript should still run");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 1, "reloadScript should produce no action outside a GM command");
    BAHAMUT_REQUIRE(
        (status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ReloadScriptFile &&
         status.runtimeActions[0].reloadScriptPath == "globals/player.lua" && status.runtimeActions[0].message.empty()),
        "reloadGlobal should keep its bare reload action");
}

TEST_CASE("Lua host runtime captures moderation world manager actions", "[map][map-lua-runtime-login]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestLuaHostRuntimeCapturesModerationWorldManagerActions");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "globals", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "LuaHost moderation action fixture should create its script directory");

    {
        std::ofstream playerScript(scriptsRoot / "globals" / "player.lua");
        playerScript << R"LUA(
function onLogin(player, target)
    local worldManager = getWorldManager()
    local namedTarget = worldManager:getPCInWorld("Naoki")
    worldManager:jailPlayer(namedTarget)
    worldManager:pardonPlayer(namedTarget)
    worldManager:setPlayerLevel(namedTarget, 42)
    worldManager:toggleImmortal(namedTarget)
    worldManager:toggleGmBadge(namedTarget)

    -- These calls must be discarded by the runtime action parsers.
    worldManager:jailPlayer(namedTarget, 1)
    worldManager:pardonPlayer(namedTarget, 1)
    worldManager:setPlayerLevel(namedTarget)
    worldManager:setPlayerLevel(namedTarget, 42, 1)
    worldManager:setPlayerLevel(namedTarget, -1)
    worldManager:setPlayerLevel(namedTarget, 65536)
    worldManager:toggleImmortal(namedTarget, 1)
    worldManager:toggleGmBadge(namedTarget, 1)
    worldManager:jailPlayer(0)
end
)LUA";
        BAHAMUT_REQUIRE(playerScript.good(), "LuaHost moderation action fixture should write its player script");
    }

    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});

    runtime.SetPlayersInWorld({ { "Aldric", 0x100 }, { "Naoki", 0x200 } });
    bahamut::map::MapSession session = MakeSession();

    const bahamut::map::MapLuaRuntimeStatus status = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost moderation action fixture should execute");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 5, "LuaHost moderation action fixture should discard invalid action calls");
    BAHAMUT_REQUIRE((status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer && status.runtimeActions[0].actorId == 0x200), "LuaHost should capture jailPlayer actor id");
    BAHAMUT_REQUIRE((status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerPardonPlayer && status.runtimeActions[1].actorId == 0x200), "LuaHost should capture pardonPlayer actor id");
    BAHAMUT_REQUIRE((status.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel && status.runtimeActions[2].actorId == 0x200 && status.runtimeActions[2].playerLevel == 42), "LuaHost should capture setPlayerLevel actor id and level");
    BAHAMUT_REQUIRE((status.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerToggleImmortal && status.runtimeActions[3].actorId == 0x200), "LuaHost should capture toggleImmortal actor id");
    BAHAMUT_REQUIRE((status.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerToggleGmBadge && status.runtimeActions[4].actorId == 0x200), "LuaHost should capture toggleGmBadge actor id");
    BAHAMUT_REQUIRE(!errorCode, "LuaHost moderation action fixture should clean up");
}

TEST_CASE("Lua host runtime world manager GetPCInWorld handles a hit and a miss", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost                             host(ScriptsRoot());
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { 0xA0F00010, "DftFst", bahamut::map::StaticActorKind::Command },
        { 0xA0F055F7, "PlaceDrivenCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "getPCInWorld static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors));

    runtime.SetPlayersInWorld({ { "Aldric", 0x100 }, { "Naoki", 0x200 } });

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> pcActorId =
        host.GetGlobalNumber("LOGIN_PC_IN_WORLD_ACTOR_ID");
    std::optional<double> missingPcNil =
        host.GetGlobalNumber("LOGIN_MISSING_PC_IN_WORLD_WAS_NIL");

    BAHAMUT_REQUIRE(login.Succeeded(), "getPCInWorld onLogin hook should succeed");
    BAHAMUT_REQUIRE((pcActorId.has_value() && *pcActorId == 0x200), "getPCInWorld should resolve a connected player by exact name");
    BAHAMUT_REQUIRE((missingPcNil.has_value() && *missingPcNil == 1.0), "getPCInWorld should return nil for an unknown player name");
}

TEST_CASE("Lua host runtime captures the MSQ surface", "[map][map-lua-runtime-login]")
{
    constexpr std::uint32_t kQuestActorId = 0xA0F00101;

    bahamut::lua::LuaHost           host(MsqSurfaceScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{
            { kQuestActorId, "Man0l1" } },
        {},
        {},
        std::vector<bahamut::map::MapLuaZoneEntry>{ { 133, 0 } });

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    const auto findAction = [&status](bahamut::map::MapLuaRuntimeActionKind kind)
    {
        return std::find_if(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [kind](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == kind;
            });
    };
    const auto publicWarp = findAction(
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerWarpToPublicArea);
    const auto aetheryteWarp = findAction(
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerWarpToAetheryte);
    const auto positionWarp = findAction(
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoPlayerMoveInZone);
    const auto director = findAction(
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector);
    const auto emote = findAction(
        bahamut::map::MapLuaRuntimeActionKind::PlayerDoEmote);
    const auto message = findAction(
        bahamut::map::MapLuaRuntimeActionKind::SendGameMessageDisplayIdSender);

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost MSQ surface fixture should succeed");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 6, "LuaHost MSQ surface fixture should capture six actions");
    BAHAMUT_REQUIRE(publicWarp != status.runtimeActions.end(), "LuaHost should capture warpToPublicArea");
    BAHAMUT_REQUIRE((publicWarp->actorId == 0x100 && publicWarp->spawnType == 15), "LuaHost should route public warp with private-area warp spawn type");
    BAHAMUT_REQUIRE((publicWarp->hasDestinationPosition && NearlyEqual(publicWarp->destinationPosition.x, -42.0)), "LuaHost should preserve public warp position");
    BAHAMUT_REQUIRE(aetheryteWarp != status.runtimeActions.end(), "LuaHost should capture numeric-actor warpToAetheryte");
    BAHAMUT_REQUIRE((aetheryteWarp->actorId == 0x100 && aetheryteWarp->aetheryteId == 1280001U && aetheryteWarp->returnRequest && !aetheryteWarp->innReturn), "LuaHost should preserve the numeric actor and normal Return selection");
    BAHAMUT_REQUIRE(positionWarp != status.runtimeActions.end(), "LuaHost should capture warpToPosition");
    BAHAMUT_REQUIRE(positionWarp->spawnType == bahamut::protocol::map::kSetActorPositionSpawnTypeWarpDuty, "LuaHost should route position warp through the same-zone packet path");
    BAHAMUT_REQUIRE(NearlyEqual(positionWarp->destinationPosition.rotation, 1.575), "LuaHost should preserve position warp rotation");
    BAHAMUT_REQUIRE(director != status.runtimeActions.end(), "LuaHost should expose getArea createDirector");
    BAHAMUT_REQUIRE(director->actorId == bahamut::map::MakeDirectorActorId(133, session.nextDirectorId), "LuaHost getArea should target the requested zone");
    BAHAMUT_REQUIRE(director->destinationZoneId == 133, "LuaHost getArea should retain the requested director zone");
    BAHAMUT_REQUIRE(director->directorPath == "AfterQuestWarpDirector", "LuaHost getArea should preserve the director path");
    BAHAMUT_REQUIRE(emote != status.runtimeActions.end(), "LuaHost doEmote should dispatch");
    BAHAMUT_REQUIRE((emote->targetActorId == 0x200 && emote->animationId == 7 && emote->descriptionId == 21001), "LuaHost doEmote should preserve arguments");
    BAHAMUT_REQUIRE(message != status.runtimeActions.end(), "LuaHost localized display-name message should dispatch");
    BAHAMUT_REQUIRE((message->textOwnerActorId == kQuestActorId && message->textId == 339 && message->log == 0x27 && message->senderDisplayNameId == 1000015), "LuaHost localized display-name message should alias the display-id shape");
}

TEST_CASE("Lua host runtime captures player event actions", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost                                   host(EventScriptsRoot());
    const std::uint32_t                                     scriptActorId      = bahamut::map::MakeNpcActorId(155, 1);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { scriptActorId, "Pfarahr" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        scriptActorEntries);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call event action fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 7, "LuaHost map runtime should reject numeric event names");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost map runtime should capture RunEventFunction action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].eventFunctionName == "playScene", "LuaHost map runtime should capture event function name");
    BAHAMUT_REQUIRE(login.runtimeActions[0].luaParams.size() == 6, "LuaHost map runtime should capture RunEventFunction params");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && login.runtimeActions[0].luaParams[0].numberValue == 17.0), "LuaHost map runtime should capture event function number param");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[1].type == bahamut::map::MapLuaRuntimeActionArgumentType::String && login.runtimeActions[0].luaParams[1].stringValue == "ok"), "LuaHost map runtime should capture event function string param");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[2].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && login.runtimeActions[0].luaParams[2].boolValue), "LuaHost map runtime should capture event function true param");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[3].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && !login.runtimeActions[0].luaParams[3].boolValue), "LuaHost map runtime should capture event function false param");
    BAHAMUT_REQUIRE(login.runtimeActions[0].luaParams[4].type == bahamut::map::MapLuaRuntimeActionArgumentType::Nil, "LuaHost map runtime should capture event function nil param");
    BAHAMUT_REQUIRE((login.runtimeActions[0].luaParams[5].type == bahamut::map::MapLuaRuntimeActionArgumentType::ActorId && login.runtimeActions[0].luaParams[5].actorId == scriptActorId), "LuaHost map runtime should capture event function actor param");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::KickEvent, "LuaHost map runtime should capture KickEvent action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].actorId == scriptActorId, "LuaHost map runtime should capture KickEvent actor");
    BAHAMUT_REQUIRE(login.runtimeActions[1].eventName == "noticeEvent", "LuaHost map runtime should capture KickEvent name");
    BAHAMUT_REQUIRE(login.runtimeActions[1].eventType == 5, "LuaHost map runtime should capture KickEvent type");
    BAHAMUT_REQUIRE((login.runtimeActions[1].luaParams.size() == 1 && login.runtimeActions[1].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && login.runtimeActions[1].luaParams[0].boolValue), "LuaHost map runtime should capture KickEvent params");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::KickEvent, "LuaHost map runtime should capture lower kickEvent action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == scriptActorId, "LuaHost map runtime should capture lower kickEvent actor");
    BAHAMUT_REQUIRE(login.runtimeActions[2].eventName == "noticeEventLower", "LuaHost map runtime should capture lower kickEvent name");
    BAHAMUT_REQUIRE(login.runtimeActions[2].eventType == 5, "LuaHost map runtime should capture lower kickEvent type");
    BAHAMUT_REQUIRE((login.runtimeActions[2].luaParams.size() == 1 && login.runtimeActions[2].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && !login.runtimeActions[2].luaParams[0].boolValue), "LuaHost map runtime should capture lower kickEvent params");
    BAHAMUT_REQUIRE(login.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerDisengage, "LuaHost map runtime should capture Disengage action");
    BAHAMUT_REQUIRE(login.runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost map runtime should capture EndEvent action");
    BAHAMUT_REQUIRE(login.runtimeActions[5].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost map runtime should capture lower endEvent action");
    BAHAMUT_REQUIRE((login.runtimeActions[6].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetHp && login.runtimeActions[6].hpValue == 55), "a one-argument player setHP should drain as PlayerSetHp, not ContentActorSetHp");
}

TEST_CASE("Lua host runtime runs a CallClientFunction event update with a double", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost       host(PreloadFixtureRoot());
    bahamut::lua::LuaHostStatus load = host.PreloadGlobalScript();
    BAHAMUT_REQUIRE(load.Succeeded(), "LuaHost event update double should load global script");

    const std::array<bahamut::lua::LuaCallbackArgument, 1> startArguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", 0x1234) },
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("runEventFunction") })
    };
    const sol::function              flow = sol::state_view(host.RawState())["runClientFunctionFlow"];
    bahamut::lua::LuaCoroutineResult wait =
        host.StartCoroutineAndReadArgumentTable(
            flow,
            startArguments,
            0,
            {});

    const std::vector<std::uint8_t> luaTail = {
        0x00, 0x00, 0x00, 0x00, 0x02, 0x02, 'd', 'o', 'n', 'e', 0x00, 0x0F
    };
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x1234, 0x1234, 0x410, 0x510, 0x610, 3, luaTail);
    bahamut::protocol::map::EventUpdatePacketParseResult parsed =
        eventUpdate.has_value()
            ? bahamut::protocol::map::ParseEventUpdatePacket(*eventUpdate)
            : bahamut::protocol::map::EventUpdatePacketParseResult{};
    bahamut::map::MapLuaRuntimeParamDecodeResult decoded =
        parsed.Succeeded()
            ? bahamut::map::DecodeLuaParams(parsed.packet->encodedLuaParams)
            : bahamut::map::MapLuaRuntimeParamDecodeResult{};
    std::vector<bahamut::lua::LuaCallbackArgument> resumeArguments =
        ToLuaCallbackArguments(decoded.arguments);
    bahamut::lua::LuaCoroutineResult resumed =
        host.ResumeCoroutine(wait.coroutineId, resumeArguments);

    BAHAMUT_REQUIRE(wait.Succeeded(), "LuaHost event update double should start coroutine");
    BAHAMUT_REQUIRE(wait.waitReason == bahamut::lua::LuaWaitReason::Event, "LuaHost event update double should pause on _WAIT_EVENT");
    BAHAMUT_REQUIRE(wait.recordedCalls.size() == 1, "LuaHost event update double should capture initial RunEventFunction");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments.size() == 3 && wait.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::String && wait.recordedCalls[0].arguments[0].stringValue == "openChoice"), "LuaHost event update double should preserve initial client function");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "LuaHost event update double should parse EventUpdatePacket");
    BAHAMUT_REQUIRE(decoded.Succeeded(), "LuaHost event update double should decode Lua params");
    BAHAMUT_REQUIRE(resumed.Succeeded(), "LuaHost event update double should resume coroutine");
    BAHAMUT_REQUIRE(resumed.completed, "LuaHost event update double should complete after packet results");
    BAHAMUT_REQUIRE(resumed.recordedCalls.size() == 1, "LuaHost event update double should capture continuation RunEventFunction");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments.size() == 3 && resumed.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::String && resumed.recordedCalls[0].arguments[0].stringValue == "afterChoice"), "LuaHost event update double should preserve continuation function");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && resumed.recordedCalls[0].arguments[1].numberValue == 2.0), "LuaHost event update double should pass packet number result");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[2].type == bahamut::lua::LuaCallbackArgumentType::String && resumed.recordedCalls[0].arguments[2].stringValue == "done"), "LuaHost event update double should pass packet string result");
}

TEST_CASE("Lua host runtime runs a CallClientFunction event update with composite params", "[map][map-lua-runtime-login]")
{
    bahamut::lua::LuaHost       host(PreloadFixtureRoot());
    bahamut::lua::LuaHostStatus load = host.PreloadGlobalScript();
    BAHAMUT_REQUIRE(load.Succeeded(), "LuaHost composite event update should load global script");

    const std::array<bahamut::lua::LuaCallbackArgument, 1> startArguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", 0x1234) },
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("runEventFunction") })
    };
    const sol::function              flow = sol::state_view(host.RawState())["runCompositeEventResultFlow"];
    bahamut::lua::LuaCoroutineResult wait =
        host.StartCoroutineAndReadArgumentTable(
            flow,
            startArguments,
            0,
            {});

    const std::vector<std::uint8_t> luaTail = {
        0x08,
        0x44,
        0xD0,
        0x00,
        0x02,
        0x01,
        0x23,
        0x02,
        0x02,
        0x04,
        0x56,
        0x0D,
        0x0D,
        0x09,
        0x00,
        0x00,
        0x00,
        0x00,
        0x01,
        0x02,
        0x03,
        0x04,
        0x00,
        0x00,
        0x00,
        0x00,
        0x05,
        0x06,
        0x07,
        0x08,
        0x1B,
        0x34,
        0x12,
        0x0F
    };
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x1234, 0x1234, 0x410, 0x510, 0x610, 3, luaTail);
    bahamut::protocol::map::EventUpdatePacketParseResult parsed =
        eventUpdate.has_value()
            ? bahamut::protocol::map::ParseEventUpdatePacket(*eventUpdate)
            : bahamut::protocol::map::EventUpdatePacketParseResult{};
    bahamut::map::MapLuaRuntimeParamDecodeResult decoded =
        parsed.Succeeded()
            ? bahamut::map::DecodeLuaParams(parsed.packet->encodedLuaParams)
            : bahamut::map::MapLuaRuntimeParamDecodeResult{};
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          resumeSession = MakeSession();
    bahamut::map::MapLuaRuntimeStatus resumed =
        runtime.ResumeEventCoroutine(resumeSession, 23001, "sea0Field01", wait.coroutineId, decoded.arguments);

    BAHAMUT_REQUIRE(wait.Succeeded(), "LuaHost composite event update should start coroutine");
    BAHAMUT_REQUIRE(wait.waitReason == bahamut::lua::LuaWaitReason::Event, "LuaHost composite event update should pause on _WAIT_EVENT");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "LuaHost composite event update should parse EventUpdatePacket");
    BAHAMUT_REQUIRE(decoded.Succeeded(), "LuaHost composite event update should decode Lua params");
    BAHAMUT_REQUIRE(decoded.arguments.size() == 4, "LuaHost composite event update should preserve Type8 synthetic nil");
    BAHAMUT_REQUIRE(resumed.Succeeded(), "LuaHost composite event update should resume coroutine");
    BAHAMUT_REQUIRE(resumed.executed, "LuaHost composite event update should complete after packet results");
    BAHAMUT_REQUIRE((resumed.returnValues.size() == 1 && resumed.returnValues[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && resumed.returnValues[0].numberValue == 0x1234), "LuaHost composite event update should return short value");
    BAHAMUT_REQUIRE(resumed.runtimeActions.size() == 1, "LuaHost composite event update should capture continuation RunEventFunction");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost composite event update should map continuation to RunEventFunction");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].eventFunctionName == "afterComposite", "LuaHost composite event update should preserve continuation function");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams.size() == 11, "LuaHost composite event update should pass composite fields");
    BAHAMUT_REQUIRE((resumed.runtimeActions[0].luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && resumed.runtimeActions[0].luaParams[0].numberValue == 0x44D00002), "LuaHost composite event update should pass offer actor id");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[1].numberValue == 0x0123, "LuaHost composite event update should pass offer slot");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[2].numberValue == 0x02, "LuaHost composite event update should pass offer package");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[3].numberValue == 0x02, "LuaHost composite event update should pass offer count");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[4].numberValue == 0x0456, "LuaHost composite event update should pass seek slot");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[5].numberValue == 0x0D, "LuaHost composite event update should pass seek package");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[6].numberValue == 0x0D, "LuaHost composite event update should pass list length");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[7].type == bahamut::map::MapLuaRuntimeActionArgumentType::Nil, "LuaHost composite event update should pass Type8 nil spacer");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[8].numberValue == 0x01020304, "LuaHost composite event update should pass Type9 item1");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[9].numberValue == 0x05060708, "LuaHost composite event update should pass Type9 item2");
    BAHAMUT_REQUIRE(resumed.runtimeActions[0].luaParams[10].numberValue == 0x1234, "LuaHost composite event update should pass short value");
}

TEST_CASE("Lua starting archer uses the projected arrow stack", "[map][lua][starter][map-lua-runtime-login]")
{
    using namespace bahamut::map;
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    LuaHostMapRuntime     runtime(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{});
    MapSession            session           = MakeSession();
    session.character->playTime             = 0;
    session.character->tribe                = 1;
    session.character->guardian             = 1;
    session.character->parameters.mainSkill = bahamut::ClassId::Arc;
    session.character->itemPackages.clear();
    session.character->itemPackages.push_back({ kCharacterItemPackageNormal, {} });
    const MapLuaRuntimeStatus fresh = runtime.CallPlayerHook(
        MapLuaHookKind::OnBeginLogin, session, 23001, "sea0Field01");
    REQUIRE(fresh.Succeeded());
    std::size_t arrowGrants = 0;
    bool        linkedPack  = false;
    for (const MapLuaRuntimeAction& action : fresh.runtimeActions)
    {
        if (action.kind == MapLuaRuntimeActionKind::ItemPackageAddItems &&
            std::find(action.batchItemIds.begin(), action.batchItemIds.end(), 3920016U) != action.batchItemIds.end())
        {
            ++arrowGrants;
            CHECK(action.batchItemIds == std::vector<std::uint32_t>{ 4070001, 8030601, 8050622, 8080601, 8090307, 3920016 });
            CHECK(action.batchQuantities == std::vector<std::uint32_t>{ 1, 1, 1, 1, 1, 999 });
        }
        if (action.kind == MapLuaRuntimeActionKind::EquipmentSet &&
            action.equipmentSlots == std::vector<std::uint16_t>{ 0, 10, 12, 14, 15, 5 })
        {
            linkedPack = true;
            CHECK(action.sourceItemPackageId == kCharacterItemPackageNormal);
            CHECK(action.equipmentSourceSlots == std::vector<std::uint16_t>{ 0, 1, 2, 3, 4, 5 });
        }
    }
    CHECK(arrowGrants == 1);
    CHECK(linkedPack);

    session.character->itemPackages[0].items.push_back({ 5001, 3920016, 17, 1, std::nullopt, std::nullopt });
    const MapLuaRuntimeStatus retry = runtime.CallPlayerHook(
        MapLuaHookKind::OnBeginLogin, session, 23001, "sea0Field01");
    REQUIRE(retry.Succeeded());
    linkedPack = false;
    for (const MapLuaRuntimeAction& action : retry.runtimeActions)
    {
        if (action.kind == MapLuaRuntimeActionKind::ItemPackageAddItems)
        {
            CHECK(std::find(action.batchItemIds.begin(), action.batchItemIds.end(), 3920016U) ==
                  action.batchItemIds.end());
        }
        if (action.kind == MapLuaRuntimeActionKind::EquipmentSet &&
            action.equipmentSlots == std::vector<std::uint16_t>{ 5 })
        {
            linkedPack = true;
            CHECK(action.equipmentSourceSlots == std::vector<std::uint16_t>{ 0 });
        }
    }
    CHECK(linkedPack);
    session.character->activeEquipment.entries.push_back({ 5, 5001, 3920016, 0 });
    const MapLuaRuntimeStatus selected = runtime.CallPlayerHook(
        MapLuaHookKind::OnBeginLogin, session, 23001, "sea0Field01");
    REQUIRE(selected.Succeeded());
    for (const MapLuaRuntimeAction& action : selected.runtimeActions)
    {
        CHECK((action.kind != MapLuaRuntimeActionKind::EquipmentSet ||
               action.equipmentSlots != std::vector<std::uint16_t>{ 5 }));
    }
    session.character->itemPackages[0].items = {
        { 6000, 4070001, 1, 1, std::nullopt, std::nullopt }, { 6001, 8030601, 1, 1, std::nullopt, std::nullopt }, { 6002, 8050622, 1, 1, std::nullopt, std::nullopt }, { 6003, 8080601, 1, 1, std::nullopt, std::nullopt }, { 6004, 8090307, 1, 1, std::nullopt, std::nullopt }, { 6005, 8040001, 1, 1, std::nullopt, std::nullopt }, { 6006, 8060001, 1, 1, std::nullopt, std::nullopt }, { 6007, 9050081, 1, 1, std::nullopt, std::nullopt }
    };
    session.character->activeEquipment.entries = {
        { 0, 6000, 4070001, 0 }, { 10, 6001, 8030601, 1 }, { 12, 6002, 8050622, 2 }, { 14, 6003, 8080601, 3 }, { 15, 6004, 8090307, 4 }, { 9, 6005, 8040001, 5 }, { 11, 6006, 8060001, 6 }, { 21, 6007, 9050081, 7 }
    };
    const MapLuaRuntimeStatus completedAtZeroPlaytime = runtime.CallPlayerHook(
        MapLuaHookKind::OnBeginLogin, session, 23001, "sea0Field01");
    REQUIRE(completedAtZeroPlaytime.Succeeded());
    for (const MapLuaRuntimeAction& action : completedAtZeroPlaytime.runtimeActions)
    {
        CHECK(action.kind != MapLuaRuntimeActionKind::ItemPackageAddItems);
        CHECK(action.kind != MapLuaRuntimeActionKind::EquipmentSet);
    }
    session.character->playTime = 900;
    session.character->itemPackages[0].items.clear();
    session.character->activeEquipment.entries.clear();
    const MapLuaRuntimeStatus depleted = runtime.CallPlayerHook(
        MapLuaHookKind::OnBeginLogin, session, 23001, "sea0Field01");
    REQUIRE(depleted.Succeeded());
    for (const MapLuaRuntimeAction& action : depleted.runtimeActions)
    {
        CHECK(action.kind != MapLuaRuntimeActionKind::ItemPackageAddItems);
        CHECK(action.kind != MapLuaRuntimeActionKind::EquipmentSet);
    }
}
