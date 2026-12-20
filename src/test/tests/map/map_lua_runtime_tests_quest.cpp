#include "harness/require.h"
#include "harness/test_application.h"
#include "harness/test_player.h"
#include "map_lua_runtime_tests_common.h"

#include <sol/sol.hpp>

using namespace bahamut::test::map_lua_runtime;

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::filesystem::path QuestScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_quests";
}

static std::filesystem::path AddQuestScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_add_quest";
}

static std::filesystem::path CompleteQuestScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_complete_quest";
}

static std::filesystem::path AbandonQuestScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_abandon_quest";
}

static std::filesystem::path QuestHookScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_quest_scripts";
}

static std::filesystem::path Etc3g0QuestScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_quest_etc3g0";
}

static std::filesystem::path QuestHandleFlagScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_quest_handle_flags";
}

static std::filesystem::path AddExpScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_add_exp";
}

static std::filesystem::path PlayerVarScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_vars";
}

static std::filesystem::path GraphicScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_graphic";
}

static std::filesystem::path ResetMusicScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_reset_music";
}

static std::filesystem::path StarterQuestScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_starter_quest";
}

// Counter CharVars are read back through the session's var list in several
// specs below; centralize the lookup instead of repeating find_if.
static std::optional<std::int32_t> FindSessionCharVarValue(
    const bahamut::map::MapSession& session,
    const std::string&              name)
{
    if (!session.character.has_value())
    {
        return std::nullopt;
    }
    for (const bahamut::map::CharacterVar& var : session.character->vars)
    {
        if (var.name == name)
        {
            return var.value;
        }
    }
    return std::nullopt;
}

static bahamut::map::MapSession MakeQuestSession()
{
    bahamut::map::MapSession session = MakeSession();
    session.character->scenarioQuests.clear();
    session.character->scenarioQuests.push_back(
        { 2, 110001, "{}", (1U << 3) | (1U << 4), 5 });
    session.character->completedQuests.push_back(110001);
    return session;
}

static bahamut::map::MapSession MakeQuestHookSession()
{
    bahamut::map::MapSession session = MakeSession();
    session.character->scenarioQuests.clear();
    session.character->scenarioQuests.push_back(
        { 2, 120005, "{}", 1U << 3, 4 });
    return session;
}

static bahamut::map::MapSession MakeEtc3g0ContinuationSession()
{
    bahamut::map::MapSession session = MakeSession();
    session.zoneId                   = 23001;
    session.character->currentZoneId = 23001;
    session.character->scenarioQuests.clear();
    session.character->scenarioQuests.push_back(
        { 2, 120003, "{}", (1U << 0) | (1U << 1) | (1U << 2) | (1U << 8), 0 });
    return session;
}

static bahamut::map::MapSession MakeEtc3g0CompleteChecklistSession()
{
    bahamut::map::MapSession session = MakeEtc3g0ContinuationSession();
    session.character->scenarioQuests[0].questFlags |= (1U << 4);
    return session;
}

static bahamut::map::MapSession MakeHandleFlagSession()
{
    bahamut::map::MapSession session = MakeSession();
    session.character->scenarioQuests.clear();
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 1;
    quest.questId      = 120009;
    quest.questData    = "{}";
    quest.questFlags   = 0;
    quest.currentPhase = 0;
    session.character->scenarioQuests.push_back(std::move(quest));
    return session;
}

TEST_CASE("Lua host runtime captures quest actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(QuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0l0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime quest static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          session = MakeQuestSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> questByIdActorId =
        host.GetGlobalNumber("QUEST_BY_ID_ACTOR_ID");
    std::optional<double> questByIdPhase =
        host.GetGlobalNumber("QUEST_BY_ID_PHASE");
    std::optional<double> questByIdFlag3 =
        host.GetGlobalNumber("QUEST_BY_ID_FLAG_3");
    std::optional<double> questByIdFlag31 =
        host.GetGlobalNumber("QUEST_BY_ID_FLAG_31");
    std::optional<double> questByNameActorId =
        host.GetGlobalNumber("QUEST_BY_NAME_ACTOR_ID");
    std::optional<double> missingWasNil =
        host.GetGlobalNumber("QUEST_MISSING_WAS_NIL");
    std::optional<double> hasByName =
        host.GetGlobalNumber("QUEST_HAS_BY_NAME");
    std::optional<double> otherCaseWasNil =
        host.GetGlobalNumber("QUEST_BY_OTHER_CASE_WAS_NIL");
    std::optional<double> hasOtherCase =
        host.GetGlobalNumber("QUEST_HAS_OTHER_CASE");
    std::optional<double> hasMissing =
        host.GetGlobalNumber("QUEST_HAS_MISSING");
    std::optional<double> completedKnown =
        host.GetGlobalNumber("QUEST_COMPLETED_KNOWN");
    std::optional<double> completedUnknown =
        host.GetGlobalNumber("QUEST_COMPLETED_UNKNOWN");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call quest fixture");
    BAHAMUT_REQUIRE((questByIdActorId.has_value() && *questByIdActorId == static_cast<double>(questActorId)), "LuaHost map runtime should expose quest by id actor id");
    BAHAMUT_REQUIRE((questByIdPhase.has_value() && *questByIdPhase == 5.0), "LuaHost map runtime should expose quest phase");
    BAHAMUT_REQUIRE((questByIdFlag3.has_value() && *questByIdFlag3 == 1.0), "LuaHost map runtime should expose true quest flag");
    BAHAMUT_REQUIRE((questByIdFlag31.has_value() && *questByIdFlag31 == 0.0), "LuaHost map runtime should expose missing quest flags as false");
    BAHAMUT_REQUIRE((questByNameActorId.has_value() && *questByNameActorId == static_cast<double>(questActorId)), "LuaHost map runtime should resolve quest by exact name");
    BAHAMUT_REQUIRE((missingWasNil.has_value() && *missingWasNil == 1.0), "LuaHost map runtime should return nil for missing quest");
    BAHAMUT_REQUIRE((hasByName.has_value() && *hasByName == 1.0), "LuaHost map runtime should resolve hasQuest by name");
    BAHAMUT_REQUIRE((otherCaseWasNil.has_value() && *otherCaseWasNil == 1.0), "LuaHost map runtime should not match a quest name in another case");
    BAHAMUT_REQUIRE((hasOtherCase.has_value() && *hasOtherCase == 0.0), "LuaHost map runtime should not match hasQuest in another case");
    BAHAMUT_REQUIRE((hasMissing.has_value() && *hasMissing == 0.0), "LuaHost map runtime should return false for missing hasQuest");
    BAHAMUT_REQUIRE((completedKnown.has_value() && *completedKnown == 1.0), "LuaHost map runtime should resolve hasCompletedQuest for a seeded completed quest");
    BAHAMUT_REQUIRE((completedUnknown.has_value() && *completedUnknown == 0.0), "LuaHost map runtime should return false for hasCompletedQuest on an unknown quest");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 3, "LuaHost map runtime should capture quest operation actions");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag, "LuaHost map runtime should capture quest setQuestFlag true action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == questActorId, "LuaHost map runtime should capture setQuestFlag actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questActorName == "Man0l0", "LuaHost map runtime should capture setQuestFlag actor name");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questFlagIndex == 3, "LuaHost map runtime should capture setQuestFlag bit index");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questFlagValue, "LuaHost map runtime should capture setQuestFlag true value");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag, "LuaHost map runtime should capture quest setQuestFlag false action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questFlagIndex == 4, "LuaHost map runtime should capture false setQuestFlag bit index");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questActorName == "Man0l0", "LuaHost map runtime should capture false setQuestFlag actor name");
    BAHAMUT_REQUIRE(!login.runtimeActions[1].questFlagValue, "LuaHost map runtime should capture setQuestFlag false value");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase, "LuaHost map runtime should capture quest nextPhase action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == questActorId, "LuaHost map runtime should capture nextPhase actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].questPhase == 12, "LuaHost map runtime should capture nextPhase phase");
}

