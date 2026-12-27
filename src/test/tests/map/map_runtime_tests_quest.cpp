#include "actor/achievement_data.h"
#include "common/class_id.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_game_messages.h"
#include "map_runtime_tests_common.h"

#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

static bahamut::map::CharacterCore MakeCharacterWithVar(
    std::string   name,
    std::int32_t  value,
    std::uint32_t expiry = 0)
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.vars.push_back({ std::move(name), value, expiry });
    return character;
}

struct SavedQuestIdCall
{
    std::uint32_t characterId = 0;
    std::uint32_t questId     = 0;
};

static void RegisterAvailableCommand(
    bahamut::map::MapRuntime&       runtime,
    std::uint32_t                   commandId,
    bahamut::map::BattleCommandSpec battleSpec)
{
    auto command          = runtime.Commands().Lookup(commandId).value_or(bahamut::map::CommandRecast{});
    command.recastSeconds = battleSpec.recastSeconds;
    runtime.Commands().Register(commandId, std::move(command));
    runtime.BattleCommands().Register(commandId, std::move(battleSpec));
}

static std::vector<SavedQuestIdCall> QuestIdCallsMatching(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface,
    std::string_view                                           query)
{
    std::vector<SavedQuestIdCall> calls;
    for (const auto& call : dbInterface.callsMatching(query))
    {
        SavedQuestIdCall entry;
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
        entry.questId     = ParamAs<std::uint32_t>(call.params.at(1));
        calls.push_back(entry);
    }
    return calls;
}

struct QuestCompletionCall
{
    std::uint32_t characterId   = 0;
    std::uint32_t questId       = 0;
    bool          inTransaction = false;
};

static std::vector<QuestCompletionCall> QuestCompletionCallsMatching(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface,
    std::string_view                                           query)
{
    std::vector<QuestCompletionCall> calls;
    bool                             inTransaction = false;
    for (const auto& call : dbInterface.calls())
    {
        if (call.query == "START TRANSACTION")
        {
            inTransaction = true;
        }
        else if (call.query == "COMMIT" || call.query == "ROLLBACK")
        {
            inTransaction = false;
        }
        else if (call.query == query)
        {
            QuestCompletionCall entry;
            entry.characterId   = ParamAs<std::uint32_t>(call.params.at(0));
            entry.questId       = ParamAs<std::uint32_t>(call.params.at(1));
            entry.inTransaction = inTransaction;
            calls.push_back(entry);
        }
    }
    return calls;
}

struct SavedCharacterVarCall
{
    std::uint32_t characterId = 0;
    std::string   name;
    std::int32_t  value  = 0;
    std::uint32_t expiry = 0;
};

static std::vector<SavedCharacterVarCall> SetCharacterVarCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedCharacterVarCall> calls;
    for (const auto& call : dbInterface.calls())
    {
        if ((call.query == std::string(bahamut::map::kSaveCharacterVarSql) ||
             call.query == std::string(bahamut::map::kSetGenericCharacterVarSql)))
        {
            SavedCharacterVarCall entry;
            entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
            entry.name        = ParamAs<std::string>(call.params.at(1));
            entry.value       = ParamAs<std::int32_t>(call.params.at(2));
            entry.expiry      = ParamAs<std::uint32_t>(call.params.at(3));
            calls.push_back(entry);
        }
        else if ((call.query == std::string(bahamut::map::kDeleteCharacterVarSql) ||
                  call.query == std::string(bahamut::map::kDeleteGenericCharacterVarSql)))
        {
            SavedCharacterVarCall entry;
            entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
            entry.name        = ParamAs<std::string>(call.params.at(1));
            calls.push_back(entry);
        }
    }
    return calls;
}

struct SavedIncrementCharacterVarCall
{
    std::uint32_t characterId = 0;
    std::string   name;
    std::int32_t  delta = 0;
};

static std::vector<SavedIncrementCharacterVarCall> IncrementCharacterVarCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedIncrementCharacterVarCall> calls;
    for (const auto& call : dbInterface.calls())
    {
        if (call.query != std::string(bahamut::map::kIncrementCharacterVarSql) &&
            call.query != std::string(bahamut::map::kIncrementGenericCharacterVarSql))
        {
            continue;
        }
        SavedIncrementCharacterVarCall entry;
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
        entry.name        = ParamAs<std::string>(call.params.at(1));
        entry.delta       = ParamAs<std::int32_t>(call.params.at(2));
        calls.push_back(entry);
    }
    return calls;
}

struct SavedDeleteCharacterVarCall
{
    std::uint32_t characterId = 0;
    std::string   name;
};

static std::vector<SavedDeleteCharacterVarCall> DeleteCharacterVarCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedDeleteCharacterVarCall> calls;
    for (const auto& call : dbInterface.calls())
    {
        if (call.query != std::string(bahamut::map::kDeleteCharacterVarSql) &&
            call.query != std::string(bahamut::map::kDeleteGenericCharacterVarSql))
        {
            continue;
        }
        SavedDeleteCharacterVarCall entry;
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
        entry.name        = ParamAs<std::string>(call.params.at(1));
        calls.push_back(entry);
    }
    return calls;
}

struct SavedDeleteCharacterVarsByPrefixCall
{
    std::uint32_t characterId = 0;
    std::string   prefix;
};

static std::vector<SavedDeleteCharacterVarsByPrefixCall> DeleteCharacterVarsByPrefixCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedDeleteCharacterVarsByPrefixCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kDeleteCharacterVarsByPrefixSql))
    {
        SavedDeleteCharacterVarsByPrefixCall entry;
        entry.characterId       = ParamAs<std::uint32_t>(call.params.at(0));
        std::string likePattern = ParamAs<std::string>(call.params.at(1));
        if (!likePattern.empty() && likePattern.back() == '%')
        {
            likePattern.pop_back();
        }
        entry.prefix = likePattern;
        calls.push_back(entry);
    }
    return calls;
}

static bahamut::map::LevelGrowth MakeBonusPointPolicyGrowth()
{
    bahamut::map::LevelGrowth growth = MakeTestLevelGrowth();
    for (std::size_t index = 9; index < growth.entries.size(); ++index)
    {
        growth.entries[index].bonus = 10;
        growth.entries[index].cap   = 5;
    }
    return growth;
}

struct BonusPointRuntimeObservation
{
    bahamut::map::MapRuntimeResult                                                 result;
    std::optional<bahamut::map::CharacterAttributeAllocation>                      allocation;
    std::optional<bahamut::map::CharacterParameters>                               parameters;
    std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> saves;
    std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> deletes;
};

static BonusPointRuntimeObservation RunBonusPointRuntimeAction(
    bahamut::map::CharacterCore       character,
    bahamut::map::MapLuaRuntimeAction action,
    bool                              failSave = false)
{
    std::vector<bahamut::db::testing::Row> allocationRows;
    if (!character.attributeAllocation.AllZero())
    {
        const bahamut::map::CharacterAttributeAllocation& allocation =
            character.attributeAllocation;
        allocationRows.push_back({ std::to_string(allocation.strength),
                                   std::to_string(allocation.vitality),
                                   std::to_string(allocation.dexterity),
                                   std::to_string(allocation.intelligence),
                                   std::to_string(allocation.mind),
                                   std::to_string(allocation.piety) });
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterAttributeAllocationSql),
        { "strength_spent", "vitality_spent", "dexterity_spent", "intelligence_spent", "mind_spent", "piety_spent" },
        std::move(allocationRows));
    if (failSave)
    {
        characterInterface.db.onFailure(
            std::string(bahamut::map::kSaveCharacterAttributeAllocationSql), 1);
    }
    else
    {
        characterInterface.db.onUpdate(
            std::string(bahamut::map::kSaveCharacterAttributeAllocationSql), 2);
    }
    characterInterface.db.onUpdate(
        std::string(bahamut::map::kDeleteCharacterAttributeAllocationSql), 1);

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.runtimeActions    = { action };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeBonusPointPolicyGrowth());

    BonusPointRuntimeObservation                      observation;
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    if (login.has_value())
    {
        const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
        if (bytes.has_value())
        {
            observation.result = RunControlThenClientStream(
                runtime,
                runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
                *bytes);
        }
    }

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session != nullptr && session->character.has_value())
    {
        observation.allocation = session->character->attributeAllocation;
        observation.parameters = session->character->parameters;
    }
    observation.saves = characterInterface.db.callsMatching(
        bahamut::map::kSaveCharacterAttributeAllocationSql);
    observation.deletes = characterInterface.db.callsMatching(
        bahamut::map::kDeleteCharacterAttributeAllocationSql);
    return observation;
}

static bahamut::map::MapLuaRuntimeAction MakeBonusPointAction(
    std::uint8_t  classId,
    std::uint32_t strength,
    std::uint32_t vitality,
    std::uint32_t dexterity,
    std::uint32_t intelligence,
    std::uint32_t mind,
    std::uint32_t piety)
{
    bahamut::map::MapLuaRuntimeAction action;
    action.kind                   = bahamut::map::MapLuaRuntimeActionKind::PlayerSetBonusPointAllocation;
    action.bonusPointClassId      = classId;
    action.bonusPointStrength     = strength;
    action.bonusPointVitality     = vitality;
    action.bonusPointDexterity    = dexterity;
    action.bonusPointIntelligence = intelligence;
    action.bonusPointMind         = mind;
    action.bonusPointPiety        = piety;
    return action;
}

struct SavedClassJobCall
{
    std::uint32_t characterId = 0;
    std::uint8_t  classId     = 0;
    std::uint8_t  jobId       = 0;
};

static std::vector<SavedClassJobCall> SavedClassJobCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedClassJobCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSavePlayerClassJobSql))
    {
        SavedClassJobCall entry;
        entry.classId     = ParamAs<std::uint8_t>(call.params.at(0));
        entry.jobId       = ParamAs<std::uint8_t>(call.params.at(1));
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(2));
        calls.push_back(entry);
    }
    return calls;
}

static void AddSoulItem(
    bahamut::map::CharacterCore& character,
    std::uint32_t                soulItemId)
{
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageKeyItems)
        {
            package.items.push_back({ soulItemId, soulItemId, 1, 1 });
            return;
        }
    }
}

// Job unlock eligibility: base class 30 plus the policy unlock quest.
static void GrantJobUnlock(
    bahamut::map::CharacterCore&            character,
    const bahamut::map::CharacterJobPolicy& policy)
{
    character.parameters.mainSkillLevel = 30;
    static_cast<void>(
        character.classLevels.SetLevelForClassId(policy.classId, 30));
    character.completedQuests.push_back(policy.unlockQuestId);
}

struct ChangeJobRuntimeObservation
{
    bahamut::map::MapRuntimeResult             result;
    std::optional<bahamut::map::CharacterCore> character;
    std::optional<std::uint32_t>               currentJob;
    std::size_t                                keyItemCount   = 0;
    std::size_t                                equipmentCount = 0;
    std::vector<SavedClassJobCall>             saves;
};

static ChangeJobRuntimeObservation RunChangeJobRuntimeAction(
    bahamut::map::CharacterCore character,
    std::uint8_t                mode)
{
    character.playTime = 1;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction action;
    action.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeJob;
    action.playerJobMode      = mode;
    luaRuntime.runtimeActions = { action };

    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    // Class-change flag words as in the status_effects seed.
    bahamut::map::StatusEffectCatalog catalog;
    for (const std::uint32_t id : { 223207U, 223227U })
    {
        catalog.Add(id, { false, 30331 }, bahamut::map::AddPolicy::Replace, bahamut::map::catalog_flag::kLoseOnClassChange);
    }
    runtime.SetStatusEffectCatalog(std::move(catalog));

    ChangeJobRuntimeObservation                       observation;
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    if (login.has_value())
    {
        const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
        if (bytes.has_value())
        {
            observation.result = RunControlThenClientStream(
                runtime,
                runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
                *bytes);
        }
    }

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session != nullptr && session->character.has_value())
    {
        const bahamut::map::CharacterCore& loaded = *session->character;
        observation.character                     = loaded;
        observation.currentJob                    = bahamut::ClassIdValue(loaded.currentJob);
        observation.equipmentCount                = loaded.activeEquipment.entries.size();
        for (const bahamut::map::CharacterItemPackage& package : loaded.itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageKeyItems)
            {
                observation.keyItemCount = package.items.size();
                break;
            }
        }
    }
    observation.saves = SavedClassJobCalls(characterInterface.db);
    return observation;
}

struct EquippedCommandCall
{
    std::uint32_t characterId = 0;
    std::uint8_t  classId     = 0;
    std::uint16_t hotbarSlot  = 0;
    std::uint32_t commandId   = 0;
    std::uint32_t recastTime  = 0;
};

static std::vector<EquippedCommandCall> EquippedCommandCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<EquippedCommandCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kEquipCharacterHotbarSql))
    {
        EquippedCommandCall entry;
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
        entry.classId     = ParamAs<std::uint8_t>(call.params.at(1));
        entry.hotbarSlot  = ParamAs<std::uint16_t>(call.params.at(2));
        entry.commandId   = ParamAs<std::uint32_t>(call.params.at(3));
        entry.recastTime  = ParamAs<std::uint32_t>(call.params.at(4));
        calls.push_back(entry);
    }
    return calls;
}

TEST_CASE("Login runtime routes Lua quest state actions", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    character.scenarioQuests.push_back({ 2, 110001, "{}", (1U << 3), 5 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setFlag;
    setFlag.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag;
    setFlag.actorId        = questActorId;
    setFlag.questFlagIndex = 2;
    setFlag.questFlagValue = true;

    bahamut::map::MapLuaRuntimeAction clearFlag;
    clearFlag.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag;
    clearFlag.actorId        = questActorId;
    clearFlag.questFlagIndex = 3;
    clearFlag.questFlagValue = false;

    bahamut::map::MapLuaRuntimeAction ignoredFlag;
    ignoredFlag.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag;
    ignoredFlag.actorId        = questActorId;
    ignoredFlag.questFlagIndex = 32;
    ignoredFlag.questFlagValue = true;

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind       = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId    = questActorId;
    nextPhase.questPhase = 12;

    luaRuntime.runtimeActions = { setFlag, clearFlag, ignoredFlag, nextPhase };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest state setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest state stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*             session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterScenarioQuest* quest =
        session != nullptr && session->character.has_value() && !session->character->scenarioQuests.empty()
            ? &session->character->scenarioQuests[0]
            : nullptr;

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua quest state stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login Lua quest state actions should emit only phase projection");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25116, 110001, "login Lua quest nextPhase projection");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 3, "login Lua quest state actions should persist applied operations");
    BAHAMUT_REQUIRE((SavedScenarioQuestCalls(characterInterface.db)[0].characterId == 0x100 && SavedScenarioQuestCalls(characterInterface.db)[1].characterId == 0x100 && SavedScenarioQuestCalls(characterInterface.db)[2].characterId == 0x100), "login Lua quest state actions should persist for the character");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.questFlags == ((1U << 3) | (1U << 2)), "login Lua quest setQuestFlag true should persist set bit");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[1].quest.questFlags == (1U << 2), "login Lua quest setQuestFlag false should persist cleared bit");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[2].quest.currentPhase == 12, "login Lua quest nextPhase should persist current phase");
    BAHAMUT_REQUIRE((quest != nullptr && quest->currentPhase == 12), "login Lua quest nextPhase should update current phase");
    BAHAMUT_REQUIRE((quest != nullptr && (quest->questFlags & (1U << 2)) != 0), "login Lua quest setQuestFlag true should set bit");
    BAHAMUT_REQUIRE((quest != nullptr && (quest->questFlags & (1U << 3)) == 0), "login Lua quest setQuestFlag false should clear bit");
    BAHAMUT_REQUIRE((quest != nullptr && (quest->questFlags & (1U << 31)) == 0), "login Lua quest setQuestFlag should ignore bit indexes above range");
}

TEST_CASE("Login runtime routes Lua player add EXP", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classExperience.thm         = 200;
    character.classLevels.thm             = 1;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount          = 250;
    luaRuntime.runtimeActions = { addExp };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua AddExp setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua AddExp stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua AddExp stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "login Lua AddExp should ship exactly the skillPoint property and exp-earned battle-log row");

    const std::optional<PropertyView> skillPoint =
        FindProperty(result.clientSends[0], "charaWork.battleSave.skillPoint[21]");

    BAHAMUT_REQUIRE(SavedClassExperienceCalls(characterInterface.db).size() == 1, "login Lua AddExp should persist class experience once");
    BAHAMUT_REQUIRE(SavedClassExperienceCalls(characterInterface.db)[0].thm == 450, "login Lua AddExp should persist incremented thm experience");
    BAHAMUT_REQUIRE(SavedClassExperienceCalls(characterInterface.db)[0].pug == 0, "login Lua AddExp should leave unrelated class columns at zero");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->classExperience.thm == 450), "login Lua AddExp should update in-memory thm experience");
    BAHAMUT_REQUIRE((SavedClassLevelsCalls(characterInterface.db).empty() && SavedClassJobCalls(characterInterface.db).empty()), "login Lua AddExp below threshold should not persist a level");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorProperty), "login Lua AddExp should send SetActorProperty first");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x100, "login Lua AddExp skillPoint packet should source from the character actor");
    BAHAMUT_REQUIRE(skillPoint.has_value(), "login Lua AddExp should carry the skillPoint[21] property");
    BAHAMUT_REQUIRE((skillPoint.has_value() && ReadUInt32At(result.clientSends[0].payload, skillPoint->valueOffset) == 450U), "login Lua AddExp should write the new skillPoint value");
    BAHAMUT_REQUIRE((skillPoint.has_value() && PayloadMatchesString(result.clientSends[0], skillPoint->valueOffset + skillPoint->size + 1, "charaWork/battleStateForSelf")), "login Lua AddExp should target charaWork/battleStateForSelf");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::CommandResultX01), "login Lua AddExp should send the exp-earned CommandResultX01 row");
    BAHAMUT_REQUIRE(result.clientSends[1].header.sourceId == 0x100, "login Lua AddExp exp row should source from the character actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == 0x100, "login Lua AddExp exp row should target the earning character");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 250, "login Lua AddExp exp row should carry the applied gain");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33940, "login Lua AddExp exp row should carry the Thaumaturge exp text id");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultX01HitNumOffset) == 1, "login Lua AddExp exp row should carry hitNum 1");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U, "login Lua AddExp exp row should carry the no-motion message animation");
}

TEST_CASE("Login runtime Lua player add EXP crosses one level", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classExperience.thm         = 500;
    character.classLevels.thm             = 1;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount          = 250;
    luaRuntime.runtimeActions = { addExp };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> expRequest =
        BuildActorWorkUpdatePacket(0x100, 0x100, "charaWork/exp");

    BAHAMUT_REQUIRE((login.has_value() && expRequest.has_value()), "AddExp level-up setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "AddExp level-up stream should build");

    bahamut::map::MapRuntimeResult controlResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });

    // Page the exp group before the level-up so the rewind below has a cursor
    // to move; the reply lands outside the stream the assertions index.
    bahamut::map::MapRuntimeResult  primeResult = ProcessClientPacket(runtime, *expRequest);
    const bahamut::map::MapSession* primed      = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(primeResult.Succeeded(), "AddExp level-up exp paging request should process");
    BAHAMUT_REQUIRE((primed != nullptr && primed->charaExperienceStep == 0 && primed->charaExperiencePosition == bahamut::map::kCharaExperienceChunkSize), "AddExp level-up exp paging request should advance the paging cursor");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        std::move(controlResult),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "AddExp level-up stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 15, "AddExp level-up should ship level, potencial, the exp group, experience, growth, and attain packets");

    const std::optional<PropertyView> skillPoint =
        FindProperty(result.clientSends[11], "charaWork.battleSave.skillPoint[21]");
    const std::optional<PropertyView> mainSkillLevel =
        FindProperty(result.clientSends[5], "charaWork.parameterSave.state_mainSkillLevel");
    const std::optional<PropertyView> restRate =
        FindProperty(result.clientSends[14], "playerWork.restBonusExpRate");
    // C# LevelUp pairs the indexed skillLevel scalar with state_mainSkillLevel,
    // and the four charaWork/exp pages carry the array form behind it; which of
    // the two the client honours is unobserved, so both are asserted.
    const std::optional<PropertyView> scalarSkillLevel =
        FindProperty(result.clientSends[5], "charaWork.battleSave.skillLevel[21]");
    std::size_t expPages = 0;
    for (std::size_t index = 7; index < 11; ++index)
    {
        if (FindProperty(result.clientSends[index], "charaWork.battleSave.skillLevel").has_value() ||
            FindProperty(result.clientSends[index], "charaWork.battleSave.skillLevelCap").has_value())
        {
            ++expPages;
        }
    }
    constexpr std::size_t             kThmLevelOffset = 6 + 2 * 21;
    const std::optional<PropertyView> potencial =
        FindProperty(result.clientSends[6], "charaWork.battleSave.potencial");
    // Level 2 is a quarter of the way from base 1 at level 1 to base 2 at level 5.
    BAHAMUT_REQUIRE((potencial.has_value() && ReadUInt32At(result.clientSends[6].payload, potencial->valueOffset) == std::bit_cast<std::uint32_t>(1.25F) && PayloadMatchesString(result.clientSends[6], potencial->valueOffset + potencial->size + 1, "charaWork/potencial")), "AddExp level-up should resend potencial under charaWork/potencial");

    BAHAMUT_REQUIRE((SavedClassExperienceCalls(characterInterface.db).size() == 1 && SavedClassExperienceCalls(characterInterface.db)[0].thm == 180), "AddExp level-up should persist the 180 carry-over skill points");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->classExperience.thm == 180), "AddExp level-up should update in-memory carry-over");
    BAHAMUT_REQUIRE((SavedClassLevelsCalls(characterInterface.db).size() == 1 && SavedClassLevelsCalls(characterInterface.db)[0].thm == 2), "AddExp level-up should persist the new class level");
    BAHAMUT_REQUIRE(SavedClassJobCalls(characterInterface.db).empty(), "AddExp level-up should not persist a derived level snapshot");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->classLevels.thm == 2), "AddExp level-up should update in-memory class level");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->parameters.mainSkillLevel == 2), "AddExp level-up should update in-memory mainSkillLevel so the damage formula scales");
    BAHAMUT_REQUIRE((skillPoint.has_value() && ReadUInt32At(result.clientSends[11].payload, skillPoint->valueOffset) == 180U), "AddExp level-up skillPoint prop should carry the carry-over");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[12], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[12].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 250), "AddExp level-up earn row should carry the applied gain");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::SetActorProperty), "AddExp level-up level packet should be a SetActorProperty");
    BAHAMUT_REQUIRE((scalarSkillLevel.has_value() && ReadUInt16At(result.clientSends[5].payload, scalarSkillLevel->valueOffset) == 2), "AddExp level-up should send the scalar skillLevel C# pairs with state_mainSkillLevel");
    BAHAMUT_REQUIRE(expPages == bahamut::map::kCharaExperiencePageCount, "AddExp level-up should push the whole charaWork/exp group behind the level property");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[7].payload, kThmLevelOffset) == 2, "AddExp level-up exp group should carry the new level in the class slot");
    BAHAMUT_REQUIRE((mainSkillLevel.has_value() && ReadUInt16At(result.clientSends[5].payload, mainSkillLevel->valueOffset) == 2), "AddExp level-up should carry state_mainSkillLevel == 2");
    BAHAMUT_REQUIRE((mainSkillLevel.has_value() && PayloadMatchesString(result.clientSends[5], mainSkillLevel->valueOffset + mainSkillLevel->size + 1, "charaWork/stateForAll")), "AddExp level-up level prop should target charaWork/stateForAll");
    BAHAMUT_REQUIRE(FindProperty(result.clientSends[1], "charaWork.battleTemp.generalParameter[3]").has_value(), "AddExp level-up should project derived attributes");
    BAHAMUT_REQUIRE(FindProperty(result.clientSends[2], "charaWork.battleTemp.generalParameter[18]").has_value(), "AddExp level-up should project Defense");
    BAHAMUT_REQUIRE(FindProperty(result.clientSends[3], "charaWork.battleTemp.generalParameter[29]").has_value(), "AddExp level-up should refresh crafting and gathering stats");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[13], bahamut::protocol::MapServerOpcode::CommandResultX01), "AddExp level-up should send the attain-level CommandResultX01 row");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[13].payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33909, "AddExp level-up attain row should carry text id 33909");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[13].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 2, "AddExp level-up attain row should carry the new level");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[13].payload, bahamut::protocol::map::kCommandResultX01HitNumOffset) == 1, "AddExp level-up attain row should carry hitNum 1");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[13].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U, "AddExp level-up attain row should carry the no-motion message animation");
    BAHAMUT_REQUIRE((session != nullptr && session->charaExperienceStep == 0 && session->charaExperiencePosition == 0), "AddExp level-up should rewind the client's exp paging cursor");
    BAHAMUT_REQUIRE((restRate.has_value() && PayloadMatchesString(result.clientSends[14], restRate->valueOffset + sizeof(float) + 1, "playerWork/expBonus")), "AddExp level-up should publish the rested rate under playerWork/expBonus");
}

