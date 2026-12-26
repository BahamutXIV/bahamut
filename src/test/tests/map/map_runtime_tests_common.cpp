#include "map_runtime_tests_common.h"

#include "actor/achievement_data.h"
#include "fixtures/mob_part_rules.h"
#include "harness/level_growth_harness.h"
#include "harness/require.h"
#include "harness/test_application.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "lua/lua_mob_behaviors.h"

#include <algorithm>
#include <filesystem>

namespace
{

bahamut::map::MapLuaRuntimeStatus ScriptedDamageStatus(
    std::uint32_t                             sessionId,
    std::uint32_t                             sourceActorId,
    std::uint32_t                             zoneId,
    std::string_view                          zoneName,
    std::string_view                          functionName,
    const bahamut::map::BattleCommandRequest& request)
{
    bahamut::map::MapLuaRuntimeAction damage;
    damage.kind          = bahamut::map::MapLuaRuntimeActionKind::PushActionResult;
    damage.targetActorId = request.targetActorId;
    damage.actionAmount  = 100U;

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook         = bahamut::map::MapLuaHookKind::BattleCommand;
    status.sessionId    = sessionId;
    status.characterId  = sourceActorId;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = std::string(functionName);
    status.executed     = true;
    status.runtimeActions.push_back(damage);
    return status;
}

} // namespace