TEST_CASE("Lua host runtime captures quest clear actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(QuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0l0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime quest-clear static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          session = MakeQuestSession();
    bahamut::map::MapLuaRuntimeStatus beginLogin =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnBeginLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(beginLogin.Succeeded(), "LuaHost map runtime should call the quest-clear fixture");
    BAHAMUT_REQUIRE(beginLogin.runtimeActions.size() == 2, "getQuest clearQuestData + clearQuestFlags should each record a saved action");
    BAHAMUT_REQUIRE(beginLogin.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::QuestClearData, "getQuest clearQuestData should record a QuestClearData action");
    BAHAMUT_REQUIRE(beginLogin.runtimeActions[0].actorId == questActorId, "QuestClearData should carry the quest actor id");
    BAHAMUT_REQUIRE(beginLogin.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::QuestClearFlags, "getQuest clearQuestFlags should record a QuestClearFlags action");
    BAHAMUT_REQUIRE(beginLogin.runtimeActions[1].actorId == questActorId, "QuestClearFlags should carry the quest actor id");
}

TEST_CASE("Lua host runtime captures add quest actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(AddQuestScriptsRoot());
    const std::uint32_t   man0g0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::uint32_t etc5g0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    const std::uint32_t man0l0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::uint32_t someNpcActorId =
        bahamut::map::kStaticActorIdBase | 0x00099001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { man0g0ActorId, "Man0g0", bahamut::map::StaticActorKind::Quest },
        { etc5g0ActorId, "Etc5g0", bahamut::map::StaticActorKind::Quest },
        { man0l0ActorId, "Man0l0", bahamut::map::StaticActorKind::Quest },
        { someNpcActorId, "SomeNpc", bahamut::map::StaticActorKind::Unknown }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime addQuest static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    // The non-quest static actor must not produce a quest action.
    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call addQuest fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 3, "LuaHost map runtime should capture valid addQuest calls");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest, "LuaHost map runtime should capture numeric addQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == man0g0ActorId, "LuaHost map runtime should capture numeric addQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questId == 110005, "LuaHost map runtime should capture numeric addQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questActorName == "Man0g0", "LuaHost map runtime should capture numeric addQuest actor name");
    BAHAMUT_REQUIRE(!login.runtimeActions[0].questSilent, "LuaHost map runtime should default numeric addQuest to non-silent");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest, "LuaHost map runtime should capture named addQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].actorId == etc5g0ActorId, "LuaHost map runtime should capture named addQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questId == 120005, "LuaHost map runtime should capture named addQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questActorName == "Etc5g0", "LuaHost map runtime should capture named addQuest actor name");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questSilent, "LuaHost map runtime should capture addQuest isSilent");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest, "LuaHost map runtime should capture object-form addQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == man0l0ActorId, "LuaHost map runtime should capture object-form addQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].questId == 110001, "LuaHost map runtime should capture object-form addQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].questActorName == "Man0l0", "LuaHost map runtime should capture object-form addQuest actor name");
    BAHAMUT_REQUIRE(!login.runtimeActions[2].questSilent, "LuaHost map runtime should default object-form addQuest to non-silent");
}

TEST_CASE("Lua host runtime captures complete quest actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(CompleteQuestScriptsRoot());
    const std::uint32_t   man0g0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::uint32_t etc5g0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    const std::uint32_t man0l0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::uint32_t someNpcActorId =
        bahamut::map::kStaticActorIdBase | 0x00099001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { man0g0ActorId, "Man0g0", bahamut::map::StaticActorKind::Quest },
        { etc5g0ActorId, "Etc5g0", bahamut::map::StaticActorKind::Quest },
        { man0l0ActorId, "Man0l0", bahamut::map::StaticActorKind::Quest },
        { someNpcActorId, "SomeNpc", bahamut::map::StaticActorKind::Unknown }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime completeQuest static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    // The non-quest static actor must not produce a quest action.
    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call completeQuest fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 3, "LuaHost map runtime should capture valid completeQuest calls");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest, "LuaHost map runtime should capture named completeQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == etc5g0ActorId, "LuaHost map runtime should capture named completeQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questId == 120005, "LuaHost map runtime should capture named completeQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questActorName == "Etc5g0", "LuaHost map runtime should capture named completeQuest actor name");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest, "LuaHost map runtime should capture numeric completeQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].actorId == man0g0ActorId, "LuaHost map runtime should capture numeric completeQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questId == 110005, "LuaHost map runtime should capture numeric completeQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questActorName == "Man0g0", "LuaHost map runtime should capture numeric completeQuest actor name");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest, "LuaHost map runtime should capture object-form completeQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == man0l0ActorId, "LuaHost map runtime should capture object-form completeQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].questId == 110001, "LuaHost map runtime should capture object-form completeQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].questActorName == "Man0l0", "LuaHost map runtime should capture object-form completeQuest actor name");
}

TEST_CASE("Lua host runtime captures abandon quest actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(AbandonQuestScriptsRoot());
    const std::uint32_t   man0g0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::uint32_t etc5g0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    const std::uint32_t man0l0ActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::uint32_t someNpcActorId =
        bahamut::map::kStaticActorIdBase | 0x00099001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { man0g0ActorId, "Man0g0", bahamut::map::StaticActorKind::Quest },
        { etc5g0ActorId, "Etc5g0", bahamut::map::StaticActorKind::Quest },
        { man0l0ActorId, "Man0l0", bahamut::map::StaticActorKind::Quest },
        { someNpcActorId, "SomeNpc", bahamut::map::StaticActorKind::Unknown }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime abandonQuest static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    // The non-quest static actor must not produce a quest action.
    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call abandonQuest fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 3, "LuaHost map runtime should capture valid abandonQuest calls");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAbandonQuest, "LuaHost map runtime should capture named abandonQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].actorId == etc5g0ActorId, "LuaHost map runtime should capture named abandonQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questId == 120005, "LuaHost map runtime should capture named abandonQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].questActorName == "Etc5g0", "LuaHost map runtime should capture named abandonQuest actor name");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAbandonQuest, "LuaHost map runtime should capture numeric abandonQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[1].actorId == man0g0ActorId, "LuaHost map runtime should capture numeric abandonQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questId == 110005, "LuaHost map runtime should capture numeric abandonQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].questActorName == "Man0g0", "LuaHost map runtime should capture numeric abandonQuest actor name");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAbandonQuest, "LuaHost map runtime should capture object-form abandonQuest action");
    BAHAMUT_REQUIRE(login.runtimeActions[2].actorId == man0l0ActorId, "LuaHost map runtime should capture object-form abandonQuest actor id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].questId == 110001, "LuaHost map runtime should capture object-form abandonQuest quest id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].questActorName == "Man0l0", "LuaHost map runtime should capture object-form abandonQuest actor name");
}