TEST_CASE("Level changes publish main skill level to visible peer", "[map][map-runtime-quest]")
{
    using namespace bahamut::map;

    CharacterCore character       = MakeCharacter();
    character.classExperience.thm = 500;
    character.classLevels.thm     = 1;
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Cnj, 5));
    character.hotbar.classId = character.parameters.mainSkill;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    SeededMapRuntime                                          runtime(zones, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    CharacterCore peerCharacter = dbInterface.db.character();
    peerCharacter.id            = 0x200;
    dbInterface.db.AddCharacter(std::move(peerCharacter));
    REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200));

    const auto event = BuildEventStartPacket(
        0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    REQUIRE(event.has_value());
    const auto update = BuildEventUpdatePacket(0x100, 0x200, 0x400, 0x500, 0, 2, { 0x0F });
    REQUIRE(update.has_value());

    std::vector<std::uint32_t> peerPotencials;
    const auto                 peerLevel = [&]() -> std::optional<std::uint16_t>
    {
        std::optional<std::uint16_t> level;
        peerPotencials.clear();
        for (const auto& packet : runtime.ProcessDrainPendingSends(0x200).clientSends)
        {
            const auto property = FindProperty(packet, "charaWork.parameterSave.state_mainSkillLevel");
            if (property.has_value() && packet.header.sourceId == 0x100)
            {
                level = ReadUInt16At(packet.payload, property->valueOffset);
            }
            const auto potencial = FindProperty(packet, "charaWork.battleSave.potencial");
            if (potencial.has_value() && packet.header.sourceId == 0x100 &&
                PayloadMatchesString(packet, potencial->valueOffset + potencial->size + 1, "charaWork/potencial"))
            {
                peerPotencials.push_back(ReadUInt32At(packet.payload, potencial->valueOffset));
            }
        }
        return level;
    };
    const auto run = [&](MapLuaRuntimeAction action)
    {
        REQUIRE(ProcessClientPacket(runtime, *event).Succeeded());
        luaRuntime.eventUpdateRuntimeActions = { action };
        REQUIRE(ProcessClientPacket(runtime, *update).Succeeded());
    };

    MapLuaRuntimeAction addExp;
    addExp.kind      = MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount = 250;
    run(addExp);
    const auto afterLevelUp = peerLevel();
    REQUIRE(afterLevelUp.has_value());
    CHECK(*afterLevelUp == 2);
    CHECK(peerPotencials == std::vector{ std::bit_cast<std::uint32_t>(1.25F) });

    MapLuaRuntimeAction changeClass;
    changeClass.kind          = MapLuaRuntimeActionKind::PlayerSetClassJob;
    changeClass.playerClassId = 23;
    run(changeClass);
    const auto afterClassSwap = peerLevel();
    REQUIRE(afterClassSwap.has_value());
    CHECK(*afterClassSwap == 5);
    CHECK(peerPotencials == std::vector{ std::bit_cast<std::uint32_t>(2.0F) });
}

TEST_CASE("Login runtime Lua player add EXP crosses multiple levels", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classExperience.thm         = 0;
    character.classLevels.thm             = 1;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount          = 2150;
    luaRuntime.runtimeActions = { addExp };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "AddExp multi-level setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "AddExp multi-level stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "AddExp multi-level stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 17, "AddExp multi-level should ship growth, the exp group, and one attain row per crossed level");

    BAHAMUT_REQUIRE((SavedClassExperienceCalls(characterInterface.db).size() == 1 && SavedClassExperienceCalls(characterInterface.db)[0].thm == 0), "AddExp multi-level should persist zero carry-over");
    BAHAMUT_REQUIRE((SavedClassLevelsCalls(characterInterface.db).size() == 1 && SavedClassLevelsCalls(characterInterface.db)[0].thm == 4), "AddExp multi-level should persist level 4");
    BAHAMUT_REQUIRE(SavedClassJobCalls(characterInterface.db).empty(), "AddExp multi-level should not persist a derived level snapshot");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->classLevels.thm == 4), "AddExp multi-level should update in-memory class level to 4");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->parameters.mainSkillLevel == 4), "AddExp multi-level should update in-memory mainSkillLevel to 4");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[13], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[13].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 2), "AddExp multi-level first attain row should be level 2 (oldest first)");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[14], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[14].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 3), "AddExp multi-level second attain row should be level 3");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[15], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[15].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 4), "AddExp multi-level third attain row should be level 4");
}

TEST_CASE("Login runtime Lua player add EXP level up grants command", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classExperience.thm         = 500;
    character.classLevels.thm             = 1;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount          = 250;
    luaRuntime.runtimeActions = { addExp };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    constexpr std::uint32_t         kThmLevel2Command = 27350;
    bahamut::map::CommandLevelIndex index;
    index.Add(bahamut::ClassId::Thm, 2, kThmLevel2Command);
    runtime.SetCommandLevelIndex(std::move(index));
    bahamut::map::BattleCommandSpec spec;
    spec.commandType   = bahamut::map::BattleCommandType::Ability;
    spec.recastSeconds = 15;
    RegisterAvailableCommand(runtime, kThmLevel2Command, spec);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "AddExp grant setup packets should build");
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "AddExp grant stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "AddExp grant stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 18, "AddExp grant should ship hotbar, level, potencial, the exp group, experience, growth, attain, and learn packets");

    const std::uint32_t packedCommand =
        bahamut::map::kCharacterHotbarCommandPrefix | kThmLevel2Command;
    const std::optional<PropertyView> command =
        FindProperty(result.clientSends[5], "charaWork.command[32]");
    const std::optional<PropertyView> recast =
        FindProperty(result.clientSends[6], "charaWork.parameterSave.commandSlot_recastTime[0]");
    const std::optional<PropertyView> mainSkillLevel =
        FindProperty(result.clientSends[7], "charaWork.parameterSave.state_mainSkillLevel");
    const std::optional<PropertyView> skillPoint =
        FindProperty(result.clientSends[13], "charaWork.battleSave.skillPoint[21]");

    BAHAMUT_REQUIRE((command.has_value() && ReadUInt32At(result.clientSends[5].payload, command->valueOffset) == packedCommand), "AddExp grant should push the masked command into hotbar slot 0 (commandBorder+0 == 32)");
    BAHAMUT_REQUIRE((recast.has_value() && ReadUInt32At(result.clientSends[6].payload, recast->valueOffset) == EquippedCommandCalls(characterInterface.db).front().recastTime), "AddExp grant commandDetailForSelf push should carry the persisted recast-end");
    BAHAMUT_REQUIRE((mainSkillLevel.has_value() && ReadUInt16At(result.clientSends[7].payload, mainSkillLevel->valueOffset) == 2), "AddExp grant should carry state_mainSkillLevel == 2 after the hotbar pushes");
    BAHAMUT_REQUIRE((skillPoint.has_value() && ReadUInt32At(result.clientSends[13].payload, skillPoint->valueOffset) == 180U), "AddExp grant skillPoint prop should carry the 180 carry-over");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[14], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[14].payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33940), "AddExp grant earn row should carry the Thaumaturge exp text id");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[15].payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33909 && ReadUInt16At(result.clientSends[15].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 2), "AddExp grant attain row should be 33909 level 2");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[16].payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33926 && ReadUInt16At(result.clientSends[16].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == kThmLevel2Command), "AddExp grant learn row should be 33926 with amount == command id");
    BAHAMUT_REQUIRE((ReadUInt32At(result.clientSends[14].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U && ReadUInt32At(result.clientSends[15].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U && ReadUInt32At(result.clientSends[16].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U), "AddExp grant earn, attain and learn rows should carry the no-motion message animation");
    BAHAMUT_REQUIRE((EquippedCommandCalls(characterInterface.db).size() == 1 && EquippedCommandCalls(characterInterface.db)[0].characterId == 0x100 && EquippedCommandCalls(characterInterface.db)[0].classId == 22 && EquippedCommandCalls(characterInterface.db)[0].hotbarSlot == 0 && EquippedCommandCalls(characterInterface.db)[0].commandId == kThmLevel2Command), "AddExp grant should persist EquipCommand for character 0x100 class 22 slot 0");
    BAHAMUT_REQUIRE((EquippedCommandCalls(characterInterface.db).size() == 1 && EquippedCommandCalls(characterInterface.db)[0].recastTime != 0), "AddExp grant should persist a nonzero recast-end so the fresh skill starts cooling");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].hotbarSlot == 0 && session->character->hotbar.entries[0].commandId == kThmLevel2Command && session->character->hotbar.entries[0].recastTime == EquippedCommandCalls(characterInterface.db).front().recastTime), "AddExp grant should mirror the equip in the in-memory hotbar with the persisted recast-end");
}

// A quest row gated on the class level has no other producer than the
// end-of-request derive, so a level-up must run it once and a flat gain never.
TEST_CASE("Login runtime Lua player add EXP level up refreshes quest ENPCs", "[map][map-runtime-quest]")
{
    const auto refreshCalls = [](std::uint32_t expAmount, std::size_t& calls, bool& flagLeft) -> void
    {
        bahamut::map::CharacterCore character = MakeCharacter();
        character.classExperience.thm         = 500;
        character.classLevels.thm             = 1;

        bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
        bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
        FakeMapLuaRuntime                                         luaRuntime;
        luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

        bahamut::map::MapLuaRuntimeAction addExp;
        addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
        addExp.expAmount          = expAmount;
        luaRuntime.runtimeActions = { addExp };

        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
        runtime.SetLevelGrowth(MakeTestLevelGrowth());

        std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    bytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        BAHAMUT_REQUIRE(bytes.has_value(), "AddExp refresh stream should build");

        const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *bytes);
        const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE((result.Succeeded() && session != nullptr), "AddExp refresh stream should process");
        calls    = luaRuntime.refreshQuestEnpcsCalls;
        flagLeft = session->pendingQuestEnpcRefresh;
    };

    std::size_t flatCalls    = 0;
    std::size_t leveledCalls = 0;
    bool        flatFlag     = true;
    bool        leveledFlag  = true;
    refreshCalls(1, flatCalls, flatFlag);
    refreshCalls(250, leveledCalls, leveledFlag);
    BAHAMUT_REQUIRE(leveledCalls == flatCalls + 1, "a level-up should re-derive the owned-quest ENpcs exactly once more than a flat gain");
    BAHAMUT_REQUIRE((!flatFlag && !leveledFlag), "the end-of-request pass should clear the quest ENpc refresh flag");
}

TEST_CASE("Login runtime Lua player add EXP full bar learns without equip", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classExperience.thm         = 500;
    character.classLevels.thm             = 1;
    character.hotbar.classId              = character.parameters.mainSkill;
    for (std::uint16_t slot = 0; slot < 30; ++slot)
    {
        character.hotbar.entries.push_back(
            bahamut::map::CharacterHotbarEntry{ slot, static_cast<std::uint32_t>(10000 + slot), 0 });
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount          = 250;
    luaRuntime.runtimeActions = { addExp };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    constexpr std::uint32_t         kThmLevel2Command = 27350;
    bahamut::map::CommandLevelIndex index;
    index.Add(bahamut::ClassId::Thm, 2, kThmLevel2Command);
    runtime.SetCommandLevelIndex(std::move(index));
    RegisterAvailableCommand(runtime, kThmLevel2Command, bahamut::map::BattleCommandSpec{});

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "AddExp full-bar stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "AddExp full-bar stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 17, "AddExp full-bar should ship level, potencial, the exp group, experience, growth, the acquired byte, attain, and learn packets");

    bool anyCommandPush = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        if (FindProperty(packet, "charaWork.command[32]").has_value())
        {
            anyCommandPush = true;
        }
    }

    BAHAMUT_REQUIRE(EquippedCommandCalls(characterInterface.db).empty(), "a full hotbar should never persist an EquipCommand");
    BAHAMUT_REQUIRE(!anyCommandPush, "a full hotbar should push no charaWork.command hotbar-slot update");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[14].payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33909 && ReadUInt16At(result.clientSends[14].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == 2), "AddExp full-bar attain row should be 33909 level 2");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[15].payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33926 && ReadUInt16At(result.clientSends[15].payload, bahamut::protocol::map::kCommandResultX01AmountOffset) == kThmLevel2Command), "AddExp full-bar should still emit the 33926 learn row");
}

TEST_CASE("Login runtime Lua player add EXP write failure learns without equip", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classExperience.thm         = 500;
    character.classLevels.thm             = 1;
    character.hotbar.classId              = character.parameters.mainSkill;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kEquipCharacterHotbarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount          = 250;
    luaRuntime.runtimeActions = { addExp };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    constexpr std::uint32_t         kThmLevel2Command = 27350;
    bahamut::map::CommandLevelIndex index;
    index.Add(bahamut::ClassId::Thm, 2, kThmLevel2Command);
    runtime.SetCommandLevelIndex(std::move(index));
    RegisterAvailableCommand(runtime, kThmLevel2Command, bahamut::map::BattleCommandSpec{});

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "AddExp write-failure stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    bool acquired = false;
    bool learned  = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        const std::optional<PropertyView> property =
            FindProperty(packet, "charaWork.commandAcquired[1350]");
        acquired = acquired ||
                   (property.has_value() &&
                    ReadUInt8At(packet.payload, property->valueOffset) == 1);
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01))
        {
            learned = learned ||
                      (ReadUInt16At(
                           packet.payload,
                           bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33926 &&
                       ReadUInt16At(
                           packet.payload,
                           bahamut::protocol::map::kCommandResultX01AmountOffset) ==
                           kThmLevel2Command);
        }
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "AddExp should remain successful when automatic hotbar persistence fails");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->classLevels.thm == 2), "AddExp write failure should retain the learned level");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.empty()), "AddExp write failure should leave the in-memory hotbar unchanged");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching("ROLLBACK").size() == 1, "AddExp write failure should roll back the hotbar transaction");
    BAHAMUT_REQUIRE(acquired, "AddExp write failure should still project the acquired byte");
    BAHAMUT_REQUIRE(learned, "AddExp write failure should still emit the learn row");
}

TEST_CASE("Login runtime Lua player set bonus point allocation persists and updates memory", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classLevels.thm             = 17;
    const bahamut::map::MapLuaRuntimeAction action =
        MakeBonusPointAction(22, 2, 3, 1, 0, 0, 0);
    const BonusPointRuntimeObservation observation =
        RunBonusPointRuntimeAction(std::move(character), action);

    BAHAMUT_REQUIRE(observation.result.Succeeded(), "PlayerSetBonusPointAllocation valid stream should process");
    BAHAMUT_REQUIRE(observation.allocation.has_value(), "PlayerSetBonusPointAllocation valid stream should keep character");
    BAHAMUT_REQUIRE(observation.saves.size() == 1, "PlayerSetBonusPointAllocation valid stream should persist once");

    const auto&                       save = observation.saves.front();
    const std::optional<PropertyView> remain =
        observation.result.clientSends.size() >= 5
            ? FindProperty(observation.result.clientSends[4], "playerWork.isRemainBonusPoint")
            : std::nullopt;
    BAHAMUT_REQUIRE(save.params.size() == 14, "PlayerSetBonusPointAllocation valid save should bind insert and update values");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(save.params[0]) == 0x100 && ParamAs<std::uint8_t>(save.params[1]) == 22), "PlayerSetBonusPointAllocation valid save should bind character and class");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(save.params[2]) == 2 && ParamAs<std::uint32_t>(save.params[3]) == 3 && ParamAs<std::uint32_t>(save.params[4]) == 1 && ParamAs<std::uint32_t>(save.params[5]) == 0 && ParamAs<std::uint32_t>(save.params[6]) == 0 && ParamAs<std::uint32_t>(save.params[7]) == 0), "PlayerSetBonusPointAllocation valid save should bind all spent values");
    BAHAMUT_REQUIRE((observation.allocation->strength == 2 && observation.allocation->vitality == 3 && observation.allocation->dexterity == 1 && observation.allocation->intelligence == 0 && observation.allocation->mind == 0 && observation.allocation->piety == 0), "PlayerSetBonusPointAllocation valid stream should update memory");
    BAHAMUT_REQUIRE((observation.parameters.has_value() && observation.parameters->strength == 51 && observation.parameters->vitality == 54 && observation.parameters->dexterity == 53), "PlayerSetBonusPointAllocation should recalculate derived attributes");
    BAHAMUT_REQUIRE((observation.result.clientSends.size() == 5 && FindProperty(observation.result.clientSends[1], "charaWork.battleTemp.generalParameter[3]").has_value()), "PlayerSetBonusPointAllocation should project derived attributes");
    BAHAMUT_REQUIRE(FindProperty(observation.result.clientSends[2], "charaWork.battleTemp.generalParameter[18]").has_value(), "PlayerSetBonusPointAllocation should project Defense");
    BAHAMUT_REQUIRE((remain.has_value() && ReadUInt8At(observation.result.clientSends[4].payload, remain->valueOffset) == 1), "PlayerSetBonusPointAllocation with budget left should set isRemainBonusPoint 1");
    BAHAMUT_REQUIRE(PayloadMatchesString(observation.result.clientSends[4], remain->valueOffset + remain->size + 1, "playerWork/consoleTray"), "isRemainBonusPoint should close under playerWork/consoleTray");
    BAHAMUT_REQUIRE(!FindProperty(observation.result.clientSends[1], "playerWork.isRemainBonusPoint").has_value(), "the battleParameter group should not carry isRemainBonusPoint");
    BAHAMUT_REQUIRE(observation.deletes.empty(), "PlayerSetBonusPointAllocation valid stream should not delete");
}

TEST_CASE("Login runtime Lua player set bonus point allocation full spend clears remain flag", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    // MakeBonusPointPolicyGrowth caps each stat at 5 and the budget at 10, so
    // 5 + 5 spends the whole budget without exceeding either per-stat cap.
    const bahamut::map::MapLuaRuntimeAction action =
        MakeBonusPointAction(22, 5, 5, 0, 0, 0, 0);
    const BonusPointRuntimeObservation observation =
        RunBonusPointRuntimeAction(std::move(character), action);

    BAHAMUT_REQUIRE(observation.result.Succeeded(), "PlayerSetBonusPointAllocation full-spend stream should process");
    BAHAMUT_REQUIRE(observation.result.clientSends.size() == 5, "PlayerSetBonusPointAllocation full-spend stream should project attributes");

    const std::optional<PropertyView> remain = FindProperty(
        observation.result.clientSends[4], "playerWork.isRemainBonusPoint");
    BAHAMUT_REQUIRE((remain.has_value() && ReadUInt8At(observation.result.clientSends[4].payload, remain->valueOffset) == 0), "PlayerSetBonusPointAllocation with the whole budget spent should clear isRemainBonusPoint");
    BAHAMUT_REQUIRE(PayloadMatchesString(observation.result.clientSends[4], remain->valueOffset + remain->size + 1, "playerWork/consoleTray"), "a cleared isRemainBonusPoint should close under playerWork/consoleTray");
}

// The zone-in init stream carries the flag from the session budget, so a
// character with points to spend logs in with it set.
TEST_CASE("Login runtime zone in carries remain bonus point flag", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    runtime.SetLevelGrowth(MakeBonusPointPolicyGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "bonus point login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    std::optional<std::uint8_t> flag;
    for (const bahamut::protocol::SubPacket& packet : result.zoneInClientSends)
    {
        const std::optional<PropertyView> property =
            FindProperty(packet, "playerWork.isRemainBonusPoint");
        if (property.has_value())
        {
            flag = ReadUInt8At(packet.payload, property->valueOffset);
        }
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "bonus point login stream should process");
    BAHAMUT_REQUIRE((flag.has_value() && *flag == 1), "zone-in should carry isRemainBonusPoint 1 for a level 17 character with an unspent budget");
}

TEST_CASE("Login runtime Lua player set bonus point allocation zero deletes", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classLevels.thm             = 17;
    const bahamut::map::MapLuaRuntimeAction action =
        MakeBonusPointAction(22, 0, 0, 0, 0, 0, 0);
    const BonusPointRuntimeObservation observation =
        RunBonusPointRuntimeAction(std::move(character), action);

    BAHAMUT_REQUIRE(observation.result.Succeeded(), "PlayerSetBonusPointAllocation zero stream should process");
    BAHAMUT_REQUIRE(observation.allocation.has_value(), "PlayerSetBonusPointAllocation zero stream should keep character");
    BAHAMUT_REQUIRE(observation.deletes.size() == 1, "PlayerSetBonusPointAllocation zero stream should delete once");

    const auto& deletion = observation.deletes.front();
    BAHAMUT_REQUIRE(deletion.params.size() == 2, "PlayerSetBonusPointAllocation zero delete should bind character and class");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(deletion.params[0]) == 0x100 && ParamAs<std::uint8_t>(deletion.params[1]) == 22), "PlayerSetBonusPointAllocation zero delete should target active class");
    BAHAMUT_REQUIRE(observation.saves.empty(), "PlayerSetBonusPointAllocation zero stream should not upsert");
    BAHAMUT_REQUIRE(observation.allocation->AllZero(), "PlayerSetBonusPointAllocation zero stream should keep zero memory");
}

TEST_CASE("Login runtime Lua player set bonus point allocation rejects cap excess", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character          = MakeCharacter();
    character.classLevels.thm                      = 17;
    const BonusPointRuntimeObservation observation = RunBonusPointRuntimeAction(
        std::move(character), MakeBonusPointAction(22, 6, 0, 0, 0, 0, 0));

    BAHAMUT_REQUIRE(!observation.result.Succeeded(), "PlayerSetBonusPointAllocation cap excess should fail");
    BAHAMUT_REQUIRE(observation.result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "PlayerSetBonusPointAllocation cap excess should report Lua failure");
    BAHAMUT_REQUIRE((observation.saves.empty() && observation.deletes.empty()), "PlayerSetBonusPointAllocation cap excess should not persist");
    BAHAMUT_REQUIRE((observation.allocation.has_value() && observation.allocation->AllZero()), "PlayerSetBonusPointAllocation cap excess should leave memory unchanged");
}

TEST_CASE("Login runtime Lua player set bonus point allocation rejects overspend", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character          = MakeCharacter();
    character.classLevels.thm                      = 17;
    const BonusPointRuntimeObservation observation = RunBonusPointRuntimeAction(
        std::move(character), MakeBonusPointAction(22, 5, 5, 5, 5, 5, 5));

    BAHAMUT_REQUIRE(!observation.result.Succeeded(), "PlayerSetBonusPointAllocation overspend should fail");
    BAHAMUT_REQUIRE(observation.result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "PlayerSetBonusPointAllocation overspend should report Lua failure");
    BAHAMUT_REQUIRE((observation.saves.empty() && observation.deletes.empty()), "PlayerSetBonusPointAllocation overspend should not persist");
    BAHAMUT_REQUIRE((observation.allocation.has_value() && observation.allocation->AllZero()), "PlayerSetBonusPointAllocation overspend should leave memory unchanged");
}

TEST_CASE("Login runtime Lua player set bonus point allocation rejects decrease", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character          = MakeCharacter();
    character.classLevels.thm                      = 17;
    character.attributeAllocation.strength         = 1;
    const BonusPointRuntimeObservation observation = RunBonusPointRuntimeAction(
        std::move(character), MakeBonusPointAction(22, 0, 0, 0, 0, 0, 0));

    BAHAMUT_REQUIRE(!observation.result.Succeeded(), "PlayerSetBonusPointAllocation decrease should fail");
    BAHAMUT_REQUIRE(observation.result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "PlayerSetBonusPointAllocation decrease should report Lua failure");
    BAHAMUT_REQUIRE((observation.saves.empty() && observation.deletes.empty()), "PlayerSetBonusPointAllocation decrease should not persist");
    BAHAMUT_REQUIRE((observation.allocation.has_value() && observation.allocation->strength == 1), "PlayerSetBonusPointAllocation decrease should leave memory unchanged");
}

TEST_CASE("Login runtime Lua player set bonus point allocation rejects wrong active class", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character          = MakeCharacter();
    character.classLevels.thm                      = 17;
    const BonusPointRuntimeObservation observation = RunBonusPointRuntimeAction(
        std::move(character), MakeBonusPointAction(23, 1, 0, 0, 0, 0, 0));

    BAHAMUT_REQUIRE(!observation.result.Succeeded(), "PlayerSetBonusPointAllocation wrong class should fail");
    BAHAMUT_REQUIRE(observation.result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "PlayerSetBonusPointAllocation wrong class should report Lua failure");
    BAHAMUT_REQUIRE((observation.saves.empty() && observation.deletes.empty()), "PlayerSetBonusPointAllocation wrong class should not persist");
    BAHAMUT_REQUIRE((observation.allocation.has_value() && observation.allocation->AllZero()), "PlayerSetBonusPointAllocation wrong class should leave memory unchanged");
}

TEST_CASE("Login runtime Lua player set bonus point allocation rejects missing policy", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character          = MakeCharacter();
    character.classLevels.thm                      = 9;
    const BonusPointRuntimeObservation observation = RunBonusPointRuntimeAction(
        std::move(character), MakeBonusPointAction(22, 1, 0, 0, 0, 0, 0));

    BAHAMUT_REQUIRE(!observation.result.Succeeded(), "PlayerSetBonusPointAllocation missing policy should fail");
    BAHAMUT_REQUIRE(observation.result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "PlayerSetBonusPointAllocation missing policy should report Lua failure");
    BAHAMUT_REQUIRE((observation.saves.empty() && observation.deletes.empty()), "PlayerSetBonusPointAllocation missing policy should not persist");
    BAHAMUT_REQUIRE((observation.allocation.has_value() && observation.allocation->AllZero()), "PlayerSetBonusPointAllocation missing policy should leave memory unchanged");
}

TEST_CASE("Login runtime Lua player set bonus point allocation persistence failure leaves RAM unchanged", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character          = MakeCharacter();
    character.classLevels.thm                      = 17;
    const BonusPointRuntimeObservation observation = RunBonusPointRuntimeAction(
        std::move(character), MakeBonusPointAction(22, 1, 0, 0, 0, 0, 0), true);

    BAHAMUT_REQUIRE(!observation.result.Succeeded(), "PlayerSetBonusPointAllocation persistence failure should fail");
    BAHAMUT_REQUIRE(observation.result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "PlayerSetBonusPointAllocation persistence failure should report Lua failure");
    BAHAMUT_REQUIRE(observation.result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "PlayerSetBonusPointAllocation persistence failure should preserve repository error");
    BAHAMUT_REQUIRE(observation.saves.size() == 1, "PlayerSetBonusPointAllocation persistence failure should attempt one save");
    BAHAMUT_REQUIRE((observation.allocation.has_value() && observation.allocation->AllZero()), "PlayerSetBonusPointAllocation persistence failure should leave memory unchanged");
    BAHAMUT_REQUIRE(observation.deletes.empty(), "PlayerSetBonusPointAllocation persistence failure should not delete");
}