std::optional<bahamut::map::MapLuaGuildleveDefinition> FakeMapLuaRuntime::FindGuildleveDefinition(std::uint16_t id) const
{
    const auto entry = guildleveDefinitions.find(id);
    return entry == guildleveDefinitions.end() ? std::nullopt : std::optional(entry->second);
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::FireEffectHook(
    const bahamut::map::MapSession&   session,
    std::uint32_t                     zoneId,
    std::string_view                  zoneName,
    const bahamut::map::StatusEffect& effect,
    std::string_view                  hookName)
{
    effectHookCalls.push_back({ std::string(hookName), bahamut::map::ToRawEffectId(effect.id), effect.magnitude });
    if (productionPlayerStatusHooks)
    {
        return playerEffectHooks.Fire(session, zoneId, zoneName, effect, hookName);
    }
    return bahamut::map::IMapLuaRuntime::FireEffectHook(session, zoneId, zoneName, effect, hookName);
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::CallPlayerHook(
    bahamut::map::MapLuaHookKind hook,
    bahamut::map::MapSession&    session,
    std::uint32_t                zoneId,
    std::string_view             zoneName)
{
    if (onPlayerHook)
    {
        onPlayerHook(session, hook);
    }

    LuaHookCall call;
    call.hook        = hook;
    call.sessionId   = session.sessionId;
    call.characterId = session.character.has_value() ? session.character->id : 0;
    call.zoneId      = zoneId;
    calls.push_back(call);

    if (failingHook_.has_value() && *failingHook_ == hook)
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.error       = bahamut::map::MapLuaRuntimeError::HookFailed;
        status.hook        = hook;
        status.sessionId   = call.sessionId;
        status.characterId = call.characterId;
        status.zoneId      = call.zoneId;
        status.zoneName    = std::string(zoneName);
        status.executed    = false;
        status.message     = "fixture hook failed";
        return status;
    }

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook        = hook;
    status.sessionId   = call.sessionId;
    status.characterId = call.characterId;
    status.zoneId      = call.zoneId;
    status.zoneName    = std::string(zoneName);
    if (positionHook.has_value() && *positionHook == hook && playerPosition.has_value())
    {
        status.playerPosition = playerPosition;
    }

    auto actionsForHook = std::find_if(
        runtimeActionsByHook.begin(),
        runtimeActionsByHook.end(),
        [hook](const auto& entry)
        {
            return entry.first == hook;
        });
    if (actionsForHook != runtimeActionsByHook.end())
    {
        status.runtimeActions = actionsForHook->second;
    }
    else if (runtimeActionHook.has_value() && *runtimeActionHook == hook)
    {
        status.runtimeActions = runtimeActions;
    }

    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::RefreshQuestEnpcs(
    bahamut::map::MapSession& session)
{
    ++refreshQuestEnpcsCalls;
    if (onRefreshQuestEnpcs)
    {
        onRefreshQuestEnpcs(session);
    }
    return IMapLuaRuntime::RefreshQuestEnpcs(session);
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::CallEventStartedHook(
    bahamut::map::MapSession& session,
    std::uint32_t             zoneId,
    std::string_view          zoneName)
{
    LuaEventHookCall call;
    call.sessionId   = session.sessionId;
    call.characterId = session.character.has_value() ? session.character->id : 0;
    call.zoneId      = zoneId;
    call.zoneName    = std::string(zoneName);
    call.eventOwner  = session.currentEventOwner;
    call.eventType   = session.currentEventType;
    call.eventName   = session.currentEventName;
    eventHookCalls.push_back(call);
    if (onBazaarEventStarted &&
        (session.currentEventOwner == (bahamut::map::kStaticActorIdBase | 24227U) ||
         session.currentEventOwner == (bahamut::map::kStaticActorIdBase | 24214U) ||
         session.currentEventOwner == (bahamut::map::kStaticActorIdBase | 24216U)))
    {
        onBazaarEventStarted(session);
    }

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook               = bahamut::map::MapLuaHookKind::Event;
    status.sessionId          = call.sessionId;
    status.sessionGeneration  = session.registrationGeneration;
    status.characterId        = call.characterId;
    status.zoneId             = call.zoneId;
    status.zoneName           = call.zoneName;
    status.scriptPath         = eventHookScriptPath;
    status.functionName       = "onEventStarted";
    status.dispatchProvenance = bahamut::map::MapLuaDispatchProvenance::EventStart;
    status.executed           = eventHookExecuted;
    if (eventHookExecuted)
    {
        status.eventCoroutineId          = eventCoroutineId;
        status.eventCoroutineActorId     = eventCoroutineActorId;
        status.eventCoroutineWaitKind    = eventCoroutineWaitKind;
        status.eventCoroutineSignalName  = eventCoroutineSignalName;
        status.eventCoroutineWaitSeconds = eventCoroutineWaitSeconds;
        status.runtimeActions            = eventRuntimeActions;
    }

    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::CallEventUpdateHook(
    bahamut::map::MapSession&                                  session,
    std::uint32_t                                              zoneId,
    std::string_view                                           zoneName,
    std::span<const bahamut::map::MapLuaRuntimeActionArgument> arguments)
{
    eventUpdateArguments.assign(arguments.begin(), arguments.end());

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook               = bahamut::map::MapLuaHookKind::Event;
    status.sessionId          = session.sessionId;
    status.characterId        = session.character.has_value() ? session.character->id : 0;
    status.zoneId             = zoneId;
    status.zoneName           = std::string(zoneName);
    status.functionName       = "onEventUpdate";
    status.dispatchProvenance = bahamut::map::MapLuaDispatchProvenance::EventFinish;
    status.executed           = eventUpdateExecuted;
    status.runtimeActions     = eventUpdateRuntimeActions;
    ++eventUpdateHookCalls;
    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::CallContentHook(
    const bahamut::map::MapSession& session,
    std::uint32_t                   zoneId,
    std::string_view                zoneName,
    std::uint32_t                   contentAreaId,
    std::string_view                functionName)
{
    LuaContentHookCall call;
    call.sessionId     = session.sessionId;
    call.characterId   = session.character.has_value() ? session.character->id : 0;
    call.zoneId        = zoneId;
    call.contentAreaId = contentAreaId;
    call.zoneName      = std::string(zoneName);
    call.functionName  = std::string(functionName);
    contentHookCalls.push_back(call);

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook         = bahamut::map::MapLuaHookKind::Content;
    status.sessionId    = call.sessionId;
    status.characterId  = call.characterId;
    status.zoneId       = call.zoneId;
    status.zoneName     = call.zoneName;
    status.scriptPath   = contentHookScriptPath;
    status.functionName = call.functionName;
    if (contentHookFails)
    {
        status.error    = bahamut::map::MapLuaRuntimeError::HookFailed;
        status.executed = false;
        status.message  = "fixture content hook failed";
        return status;
    }

    status.executed = contentHookExecuted;
    if (contentHookExecuted)
    {
        if (contentRuntimeActionsFactory)
        {
            status.runtimeActions =
                contentRuntimeActionsFactory(session, contentAreaId, functionName);
        }
        else
        {
            const auto actionsForFunction =
                contentRuntimeActionsByFunction.find(std::string(functionName));
            status.runtimeActions =
                actionsForFunction == contentRuntimeActionsByFunction.end()
                    ? contentRuntimeActions
                    : actionsForFunction->second;
        }
    }

    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::CallDirectorHook(
    const bahamut::map::MapSession& session,
    std::uint32_t                   zoneId,
    std::string_view                zoneName,
    std::uint32_t                   directorActorId,
    std::string_view                functionName,
    bool                            optional)
{
    LuaDirectorHookCall call;
    call.sessionId       = session.sessionId;
    call.characterId     = session.character.has_value() ? session.character->id : 0;
    call.zoneId          = zoneId;
    call.directorActorId = directorActorId;
    call.zoneName        = std::string(zoneName);
    call.functionName    = std::string(functionName);
    call.optional        = optional;
    directorHookCalls.push_back(call);

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook         = bahamut::map::MapLuaHookKind::Director;
    status.sessionId    = call.sessionId;
    status.characterId  = call.characterId;
    status.zoneId       = call.zoneId;
    status.zoneName     = call.zoneName;
    status.scriptPath   = directorHookScriptPath;
    status.functionName = call.functionName;
    status.executed     = directorHookExecuted;
    if (directorHookExecuted)
    {
        status.runtimeActions = directorRuntimeActions;
    }

    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::CallQuestHookById(
    bahamut::map::MapSession& session,
    std::uint32_t             zoneId,
    std::string_view          zoneName,
    std::uint32_t             questId,
    std::string_view          functionName,
    bool                      optional,
    bool                      settled)
{
    LuaQuestHookCall call;
    call.sessionId    = session.sessionId;
    call.characterId  = session.character.has_value() ? session.character->id : 0;
    call.zoneId       = zoneId;
    call.zoneName     = std::string(zoneName);
    call.questId      = questId;
    call.functionName = std::string(functionName);
    call.optional     = optional;
    call.settled      = settled;
    questHookCalls.push_back(call);

    bool                              usedQueuedStatus = false;
    bahamut::map::MapLuaRuntimeStatus status;
    if (questHookStatusIndex < questHookStatuses.size())
    {
        status = questHookStatuses[questHookStatusIndex];
        ++questHookStatusIndex;
        usedQueuedStatus = true;
    }

    status.hook         = bahamut::map::MapLuaHookKind::Quest;
    status.sessionId    = call.sessionId;
    status.characterId  = call.characterId;
    status.zoneId       = call.zoneId;
    status.zoneName     = call.zoneName;
    status.functionName = call.functionName;
    if (usedQueuedStatus)
    {
        return status;
    }

    status.executed = questHookExecuted;
    if (questHookExecuted)
    {
        status.returnValues   = questHookReturnValues;
        status.runtimeActions = questHookRuntimeActions;
    }

    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::CallQuestKillHookById(
    bahamut::map::MapSession& session,
    std::uint32_t             zoneId,
    std::string_view          zoneName,
    std::uint32_t             questId,
    std::uint32_t             bnpcClassId)
{
    LuaQuestKillHookCall call;
    call.sessionId   = session.sessionId;
    call.characterId = session.character.has_value() ? session.character->id : 0;
    call.zoneId      = zoneId;
    call.zoneName    = std::string(zoneName);
    call.questId     = questId;
    call.bnpcClassId = bnpcClassId;
    questKillHookCalls.push_back(call);

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook         = bahamut::map::MapLuaHookKind::Quest;
    status.sessionId    = call.sessionId;
    status.characterId  = call.characterId;
    status.zoneId       = call.zoneId;
    status.zoneName     = call.zoneName;
    status.functionName = "onKillBNpc";
    status.executed     = questKillHookExecuted;
    if (questKillHookExecuted)
    {
        status.runtimeActions = questKillHookRuntimeActions;
    }
    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::ResumeEventCoroutine(
    bahamut::map::MapSession&                                  session,
    std::uint32_t                                              zoneId,
    std::string_view                                           zoneName,
    std::uint64_t                                              coroutineId,
    std::span<const bahamut::map::MapLuaRuntimeActionArgument> arguments)
{
    LuaEventResumeCall call;
    call.sessionId   = session.sessionId;
    call.characterId = session.character.has_value() ? session.character->id : 0;
    call.zoneId      = zoneId;
    call.zoneName    = std::string(zoneName);
    call.coroutineId = coroutineId;
    call.arguments.assign(arguments.begin(), arguments.end());
    eventResumeCalls.push_back(call);

    bahamut::map::MapLuaRuntimeStatus status;
    if (eventResumeStatusIndex < eventResumeStatuses.size())
    {
        status = eventResumeStatuses[eventResumeStatusIndex];
        ++eventResumeStatusIndex;
    }
    else
    {
        status.error   = bahamut::map::MapLuaRuntimeError::HookFailed;
        status.message = "fixture event resume status missing";
    }

    status.hook        = bahamut::map::MapLuaHookKind::Event;
    status.sessionId   = call.sessionId;
    status.characterId = call.characterId;
    status.zoneId      = call.zoneId;
    status.zoneName    = call.zoneName;
    if (status.functionName.empty())
    {
        status.functionName = "resumeEventCoroutine";
    }

    return status;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::FireUpdate(
    std::uint32_t                          actorId,
    std::uint32_t                          classId,
    std::uint32_t                          zoneId,
    std::string_view                       zoneName,
    std::string_view                       scriptPath,
    const bahamut::map::CharacterPosition& position,
    double                                 elapsedSeconds)
{
    static_cast<void>(classId);
    static_cast<void>(scriptPath);
    static_cast<void>(position);
    updateCallActorIds.push_back(actorId);
    updateCallDeltas.push_back(elapsedSeconds);

    bahamut::map::MapLuaRuntimeStatus status;
    status.hook           = bahamut::map::MapLuaHookKind::Update;
    status.characterId    = actorId;
    status.zoneId         = zoneId;
    status.zoneName       = std::string(zoneName);
    status.functionName   = "onUpdate";
    status.executed       = updateExecuted;
    status.playerPosition = updateResultPosition;
    return status;
}

std::optional<bahamut::map::MapLuaItemEntry> FakeMapLuaRuntime::FindItemData(
    std::uint32_t itemId) const
{
    if (itemData.has_value() && itemData->itemId == itemId)
    {
        return itemData;
    }
    const auto found = std::ranges::find(
        itemDataEntries,
        itemId,
        &bahamut::map::MapLuaItemEntry::itemId);
    if (found != itemDataEntries.end())
    {
        return *found;
    }
    return std::nullopt;
}

bahamut::map::MapLuaRuntimeStatus FakeMapLuaRuntime::FireBattleCommand(
    const bahamut::map::MapSession&                 session,
    std::uint32_t                                   zoneId,
    std::string_view                                zoneName,
    const bahamut::map::BattleCommandRequest&       request,
    const bahamut::map::BattleCommandDispatchStats& dispatchStats)
{
    if (scriptedBattleDamage)
    {
        return ScriptedDamageStatus(session.sessionId, session.ActorId(), zoneId, zoneName, "onBattleCommand", request);
    }
    if (raiseOfferSuppressesPenalty)
    {
        bahamut::map::MapLuaRuntimeAction offer;
        offer.kind                 = bahamut::map::MapLuaRuntimeActionKind::PlayerOfferRaise;
        offer.actorId              = request.targetActorId;
        offer.suppressRaisePenalty = raiseOfferSuppressesPenalty(dispatchStats);

        bahamut::map::MapLuaRuntimeStatus status;
        status.hook                  = bahamut::map::MapLuaHookKind::BattleCommand;
        status.sessionId             = session.sessionId;
        status.characterId           = session.ActorId();
        status.zoneId                = zoneId;
        status.zoneName              = std::string(zoneName);
        status.functionName          = "onBattleCommand";
        status.sourceBattleCommandId = request.commandId;
        status.executed              = true;
        status.runtimeActions.push_back(offer);
        return status;
    }
    return bahamut::map::IMapLuaRuntime::FireBattleCommand(session, zoneId, zoneName, request, dispatchStats);
}

bahamut::map::MapLuaRuntimeStatus ScriptedDamageMapLuaRuntime::CallPlayerHook(
    bahamut::map::MapLuaHookKind hook,
    bahamut::map::MapSession&    session,
    std::uint32_t                zoneId,
    std::string_view             zoneName)
{
    bahamut::map::MapLuaRuntimeStatus status;
    status.hook        = hook;
    status.sessionId   = session.sessionId;
    status.characterId = session.ActorId();
    status.zoneId      = zoneId;
    status.zoneName    = std::string(zoneName);
    return status;
}

bahamut::map::MapLuaRuntimeStatus ScriptedDamageMapLuaRuntime::FireBattleCommand(
    const bahamut::map::MapSession&           session,
    std::uint32_t                             zoneId,
    std::string_view                          zoneName,
    const bahamut::map::BattleCommandRequest& request,
    const bahamut::map::BattleCommandDispatchStats&)
{
    return ScriptedDamageStatus(session.sessionId, session.ActorId(), zoneId, zoneName, "onBattleCommand", request);
}

bahamut::map::MapLuaRuntimeStatus ScriptedDamageMapLuaRuntime::FireMobBattleCommand(
    const bahamut::map::MobState&             mob,
    std::uint32_t                             zoneId,
    std::string_view                          zoneName,
    const bahamut::map::BattleCommandRequest& request,
    const bahamut::map::BattleCommandDispatchStats&)
{
    return ScriptedDamageStatus(0U, mob.actorId, zoneId, zoneName, "onMobBattleCommand", request);
}

const bahamut::map::MobSpawnPoints& ProductionMobSpawnPoints()
{
    return bahamut::test::ProductionMobSpawnPoints();
}

bahamut::map::LevelGrowth MakeTestLevelGrowth()
{
    return bahamut::tests::harness::MakeTestLevelGrowth();
}

bahamut::ipc::ZoneTransferDestination MakeDestination(std::uint32_t zoneId)
{
    return bahamut::ipc::ZoneTransferDestination{
        zoneId,
        1,
        1.0F,
        2.0F,
        3.0F,
        4.0F
    };
}

bahamut::map::CharacterCore MakeCharacter(std::uint32_t currentZoneId)
{
    bahamut::test::LoadShippedMobPartRules();
    bahamut::map::CharacterCore character;
    character.id                        = 0x100;
    character.name                      = "Aldric";
    character.currentZoneId             = currentZoneId;
    character.tribe                     = 1;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 17;
    character.classLevels.thm           = 17;
    character.currentJob                = bahamut::kNoClassId;

    for (std::uint16_t packageId : bahamut::map::kCharacterLoadedItemPackages)
    {
        bahamut::map::CharacterItemPackage itemPackage;
        itemPackage.packageId = packageId;
        character.itemPackages.push_back(std::move(itemPackage));
    }

    return character;
}

bahamut::map::CharacterInventoryItem MakeInventoryItem()
{
    bahamut::map::CharacterInventoryItem item;
    item.serverItemId = 5001;
    item.itemId       = 6001;
    item.quantity     = 1;
    return item;
}

bahamut::map::CharacterCore MakeCharacterWithItemPackage()
{
    bahamut::map::CharacterCore character = MakeCharacter();
    for (bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            itemPackage.items.push_back(MakeInventoryItem());
            return character;
        }
    }

    bahamut::map::CharacterItemPackage itemPackage;
    itemPackage.packageId = bahamut::map::kCharacterItemPackageNormal;
    itemPackage.items.push_back(MakeInventoryItem());
    character.itemPackages.push_back(std::move(itemPackage));
    return character;
}

bahamut::map::CharacterCore MakeCharacterWithTwoNormalItems()
{
    bahamut::map::CharacterCore character = MakeCharacter();
    for (bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            bahamut::map::CharacterInventoryItem first;
            first.serverItemId = 5001;
            first.itemId       = 6001;
            first.quantity     = 2;
            first.quality      = 1;

            bahamut::map::CharacterInventoryItem second;
            second.serverItemId = 5002;
            second.itemId       = 6002;
            second.quantity     = 1;
            second.quality      = 1;

            itemPackage.items = { first, second };
            return character;
        }
    }

    return character;
}

std::vector<SavedPositionCall> SavedPositionCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedPositionCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSavePlayerPositionSql))
    {
        SavedPositionCall entry;
        entry.positionX               = ParamAs<double>(call.params.at(0));
        entry.positionY               = ParamAs<double>(call.params.at(1));
        entry.positionZ               = ParamAs<double>(call.params.at(2));
        entry.rotation                = ParamAs<double>(call.params.at(3));
        entry.destinationZoneId       = ParamAs<std::uint32_t>(call.params.at(4));
        entry.destinationSpawnType    = ParamAs<std::uint8_t>(call.params.at(5));
        entry.currentZoneId           = ParamAs<std::uint32_t>(call.params.at(6));
        const std::string privateArea = ParamAs<std::string>(call.params.at(7));
        entry.currentPrivateArea      = privateArea.empty() ? std::nullopt : std::optional<std::string>(privateArea);
        entry.currentPrivateAreaType  = ParamAs<std::uint32_t>(call.params.at(8));
        entry.contentReturnZoneId     = ParamAs<std::uint32_t>(call.params.at(9));
        entry.characterId             = ParamAs<std::uint32_t>(call.params.at(18));
        calls.push_back(entry);
    }
    return calls;
}

std::vector<SavedScenarioQuestCall> SavedScenarioQuestCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedScenarioQuestCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSaveCharacterScenarioQuestSql))
    {
        SavedScenarioQuestCall entry;
        entry.characterId        = ParamAs<std::uint32_t>(call.params.at(0));
        entry.quest.slot         = ParamAs<std::uint16_t>(call.params.at(1));
        entry.quest.questId      = ParamAs<std::uint32_t>(call.params.at(2));
        entry.quest.currentPhase = ParamAs<std::uint32_t>(call.params.at(3));
        entry.quest.questData    = ParamAs<std::string>(call.params.at(4));
        entry.quest.questFlags   = ParamAs<std::uint32_t>(call.params.at(5));
        entry.quest.counters[0]  = ParamAs<std::uint16_t>(call.params.at(6));
        entry.quest.counters[1]  = ParamAs<std::uint16_t>(call.params.at(7));
        entry.quest.counters[2]  = ParamAs<std::uint16_t>(call.params.at(8));
        entry.quest.counters[3]  = ParamAs<std::uint16_t>(call.params.at(9));
        entry.quest.npcLsFrom    = ParamAs<std::uint16_t>(call.params.at(10));
        entry.quest.npcLsMsgStep = ParamAs<std::uint16_t>(call.params.at(11));
        calls.push_back(entry);
    }
    return calls;
}

std::vector<SavedItemChangeCall> SavedItemChangeCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedItemChangeCall>                    calls;
    std::optional<bahamut::map::CharacterInventoryItem> pendingAddItem;

    for (const auto& call : dbInterface.calls())
    {
        if (call.query == std::string(bahamut::map::kInsertServerItemSql))
        {
            bahamut::map::CharacterInventoryItem item;
            item.serverItemId = ParamAs<std::uint64_t>(call.params.at(0));
            item.itemId       = ParamAs<std::uint32_t>(call.params.at(1));
            item.quantity     = ParamAs<std::uint32_t>(call.params.at(2));
            item.quality      = ParamAs<std::uint8_t>(call.params.at(3));
            pendingAddItem    = item;
        }
        else if (call.query == std::string(bahamut::map::kInsertItemModifiersSql) &&
                 pendingAddItem.has_value())
        {
            bahamut::map::CharacterItemModifiers modifiers;
            modifiers.durability  = ParamAs<std::uint32_t>(call.params.at(1));
            modifiers.mainQuality = ParamAs<std::uint8_t>(call.params.at(2));
            modifiers.subQuality  = {
                ParamAs<std::uint8_t>(call.params.at(3)),
                ParamAs<std::uint8_t>(call.params.at(4)),
                ParamAs<std::uint8_t>(call.params.at(5))
            };
            modifiers.param1     = ParamAs<std::uint32_t>(call.params.at(6));
            modifiers.param2     = ParamAs<std::uint32_t>(call.params.at(7));
            modifiers.param3     = ParamAs<std::uint32_t>(call.params.at(8));
            modifiers.spiritbind = ParamAs<std::uint16_t>(call.params.at(9));
            for (std::size_t index = 0; index < modifiers.materia.size(); ++index)
            {
                modifiers.materia[index] =
                    ParamAs<std::uint16_t>(call.params.at(10 + index));
            }
            pendingAddItem->modifiers = modifiers;
        }
        else if (call.query == std::string(bahamut::map::kInsertCharacterInventoryItemSql))
        {
            SavedItemChangeCall entry;
            entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
            entry.packageId   = ParamAs<std::uint16_t>(call.params.at(1));
            entry.slot        = ParamAs<std::uint16_t>(call.params.at(3));
            if (pendingAddItem.has_value())
            {
                entry.kind = bahamut::map::ItemChangeKind::AddItem;
                entry.item = *pendingAddItem;
            }
            else
            {
                entry.kind              = bahamut::map::ItemChangeKind::AttachItem;
                entry.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(2));
            }
            pendingAddItem.reset();
            calls.push_back(entry);
        }
        else if (call.query == std::string(bahamut::map::kDeleteCharacterInventoryItemSql))
        {
            SavedItemChangeCall entry;
            entry.kind              = bahamut::map::ItemChangeKind::RemoveItem;
            entry.characterId       = ParamAs<std::uint32_t>(call.params.at(0));
            entry.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(1));
            calls.push_back(entry);
        }
        else if (call.query == std::string(bahamut::map::kUpdateServerItemQuantitySql))
        {
            SavedItemChangeCall entry;
            entry.kind              = bahamut::map::ItemChangeKind::UpdateItemQuantity;
            entry.item.quantity     = ParamAs<std::uint32_t>(call.params.at(0));
            entry.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(1));
            calls.push_back(entry);
        }
        else if (call.query == std::string(bahamut::map::kUpdateCharacterInventorySlotSql))
        {
            SavedItemChangeCall entry;
            entry.kind              = bahamut::map::ItemChangeKind::UpdateItemSlot;
            entry.slot              = ParamAs<std::uint16_t>(call.params.at(0));
            entry.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(1));
            calls.push_back(entry);
        }
        else if (call.query == std::string(bahamut::map::kEquipCharacterInventoryItemSql))
        {
            SavedItemChangeCall entry;
            entry.kind              = bahamut::map::ItemChangeKind::EquipItem;
            entry.characterId       = ParamAs<std::uint32_t>(call.params.at(0));
            entry.packageId         = ParamAs<std::uint16_t>(call.params.at(1));
            entry.slot              = ParamAs<std::uint16_t>(call.params.at(2));
            entry.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(3));
            calls.push_back(entry);
        }
    }
    return calls;
}