TEST_CASE("Lua host runtime calls quest hook", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(QuestHookScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Etc5g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime quest hook static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          questSession = MakeQuestHookSession();
    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            questSession,
            23001,
            "sea0Field01",
            120005,
            "canCompleteQuest");

    std::optional<double> playerNil =
        host.GetGlobalNumber("QUEST_HOOK_PLAYER_WAS_NIL");
    std::optional<double> questActor =
        host.GetGlobalNumber("QUEST_HOOK_ACTOR_ID");
    std::optional<double> questId =
        host.GetGlobalNumber("QUEST_HOOK_QUEST_ID");
    std::optional<double> phase =
        host.GetGlobalNumber("QUEST_HOOK_PHASE");
    std::optional<double> flag3 =
        host.GetGlobalNumber("QUEST_HOOK_FLAG_3");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call quest hook fixture");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark quest hook executed");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Quest, "LuaHost map runtime should report quest hook kind");
    BAHAMUT_REQUIRE(status.functionName == "canCompleteQuest", "LuaHost map runtime should report quest hook function");
    BAHAMUT_REQUIRE((status.returnValues.size() == 1 && status.returnValues[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && status.returnValues[0].boolValue), "LuaHost map runtime should capture true quest completion return");
    BAHAMUT_REQUIRE((playerNil.has_value() && *playerNil == 0.0), "LuaHost map runtime should pass player to quest hook");
    BAHAMUT_REQUIRE((questActor.has_value() && *questActor == static_cast<double>(questActorId)), "LuaHost map runtime should pass quest actor id");
    BAHAMUT_REQUIRE((questId.has_value() && *questId == 120005.0), "LuaHost map runtime should pass quest id");
    BAHAMUT_REQUIRE((phase.has_value() && *phase == 4.0), "LuaHost map runtime should pass active quest phase");
    BAHAMUT_REQUIRE((flag3.has_value() && *flag3 == 1.0), "LuaHost map runtime should pass active quest flags");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 2, "LuaHost map runtime should capture quest hook operations");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag, "LuaHost map runtime should capture quest hook setQuestFlag");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == questActorId, "LuaHost map runtime should capture quest hook setQuestFlag actor id");
    BAHAMUT_REQUIRE(status.runtimeActions[0].questActorName == "Etc5g0", "LuaHost map runtime should capture quest hook setQuestFlag actor name");
    BAHAMUT_REQUIRE(status.runtimeActions[0].questFlagIndex == 4, "LuaHost map runtime should capture quest hook setQuestFlag bit");
    BAHAMUT_REQUIRE(status.runtimeActions[0].questFlagValue, "LuaHost map runtime should capture quest hook setQuestFlag value");
    BAHAMUT_REQUIRE(status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase, "LuaHost map runtime should capture quest hook nextPhase");
    BAHAMUT_REQUIRE(status.runtimeActions[1].actorId == questActorId, "LuaHost map runtime should capture quest hook nextPhase actor id");
    BAHAMUT_REQUIRE(status.runtimeActions[1].questPhase == 7, "LuaHost map runtime should capture quest hook nextPhase value");
    BAHAMUT_REQUIRE(status.runtimeActions[1].questActorName == "Etc5g0", "LuaHost map runtime should capture quest hook nextPhase actor name");
}

TEST_CASE("Lua host runtime primes the Gridania opener ENPCs", "[map][map-lua-runtime-quest]")
{
    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0" }
    };

    constexpr std::uint32_t kZoneId          = 155;
    constexpr std::uint32_t kPrivateAreaType = 1;
    const std::uint32_t     farrimondActorId = bahamut::map::MakeNpcActorId(kZoneId, 1);
    const std::uint32_t     ceciliaActorId   = bahamut::map::MakeNpcActorId(kZoneId, 2);
    const std::uint32_t     swethynaActorId  = bahamut::map::MakeNpcActorId(kZoneId, 3);
    const std::uint32_t     tkebbeActorId    = bahamut::map::MakeNpcActorId(kZoneId, 4);
    const std::uint32_t     lonsyggActorId   = bahamut::map::MakeNpcActorId(kZoneId, 5);
    const std::uint32_t     guildPushActorId = bahamut::map::MakeNpcActorId(kZoneId, 6);
    const std::uint32_t     blocker1ActorId  = bahamut::map::MakeNpcActorId(kZoneId, 7);

    const auto makeScriptActor =
        [](std::uint32_t actorId, std::string_view uniqueId, std::uint32_t actorClassId)
    {
        bahamut::map::MapLuaStaticActorEntry entry;
        entry.actorId          = actorId;
        entry.actorName        = std::string(uniqueId);
        entry.actorClassId     = actorClassId;
        entry.privateAreaName  = "PrivateAreaMasterPast";
        entry.privateAreaLevel = kPrivateAreaType;
        return entry;
    };
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        makeScriptActor(farrimondActorId, "Farrimond", 1000017),
        makeScriptActor(ceciliaActorId, "Cecilia", 1000683),
        makeScriptActor(swethynaActorId, "Swethyna", 1000680),
        makeScriptActor(tkebbeActorId, "Tkebbe", 1000876),
        makeScriptActor(lonsyggActorId, "Lonsygg", 1000951),
        makeScriptActor(guildPushActorId, "Gridania_Opening_Exit", 1099046),
        makeScriptActor(blocker1ActorId, "Gridania_Blocker1", 1099047),
    };

    bahamut::map::MapSession session          = MakeSession();
    session.zoneId                            = kZoneId;
    session.zoneInComplete                    = true;
    session.character->currentPrivateArea     = "PrivateAreaMasterPast";
    session.character->currentPrivateAreaType = kPrivateAreaType;
    session.character->scenarioQuests.clear();
    session.character->scenarioQuests.push_back({ 0, 110005, "{}", 0, 10 });
    bahamut::map::HydrateActiveQuestsFromCharacter(session);

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host, staticActorEntries, scriptActorEntries);

    bahamut::map::MapLuaRuntimeStatus status = runtime.CallQuestHookById(
        session,
        kZoneId,
        "PrivateAreaMasterPast",
        110005,
        "onStateChange");

    const bool hasTkebbeMapGraphic =
        std::any_of(
            session.pendingClientSends.begin(),
            session.pendingClientSends.end(),
            [tkebbeActorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == tkebbeActorId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) &&
                       ReadUInt32At(packet.payload, 0x00) == 0x2;
            });
    const bool hasGuildPushBroadcast =
        std::any_of(
            session.pendingClientSends.begin(),
            session.pendingClientSends.end(),
            [guildPushActorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == guildPushActorId;
            });

    BAHAMUT_REQUIRE(status.Succeeded(), "Gridania opener ENpc onStateChange should run through the real script tree");
    BAHAMUT_REQUIRE(status.executed, "Gridania opener ENpc onStateChange should execute");
    BAHAMUT_REQUIRE(!session.pendingClientSends.empty(), "resolvable Gridania opener ENpcs should broadcast now that the registry carries their uniqueIds");
    BAHAMUT_REQUIRE(hasTkebbeMapGraphic, "Tkebbe should resolve to its zone 155 script actor and carry the untalked MAP graphic");
    BAHAMUT_REQUIRE(hasGuildPushBroadcast, "the guild push trigger (shared class id 1099046) should resolve via Gridania's uniqueId winning the registry collision");
}