TEST_CASE("Login runtime Lua player change job supports soul policies", "[map][map-runtime-quest]")
{
    for (const bahamut::map::CharacterJobPolicy& policy :
         bahamut::map::kCharacterJobPolicies)
    {
        bahamut::map::CharacterCore character = MakeCharacter();
        character.parameters.mainSkill        = policy.classId;
        character.currentJob                  = bahamut::kNoClassId;
        AddSoulItem(character, policy.soulItemId);
        GrantJobUnlock(character, policy);

        const ChangeJobRuntimeObservation observation =
            RunChangeJobRuntimeAction(std::move(character), 1);
        const bool sentJobUpdate = std::any_of(
            observation.result.clientSends.begin(),
            observation.result.clientSends.end(),
            [](const bahamut::protocol::SubPacket& packet)
            {
                return HasOpcode(
                    packet,
                    bahamut::protocol::MapServerOpcode::SetCurrentJob);
            });

        BAHAMUT_REQUIRE(observation.result.Succeeded(), "PlayerChangeJob should activate every supported Soul policy");
        BAHAMUT_REQUIRE(observation.currentJob == bahamut::ClassIdValue(policy.jobId), "PlayerChangeJob should set the policy job");
        BAHAMUT_REQUIRE((observation.saves.size() == 1 && observation.saves[0].classId == bahamut::ClassIdValue<std::uint8_t>(policy.classId) && observation.saves[0].jobId == bahamut::ClassIdValue<std::uint8_t>(policy.jobId)), "PlayerChangeJob should persist the base class and job");
        BAHAMUT_REQUIRE(sentJobUpdate, "PlayerChangeJob should send the current-job update");
        BAHAMUT_REQUIRE((observation.keyItemCount == 1 && observation.equipmentCount == 0), "PlayerChangeJob should retain the Soul as a key item without equipment operation");
    }
}

TEST_CASE("Job change updates visible peer", "[map][map-runtime-quest]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    using bahamut::protocol::SubPacket;

    CharacterCore character        = MakeCharacter();
    character.parameters.mainSkill = bahamut::ClassId::Thm;
    character.currentJob           = bahamut::kNoClassId;
    character.playTime             = 1;
    AddSoulItem(character, 2000207);
    const CharacterJobPolicy* policy = FindCharacterJobPolicy(bahamut::ClassId::Thm);
    REQUIRE(policy != nullptr);
    GrantJobUnlock(character, *policy);

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    SeededMapRuntime                                          runtime(zones, luaRuntime);
    CharacterCore                                             peerCharacter = dbInterface.db.character();
    peerCharacter.id                                                        = 0x200;
    dbInterface.db.AddCharacter(std::move(peerCharacter));
    INFO("Class 22 with stone 2000207 and unlock 111261; two visible peers and excluded receivers");
    REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200));
    for (const std::uint32_t id : std::array<std::uint32_t, 3>{ 0x300, 0x400, 0x500 })
    {
        PrimeSecondSession(dbInterface.db, runtime, id);
        const auto arrived = BuildZoneInCompletePacket(id, 1);
        REQUIRE(arrived.has_value());
        REQUIRE(ProcessClientPacket(runtime, *arrived).Succeeded());
    }
    auto* owner   = runtime.Sessions().GetSession(0x100);
    auto* unknown = runtime.Sessions().GetSession(0x400);
    auto* locked  = runtime.Sessions().GetSession(0x500);
    REQUIRE(owner != nullptr);
    REQUIRE(owner->character.has_value());
    REQUIRE(unknown != nullptr);
    REQUIRE(locked != nullptr);
    unknown->knownPlayerActorIds.clear();
    locked->updatesLocked = true;

    const auto event = BuildEventStartPacket(
        0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    REQUIRE(event.has_value());
    const auto update = BuildEventUpdatePacket(0x100, 0x200, 0x400, 0x500, 0, 2, { 0x0F });
    REQUIRE(update.has_value());
    for (const std::uint32_t id : std::array<std::uint32_t, 5>{ 0x100, 0x200, 0x300, 0x400, 0x500 })
    {
        static_cast<void>(runtime.ProcessDrainPendingSends(id));
    }

    const auto request = [&](std::uint8_t mode)
    {
        // Each completed update closes its event, so every request starts one.
        REQUIRE(ProcessClientPacket(runtime, *event).Succeeded());
        MapLuaRuntimeAction action;
        action.kind                          = MapLuaRuntimeActionKind::PlayerChangeJob;
        action.playerJobMode                 = mode;
        luaRuntime.eventUpdateRuntimeActions = { action };
        return ProcessClientPacket(runtime, *update);
    };
    const auto requireJobPacket = [](const SubPacket& packet, std::uint32_t receiver, std::uint8_t expectedJob)
    {
        INFO("0x01A4 for actor 0x100 to receiver " << receiver << ", job " << static_cast<unsigned>(expectedJob));
        REQUIRE(HasOpcode(packet, MapServerOpcode::SetCurrentJob));
        REQUIRE(packet.header.sourceId == 0x100);
        REQUIRE(packet.header.targetId == receiver);
        REQUIRE(packet.payload.size() == 8);
        REQUIRE(packet.payload[0] == expectedJob);
        for (std::size_t offset = 1; offset < 8; ++offset)
        {
            INFO("opaque payload byte " << offset);
            REQUIRE(packet.payload[offset] == 0);
        }
    };
    const auto requireEffectPacket = [](const SubPacket& packet, std::uint32_t receiver, std::uint32_t selector)
    {
        INFO("0x00DA effect for actor 0x100 to receiver " << receiver);
        REQUIRE(HasOpcode(packet, MapServerOpcode::Unknown0xDA));
        REQUIRE(packet.header.sourceId == 0x100);
        REQUIRE(packet.header.targetId == receiver);
        REQUIRE(ReadUInt32At(packet.payload, 0) == selector);
    };
    const auto requireDelivery = [&](const MapRuntimeResult& result, std::uint8_t expectedJob)
    {
        REQUIRE(result.Succeeded());
        const auto isJob = [](const SubPacket& packet)
        {
            return HasOpcode(packet, MapServerOpcode::SetCurrentJob);
        };
        INFO("Requester receives exactly one active-state update");
        REQUIRE(std::count_if(result.clientSends.begin(), result.clientSends.end(), isJob) == 1);
        const auto self = std::find_if(result.clientSends.begin(), result.clientSends.end(), isJob);
        REQUIRE(self != result.clientSends.end());
        requireJobPacket(*self, 0x100, expectedJob);
        // Black Mage plays the bank-43 effect; giving the job up plays the release effect.
        const std::uint32_t selector = expectedJob == 0 ? 0x04001030U : 0x0400002BU;
        const auto          isEffect = [](const SubPacket& packet)
        {
            return HasOpcode(packet, MapServerOpcode::Unknown0xDA);
        };
        INFO("Requester sees the job-change effect once");
        REQUIRE(std::count_if(result.clientSends.begin(), result.clientSends.end(), isEffect) == 1);
        requireEffectPacket(*std::find_if(result.clientSends.begin(), result.clientSends.end(), isEffect), 0x100, selector);
        for (const std::uint32_t peerId : std::array<std::uint32_t, 2>{ 0x200, 0x300 })
        {
            INFO("Visible peer " << peerId << " gets actor job state and the effect, without owner command layout");
            const auto peer = runtime.ProcessDrainPendingSends(peerId);
            REQUIRE(peer.clientSends.size() == 2);
            requireJobPacket(peer.clientSends[0], peerId, expectedJob);
            requireEffectPacket(peer.clientSends[1], peerId, selector);
            REQUIRE(runtime.ProcessDrainPendingSends(peerId).clientSends.empty());
        }
        INFO("No duplicate owner delivery or update for a client without the actor");
        REQUIRE(runtime.ProcessDrainPendingSends(0x100).clientSends.empty());
        REQUIRE(runtime.ProcessDrainPendingSends(0x400).clientSends.empty());
        REQUIRE(runtime.ProcessDrainPendingSends(0x500).clientSends.empty());
        REQUIRE(bahamut::ClassIdValue<std::uint8_t>(owner->character->currentJob) == expectedJob);
        REQUIRE(owner->character->parameters.mainSkill == bahamut::ClassId::Thm);
    };
    const auto requireSilence = [&](const MapRuntimeResult& result, std::size_t saveCount, std::uint8_t expectedJob)
    {
        REQUIRE(!result.Succeeded());
        INFO("Only the EndEvent that releases the requester may be sent");
        REQUIRE(result.clientSends.size() <= 1);
        REQUIRE(std::all_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                            {
                                return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                            }));
        REQUIRE(result.zoneInClientSends.empty());
        for (const std::uint32_t id : std::array<std::uint32_t, 5>{ 0x100, 0x200, 0x300, 0x400, 0x500 })
        {
            INFO("Silent receiver " << id);
            REQUIRE(runtime.ProcessDrainPendingSends(id).clientSends.empty());
        }
        REQUIRE(SavedClassJobCalls(dbInterface.db).size() == saveCount);
        REQUIRE(bahamut::ClassIdValue<std::uint8_t>(owner->character->currentJob) == expectedJob);
    };

    INFO("Accepted activation publishes Black Mage 26 to the owner and every visible peer");
    const auto activated = request(1);
    requireDelivery(activated, 26);
    auto saves = SavedClassJobCalls(dbInterface.db);
    REQUIRE(saves.size() == 1);
    REQUIRE(saves[0].characterId == 0x100);
    REQUIRE(saves[0].classId == 22);
    REQUIRE(saves[0].jobId == 26);

    INFO("Repeated activation must not save or notify either audience");
    requireSilence(request(1), 1, 26);

    INFO("Accepted removal publishes zero to both audiences");
    const auto removed = request(2);
    requireDelivery(removed, 0);
    saves = SavedClassJobCalls(dbInterface.db);
    REQUIRE(saves.size() == 2);
    REQUIRE(saves[1].characterId == 0x100);
    REQUIRE(saves[1].classId == 22);
    REQUIRE(saves[1].jobId == 0);

    INFO("Repeated removal must not save or notify either audience");
    requireSilence(request(2), 2, 0);

    INFO("A refused activation with no stone tells the owner why and stays silent to peers");
    auto* keys = ::FindCharacterItemPackage(*owner->character, kCharacterItemPackageKeyItems);
    REQUIRE(keys != nullptr);
    keys->items.clear();
    const auto refused = request(1);
    REQUIRE(!refused.Succeeded());
    // The failed Lua action closes its event; nothing else reaches the owner here.
    REQUIRE(refused.clientSends.size() == 1);
    REQUIRE(HasOpcode(refused.clientSends[0], MapServerOpcode::EndEvent));
    const auto refusalNote = runtime.ProcessDrainPendingSends(0x100);
    REQUIRE(refusalNote.clientSends.size() == 1);
    REQUIRE(HasOpcode(refusalNote.clientSends[0], MapServerOpcode::SendMessage));
    for (const std::uint32_t id : std::array<std::uint32_t, 4>{ 0x200, 0x300, 0x400, 0x500 })
    {
        REQUIRE(runtime.ProcessDrainPendingSends(id).clientSends.empty());
    }
    REQUIRE(SavedClassJobCalls(dbInterface.db).size() == 2);
    REQUIRE(owner->character->currentJob == bahamut::kNoClassId);

    INFO("Failed persistence must not publish the pending job packet to peers");
    AddSoulItem(*owner->character, 2000207);
    dbInterface.db.onFailure(std::string(kSavePlayerClassJobSql), 1);
    const auto failed = request(1);
    REQUIRE(failed.characterRepositoryError == CharacterRepositoryError::QueryFailed);
    requireSilence(failed, 3, 0);
}

TEST_CASE("Change job rejects zero stack stone", "[map][map-runtime-quest]")
{
    const std::uint8_t mode = GENERATE(std::uint8_t{ 0 }, std::uint8_t{ 1 });
    // One unlocked Thaumaturge drives the runtime; the package test covers all stones.
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel   = 30;
    character.classLevels.thm             = 30;
    character.currentJob                  = bahamut::kNoClassId;
    character.completedQuests.push_back(111261);
    character.playTime = 1;

    bahamut::map::CharacterItemPackage* keyItems =
        ::FindCharacterItemPackage(character, bahamut::map::kCharacterItemPackageKeyItems);
    REQUIRE(keyItems != nullptr);
    keyItems->items.push_back({ 5001, 2000207, 0, 1 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    const bahamut::map::CharacterItemPackage*                 seededKeyItems =
        ::FindCharacterItemPackage(characterInterface.db.character(), bahamut::map::kCharacterItemPackageKeyItems);
    REQUIRE(seededKeyItems != nullptr);
    REQUIRE(seededKeyItems->items.size() == 1);
    const std::uint64_t stoneInstanceId = seededKeyItems->items[0].serverItemId;

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction action;
    action.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeJob;
    action.playerJobMode      = mode;
    luaRuntime.runtimeActions = { action };

    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const bahamut::map::CharacterCore& loaded = *session->character;

    INFO("Activation mode " << static_cast<unsigned>(mode) << " has class 22 at level 30 and unlock quest 111261; stone 2000207 has quantity 0");
    REQUIRE(!result.Succeeded());
    REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
    REQUIRE(SavedClassJobCalls(characterInterface.db).empty());
    REQUIRE(std::none_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetCurrentJob);
        }));

    INFO("Refusal leaves the base class, job, inventory and equipment unchanged");
    REQUIRE(loaded.currentJob == bahamut::kNoClassId);
    REQUIRE(loaded.parameters.mainSkill == bahamut::ClassId::Thm);
    REQUIRE(loaded.parameters.mainSkillLevel == 30);
    REQUIRE(loaded.classLevels.thm == 30);
    REQUIRE(std::find(loaded.completedQuests.begin(), loaded.completedQuests.end(), 111261) !=
            loaded.completedQuests.end());
    REQUIRE(loaded.activeEquipment.entries.empty());
    const bahamut::map::CharacterItemPackage* loadedKeyItems =
        ::FindCharacterItemPackage(loaded, bahamut::map::kCharacterItemPackageKeyItems);
    REQUIRE(loadedKeyItems != nullptr);
    REQUIRE(loadedKeyItems->items.size() == 1);
    REQUIRE(loadedKeyItems->items[0].serverItemId == stoneInstanceId);
    REQUIRE(loadedKeyItems->items[0].itemId == 2000207);
    REQUIRE(loadedKeyItems->items[0].quantity == 0);
}

TEST_CASE("Login runtime Lua player change job deactivates with soul", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassId::Mrd;
    character.parameters.mainSkillLevel   = 1;
    character.currentJob                  = bahamut::ClassId::War;
    static_cast<void>(character.classLevels.SetLevelForClassId(
        bahamut::ClassId::Mrd,
        1));
    AddSoulItem(character, 2000203);

    const ChangeJobRuntimeObservation observation =
        RunChangeJobRuntimeAction(std::move(character), 2);
    BAHAMUT_REQUIRE(observation.result.Succeeded(), "PlayerChangeJob should deactivate the matching job with its Soul");
    BAHAMUT_REQUIRE(observation.currentJob == 0, "PlayerChangeJob deactivation should return to the base class");
    BAHAMUT_REQUIRE((observation.saves.size() == 1 && observation.saves[0].classId == static_cast<std::uint8_t>(bahamut::ClassId::Mrd) && observation.saves[0].jobId == 0), "PlayerChangeJob deactivation should persist a zero job");
}

TEST_CASE("Change job toggle uses current base", "[map][map-runtime-quest]")
{
    using namespace bahamut::map;
    CharacterCore character        = MakeCharacter();
    character.parameters.mainSkill = bahamut::ClassId::Mrd;
    character.currentJob           = bahamut::kNoClassId;
    AddSoulItem(character, 2000207);
    AddSoulItem(character, 2000203);
    const CharacterJobPolicy* policy = FindCharacterJobPolicy(bahamut::ClassId::Mrd);
    REQUIRE(policy != nullptr);
    GrantJobUnlock(character, *policy);

    const auto checkTransition = [](const ChangeJobRuntimeObservation& observation, std::uint8_t expectedJob)
    {
        INFO("Marauder toggle should persist class 4 and job " << static_cast<unsigned>(expectedJob));
        REQUIRE(observation.result.Succeeded());
        REQUIRE(observation.character.has_value());
        REQUIRE(observation.character->parameters.mainSkill == bahamut::ClassId::Mrd);
        REQUIRE(observation.currentJob == expectedJob);
        REQUIRE(observation.saves.size() == 1);
        REQUIRE(observation.saves[0].characterId == 0x100);
        REQUIRE(observation.saves[0].classId == 4);
        REQUIRE(observation.saves[0].jobId == expectedJob);
        const auto packet = std::find_if(
            observation.result.clientSends.begin(), observation.result.clientSends.end(), [](const auto& value)
            {
                return HasOpcode(value, bahamut::protocol::MapServerOpcode::SetCurrentJob);
            });
        REQUIRE(packet != observation.result.clientSends.end());
        REQUIRE(!packet->payload.empty());
        REQUIRE(packet->payload[0] == expectedJob);
        REQUIRE(observation.keyItemCount == 2);
        REQUIRE(observation.equipmentCount == 0);
    };

    INFO("A different stone comes first; activation must use the current base class");
    const auto activated = RunChangeJobRuntimeAction(character, 0);
    checkTransition(activated, 17);
    const auto removed = RunChangeJobRuntimeAction(*activated.character, 0);
    checkTransition(removed, 0);

    INFO("Repeated on/off requests retain the existing silent refusal behavior");
    for (const std::uint8_t mode : std::array<std::uint8_t, 2>{ 1, 2 })
    {
        const CharacterCore& before   = mode == 1U ? *activated.character : *removed.character;
        const auto           repeated = RunChangeJobRuntimeAction(before, mode);
        INFO("idempotent mode " << static_cast<unsigned>(mode));
        REQUIRE(!repeated.result.Succeeded());
        REQUIRE(repeated.currentJob == bahamut::ClassIdValue(before.currentJob));
        REQUIRE(repeated.saves.empty());
        REQUIRE(repeated.result.clientSends.empty());
    }

    // Removal has no unlock or possession gate, for either request mode.
    for (const std::uint8_t mode : std::array<std::uint8_t, 2>{ 0, 2 })
    {
        for (const bool zeroStack : { false, true })
        {
            CharacterCore active             = *activated.character;
            active.parameters.mainSkillLevel = 1;
            active.classLevels.mrd           = 1;
            active.completedQuests.clear();
            CharacterItemPackage* keys = ::FindCharacterItemPackage(active, kCharacterItemPackageKeyItems);
            REQUIRE(keys != nullptr);
            keys->items.clear();
            if (zeroStack)
            {
                keys->items.push_back({ 5001, 2000203, 0, 1 });
            }
            INFO("removal mode " << static_cast<unsigned>(mode) << ", zero stack " << zeroStack);
            const auto withoutStone = RunChangeJobRuntimeAction(std::move(active), mode);
            REQUIRE(withoutStone.result.Succeeded());
            REQUIRE(withoutStone.currentJob == 0);
            REQUIRE(withoutStone.saves.size() == 1);
            REQUIRE(withoutStone.saves[0].classId == 4);
            REQUIRE(withoutStone.saves[0].jobId == 0);
            REQUIRE(ContainsOpcode(withoutStone.result, bahamut::protocol::MapServerOpcode::SetCurrentJob));
            REQUIRE(withoutStone.keyItemCount == (zeroStack ? 1U : 0U));
        }
    }
}

TEST_CASE("Login runtime Lua player change job rejects invalid transitions", "[map][map-runtime-quest]")
{
    const auto rejected = [](bahamut::map::CharacterCore character, std::uint8_t mode)
    {
        const std::uint32_t               originalJob = bahamut::ClassIdValue(character.currentJob);
        const ChangeJobRuntimeObservation observation =
            RunChangeJobRuntimeAction(std::move(character), mode);
        return !observation.result.Succeeded() &&
               observation.result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed &&
               observation.currentJob == originalJob && observation.saves.empty() &&
               observation.result.clientSends.empty();
    };

    bahamut::map::CharacterCore missingSoul = MakeCharacter();
    missingSoul.currentJob                  = bahamut::kNoClassId;

    bahamut::map::CharacterCore wrongSoul = MakeCharacter();
    wrongSoul.currentJob                  = bahamut::kNoClassId;
    AddSoulItem(wrongSoul, 2000206);

    bahamut::map::CharacterCore wrongActiveJob = MakeCharacter();
    wrongActiveJob.currentJob                  = bahamut::ClassId::Whm;
    AddSoulItem(wrongActiveJob, 2000207);

    bahamut::map::CharacterCore unsupportedClass = MakeCharacter();
    unsupportedClass.parameters.mainSkill        = bahamut::ClassId::Crp;
    unsupportedClass.currentJob                  = bahamut::kNoClassId;

    bahamut::map::CharacterCore invalidMode = MakeCharacter();
    invalidMode.currentJob                  = bahamut::kNoClassId;
    AddSoulItem(invalidMode, 2000207);

    // The soul stone alone gates a job: neither class level nor quest
    // history is checked when the change is requested.
    bahamut::map::CharacterCore underleveled = MakeCharacter();
    underleveled.currentJob                  = bahamut::kNoClassId;
    AddSoulItem(underleveled, 2000207);
    underleveled.completedQuests.push_back(111261);

    bahamut::map::CharacterCore questless = MakeCharacter();
    questless.currentJob                  = bahamut::kNoClassId;
    questless.parameters.mainSkillLevel   = 30;
    static_cast<void>(questless.classLevels.SetLevelForClassId(
        questless.parameters.mainSkill, 30));
    AddSoulItem(questless, 2000207);

    for (const std::uint8_t mode : std::array<std::uint8_t, 2>{ 0, 1 })
    {
        INFO("activation mode " << static_cast<unsigned>(mode));
        REQUIRE(rejected(missingSoul, mode));
        for (const bahamut::map::CharacterCore* stoneOnly : { &underleveled, &questless })
        {
            const ChangeJobRuntimeObservation accepted =
                RunChangeJobRuntimeAction(*stoneOnly, mode);
            REQUIRE(accepted.result.Succeeded());
            REQUIRE(accepted.currentJob == 26U);
        }
        REQUIRE(rejected(wrongSoul, mode));
        REQUIRE(rejected(unsupportedClass, mode));
    }
    for (const std::uint8_t mode : std::array<std::uint8_t, 3>{ 0, 1, 2 })
    {
        INFO("malformed class/job request mode " << static_cast<unsigned>(mode));
        REQUIRE(rejected(wrongActiveJob, mode));
    }
    BAHAMUT_REQUIRE(rejected(std::move(invalidMode), 3), "PlayerChangeJob should reject an unknown command mode");
}