std::vector<bahamut::map::CharacterClassExperience> SavedClassExperienceCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<bahamut::map::CharacterClassExperience> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSaveCharacterClassExperienceSql))
    {
        bahamut::map::CharacterClassExperience entry;
        entry.pug = ParamAs<std::uint32_t>(call.params.at(1));
        entry.gla = ParamAs<std::uint32_t>(call.params.at(2));
        entry.mrd = ParamAs<std::uint32_t>(call.params.at(3));
        entry.arc = ParamAs<std::uint32_t>(call.params.at(4));
        entry.lnc = ParamAs<std::uint32_t>(call.params.at(5));
        entry.thm = ParamAs<std::uint32_t>(call.params.at(6));
        entry.cnj = ParamAs<std::uint32_t>(call.params.at(7));
        entry.crp = ParamAs<std::uint32_t>(call.params.at(8));
        entry.bsm = ParamAs<std::uint32_t>(call.params.at(9));
        entry.arm = ParamAs<std::uint32_t>(call.params.at(10));
        entry.gsm = ParamAs<std::uint32_t>(call.params.at(11));
        entry.ltw = ParamAs<std::uint32_t>(call.params.at(12));
        entry.wvr = ParamAs<std::uint32_t>(call.params.at(13));
        entry.alc = ParamAs<std::uint32_t>(call.params.at(14));
        entry.cul = ParamAs<std::uint32_t>(call.params.at(15));
        entry.min = ParamAs<std::uint32_t>(call.params.at(16));
        entry.btn = ParamAs<std::uint32_t>(call.params.at(17));
        entry.fsh = ParamAs<std::uint32_t>(call.params.at(18));
        calls.push_back(entry);
    }
    return calls;
}