TEST_CASE("Lua host runtime captures quest hook graphic refresh", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(QuestHookScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    const std::uint32_t vkorolonActorId =
        bahamut::map::MakeNpcActorId(133, 1);
    const std::uint32_t pfarahrActorId =
        bahamut::map::MakeNpcActorId(133, 2);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId,
          "Etc5g0",
          0,
          "/Quest/etc/Etc5g0",
          "Etc5g0" }
    };
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { vkorolonActorId,
          "Vkorolon",
          1000457,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" },
        { pfarahrActorId,
          "Pfarahr",
          1000458,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        staticActorEntries,
        scriptActorEntries);

    bahamut::map::MapSession          questSession = MakeQuestHookSession();
    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            questSession,
            23001,
            "sea0Field01",
            120005,
            "onAbandonQuest");

    std::optional<double> missingWasNil =
        host.GetGlobalNumber("QUEST_HOOK_MISSING_ACTOR_WAS_NIL");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call quest graphic refresh hook");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark quest graphic hook executed");
    BAHAMUT_REQUIRE((missingWasNil.has_value() && *missingWasNil == 1.0), "LuaHost map runtime should keep missing quest graphic actors nil");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 2, "LuaHost map runtime should capture quest graphic updates");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic, "LuaHost map runtime should capture first quest graphic action");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == vkorolonActorId, "LuaHost map runtime should capture first quest graphic actor");
    BAHAMUT_REQUIRE(status.runtimeActions[0].questGraphic == 0x2, "LuaHost map runtime should capture first quest graphic value");
    BAHAMUT_REQUIRE(status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic, "LuaHost map runtime should capture second quest graphic action");
    BAHAMUT_REQUIRE(status.runtimeActions[1].actorId == pfarahrActorId, "LuaHost map runtime should capture second quest graphic actor");
    BAHAMUT_REQUIRE(status.runtimeActions[1].questGraphic == 0x0, "LuaHost map runtime should capture second quest graphic value");
}

TEST_CASE("Lua host runtime calls Etc3g0 CheckNextPhase", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(Etc3g0QuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120003U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId,
          "Etc3g0",
          0,
          "/Quest/etc/Etc3g0",
          "Etc3g0" }
    };
    bahamut::map::LuaHostMapRuntime runtime(host, staticActorEntries, {});

    bahamut::map::MapSession          questSession = MakeEtc3g0CompleteChecklistSession();
    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            questSession,
            23001,
            "fst0Town01a",
            120003,
            "checkNextPhase");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call Etc3g0 checkNextPhase");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark Etc3g0 checkNextPhase executed");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 1, "LuaHost map runtime should capture Etc3g0 phase action");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase, "LuaHost map runtime should capture Etc3g0 nextPhase from checklist");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == questActorId, "LuaHost map runtime should capture Etc3g0 checklist actor");
    BAHAMUT_REQUIRE(status.runtimeActions[0].questActorName == "Etc3g0", "LuaHost map runtime should capture Etc3g0 checklist actor name");
    BAHAMUT_REQUIRE(status.runtimeActions[0].questPhase == 243, "LuaHost map runtime should capture Etc3g0 checklist phase");
}

TEST_CASE("Lua host runtime calls the Etc3g0 continuation actor", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(Etc3g0QuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120003U;
    const std::uint32_t khumaActorId =
        bahamut::map::MakeNpcActorId(23001, 33);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId,
          "Etc3g0",
          0,
          "/Quest/etc/Etc3g0",
          "Etc3g0" }
    };
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { khumaActorId,
          "Khuma_Moshroca",
          1000071,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        staticActorEntries,
        scriptActorEntries);

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallActorHook(
            MakeEtc3g0ContinuationSession(),
            23001,
            "fst0Town01a",
            scriptActorEntries[0],
            "onEventStarted");

    const bool hasKhumaFlag =
        std::any_of(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [questActorId](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag && action.actorId == questActorId && action.questActorName == "Etc3g0" && action.questFlagIndex == 4 && action.questFlagValue;
            });
    const bool hasKhumaGraphic =
        std::any_of(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [khumaActorId](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic && action.actorId == khumaActorId && action.questGraphic == 0;
            });
    const bool hasEndEvent =
        std::any_of(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent;
            });
    const bool hasNextPhase =
        std::any_of(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase &&
                       action.questPhase == 243;
            });

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call Etc3g0 continuation fixture");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark Etc3g0 continuation executed");
    BAHAMUT_REQUIRE(status.scriptPath == "zones/Gridania/npcs/Khuma_Moshroca", "LuaHost map runtime should report Etc3g0 unique script path");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 4, "LuaHost map runtime should capture Etc3g0 NPC flag actions");
    BAHAMUT_REQUIRE(hasKhumaFlag, "LuaHost map runtime should capture Etc3g0 checklist flag");
    BAHAMUT_REQUIRE(hasNextPhase, "LuaHost map runtime should capture Etc3g0 phase transition");
    BAHAMUT_REQUIRE(hasKhumaGraphic, "LuaHost map runtime should capture Khuma Moshroca graphic clear");
    BAHAMUT_REQUIRE(hasEndEvent, "LuaHost map runtime should capture Etc3g0 EndEvent");
}

TEST_CASE("Lua host runtime captures add exp action", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(AddExpScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call AddExp fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 1, "LuaHost map runtime should capture single AddExp action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp, "LuaHost map runtime should capture AddExp kind");
    BAHAMUT_REQUIRE(login.runtimeActions[0].expAmount == 150, "LuaHost map runtime should capture AddExp amount");
}

TEST_CASE("Lua host runtime captures player var actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(PlayerVarScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    session.character->vars.push_back({ "known", 42, 0 });
    session.character->vars.push_back({ "expired", 7, 1 });
    session.localVars["knownLocal"] = 99;

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call player var fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 11, "LuaHost map runtime should capture all player var actions");

    const std::vector<bahamut::map::MapLuaRuntimeAction>& actions = login.runtimeActions;
    BAHAMUT_REQUIRE((actions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[0].varName == "TestVar" && actions[0].varValue == 5 && actions[0].varExpiry == 123), "LuaHost map runtime should capture SetVar action");
    BAHAMUT_REQUIRE((actions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerIncrementVar && actions[1].varName == "TestVar" && actions[1].varValue == 2), "LuaHost map runtime should capture IncrementVar action");
    BAHAMUT_REQUIRE((actions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVarExpiration && actions[2].varName == "TestVar" && actions[2].varExpiry == 999999), "LuaHost map runtime should capture SetVarExpiration action");
    BAHAMUT_REQUIRE((actions[3].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerClearVarsWithPrefix && actions[3].varName == "Test"), "LuaHost map runtime should capture ClearVarsWithPrefix action");
    BAHAMUT_REQUIRE((actions[4].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && actions[4].varName == "Scratch" && actions[4].localVarValue == 7), "LuaHost map runtime should capture SetLocalVar action");
    BAHAMUT_REQUIRE((actions[5].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[5].varName == "EchoKnown" && actions[5].varValue == 42), "LuaHost map runtime should seed GetVar for a known var");
    BAHAMUT_REQUIRE((actions[6].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[6].varName == "EchoMissing" && actions[6].varValue == 0), "LuaHost map runtime should default GetVar to 0 for a missing var");
    BAHAMUT_REQUIRE((actions[7].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[7].varName == "EchoExpired" && actions[7].varValue == 0), "LuaHost map runtime should seed a lapsed var as 0");
    BAHAMUT_REQUIRE((actions[8].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && actions[8].varName == "EchoLocal" && actions[8].localVarValue == 99), "LuaHost map runtime should seed GetLocalVar for a known local var");
    BAHAMUT_REQUIRE((actions[9].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && actions[9].varName == "BigLocal" && actions[9].localVarValue == 3000000000U), "LuaHost map runtime should capture a full-range (>= 2^31) SetLocalVar action");
    BAHAMUT_REQUIRE((actions[10].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && actions[10].varName == "EchoBigSeed" && actions[10].localVarValue == 0), "LuaHost map runtime should default GetLocalVar to 0 for an unseeded local var");
}