TEST_CASE("Change job toggle save failure preserves state", "[map][map-runtime-quest]")
{
    using namespace bahamut::map;
    CharacterCore       character   = MakeCharacter();
    const std::uint32_t originalJob = GENERATE(0U, 26U);
    character.currentJob            = bahamut::ClassIdFromValue(originalJob);
    AddSoulItem(character, 2000207);
    const CharacterJobPolicy* policy = FindCharacterJobPolicy(bahamut::ClassId::Thm);
    REQUIRE(policy != nullptr);
    GrantJobUnlock(character, *policy);

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    SeededMapRuntime                                          runtime(zones, luaRuntime);
    PrimeLoggedInRuntime(runtime);
    const auto event = BuildEventStartPacket(
        0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    REQUIRE(event.has_value());
    REQUIRE(ProcessClientPacket(runtime, *event).Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    CharacterCore& live = *session->character;
    // An unknown instance must not be repaired in live state before persistence.
    live.activeEquipment.entries = { { 4, 7001, 6001, std::size_t{ 0 } } };
    live.hotbar.entries          = { { 4, 400, 1 } };
    const CharacterCore before   = live;
    REQUIRE(SavedClassJobCalls(dbInterface.db).empty());
    dbInterface.db.onFailure(std::string(kSavePlayerClassJobSql), 1);

    MapLuaRuntimeAction action;
    action.kind                          = MapLuaRuntimeActionKind::PlayerChangeJob;
    action.playerJobMode                 = 0;
    luaRuntime.eventUpdateRuntimeActions = { action };
    const auto update                    = BuildEventUpdatePacket(0x100, 0x200, 0x400, 0x500, 0, 2, { 0x0F });
    REQUIRE(update.has_value());
    const auto result = ProcessClientPacket(runtime, *update);
    INFO("failed toggle from job " << originalJob);
    REQUIRE(!result.Succeeded());
    REQUIRE(result.characterRepositoryError == CharacterRepositoryError::QueryFailed);
    const auto saves = SavedClassJobCalls(dbInterface.db);
    REQUIRE(saves.size() == 1);
    REQUIRE(saves[0].classId == 22);
    REQUIRE(saves[0].jobId == (originalJob == 0U ? 26U : 0U));
    REQUIRE(result.clientSends.empty());
    REQUIRE(bahamut::ClassIdValue(live.currentJob) == originalJob);
    REQUIRE(live.parameters.mainSkill == before.parameters.mainSkill);
    REQUIRE(live.parameters.mainSkillLevel == before.parameters.mainSkillLevel);
    REQUIRE(live.parameters.hp == before.parameters.hp);
    REQUIRE(live.parameters.hpMax == before.parameters.hpMax);
    REQUIRE(live.parameters.mp == before.parameters.mp);
    REQUIRE(live.parameters.mpMax == before.parameters.mpMax);
    REQUIRE(live.activeEquipment.entries.size() == 1);
    REQUIRE(live.activeEquipment.entries[0].serverItemId == 7001);
    REQUIRE(live.activeEquipment.entries[0].itemId == 6001);
    REQUIRE(live.activeEquipment.entries[0].normalItemIndex == std::size_t{ 0 });
    REQUIRE(live.hotbar.entries.size() == 1);
    REQUIRE(live.hotbar.entries[0].hotbarSlot == 4);
    REQUIRE(live.hotbar.entries[0].commandId == 400);
    REQUIRE(live.hotbar.entries[0].recastTime == 1);
    REQUIRE(live.completedQuests == before.completedQuests);
    const auto* keys = ::FindCharacterItemPackage(live, kCharacterItemPackageKeyItems);
    REQUIRE(keys != nullptr);
    REQUIRE(keys->items.size() == 1);
    REQUIRE(keys->items[0].itemId == 2000207);
    REQUIRE(keys->items[0].quantity == 1);
}

TEST_CASE("Equipment rejects leaving paladin job with gallant gear", "[map][map-runtime-quest]")
{
    const std::uint8_t          mode      = GENERATE(std::uint8_t{ 0 }, std::uint8_t{ 2 });
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel   = 50;
    character.classLevels.gla             = 50;
    character.currentJob                  = bahamut::ClassId::Pld;

    AddSoulItem(character, 2000201);
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId != bahamut::map::kCharacterItemPackageNormal)
        {
            continue;
        }

        package.items.push_back({ 7001, 8032701, 1, 1 });
        character.activeEquipment.classId = bahamut::ClassId::Gla;
        character.activeEquipment.entries.push_back({ 10,
                                                      7001,
                                                      8032701,
                                                      std::size_t{ 0 } });
        break;
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaItemEntry gallantSurcoat;
    gallantSurcoat.itemId         = 8032701;
    gallantSurcoat.category       = "Normal/StandardItem";
    gallantSurcoat.equipPoint     = 11;
    gallantSurcoat.equipmentLevel = 50;
    gallantSurcoat.compatibility  = 2120;
    gallantSurcoat.equipTribe     = 29;
    luaRuntime.itemDataEntries.push_back(gallantSurcoat);

    bahamut::map::MapLuaRuntimeAction changeJob;
    changeJob.kind            = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeJob;
    changeJob.playerJobMode   = mode;
    luaRuntime.runtimeActions = { changeJob };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    const std::optional<std::vector<std::uint8_t>> bytes =
        MakeStream({ *login });
    REQUIRE(bytes.has_value());

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    INFO("job-only equipment refusal for mode " << static_cast<unsigned>(mode));
    CHECK_FALSE(result.Succeeded());
    CHECK(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
    CHECK(session->character->currentJob == bahamut::ClassId::Pld);
    CHECK(session->character->activeEquipment.entries.size() == 1);
    CHECK(session->character->activeEquipment.entries[0].serverItemId == 7001);
    CHECK(session->character->itemPackages[0].items.size() == 1);
    CHECK(session->character->itemPackages[0].items[0].serverItemId == 7001);
    CHECK(SavedClassJobCalls(characterInterface.db).empty());
}

TEST_CASE("Login runtime Lua player equip ability persists and projects", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, 400, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    constexpr std::uint32_t           kCommandId = 27350;
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 0;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::BattleCommandSpec spec;
    spec.commandType   = bahamut::map::BattleCommandType::Ability;
    spec.recastSeconds = 15;
    RegisterAvailableCommand(runtime, kCommandId, spec);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerEquipAbility setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<EquippedCommandCall> saves   = EquippedCommandCalls(characterInterface.db);
    const std::optional<PropertyView>      command =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.command[32]") : std::nullopt;
    const std::optional<PropertyView> category =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.commandCategory[32]") : std::nullopt;

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerEquipAbility should succeed");
    BAHAMUT_REQUIRE((saves.size() == 1 && saves[0].classId == 22 && saves[0].hotbarSlot == 0 && saves[0].commandId == kCommandId && saves[0].recastTime != 0), "first-open placement should persist the active-class command in the first free slot");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 2 && std::ranges::any_of(session->character->hotbar.entries, [kCommandId](const bahamut::map::CharacterHotbarEntry& entry)
                                                                                                                                                   {
                                                                                                                                                       return entry.hotbarSlot == 0 && entry.commandId == kCommandId;
                                                                                                                                                   }) &&
                     std::ranges::any_of(session->character->hotbar.entries, [](const bahamut::map::CharacterHotbarEntry& entry)
                                         {
                                             return entry.hotbarSlot == 4 && entry.commandId == 400;
                                         })),
                    "first-open placement should preserve the occupied slot");
    BAHAMUT_REQUIRE(result.clientSends.size() == 4, "PlayerEquipAbility should send command and detail updates, a message, and an ack");
    BAHAMUT_REQUIRE((command.has_value() && ReadUInt32At(result.clientSends[0].payload, command->valueOffset) == (bahamut::map::kCharacterHotbarCommandPrefix | kCommandId)), "PlayerEquipAbility should send the packed command");
    BAHAMUT_REQUIRE(!category.has_value(), "PlayerEquipAbility should leave the command category unchanged");
}

TEST_CASE("Login runtime Lua player equip places Throw without a learned grant", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    constexpr std::uint32_t           kCommandId = bahamut::kThrowCommandId;
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 0;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::BattleCommandSpec spec;
    spec.commandType   = bahamut::map::BattleCommandType::Ability;
    spec.recastSeconds = 5;
    RegisterAvailableCommand(runtime, kCommandId, spec);
    // The actions row names no class.
    runtime.Commands().availabilityIndex.Add(bahamut::kNoClassId, 1, kCommandId, 3);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "Throw placement setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const std::vector<EquippedCommandCall> saves = EquippedCommandCalls(characterInterface.db);

    BAHAMUT_REQUIRE(result.Succeeded(), "Throw placement should succeed");
    BAHAMUT_REQUIRE((saves.size() == 1 && saves[0].classId == 22 && saves[0].commandId == kCommandId), "Throw should persist on the active class hotbar");
}

TEST_CASE("Login runtime Lua player ability equip succeeds after an in-session class change", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Cnj, 1));
    character.hotbar.classId = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 2, 400, 0 });
    character.attributeAllocation.strength = 1;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction changeClass;
    changeClass.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetClassJob;
    changeClass.playerClassId = 23;
    changeClass.playerJobId   = 27;
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = 27351;
    equip.abilityWidgetSlot   = 5;
    luaRuntime.runtimeActions = { changeClass, equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, 27351, bahamut::map::BattleCommandSpec{});

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    std::optional<bahamut::protocol::SubPacket> expRequest =
        BuildActorWorkUpdatePacket(0x100, 0x100, "charaWork/exp");
    BAHAMUT_REQUIRE((bytes.has_value() && expRequest.has_value()), "class-change ability stream should build");

    bahamut::map::MapRuntimeResult controlResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });

    // Page the exp group before the class change so the class transition can
    // prove it does not replay or rewind the full array.
    bahamut::map::MapRuntimeResult  primeResult = ProcessClientPacket(runtime, *expRequest);
    const bahamut::map::MapSession* primed      = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(primeResult.Succeeded(), "class-change exp paging request should process");
    BAHAMUT_REQUIRE((primed != nullptr && primed->charaExperiencePosition == bahamut::map::kCharaExperienceChunkSize), "class-change exp paging request should advance the paging cursor");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        std::move(controlResult),
        *bytes);
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<EquippedCommandCall> saves   = EquippedCommandCalls(characterInterface.db);
    const std::vector<SavedClassJobCall>   classJobSaves =
        SavedClassJobCalls(characterInterface.db);
    const bool projectedGrowth = std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [](const auto& send)
        {
            return FindProperty(send, "charaWork.battleTemp.generalParameter[3]").has_value();
        });
    const std::size_t expPages = static_cast<std::size_t>(std::count_if(
        result.clientSends.begin(),
        result.clientSends.end(),
        [](const auto& send)
        {
            return FindProperty(send, "charaWork.battleSave.skillLevel").has_value() ||
                   FindProperty(send, "charaWork.battleSave.skillLevelCap").has_value();
        }));

    BAHAMUT_REQUIRE(result.Succeeded(), "ability equip should succeed after an in-session class change");
    BAHAMUT_REQUIRE(expPages == 0, "class changes should avoid replaying the whole charaWork/exp group");
    BAHAMUT_REQUIRE((session != nullptr && session->charaExperiencePosition == bahamut::map::kCharaExperienceChunkSize), "class changes should preserve the exp paging cursor");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->parameters.mainSkill == bahamut::ClassId::Cnj && session->character->hotbar.classId == bahamut::ClassId::Cnj && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].commandId == 27351 && session->character->attributeAllocation.AllZero()), "class changes should load the target class allocation and hotbar");
    BAHAMUT_REQUIRE(projectedGrowth, "class changes should project recalculated attributes");
    BAHAMUT_REQUIRE((classJobSaves.size() == 1 && classJobSaves[0].characterId == 0x100 && classJobSaves[0].classId == 23 && classJobSaves[0].jobId == 27), "class changes should persist the class and job together");
    BAHAMUT_REQUIRE((saves.size() == 1 && saves[0].classId == 23 && saves[0].commandId == 27351), "post-change ability equip should persist against the new class");
}

TEST_CASE("Login runtime Lua player equip ability removal deletes and clears", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t     kCommandId = 27350;
    bahamut::map::CharacterCore character  = MakeCharacter();
    character.hotbar.classId               = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandId, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction unequip;
    unequip.kind              = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    unequip.abilityCommandId  = 0;
    unequip.abilityWidgetSlot = 5;
    luaRuntime.runtimeActions = { unequip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerEquipAbility removal setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*   session = runtime.Sessions().GetSession(0x100);
    const auto                        deletes = characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql);
    const std::optional<PropertyView> command =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.command[36]") : std::nullopt;
    const std::optional<PropertyView> category =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.commandCategory[36]") : std::nullopt;
    const bool acquired = std::ranges::any_of(result.clientSends, [](const auto& packet)
                                              {
                                                  return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) &&
                                                         FindProperty(packet, "charaWork.commandAcquired[1350]").has_value();
                                              });

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerEquipAbility removal should succeed");
    BAHAMUT_REQUIRE((deletes.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint8_t>(deletes[0], 1) == 22 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 2) == 4), "PlayerEquipAbility removal should delete the active-class row");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.empty()), "PlayerEquipAbility removal should remove the in-memory entry");
    BAHAMUT_REQUIRE(result.clientSends.size() == 4, "PlayerEquipAbility removal should send command and detail clears, a message, and an ack");
    BAHAMUT_REQUIRE((command.has_value() && ReadUInt32At(result.clientSends[0].payload, command->valueOffset) == 0), "PlayerEquipAbility removal should clear the packed command");
    BAHAMUT_REQUIRE(!category.has_value(), "PlayerEquipAbility removal should leave the command category unchanged");
    BAHAMUT_REQUIRE(!acquired, "PlayerEquipAbility removal should not send an acquisition update");
}

TEST_CASE("Login runtime Lua player equip ability persistence failure leaves RAM unchanged", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, 400, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kEquipCharacterHotbarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = 27350;
    equip.abilityWidgetSlot   = 5;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, 27350, bahamut::map::BattleCommandSpec{});
    bahamut::map::CommandAvailabilityIndex availabilityIndex;
    availabilityIndex.Add(bahamut::ClassId::Thm, 1, 27350);
    runtime.SetCommandAvailabilityIndex(std::move(availabilityIndex));

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerEquipAbility failure stream should build");
    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "PlayerEquipAbility persistence failure should fail");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "PlayerEquipAbility persistence failure should preserve repository error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "PlayerEquipAbility persistence failure should send no updates");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].commandId == 400), "PlayerEquipAbility persistence failure should leave RAM unchanged");
}

TEST_CASE("Login runtime Lua player equip ability removal persistence failure leaves RAM unchanged", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, 400, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kUnequipCharacterHotbarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction unequip;
    unequip.kind              = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    unequip.abilityCommandId  = 0;
    unequip.abilityWidgetSlot = 5;
    luaRuntime.runtimeActions = { unequip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerEquipAbility removal failure stream should build");
    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "PlayerEquipAbility removal persistence failure should fail");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "PlayerEquipAbility removal persistence failure should preserve repository error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "PlayerEquipAbility removal persistence failure should send no updates");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].commandId == 400), "PlayerEquipAbility removal persistence failure should leave RAM unchanged");
}

TEST_CASE("Login runtime Lua player equip ability rejects wide command", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = 0x10000;
    equip.abilityWidgetSlot   = 5;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    REQUIRE(bytes.has_value());
    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(!result.Succeeded(), "wide-command PlayerEquipAbility should fail");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "wide-command PlayerEquipAbility should send no updates");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kEquipCharacterHotbarSql).empty(), "wide-command PlayerEquipAbility should not persist");
}

TEST_CASE("Login runtime Lua player equip ability rejects uncataloged persisted command", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t     kCommandId = 27350;
    bahamut::map::CharacterCore character  = MakeCharacter();
    character.hotbar.classId               = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandId, 500000000, 9 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "uncataloged persisted command stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "uncataloged persisted command rejection should be message-only");
    BAHAMUT_REQUIRE((characterInterface.db.callsMatching(bahamut::map::kEquipCharacterHotbarSql).empty() && characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql).empty()), "uncataloged persisted command should not mutate persistence");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].hotbarSlot == 4), "uncataloged persisted command should leave the hotbar unchanged");
    BAHAMUT_REQUIRE((result.clientSends.size() == 1 && bahamut::test::HasGameMessage(result.clientSends, 30742)), "uncataloged persisted command should send the not-acquired message");
}

TEST_CASE("Login runtime Lua player equip ability rejects swap with uncataloged occupant", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t     kKnownCommandId   = 27350;
    constexpr std::uint32_t     kUnknownCommandId = 27351;
    bahamut::map::CharacterCore character         = MakeCharacter();
    character.hotbar.classId                      = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kKnownCommandId, 500000000, 9 });
    character.hotbar.entries.push_back({ 6, kUnknownCommandId, 600000000, 12 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kKnownCommandId;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kKnownCommandId, bahamut::map::BattleCommandSpec{});

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "uncataloged swap stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "uncataloged swap rejection should be message-only");
    BAHAMUT_REQUIRE((characterInterface.db.callsMatching(bahamut::map::kEquipCharacterHotbarSql).empty() && characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql).empty()), "uncataloged swap should not mutate persistence");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 2 && session->character->hotbar.entries[0].hotbarSlot == 4 && session->character->hotbar.entries[0].commandId == kKnownCommandId && session->character->hotbar.entries[1].hotbarSlot == 6 && session->character->hotbar.entries[1].commandId == kUnknownCommandId), "uncataloged swap should leave both hotbar entries unchanged");
    BAHAMUT_REQUIRE((result.clientSends.size() == 1 && bahamut::test::HasGameMessage(result.clientSends, 30742)), "uncataloged swap should send the not-acquired message");
}

TEST_CASE("Login runtime Lua player equip ability moves already equipped command", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t kCommandId          = 27350;
    constexpr std::uint32_t kExistingRecastTime = 500000000;
    constexpr std::uint16_t kExistingMaxRecast  = 9;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandId, kExistingRecastTime, kExistingMaxRecast });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kCommandId, bahamut::map::BattleCommandSpec{});

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "move-equip setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<EquippedCommandCall> saves   = EquippedCommandCalls(characterInterface.db);
    const auto                             deletes = characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql);

    const std::optional<PropertyView> vacatedCommand =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.command[36]") : std::nullopt;
    const std::optional<PropertyView> targetCommand =
        result.clientSends.size() > 2 ? FindProperty(result.clientSends[2], "charaWork.command[38]") : std::nullopt;
    const std::optional<PropertyView> targetAcquired =
        result.clientSends.size() > 2 ? FindProperty(result.clientSends[2], "charaWork.commandAcquired[1350]") : std::nullopt;

    BAHAMUT_REQUIRE(result.Succeeded(), "move-equip should succeed");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].hotbarSlot == 6 && session->character->hotbar.entries[0].commandId == kCommandId && session->character->hotbar.entries[0].recastTime == kExistingRecastTime), "move-equip should carry the single entry to the new slot, keeping its recast");
    BAHAMUT_REQUIRE((deletes.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint8_t>(deletes[0], 1) == 22 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 2) == 4), "move-equip should unequip the vacated slot");
    BAHAMUT_REQUIRE((saves.size() == 1 && saves[0].classId == 22 && saves[0].hotbarSlot == 6 && saves[0].commandId == kCommandId && saves[0].recastTime == kExistingRecastTime), "move-equip should equip the target slot with the moved command's own recast");
    BAHAMUT_REQUIRE(result.clientSends.size() == 6, "move-equip should send vacated+target property pairs, a message, and an ack");
    BAHAMUT_REQUIRE((vacatedCommand.has_value() && ReadUInt32At(result.clientSends[0].payload, vacatedCommand->valueOffset) == 0), "move-equip should zero the vacated slot before the target slot");
    BAHAMUT_REQUIRE((targetCommand.has_value() && ReadUInt32At(result.clientSends[2].payload, targetCommand->valueOffset) == (bahamut::map::kCharacterHotbarCommandPrefix | kCommandId)), "move-equip should pack the moved command into the target slot");
    BAHAMUT_REQUIRE((targetAcquired.has_value() && ReadUInt8At(result.clientSends[2].payload, targetAcquired->valueOffset) == 1), "move-equip should carry the acquired byte on the target slot");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::GameMessageWithActor3) && ReadUInt16At(result.clientSends[4].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 30603), "move-equip should send the 30603 set message");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[5].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 12010), "move-equip should ack with commandId 12010");
}

TEST_CASE("Login runtime Lua player equip ability same slot preserves recast", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t kCommandId  = 27350;
    constexpr std::uint32_t kRecastTime = 500000000;
    constexpr std::uint16_t kMaxRecast  = 9;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandId, kRecastTime, kMaxRecast });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 5;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kCommandId, bahamut::map::BattleCommandSpec{});

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "same-slot equip stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<EquippedCommandCall> saves   = EquippedCommandCalls(characterInterface.db);
    const std::optional<PropertyView>      recast =
        result.clientSends.size() > 1
            ? FindProperty(result.clientSends[1], "charaWork.parameterSave.commandSlot_recastTime[4]")
            : std::nullopt;

    BAHAMUT_REQUIRE(result.Succeeded(), "same-slot equip should succeed");
    BAHAMUT_REQUIRE((saves.size() == 1 && saves[0].hotbarSlot == 4 && saves[0].commandId == kCommandId && saves[0].recastTime == kRecastTime), "same-slot equip should persist the existing recast unchanged");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].recastTime == kRecastTime), "same-slot equip should preserve the in-memory recast");
    BAHAMUT_REQUIRE((recast.has_value() && ReadUInt32At(result.clientSends[1].payload, recast->valueOffset) == kRecastTime), "same-slot equip should project the existing recast");
}

TEST_CASE("Login runtime Lua player equip ability swaps two equipped commands", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t kCommandA    = 27350;
    constexpr std::uint32_t kCommandB    = 27351;
    constexpr std::uint32_t kRecastTimeA = 500000000;
    constexpr std::uint16_t kMaxRecastA  = 9;
    constexpr std::uint32_t kRecastTimeB = 600000000;
    constexpr std::uint16_t kMaxRecastB  = 12;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandA, kRecastTimeA, kMaxRecastA });
    character.hotbar.entries.push_back({ 6, kCommandB, kRecastTimeB, kMaxRecastB });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    // Equip A (currently slot 4) into slot 6, where B sits.
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandA;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kCommandA, bahamut::map::BattleCommandSpec{});
    RegisterAvailableCommand(runtime, kCommandB, bahamut::map::BattleCommandSpec{});

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "swap-equip setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<EquippedCommandCall> saves   = EquippedCommandCalls(characterInterface.db);
    const auto                             deletes = characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql);

    const std::optional<PropertyView> vacatedCommand =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.command[36]") : std::nullopt;
    const std::optional<PropertyView> vacatedAcquired =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.commandAcquired[1351]") : std::nullopt;
    const std::optional<PropertyView> targetCommand =
        result.clientSends.size() > 2 ? FindProperty(result.clientSends[2], "charaWork.command[38]") : std::nullopt;
    const std::optional<PropertyView> targetAcquired =
        result.clientSends.size() > 2 ? FindProperty(result.clientSends[2], "charaWork.commandAcquired[1350]") : std::nullopt;

    const bahamut::map::CharacterHotbarEntry* atFour = nullptr;
    const bahamut::map::CharacterHotbarEntry* atSix  = nullptr;
    if (session != nullptr && session->character.has_value())
    {
        for (const bahamut::map::CharacterHotbarEntry& entry : session->character->hotbar.entries)
        {
            if (entry.hotbarSlot == 4)
            {
                atFour = &entry;
            }
            else if (entry.hotbarSlot == 6)
            {
                atSix = &entry;
            }
        }
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "swap-equip should succeed");
    BAHAMUT_REQUIRE((saves.size() == 2 && saves[0].hotbarSlot == 4 && saves[0].commandId == kCommandB && saves[0].recastTime == kRecastTimeB && saves[1].hotbarSlot == 6 && saves[1].commandId == kCommandA && saves[1].recastTime == kRecastTimeA), "swap-equip should persist both sides with their own recast, vacated slot first");
    BAHAMUT_REQUIRE(deletes.empty(), "swap-equip should not issue an UnequipCommand");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 2 && atFour != nullptr && atFour->commandId == kCommandB && atSix != nullptr && atSix->commandId == kCommandA), "swap-equip should carry each command to the other's slot");
    BAHAMUT_REQUIRE(result.clientSends.size() == 6, "swap-equip should send vacated+target property pairs, a message, and an ack");
    BAHAMUT_REQUIRE((vacatedCommand.has_value() && ReadUInt32At(result.clientSends[0].payload, vacatedCommand->valueOffset) == (bahamut::map::kCharacterHotbarCommandPrefix | kCommandB)), "swap-equip should pack B into the vacated slot 36");
    BAHAMUT_REQUIRE((vacatedAcquired.has_value() && ReadUInt8At(result.clientSends[0].payload, vacatedAcquired->valueOffset) == 1), "swap-equip should carry B's acquired byte on the vacated slot");
    BAHAMUT_REQUIRE((targetCommand.has_value() && ReadUInt32At(result.clientSends[2].payload, targetCommand->valueOffset) == (bahamut::map::kCharacterHotbarCommandPrefix | kCommandA)), "swap-equip should pack A into the target slot 38");
    BAHAMUT_REQUIRE((targetAcquired.has_value() && ReadUInt8At(result.clientSends[2].payload, targetAcquired->valueOffset) == 1), "swap-equip should carry A's acquired byte on the target slot");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::GameMessageWithActor3) && ReadUInt16At(result.clientSends[4].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 30603), "swap-equip should send the 30603 set message");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[5].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 12010), "swap-equip should ack with commandId 12010");
}

TEST_CASE("Login runtime Lua player equip ability second write failure rolls back", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t kCommandId = 27350;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandId, 500000000, 9 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    // Moving an existing command to an empty slot deletes the old row first,
    // then writes the new row. Fail that second operation to exercise rollback.
    characterInterface.db.onFailure(std::string(bahamut::map::kEquipCharacterHotbarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kCommandId, bahamut::map::BattleCommandSpec{});

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "second-write rollback stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session   = runtime.Sessions().GetSession(0x100);
    const auto                      deletes   = characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql);
    const auto                      writes    = characterInterface.db.callsMatching(bahamut::map::kEquipCharacterHotbarSql);
    const auto                      rollbacks = characterInterface.db.callsMatching("ROLLBACK");

    BAHAMUT_REQUIRE(!result.Succeeded(), "second-write failure should fail placement");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "second-write failure should preserve query failure");
    BAHAMUT_REQUIRE((deletes.size() == 1 && writes.size() == 1 && rollbacks.size() == 1), "second-write failure should delete, fail the second write, and roll back");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "second-write failure should send no success packets");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].hotbarSlot == 4 && session->character->hotbar.entries[0].commandId == kCommandId), "second-write failure should leave the in-memory bar unchanged");
}

TEST_CASE("Login runtime Lua player equip ability commit failure rolls back", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t kCommandA = 27350;
    constexpr std::uint32_t kCommandB = 27351;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandA, 500000000, 9 });
    character.hotbar.entries.push_back({ 6, kCommandB, 600000000, 12 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandA;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kCommandA, bahamut::map::BattleCommandSpec{});
    RegisterAvailableCommand(runtime, kCommandB, bahamut::map::BattleCommandSpec{});

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "commit rollback stream should build");

    const bahamut::map::MapRuntimeResult admission =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    BAHAMUT_REQUIRE(admission.Succeeded(), "commit rollback admission should succeed");
    characterInterface.db.onFailure(std::string("COMMIT"), 1);
    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        admission,
        *bytes);
    const bahamut::map::MapSession* session   = runtime.Sessions().GetSession(0x100);
    const auto                      writes    = characterInterface.db.callsMatching(bahamut::map::kEquipCharacterHotbarSql);
    const auto                      commits   = characterInterface.db.callsMatching("COMMIT");
    const auto                      rollbacks = characterInterface.db.callsMatching("ROLLBACK");

    const bahamut::map::CharacterHotbarEntry* atFour = nullptr;
    const bahamut::map::CharacterHotbarEntry* atSix  = nullptr;
    if (session != nullptr && session->character.has_value())
    {
        for (const bahamut::map::CharacterHotbarEntry& entry : session->character->hotbar.entries)
        {
            if (entry.hotbarSlot == 4)
            {
                atFour = &entry;
            }
            else if (entry.hotbarSlot == 6)
            {
                atSix = &entry;
            }
        }
    }

    BAHAMUT_REQUIRE(!result.Succeeded(), "commit failure should fail placement");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::TransactionFailed, "commit failure should report transaction failure");
    BAHAMUT_REQUIRE((writes.size() == 2 && commits.size() == 2 && rollbacks.size() == 1), "commit failure should include admission, write both swap rows before commit and roll back");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "commit failure should send no success packets");
    BAHAMUT_REQUIRE((atFour != nullptr && atFour->commandId == kCommandA && atSix != nullptr && atSix->commandId == kCommandB), "commit failure should leave both in-memory swap entries unchanged");
}

TEST_CASE("Login runtime Lua player equip ability removal of an empty slot sends a message only", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction unequip;
    unequip.kind              = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    unequip.abilityCommandId  = 0;
    unequip.abilityWidgetSlot = 5;
    luaRuntime.runtimeActions = { unequip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "empty-slot unequip setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const auto                      deletes = characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "empty-slot unequip should still succeed (message-only)");
    BAHAMUT_REQUIRE(deletes.empty(), "empty-slot unequip should not persist an UnequipCommand");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.empty()), "empty-slot unequip should not touch the in-memory hotbar");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "empty-slot unequip should send only the 30716 message");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageWithActor1) && ReadUInt16At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 30716), "empty-slot unequip should send the 30716 message");
}