std::vector<bahamut::map::CharacterClassLevels> SavedClassLevelsCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<bahamut::map::CharacterClassLevels> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSaveCharacterClassLevelsSql))
    {
        bahamut::map::CharacterClassLevels entry;
        entry.pug = ParamAs<std::uint16_t>(call.params.at(1));
        entry.gla = ParamAs<std::uint16_t>(call.params.at(2));
        entry.mrd = ParamAs<std::uint16_t>(call.params.at(3));
        entry.arc = ParamAs<std::uint16_t>(call.params.at(4));
        entry.lnc = ParamAs<std::uint16_t>(call.params.at(5));
        entry.thm = ParamAs<std::uint16_t>(call.params.at(6));
        entry.cnj = ParamAs<std::uint16_t>(call.params.at(7));
        entry.crp = ParamAs<std::uint16_t>(call.params.at(8));
        entry.bsm = ParamAs<std::uint16_t>(call.params.at(9));
        entry.arm = ParamAs<std::uint16_t>(call.params.at(10));
        entry.gsm = ParamAs<std::uint16_t>(call.params.at(11));
        entry.ltw = ParamAs<std::uint16_t>(call.params.at(12));
        entry.wvr = ParamAs<std::uint16_t>(call.params.at(13));
        entry.alc = ParamAs<std::uint16_t>(call.params.at(14));
        entry.cul = ParamAs<std::uint16_t>(call.params.at(15));
        entry.min = ParamAs<std::uint16_t>(call.params.at(16));
        entry.btn = ParamAs<std::uint16_t>(call.params.at(17));
        entry.fsh = ParamAs<std::uint16_t>(call.params.at(18));
        calls.push_back(entry);
    }
    return calls;
}