TEST_CASE("Lua host runtime captures the full range SetLocalVar action", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(PlayerVarScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call player var fixture for the full-range SetLocalVar case");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 11, "LuaHost map runtime should capture all player var actions for the full-range SetLocalVar case");

    const bahamut::map::MapLuaRuntimeAction& bigLocal = login.runtimeActions[9];
    BAHAMUT_REQUIRE((bigLocal.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && bigLocal.varName == "BigLocal" && bigLocal.localVarValue == 3000000000U), "LuaHost map runtime should carry the full uint32 magnitude for a >= 2^31 SetLocalVar call");
}

TEST_CASE("Lua host runtime seeds a large local var as a positive value", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(PlayerVarScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    session.localVars["bigSeeded"]   = 3000000000U;

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call player var fixture for the large local var seed");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 11, "LuaHost map runtime should capture all player var actions for the large local var seed");

    const bahamut::map::MapLuaRuntimeAction& echoBigSeed = login.runtimeActions[10];
    BAHAMUT_REQUIRE((echoBigSeed.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && echoBigSeed.varName == "EchoBigSeed" && echoBigSeed.localVarValue == 3000000000U), "LuaHost map runtime should seed GetLocalVar with the full positive uint32 value, not a negative int32 reinterpretation");
}

TEST_CASE("Lua host runtime captures graphic actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(GraphicScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call graphic fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 3, "LuaHost map runtime should capture both GraphicChange calls and SendAppearance");

    const std::vector<bahamut::map::MapLuaRuntimeAction>& actions = login.runtimeActions;
    const std::uint32_t                                   packedBody =
        (static_cast<std::uint32_t>(899) << 20) | (static_cast<std::uint32_t>(1) << 10);
    BAHAMUT_REQUIRE((actions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerGraphicChange && actions[0].appearanceSlot == 13 && actions[0].appearanceValue == packedBody), "LuaHost map runtime should pack the numeric GraphicChange form");
    BAHAMUT_REQUIRE((actions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerGraphicChange && actions[1].appearanceSlot == 12 && actions[1].appearanceValue == 0), "LuaHost map runtime should clear the slot on the nil GraphicChange form");
    BAHAMUT_REQUIRE((actions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSendAppearance && actions[2].actorId == session.character->id), "LuaHost map runtime should capture the SendAppearance action");
}

TEST_CASE("Lua host runtime captures reset music action", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(ResetMusicScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host, {}, {}, {}, { { 23001, 77 } });

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call ResetMusic fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 1, "LuaHost map runtime should capture single ResetMusic action");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerChangeMusic, "LuaHost map runtime should convert ResetMusic to PlayerChangeMusic");
    BAHAMUT_REQUIRE(login.runtimeActions[0].musicId == 77, "LuaHost map runtime should carry the zone's day music id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].musicTrackMode == bahamut::protocol::map::kSetMusicEffectFadeIn, "LuaHost map runtime should fade back to the zone's day music");
    CHECK(login.runtimeActions[0].resetMusic);
}

TEST_CASE("Lua music mode accepts widths up to 255 and drops wider modes", "[map][music][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(ResetMusicScriptsRoot());
    REQUIRE(host.LoadScriptCached("globals/player").Succeeded());
    sol::state_view state(host.RawState());
    REQUIRE(state.safe_script(R"lua(
        local player = bahamut.scriptCache._byScriptPath['globals/player']
        player.onLogin = function(player)
            player:changeMusic(music_test_mode, 65535)
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime runtime(host);
    for (const std::uint32_t mode : { 1U, 4U, 255U, 256U, 65535U })
    {
        state["music_test_mode"] = mode;
        auto       session       = MakeSession();
        const auto result        = runtime.CallPlayerHook(bahamut::map::MapLuaHookKind::OnLogin, session, 23001, "sea0Field01");
        REQUIRE(result.Succeeded());
        if (mode > 255U)
        {
            CHECK(result.runtimeActions.empty());
        }
        else
        {
            REQUIRE(result.runtimeActions.size() == 1);
            CHECK(result.runtimeActions[0].musicTrackMode == mode);
            CHECK(result.runtimeActions[0].musicId == 65535U);
        }
    }
}

TEST_CASE("Combat return uses current music context", "[map][music][map-lua-runtime-quest]")
{
    for (const std::uint32_t expected : { 64U, 83U, 98U })
    {
        DYNAMIC_SECTION("return track " << expected)
        {
            bahamut::test::TestApplication app;
            app.SetAllSaintsWakeClock({ 1000, 11, 16 });
            bahamut::test::PlayerSpec seed;
            seed.zoneId = 150;
            app.RegisterPlayer(seed);
            bahamut::test::TestPlayer player(app, seed.sessionId);
            REQUIRE(player.Login().succeeded);
            REQUIRE(player.CompleteZoneIn().succeeded);
            auto& runtime = app.Runtime();
            auto* session = runtime.Sessions().GetSession(seed.sessionId);
            REQUIRE(session != nullptr);
            REQUIRE(session->character.has_value());
            static_cast<void>(player.DrainPendingSessionSends());
            session->battleMusicZoneId                   = 150;
            session->battleMusicPlaying                  = true;
            session->character->actorState               = bahamut::protocol::map::kSetActorStateMounted;
            session->character->chocobo.mountState       = expected == 98U ? bahamut::map::kCharacterMountStateGoobbue
                                                                           : bahamut::map::kCharacterMountStateChocobo;
            session->character->chocobo.rentalExpireTime = expected == 64U ? 0xFFFFFFFFU : 0U;
            const auto musicValues                       = [&]()
            {
                std::vector<std::uint64_t> values;
                for (const auto& packet : runtime.DrainPendingSessionSends(seed.sessionId))
                {
                    if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMusic))
                    {
                        values.push_back(ReadUInt64At(packet.payload, 0));
                    }
                }
                return values;
            };
            runtime.TickCombat(1000);
            CHECK(musicValues().empty());
            runtime.TickCombat(2499);
            CHECK(musicValues().empty());
            runtime.TickCombat(2500);
            CHECK(musicValues() == std::vector<std::uint64_t>{ expected | (std::uint64_t{ 4 } << 16) });
            CHECK_FALSE(session->battleMusicPlaying);
            runtime.TickCombat(4000);
            CHECK(musicValues().empty());
        }
    }
}

TEST_CASE("Craft cancellation restores private music", "[map][music][map-lua-runtime-quest]")
{
    bahamut::test::TestApplication app;
    app.SetAllSaintsWakeClock({ 1000, 10, 18 });
    app.TickWorld(1000);
    bahamut::test::PlayerSpec seed;
    seed.zoneId                 = 133;
    seed.currentPrivateArea     = "PrivateAreaMasterPast";
    seed.currentPrivateAreaType = 2;
    app.RegisterPlayer(seed);
    bahamut::test::TestPlayer player(app, seed.sessionId);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);
    auto& runtime = app.Runtime();
    auto* session = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    REQUIRE(runtime.SetMusic(seed.sessionId, session->character->id, 73, 4).Succeeded());
    const auto craftOwner      = bahamut::map::kStaticActorIdBase | 22012U;
    session->currentEventOwner = craftOwner;
    session->currentEventType  = 2;
    session->currentEventName  = "craftTime";
    bahamut::map::MapEventCoroutineWait wait;
    wait.coroutineId                 = 0xD35;
    wait.actorId                     = session->character->id;
    wait.eventOwner                  = craftOwner;
    wait.eventType                   = 2;
    wait.eventName                   = "craftTime";
    wait.waitKind                    = bahamut::map::MapCoroutineWaitKind::Time;
    wait.waitSeconds                 = 3.0;
    session->backgroundCoroutineWait = wait;
    const auto result                = runtime.EndCurrentEvent(seed.sessionId);
    REQUIRE(result.Succeeded());
    std::size_t count = 0;
    for (const auto& packet : result.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMusic))
        {
            CHECK(ReadUInt64At(packet.payload, 0) == (40U | (std::uint64_t{ 1 } << 16)));
            ++count;
        }
    }
    CHECK(count == 1);
    CHECK_FALSE(session->personalMusic.has_value());
    CHECK_FALSE(session->backgroundCoroutineWait.has_value());
}