TEST_CASE("Login runtime Lua player equip ability removal sends remove message and ack", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t     kCommandId = 27350;
    bahamut::map::CharacterCore character  = MakeCharacter();
    character.hotbar.classId               = character.parameters.mainSkill;
    character.hotbar.entries.push_back({ 4, kCommandId, 500000000, 9 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction unequip;
    unequip.kind              = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    unequip.abilityCommandId  = 0;
    unequip.abilityWidgetSlot = 5;
    luaRuntime.runtimeActions = { unequip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "remove-ack unequip setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const auto deletes = characterInterface.db.callsMatching(bahamut::map::kUnequipCharacterHotbarSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "remove-ack unequip should succeed");
    BAHAMUT_REQUIRE((deletes.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint8_t>(deletes[0], 1) == 22 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 2) == 4), "remove-ack unequip should persist the delete");
    BAHAMUT_REQUIRE(result.clientSends.size() == 4, "remove-ack unequip should send clear property pair, a message, and an ack");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::GameMessageWithActor3) && ReadUInt16At(result.clientSends[2].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 30604), "remove-ack unequip should send the 30604 remove message");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[3].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 12010), "remove-ack unequip should ack with commandId 12010");
}

TEST_CASE("Login runtime Lua player equip ability rejects below level command", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t     kCommandId = 27360;
    bahamut::map::CharacterCore character  = MakeCharacter();
    character.hotbar.classId               = character.parameters.mainSkill;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kCommandId, bahamut::map::BattleCommandSpec{});

    // Character sits at THM level 17 (MakeCharacter default); require 20.
    bahamut::map::CommandAvailabilityIndex availabilityIndex;
    availabilityIndex.Add(bahamut::ClassId::Thm, 20, kCommandId);
    runtime.SetCommandAvailabilityIndex(std::move(availabilityIndex));

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "level-gate equip setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<EquippedCommandCall> saves   = EquippedCommandCalls(characterInterface.db);

    BAHAMUT_REQUIRE(result.Succeeded(), "level-gate equip should still succeed (message-only, endEvent runs)");
    BAHAMUT_REQUIRE(saves.empty(), "level-gate equip should not persist");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.empty()), "level-gate equip should not touch the in-memory hotbar");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "level-gate equip should send only the 30742 message");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageWithActor1) && ReadUInt16At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 30742), "level-gate equip should send the 30742 message");
}

TEST_CASE("Login runtime Lua player equip ability rejects NPC class command", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t     kMobCommandId = 23144;
    bahamut::map::CharacterCore character     = MakeCharacter();
    character.currentJob                      = bahamut::kNoClassId;
    character.hotbar.classId                  = character.parameters.mainSkill;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kMobCommandId;
    equip.abilityWidgetSlot   = 5;
    luaRuntime.runtimeActions = { equip };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kMobCommandId, bahamut::map::BattleCommandSpec{});

    bahamut::map::CommandAvailabilityIndex availabilityIndex;
    availabilityIndex.Add(bahamut::kNoClassId, 1, kMobCommandId);
    runtime.SetCommandAvailabilityIndex(std::move(availabilityIndex));

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "NPC-class equip stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "NPC-class equip rejection should be message-only");
    BAHAMUT_REQUIRE(EquippedCommandCalls(characterInterface.db).empty(), "NPC-class command should not persist on a player hotbar");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.empty()), "NPC-class command should leave the player hotbar unchanged");
    BAHAMUT_REQUIRE((result.clientSends.size() == 1 && HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageWithActor1) && ReadUInt16At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 30742), "NPC-class command should send the not-acquired message");
}

TEST_CASE("Login runtime Lua player equip ability allows cross class command at required level", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t kCommandId = 27362;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.classId              = character.parameters.mainSkill;
    // CNJ is not the active THM class; the character has reached CNJ 25.
    character.classLevels.cnj = 25;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 5;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::BattleCommandSpec spec;
    spec.commandType   = bahamut::map::BattleCommandType::Ability;
    spec.recastSeconds = 15;
    RegisterAvailableCommand(runtime, kCommandId, spec);

    // Registered under CNJ at level 20, below the character's CNJ 25.
    bahamut::map::CommandAvailabilityIndex availabilityIndex;
    availabilityIndex.Add(bahamut::ClassId::Cnj, 20, kCommandId);
    runtime.SetCommandAvailabilityIndex(std::move(availabilityIndex));

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "cross-class equip setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<EquippedCommandCall> saves   = EquippedCommandCalls(characterInterface.db);
    const std::optional<PropertyView>      command =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.command[36]") : std::nullopt;

    BAHAMUT_REQUIRE(result.Succeeded(), "cross-class equip should succeed");
    BAHAMUT_REQUIRE((saves.size() == 1 && saves[0].classId == 22 && saves[0].hotbarSlot == 4 && saves[0].commandId == kCommandId), "cross-class equip should persist under the active class");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].commandId == kCommandId), "cross-class equip should update the in-memory hotbar");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "cross-class equip should send layout count, command details, a message, and an ack");
    BAHAMUT_REQUIRE((command.has_value() && ReadUInt32At(result.clientSends[0].payload, command->valueOffset) == (bahamut::map::kCharacterHotbarCommandPrefix | kCommandId)), "cross-class equip should send the packed command");
    BAHAMUT_REQUIRE((FindProperty(result.clientSends[2], "charaWork.parameterTemp.otherClassAbilityCount[0]").has_value() && FindProperty(result.clientSends[2], "charaWork.parameterTemp.otherClassAbilityCount[1]").has_value()), "cross-class equip should publish its pending count and capacity");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::GameMessageWithActor3) && ReadUInt16At(result.clientSends[3].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 30603), "cross-class equip should send the 30603 set message");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt16At(result.clientSends[4].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 12010), "cross-class equip should ack with commandId 12010");
}

TEST_CASE("Login runtime Lua player equip ability projects command acquired byte", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t     kCommandId = 27350;
    bahamut::map::CharacterCore character  = MakeCharacter();
    character.hotbar.classId               = character.parameters.mainSkill;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerEquipAbility;
    equip.abilityCommandId    = kCommandId;
    equip.abilityWidgetSlot   = 7;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    RegisterAvailableCommand(runtime, kCommandId, bahamut::map::BattleCommandSpec{});
    bahamut::map::CommandAvailabilityIndex availabilityIndex;
    availabilityIndex.Add(bahamut::ClassId::Thm, 1, kCommandId);
    runtime.SetCommandAvailabilityIndex(std::move(availabilityIndex));

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "acquired-byte equip setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const std::optional<PropertyView> command =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.command[38]") : std::nullopt;
    const std::optional<PropertyView> acquired =
        result.clientSends.size() > 0 ? FindProperty(result.clientSends[0], "charaWork.commandAcquired[1350]")
                                      : std::nullopt;

    BAHAMUT_REQUIRE(result.Succeeded(), "acquired-byte equip should succeed");
    BAHAMUT_REQUIRE((command.has_value() && ReadUInt32At(result.clientSends[0].payload, command->valueOffset) == (bahamut::map::kCharacterHotbarCommandPrefix | kCommandId)), "acquired-byte equip should still pack the command");
    BAHAMUT_REQUIRE((acquired.has_value() && ReadUInt8At(result.clientSends[0].payload, acquired->valueOffset) == 1), "acquired-byte equip should carry charaWork.commandAcquired[commandId - 26000]");
}

TEST_CASE("Map runtime apply player set var creates and persists", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setVar;
    setVar.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar;
    setVar.varName            = "TestVar";
    setVar.varValue           = 5;
    setVar.varExpiry          = 123;
    luaRuntime.runtimeActions = { setVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetVar setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetVar stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetVar stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1), "PlayerSetVar should create a RAM var entry");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars[0].name == "TestVar" && session->character->vars[0].value == 5 && session->character->vars[0].expiry == 123), "PlayerSetVar should store the name/value/expiry");
    BAHAMUT_REQUIRE((SetCharacterVarCalls(characterInterface.db).size() == 1 && SetCharacterVarCalls(characterInterface.db)[0].characterId == 0x100), "PlayerSetVar should persist for the character");
    BAHAMUT_REQUIRE((SetCharacterVarCalls(characterInterface.db)[0].name == "TestVar" && SetCharacterVarCalls(characterInterface.db)[0].value == 5 && SetCharacterVarCalls(characterInterface.db)[0].expiry == 123), "PlayerSetVar should persist name/value/expiry");
}

TEST_CASE("Map runtime apply player set var zero deletes existing var", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithVar("TestVar", 5, 123));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setVar;
    setVar.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar;
    setVar.varName            = "TestVar";
    setVar.varValue           = 0;
    luaRuntime.runtimeActions = { setVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetVar zero setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetVar zero stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetVar zero stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.empty()), "PlayerSetVar 0 should erase the RAM var entry");
    BAHAMUT_REQUIRE((SetCharacterVarCalls(characterInterface.db).size() == 1 && SetCharacterVarCalls(characterInterface.db)[0].name == "TestVar" && SetCharacterVarCalls(characterInterface.db)[0].value == 0), "PlayerSetVar 0 should call SetCharacterVar with value 0");
}

TEST_CASE("Map runtime apply player increment var creates when absent", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction incrementVar;
    incrementVar.kind         = bahamut::map::MapLuaRuntimeActionKind::PlayerIncrementVar;
    incrementVar.varName      = "Counter";
    incrementVar.varValue     = 4;
    luaRuntime.runtimeActions = { incrementVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerIncrementVar create setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerIncrementVar create stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerIncrementVar create stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1), "PlayerIncrementVar should create a RAM var entry when absent");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars[0].name == "Counter" && session->character->vars[0].value == 4 && session->character->vars[0].expiry == 0), "PlayerIncrementVar create should seed value=delta expiry=0");
    BAHAMUT_REQUIRE((IncrementCharacterVarCalls(characterInterface.db).size() == 1 && IncrementCharacterVarCalls(characterInterface.db)[0].name == "Counter" && IncrementCharacterVarCalls(characterInterface.db)[0].delta == 4), "PlayerIncrementVar create should persist via IncrementCharacterVar");
}

TEST_CASE("Map runtime apply player increment var adds to existing", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithVar("Counter", 10, 4102444800U));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction incrementVar;
    incrementVar.kind         = bahamut::map::MapLuaRuntimeActionKind::PlayerIncrementVar;
    incrementVar.varName      = "Counter";
    incrementVar.varValue     = -3;
    luaRuntime.runtimeActions = { incrementVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerIncrementVar add setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerIncrementVar add stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerIncrementVar add stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1 && session->character->vars[0].value == 7), "PlayerIncrementVar should add the delta to the existing RAM value");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars[0].expiry == 4102444800U), "PlayerIncrementVar should leave expiry untouched");
    BAHAMUT_REQUIRE((IncrementCharacterVarCalls(characterInterface.db).size() == 1 && IncrementCharacterVarCalls(characterInterface.db)[0].delta == -3), "PlayerIncrementVar should persist the raw delta");
}

TEST_CASE("Map runtime apply player increment var on a lapsed var restores it fresh", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithVar("Counter", 10, 1));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction incrementVar;
    incrementVar.kind         = bahamut::map::MapLuaRuntimeActionKind::PlayerIncrementVar;
    incrementVar.varName      = "Counter";
    incrementVar.varValue     = 4;
    luaRuntime.runtimeActions = { incrementVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerIncrementVar lapsed setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerIncrementVar lapsed stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerIncrementVar lapsed stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1), "PlayerIncrementVar on a lapsed var should leave exactly one RAM entry");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars[0].name == "Counter" && session->character->vars[0].value == 4 && session->character->vars[0].expiry == 0), "PlayerIncrementVar on a lapsed var should reset RAM to value=delta expiry=0");
    BAHAMUT_REQUIRE(SetCharacterVarCalls(characterInterface.db).empty(), "PlayerIncrementVar on an absent-from-RAM lapsed var should not call SetCharacterVar");
    BAHAMUT_REQUIRE((IncrementCharacterVarCalls(characterInterface.db).size() == 1 && IncrementCharacterVarCalls(characterInterface.db)[0].name == "Counter" && IncrementCharacterVarCalls(characterInterface.db)[0].delta == 4), "PlayerIncrementVar on an absent-from-RAM lapsed var should persist via IncrementCharacterVar delta=4 (DB-safe: the real row is already gone)");
}

TEST_CASE("Map runtime apply player set var expiration is a no-op when absent", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setExpiration;
    setExpiration.kind        = bahamut::map::MapLuaRuntimeActionKind::PlayerSetVarExpiration;
    setExpiration.varName     = "Ghost";
    setExpiration.varExpiry   = 999999;
    luaRuntime.runtimeActions = { setExpiration };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetVarExpiration absent setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetVarExpiration absent stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetVarExpiration absent stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.empty()), "PlayerSetVarExpiration on an absent var should stay a no-op in RAM");
    BAHAMUT_REQUIRE(SetCharacterVarCalls(characterInterface.db).empty(), "PlayerSetVarExpiration on an absent var should not call SetCharacterVar");
}

TEST_CASE("Map runtime apply player set var expiration is a no-op when past", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithVar("TestVar", 5, 0));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setExpiration;
    setExpiration.kind        = bahamut::map::MapLuaRuntimeActionKind::PlayerSetVarExpiration;
    setExpiration.varName     = "TestVar";
    setExpiration.varExpiry   = 1; // absolute unix seconds well in the past
    luaRuntime.runtimeActions = { setExpiration };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetVarExpiration past setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetVarExpiration past stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetVarExpiration past stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1 && session->character->vars[0].expiry == 0), "PlayerSetVarExpiration with a past timestamp should leave RAM expiry unchanged");
    BAHAMUT_REQUIRE(SetCharacterVarCalls(characterInterface.db).empty(), "PlayerSetVarExpiration with a past timestamp should not call SetCharacterVar");
}

TEST_CASE("Map runtime apply player set var expiration on a lapsed var erases RAM", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithVar("TestVar", 5, 1));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setExpiration;
    setExpiration.kind        = bahamut::map::MapLuaRuntimeActionKind::PlayerSetVarExpiration;
    setExpiration.varName     = "TestVar";
    setExpiration.varExpiry   = 4102444800U; // 2100-01-01T00:00:00Z, well in the future
    luaRuntime.runtimeActions = { setExpiration };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetVarExpiration lapsed setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetVarExpiration lapsed stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetVarExpiration lapsed stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.empty()), "PlayerSetVarExpiration on a lapsed var should erase the RAM entry");
    BAHAMUT_REQUIRE(SetCharacterVarCalls(characterInterface.db).empty(), "PlayerSetVarExpiration on a lapsed var should not call SetCharacterVar");
}

TEST_CASE("Map runtime apply player set var expiration updates ram and persists", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithVar("TestVar", 5, 0));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setExpiration;
    setExpiration.kind        = bahamut::map::MapLuaRuntimeActionKind::PlayerSetVarExpiration;
    setExpiration.varName     = "TestVar";
    setExpiration.varExpiry   = 4102444800U;
    luaRuntime.runtimeActions = { setExpiration };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetVarExpiration update setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetVarExpiration update stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetVarExpiration update stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1 && session->character->vars[0].value == 5 && session->character->vars[0].expiry == 4102444800U), "PlayerSetVarExpiration should update the RAM expiry while keeping the value");
    BAHAMUT_REQUIRE((SetCharacterVarCalls(characterInterface.db).size() == 1 && SetCharacterVarCalls(characterInterface.db)[0].name == "TestVar" && SetCharacterVarCalls(characterInterface.db)[0].value == 5 && SetCharacterVarCalls(characterInterface.db)[0].expiry == 4102444800U), "PlayerSetVarExpiration should persist the current value with the new expiry");
}

TEST_CASE("Map runtime apply player clear vars with prefix erases matching only", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.vars.push_back({ "TestFoo", 1, 0 });
    character.vars.push_back({ "TestBar", 2, 0 });
    character.vars.push_back({ "OtherVar", 3, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction clearPrefix;
    clearPrefix.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerClearVarsWithPrefix;
    clearPrefix.varName       = "Test";
    luaRuntime.runtimeActions = { clearPrefix };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerClearVarsWithPrefix setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerClearVarsWithPrefix stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerClearVarsWithPrefix stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1 && session->character->vars[0].name == "OtherVar"), "PlayerClearVarsWithPrefix should erase only matching-prefix RAM entries");
    BAHAMUT_REQUIRE((DeleteCharacterVarsByPrefixCalls(characterInterface.db).size() == 1 && DeleteCharacterVarsByPrefixCalls(characterInterface.db)[0].characterId == 0x100 && DeleteCharacterVarsByPrefixCalls(characterInterface.db)[0].prefix == "Test"), "PlayerClearVarsWithPrefix should persist via DeleteCharacterVarsByPrefix");
}

TEST_CASE("Map runtime apply player set local var stores on session only", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setLocalVar;
    setLocalVar.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar;
    setLocalVar.varName       = "Scratch";
    setLocalVar.localVarValue = 7;
    luaRuntime.runtimeActions = { setLocalVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetLocalVar setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetLocalVar stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetLocalVar stream should process");
    BAHAMUT_REQUIRE(session != nullptr, "PlayerSetLocalVar should resolve the session");

    const auto found = session->localVars.find("Scratch");
    BAHAMUT_REQUIRE((found != session->localVars.end() && found->second == 7), "PlayerSetLocalVar should store the value on session.localVars");
    BAHAMUT_REQUIRE((session->character.has_value() && session->character->vars.empty()), "PlayerSetLocalVar should never touch persisted character vars");
    BAHAMUT_REQUIRE((SetCharacterVarCalls(characterInterface.db).empty() && IncrementCharacterVarCalls(characterInterface.db).empty() && DeleteCharacterVarCalls(characterInterface.db).empty() && DeleteCharacterVarsByPrefixCalls(characterInterface.db).empty()), "PlayerSetLocalVar should never call the character var repository");
}

TEST_CASE("Map runtime apply player set local var full range round trips", "[map][map-runtime-quest]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setLocalVar;
    setLocalVar.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetLocalVar;
    setLocalVar.varName       = "BigScratch";
    setLocalVar.localVarValue = 0xFFFFFFFFU;
    luaRuntime.runtimeActions = { setLocalVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetLocalVar full-range setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetLocalVar full-range stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerSetLocalVar full-range stream should process");
    BAHAMUT_REQUIRE(session != nullptr, "PlayerSetLocalVar full-range should resolve the session");

    const auto found = session->localVars.find("BigScratch");
    BAHAMUT_REQUIRE((found != session->localVars.end() && found->second == 0xFFFFFFFFU), "PlayerSetLocalVar should carry the full uint32 range into session.localVars");
}

TEST_CASE("Map runtime apply player set var failed repository leaves ram unchanged", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kSetGenericCharacterVarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction setVar;
    setVar.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar;
    setVar.varName            = "TestVar";
    setVar.varValue           = 5;
    setVar.varExpiry          = 123;
    luaRuntime.runtimeActions = { setVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerSetVar repository-failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerSetVar repository-failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "PlayerSetVar repository-failure stream should report failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "PlayerSetVar repository-failure should preserve the repository error");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.empty()), "PlayerSetVar repository failure should leave RAM vars unchanged");
    BAHAMUT_REQUIRE(SetCharacterVarCalls(characterInterface.db).size() == 1, "PlayerSetVar repository failure should still attempt the repository call");
}

TEST_CASE("Map runtime apply player increment var overflow is a no-op", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithVar("Counter", 2147483647, 0));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction incrementVar;
    incrementVar.kind         = bahamut::map::MapLuaRuntimeActionKind::PlayerIncrementVar;
    incrementVar.varName      = "Counter";
    incrementVar.varValue     = 1;
    luaRuntime.runtimeActions = { incrementVar };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "PlayerIncrementVar overflow setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "PlayerIncrementVar overflow stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "PlayerIncrementVar overflow stream should process (soft no-op)");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->vars.size() == 1 && session->character->vars[0].value == 2147483647), "PlayerIncrementVar overflow should leave the RAM value unchanged");
    BAHAMUT_REQUIRE((IncrementCharacterVarCalls(characterInterface.db).empty() && SetCharacterVarCalls(characterInterface.db).empty()), "PlayerIncrementVar overflow should never call the repository");
}

TEST_CASE("Login runtime routes Lua quest counter actions", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 110001;
    quest.questData    = "{}";
    quest.questFlags   = 0;
    quest.currentPhase = 1;
    character.scenarioQuests.push_back(std::move(quest));
    // Counters seed through the named CharVar, not the row.
    character.vars.push_back({ "Quest[110001]Counter0", 5, 0 });
    character.vars.push_back({ "Quest[110001]Counter2", 10, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction incCounter;
    incCounter.kind          = bahamut::map::MapLuaRuntimeActionKind::QuestIncCounter;
    incCounter.actorId       = questActorId;
    incCounter.counterIndex  = 0;
    incCounter.counterAmount = 3;

    bahamut::map::MapLuaRuntimeAction setCounter;
    setCounter.kind         = bahamut::map::MapLuaRuntimeActionKind::QuestSetCounter;
    setCounter.actorId      = questActorId;
    setCounter.counterIndex = 2;
    setCounter.counterValue = 99;

    bahamut::map::MapLuaRuntimeAction setCounter3;
    setCounter3.kind         = bahamut::map::MapLuaRuntimeActionKind::QuestSetCounter;
    setCounter3.actorId      = questActorId;
    setCounter3.counterIndex = 3;
    setCounter3.counterValue = 42;

    bahamut::map::MapLuaRuntimeAction ignoredIndex;
    ignoredIndex.kind          = bahamut::map::MapLuaRuntimeActionKind::QuestIncCounter;
    ignoredIndex.actorId       = questActorId;
    ignoredIndex.counterIndex  = 4;
    ignoredIndex.counterAmount = 1;

    bahamut::map::MapLuaRuntimeAction clampedDec;
    clampedDec.kind          = bahamut::map::MapLuaRuntimeActionKind::QuestIncCounter;
    clampedDec.actorId       = questActorId;
    clampedDec.counterIndex  = 1;
    clampedDec.counterAmount = -50;

    luaRuntime.runtimeActions = { incCounter, setCounter, setCounter3, ignoredIndex, clampedDec };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest counter setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest counter stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const auto                      findVar = [session](const std::string& name) -> std::optional<std::int32_t>
    {
        if (session == nullptr || !session->character.has_value())
        {
            return std::nullopt;
        }
        for (const bahamut::map::CharacterVar& var : session->character->vars)
        {
            if (var.name == name)
            {
                return var.value;
            }
        }
        return std::nullopt;
    };
    const std::optional<std::int32_t> counter0 = findVar("Quest[110001]Counter0");
    const std::optional<std::int32_t> counter1 = findVar("Quest[110001]Counter1");
    const std::optional<std::int32_t> counter2 = findVar("Quest[110001]Counter2");
    const std::optional<std::int32_t> counter3 = findVar("Quest[110001]Counter3");
    const auto                        setCalls = SetCharacterVarCalls(characterInterface.db);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua quest counter stream should process");
    BAHAMUT_REQUIRE(setCalls.size() == 4, "login Lua quest counter actions should persist as CharVar writes");
    BAHAMUT_REQUIRE((setCalls[0].name == "Quest[110001]Counter0" && setCalls[0].value == 8), "login Lua quest IncCounter should persist the incremented CharVar");
    BAHAMUT_REQUIRE((setCalls[1].name == "Quest[110001]Counter2" && setCalls[1].value == 99), "login Lua quest setCounter should persist the hard-set CharVar");
    BAHAMUT_REQUIRE((setCalls[2].name == "Quest[110001]Counter3" && setCalls[2].value == 42), "login Lua quest setCounter should persist counter 3's CharVar");
    BAHAMUT_REQUIRE((setCalls[3].name == "Quest[110001]Counter1" && setCalls[3].value == 0), "login Lua quest IncCounter should clamp negative below zero");
    BAHAMUT_REQUIRE((counter0.has_value() && *counter0 == 8), "login Lua quest IncCounter should update the in-memory CharVar");
    BAHAMUT_REQUIRE((counter1.has_value() && *counter1 == 0), "login Lua quest IncCounter should leave the clamped CharVar at floor");
    BAHAMUT_REQUIRE((counter2.has_value() && *counter2 == 99), "login Lua quest setCounter should update the in-memory CharVar");
    BAHAMUT_REQUIRE((counter3.has_value() && *counter3 == 42), "login Lua quest setCounter should create the in-memory CharVar");
}

TEST_CASE("Login runtime routes Lua quest NPC LS msg scratchpad", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 110001;
    quest.questData    = "{}";
    quest.currentPhase = 3;
    character.scenarioQuests.push_back(std::move(quest));

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction newMsg;
    newMsg.kind               = bahamut::map::MapLuaRuntimeActionKind::QuestNewNpcLsMsg;
    newMsg.actorId            = questActorId;
    newMsg.npcLinkshellId     = 1;
    luaRuntime.runtimeActions = { newMsg };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "login Lua NpcLs setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua NpcLs stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*             session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterScenarioQuest* persistedQuest =
        session != nullptr && session->character.has_value() && !session->character->scenarioQuests.empty()
            ? &session->character->scenarioQuests[0]
            : nullptr;

    const std::vector<SavedScenarioQuestCall> saved = SavedScenarioQuestCalls(characterInterface.db);
    const bahamut::protocol::SubPacket*       glow  = nullptr;
    const bahamut::protocol::SubPacket*       owned = nullptr;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2))
        {
            continue;
        }
        if (ReadUInt16At(packet.payload, 0x04) == 25118)
        {
            owned = &packet;
        }
        else if (ReadUInt16At(packet.payload, 0x04) == 25119)
        {
            glow = &packet;
        }
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua NpcLs stream should process");
    BAHAMUT_REQUIRE((saved.size() == 1 && saved[0].quest.npcLsFrom == 1 && saved[0].quest.npcLsMsgStep == 1), "newNpcLsMsg should persist the NpcLs scratchpad");
    BAHAMUT_REQUIRE((persistedQuest != nullptr && persistedQuest->npcLsFrom == 1 && persistedQuest->npcLsMsgStep == 1), "newNpcLsMsg should arm the in-memory scratchpad");
    BAHAMUT_REQUIRE(owned != nullptr, "newNpcLsMsg on an unowned linkshell should toast text 25118");
    BAHAMUT_REQUIRE(glow != nullptr, "newNpcLsMsg should toast the pearl-glow text 25119");
    BAHAMUT_REQUIRE((glow != nullptr && glow->payload[0x08] == 0x00 && ReadBigEndianUInt32At(glow->payload, 0x09) == 1), "the pearl-glow toast should carry the 1-based sender index");
}