void RegisterAchievementSummaryFixture(
    bahamut::tests::harness::CharacterInterfaceDatabase& db,
    std::vector<std::uint32_t>                           latestAchievementIds,
    std::vector<std::uint32_t>                           completedPacketOffsets)
{
    std::vector<Row> latestRows;
    latestRows.reserve(latestAchievementIds.size());
    for (std::uint32_t id : latestAchievementIds)
    {
        latestRows.push_back(Row{ static_cast<std::int64_t>(id) });
    }

    std::vector<Row> completedRows;
    completedRows.reserve(completedPacketOffsets.size());
    for (std::uint32_t offset : completedPacketOffsets)
    {
        completedRows.push_back(Row{ static_cast<std::int64_t>(offset), std::int64_t{ 1 } });
    }

    db.onSelect(std::string(bahamut::map::kGetLatestAchievementsSql), { "achievement_id" }, latestRows);
    db.onSelect(std::string(bahamut::map::kGetCompletedAchievementOffsetsSql), { "packet_offset_id", "title_collected" }, completedRows);
}

bahamut::map::ZoneDefinition MakeZone(std::uint32_t id, std::string zoneName)
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = id;
    zone.zoneName  = std::move(zoneName);
    zone.regionId  = 101;
    zone.classPath = "/Area/Zone/ZoneMasterSeaS0";
    return zone;
}

bahamut::map::ZoneRegistry MakeZoneRegistry(std::vector<std::uint32_t> zoneIds)
{
    bahamut::map::ZoneRegistry registry;
    for (std::uint32_t zoneId : zoneIds)
    {
        (void)registry.AddZone(MakeZone(zoneId));
    }

    return registry;
}

bahamut::map::SeamlessBoundaryRegistry MakeSeamlessBoundaryRegistry(
    std::vector<bahamut::map::SeamlessBoundary> boundaries)
{
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    return std::move(*build.registry);
}

bahamut::map::ZoneLineRegistry MakeZoneLineRegistry(
    std::vector<bahamut::map::ZoneLine> lines)
{
    bahamut::map::ZoneLineRegistryBuildResult build =
        bahamut::map::BuildZoneLineRegistry(lines);
    return std::move(*build.registry);
}

std::optional<std::vector<std::uint8_t>> MakeStream(
    const std::vector<bahamut::protocol::SubPacket>& packets)
{
    std::vector<std::uint8_t> stream;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(packet);
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        stream.insert(stream.end(), bytes->begin(), bytes->end());
    }

    return stream;
}

bahamut::map::MapRuntimeResult MergeRuntimeResults(
    bahamut::map::MapRuntimeResult first,
    bahamut::map::MapRuntimeResult second)
{
    bahamut::map::MapRuntimeResult result = std::move(first);
    result.bytesRead                      = second.bytesRead;

    result.events.insert(
        result.events.end(),
        std::make_move_iterator(second.events.begin()),
        std::make_move_iterator(second.events.end()));
    result.backendSends.insert(
        result.backendSends.end(),
        std::make_move_iterator(second.backendSends.begin()),
        std::make_move_iterator(second.backendSends.end()));

    const std::size_t clientSendOffset       = result.clientSends.size();
    const std::size_t zoneInClientSendOffset = result.zoneInClientSends.size();

    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(second.clientSends.begin()),
        std::make_move_iterator(second.clientSends.end()));
    result.eventStates.insert(
        result.eventStates.end(),
        std::make_move_iterator(second.eventStates.begin()),
        std::make_move_iterator(second.eventStates.end()));

    for (bahamut::map::ZoneInClientSendSegment segment : second.zoneInClientSendSegments)
    {
        segment.clientSendInsertIndex += clientSendOffset;
        segment.zoneInClientSendOffset += zoneInClientSendOffset;
        result.zoneInClientSendSegments.push_back(segment);
    }

    result.zoneInClientSends.insert(
        result.zoneInClientSends.end(),
        std::make_move_iterator(second.zoneInClientSends.begin()),
        std::make_move_iterator(second.zoneInClientSends.end()));
    result.zoneInPlans.insert(
        result.zoneInPlans.end(),
        std::make_move_iterator(second.zoneInPlans.begin()),
        std::make_move_iterator(second.zoneInPlans.end()));
    result.zoneInDispatchIntents.insert(
        result.zoneInDispatchIntents.end(),
        std::make_move_iterator(second.zoneInDispatchIntents.begin()),
        std::make_move_iterator(second.zoneInDispatchIntents.end()));
    result.zoneInRuntimeActions.insert(
        result.zoneInRuntimeActions.end(),
        std::make_move_iterator(second.zoneInRuntimeActions.begin()),
        std::make_move_iterator(second.zoneInRuntimeActions.end()));
    result.deferredZoneInDispatchIntents.insert(
        result.deferredZoneInDispatchIntents.end(),
        std::make_move_iterator(second.deferredZoneInDispatchIntents.begin()),
        std::make_move_iterator(second.deferredZoneInDispatchIntents.end()));

    if (second.error != bahamut::map::MapRuntimeError::None)
    {
        result.error                      = second.error;
        result.packetError                = second.packetError;
        result.parseError                 = second.parseError;
        result.zoneInError                = second.zoneInError;
        result.playerRegistryError        = second.playerRegistryError;
        result.zoneInDispatchError        = second.zoneInDispatchError;
        result.zoneInApplyError           = second.zoneInApplyError;
        result.characterRepositoryError   = second.characterRepositoryError;
        result.achievementRepositoryError = second.achievementRepositoryError;
        result.luaRuntimeStatus           = std::move(second.luaRuntimeStatus);
    }

    return result;
}