TEST_CASE("Lua dismount restores private music", "[map][music][map-lua-runtime-quest]")
{
    bahamut::test::TestApplication app;
    app.SetAllSaintsWakeClock({ 1000, 10, 18 });
    app.TickWorld(1000);
    bahamut::test::PlayerSpec seed;
    seed.zoneId                 = 133;
    seed.gmLevel                = 3;
    seed.currentPrivateArea     = "PrivateAreaMasterPast";
    seed.currentPrivateAreaType = 2;
    app.RegisterPlayer(seed);
    bahamut::test::TestPlayer player(app, seed.sessionId);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);
    REQUIRE(player.SendChat("!mount chocobo").succeeded);
    auto* session = app.Runtime().Sessions().GetSession(seed.sessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    REQUIRE(session->character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    // The GM dismount resets music before the mount state clears; it must still pick the private track.
    const auto gmDismount = player.SendChat("!mount dismount");
    REQUIRE(gmDismount.succeeded);
    std::size_t gmCount = 0;
    for (const auto& packet : gmDismount.clientSends)
    {
        if (packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetMusic))
        {
            CHECK((ReadUInt64At(packet.payload, 0) & 0xFFFFU) == 40U);
            ++gmCount;
        }
    }
    CHECK(gmCount == 1);
    CHECK(session->character->chocobo.mountState == 0);
    REQUIRE(player.SendChat("!mount chocobo").succeeded);
    const auto result = player.StartEvent(session->character->id, "commandContent", 0, bahamut::map::kStaticActorIdBase | 12015U);
    REQUIRE(result.succeeded);
    std::size_t count = 0;
    for (const auto& packet : result.clientSends)
    {
        if (packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetMusic))
        {
            CHECK(ReadUInt64At(packet.payload, 0) == (40U | (std::uint64_t{ 4 } << 16)));
            ++count;
        }
    }
    CHECK(count == 1);
    CHECK_FALSE(session->personalMusic.has_value());
}

TEST_CASE("Lua host runtime SetVar is visible to a later GetVar in the same hook", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(PlayerVarScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    session.character->vars.push_back({ "gammaKeep", 55, 0 });

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnBeginLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call the var same-hook fixture");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 14, "LuaHost map runtime should capture all same-hook var actions");

    const std::vector<bahamut::map::MapLuaRuntimeAction>& actions = status.runtimeActions;

    BAHAMUT_REQUIRE((actions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[0].varName == "Alpha" && actions[0].varValue == 10), "recorded actions should carry the first SetVar Alpha");
    BAHAMUT_REQUIRE((actions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[1].varName == "EchoAlphaAfterSet" && actions[1].varValue == 10), "same-hook SetVar then GetVar should see the new value");
    BAHAMUT_REQUIRE((actions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[2].varName == "Alpha" && actions[2].varValue == 0), "recorded actions should carry the SetVar Alpha 0");
    BAHAMUT_REQUIRE((actions[3].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[3].varName == "EchoAlphaAfterZero" && actions[3].varValue == 0), "same-hook SetVar 0 then GetVar should see 0");
    BAHAMUT_REQUIRE((actions[4].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerIncrementVar && actions[4].varName == "Beta" && actions[4].varValue == 5), "recorded actions should carry IncrementVar Beta");
    BAHAMUT_REQUIRE((actions[5].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[5].varName == "EchoBetaAfterInc" && actions[5].varValue == 5), "same-hook IncrementVar then GetVar should see the delta");
    BAHAMUT_REQUIRE((actions[6].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[6].varName == "PrefixOne" && actions[6].varValue == 11), "recorded actions should carry SetVar PrefixOne");
    BAHAMUT_REQUIRE((actions[7].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerClearVarsWithPrefix && actions[7].varName == "Prefix"), "recorded actions should carry ClearVarsWithPrefix");
    BAHAMUT_REQUIRE((actions[8].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[8].varName == "EchoPrefixOneAfterClear" && actions[8].varValue == 0), "same-hook ClearVarsWithPrefix then GetVar should see 0 for the cleared name");
    BAHAMUT_REQUIRE((actions[9].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[9].varName == "EchoGammaAfterClear" && actions[9].varValue == 55), "same-hook ClearVarsWithPrefix should not disturb an unrelated seeded var");
    BAHAMUT_REQUIRE((actions[10].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && actions[10].varName == "Delta" && actions[10].localVarValue == 21), "recorded actions should carry SetLocalVar Delta");
    BAHAMUT_REQUIRE((actions[11].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar && actions[11].varName == "EchoDeltaAfterSet" && actions[11].localVarValue == 21), "same-hook SetLocalVar then GetLocalVar should see the new value");
    BAHAMUT_REQUIRE((actions[12].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[12].varName == "Bits" && actions[12].varValue == 1), "recorded actions should carry the first Bits SetVar");
    BAHAMUT_REQUIRE((actions[13].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar && actions[13].varName == "Bits" && actions[13].varValue == 3), "clobber regression: the final recorded SetVar Bits payload must carry both operations (1+2=3)");
}

TEST_CASE("Lua host runtime captures quest counter actions", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(Etc3g0QuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120003U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId,
          "Etc3g0",
          0,
          "/Quest/etc/Etc3g0",
          "Etc3g0" }
    };
    bahamut::map::MapSession session = MakeSession();
    session.character->scenarioQuests.clear();
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 120003;
    quest.questData    = "{}";
    quest.questFlags   = 0;
    quest.currentPhase = 0;
    session.character->scenarioQuests.push_back(std::move(quest));
    // Counters read through the named CharVar, not the row.
    session.character->vars.push_back({ "Quest[120003]Counter0", 7, 0 });
    session.character->vars.push_back({ "Quest[120003]Counter1", 2, 0 });

    bahamut::map::LuaHostMapRuntime runtime(host, staticActorEntries, {});

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            session,
            23001,
            "fst0Town01a",
            120003,
            "exerciseCounters");

    std::optional<double> initial0 = host.GetGlobalNumber("QUEST_COUNTER_INITIAL_0");
    std::optional<double> initial1 = host.GetGlobalNumber("QUEST_COUNTER_INITIAL_1");
    std::optional<double> initial2 = host.GetGlobalNumber("QUEST_COUNTER_INITIAL_2");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call Etc3g0 exerciseCounters");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark exerciseCounters executed");
    BAHAMUT_REQUIRE((initial0.has_value() && *initial0 == 7.0), "LuaHost map runtime should expose loaded counter 0");
    BAHAMUT_REQUIRE((initial1.has_value() && *initial1 == 2.0), "LuaHost map runtime should expose loaded counter 1");
    BAHAMUT_REQUIRE((initial2.has_value() && *initial2 == 0.0), "LuaHost map runtime should expose loaded counter 2");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 3, "LuaHost map runtime should capture three counter actions");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::QuestIncCounter, "LuaHost map runtime should capture IncCounter kind");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == questActorId, "LuaHost map runtime should capture IncCounter actor id");
    BAHAMUT_REQUIRE(status.runtimeActions[0].counterIndex == 0, "LuaHost map runtime should capture IncCounter index 0");
    BAHAMUT_REQUIRE(status.runtimeActions[0].counterAmount == 1, "LuaHost map runtime should capture IncCounter amount");
    BAHAMUT_REQUIRE(status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::QuestIncCounter, "LuaHost map runtime should capture second IncCounter kind");
    BAHAMUT_REQUIRE(status.runtimeActions[1].counterIndex == 1, "LuaHost map runtime should capture IncCounter index 1");
    BAHAMUT_REQUIRE(status.runtimeActions[1].counterAmount == 3, "LuaHost map runtime should capture IncCounter larger amount");
    BAHAMUT_REQUIRE(status.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::QuestSetCounter, "LuaHost map runtime should capture setCounter kind");
    BAHAMUT_REQUIRE(status.runtimeActions[2].counterIndex == 2, "LuaHost map runtime should capture setCounter index 2");
    BAHAMUT_REQUIRE(status.runtimeActions[2].counterValue == 42, "LuaHost map runtime should capture setCounter value");
}