TEST_CASE("Login runtime routes Lua quest clear data", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 110001;
    quest.questData    = "{}";
    quest.questFlags   = 0x000000FFU;
    quest.currentPhase = 3;
    quest.counters     = { 5, 6, 7 };
    character.scenarioQuests.push_back(std::move(quest));

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction clearData;
    clearData.kind            = bahamut::map::MapLuaRuntimeActionKind::QuestClearData;
    clearData.actorId         = questActorId;
    luaRuntime.runtimeActions = { clearData };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest clear setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest clear stream should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });

    bahamut::map::MapSession* armSession = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((armSession != nullptr && armSession->character.has_value() && !armSession->character->scenarioQuests.empty()), "login Lua quest clear session should be armable post-load");
    armSession->character->scenarioQuests[0].npcLsFrom    = 2;
    armSession->character->scenarioQuests[0].npcLsMsgStep = 4;

    bahamut::map::MapRuntimeResult result =
        RunControlThenClientStream(runtime, std::move(beginResult), *bytes);
    const bahamut::map::MapSession*             session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterScenarioQuest* persistedQuest =
        session != nullptr && session->character.has_value() && !session->character->scenarioQuests.empty()
            ? &session->character->scenarioQuests[0]
            : nullptr;

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua quest clear stream should process");
    BAHAMUT_REQUIRE(!SavedScenarioQuestCalls(characterInterface.db).empty(), "clearQuestData should persist the cleared quest");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.questFlags == 0, "clearQuestData should persist zeroed flags");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.currentPhase == 0, "clearQuestData should persist the reset journal phase");
    BAHAMUT_REQUIRE((SavedScenarioQuestCalls(characterInterface.db)[0].quest.counters[0] == 0 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.counters[1] == 0 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.counters[2] == 0), "clearQuestData should persist zeroed counters");
    BAHAMUT_REQUIRE((persistedQuest != nullptr && persistedQuest->currentPhase == 0 && persistedQuest->questFlags == 0 && persistedQuest->counters[0] == 0), "clearQuestData should zero the in-memory quest state");
    BAHAMUT_REQUIRE((persistedQuest != nullptr && persistedQuest->npcLsFrom == 0 && persistedQuest->npcLsMsgStep == 0), "clearQuestData should reset the armed NpcLs scratchpad");
}

TEST_CASE("Login runtime routes Lua quest clear flags", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 110001;
    quest.questData    = "{}";
    quest.questFlags   = 0x000000FFU;
    quest.currentPhase = 3;
    quest.counters     = { 5, 6, 7 };
    character.scenarioQuests.push_back(std::move(quest));

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction clearFlags;
    clearFlags.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestClearFlags;
    clearFlags.actorId        = questActorId;
    luaRuntime.runtimeActions = { clearFlags };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest clear-flags setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest clear-flags stream should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });

    bahamut::map::MapSession* armSession = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((armSession != nullptr && armSession->character.has_value() && !armSession->character->scenarioQuests.empty()), "login Lua quest clear-flags session should be armable post-load");
    armSession->character->scenarioQuests[0].npcLsFrom    = 2;
    armSession->character->scenarioQuests[0].npcLsMsgStep = 4;

    bahamut::map::MapRuntimeResult result =
        RunControlThenClientStream(runtime, std::move(beginResult), *bytes);
    const bahamut::map::MapSession*             session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterScenarioQuest* persistedQuest =
        session != nullptr && session->character.has_value() && !session->character->scenarioQuests.empty()
            ? &session->character->scenarioQuests[0]
            : nullptr;

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua quest clear-flags stream should process");
    BAHAMUT_REQUIRE(!SavedScenarioQuestCalls(characterInterface.db).empty(), "clearQuestFlags should persist the quest");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.questFlags == 0, "clearQuestFlags should persist zeroed flags");
    BAHAMUT_REQUIRE((SavedScenarioQuestCalls(characterInterface.db)[0].quest.counters[0] == 5 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.counters[1] == 6 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.counters[2] == 7), "clearQuestFlags should preserve counters");
    BAHAMUT_REQUIRE((persistedQuest != nullptr && persistedQuest->questFlags == 0 && persistedQuest->counters[0] == 5), "clearQuestFlags should zero flags but keep counters in memory");
    BAHAMUT_REQUIRE((persistedQuest != nullptr && persistedQuest->npcLsFrom == 2 && persistedQuest->npcLsMsgStep == 4), "clearQuestFlags should keep the armed NpcLs scratchpad");
}

TEST_CASE("Login runtime emits quest completion attention", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 1 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook     = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.questHookExecuted     = true;
    luaRuntime.questHookReturnValues = { LuaBoolean(true) };

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind            = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId         = questActorId;
    nextPhase.questPhase      = 2;
    nextPhase.questActorName  = "Etc5g0";
    luaRuntime.runtimeActions = { nextPhase };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest completion setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest completion stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua quest completion stream should process");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls.size() == 1, "login Lua quest completion should call completion hook");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls[0].questId == 120005, "login Lua quest completion should use quest id");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls[0].functionName == "canCompleteQuest", "login Lua quest completion should call source-backed hook");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls[0].optional, "login Lua quest completion hook should be optional");
    BAHAMUT_REQUIRE(result.clientSends.size() == 3, "login Lua quest completion should emit phase and completion packets");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25116, 120005, "login Lua quest completion phase projection");
    ExpectQuestCompletionDataPacket(result.clientSends[1], 0x100, 120005, "login Lua quest completion attention data");
    ExpectQuestGameMessagePacket(result.clientSends[2], 25225, 120005, "login Lua quest completion attention message");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "login Lua quest completion should only persist the source-backed phase save");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.currentPhase == 2, "login Lua quest completion should persist completed phase");
}

TEST_CASE("Login runtime routes Etc3g0 continuation", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120003U;
    character.scenarioQuests.push_back(
        { 2, 120003, "{}", (1U << 0) | (1U << 1) | (1U << 2) | (1U << 8), 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeStatus incomplete;
    incomplete.executed     = true;
    incomplete.returnValues = { LuaBoolean(false) };

    bahamut::map::MapLuaRuntimeStatus complete;
    complete.executed            = true;
    complete.returnValues        = { LuaBoolean(true) };
    luaRuntime.questHookStatuses = { incomplete, complete };

    bahamut::map::MapLuaRuntimeAction setFlag;
    setFlag.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestSetFlag;
    setFlag.actorId        = questActorId;
    setFlag.questActorName = "Etc3g0";
    setFlag.questFlagIndex = 4;
    setFlag.questFlagValue = true;

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId        = questActorId;
    nextPhase.questActorName = "Etc3g0";
    nextPhase.questPhase     = 243;

    bahamut::map::MapLuaRuntimeAction completeQuest;
    completeQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest;
    completeQuest.actorId        = questActorId;
    completeQuest.questId        = 120003;
    completeQuest.questActorName = "Etc3g0";
    luaRuntime.runtimeActions    = { setFlag, nextPhase, completeQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua Etc3g0 continuation setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua Etc3g0 continuation stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    const std::vector<QuestCompletionCall> completeCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kCompleteCharacterScenarioQuestSql);
    const std::vector<QuestCompletionCall> removeCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kRemoveCharacterScenarioQuestSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua Etc3g0 continuation should process");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls.size() == 3, "login Lua Etc3g0 continuation should check objectives after flag and phase, then run the post-completion CharVar reset hook");
    BAHAMUT_REQUIRE((luaRuntime.questHookCalls[0].questId == 120003 && luaRuntime.questHookCalls[1].questId == 120003), "login Lua Etc3g0 continuation should use selected quest id");
    BAHAMUT_REQUIRE((luaRuntime.questHookCalls[0].functionName == "canCompleteQuest" && luaRuntime.questHookCalls[1].functionName == "canCompleteQuest"), "login Lua Etc3g0 continuation should use source objective hook");
    BAHAMUT_REQUIRE((luaRuntime.questHookCalls[0].optional && luaRuntime.questHookCalls[1].optional), "login Lua Etc3g0 objective hooks should be optional");
    BAHAMUT_REQUIRE((luaRuntime.questHookCalls[2].questId == 120003 && luaRuntime.questHookCalls[2].functionName == "onCompleteQuest" && luaRuntime.questHookCalls[2].optional), "login Lua Etc3g0 continuation should run the optional post-completion CharVar reset hook");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "login Lua Etc3g0 continuation should emit phase, attention, complete, and clear");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25116, 120003, "login Lua Etc3g0 phase projection");
    ExpectQuestCompletionDataPacket(result.clientSends[1], 0x100, 120003, "login Lua Etc3g0 attention data");
    ExpectQuestGameMessagePacket(result.clientSends[2], 25225, 120003, "login Lua Etc3g0 attention message");
    ExpectQuestGameMessagePacket(result.clientSends[3], 25086, 120003, "login Lua Etc3g0 complete message");
    ExpectQuestJournalUpdatePacket(result.clientSends[4], 0x100, 2, 0, "login Lua Etc3g0 journal clear");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 2, "login Lua Etc3g0 continuation should persist flag and phase");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.questFlags == ((1U << 0) | (1U << 1) | (1U << 2) | (1U << 4) | (1U << 8)), "login Lua Etc3g0 continuation should persist Khuma Moshroca flag");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[1].quest.currentPhase == 243, "login Lua Etc3g0 continuation should persist completion phase");
    BAHAMUT_REQUIRE((completeCalls.size() == 1 && completeCalls[0].questId == (questActorId & bahamut::map::kCharacterScenarioQuestIdMask) && removeCalls.size() == 1 && removeCalls[0].questId == (questActorId & bahamut::map::kCharacterScenarioQuestIdMask)), "login Lua Etc3g0 continuation should persist completion and active delete together");
    BAHAMUT_REQUIRE((completeCalls[0].inTransaction && removeCalls[0].inTransaction), "login Lua Etc3g0 continuation should not use separate quest writes (both calls run inside the atomic CompleteScenarioQuestAndRemoveActive transaction)");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.empty()), "login Lua Etc3g0 continuation should clear active quest state");
}

TEST_CASE("Login runtime routes Lua complete quest action", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 2 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction completeQuest;
    completeQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest;
    completeQuest.actorId        = questActorId;
    completeQuest.questId        = 120005;
    completeQuest.questActorName = "Etc5g0";
    luaRuntime.runtimeActions    = { completeQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua completeQuest setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua completeQuest stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    const std::vector<QuestCompletionCall> completeQuestCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kCompleteCharacterScenarioQuestSql);
    const std::vector<QuestCompletionCall> removeQuestCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kRemoveCharacterScenarioQuestSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua completeQuest stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "login Lua completeQuest should emit complete message and journal clear");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25086, 120005, "login Lua completeQuest complete message");
    ExpectQuestJournalUpdatePacket(result.clientSends[1], 0x100, 2, 0, "login Lua completeQuest journal clear");
    BAHAMUT_REQUIRE((completeQuestCalls.size() == 1 && completeQuestCalls[0].characterId == 0x100), "login Lua completeQuest should complete and remove quest for character");
    BAHAMUT_REQUIRE((removeQuestCalls.size() == 1 && completeQuestCalls[0].questId == (questActorId & bahamut::map::kCharacterScenarioQuestIdMask) && removeQuestCalls[0].questId == (questActorId & bahamut::map::kCharacterScenarioQuestIdMask)), "login Lua completeQuest should pass packed quest id to saved completion contract");
    BAHAMUT_REQUIRE((completeQuestCalls[0].inTransaction && removeQuestCalls[0].inTransaction), "login Lua completeQuest should not use separate quest writes (both calls run inside the atomic transaction)");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.empty()), "login Lua completeQuest should remove active scenario quest state");
    BAHAMUT_REQUIRE((session->character->completedQuests.size() == 1 && session->character->completedQuests[0] == 120005), "login Lua completeQuest should seed the in-session completed quest list");
    BAHAMUT_REQUIRE(session->activeQuests.find(120005) == session->activeQuests.end(), "login Lua completeQuest should remove the quest from active quests");
}

TEST_CASE("Login runtime complete quest appends completed quest once", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 2 });
    character.completedQuests.push_back(120005);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction completeQuest;
    completeQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest;
    completeQuest.actorId        = questActorId;
    completeQuest.questId        = 120005;
    completeQuest.questActorName = "Etc5g0";
    luaRuntime.runtimeActions    = { completeQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua completeQuest dedup setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua completeQuest dedup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua completeQuest dedup stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua completeQuest dedup should keep session character");
    BAHAMUT_REQUIRE(session->character->completedQuests.size() == 1, "login Lua completeQuest should not duplicate an already-completed quest id");
    BAHAMUT_REQUIRE(session->character->completedQuests[0] == 120005, "login Lua completeQuest dedup should preserve the completed quest id");
}

TEST_CASE("Login runtime stops on Lua complete quest persistence failure", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 2 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kRemoveCharacterScenarioQuestSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction completeQuest;
    completeQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest;
    completeQuest.actorId        = questActorId;
    completeQuest.questId        = 120005;
    completeQuest.questActorName = "Etc5g0";
    luaRuntime.runtimeActions    = { completeQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua completeQuest persistence failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua completeQuest persistence failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    const std::vector<QuestCompletionCall> completeQuestCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kCompleteCharacterScenarioQuestSql);
    const std::vector<QuestCompletionCall> removeQuestCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kRemoveCharacterScenarioQuestSql);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua completeQuest persistence failure should stop runtime");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua completeQuest persistence failure should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "login Lua completeQuest persistence failure should preserve repository error");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action PlayerCompleteQuest", 0) == 0, "login Lua completeQuest persistence failure should name the failed action");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua completeQuest persistence failure should not emit completion packets");
    BAHAMUT_REQUIRE((completeQuestCalls.size() == 1 && completeQuestCalls[0].characterId == 0x100), "login Lua completeQuest persistence failure should call saved completion contract");
    BAHAMUT_REQUIRE((removeQuestCalls.size() == 1 && completeQuestCalls[0].questId == (questActorId & bahamut::map::kCharacterScenarioQuestIdMask) && removeQuestCalls[0].questId == (questActorId & bahamut::map::kCharacterScenarioQuestIdMask)), "login Lua completeQuest persistence failure should pass packed quest id");
    BAHAMUT_REQUIRE((completeQuestCalls[0].inTransaction && removeQuestCalls[0].inTransaction), "login Lua completeQuest persistence failure should not use separate quest writes (both calls run inside the atomic transaction)");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.size() == 1), "login Lua completeQuest persistence failure should preserve active quest state");
}

// Completion must re-derive at SEQ_COMPLETE (65534) and drain every
// registered ENpc as stale.
TEST_CASE("Login runtime complete quest drains registered ENPC overlay", "[map][map-runtime-quest]")
{
    constexpr std::uint32_t kQuestId       = 110010; // man0u1, Court in the Sands
    constexpr std::uint32_t kMomodiClassId = 1000841;
    const std::uint32_t     momodiActorId  = bahamut::map::MakeNpcActorId(209, 1);
    const std::uint32_t     questActorId   = bahamut::map::kCharacterScenarioQuestPrefix | kQuestId;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 5, kQuestId, "{}", 0, 105 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kMomodiClassId;
    entry.actorId      = momodiActorId; // static fallback; no live spawn needed for this test
    entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
    entry.conditions.emoteEventConditions.push_back({ 4, 0, 0, "emoteDefault" });

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.questEnpcs = std::move(registry);
    luaRuntime.questEnpcs->Register(std::move(entry));

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "completeQuest enpc-drain setup packets should build");
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "completeQuest enpc-drain stream should build");

    // Stage 1: plain login with no runtime actions armed. HydrateActiveQuestsFromCharacter
    // (fired at OnBeginLogin, map_runtime.cpp ApplyLuaHook) rebuilds session->activeQuests
    // from the character's scenario quest rows with empty ENpc state, so any registration
    // staged before login would be wiped; stage it on the hydrated quest instead, below.
    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr && session->character.has_value()), "completeQuest enpc-drain login should succeed");

    // Simulates the quest's own onStateChange having last registered Momodi
    // with flag.PLATE, as man0u1's SEQ_105 arm does -- staged on the HYDRATED
    // quest entry (the seed row above guarantees hydration created it) so it
    // survives to the completion action fired in stage 2.
    auto hydratedQuest = session->activeQuests.find(kQuestId);
    BAHAMUT_REQUIRE(hydratedQuest != session->activeQuests.end(), "completeQuest enpc-drain login should hydrate the man0u1 quest entry");
    (void)hydratedQuest->second.state.AddEnpc(
        bahamut::map::QuestEnpc{ kMomodiClassId, 2, true, true, false, false });

    // Stage 2: a ZoneInComplete ack re-fires OnZoneIn through the reestablish
    // path (ApplyZoneInCompleteReestablish, map_runtime_transport.cpp), a second
    // hook call distinct from the login stream's own OnZoneIn dispatch.
    // Arming the fake's action on OnZoneIn (rather than OnLogin) fires
    // completeQuest against the now-registered quest, after hydration.
    bahamut::map::MapLuaRuntimeAction completeQuest;
    completeQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest;
    completeQuest.actorId        = questActorId;
    completeQuest.questId        = kQuestId;
    completeQuest.questActorName = "Man0u1";
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnZoneIn;
    luaRuntime.runtimeActions    = { completeQuest };

    std::optional<bahamut::protocol::SubPacket> ack = BuildZoneInCompletePacket(0x100, 1);
    BAHAMUT_REQUIRE(ack.has_value(), "completeQuest enpc-drain ack packet should build");
    std::optional<std::vector<std::uint8_t>> ackBytes = MakeStream({ *ack });
    BAHAMUT_REQUIRE(ackBytes.has_value(), "completeQuest enpc-drain ack stream should build");

    bahamut::map::MapRuntimeResult result = runtime.ProcessClientPacketStream(*ackBytes);

    const auto containsFromMomodi =
        [&result, momodiActorId](bahamut::protocol::MapServerOpcode opcode)
    {
        return std::any_of(
            result.clientSends.begin(),
            result.clientSends.end(),
            [opcode, momodiActorId](const bahamut::protocol::SubPacket& packet)
            {
                return HasOpcode(packet, opcode) && packet.header.sourceId == momodiActorId;
            });
    };

    BAHAMUT_REQUIRE(result.Succeeded(), "completeQuest enpc-drain stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() >= 2, "completeQuest enpc-drain should still emit the complete message and journal clear");
    ExpectQuestGameMessagePacket(result.clientSends.front(), 25086, kQuestId, "completeQuest enpc-drain complete message");
    ExpectQuestJournalUpdatePacket(result.clientSends.back(), 0x100, 5, 0, "completeQuest enpc-drain journal clear");
    BAHAMUT_REQUIRE(containsFromMomodi(bahamut::protocol::MapServerOpcode::SetEventStatus), "completing the quest should clear Momodi's registered talk/emote/push status "
                                                                                            "(pre-fix: ApplyLuaPlayerCompleteQuest never looks up the active quest, so no "
                                                                                            "SetEventStatus sourced from Momodi is ever emitted)");
    BAHAMUT_REQUIRE(containsFromMomodi(bahamut::protocol::MapServerOpcode::SetActorQuestGraphic), "completing the quest should clear Momodi's quest-icon graphic "
                                                                                                  "(pre-fix: no SetActorQuestGraphic sourced from Momodi is ever emitted, "
                                                                                                  "leaving the flag.PLATE icon stuck on the live client)");
}

TEST_CASE("Login runtime routes Lua abandon quest action", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 2 });
    character.completedQuests.push_back(999001);

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction abandonQuest;
    abandonQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerAbandonQuest;
    abandonQuest.actorId        = questActorId;
    abandonQuest.questId        = 120005;
    abandonQuest.questActorName = "Etc5g0";
    luaRuntime.runtimeActions   = { abandonQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua abandonQuest setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua abandonQuest stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    const std::vector<QuestCompletionCall> abandonRemoveCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kRemoveCharacterScenarioQuestSql);
    const std::vector<QuestCompletionCall> abandonCompleteCalls =
        QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kCompleteCharacterScenarioQuestSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua abandonQuest stream should process");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls.size() == 1, "login Lua abandonQuest should call the onAbandonQuest hook");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls[0].questId == 120005, "login Lua abandonQuest hook should use the abandoned quest id");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls[0].functionName == "onAbandonQuest", "login Lua abandonQuest should call the abandon hook by name");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls[0].optional, "login Lua abandonQuest hook should be optional");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "login Lua abandonQuest should emit the abandon message and journal clear");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25236, 120005, "login Lua abandonQuest abandon message");
    ExpectQuestJournalUpdatePacket(result.clientSends[1], 0x100, 2, 0, "login Lua abandonQuest journal clear");
    BAHAMUT_REQUIRE((abandonRemoveCalls.size() == 1 && abandonRemoveCalls[0].characterId == 0x100), "login Lua abandonQuest should call RemoveScenarioQuest for character");
    BAHAMUT_REQUIRE(abandonRemoveCalls[0].questId == (questActorId & bahamut::map::kCharacterScenarioQuestIdMask), "login Lua abandonQuest should pass the packed quest id to RemoveScenarioQuest");
    BAHAMUT_REQUIRE(!abandonRemoveCalls[0].inTransaction, "login Lua abandonQuest should call the standalone RemoveScenarioQuest, not the atomic complete-and-remove transaction");
    BAHAMUT_REQUIRE(abandonCompleteCalls.empty(), "login Lua abandonQuest should never touch the completed-quest writes");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.empty()), "login Lua abandonQuest should clear the active scenario quest");
    BAHAMUT_REQUIRE(session->activeQuests.empty(), "login Lua abandonQuest should clear the activeQuests ENpc mirror too");
    BAHAMUT_REQUIRE((session->character->completedQuests.size() == 1 && session->character->completedQuests[0] == 999001), "login Lua abandonQuest should leave the completed quest list untouched");
}

TEST_CASE("Login runtime abandoning a missing quest is a no-op", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 2 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction abandonQuest;
    abandonQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerAbandonQuest;
    abandonQuest.actorId        = bahamut::map::kCharacterScenarioQuestPrefix | 999999U;
    abandonQuest.questId        = 999999;
    abandonQuest.questActorName = "MissingQuest";
    luaRuntime.runtimeActions   = { abandonQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua abandonQuest not-found setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua abandonQuest not-found stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua abandonQuest not-found stream should process");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua abandonQuest not-found should emit no packets");
    BAHAMUT_REQUIRE(QuestCompletionCallsMatching(characterInterface.db, bahamut::map::kRemoveCharacterScenarioQuestSql).empty(), "login Lua abandonQuest not-found should not call RemoveScenarioQuest");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.size() == 1), "login Lua abandonQuest not-found should leave the active quest untouched");
}

TEST_CASE("Login runtime skips incomplete quest completion", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 1 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook     = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.questHookExecuted     = true;
    luaRuntime.questHookReturnValues = { LuaBoolean(false) };

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind            = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId         = questActorId;
    nextPhase.questPhase      = 2;
    nextPhase.questActorName  = "Etc5g0";
    luaRuntime.runtimeActions = { nextPhase };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua incomplete quest setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua incomplete quest stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua incomplete quest stream should process");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls.size() == 1, "login Lua incomplete quest should still call completion hook");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login Lua incomplete quest should only emit phase projection");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25116, 120005, "login Lua incomplete quest phase projection");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "login Lua incomplete quest should persist only phase save");
}

TEST_CASE("Login runtime skips missing quest completion hook", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    const std::uint32_t         questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 120005U;
    character.scenarioQuests.push_back({ 2, 120005, "{}", 0, 1 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind            = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId         = questActorId;
    nextPhase.questPhase      = 2;
    nextPhase.questActorName  = "MissingQuest";
    luaRuntime.runtimeActions = { nextPhase };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua missing quest completion setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua missing quest completion stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua missing quest completion stream should process");
    BAHAMUT_REQUIRE(luaRuntime.questHookCalls.size() == 1, "login Lua missing quest completion should still call optional hook");
    BAHAMUT_REQUIRE(!luaRuntime.questHookExecuted, "login Lua missing quest completion fixture should mark hook skipped");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login Lua missing quest completion should only emit phase projection");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25116, 120005, "login Lua missing quest completion phase projection");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "login Lua missing quest completion should persist only phase save");
}

TEST_CASE("Login runtime rejects missing Lua quest state action", "[map][map-runtime-quest]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind            = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId         = bahamut::map::kCharacterScenarioQuestPrefix | 999999U;
    nextPhase.questPhase      = 12;
    luaRuntime.runtimeActions = { nextPhase };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua missing quest setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua missing quest stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua missing quest action should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua missing quest action should report Lua failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "login Lua missing quest action should mark action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action QuestNextPhase", 0) == 0, "login Lua missing quest action should name the failed action");
}