bahamut::map::MapRuntimeResult RunControlThenClientStream(
    bahamut::map::MapRuntime&      runtime,
    bahamut::map::MapRuntimeResult controlResult,
    std::span<const std::uint8_t>  clientBytes)
{
    if (controlResult.error != bahamut::map::MapRuntimeError::None || clientBytes.empty())
    {
        return controlResult;
    }

    return MergeRuntimeResults(std::move(controlResult), runtime.ProcessClientPacketStream(clientBytes));
}

bahamut::map::MapRuntimeResult ProcessClientPacket(
    bahamut::map::MapRuntime&           runtime,
    const bahamut::protocol::SubPacket& packet)
{
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ packet });
    if (!bytes.has_value())
    {
        bahamut::map::MapRuntimeResult result;
        result.error = bahamut::map::MapRuntimeError::PacketBuildFailed;
        return result;
    }

    return runtime.ProcessClientPacketStream(*bytes);
}

std::optional<bahamut::protocol::SubPacket> BuildLanguageCodePacket(
    std::uint32_t sessionId,
    std::uint32_t languageCode)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(0) || !payload.WriteUInt32(languageCode))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildZoneInCompletePacket(
    std::uint32_t sessionId,
    std::uint32_t timestamp,
    std::uint32_t unknown)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(timestamp) || !payload.WriteUInt32(unknown))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildPositionUpdatePacket(
    std::uint32_t sessionId,
    float         x,
    float         y,
    float         z,
    float         rotation,
    std::uint16_t moveState)
{
    bahamut::protocol::ByteWriter payload(0x1A);
    if (!payload.WriteUInt64(0x1122334455667788) || !payload.WriteFloat32(x) || !payload.WriteFloat32(y) || !payload.WriteFloat32(z) || !payload.WriteFloat32(rotation) || !payload.WriteUInt16(moveState))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::PositionUpdate),
        sessionId,
        payload.Bytes());
}

[[nodiscard]] bool WriteString(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value)
{
    std::vector<std::uint8_t> bytes(value.begin(), value.end());
    return writer.WriteBytes(bytes);
}

std::vector<std::uint8_t> LuaNumberTail(std::int32_t value)
{
    return {
        0x00,
        static_cast<std::uint8_t>((value >> 24) & 0xFF),
        static_cast<std::uint8_t>((value >> 16) & 0xFF),
        static_cast<std::uint8_t>((value >> 8) & 0xFF),
        static_cast<std::uint8_t>(value & 0xFF),
        0x0F
    };
}

std::optional<bahamut::protocol::SubPacket> BuildGroupWorkUpdatePacket(
    std::uint32_t    sessionId,
    std::uint64_t    groupId,
    std::string_view workString)
{
    bahamut::protocol::ByteWriter payload(8 + workString.size() + 1);
    if (!payload.WriteUInt64(groupId) || !WriteString(payload, workString) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildActorWorkUpdatePacket(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view paramName)
{
    bahamut::protocol::ByteWriter payload(4 + paramName.size() + 1);
    if (!payload.WriteUInt32(actorId) || !WriteString(payload, paramName) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ActorWorkUpdate),
        sessionId,
        payload.Bytes());
}

bool ContainsOpcode(
    const bahamut::map::MapRuntimeResult& result,
    bahamut::protocol::MapServerOpcode    opcode)
{
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [opcode](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, opcode);
        });
}

bool ContainsOpcode(
    const bahamut::map::EventRuntimeResult& result,
    bahamut::protocol::MapServerOpcode      opcode)
{
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [opcode](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, opcode);
        });
}

std::optional<std::size_t> FindOpcodeIndex(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::size_t                                   start)
{
    for (std::size_t index = start; index < packets.size(); ++index)
    {
        if (HasOpcode(packets[index], opcode))
        {
            return index;
        }
    }

    return std::nullopt;
}

std::size_t CountOpcode(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode)
{
    return static_cast<std::size_t>(
        std::count_if(
            packets.begin(),
            packets.end(),
            [opcode](const bahamut::protocol::SubPacket& packet)
            {
                return HasOpcode(packet, opcode);
            }));
}

std::uint8_t ReadUInt8At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return payload[offset];
}

std::uint32_t ReadBigEndianUInt32At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return (static_cast<std::uint32_t>(payload[offset]) << 24) | (static_cast<std::uint32_t>(payload[offset + 1]) << 16) | (static_cast<std::uint32_t>(payload[offset + 2]) << 8) | static_cast<std::uint32_t>(payload[offset + 3]);
}

std::uint64_t ReadUInt64At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint64_t>(payload[offset]) | (static_cast<std::uint64_t>(payload[offset + 1]) << 8) | (static_cast<std::uint64_t>(payload[offset + 2]) << 16) | (static_cast<std::uint64_t>(payload[offset + 3]) << 24) | (static_cast<std::uint64_t>(payload[offset + 4]) << 32) | (static_cast<std::uint64_t>(payload[offset + 5]) << 40) | (static_cast<std::uint64_t>(payload[offset + 6]) << 48) | (static_cast<std::uint64_t>(payload[offset + 7]) << 56);
}

std::optional<float> ReadFloat32At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    if (offset > payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(payload).subspan(offset));
    return reader.ReadFloat32();
}

std::optional<PropertyView> FindProperty(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    name)
{
    const std::uint32_t propertyId = bahamut::hash::MurmurHash2(name);
    std::size_t         offset     = 1;
    while (offset < packet.payload.size() && offset <= packet.payload[0])
    {
        const std::uint8_t size = packet.payload[offset];
        if (size >= 0x60)
        {
            // A target closes its group; another group may follow it.
            offset += 1U + size - (size >= 0xA4 ? 0xA4U : size >= 0x82 ? 0x82U
                                                                       : 0x60U);
            continue;
        }

        ++offset;
        if (offset + sizeof(std::uint32_t) > packet.payload.size())
        {
            return std::nullopt;
        }

        const std::uint32_t actualPropertyId = ReadUInt32At(packet.payload, offset);
        offset += sizeof(std::uint32_t);
        if (actualPropertyId == propertyId)
        {
            return PropertyView{ size, offset };
        }

        offset += size;
    }

    return std::nullopt;
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (packet.payload.size() < offset + value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

void ExpectQuestJournalUpdatePacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       actorId,
    std::uint16_t                       slot,
    std::uint32_t                       packedQuestId,
    std::string_view                    messagePrefix)
{
    const std::string           propertyName = bahamut::map::BuildQuestScenarioPropertyName(slot);
    std::optional<PropertyView> property     = FindProperty(packet, propertyName);
    std::string                 message(messagePrefix);

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty), message + " should use SetActorProperty");
    BAHAMUT_REQUIRE(packet.header.sourceId == actorId, message + " should use player actor source");
    BAHAMUT_REQUIRE(property.has_value(), message + " should include questScenario property");
    BAHAMUT_REQUIRE(property->size == 4, message + " should write uint32 questScenario property");
    BAHAMUT_REQUIRE(ReadUInt32At(packet.payload, property->valueOffset) == packedQuestId, message + " should write packed quest actor id");
    BAHAMUT_REQUIRE(PayloadMatchesString(packet, property->valueOffset + property->size + 1, bahamut::map::kQuestJournalTargetName), message + " should target playerWork journal");
}

void ExpectQuestGameMessagePacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint16_t                       textId,
    std::uint32_t                       questId,
    std::string_view                    messagePrefix)
{
    std::string message(messagePrefix);

    BAHAMUT_REQUIRE(packet.header.sourceId == bahamut::map::kWorldMasterActorId, message + " should use world master packet source");
    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2), message + " should use without-actor game message");
    BAHAMUT_REQUIRE(ReadUInt32At(packet.payload, bahamut::protocol::map::kGameMessageWithoutActorTextOwnerOffset) == bahamut::map::kWorldMasterActorId, message + " should use world master text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(packet.payload, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset) == textId, message + " should write text id");
    BAHAMUT_REQUIRE(packet.payload[bahamut::protocol::map::kGameMessageWithoutActorLogOffset] == bahamut::protocol::map::kMessageTypeSystem, message + " should write system log");
    BAHAMUT_REQUIRE(packet.payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset] == 0x00, message + " should encode numeric quest id");
    BAHAMUT_REQUIRE(ReadBigEndianUInt32At(packet.payload, bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset + 1) == questId, message + " should write quest id parameter");
    BAHAMUT_REQUIRE(packet.payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset + 5] == bahamut::protocol::game::support::LUA_PARAM_END, message + " should terminate quest id parameter");
}

void ExpectQuestCompletionDataPacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       actorId,
    std::uint32_t                       questId,
    std::string_view                    messagePrefix)
{
    std::string message(messagePrefix);

    BAHAMUT_REQUIRE(packet.header.sourceId == actorId, message + " should use player actor source");
    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::MapServerOpcode::UserData), message + " should use UserData");
    BAHAMUT_REQUIRE(packet.payload.size() == bahamut::protocol::map::kUserDataPayloadSize, message + " should use UserData payload size");
    BAHAMUT_REQUIRE((packet.payload[0] == 0x02 && PayloadMatchesString(packet, 1, "attention")), message + " should write attention channel");
    BAHAMUT_REQUIRE(packet.payload[11] == 0x06, message + " should encode world master as actor");
    BAHAMUT_REQUIRE(ReadBigEndianUInt32At(packet.payload, 12) == bahamut::map::kWorldMasterActorId, message + " should write world master actor");
    BAHAMUT_REQUIRE((packet.payload[16] == 0x02 && packet.payload[17] == 0), message + " should write empty sender string");
    BAHAMUT_REQUIRE((packet.payload[18] == 0x00 && ReadBigEndianUInt32At(packet.payload, 19) == 25225), message + " should write completion text id");
    BAHAMUT_REQUIRE((packet.payload[23] == 0x00 && ReadBigEndianUInt32At(packet.payload, 24) == questId), message + " should write quest id");
    BAHAMUT_REQUIRE(packet.payload[28] == 0x0F, message + " should terminate Lua params");
}

bahamut::map::MapLuaRuntimeActionArgument LuaNumber(double value)
{
    bahamut::map::MapLuaRuntimeActionArgument argument;
    argument.type        = bahamut::map::MapLuaRuntimeActionArgumentType::Number;
    argument.numberValue = value;
    return argument;
}

bahamut::map::MapLuaRuntimeActionArgument LuaBoolean(bool value)
{
    bahamut::map::MapLuaRuntimeActionArgument argument;
    argument.type      = bahamut::map::MapLuaRuntimeActionArgumentType::Boolean;
    argument.boolValue = value;
    return argument;
}

bahamut::map::MapLuaRuntimeActionArgument LuaString(std::string value)
{
    bahamut::map::MapLuaRuntimeActionArgument argument;
    argument.type        = bahamut::map::MapLuaRuntimeActionArgumentType::String;
    argument.stringValue = std::move(value);
    return argument;
}

bahamut::map::MapLuaRuntimeActionArgument LuaActor(std::uint32_t actorId)
{
    bahamut::map::MapLuaRuntimeActionArgument argument;
    argument.type    = bahamut::map::MapLuaRuntimeActionArgumentType::ActorId;
    argument.actorId = actorId;
    return argument;
}

std::shared_ptr<const bahamut::map::MobBehaviorCatalog> ProductionMobBehaviors()
{
    static const std::shared_ptr<const bahamut::map::MobBehaviorCatalog> catalog = []
    {
        bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
        auto                  loaded = bahamut::map::ReadMobBehaviorCatalog(host);
        BAHAMUT_REQUIRE(loaded.catalog != nullptr, loaded.error.c_str());
        return loaded.catalog;
    }();
    return catalog;
}

bahamut::map::DamageTakenOutcome ProductionDamageTakenHooks::Run(
    const std::uint32_t                 fullStatusId,
    const bahamut::map::StatusEffect&   effect,
    const bahamut::map::DamageTakenHit& hit)
{
    if (host_ == nullptr)
    {
        host_ = std::make_shared<bahamut::lua::LuaHost>(std::filesystem::current_path() / "scripts");
    }
    return bahamut::map::EvaluateDamageTakenHook(*host_, fullStatusId, effect, hit);
}

bahamut::map::MobModifierOutcome ProductionDamageTakenHooks::RunMobModifier(
    const std::uint32_t               fullStatusId,
    const bahamut::map::MobState&     mob,
    const bahamut::map::StatusEffect& effect,
    const bool                        gain)
{
    if (host_ == nullptr)
    {
        host_ = std::make_shared<bahamut::lua::LuaHost>(std::filesystem::current_path() / "scripts");
    }
    return bahamut::map::EvaluateMobModifierHook(*host_, fullStatusId, mob, effect, gain);
}

bahamut::map::MapLuaRuntimeStatus ProductionPlayerEffectHooks::Fire(
    const bahamut::map::MapSession&   session,
    const std::uint32_t               zoneId,
    const std::string_view            zoneName,
    const bahamut::map::StatusEffect& effect,
    const std::string_view            hookName)
{
    if (runtime_ == nullptr)
    {
        host_    = std::make_shared<bahamut::lua::LuaHost>(std::filesystem::current_path() / "scripts");
        runtime_ = std::make_shared<bahamut::map::LuaHostMapRuntime>(*host_);
    }
    return runtime_->FireEffectHook(session, zoneId, zoneName, effect, hookName);
}