// setCounter needs its own session mirror: a same-batch updateENpcs otherwise
// re-derives icons from the pre-write CharVar.
TEST_CASE("Lua host runtime mirrors quest SetCounter into the session", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(Etc3g0QuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120003U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId, "Etc3g0", 0, "/Quest/etc/Etc3g0", "Etc3g0" }
    };
    bahamut::map::MapSession session = MakeSession();
    session.character->scenarioQuests.clear();
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 120003;
    quest.questData    = "{}";
    quest.questFlags   = 0;
    quest.currentPhase = 0;
    session.character->scenarioQuests.push_back(std::move(quest));
    session.character->vars.push_back({ "Quest[120003]Counter0", 7, 0 });
    session.character->vars.push_back({ "Quest[120003]Counter1", 2, 0 });

    bahamut::map::LuaHostMapRuntime runtime(host, staticActorEntries, {});

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            session,
            23001,
            "fst0Town01a",
            120003,
            "exerciseCounters");

    const std::optional<std::int32_t> mirrored0 =
        FindSessionCharVarValue(session, "Quest[120003]Counter0");
    const std::optional<std::int32_t> mirrored1 =
        FindSessionCharVarValue(session, "Quest[120003]Counter1");
    const std::optional<std::int32_t> mirrored2 =
        FindSessionCharVarValue(session, "Quest[120003]Counter2");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call Etc3g0 exerciseCounters");
    BAHAMUT_REQUIRE((mirrored0.has_value() && *mirrored0 == 8), "incrementCounter should mirror into the session CharVar");
    BAHAMUT_REQUIRE((mirrored1.has_value() && *mirrored1 == 5), "second incrementCounter should mirror into the session CharVar");
    BAHAMUT_REQUIRE((mirrored2.has_value() && *mirrored2 == 42), "setCounter should mirror into the session CharVar");
}

TEST_CASE("Lua host runtime quest counters and flags are visible to later reads in the same hook", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(Etc3g0QuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120003U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId, "Etc3g0", 0, "/Quest/etc/Etc3g0", "Etc3g0" }
    };
    bahamut::map::MapSession session = MakeSession();
    session.character->scenarioQuests.clear();
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 120003;
    quest.questData    = "{}";
    quest.questFlags   = 0;
    quest.currentPhase = 0;
    session.character->scenarioQuests.push_back(std::move(quest));
    session.character->vars.push_back({ "Quest[120003]Counter0", 7, 0 });

    bahamut::map::LuaHostMapRuntime runtime(host, staticActorEntries, {});

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            session,
            23001,
            "fst0Town01a",
            120003,
            "exerciseSameHookVisibility");

    const std::optional<double> counter0AfterInc =
        host.GetGlobalNumber("SAME_HOOK_COUNTER0_AFTER_INC");
    const std::optional<double> counter1AfterSet =
        host.GetGlobalNumber("SAME_HOOK_COUNTER1_AFTER_SET");
    const std::optional<double> flag3AfterSet =
        host.GetGlobalNumber("SAME_HOOK_FLAG3_AFTER_SET");
    const std::optional<double> flagsAfterSet =
        host.GetGlobalNumber("SAME_HOOK_FLAGS_AFTER_SET");
    const std::optional<double> counter0AfterClear =
        host.GetGlobalNumber("SAME_HOOK_COUNTER0_AFTER_CLEAR");
    const std::optional<double> flagsAfterClear =
        host.GetGlobalNumber("SAME_HOOK_FLAGS_AFTER_CLEAR");

    const bool recordedClear =
        std::any_of(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [questActorId](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::QuestClearData && action.actorId == questActorId;
            });

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call exerciseSameHookVisibility");
    BAHAMUT_REQUIRE((counter0AfterInc.has_value() && *counter0AfterInc == 12.0), "same-hook IncCounter then getCounter should see 7+5");
    BAHAMUT_REQUIRE((counter1AfterSet.has_value() && *counter1AfterSet == 9.0), "same-hook setCounter then getCounter should see 9");
    BAHAMUT_REQUIRE((flag3AfterSet.has_value() && *flag3AfterSet == 1.0), "same-hook setQuestFlag then getQuestFlag should see true");
    BAHAMUT_REQUIRE((flagsAfterSet.has_value() && *flagsAfterSet == 8.0), "same-hook flag reads should build the mask with bit 3 set");
    BAHAMUT_REQUIRE((counter0AfterClear.has_value() && *counter0AfterClear == 0.0), "same-hook getCounter after clearQuestData should see 0");
    BAHAMUT_REQUIRE((flagsAfterClear.has_value() && *flagsAfterClear == 0.0), "same-hook flag reads after clearQuestData should see 0");
    BAHAMUT_REQUIRE(recordedClear, "clearQuestData should record a saved QuestClearData action");
}