TEST_CASE("Login runtime routes Lua add quest action", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 2, 110001, "{}", 0, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addQuest;
    addQuest.kind             = bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest;
    addQuest.actorId          = bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    addQuest.questId          = 110005;
    addQuest.questActorName   = "Man0g0";
    luaRuntime.runtimeActions = { addQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua addQuest setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua addQuest stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession*             session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterScenarioQuest* addedQuest =
        session != nullptr && session->character.has_value() && session->character->scenarioQuests.size() == 2
            ? &session->character->scenarioQuests[1]
            : nullptr;
    const bahamut::map::Quest* activeQuest =
        session != nullptr ? bahamut::map::FindQuestById(*session, 110005) : nullptr;

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua addQuest stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 3, "login Lua addQuest action should emit journal and accept messages");
    ExpectQuestJournalUpdatePacket(result.clientSends[0], 0x100, 0, bahamut::map::kCharacterScenarioQuestPrefix | 110005U, "login Lua addQuest journal cache");
    ExpectQuestGameMessagePacket(result.clientSends[1], 25224, 110005, "login Lua addQuest accepted projection");
    ExpectQuestGameMessagePacket(result.clientSends[2], 25116, 110005, "login Lua addQuest phase projection");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "login Lua addQuest should persist the add exactly once");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].characterId == 0x100, "login Lua addQuest should persist for the character");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.slot == 0, "login Lua addQuest should persist the allocated slot");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.questId == 110005, "login Lua addQuest should persist the quest id");
    BAHAMUT_REQUIRE((addedQuest != nullptr && addedQuest->slot == 0), "login Lua addQuest should allocate the first free scenario slot");
    BAHAMUT_REQUIRE((addedQuest != nullptr && addedQuest->questId == 110005), "login Lua addQuest should store the quest id");
    BAHAMUT_REQUIRE((addedQuest != nullptr && addedQuest->PackedQuestId() == (bahamut::map::kCharacterScenarioQuestPrefix | 110005U)), "login Lua addQuest should preserve packed quest id");
    BAHAMUT_REQUIRE((addedQuest != nullptr && addedQuest->questData == "{}"), "login Lua addQuest should initialize quest data");
    BAHAMUT_REQUIRE((addedQuest != nullptr && addedQuest->questFlags == 0), "login Lua addQuest should initialize quest flags");
    BAHAMUT_REQUIRE((addedQuest != nullptr && addedQuest->currentPhase == 0), "login Lua addQuest should initialize quest phase");
    BAHAMUT_REQUIRE(activeQuest != nullptr, "login Lua addQuest should activate the quest for same-hook ENpc lookups");
    BAHAMUT_REQUIRE((activeQuest != nullptr && activeQuest->sequence == 0), "login Lua addQuest should seed the active quest at phase zero");
}

TEST_CASE("Login runtime routes silent Lua add quest action", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addQuest;
    addQuest.kind             = bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest;
    addQuest.actorId          = bahamut::map::kCharacterScenarioQuestPrefix | 110010U;
    addQuest.questId          = 110010;
    addQuest.questActorName   = "Man0g5";
    addQuest.questSilent      = true;
    luaRuntime.runtimeActions = { addQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login silent Lua addQuest setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login silent Lua addQuest stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login silent Lua addQuest stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login silent Lua addQuest should emit only journal update");
    ExpectQuestJournalUpdatePacket(result.clientSends[0], 0x100, 0, bahamut::map::kCharacterScenarioQuestPrefix | 110010U, "login silent Lua addQuest journal cache");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "login silent Lua addQuest should persist only the add");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db)[0].quest.questId == 110010, "login silent Lua addQuest should persist the quest id");
}

TEST_CASE("Login runtime routes Lua complete then add quest actions", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 2, 110005, "{}", 0, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t oldQuestActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    // The chain hand-off is two normal bindings; this guards the packet and
    // persistence sequence they produce together.
    bahamut::map::MapLuaRuntimeAction completeOld;
    completeOld.kind    = bahamut::map::MapLuaRuntimeActionKind::PlayerCompleteQuest;
    completeOld.actorId = oldQuestActorId;
    completeOld.questId = 110005;

    bahamut::map::MapLuaRuntimeAction addNew;
    addNew.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest;
    addNew.actorId            = bahamut::map::kCharacterScenarioQuestPrefix | 110006U;
    addNew.questId            = 110006;
    addNew.questActorName     = "Man0g1";
    luaRuntime.runtimeActions = { completeOld, addNew };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest hand-off setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest hand-off stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bool                      swapped =
        session != nullptr && session->character.has_value() && session->character->scenarioQuests.size() == 1 && session->character->scenarioQuests[0].questId == 110006;

    const std::vector<SavedQuestIdCall> completedQuestCalls =
        QuestIdCallsMatching(characterInterface.db, bahamut::map::kCompleteCharacterScenarioQuestSql);
    const std::vector<SavedQuestIdCall> removedQuestCalls =
        QuestIdCallsMatching(characterInterface.db, bahamut::map::kRemoveCharacterScenarioQuestSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua quest hand-off stream should process");
    BAHAMUT_REQUIRE(swapped, "quest hand-off should leave exactly the new quest 110006 active");
    BAHAMUT_REQUIRE((completedQuestCalls.size() == 1 && completedQuestCalls[0].questId == (oldQuestActorId & bahamut::map::kCharacterScenarioQuestIdMask) && removedQuestCalls.size() == 1 && removedQuestCalls[0].questId == (oldQuestActorId & bahamut::map::kCharacterScenarioQuestIdMask)), "quest hand-off should complete-and-remove the old quest 110005");
    BAHAMUT_REQUIRE([&characterInterface]()
                    {
                        for (const SavedScenarioQuestCall& saved : SavedScenarioQuestCalls(characterInterface.db))
                        {
                            if (saved.quest.questId == 110006)
                            {
                                return true;
                            }
                        }
                        return false;
                    }(),
                    "quest hand-off should persist the new quest 110006");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "quest hand-off should emit complete (message + journal clear) then "
                                                    "add (journal update + accept + phase) packets");
}

TEST_CASE("Login runtime refuses Lua add quest when scenario slots full", "[map][map-runtime-quest]")
{
    struct Variant
    {
        std::uint32_t questId;
        bool          silent;
        std::uint32_t recruitCompany;
        std::size_t   sends;
    };

    // A held quest re-added at capacity is not a refusal.
    const Variant variant = GENERATE(Variant{ 110100, false, 0, 1 }, Variant{ 110100, true, 0, 1 }, Variant{ 110100, false, 3, 1 }, Variant{ 110001, false, 0, 0 });
    CAPTURE(variant.questId, variant.silent, variant.recruitCompany);

    bahamut::map::CharacterCore character = MakeCharacter();
    for (std::uint16_t slot = 0; slot < 16; ++slot)
    {
        character.scenarioQuests.push_back(
            { slot, static_cast<std::uint32_t>(110001U + slot), "{}", 0, 0 });
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addQuest;
    addQuest.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest;
    addQuest.actorId             = bahamut::map::kCharacterScenarioQuestPrefix | variant.questId;
    addQuest.questId             = variant.questId;
    addQuest.questSilent         = variant.silent;
    addQuest.questRecruitCompany = variant.recruitCompany;
    luaRuntime.runtimeActions    = { addQuest };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua full addQuest setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua full addQuest stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua full addQuest stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.size() == 16), "login Lua addQuest should not add a quest when scenario slots are full");
    BAHAMUT_REQUIRE(session->character->gcRankUldah == 0U, "refused coupled addQuest should not induct");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).empty(), "login Lua full addQuest should not persist when no slot is free");
    BAHAMUT_REQUIRE(result.clientSends.size() == variant.sends, "only a new quest at capacity should be answered");
    if (variant.sends != 0)
    {
        const bahamut::protocol::SubPacket& message = result.clientSends[0];
        BAHAMUT_REQUIRE(message.header.sourceId == bahamut::map::kWorldMasterActorId, "journal full message should come from the world master");
        BAHAMUT_REQUIRE(ReadUInt16At(message.payload, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset) == 25234, "journal full message should write its text id");
        BAHAMUT_REQUIRE(message.payload[bahamut::protocol::map::kGameMessageWithoutActorLogOffset] == bahamut::protocol::map::kMessageTypeSystem, "journal full message should write the system log");
    }
}

TEST_CASE("Login runtime stops on Lua quest save failure", "[map][map-runtime-quest]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 2, 110001, "{}", 0, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kSaveCharacterScenarioQuestSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind            = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId         = bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    nextPhase.questPhase      = 12;
    luaRuntime.runtimeActions = { nextPhase };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest save failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest save failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua quest save failure should stop runtime");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua quest save failure should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "login Lua quest save failure should preserve repository error");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action QuestNextPhase", 0) == 0, "login Lua quest save failure should name the failed action");
}

TEST_CASE("Login runtime applies begin login Lua position", "[map][map-runtime-quest]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.positionHook   = bahamut::map::MapLuaHookKind::OnBeginLogin;
    luaRuntime.playerPosition = bahamut::map::CharacterPosition{ 0.016, 10.350, -36.910, 0.025 };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua position setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua position stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua position stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua position should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.x == 0.016), "login Lua position should update session x");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.y == 10.35), "login Lua position should update session y");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.z == -36.91), "login Lua position should update session z");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.rotation == 0.025), "login Lua position should update session rotation");
    BAHAMUT_REQUIRE((player != nullptr && player->position.x == 0.016), "login Lua position should update live player x");
    BAHAMUT_REQUIRE((player != nullptr && player->position.y == 10.35), "login Lua position should update live player y");
    BAHAMUT_REQUIRE((player != nullptr && player->position.z == -36.91), "login Lua position should update live player z");
    BAHAMUT_REQUIRE((player != nullptr && player->position.rotation == 0.025), "login Lua position should update live player rotation");
}

TEST_CASE("Login runtime stops on Lua hook failure", "[map][map-runtime-quest]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime(bahamut::map::MapLuaHookKind::OnBeginLogin);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua failure should stop runtime");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua failure should map runtime error");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::HookFailed, "login Lua failure should preserve hook error");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.hook == bahamut::map::MapLuaHookKind::OnBeginLogin, "login Lua failure should preserve failed hook");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.sessionId == 0x100, "login Lua failure should preserve session id");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.characterId == 0x100, "login Lua failure should preserve character id");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.zoneId == 23001, "login Lua failure should preserve zone id");
    BAHAMUT_REQUIRE(luaRuntime.calls.size() == 1, "login Lua failure should not continue to zone-in or onLogin");
    BAHAMUT_REQUIRE(result.zoneInPlans.empty(), "login Lua failure before DoZoneIn should not plan zone-in");
    BAHAMUT_REQUIRE(result.zoneInClientSends.empty(), "login Lua failure before DoZoneIn should not emit zone-in packets");
    BAHAMUT_REQUIRE((session != nullptr && session->beginLoginLuaCallCount == 0), "login Lua failure should not mark failed hook applied");
}

TEST_CASE("Login runtime uses the achievement summary", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    RegisterAchievementSummaryFixture(characterInterface.db);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    runtime.EnableAchievementLookup();

    BAHAMUT_REQUIRE(login.has_value(), "login runtime achievement summary setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login runtime achievement summary stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> latestCalls =
        characterInterface.db.callsMatching(bahamut::map::kGetLatestAchievementsSql);
    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> completedCalls =
        characterInterface.db.callsMatching(bahamut::map::kGetCompletedAchievementOffsetsSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "login runtime achievement summary stream should process");
    BAHAMUT_REQUIRE((latestCalls.size() == 1 && completedCalls.size() == 1), "login runtime should load achievement summary once");

    BAHAMUT_REQUIRE(bahamut::db::testing::ParamAs<std::uint32_t>(latestCalls[0].params.at(0)) == 0x100, "login runtime should request latest achievements for session character");
    BAHAMUT_REQUIRE(bahamut::db::testing::ParamAs<std::uint32_t>(completedCalls[0].params.at(0)) == 0x100, "login runtime should request completed achievements for session character");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 83, "login runtime achievement summary should keep zone-in send count");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[26], bahamut::protocol::MapServerOpcode::SetLatestAchievements), "login runtime should send latest achievements before inventory");
    BAHAMUT_REQUIRE((result.zoneInClientSends[26].payload[0] == 101 && result.zoneInClientSends[26].payload[4] == 202), "login runtime should write latest achievement ids from repository");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[27], bahamut::protocol::MapServerOpcode::SetCompletedAchievements), "login runtime should send completed achievements before inventory");
    BAHAMUT_REQUIRE(result.zoneInClientSends[27].payload[0] == 0x81, "login runtime should write completed achievement flags from repository");
}

TEST_CASE("equipment policy failure rejects login", "[map][map-runtime-quest]")
{
    struct NoScriptRuntime final : bahamut::map::IMapLuaRuntime
    {
        bool                                                rejectProjection = false;
        std::vector<bahamut::map::MapLuaPlayerInWorldEntry> players;

        void SetPlayersInWorld(std::vector<bahamut::map::MapLuaPlayerInWorldEntry> entries) override
        {
            players = std::move(entries);
        }

        bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
            bahamut::map::MapLuaHookKind hook, bahamut::map::MapSession& session, std::uint32_t, std::string_view) override
        {
            bahamut::map::MapLuaRuntimeStatus status;
            status.hook      = hook;
            status.sessionId = session.sessionId;
            status.executed  = false;
            return status;
        }

        std::optional<bahamut::map::PlayerEquipmentBonuses> CalculateEquipmentBonuses(
            const bahamut::map::CharacterCore&) override
        {
            return rejectProjection ? std::nullopt : std::optional<bahamut::map::PlayerEquipmentBonuses>(bahamut::map::PlayerEquipmentBonuses{});
        }
    };

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    NoScriptRuntime                                           lua;
    bahamut::map::SeededMapRuntime                            runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    REQUIRE(lua.players.size() == 1);
    CHECK(lua.players.front().hpMax == runtime.Sessions().GetSession(0x100)->character->parameters.hpMax);
    CHECK(lua.players.front().hpMax > 0);
    lua.rejectProjection = true;
    const auto login     = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    const auto result = ProcessClientPacket(runtime, *login);
    CHECK_FALSE(result.Succeeded());
    CHECK(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
}

TEST_CASE("equipment policy failures preserve progression", "[map][map-runtime-quest]")
{
    struct ProgressRuntime final : bahamut::map::IMapLuaRuntime
    {
        bahamut::map::MapLuaRuntimeAction action;
        std::size_t                       rejectedProjections = 0;

        bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
            bahamut::map::MapLuaHookKind hook, bahamut::map::MapSession& session, std::uint32_t, std::string_view) override
        {
            bahamut::map::MapLuaRuntimeStatus status;
            status.hook      = hook;
            status.sessionId = session.sessionId;
            if (hook == bahamut::map::MapLuaHookKind::OnLogin)
            {
                status.runtimeActions = { action };
            }
            return status;
        }

        std::optional<bahamut::map::PlayerEquipmentBonuses> CalculateEquipmentBonuses(
            const bahamut::map::CharacterCore& character) override
        {
            if (character.classLevels.thm == 2 || character.attributeAllocation.strength == 1)
            {
                ++rejectedProjections;
                return std::nullopt;
            }
            return bahamut::map::PlayerEquipmentBonuses{};
        }
    };

    const std::array kinds{
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel,
        bahamut::map::MapLuaRuntimeActionKind::PlayerSetBonusPointAllocation,
        bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp,
    };
    for (const auto kind : kinds)
    {
        INFO(static_cast<int>(kind));
        auto character                = MakeCharacter();
        character.classLevels.thm     = kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetBonusPointAllocation ? 17 : 1;
        character.classExperience.thm = 500;
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        ProgressRuntime                                           lua;
        bahamut::map::MapLuaRuntimeAction                         action;
        action.kind               = kind;
        action.actorId            = 0x100;
        action.playerLevel        = 2;
        action.bonusPointClassId  = 22;
        action.bonusPointStrength = 1;
        action.expAmount          = 250;
        lua.action                = action;
        bahamut::map::SeededMapRuntime runtime(zones, lua);
        runtime.SetLevelGrowth(MakeBonusPointPolicyGrowth());
        REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
        auto before = *runtime.Sessions().GetSession(0x100)->character;
        REQUIRE(bahamut::map::RecalculatePlayerParameters(before));
        const auto experienceWrites = SavedClassExperienceCalls(dbInterface.db).size();
        const auto levelWrites      = SavedClassLevelsCalls(dbInterface.db).size();
        const auto allocationWrites = dbInterface.db.callsMatching(bahamut::map::kSaveCharacterAttributeAllocationSql).size();
        const auto login            = BuildLanguageCodePacket(0x100, 1);
        REQUIRE(login.has_value());
        const auto result = ProcessClientPacket(runtime, *login);
        CHECK_FALSE(result.Succeeded());
        CHECK(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
        CHECK(lua.rejectedProjections == 1);
        const auto& after = *runtime.Sessions().GetSession(0x100)->character;
        CHECK(after.classLevels.thm == before.classLevels.thm);
        CHECK(after.classExperience.thm == before.classExperience.thm);
        CHECK(after.attributeAllocation.strength == before.attributeAllocation.strength);
        CHECK(after.parameters.hpMax == before.parameters.hpMax);
        CHECK(after.parameters.hp == before.parameters.hp);
        CHECK(SavedClassExperienceCalls(dbInterface.db).size() == experienceWrites);
        CHECK(SavedClassLevelsCalls(dbInterface.db).size() == levelWrites);
        CHECK(dbInterface.db.callsMatching(bahamut::map::kSaveCharacterAttributeAllocationSql).size() == allocationWrites);
    }
}

TEST_CASE("equipment policy failure rejects transfer", "[map][map-runtime-quest]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    bahamut::map::SeededMapRuntime                            runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    const auto login = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    REQUIRE(ProcessClientPacket(runtime, *login).Succeeded());
    REQUIRE(runtime.ProcessSessionEnd({ 0x100 }).Succeeded());
    lua.equipmentBonuses.reset();
    const auto result = runtime.ProcessSessionBegin({ 0x100, false });
    CHECK_FALSE(result.Succeeded());
    CHECK(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
    CHECK(result.zoneInClientSends.empty());
}

TEST_CASE("noncombat hotbars use neutral recast metadata", "[map][map-runtime-quest]")
{
    using namespace bahamut::map;
    for (const auto& [commandId, classId] :
         std::array<std::pair<std::uint32_t, std::uint8_t>, 2>{ { { 29502, 29 }, { 29702, 39 } } })
    {
        CharacterCore character             = MakeCharacter();
        character.parameters.mainSkill      = bahamut::ClassIdFromValue(classId);
        character.parameters.mainSkillLevel = 50;
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(classId), 50));
        character.hotbar.classId = bahamut::ClassIdFromValue(classId);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaRuntimeAction equip;
        equip.kind              = MapLuaRuntimeActionKind::PlayerEquipAbility;
        equip.abilityCommandId  = commandId;
        equip.abilityWidgetSlot = 5;
        lua.runtimeActions      = { equip };
        SeededMapRuntime runtime(zones, lua);
        auto             command = runtime.Commands().Lookup(commandId);
        REQUIRE(command.has_value());
        command->recastSeconds = 37;
        runtime.Commands().Register(commandId, *command);
        runtime.Commands().availabilityIndex.Add(bahamut::ClassIdFromValue(classId), 1, commandId);
        REQUIRE_FALSE(runtime.BattleCommands().IsRegistered(commandId));
        const auto login = BuildLanguageCodePacket(0x100, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto result = RunControlThenClientStream(
            runtime, runtime.ProcessSessionBegin({ 0x100, true }), *bytes);
        REQUIRE(result.Succeeded());
        const auto* session = runtime.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        const auto& entries = session->character->hotbar.entries;
        REQUIRE(entries.size() == 1);
        CHECK(entries[0].commandId == commandId);
        CHECK(entries[0].maxRecastSeconds == 37);
        CHECK(EquippedCommandCalls(dbInterface.db).size() == 1);
        CHECK(session->battleCommandReadyAt.empty());
    }
}

TEST_CASE("class changes reject obsolete persisted hotbars", "[map][map-runtime-quest]")
{
    using namespace bahamut::map;
    for (const std::uint32_t id : { 29902U, 29910U, 29917U, 29918U })
    {
        CAPTURE(id);
        auto       character     = MakeCharacter();
        const auto originalClass = character.parameters.mainSkill;
        character.hotbar.classId = originalClass;
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        SeededMapRuntime                                          runtime(zones, lua);
        auto                                                      control = runtime.ProcessSessionBegin({ 0x100, true });
        REQUIRE(control.Succeeded());
        dbInterface.db.onSelect(std::string(kGetCharacterHotbarSql),
                                { "hotbar_slot", "command_id", "recast_time" },
                                { { std::int64_t{ 0 }, static_cast<std::int64_t>(id), std::int64_t{ 0 } } });
        const auto priorReads = dbInterface.db.callsMatching(kGetCharacterHotbarSql).size();
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaRuntimeAction action;
        action.kind          = MapLuaRuntimeActionKind::PlayerSetClassJob;
        action.playerClassId = 23;
        lua.runtimeActions   = { action };
        const auto login     = BuildLanguageCodePacket(0x100, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
        CHECK_FALSE(result.Succeeded());
        CHECK(dbInterface.db.callsMatching(kGetCharacterHotbarSql).size() == priorReads + 1);
        CHECK(SavedClassJobCalls(dbInterface.db).empty());
        CHECK(EquippedCommandCalls(dbInterface.db).empty());
        const auto* session = runtime.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        CHECK(session->character->parameters.mainSkill == originalClass);
        CHECK(session->character->hotbar.classId == originalClass);
        CHECK(session->character->hotbar.entries.empty());
    }
}

TEST_CASE("class restore keeps a prefixed saved action as one entry", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    constexpr std::uint16_t kCuraga     = 27348U;
    constexpr std::uint16_t kSlot       = 8U;
    constexpr std::uint32_t kSavedUntil = 4000000000U;
    for (const bool prefixed : { true, false })
    {
        CAPTURE(prefixed);
        auto character                 = MakeCharacter();
        character.parameters.mainSkill = bahamut::ClassId::Thm;
        character.hotbar.classId       = bahamut::ClassId::Thm;
        character.hotbar.entries.clear();
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Cnj, 50));
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        SeededMapRuntime                                          runtime(zones, lua);
        runtime.Commands().Register(kCuraga, { 30 });
        runtime.Commands().levelIndex.Add(bahamut::ClassId::Cnj, 1, kCuraga);
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Cnj, 1, kCuraga);
        auto control = runtime.ProcessSessionBegin({ character.id, true });
        REQUIRE(control.Succeeded());
        const std::uint32_t saved = prefixed ? (kCharacterHotbarCommandPrefix | kCuraga) : kCuraga;
        dbInterface.db.onSelect(std::string(kGetCharacterHotbarSql),
                                { "hotbar_slot", "command_id", "recast_time" },
                                { { static_cast<std::int64_t>(kSlot), static_cast<std::int64_t>(saved), static_cast<std::int64_t>(kSavedUntil) } });
        const auto writesBefore = EquippedCommandCalls(dbInterface.db).size();
        lua.runtimeActionHook   = MapLuaHookKind::OnLogin;
        MapLuaRuntimeAction change;
        change.kind          = MapLuaRuntimeActionKind::PlayerSetClassJob;
        change.playerClassId = static_cast<std::uint8_t>(bahamut::ClassId::Cnj);
        lua.runtimeActions   = { change };
        const auto login     = BuildLanguageCodePacket(character.id, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
        REQUIRE(result.Succeeded());
        const auto* session = runtime.Sessions().GetSession(character.id);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        CHECK(session->character->parameters.mainSkill == bahamut::ClassId::Cnj);
        const auto& entries = session->character->hotbar.entries;
        REQUIRE(entries.size() == 1);
        CHECK(entries[0].commandId == kCuraga);
        CHECK(entries[0].hotbarSlot == kSlot);
        CHECK(entries[0].recastTime == kSavedUntil);
        CHECK(entries[0].maxRecastSeconds == 30);
        CHECK(entries[0].PackedCommand() == (kCharacterHotbarCommandPrefix | kCuraga));
        CHECK(EquippedCommandCalls(dbInterface.db).size() == writesBefore);
    }
}