void PrimeLoggedInRuntime(bahamut::map::MapRuntime& runtime)
{
    runtime.SetMobBehaviorCatalog(ProductionMobBehaviors());
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "runtime event action login packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime event action login stream should build");

    bahamut::map::MapRuntimeResult begin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    bahamut::map::MapRuntimeResult result =
        RunControlThenClientStream(runtime, std::move(begin), *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime event action login should process");
}

PrimedMapRuntime<void>::PrimedMapRuntime(
    bahamut::map::CharacterCore character,
    std::vector<std::uint32_t>  zoneIds)
: characterFixture(bahamut::test::TestChar::Create(std::move(character)))
, zoneRegistry(MakeZoneRegistry(std::move(zoneIds)))
, runtime(zoneRegistry)
{
    PrimeLoggedInRuntime(runtime);
}

bool LoginHarnessPlayer(bahamut::map::MapRuntime& runtime, std::uint32_t sessionId)
{
    std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(sessionId, 1);
    if (!login.has_value())
    {
        return false;
    }

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    if (!bytes.has_value())
    {
        return false;
    }

    return RunControlThenClientStream(
               runtime,
               runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ sessionId, true }),
               *bytes)
        .Succeeded();
}

bool RegisterZonePlayer(
    bahamut::map::MapRuntime&         runtime,
    const bahamut::map::ZoneRegistry& zoneRegistry,
    std::uint32_t                     sessionId,
    std::uint32_t                     zoneId,
    double                            positionX,
    double                            positionZ)
{
    bahamut::map::CharacterCore character = MakeCharacter(zoneId);
    character.id                          = sessionId;
    character.position.x                  = positionX;
    character.position.z                  = positionZ;

    bahamut::map::MapSession session;
    session.sessionId = sessionId;
    session.zoneId    = character.EffectiveZoneId();
    session.character = std::move(character);

    bahamut::map::ZoneInPlan plan =
        bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    if (!plan.Succeeded())
    {
        return false;
    }
    return runtime.Players().AddOrMovePlayer(session, plan).Succeeded();
}

static void HydrateSecondSession(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             sessionId)
{
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(sessionId, 1);
    BAHAMUT_REQUIRE(login.has_value(), "second-session login packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "second-session login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ sessionId, true }),
        *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "second-session login should process");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(sessionId);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "second session should be populated post-login");
    session->character->id = sessionId;
}

void PrimeSecondSession(
    bahamut::tests::harness::CharacterInterfaceDatabase& characterInterface,
    bahamut::map::MapRuntime&                            runtime,
    std::uint32_t                                        sessionId)
{
    if (characterInterface.characterById(sessionId) == nullptr)
    {
        bahamut::map::CharacterCore character = characterInterface.character();
        character.id                          = sessionId;
        characterInterface.AddCharacter(std::move(character));
    }

    HydrateSecondSession(runtime, sessionId);
}

void PrimeSecondSession(
    std::vector<bahamut::test::TestChar>& characterFixtures,
    bahamut::map::MapRuntime&             runtime,
    std::uint32_t                         sessionId)
{
    const auto existing = std::find_if(
        characterFixtures.begin(),
        characterFixtures.end(),
        [sessionId](const bahamut::test::TestChar& fixture)
        {
            return fixture.CharacterId() == sessionId;
        });
    if (existing == characterFixtures.end())
    {
        bahamut::map::CharacterCore character = characterFixtures.front().Character();
        character.id                          = sessionId;
        characterFixtures.push_back(
            bahamut::test::TestChar::Create(std::move(character)));
    }

    HydrateSecondSession(runtime, sessionId);
}

void PrimeRuntimeCurrentEvent(bahamut::map::MapRuntime& runtime)
{
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "warpInn", { 0x00, 0x00, 0x0F, 0x42, 0x3F, 0x0F });
    BAHAMUT_REQUIRE((login.has_value() && eventStart.has_value()), "runtime event action setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *eventStart });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime event action setup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime event action setup should process");
}

bool ContainsAddActorFromSource(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 actorId)
{
    return std::any_of(
        packets.begin(),
        packets.end(),
        [actorId](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor) &&
                   packet.header.sourceId == actorId;
        });
}

std::optional<std::uint32_t> FindSetActorAppearanceSlotFromSource(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 actorId,
    std::size_t                                   slot)
{
    if (slot >= bahamut::protocol::map::kSetActorAppearanceIdCount)
    {
        return std::nullopt;
    }

    // The payload is the model id then 28 index/value pairs, so a slot's
    // value sits one word past its own index word.
    const std::size_t valueOffset = 0x08 + (slot * 8);
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance) ||
            packet.header.sourceId != actorId ||
            packet.payload.size() < valueOffset + sizeof(std::uint32_t))
        {
            continue;
        }

        return ReadUInt32At(packet.payload, valueOffset);
    }

    return std::nullopt;
}

std::vector<bahamut::protocol::SubPacket> DrainViaStageBPoll(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             sessionId)
{
    return runtime.ProcessDrainPendingSends(sessionId).clientSends;
}

bool ContainsOpcodeFromSource(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::uint32_t                                 actorId)
{
    return std::any_of(
        packets.begin(),
        packets.end(),
        [opcode, actorId](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, opcode) && packet.header.sourceId == actorId;
        });
}

bahamut::map::ScriptActorSpawnDefinition MakeSeamlessRosterActor(std::uint32_t zoneId)
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    bahamut::map::ScriptActorSpawnDefinition actor = templates[0];
    actor.actorNumber                              = 601;
    actor.actorId                                  = bahamut::map::MakeNpcActorId(zoneId, actor.actorNumber);
    actor.uniqueId                                 = "SeamlessRosterNpc";
    actor.zoneId                                   = zoneId;
    return actor;
}

// Both sessions share the starter position, which keeps them within the
// 50-unit area-of-interest radius for visibility synchronization.
bool EstablishPeerVisibilityPair(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             firstSessionId,
    std::uint32_t             secondSessionId)
{
    auto login = [&runtime](std::uint32_t sessionId)
    {
        const auto packet = BuildLanguageCodePacket(sessionId, 1);
        if (!packet.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        const auto bytes = MakeStream({ *packet });
        if (!bytes.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        auto control = runtime.ProcessSessionBegin(
            bahamut::ipc::SessionBegin{ sessionId, true });
        return RunControlThenClientStream(runtime, std::move(control), *bytes);
    };
    auto sendZoneInComplete = [&runtime](std::uint32_t sessionId, std::uint32_t timestamp)
    {
        const auto packet = BuildZoneInCompletePacket(sessionId, timestamp);
        if (!packet.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        const auto bytes = MakeStream({ *packet });
        if (!bytes.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        return runtime.ProcessClientPacketStream(*bytes);
    };

    if (!login(firstSessionId).Succeeded() ||
        !sendZoneInComplete(firstSessionId, 1).Succeeded() ||
        !login(secondSessionId).Succeeded() ||
        !sendZoneInComplete(secondSessionId, 1).Succeeded())
    {
        return false;
    }

    // Flush the establishment spawns so callers start from empty queues.
    static_cast<void>(runtime.ProcessDrainPendingSends(firstSessionId));
    static_cast<void>(runtime.ProcessDrainPendingSends(secondSessionId));
    return true;
}