// Named flag access happens on the userdata handle a hook receives, so the
// script-tier method surface has to resolve there and keep the write on the
// Lua side that marks the flush.
TEST_CASE("Lua host runtime quest handle reads and writes named flags", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(QuestHandleFlagScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120009U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId, "HandleFlags", 0, "/Quest/etc/HandleFlags", "HandleFlags" }
    };
    bahamut::map::MapSession        session = MakeHandleFlagSession();
    bahamut::map::LuaHostMapRuntime runtime(host, staticActorEntries, {});

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            session, 23001, "fst0Town01a", 120009, "exerciseHandleFlags");

    const std::optional<double> initial =
        host.GetGlobalNumber("HANDLE_FLAG_INITIAL");
    const std::optional<double> afterSet =
        host.GetGlobalNumber("HANDLE_FLAG_AFTER_SET");
    const std::optional<double> viaPlayer =
        host.GetGlobalNumber("HANDLE_FLAG_VIA_PLAYER");
    const std::optional<double> unknownName =
        host.GetGlobalNumber("HANDLE_FLAG_UNKNOWN_NAME");
    const std::optional<double> playerCleared =
        host.GetGlobalNumber("HANDLE_FLAG_PLAYER_CLEARED");
    const std::optional<double> playerForm =
        host.GetGlobalNumber("HANDLE_FLAG_PLAYER_FORM");
    const bahamut::map::CharacterScenarioQuest& mirrored =
        session.character->scenarioQuests.front();

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call exerciseHandleFlags");
    BAHAMUT_REQUIRE((initial.has_value() && *initial == 0.0), "a declared flag should read false on the live handle");
    BAHAMUT_REQUIRE((afterSet.has_value() && *afterSet == 1.0), "handle setFlag should be visible to the next handle getFlag");
    BAHAMUT_REQUIRE((viaPlayer.has_value() && *viaPlayer == 1.0), "a later player:getQuest handle should read the same flag with no flush");
    BAHAMUT_REQUIRE((unknownName.has_value() && *unknownName == 0.0), "an undeclared flag name should still fail on a handle");
    BAHAMUT_REQUIRE((playerCleared.has_value() && *playerCleared == 0.0), "a player-form write should be visible to the hook's own handle");
    BAHAMUT_REQUIRE((playerForm.has_value() && *playerForm == 1.0), "the player form should read the bit it just wrote");
    BAHAMUT_REQUIRE(mirrored.questFlags == 0, "named-flag writes no longer touch the row's whole-word flags field");
}

// A handle whose quest died must fail the same way the definition-side call
// fails when handed one.
TEST_CASE("Lua host runtime quest handle refuses named flag writes when stale", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(QuestHandleFlagScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120009U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId, "HandleFlags", 0, "/Quest/etc/HandleFlags", "HandleFlags" }
    };
    bahamut::map::MapSession        session = MakeHandleFlagSession();
    bahamut::map::LuaHostMapRuntime runtime(host, staticActorEntries, {});

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            session, 23001, "fst0Town01a", 120009, "exerciseStaleHandleFlags");

    const std::optional<double> staleOk =
        host.GetGlobalNumber("HANDLE_FLAG_STALE_OK");
    const std::optional<std::string> staleMessage =
        host.GetGlobalString("HANDLE_FLAG_STALE_MESSAGE");
    const std::optional<double> notOwnedOk =
        host.GetGlobalNumber("HANDLE_FLAG_NOT_OWNED_OK");
    const std::optional<std::string> notOwnedMessage =
        host.GetGlobalString("HANDLE_FLAG_NOT_OWNED_MESSAGE");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call exerciseStaleHandleFlags");
    BAHAMUT_REQUIRE((staleOk.has_value() && *staleOk == 0.0), "a dead handle should refuse a named flag write");
    BAHAMUT_REQUIRE((staleMessage.has_value() && staleMessage->find("requires an owned quest") != std::string::npos), "a dead handle should raise the owned-quest requirement");
    BAHAMUT_REQUIRE((notOwnedOk.has_value() && *notOwnedOk == 0.0), "the player form should refuse a quest the player no longer owns");
    BAHAMUT_REQUIRE((notOwnedMessage.has_value() && notOwnedMessage->find("own quest 120009") != std::string::npos), "the player form should name the quest it could not resolve");
}

TEST_CASE("Lua host runtime calls the starter quest actor smoke", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(StarterQuestScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    const std::uint32_t vkorolonActorId =
        bahamut::map::MakeNpcActorId(133, 1);
    const std::uint32_t pfarahrActorId =
        bahamut::map::MakeNpcActorId(133, 2);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActorEntries = {
        { questActorId,
          "Etc5g0",
          0,
          "/Quest/etc/Etc5g0",
          "Etc5g0" }
    };
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { vkorolonActorId,
          "Vkorolon",
          1000457,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" },
        { pfarahrActorId,
          "Pfarahr",
          1000458,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        staticActorEntries,
        scriptActorEntries);

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallActorHook(
            MakeSession(),
            23001,
            "fst0Town01",
            scriptActorEntries[0],
            "onEventStarted");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call starter actor smoke fixture");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark starter actor hook executed");
    BAHAMUT_REQUIRE(status.hook == bahamut::map::MapLuaHookKind::Actor, "LuaHost map runtime should report actor hook kind");
    BAHAMUT_REQUIRE(status.scriptPath == "zones/Gridania/npcs/Vkorolon", "LuaHost map runtime should report unique actor script path");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 4, "LuaHost map runtime should capture starter quest actions");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest, "LuaHost map runtime should capture starter addQuest");
    BAHAMUT_REQUIRE(status.runtimeActions[0].actorId == questActorId, "LuaHost map runtime should capture starter quest actor id");
    BAHAMUT_REQUIRE(status.runtimeActions[0].questActorName == "Etc5g0", "LuaHost map runtime should capture starter quest actor name");
    BAHAMUT_REQUIRE(status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic, "LuaHost map runtime should capture starter self graphic");
    BAHAMUT_REQUIRE(status.runtimeActions[1].actorId == vkorolonActorId, "LuaHost map runtime should capture starter self actor id");
    BAHAMUT_REQUIRE(status.runtimeActions[1].questGraphic == 0x0, "LuaHost map runtime should capture starter self graphic value");
    BAHAMUT_REQUIRE(status.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic, "LuaHost map runtime should capture starter next actor graphic");
    BAHAMUT_REQUIRE(status.runtimeActions[2].actorId == pfarahrActorId, "LuaHost map runtime should capture starter next actor id");
    BAHAMUT_REQUIRE(status.runtimeActions[2].questGraphic == 0x2, "LuaHost map runtime should capture starter next actor graphic");
    BAHAMUT_REQUIRE(status.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost map runtime should capture starter EndEvent");
}

TEST_CASE("Lua host runtime treats missing quest hook script as optional", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost           host(QuestHookScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          questSession = MakeQuestHookSession();
    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            questSession,
            23001,
            "sea0Field01",
            999999,
            "canCompleteQuest");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should allow missing optional quest script");
    BAHAMUT_REQUIRE(!status.executed, "LuaHost map runtime should mark missing optional quest script skipped");
    BAHAMUT_REQUIRE(status.functionName == "canCompleteQuest", "LuaHost map runtime should report missing quest function name");
}

TEST_CASE("Lua host runtime treats missing quest hook function as optional", "[map][map-lua-runtime-quest]")
{
    bahamut::lua::LuaHost host(QuestHookScriptsRoot());
    const std::uint32_t   questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Etc5g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost map runtime missing quest function static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(host, staticActors.actors);

    bahamut::map::MapSession          questSession = MakeQuestHookSession();
    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallQuestHookById(
            questSession,
            23001,
            "sea0Field01",
            120005,
            "notHere");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should allow missing optional quest function");
    BAHAMUT_REQUIRE(!status.executed, "LuaHost map runtime should mark missing optional quest function skipped");
    BAHAMUT_REQUIRE(status.functionName == "notHere", "LuaHost map runtime should report missing quest function name");
}