TEST_CASE("class backfill preserves moved actions and saves only missing rows", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    for (const std::uint16_t targetLevel : { std::uint16_t{ 0 }, std::uint16_t{ 3 }, std::uint16_t{ 5 } })
    {
        for (const bool partial : { false, true })
        {
            for (const bool failRow : { false, true })
            {
                CAPTURE(targetLevel, partial, failRow);
                auto character                 = MakeCharacter();
                character.parameters.mainSkill = bahamut::ClassId::Thm;
                character.hotbar.classId       = bahamut::ClassId::Thm;
                character.hotbar.entries       = { { 4, 27300, 0, 6 } };
                character.classLevels.arc      = targetLevel;
                character.classExperience.arc  = 321;
                bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
                constexpr std::uint32_t                                   savedRecast = 4000000000U;
                if (partial)
                {
                    REQUIRE(EquipCommand(character.id, bahamut::ClassId::Arc, 8, 27259, savedRecast).Succeeded());
                }
                auto              zones = MakeZoneRegistry();
                FakeMapLuaRuntime lua;
                SeededMapRuntime  runtime(zones, lua);
                runtime.Commands().Register(27259, { 4 });
                runtime.Commands().Register(27228, { 10 });
                runtime.Commands().levelIndex.Add(bahamut::ClassId::Arc, 1, 27259);
                runtime.Commands().levelIndex.Add(bahamut::ClassId::Arc, 1, 27228);
                runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Arc, 1, 27259);
                runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Arc, 1, 27228);
                auto control = runtime.ProcessSessionBegin({ character.id, true });
                REQUIRE(control.Succeeded());
                const auto expRequest = BuildActorWorkUpdatePacket(
                    character.id, character.id, "charaWork/exp");
                REQUIRE(expRequest.has_value());
                const auto primeResult = ProcessClientPacket(runtime, *expRequest);
                REQUIRE(primeResult.Succeeded());
                const auto* primed = runtime.Sessions().GetSession(character.id);
                REQUIRE(primed != nullptr);
                CHECK(primed->charaExperienceStep == 0);
                CHECK(primed->charaExperiencePosition == kCharaExperienceChunkSize);
                const auto savesBefore = EquippedCommandCalls(dbInterface.db).size();
                if (failRow)
                {
                    dbInterface.db.onFailureOnce(std::string(kEquipCharacterHotbarSql), 1);
                }
                lua.runtimeActionHook = MapLuaHookKind::OnLogin;
                MapLuaRuntimeAction change;
                change.kind                     = MapLuaRuntimeActionKind::PlayerSetClassJob;
                change.playerClassId            = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
                MapLuaRuntimeAction returnClass = change;
                returnClass.playerClassId       = static_cast<std::uint8_t>(bahamut::ClassId::Thm);
                lua.runtimeActions              = failRow ? std::vector<MapLuaRuntimeAction>{ change }
                                                          : std::vector<MapLuaRuntimeAction>{ change, returnClass, change };
                const auto login                = BuildLanguageCodePacket(character.id, 1);
                REQUIRE(login.has_value());
                const auto bytes = MakeStream({ *login });
                REQUIRE(bytes.has_value());
                const auto  result  = RunControlThenClientStream(runtime, std::move(control), *bytes);
                const auto* session = runtime.Sessions().GetSession(character.id);
                REQUIRE(session != nullptr);
                REQUIRE(session->character.has_value());
                const std::uint16_t expectedLevel = targetLevel == 0 ? 1 : targetLevel;
                CHECK(session->character->classExperience.arc == 321);
                if (failRow)
                {
                    CHECK_FALSE(result.Succeeded());
                    CHECK(session->character->parameters.mainSkill == bahamut::ClassId::Thm);
                    CHECK(session->character->classLevels.arc == targetLevel);
                    REQUIRE(session->character->hotbar.entries.size() == 1);
                    CHECK(session->character->hotbar.entries[0].commandId == 27300);
                }
                else
                {
                    REQUIRE(result.Succeeded());
                    CHECK(session->character->parameters.mainSkill == bahamut::ClassId::Arc);
                    CHECK(session->character->classLevels.arc == expectedLevel);
                    const auto& entries = session->character->hotbar.entries;
                    REQUIRE(entries.size() == 2);
                    const auto light = std::ranges::find(entries, 27259U, &CharacterHotbarEntry::commandId);
                    const auto heavy = std::ranges::find(entries, 27228U, &CharacterHotbarEntry::commandId);
                    REQUIRE(light != entries.end());
                    REQUIRE(heavy != entries.end());
                    CHECK(light->hotbarSlot == (partial ? 8 : 0));
                    CHECK(heavy->hotbarSlot == (partial ? 0 : 1));
                    if (partial)
                    {
                        CHECK(light->recastTime == savedRecast);
                    }
                    CHECK(EquippedCommandCalls(dbInterface.db).size() - savesBefore == (partial ? 1 : 2));
                    const auto propertyPacket = std::ranges::find_if(result.clientSends, [](const auto& packet)
                                                                     {
                                                                         return FindProperty(packet, "charaWork.battleSave.skillLevel[6]").has_value();
                                                                     });
                    REQUIRE(propertyPacket != result.clientSends.end());
                    const auto skillLevel     = FindProperty(*propertyPacket, "charaWork.battleSave.skillLevel[6]");
                    const auto mainSkillLevel = FindProperty(*propertyPacket, "charaWork.parameterSave.state_mainSkillLevel");
                    REQUIRE(skillLevel.has_value());
                    REQUIRE(mainSkillLevel.has_value());
                    CHECK(ReadUInt16At(propertyPacket->payload, skillLevel->valueOffset) == expectedLevel);
                    CHECK(ReadUInt16At(propertyPacket->payload, mainSkillLevel->valueOffset) == expectedLevel);
                    if (targetLevel == 0)
                    {
                        CHECK(IsActionAcquired(*session->character, runtime.Commands(), 27259));
                        CHECK(IsActionAcquired(*session->character, runtime.Commands(), 27228));
                    }
                }
                const std::size_t expPages = static_cast<std::size_t>(std::count_if(
                    result.clientSends.begin(),
                    result.clientSends.end(),
                    [](const auto& packet)
                    {
                        return FindProperty(packet, "charaWork.battleSave.skillLevel").has_value() ||
                               FindProperty(packet, "charaWork.battleSave.skillLevelCap").has_value();
                    }));
                if (!failRow && targetLevel == 0)
                {
                    CHECK(expPages == kCharaExperiencePageCount);
                    const auto expPage = std::ranges::find_if(
                        result.clientSends,
                        [](const auto& packet)
                        {
                            return FindProperty(packet, "charaWork.battleSave.skillLevel").has_value();
                        });
                    REQUIRE(expPage != result.clientSends.end());
                    constexpr std::size_t kArcLevelOffset = 6 + 2 * 6;
                    CHECK(ReadUInt16At(expPage->payload, kArcLevelOffset) == 1);
                }
                else
                {
                    CHECK(expPages == 0);
                }
                CHECK(session->charaExperienceStep == 0);
                CHECK(session->charaExperiencePosition ==
                      ((!failRow && targetLevel == 0) ? 0 : kCharaExperienceChunkSize));
                const auto saved = LoadCharacterCore(character.id);
                REQUIRE(saved.Succeeded());
                CHECK(saved.character->parameters.mainSkill == (failRow ? bahamut::ClassId::Thm : bahamut::ClassId::Arc));
                CHECK(saved.character->classLevels.arc == (failRow ? targetLevel : expectedLevel));
                CHECK(saved.character->classExperience.arc == 321);
                CHECK(saved.character->hotbar.entries.size() == (failRow ? 1 : 2));
                if (!failRow && partial)
                {
                    const auto light = std::ranges::find(saved.character->hotbar.entries, 27259U, &CharacterHotbarEntry::commandId);
                    REQUIRE(light != saved.character->hotbar.entries.end());
                    CHECK(light->hotbarSlot == 8);
                    CHECK(light->recastTime == savedRecast);
                }
            }
        }
    }
}

TEST_CASE("first class use rolls back when its level save fails", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    auto character                = MakeCharacter();
    character.classLevels.arc     = 0;
    character.classExperience.arc = 321;
    character.hotbar.classId      = bahamut::ClassId::Thm;
    character.hotbar.entries      = { { 4, 27300, 0, 6 } };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    dbInterface.db.onFailureOnce(std::string(kSaveCharacterClassLevelsSql), 1);

    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    MapLuaRuntimeAction change;
    change.kind          = MapLuaRuntimeActionKind::PlayerSetClassJob;
    change.playerClassId = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
    lua.runtimeActions   = { change };
    SeededMapRuntime runtime(zones, lua);
    const auto       login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto result = RunControlThenClientStream(
        runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    CHECK_FALSE(result.Succeeded());
    CHECK(session->character->parameters.mainSkill == bahamut::ClassId::Thm);
    CHECK(session->character->classLevels.arc == 0);
    CHECK(session->character->classExperience.arc == 321);
    CHECK(session->character->hotbar.classId == bahamut::ClassId::Thm);
    REQUIRE(session->character->hotbar.entries.size() == 1);
    CHECK(session->character->hotbar.entries[0].commandId == 27300);
    CHECK(SavedClassJobCalls(dbInterface.db).size() == 1);
    CHECK(EquippedCommandCalls(dbInterface.db).empty());
    const auto saved = LoadCharacterCore(character.id);
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->parameters.mainSkill == bahamut::ClassId::Thm);
    CHECK(saved.character->classLevels.arc == 0);
    CHECK(saved.character->classExperience.arc == 321);
    CHECK(saved.character->hotbar.entries.size() == 1);
    CHECK(saved.character->hotbar.entries[0].commandId == 27300);
}

TEST_CASE("live class transitions clear and restore Synthesize", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    auto character                 = MakeCharacter();
    character.parameters.mainSkill = bahamut::ClassId::Bsm;
    character.classLevels.bsm      = 5;
    character.classLevels.arc      = 5;
    character.hotbar.classId       = bahamut::ClassId::Bsm;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    MapLuaRuntimeAction combat;
    combat.kind               = MapLuaRuntimeActionKind::PlayerSetClassJob;
    combat.playerClassId      = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
    MapLuaRuntimeAction craft = combat;
    craft.playerClassId       = static_cast<std::uint8_t>(bahamut::ClassId::Bsm);
    lua.runtimeActions        = { combat, craft };
    SeededMapRuntime runtime(zones, lua);
    const auto       login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
    REQUIRE(result.Succeeded());
    std::vector<std::uint32_t> values;
    for (const auto& packet : result.clientSends)
    {
        const auto property = FindProperty(packet, "charaWork.command[12]");
        if (property.has_value())
        {
            values.push_back(ReadUInt32At(packet.payload, property->valueOffset));
        }
    }
    REQUIRE(values.size() >= 2);
    CHECK(values[values.size() - 2] == 0);
    CHECK(values.back() == (kCharacterHotbarCommandPrefix | 22001U));
}

TEST_CASE("additional action replacement move and refusal use resulting capacity", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    enum class Operation
    {
        Extra,
        Replace,
        Move,
        Duplicate,
        SaveFailure,
        LegacyMove,
        LegacyExtra
    };
    for (const auto operation : { Operation::Extra, Operation::Replace, Operation::Move, Operation::Duplicate, Operation::SaveFailure, Operation::LegacyMove, Operation::LegacyExtra })
    {
        CAPTURE(static_cast<int>(operation));
        auto character                      = MakeCharacter();
        character.parameters.mainSkill      = bahamut::ClassId::Gla;
        character.parameters.mainSkillLevel = 1;
        character.classLevels.gla           = 1;
        character.classLevels.cnj           = 50;
        character.hotbar.classId            = bahamut::ClassId::Gla;
        character.hotbar.entries            = { { 0, 27150, 0, 10 }, { 4, 27342, 4000000000U, 5 } };
        if (operation == Operation::LegacyMove || operation == Operation::LegacyExtra)
        {
            character.hotbar.entries.push_back({ 8, 27349, 3999999999U, 6 });
        }
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaRuntimeAction equip;
        equip.kind              = MapLuaRuntimeActionKind::PlayerEquipAbility;
        equip.abilityCommandId  = operation == Operation::Move || operation == Operation::Duplicate ||
                                          operation == Operation::LegacyMove
                                      ? 27342
                                      : 27346;
        equip.abilityWidgetSlot = operation == Operation::Replace || operation == Operation::SaveFailure ||
                                          operation == Operation::Duplicate
                                      ? 5
                                      : 7;
        lua.runtimeActions      = { equip };
        SeededMapRuntime runtime(zones, lua);
        runtime.Commands().Register(27342, { 5 });
        runtime.Commands().Register(27346, { 6 });
        runtime.Commands().Register(27349, { 7 });
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Gla, 1, 27150);
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Cnj, 1, 27342);
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Cnj, 1, 27346);
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Cnj, 1, 27349);
        if (operation == Operation::SaveFailure)
        {
            dbInterface.db.onFailureOnce(std::string(kEquipCharacterHotbarSql), 1);
        }
        const auto login = BuildLanguageCodePacket(character.id, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto  result  = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
        const auto* session = runtime.Sessions().GetSession(character.id);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        const auto& after = *session->character;
        if (operation == Operation::Extra || operation == Operation::SaveFailure || operation == Operation::LegacyExtra)
        {
            CHECK(PrepareAdditionalActionLayout(after, runtime.Commands()).count == (operation == Operation::LegacyExtra ? 2 : 1));
            REQUIRE(after.hotbar.entries.size() == (operation == Operation::LegacyExtra ? 3 : 2));
            CHECK(after.hotbar.entries[1].commandId == 27342);
            CHECK(after.hotbar.entries[1].recastTime == 4000000000U);
            if (operation == Operation::Extra || operation == Operation::LegacyExtra)
            {
                CHECK(EquippedCommandCalls(dbInterface.db).empty());
                CHECK(dbInterface.db.callsMatching(kUnequipCharacterHotbarSql).empty());
                CHECK(result.clientSends.size() == 1);
            }
            else
            {
                CHECK_FALSE(result.Succeeded());
                CHECK(result.clientSends.empty());
            }
        }
        else
        {
            REQUIRE(result.Succeeded());
            CHECK(PrepareAdditionalActionLayout(after, runtime.Commands()).count ==
                  (operation == Operation::LegacyMove ? 2 : 1));
            const auto selected = std::ranges::find(after.hotbar.entries, equip.abilityCommandId, &CharacterHotbarEntry::commandId);
            REQUIRE(selected != after.hotbar.entries.end());
            CHECK(selected->hotbarSlot == equip.abilityWidgetSlot - 1);
            if (operation != Operation::Replace)
            {
                CHECK(selected->recastTime == 4000000000U);
            }
            const auto saved = LoadCharacterCore(character.id);
            REQUIRE(saved.Succeeded());
            CHECK(saved.character->hotbar.entries.size() == after.hotbar.entries.size());
        }
    }
}

TEST_CASE("job changes preserve explicit grants without unlocking actions", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    for (const auto [learned, failRow] : { std::pair{ false, false }, std::pair{ true, false }, std::pair{ true, true } })
    {
        INFO("explicit Cover grant " << learned << ", hotbar save failure " << failRow);
        auto character                      = MakeCharacter();
        character.parameters.mainSkill      = bahamut::ClassId::Gla;
        character.parameters.mainSkillLevel = 30;
        character.classLevels.gla           = 30;
        character.currentJob                = bahamut::kNoClassId;
        character.hotbar.classId            = bahamut::ClassId::Gla;
        character.hotbar.entries            = { { 8, 27150, 4000000000U, 10 } };
        character.acquiredCommands          = learned ? std::vector<std::uint32_t>{ 27146U } : std::vector<std::uint32_t>{};
        AddSoulItem(character, 2000201);
        character.completedQuests.push_back(111281);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaRuntimeAction change;
        change.kind          = MapLuaRuntimeActionKind::PlayerChangeJob;
        change.playerJobMode = 1;
        lua.runtimeActions   = { change };
        SeededMapRuntime runtime(zones, lua);
        runtime.Commands().Register(27146, { 60 });
        runtime.Commands().levelIndex.Add(bahamut::ClassId::Pld, 30, 27146);
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Pld, 30, 27146);
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Gla, 1, 27150);
        if (failRow)
        {
            dbInterface.db.onFailureOnce(std::string(kEquipCharacterHotbarSql), 1);
        }
        const auto login = BuildLanguageCodePacket(character.id, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto  result  = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
        const auto* session = runtime.Sessions().GetSession(character.id);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        REQUIRE(result.Succeeded() == !failRow);
        REQUIRE(session->character->currentJob == (failRow ? bahamut::kNoClassId : bahamut::ClassId::Pld));
        const std::size_t expectedEntries = learned && !failRow ? 2U : 1U;
        REQUIRE(session->character->hotbar.entries.size() == expectedEntries);
        REQUIRE(session->character->acquiredCommands == character.acquiredCommands);
        REQUIRE(dbInterface.db.callsMatching(kSaveCharacterCommandSql).empty());
        const auto original = std::ranges::find(session->character->hotbar.entries, 27150U, &CharacterHotbarEntry::commandId);
        REQUIRE(original != session->character->hotbar.entries.end());
        REQUIRE(original->hotbarSlot == 8);
        REQUIRE(original->recastTime == 4000000000U);
        if (failRow)
        {
            REQUIRE(result.clientSends.empty());
        }
        else
        {
            const auto added = std::ranges::find(session->character->hotbar.entries, 27146U, &CharacterHotbarEntry::commandId);
            REQUIRE((added != session->character->hotbar.entries.end()) == learned);
            if (learned)
            {
                REQUIRE(added->hotbarSlot == 0);
            }
            REQUIRE_FALSE(IsActionAcquired(*session->character, runtime.Commands(), 27148U));
        }
        const auto saved = LoadCharacterCore(character.id);
        REQUIRE(saved.Succeeded());
        REQUIRE(saved.character->currentJob == (failRow ? bahamut::kNoClassId : bahamut::ClassId::Pld));
        REQUIRE(saved.character->hotbar.entries.size() == expectedEntries);
        REQUIRE(saved.character->acquiredCommands == character.acquiredCommands);
        if (!failRow)
        {
            INFO("Removing the job preserves every explicit grant and adds no new actions");
            change.playerJobMode = 2;
            lua.runtimeActions   = { change };
            PrimeLoggedInRuntime(runtime);
            const auto& removed = *runtime.Sessions().GetSession(character.id)->character;
            REQUIRE(removed.currentJob == bahamut::kNoClassId);
            REQUIRE(removed.acquiredCommands == character.acquiredCommands);
            REQUIRE_FALSE(CanUseAdditionalAction(removed, runtime.Commands(), 27146U));
            const auto reloaded = LoadCharacterCore(character.id);
            REQUIRE(reloaded.Succeeded());
            REQUIRE(reloaded.character->currentJob == bahamut::kNoClassId);
            REQUIRE(reloaded.character->acquiredCommands == character.acquiredCommands);
            REQUIRE(dbInterface.db.callsMatching(kSaveCharacterCommandSql).empty());
        }
    }
}

TEST_CASE("level thresholds publish additional capacity only after the experience save", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    for (const bool failSave : { false, true })
    {
        CAPTURE(failSave);
        auto character                      = MakeCharacter();
        character.parameters.mainSkill      = bahamut::ClassId::Thm;
        character.parameters.mainSkillLevel = 9;
        character.classLevels.thm           = 9;
        character.classExperience.thm       = 0;
        character.hotbar.classId            = bahamut::ClassId::Thm;
        character.hotbar.entries.clear();
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        if (failSave)
        {
            dbInterface.db.onFailureOnce(std::string(kSaveCharacterClassLevelsSql), 1);
        }
        auto              zones = MakeZoneRegistry();
        FakeMapLuaRuntime lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaRuntimeAction experience;
        experience.kind      = MapLuaRuntimeActionKind::PlayerAddExp;
        experience.expAmount = 4300;
        lua.runtimeActions   = { experience };
        SeededMapRuntime runtime(zones, lua);
        runtime.SetLevelGrowth(MakeTestLevelGrowth());
        const auto login = BuildLanguageCodePacket(character.id, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
        CHECK(result.Succeeded() == !failSave);
        const auto* session = runtime.Sessions().GetSession(character.id);
        REQUIRE(session != nullptr);
        CHECK(session->character->classLevels.thm == (failSave ? 9 : 10));
        const auto propertyPacket = std::ranges::find_if(result.clientSends, [](const auto& packet)
                                                         {
                                                             return FindProperty(packet, "charaWork.parameterTemp.otherClassAbilityCount[1]").has_value();
                                                         });
        if (failSave)
        {
            CHECK(propertyPacket == result.clientSends.end());
            CHECK(result.clientSends.empty());
        }
        else
        {
            REQUIRE(propertyPacket != result.clientSends.end());
            const auto property = FindProperty(*propertyPacket, "charaWork.parameterTemp.otherClassAbilityCount[1]");
            CHECK(ReadUInt8At(propertyPacket->payload, property->valueOffset) == 2);
            CHECK(session->character->hotbar.entries.empty());
        }
    }
}

TEST_CASE("job changes project unchanged Heavy Shot compatibility", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    for (const bool leaveJob : { false, true })
    {
        CAPTURE(leaveJob);
        auto character                      = MakeCharacter();
        character.parameters.mainSkill      = bahamut::ClassId::Gla;
        character.parameters.mainSkillLevel = 30;
        character.classLevels.gla           = 30;
        character.classLevels.arc           = 1;
        character.currentJob                = leaveJob ? bahamut::ClassId::Pld : bahamut::kNoClassId;
        character.hotbar.classId            = bahamut::ClassId::Gla;
        character.hotbar.entries            = { { 8, 27228, 4000000000U, 10 } };
        AddSoulItem(character, 2000201);
        character.completedQuests.push_back(111281);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaRuntimeAction change;
        change.kind          = MapLuaRuntimeActionKind::PlayerChangeJob;
        change.playerJobMode = leaveJob ? 2 : 1;
        lua.runtimeActions   = { change };
        SeededMapRuntime runtime(zones, lua);
        runtime.Commands().Register(27228, { 10 });
        runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Arc, 1, 27228, 1);
        const auto login = BuildLanguageCodePacket(character.id, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
        REQUIRE(result.Succeeded());
        const auto* session = runtime.Sessions().GetSession(character.id);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        const auto& after = *session->character;
        CHECK(after.currentJob == (leaveJob ? bahamut::kNoClassId : bahamut::ClassId::Pld));
        REQUIRE(after.hotbar.entries.size() == 1);
        CHECK(after.hotbar.entries[0].hotbarSlot == 8);
        CHECK(after.hotbar.entries[0].commandId == 27228);
        CHECK(after.hotbar.entries[0].recastTime == 4000000000U);
        CHECK(after.hotbar.entries[0].maxRecastSeconds == 10);
        const auto compatibility = std::ranges::find_if(result.clientSends, [](const auto& packet)
                                                        {
                                                            return FindProperty(packet, "charaWork.parameterSave.commandSlot_compatibility[8]").has_value();
                                                        });
        REQUIRE(compatibility != result.clientSends.end());
        const auto property = FindProperty(*compatibility, "charaWork.parameterSave.commandSlot_compatibility[8]");
        CHECK(ReadUInt8At(compatibility->payload, property->valueOffset) == (leaveJob ? 1U : 0U));
        CHECK(EquippedCommandCalls(dbInterface.db).empty());
        const auto saved = LoadCharacterCore(character.id);
        REQUIRE(saved.Succeeded());
        REQUIRE(saved.character->hotbar.entries.size() == 1);
        CHECK(saved.character->hotbar.entries[0].commandId == 27228);
        CHECK(saved.character->hotbar.entries[0].recastTime == 4000000000U);
    }
}

TEST_CASE("level acquisition publishes compatibility without changing capacity", "[map][class-actions][map-runtime-quest]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacter();
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = 25;
    character.classLevels.gla           = 25;
    character.classExperience.gla       = 0;
    character.currentJob                = bahamut::kNoClassId;
    character.hotbar.classId            = bahamut::ClassId::Gla;
    character.hotbar.entries            = { { 8, 27151, 4000000000U, 10 } };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    MapLuaRuntimeAction experience;
    experience.kind      = MapLuaRuntimeActionKind::PlayerAddExp;
    experience.expAmount = 27000;
    lua.runtimeActions   = { experience };
    SeededMapRuntime runtime(zones, lua);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    runtime.Commands().Register(27151, { 10 });
    runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Gla, 26, 27151, 1);
    runtime.Commands().levelIndex.Add(bahamut::ClassId::Gla, 26, 27151);
    const auto before = PrepareAdditionalActionLayout(character, runtime.Commands());
    CHECK(before.compatibility[8] == 0);
    const auto login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
    REQUIRE(result.Succeeded());
    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto& after = *session->character;
    CHECK(after.classLevels.gla == 26);
    CHECK(PrepareAdditionalActionLayout(after, runtime.Commands()).capacity == before.capacity);
    REQUIRE(after.hotbar.entries.size() == 1);
    CHECK(after.hotbar.entries[0].hotbarSlot == 8);
    CHECK(after.hotbar.entries[0].commandId == 27151);
    CHECK(after.hotbar.entries[0].recastTime == 4000000000U);
    const auto compatibility = std::ranges::find_if(result.clientSends, [](const auto& packet)
                                                    {
                                                        return FindProperty(packet, "charaWork.parameterSave.commandSlot_compatibility[8]").has_value();
                                                    });
    REQUIRE(compatibility != result.clientSends.end());
    const auto property = FindProperty(*compatibility, "charaWork.parameterSave.commandSlot_compatibility[8]");
    CHECK(ReadUInt8At(compatibility->payload, property->valueOffset) == 1);
    CHECK(EquippedCommandCalls(dbInterface.db).empty());
}

TEST_CASE("Change job needs only the stone", "[map][map-runtime-quest]")
{
    // A level 1 Thaumaturge with no unlock quest still takes the job when it holds the stone.
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel   = 1;
    character.currentJob                  = bahamut::kNoClassId;
    static_cast<void>(character.classLevels.SetLevelForClassId(bahamut::ClassId::Thm, 1));
    AddSoulItem(character, 2000207);

    const ChangeJobRuntimeObservation observation =
        RunChangeJobRuntimeAction(std::move(character), 1);
    INFO("Class 22 at level 1 with stone 2000207 and no completed quests");
    REQUIRE(observation.result.Succeeded());
    REQUIRE(observation.currentJob == static_cast<std::uint8_t>(bahamut::ClassId::Blm));
    REQUIRE(observation.saves.size() == 1);
}

TEST_CASE("Change job plays the job effect and removes class buffs", "[map][map-runtime-quest]")
{
    struct Case
    {
        std::uint8_t  classId;
        std::uint32_t stoneId;
        std::uint32_t selector;
        std::uint32_t buffId;
    };

    // Warrior and White Mage use banks 39 and 42; each drops the other job's stance.
    const Case cases[] = {
        { static_cast<std::uint8_t>(bahamut::ClassId::Mrd), 2000203, 0x04000027U, 223227U },
        { static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 2000206, 0x0400002AU, 223207U },
    };
    for (const Case& entry : cases)
    {
        bahamut::map::CharacterCore character = MakeCharacter();
        character.parameters.mainSkill        = bahamut::ClassIdFromValue(entry.classId);
        character.parameters.mainSkillLevel   = 30;
        character.currentJob                  = bahamut::kNoClassId;
        static_cast<void>(character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(entry.classId), 30));
        AddSoulItem(character, entry.stoneId);
        character.statusEffects.push_back(bahamut::map::CharacterStatusEffect{ entry.buffId, 0, 0, 0, 0, 0 });

        const ChangeJobRuntimeObservation observation =
            RunChangeJobRuntimeAction(std::move(character), 1);
        INFO("Class " << static_cast<unsigned>(entry.classId) << " carrying status " << entry.buffId);
        REQUIRE(observation.result.Succeeded());
        REQUIRE(observation.character.has_value());
        CHECK(std::none_of(
            observation.character->statusEffects.begin(),
            observation.character->statusEffects.end(),
            [&entry](const bahamut::map::CharacterStatusEffect& row)
            {
                return row.statusId == entry.buffId;
            }));
        const auto effect = std::find_if(
            observation.result.clientSends.begin(),
            observation.result.clientSends.end(),
            [](const bahamut::protocol::SubPacket& packet)
            {
                return HasOpcode(packet, bahamut::protocol::MapServerOpcode::Unknown0xDA);
            });
        REQUIRE(effect != observation.result.clientSends.end());
        CHECK(ReadUInt32At(effect->payload, 0) == entry.selector);
    }
}
