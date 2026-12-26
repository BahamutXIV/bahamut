#include "data/enums/command.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map/map_runtime_movement.h"
#include "map_runtime_tests_common.h"

TEST_CASE("An orphan owner event start releases the modal lock", "[map][map-runtime-event]")
{
    constexpr std::uint32_t kOrphanContentOwner = 0x40040123U;

    auto runScenario =
        [](std::uint32_t owner, std::uint8_t eventType) -> int
    {
        bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
        bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
        FakeMapLuaRuntime          luaRuntime;
        luaRuntime.eventHookExecuted = false;

        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

        PrimeLoggedInRuntime(runtime);

        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x100, owner, 0, 0, eventType, "pushDefault", { 0x0F });
        if (!eventStart.has_value())
        {
            return -1;
        }

        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);

        bool sawEndEvent = false;
        for (const bahamut::protocol::SubPacket& packet : result.clientSends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent))
            {
                sawEndEvent = true;
            }
        }

        if (sawEndEvent && result.Succeeded())
        {
            return 1;
        }
        if (!result.Succeeded() && result.error == bahamut::map::MapRuntimeError::EventOwnerResolveFailed)
        {
            return 0;
        }
        return -1;
    };

    const int orphanReleased = runScenario(kOrphanContentOwner, 2);
    const int type127Dropped = runScenario(kOrphanContentOwner, 127);

    BAHAMUT_REQUIRE(orphanReleased == 1, "an unknown-owner EventStart should be released with an EndEvent");
    BAHAMUT_REQUIRE(type127Dropped == 0, "a type-127 error-report EventStart should be dropped, not released");
}

TEST_CASE("Event Lua intents queue and track player state", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "warpInn", { 0x00, 0x00, 0x0F, 0x42, 0x3F, 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x410, 0x510, 0x610, 3, { 0x01, 0x00, 0x0F, 0x42, 0x3F, 0x0F });

    BAHAMUT_REQUIRE((login.has_value() && eventStart.has_value() && eventUpdate.has_value()), "runtime event packets should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeStream({ *login, *eventStart, *eventUpdate });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime event stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime event stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 4, "runtime event stream should keep packet events");

    const bahamut::map::MapPacketProcessorEvent& startEvent  = result.events[2];
    const bahamut::map::MapPacketProcessorEvent& updateEvent = result.events[3];
    BAHAMUT_REQUIRE(result.eventStates.size() == 2, "runtime event stream should expose typed event states");

    const bahamut::map::MapRuntimeEventState& startState  = result.eventStates[0];
    const bahamut::map::MapRuntimeEventState& updateState = result.eventStates[1];

    BAHAMUT_REQUIRE(startEvent.action == bahamut::map::MapSessionAction::EventStarted, "runtime event start should preserve action");
    BAHAMUT_REQUIRE(startEvent.runtimeIntents.size() == 1, "runtime event start should expose one runtime intent");
    BAHAMUT_REQUIRE(startEvent.runtimeIntents[0] == bahamut::map::MapRuntimeIntent::OnEventStarted, "runtime event start should expose Lua start intent");
    BAHAMUT_REQUIRE(updateEvent.action == bahamut::map::MapSessionAction::EventUpdated, "runtime event update should preserve action");
    BAHAMUT_REQUIRE(updateEvent.runtimeIntents.size() == 1, "runtime event update should expose one runtime intent");
    BAHAMUT_REQUIRE(updateEvent.runtimeIntents[0] == bahamut::map::MapRuntimeIntent::OnEventUpdate, "runtime event update should expose Lua update intent");
    BAHAMUT_REQUIRE(startState.kind == bahamut::map::MapRuntimeEventStateKind::Started, "runtime event start should expose typed start state");
    BAHAMUT_REQUIRE(startState.sessionId == 0x100, "runtime event start state should preserve session");
    BAHAMUT_REQUIRE(startState.triggerActorId == 0x200, "runtime event start state should preserve trigger actor");
    BAHAMUT_REQUIRE(startState.ownerActorId == kEventOwnerActorId, "runtime event start state should preserve owner actor");
    BAHAMUT_REQUIRE(startState.serverCodes == 0x400, "runtime event start state should preserve server codes");
    BAHAMUT_REQUIRE(startState.unknown1 == 0x500, "runtime event start state should preserve unknown");
    BAHAMUT_REQUIRE(startState.eventType == 2, "runtime event start state should preserve event type");
    BAHAMUT_REQUIRE(startState.eventName == "warpInn", "runtime event start state should preserve event name");
    BAHAMUT_REQUIRE(startState.encodedLuaParams == std::vector<std::uint8_t>({ 0x00, 0x00, 0x0F, 0x42, 0x3F, 0x0F }), "runtime event start state should preserve Lua params");
    BAHAMUT_REQUIRE(updateState.kind == bahamut::map::MapRuntimeEventStateKind::Updated, "runtime event update should expose typed update state");
    BAHAMUT_REQUIRE(updateState.sessionId == 0x100, "runtime event update state should preserve session");
    BAHAMUT_REQUIRE(updateState.triggerActorId == 0x200, "runtime event update state should preserve trigger actor");
    BAHAMUT_REQUIRE(updateState.ownerActorId == kEventOwnerActorId, "runtime event update state should preserve current owner actor");
    BAHAMUT_REQUIRE(updateState.serverCodes == 0x410, "runtime event update state should preserve server codes");
    BAHAMUT_REQUIRE(updateState.unknown1 == 0x510, "runtime event update state should preserve first unknown");
    BAHAMUT_REQUIRE(updateState.unknown2 == 0x610, "runtime event update state should preserve second unknown");
    BAHAMUT_REQUIRE(updateState.eventType == 3, "runtime event update state should preserve event type");
    BAHAMUT_REQUIRE(updateState.eventName == "warpInn", "runtime event update state should preserve current event name");
    BAHAMUT_REQUIRE(updateState.encodedLuaParams == std::vector<std::uint8_t>({ 0x01, 0x00, 0x0F, 0x42, 0x3F, 0x0F }), "runtime event update state should preserve Lua params");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventName == "warpInn"), "runtime event start should update session event name");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventLuaParams == std::vector<std::uint8_t>({ 0x00, 0x00, 0x0F, 0x42, 0x3F, 0x0F })), "runtime event start should update session Lua params");
    BAHAMUT_REQUIRE((session != nullptr && session->lastEventUpdateServerCodes == 0x410), "runtime event update should update session server codes");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventName == "warpInn"), "runtime event start should update live player event name");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventLuaParams == std::vector<std::uint8_t>({ 0x00, 0x00, 0x0F, 0x42, 0x3F, 0x0F })), "runtime event start should update live player Lua params");
    BAHAMUT_REQUIRE((player != nullptr && player->lastEventUpdateServerCodes == 0x410), "runtime event update should update live player server codes");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime event packets should not send client packets");
}

TEST_CASE("An unparked event finish dispatches", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry        zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                 luaRuntime;
    bahamut::map::MapLuaRuntimeAction endEvent;
    endEvent.kind                        = bahamut::map::MapLuaRuntimeActionKind::EndEvent;
    luaRuntime.eventUpdateRuntimeActions = { endEvent };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "finishEvent", { 0x0F });
    const std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "unparked event-finish packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult finishResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "unparked event-finish setup should process");
    BAHAMUT_REQUIRE(finishResult.Succeeded(), "unparked event-finish dispatch should process");
    BAHAMUT_REQUIRE(luaRuntime.eventUpdateHookCalls == 1, "unparked event update should dispatch the owner hook once");
    BAHAMUT_REQUIRE((luaRuntime.eventUpdateArguments.size() == 1 && luaRuntime.eventUpdateArguments[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && luaRuntime.eventUpdateArguments[0].numberValue == 6.0), "unparked event update should pass decoded values to the owner hook");
    BAHAMUT_REQUIRE(ContainsOpcode(finishResult, bahamut::protocol::MapServerOpcode::EndEvent), "unparked event-finish dispatch should end the event after routing");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventOwner == 0 && session->currentEventName.empty()), "unparked event-finish dispatch should clear current event state");
}

TEST_CASE("An event finish accepts a quest transition", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveQuestTransitionVarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.questHookExecuted     = true;
    luaRuntime.questHookReturnValues = { LuaBoolean(true) };

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    bahamut::map::MapLuaRuntimeAction transition;
    transition.kind                      = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    transition.actorId                   = questActorId;
    transition.transitionMilestone       = "finish:event";
    transition.transitionCause           = "eventFinish";
    transition.transitionProgFrom        = 0;
    transition.transitionProgTo          = 1;
    transition.transitionHasProg         = true;
    transition.transitionHasJournalPhase = true;
    transition.transitionJournalPhase    = 3;
    luaRuntime.eventUpdateRuntimeActions = { transition };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "finishEvent", { 0x0F });
    const std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "event-finish transition packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult finishResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((finishResult.Succeeded() && session != nullptr), "event-finish transition should establish the Prog precondition fixture");

    transition.transitionMilestone       = "finish:changed-prog";
    luaRuntime.eventUpdateRuntimeActions = { transition };
    const bahamut::map::MapRuntimeResult changedStart =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult changedFinish =
        ProcessClientPacket(runtime, *eventUpdate);
    session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "event-finish transition setup should process");
    BAHAMUT_REQUIRE(finishResult.Succeeded(), "event-finish transition should accept native provenance");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.front().currentPhase == 3), "event-finish transition should apply its journal phase");
    BAHAMUT_REQUIRE((luaRuntime.questHookCalls.size() == 1 && luaRuntime.questHookCalls[0].functionName == "canCompleteQuest"), "event-finish transition should check objective completion");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "event-finish transition should persist once");
    BAHAMUT_REQUIRE(ContainsOpcode(finishResult, bahamut::protocol::MapServerOpcode::SetActorProperty), "event-finish transition should emit its journal packet");
    {
        INFO("event-finish transition should emit journal, phase, and completion packets in order");
        REQUIRE(finishResult.clientSends.size() >= 4);
        ExpectQuestJournalUpdatePacket(finishResult.clientSends[0], 0x100, 0, bahamut::map::kCharacterScenarioQuestPrefix | 110005U, "event-finish transition journal order");
        ExpectQuestGameMessagePacket(finishResult.clientSends[1], 25116, 110005, "event-finish transition phase order");
        ExpectQuestCompletionDataPacket(finishResult.clientSends[2], 0x100, 110005, "event-finish transition completion data order");
        ExpectQuestGameMessagePacket(finishResult.clientSends[3], 25225, 110005, "event-finish transition completion message order");
    }
    BAHAMUT_REQUIRE((changedStart.Succeeded() && !changedFinish.Succeeded() && changedFinish.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "changed Prog before drain should fail the transition action");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.front().currentPhase == 3), "changed Prog rejection should preserve the applied quest state");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "changed Prog rejection should not persist again");
}

TEST_CASE("An event start rejects a quest transition cause", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    bahamut::map::MapLuaRuntimeAction forgedTransition;
    forgedTransition.kind                      = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    forgedTransition.actorId                   = questActorId;
    forgedTransition.transitionMilestone       = "forged:event-start";
    forgedTransition.transitionCause           = "eventFinish";
    forgedTransition.transitionProgFrom        = 0;
    forgedTransition.transitionProgTo          = 1;
    forgedTransition.transitionHasProg         = true;
    forgedTransition.transitionHasJournalPhase = true;
    forgedTransition.transitionJournalPhase    = 3;
    luaRuntime.eventRuntimeActions             = { forgedTransition };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "forgedEvent", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "forged event-start packet should build");

    const bahamut::map::MapRuntimeResult result =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((!result.Succeeded() && result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "event-start transition cause should fail the Lua drain");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "event-start transition cause should report invalid provenance");
    BAHAMUT_REQUIRE(!ContainsOpcode(result, bahamut::protocol::MapServerOpcode::SetActorProperty), "event-start transition cause should not emit a journal packet");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.front().currentPhase == 0), "event-start transition cause should preserve in-memory phase");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).empty(), "event-start transition cause should not persist");
}

TEST_CASE("A fresh event start reparked after a rejected action ends", "[map][event-failure][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventCoroutineId      = 0xAC4;
    luaRuntime.eventCoroutineActorId = 0x100;

    bahamut::map::MapLuaRuntimeAction forgedTransition;
    forgedTransition.kind                = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    forgedTransition.actorId             = bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    forgedTransition.transitionMilestone = "forged:event-start";
    forgedTransition.transitionCause     = "eventFinish";
    forgedTransition.transitionProgFrom  = 0;
    forgedTransition.transitionProgTo    = 1;
    forgedTransition.transitionHasProg   = true;
    luaRuntime.eventRuntimeActions       = { forgedTransition };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "forgedParkedEvent", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "forged parked event-start packet should build");

    const bahamut::map::MapRuntimeResult result =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    // The client saw no prompt from the fresh hook, so a re-parked wait could never resume.
    BAHAMUT_REQUIRE((!result.Succeeded() && result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "re-parked fresh start should report the rejected action");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 1, "re-parked fresh start should end its event once");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventOwner == 0 && !session->eventCoroutineWait.has_value()), "re-parked fresh start should not leave the client event-locked");
}

TEST_CASE("One dispatch adds a quest and transitions it", "[map][map-runtime-event]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveQuestTransitionVarSql), 1);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "same-dispatch quest transition should keep the logged-in character");

    constexpr std::uint32_t questId = 110005;
    const std::uint32_t     questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | questId;
    bahamut::map::MapLuaRuntimeAction addQuest;
    addQuest.kind           = bahamut::map::MapLuaRuntimeActionKind::PlayerAddQuest;
    addQuest.actorId        = questActorId;
    addQuest.questId        = questId;
    addQuest.questActorName = "Etc5g0";

    constexpr std::uint64_t kQuestDomain = 0x5155455354524547ULL;
    const std::uint64_t     expectedIdentity =
        (session->registrationGeneration ^ kQuestDomain) * 1099511628211ULL ^
        session->character->nextScenarioQuestRegistrationGeneration;
    bahamut::map::MapLuaRuntimeAction transition;
    transition.kind                                = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    transition.actorId                             = questActorId;
    transition.transitionMilestone                 = "begin:first-step";
    transition.transitionCause                     = "eventFinish";
    transition.transitionProgFrom                  = 0;
    transition.transitionProgTo                    = 1;
    transition.transitionHasProg                   = true;
    transition.transitionHasJournalPhase           = true;
    transition.transitionJournalPhase              = 2;
    transition.transitionHasIdentity               = true;
    transition.transitionExpectedQuestIdentity     = expectedIdentity;
    transition.transitionExpectedSessionGeneration = session->registrationGeneration;
    luaRuntime.eventUpdateRuntimeActions           = { addQuest, transition };

    const auto eventStart = BuildEventStartPacket(
        0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "beginQuest", { 0x0F });
    const auto eventUpdate = BuildEventUpdatePacket(
        0x100, 0x200, 0x411, 0x511, 0x611, 3, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "same-dispatch quest transition packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult finishResult =
        ProcessClientPacket(runtime, *eventUpdate);
    session = runtime.Sessions().GetSession(0x100);

    const bahamut::map::CharacterScenarioQuest* quest = nullptr;
    if (session != nullptr && session->character.has_value())
    {
        const auto found = std::find_if(
            session->character->scenarioQuests.begin(),
            session->character->scenarioQuests.end(),
            [](const bahamut::map::CharacterScenarioQuest& candidate)
            {
                return candidate.questId == questId;
            });
        if (found != session->character->scenarioQuests.end())
        {
            quest = &*found;
        }
    }
    BAHAMUT_REQUIRE((startResult.Succeeded() && finishResult.Succeeded()), "addQuest followed by transition should drain successfully");
    BAHAMUT_REQUIRE((quest != nullptr && quest->currentPhase == 2 && quest->registrationGeneration != 0), "same-dispatch transition should retain the registered quest identity");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 2, "same-dispatch add and transition should persist both ordered states");
}

TEST_CASE("A coroutine complete accepts a quest transition", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveQuestTransitionVarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xAC2;
    luaRuntime.eventCoroutineActorId = 0x100;

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    bahamut::map::MapLuaRuntimeAction transition;
    transition.kind                      = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    transition.actorId                   = questActorId;
    transition.transitionMilestone       = "finish:coroutine";
    transition.transitionCause           = "coroutineComplete";
    transition.transitionProgFrom        = 0;
    transition.transitionProgTo          = 1;
    transition.transitionHasProg         = true;
    transition.transitionHasJournalPhase = true;
    transition.transitionJournalPhase    = 4;
    bahamut::map::MapLuaRuntimeStatus resumeStatus;
    resumeStatus.executed       = true;
    resumeStatus.runtimeActions = { transition };
    luaRuntime.eventResumeStatuses.push_back(std::move(resumeStatus));

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "coroutineEvent", { 0x0F });
    const std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "coroutine transition packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult finishResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "coroutine transition setup should process");
    BAHAMUT_REQUIRE(finishResult.Succeeded(), "coroutine transition should accept completion provenance");
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls.size() == 1 && luaRuntime.eventUpdateHookCalls == 0), "coroutine completion should resume once without duplicate finish hook");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->scenarioQuests.front().currentPhase == 4), "coroutine completion should apply its journal phase");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "coroutine completion should persist once");
}

TEST_CASE("An immediate transition is rejected before the coroutine reyields", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveQuestTransitionVarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xAC3;
    luaRuntime.eventCoroutineActorId = 0x100;

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    bahamut::map::MapLuaRuntimeAction immediateTransition;
    immediateTransition.kind                = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    immediateTransition.actorId             = questActorId;
    immediateTransition.transitionMilestone = "finish:parked";
    immediateTransition.transitionCause     = "immediate";
    immediateTransition.transitionProgFrom  = 0;
    immediateTransition.transitionProgTo    = 1;
    immediateTransition.transitionHasProg   = true;

    bahamut::map::MapLuaRuntimeStatus parked;
    parked.executed              = true;
    parked.eventCoroutineId      = 0xAC3;
    parked.eventCoroutineActorId = 0x100;
    parked.runtimeActions        = { immediateTransition };
    luaRuntime.eventResumeStatuses.push_back(parked);

    bahamut::map::MapLuaRuntimeAction completionTransition = immediateTransition;
    completionTransition.transitionCause                   = "coroutineComplete";
    bahamut::map::MapLuaRuntimeStatus complete;
    complete.executed       = true;
    complete.runtimeActions = { completionTransition };
    luaRuntime.eventResumeStatuses.push_back(complete);

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const auto eventStart = BuildEventStartPacket(
        0x100,
        0x200,
        kEventOwnerActorId,
        0x410,
        0x510,
        3,
        "parkedTransitionEvent",
        { 0x0F });
    const auto eventUpdate = BuildEventUpdatePacket(
        0x100,
        0x200,
        0x411,
        0x511,
        0x611,
        3,
        LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "parked transition event packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult rejectedResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* parkedSession = runtime.Sessions().GetSession(0x100);
    const bool                      retainedAfterReject =
        parkedSession != nullptr && parkedSession->eventCoroutineWait.has_value() &&
        parkedSession->eventCoroutineWait->coroutineId == 0xAC3 &&
        parkedSession->currentEventOwner == kEventOwnerActorId && parkedSession->currentEventName == "parkedTransitionEvent";
    const bool noPersistenceAfterReject = SavedScenarioQuestCalls(characterInterface.db).empty();
    BAHAMUT_REQUIRE(CountOpcode(rejectedResult.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 0, "rejected re-yield should not end its retryable event");
    BAHAMUT_REQUIRE(luaRuntime.releasedCoroutines.empty(), "rejected re-yield should not release its retryable coroutine");

    const bahamut::map::MapRuntimeResult completedResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* completedSession = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "parked transition setup should process");
    BAHAMUT_REQUIRE((!rejectedResult.Succeeded() && rejectedResult.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "immediate transition before coroutine re-yield should be rejected");
    BAHAMUT_REQUIRE(rejectedResult.luaRuntimeStatus.message.find("valid cause(s) for current provenance") != std::string::npos, "parked transition rejection should name valid causes");
    BAHAMUT_REQUIRE(retainedAfterReject, "rejected re-yield should keep the event coroutine parked");
    BAHAMUT_REQUIRE(noPersistenceAfterReject, "rejected parked transition should not persist");
    BAHAMUT_REQUIRE(completedResult.Succeeded(), "parked transition should remain retryable until completion");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->character.has_value() && completedSession->character->scenarioQuests.front().currentPhase == 0), "retry completion without a phase patch should preserve journal phase");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "retryable parked transition should persist once");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.size() == 2, "retryable parked transition should resume the coroutine twice");
}

TEST_CASE("An event finish transition is rejected on a reparked coroutine", "[map][map-runtime-event]")
{
    // A resumed slice records a transition tagged "eventFinish" (the advanceTo
    // cause) and then yields again in the same resume before ever completing.
    // The coroutine is still parked, so the transition must be rejected no
    // matter which cause it claims.
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveQuestTransitionVarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xAC4;
    luaRuntime.eventCoroutineActorId = 0x100;

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    bahamut::map::MapLuaRuntimeAction reparkedTransition;
    reparkedTransition.kind                = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    reparkedTransition.actorId             = questActorId;
    reparkedTransition.transitionMilestone = "finish:reparked";
    reparkedTransition.transitionCause     = "eventFinish";
    reparkedTransition.transitionProgFrom  = 0;
    reparkedTransition.transitionProgTo    = 1;
    reparkedTransition.transitionHasProg   = true;

    bahamut::map::MapLuaRuntimeStatus reparked;
    reparked.executed              = true;
    reparked.eventCoroutineId      = 0xAC4;
    reparked.eventCoroutineActorId = 0x100;
    reparked.runtimeActions        = { reparkedTransition };
    luaRuntime.eventResumeStatuses.push_back(reparked);

    bahamut::map::MapLuaRuntimeAction completionTransition = reparkedTransition;
    completionTransition.transitionCause                   = "coroutineComplete";
    bahamut::map::MapLuaRuntimeStatus complete;
    complete.executed       = true;
    complete.runtimeActions = { completionTransition };
    luaRuntime.eventResumeStatuses.push_back(complete);

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const auto eventStart = BuildEventStartPacket(
        0x100,
        0x200,
        kEventOwnerActorId,
        0x410,
        0x510,
        3,
        "reparkedTransitionEvent",
        { 0x0F });
    const auto eventUpdate = BuildEventUpdatePacket(
        0x100,
        0x200,
        0x411,
        0x511,
        0x611,
        3,
        LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "reparked transition event packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult rejectedResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* parkedSession = runtime.Sessions().GetSession(0x100);
    const bool                      retainedAfterReject =
        parkedSession != nullptr && parkedSession->eventCoroutineWait.has_value() &&
        parkedSession->eventCoroutineWait->coroutineId == 0xAC4 &&
        parkedSession->currentEventOwner == kEventOwnerActorId && parkedSession->currentEventName == "reparkedTransitionEvent";
    const bool noPersistenceAfterReject = SavedScenarioQuestCalls(characterInterface.db).empty();
    BAHAMUT_REQUIRE(CountOpcode(rejectedResult.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 0, "rejected re-park should not end its retryable event");
    BAHAMUT_REQUIRE(luaRuntime.releasedCoroutines.empty(), "rejected re-park should not release its retryable coroutine");

    const bahamut::map::MapRuntimeResult completedResult =
        ProcessClientPacket(runtime, *eventUpdate);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "reparked transition setup should process");
    BAHAMUT_REQUIRE((!rejectedResult.Succeeded() && rejectedResult.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "an eventFinish-tagged transition recorded before a re-park must be rejected");
    BAHAMUT_REQUIRE((rejectedResult.luaRuntimeStatus.message.find("invalid cause 'eventFinish'") != std::string::npos && rejectedResult.luaRuntimeStatus.message.find("valid cause(s) for current provenance") != std::string::npos), "reparked transition rejection should name the given cause and the valid ones");
    BAHAMUT_REQUIRE(retainedAfterReject, "rejected re-park should keep the event coroutine parked");
    BAHAMUT_REQUIRE(noPersistenceAfterReject, "rejected reparked transition should not persist");
    BAHAMUT_REQUIRE(completedResult.Succeeded(), "reparked transition should remain retryable until completion");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "retryable reparked transition should persist once");
}

TEST_CASE("A stale quest transition is rejected at drain", "[map][map-runtime-event]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;

    bahamut::map::MapLuaRuntimeAction staleTransition;
    staleTransition.kind                            = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    staleTransition.actorId                         = bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    staleTransition.transitionMilestone             = "finish:stale";
    staleTransition.transitionCause                 = "eventFinish";
    staleTransition.transitionProgFrom              = 0;
    staleTransition.transitionProgTo                = 1;
    staleTransition.transitionHasProg               = true;
    staleTransition.transitionHasIdentity           = true;
    staleTransition.transitionExpectedQuestIdentity = 0xBAD;
    luaRuntime.eventUpdateRuntimeActions            = { staleTransition };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "stale transition setup should keep the logged-in character");
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot    = 0;
    quest.questId = 110005;
    session->character->scenarioQuests.push_back(quest);

    const std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "staleTransitionEvent", { 0x0F });
    const std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "stale transition event packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult drainResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* after = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "stale transition setup event should process");
    BAHAMUT_REQUIRE((!drainResult.Succeeded() && drainResult.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "stale quest transition should fail the Lua drain");
    BAHAMUT_REQUIRE(drainResult.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "stale quest transition should report an action failure");
    BAHAMUT_REQUIRE((drainResult.clientSends.size() == 1 && HasOpcode(drainResult.clientSends[0], bahamut::protocol::MapServerOpcode::EndEvent)), "stale quest transition should only release the client");
    BAHAMUT_REQUIRE((after != nullptr && after->currentEventOwner == 0), "stale quest transition should not leave the client event-locked");
    BAHAMUT_REQUIRE((after != nullptr && after->character.has_value() && after->character->scenarioQuests.front().currentPhase == 0), "stale quest transition should preserve in-memory quest state");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterScenarioQuestSql).empty(), "stale quest transition should not persist the quest");
}

TEST_CASE("Event start resolves its owners", "[map][map-runtime-event]")
{
    {
        PrimedMapRuntime          primed(MakeCharacter());
        bahamut::map::MapRuntime& runtime = primed.runtime;

        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "staticEvent", { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "static owner event-start packet should build");

        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
        BAHAMUT_REQUIRE(result.Succeeded(), "static owner event start should resolve");
        BAHAMUT_REQUIRE(result.eventStates.size() == 1, "static owner event start should emit event state");
        BAHAMUT_REQUIRE(result.eventStates[0].ownerActorId == kEventOwnerActorId, "static owner event start should preserve owner");
    }

    {
        PrimedMapRuntime          primed(MakeCharacter());
        bahamut::map::MapRuntime& runtime = primed.runtime;

        const std::uint32_t                         scriptActorId = bahamut::map::MakeNpcActorId(23001, 1);
        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, scriptActorId, 0x401, 0x501, 2, "zoneActorEvent", { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "zone actor event-start packet should build");

        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
        BAHAMUT_REQUIRE(result.Succeeded(), "zone actor event start should resolve");
        BAHAMUT_REQUIRE(result.eventStates.size() == 1, "zone actor event start should emit event state");
        BAHAMUT_REQUIRE(result.eventStates[0].ownerActorId == scriptActorId, "zone actor event start should preserve owner");
    }

    {
        PrimedMapRuntime          primed(MakeCharacter());
        bahamut::map::MapRuntime& runtime = primed.runtime;

        const std::uint32_t directorActorId =
            bahamut::map::MakeDirectorActorId(23001, 0);
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE(session != nullptr, "director owner setup should keep session");

        bahamut::map::MapDirectorState director;
        director.actorId    = directorActorId;
        director.zoneId     = 23001;
        director.scriptPath = "OpeningDirector";
        session->directors.push_back(std::move(director));

        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, directorActorId, 0x402, 0x502, 2, "directorEvent", { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "director owner event-start packet should build");

        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
        BAHAMUT_REQUIRE(result.Succeeded(), "director owner event start should resolve");
        BAHAMUT_REQUIRE(result.eventStates.size() == 1, "director owner event start should emit event state");
        BAHAMUT_REQUIRE(result.eventStates[0].ownerActorId == directorActorId, "director owner event start should preserve owner");
    }

    {
        PrimedMapRuntime          primed(MakeCharacter());
        bahamut::map::MapRuntime& runtime = primed.runtime;

        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, 0x01020304, 0x403, 0x503, 2, "missingOwnerEvent", { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "missing owner event-start packet should build");

        bahamut::map::MapRuntimeResult  result      = ProcessClientPacket(runtime, *eventStart);
        const bahamut::map::MapSession* session     = runtime.Sessions().GetSession(0x100);
        bool                            sawEndEvent = false;
        for (const bahamut::protocol::SubPacket& packet : result.clientSends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent))
            {
                sawEndEvent = true;
            }
        }
        BAHAMUT_REQUIRE(result.Succeeded(), "orphan owner event start should process, not error");
        BAHAMUT_REQUIRE(sawEndEvent, "orphan owner event start should release the client with an EndEvent");
        BAHAMUT_REQUIRE(result.eventStates.empty(), "orphan owner event start should not emit event state");
        BAHAMUT_REQUIRE((session != nullptr && session->currentEventOwner == 0), "orphan owner event start should clear current event owner");
        BAHAMUT_REQUIRE((session != nullptr && session->currentEventName.empty()), "orphan owner event start should clear current event name");
    }
}

TEST_CASE("A stale event coroutine wait is cleared", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xABC;
    luaRuntime.eventCoroutineActorId = 0x999;

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, { 0x0F });
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "stale event coroutine packets should build");

    bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* waitingSession =
        runtime.Sessions().GetSession(0x100);
    const bool                     retainedWait = waitingSession != nullptr && waitingSession->eventCoroutineWait.has_value() && waitingSession->eventCoroutineWait->coroutineId == 0xABC;
    bahamut::map::MapRuntimeResult updateResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* completedSession =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "stale event coroutine should process EventStart");
    BAHAMUT_REQUIRE(retainedWait, "stale event coroutine should retain wait before update");
    BAHAMUT_REQUIRE(updateResult.Succeeded(), "stale event coroutine should process EventUpdate");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xABC), "stale event coroutine should release retained coroutine");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "stale event coroutine should not resume mismatched actor wait");
    BAHAMUT_REQUIRE(ContainsOpcode(updateResult, bahamut::protocol::MapServerOpcode::EndEvent), "stale event coroutine should end current event");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->eventCoroutineWait.has_value()), "stale event coroutine should clear wait");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentEventOwner == 0 && completedSession->currentEventName.empty()), "stale event coroutine should clear current event");
}

TEST_CASE("An event coroutine wait is cleared on a mismatched owner", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xABD;
    luaRuntime.eventCoroutineActorId = 0x100;

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, { 0x0F });
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "mismatched event-owner coroutine packets should build");

    bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    bahamut::map::MapSession* waitingSession =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((startResult.Succeeded() && waitingSession != nullptr && waitingSession->eventCoroutineWait.has_value()), "mismatched event-owner coroutine should retain wait");

    waitingSession->eventCoroutineWait->eventOwner = kEventOwnerActorId + 1;
    bahamut::map::MapRuntimeResult updateResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* completedSession =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(updateResult.Succeeded(), "mismatched event-owner coroutine should process EventUpdate");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xABD), "mismatched event-owner coroutine should release retained coroutine");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "mismatched event-owner coroutine should not resume");
    BAHAMUT_REQUIRE(ContainsOpcode(updateResult, bahamut::protocol::MapServerOpcode::EndEvent), "mismatched event-owner coroutine should end current event");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->eventCoroutineWait.has_value()), "mismatched event-owner coroutine should clear wait");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentEventOwner == 0 && completedSession->currentEventName.empty()), "mismatched event-owner coroutine should clear current event");
}

TEST_CASE("An event coroutine wait is cleared on a mismatched event id", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xABE;
    luaRuntime.eventCoroutineActorId = 0x100;

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, { 0x0F });
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "mismatched event-id coroutine packets should build");

    bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    bahamut::map::MapSession* waitingSession =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((startResult.Succeeded() && waitingSession != nullptr && waitingSession->eventCoroutineWait.has_value()), "mismatched event-id coroutine should retain wait");

    waitingSession->eventCoroutineWait->eventName = "otherEvent";
    bahamut::map::MapRuntimeResult updateResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* completedSession =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(updateResult.Succeeded(), "mismatched event-id coroutine should process EventUpdate");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xABE), "mismatched event-id coroutine should release retained coroutine");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "mismatched event-id coroutine should not resume");
    BAHAMUT_REQUIRE(ContainsOpcode(updateResult, bahamut::protocol::MapServerOpcode::EndEvent), "mismatched event-id coroutine should end current event");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->eventCoroutineWait.has_value()), "mismatched event-id coroutine should clear wait");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentEventOwner == 0 && completedSession->currentEventName.empty()), "mismatched event-id coroutine should clear current event");
}

TEST_CASE("A completed event coroutine wait is cleared", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xABF;
    luaRuntime.eventCoroutineActorId = 0x100;

    bahamut::map::MapLuaRuntimeStatus resumeStatus;
    resumeStatus.executed = true;
    bahamut::map::MapLuaRuntimeAction endEvent;
    endEvent.kind               = bahamut::map::MapLuaRuntimeActionKind::EndEvent;
    resumeStatus.runtimeActions = { endEvent };
    luaRuntime.eventResumeStatuses.push_back(std::move(resumeStatus));

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "completed event coroutine packets should build");

    bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* waitingSession =
        runtime.Sessions().GetSession(0x100);
    const bool                     retainedWait = waitingSession != nullptr && waitingSession->eventCoroutineWait.has_value() && waitingSession->eventCoroutineWait->coroutineId == 0xABF;
    bahamut::map::MapRuntimeResult updateResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* completedSession =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "completed event coroutine should process EventStart");
    BAHAMUT_REQUIRE(retainedWait, "completed event coroutine should retain wait before update");
    BAHAMUT_REQUIRE(updateResult.Succeeded(), "completed event coroutine should process EventUpdate");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.size() == 1, "completed event coroutine should resume once");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls[0].coroutineId == 0xABF, "completed event coroutine should resume retained id");
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls[0].arguments.size() == 1 && luaRuntime.eventResumeCalls[0].arguments[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && luaRuntime.eventResumeCalls[0].arguments[0].numberValue == 6.0), "completed event coroutine should decode EventUpdate result");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xABF), "completed event coroutine should release retained coroutine on EndEvent");
    BAHAMUT_REQUIRE(ContainsOpcode(updateResult, bahamut::protocol::MapServerOpcode::EndEvent), "completed event coroutine should send EndEvent");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->eventCoroutineWait.has_value()), "completed event coroutine should clear wait");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentEventOwner == 0 && completedSession->currentEventName.empty()), "completed event coroutine should clear current event");
}

// A duty waiter parks in the background slot, so a talk still opens its own
// dialog in the foreground and a signal raised under that dialog is held until
// the reply closes it.
TEST_CASE("A signal is stashed while a foreground dialog is open", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xD02;
    luaRuntime.eventCoroutineActorId = 0x100;

    bahamut::map::MapLuaRuntimeStatus replyStatus;
    replyStatus.executed = true;
    bahamut::map::MapLuaRuntimeAction endEvent;
    endEvent.kind              = bahamut::map::MapLuaRuntimeActionKind::EndEvent;
    replyStatus.runtimeActions = { endEvent };
    luaRuntime.eventResumeStatuses.push_back(std::move(replyStatus));

    bahamut::map::MapLuaRuntimeStatus waiterStatus;
    waiterStatus.executed = true;
    luaRuntime.eventResumeStatuses.push_back(std::move(waiterStatus));

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "dialog stash should keep its session");

    // The duty waiter ended its own event before waiting, so it carries no
    // owner and no later event end may claim it.
    bahamut::map::MapEventCoroutineWait dutyWait;
    dutyWait.coroutineId             = 0xD01;
    dutyWait.actorId                 = 0x100;
    dutyWait.eventOwner              = 0;
    dutyWait.waitKind                = bahamut::map::MapCoroutineWaitKind::Signal;
    dutyWait.signalName              = "minemitesRouted";
    session->backgroundCoroutineWait = dutyWait;

    // A zone NPC owner, so the waiter's survival rests on its own empty owner
    // rather than on the command-actor exemption.
    const std::uint32_t                         talkOwnerActorId = bahamut::map::MakeNpcActorId(23001, 5);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, talkOwnerActorId, talkOwnerActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, talkOwnerActorId, 0x411, 0x511, 0x611, 1, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "dialog stash packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* afterTalk = runtime.Sessions().GetSession(0x100);
    const bool                      talkDispatched =
        luaRuntime.eventHookCalls.size() == 1 &&
        luaRuntime.eventHookCalls[0].eventName == "talkDefault";
    const bool dialogParkedInForeground =
        afterTalk != nullptr && afterTalk->eventCoroutineWait.has_value() &&
        afterTalk->eventCoroutineWait->coroutineId == 0xD02;
    const bool waiterHeldAcrossTalk =
        afterTalk != nullptr && afterTalk->backgroundCoroutineWait.has_value() &&
        afterTalk->backgroundCoroutineWait->coroutineId == 0xD01;

    const bahamut::map::MapRuntimeResult signalResult =
        runtime.ResumeLuaSignal(0x100, "minemitesRouted");
    const bahamut::map::MapSession* afterSignal = runtime.Sessions().GetSession(0x100);
    const bool                      signalStashed =
        afterSignal != nullptr &&
        std::find(
            afterSignal->pendingLuaSignals.begin(),
            afterSignal->pendingLuaSignals.end(),
            "minemitesRouted") != afterSignal->pendingLuaSignals.end();
    const bool waiterNotResumedUnderDialog =
        luaRuntime.eventResumeCalls.empty();

    const bahamut::map::MapRuntimeResult updateResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* afterReply = runtime.Sessions().GetSession(0x100);
    const bool                      waiterResumedAfterReply =
        luaRuntime.eventResumeCalls.size() == 2 &&
        luaRuntime.eventResumeCalls[0].coroutineId == 0xD02 &&
        luaRuntime.eventResumeCalls[1].coroutineId == 0xD01;
    const bool stashDrained =
        afterReply != nullptr && afterReply->pendingLuaSignals.empty();
    // The delivered signal ran the waiter to completion, so its park must go
    // with it or the next signal resumes a finished coroutine.
    const bool completedWaiterParkCleared =
        afterReply != nullptr && !afterReply->backgroundCoroutineWait.has_value();

    BAHAMUT_REQUIRE(startResult.Succeeded(), "the talk under a background park should process");
    BAHAMUT_REQUIRE(talkDispatched, "a talk must dispatch its own onEventStarted while a background waiter is parked");
    BAHAMUT_REQUIRE(dialogParkedInForeground, "the talk's dialog should park in the foreground slot");
    BAHAMUT_REQUIRE(waiterHeldAcrossTalk, "the duty waiter should survive the talk in the background slot");
    BAHAMUT_REQUIRE(signalResult.error == bahamut::map::MapRuntimeError::None, "a signal raised under an open dialog should not fail");
    BAHAMUT_REQUIRE(signalStashed, "a signal raised under an open dialog should be stashed");
    BAHAMUT_REQUIRE(waiterNotResumedUnderDialog, "the waiter must not resume into an open client dialog");
    BAHAMUT_REQUIRE(updateResult.Succeeded(), "the dialog reply should process");
    BAHAMUT_REQUIRE(waiterResumedAfterReply, "closing the dialog should deliver the stashed signal to the waiter");
    BAHAMUT_REQUIRE(stashDrained, "the delivered signal should leave the stash empty");
    BAHAMUT_REQUIRE(completedWaiterParkCleared, "a waiter that completes on its delivered signal should leave no background park");
}

// The client repeats a talk's owner, type and name while that talk's dialog is
// parked in the foreground. The session layer drops the repeat, so the parked
// continuation alone answers the reply, whether it completes or throws.
static void RunRepeatedTalkStartUnderForegroundPark(bool continuationThrows)
{
    constexpr std::uint64_t kParkedCoroutineId = 0xD41;
    constexpr std::uint64_t kRepeatCoroutineId = 0xD42;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = kParkedCoroutineId;
    luaRuntime.eventCoroutineActorId = 0x100;

    bahamut::map::MapLuaRuntimeStatus replyStatus;
    if (continuationThrows)
    {
        replyStatus.error   = bahamut::map::MapLuaRuntimeError::HookFailed;
        replyStatus.message = "fixture parked continuation failed";
    }
    else
    {
        replyStatus.executed = true;
        bahamut::map::MapLuaRuntimeAction endEvent;
        endEvent.kind              = bahamut::map::MapLuaRuntimeActionKind::EndEvent;
        replyStatus.runtimeActions = { endEvent };
    }
    luaRuntime.eventResumeStatuses.push_back(std::move(replyStatus));

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::uint32_t                         talkOwnerActorId = bahamut::map::MakeNpcActorId(23001, 5);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, talkOwnerActorId, talkOwnerActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, talkOwnerActorId, 0x411, 0x511, 0x611, 1, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "repeated talk packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* afterTalk = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((startResult.Succeeded() && afterTalk != nullptr && afterTalk->eventCoroutineWait.has_value() && afterTalk->eventCoroutineWait->coroutineId == kParkedCoroutineId), "the first talk should park its dialog in the foreground slot");

    // An admitted repeat would dispatch a fresh hook and park this coroutine.
    luaRuntime.eventCoroutineId = kRepeatCoroutineId;
    const bahamut::map::MapRuntimeResult repeatResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* afterRepeat = runtime.Sessions().GetSession(0x100);
    const bool                      parkKept =
        afterRepeat != nullptr && afterRepeat->eventCoroutineWait.has_value() &&
        afterRepeat->eventCoroutineWait->coroutineId == kParkedCoroutineId &&
        afterRepeat->eventCoroutineWait->eventOwner == talkOwnerActorId &&
        afterRepeat->eventCoroutineWait->eventType == 1 &&
        afterRepeat->eventCoroutineWait->eventName == "talkDefault";
    const bool talkUnchanged =
        afterRepeat != nullptr && afterRepeat->currentEventOwner == talkOwnerActorId &&
        afterRepeat->currentEventType == 1 && afterRepeat->currentEventName == "talkDefault";
    const bool repeatNotDispatched = luaRuntime.eventHookCalls.size() == 1;
    const bool nothingReleasedByRepeat =
        luaRuntime.releasedCoroutines.empty() && luaRuntime.eventResumeCalls.empty();

    const bahamut::map::MapRuntimeResult updateResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* afterReply = runtime.Sessions().GetSession(0x100);
    const bool                      resumedOnlyParked =
        luaRuntime.eventResumeCalls.size() == 1 &&
        luaRuntime.eventResumeCalls[0].coroutineId == kParkedCoroutineId;
    const bool parkedReleasedOnce =
        luaRuntime.releasedCoroutines.size() == 1 &&
        luaRuntime.releasedCoroutines[0] == kParkedCoroutineId;
    const bool slotEmpty =
        afterReply != nullptr && !afterReply->eventCoroutineWait.has_value();

    BAHAMUT_REQUIRE(repeatResult.Succeeded(), "a repeated talk under its own park should process");
    BAHAMUT_REQUIRE(!ContainsOpcode(repeatResult, bahamut::protocol::MapServerOpcode::EndEvent), "a dropped repeated talk must not end the parked dialog");
    BAHAMUT_REQUIRE(repeatResult.clientSends.empty(), "a dropped repeated talk should send nothing");
    BAHAMUT_REQUIRE(repeatNotDispatched, "a repeated talk under its own park must not dispatch a fresh hook");
    BAHAMUT_REQUIRE(nothingReleasedByRepeat, "a repeated talk must neither release nor resume the parked coroutine");
    BAHAMUT_REQUIRE(parkKept, "the parked dialog should keep its coroutine and identity across the repeat");
    BAHAMUT_REQUIRE(talkUnchanged, "the talk should remain the current event across the repeat");
    BAHAMUT_REQUIRE(resumedOnlyParked, "the reply should resume only the parked continuation");
    BAHAMUT_REQUIRE(parkedReleasedOnce, "the parked continuation should be released exactly once");
    BAHAMUT_REQUIRE(slotEmpty, "the parked continuation should leave the foreground slot empty");

    if (continuationThrows)
    {
        BAHAMUT_REQUIRE((!updateResult.Succeeded() && updateResult.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "a throwing parked continuation should report Lua failure");
        BAHAMUT_REQUIRE(ContainsOpcode(updateResult, bahamut::protocol::MapServerOpcode::EndEvent), "a throwing parked continuation should send EndEvent");
        BAHAMUT_REQUIRE((afterReply->currentEventOwner == 0 && afterReply->currentEventName.empty()), "a throwing parked continuation should clear the current event");
        return;
    }

    BAHAMUT_REQUIRE(updateResult.Succeeded(), "the parked continuation's reply should process");
    BAHAMUT_REQUIRE(ContainsOpcode(updateResult, bahamut::protocol::MapServerOpcode::EndEvent), "the completed parked continuation should send EndEvent");
    BAHAMUT_REQUIRE((afterReply->currentEventOwner == 0 && afterReply->currentEventName.empty()), "the completed parked continuation should clear the current event");
}

TEST_CASE("A repeated talk start keeps the park for a completed continuation", "[map][map-runtime-event]")
{
    RunRepeatedTalkStartUnderForegroundPark(false);
}

TEST_CASE("A repeated talk start keeps the park for a throwing continuation", "[map][map-runtime-event]")
{
    RunRepeatedTalkStartUnderForegroundPark(true);
}

// Ending a client event claims only the background waiter that parked inside
// that same event. A waiter with no owner belongs to a duty and keeps waiting,
// and so does one whose event name or command-actor owner differs.
TEST_CASE("Event end clears only the same-event background park", "[map][map-runtime-event]")
{
    // The owner is a zone NPC: a command static actor is exempt from the
    // same-event rule and would preserve the park either way.
    const std::uint32_t eventOwnerActorId = bahamut::map::MakeNpcActorId(23001, 6);
    const auto          runCase           = [eventOwnerActorId](
                                                std::uint32_t    parkOwner,
                                                std::uint8_t     parkEventType,
                                                std::string_view parkEventName,
                                                bool             expectCleared)
    {
        PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
        auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, eventOwnerActorId, eventOwnerActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "background park ownership packets should build");

        const bahamut::map::MapRuntimeResult startResult =
            ProcessClientPacket(runtime, *eventStart);
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE((startResult.Succeeded() && session != nullptr), "background park ownership should open its event");

        bahamut::map::MapEventCoroutineWait timeWait;
        timeWait.coroutineId             = 0xD11;
        timeWait.actorId                 = 0x100;
        timeWait.eventOwner              = parkOwner;
        timeWait.eventType               = parkEventType;
        timeWait.eventName               = std::string(parkEventName);
        timeWait.waitKind                = bahamut::map::MapCoroutineWaitKind::Time;
        timeWait.waitSeconds             = 5.0;
        session->backgroundCoroutineWait = timeWait;

        const bahamut::map::EventRuntimeResult endResult =
            runtime.EndCurrentEvent(0x100);
        const bahamut::map::MapSession* afterEnd = runtime.Sessions().GetSession(0x100);
        const bool                      cleared =
            afterEnd != nullptr && !afterEnd->backgroundCoroutineWait.has_value();
        const bool released =
            luaRuntime.releasedCoroutines.size() == 1 &&
            luaRuntime.releasedCoroutines[0] == 0xD11;

        bool sentEndEvent = false;
        for (const bahamut::protocol::SubPacket& packet : endResult.clientSends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent))
            {
                sentEndEvent = true;
            }
        }

        BAHAMUT_REQUIRE(endResult.Succeeded(), "background park ownership should process the event end");
        BAHAMUT_REQUIRE(sentEndEvent, "background park ownership should end the current event");
        BAHAMUT_REQUIRE(cleared == expectCleared, (expectCleared ? "an event end should clear a background park that names the ending event" : "an event end should keep a background park that names another event"));
        BAHAMUT_REQUIRE(released == expectCleared, (expectCleared ? "the claimed background park's coroutine should be released" : "a kept background park's coroutine must not be released"));
    };

    // A command static actor's park is exempt even when it names the very
    // event that ends, so the exemption is driven on its own.
    const auto runCommandOwnerCase = []()
    {
        PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
        auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE(session != nullptr, "command owner park should keep its session");

        const std::uint32_t commandOwner =
            bahamut::map::kStaticActorIdBase | 0x00005209U;
        session->currentEventOwner = commandOwner;
        session->currentEventType  = 2;
        session->currentEventName  = "commandForced";

        bahamut::map::MapEventCoroutineWait commandWait;
        commandWait.coroutineId          = 0xD12;
        commandWait.actorId              = 0x100;
        commandWait.eventOwner           = commandOwner;
        commandWait.eventType            = 2;
        commandWait.eventName            = "commandForced";
        commandWait.waitKind             = bahamut::map::MapCoroutineWaitKind::Time;
        commandWait.waitSeconds          = 5.0;
        session->backgroundCoroutineWait = commandWait;

        const bahamut::map::EventRuntimeResult endResult =
            runtime.EndCurrentEvent(0x100);

        BAHAMUT_REQUIRE(endResult.Succeeded(), "the command actor's event should end");
        BAHAMUT_REQUIRE(session->backgroundCoroutineWait.has_value(), "an event end must keep a background park owned by a command static actor");
        BAHAMUT_REQUIRE(luaRuntime.releasedCoroutines.empty(), "a kept command-actor park's coroutine must not be released");
    };

    runCase(eventOwnerActorId, 1, "talkDefault", true);
    runCase(0, 0, "", false);
    runCase(eventOwnerActorId, 1, "noticeEvent", false);
    runCommandOwnerCase();
}

TEST_CASE("Craft event end clears the time park", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateActive;
    PrimedMapRuntime<FakeMapLuaRuntime> primed(std::move(character));
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "craft event end should keep its session");

    const std::uint32_t craftOwner =
        bahamut::map::kStaticActorIdBase | 22001U;
    session->currentEventOwner = craftOwner;
    session->currentEventType  = 2;
    session->currentEventName  = "craftTime";

    bahamut::map::MapEventCoroutineWait craftWait;
    craftWait.coroutineId            = 0xD31;
    craftWait.actorId                = 0x100;
    craftWait.eventOwner             = craftOwner;
    craftWait.eventType              = 2;
    craftWait.eventName              = "craftTime";
    craftWait.waitKind               = bahamut::map::MapCoroutineWaitKind::Time;
    craftWait.waitSeconds            = 3.0;
    session->backgroundCoroutineWait = craftWait;

    const bahamut::map::EventRuntimeResult endResult =
        runtime.EndCurrentEvent(0x100);
    const bahamut::map::MapSession* afterEnd = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(endResult.Succeeded(), "craft event end should process successfully");
    BAHAMUT_REQUIRE((afterEnd != nullptr && !afterEnd->backgroundCoroutineWait.has_value() && afterEnd->currentEventOwner == 0 && afterEnd->currentEventName.empty()), "craft event end should clear its time park and event state");
    BAHAMUT_REQUIRE((afterEnd->character.has_value() && afterEnd->character->actorState == bahamut::protocol::map::kSetActorStatePassive), "craft event end should reset the player state");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xD31), "craft event end should release its parked coroutine");
    BAHAMUT_REQUIRE(ContainsOpcode(endResult, bahamut::protocol::MapServerOpcode::EndEvent), "craft event end should send EndEvent");
    BAHAMUT_REQUIRE(ContainsOpcode(endResult, bahamut::protocol::MapServerOpcode::SetMusic), "craft event end should restore the zone music");
}

TEST_CASE("A craft failure after a time repark cleans up", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateActive;
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveQuestTransitionVarSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    bahamut::map::MapLuaRuntimeAction rejectedTransition;
    rejectedTransition.kind                = bahamut::map::MapLuaRuntimeActionKind::QuestTransition;
    rejectedTransition.actorId             = questActorId;
    rejectedTransition.transitionMilestone = "craft:reparked";
    rejectedTransition.transitionCause     = "eventFinish";
    rejectedTransition.transitionProgFrom  = 0;
    rejectedTransition.transitionProgTo    = 1;
    rejectedTransition.transitionHasProg   = true;

    bahamut::map::MapLuaRuntimeStatus reparked;
    reparked.executed                  = true;
    reparked.eventCoroutineId          = 0xD32;
    reparked.eventCoroutineActorId     = 0x100;
    reparked.eventCoroutineWaitKind    = bahamut::map::MapCoroutineWaitKind::Time;
    reparked.eventCoroutineWaitSeconds = 3.0;
    reparked.runtimeActions            = { rejectedTransition };
    SECTION("a rejected action ends the craft event")
    {
    }
    SECTION("a Lua exception ends the craft event")
    {
        reparked.error            = bahamut::map::MapLuaRuntimeError::HookFailed;
        reparked.eventCoroutineId = 0;
        reparked.message          = "craft resume failure";
        reparked.runtimeActions.clear();
    }
    luaRuntime.eventResumeStatuses.push_back(std::move(reparked));

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "craft failure cleanup should keep its session");

    const std::uint32_t craftOwner =
        bahamut::map::kStaticActorIdBase | 22001U;
    session->currentEventOwner = craftOwner;
    session->currentEventType  = 2;
    session->currentEventName  = "craftTime";

    bahamut::map::MapEventCoroutineWait craftWait;
    craftWait.coroutineId            = 0xD32;
    craftWait.actorId                = 0x100;
    craftWait.eventOwner             = craftOwner;
    craftWait.eventType              = 2;
    craftWait.eventName              = "craftTime";
    craftWait.waitKind               = bahamut::map::MapCoroutineWaitKind::Time;
    craftWait.waitSeconds            = 3.0;
    session->backgroundCoroutineWait = craftWait;

    const bahamut::map::MapRuntimeResult result =
        runtime.ResumeLuaTime(0x100, 3.0);
    const bahamut::map::MapSession* afterFailure = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((!result.Succeeded() && result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "a failed craft resume action should report Lua failure");
    BAHAMUT_REQUIRE((afterFailure != nullptr && !afterFailure->backgroundCoroutineWait.has_value() && afterFailure->currentEventOwner == 0), "a failed craft resume action should clear its reparked time wait");
    BAHAMUT_REQUIRE((afterFailure->character.has_value() && afterFailure->character->actorState == bahamut::protocol::map::kSetActorStatePassive), "a failed craft resume action should reset the player state");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xD32), "a failed craft resume action should release its coroutine");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 1, "a failed craft resume action should end the craft event once");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetMusic) == 1, "a failed craft resume action should restore the zone music");
}

TEST_CASE("A fresh event releases the craft time park", "[map][map-runtime-event]")
{
    for (const std::uint8_t eventType : { std::uint8_t{ 1 }, std::uint8_t{ 51 } })
    {
        const bool                  queuedTalk = eventType == 51;
        bahamut::map::CharacterCore character  = MakeCharacter();
        character.actorState                   = bahamut::protocol::map::kSetActorStateActive;
        PrimedMapRuntime<FakeMapLuaRuntime> primed(std::move(character));
        auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE(session != nullptr, "fresh event craft cleanup should keep its session");

        const std::uint32_t craftOwner =
            bahamut::map::kStaticActorIdBase | 22001U;
        session->currentEventOwner = craftOwner;
        session->currentEventType  = 2;
        session->currentEventName  = "craftTime";

        bahamut::map::MapEventCoroutineWait craftWait;
        craftWait.coroutineId            = 0xD33;
        craftWait.actorId                = 0x100;
        craftWait.eventOwner             = craftOwner;
        craftWait.eventType              = 2;
        craftWait.eventName              = "craftTime";
        craftWait.waitKind               = bahamut::map::MapCoroutineWaitKind::Time;
        craftWait.waitSeconds            = 3.0;
        session->backgroundCoroutineWait = craftWait;

        const std::uint32_t freshOwner = bahamut::map::MakeNpcActorId(23001, 8);
        const auto          eventStart = BuildEventStartPacket(
            0x100,
            freshOwner,
            freshOwner,
            0x410,
            0x510,
            eventType,
            "freshNPCevent",
            { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "fresh event craft cleanup packet should build");

        const bahamut::map::MapRuntimeResult result =
            ProcessClientPacket(runtime, *eventStart);
        const bahamut::map::MapSession* afterStart = runtime.Sessions().GetSession(0x100);

        BAHAMUT_REQUIRE(result.Succeeded(), "fresh event should replace the craft time park");
        BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xD33), "fresh event should release the stale craft coroutine");
        BAHAMUT_REQUIRE((afterStart != nullptr && !afterStart->backgroundCoroutineWait.has_value() && !afterStart->eventCoroutineWait.has_value() && afterStart->currentEventOwner == (queuedTalk ? 0 : freshOwner) && afterStart->currentEventName == (queuedTalk ? "" : "freshNPCevent")), "fresh event should retain its admitted event state");
        BAHAMUT_REQUIRE((afterStart->character.has_value() && afterStart->character->actorState == bahamut::protocol::map::kSetActorStatePassive), "fresh event should reset the craft player state");
        BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetMusic) == 1, "fresh event should restore the zone music once");
        BAHAMUT_REQUIRE(luaRuntime.eventHookCalls.size() == (queuedTalk ? 0U : 1U), "queued talk should be admitted before dispatching its hook");

        runtime.TickEventCoroutines(1000);
        runtime.TickEventCoroutines(5000);
        BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "fresh event should not resume the stale craft coroutine");

        if (queuedTalk)
        {
            const auto talk = BuildEventStartPacket(
                0x100, freshOwner, freshOwner, 0x410, 0x510, 1, "freshNPCevent", { 0x0F });
            BAHAMUT_REQUIRE(talk.has_value(), "admitted talk callback should build");
            BAHAMUT_REQUIRE(ProcessClientPacket(runtime, *talk).Succeeded(), "admitted talk callback should start after craft cleanup");
        }
        BAHAMUT_REQUIRE((luaRuntime.eventHookCalls.size() == 1 && luaRuntime.eventHookCalls[0].eventOwner == freshOwner && luaRuntime.eventHookCalls[0].eventName == "freshNPCevent"), "fresh talk should dispatch its own hook");
    }
}

TEST_CASE("A stray talk order under a notice wait is removed", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    const std::uint32_t noticeOwner = bahamut::map::MakeNpcActorId(23001, 7);
    const std::uint32_t talkOwner   = bahamut::map::MakeNpcActorId(23001, 8);

    bahamut::map::MapEventCoroutineWait noticeWait;
    noticeWait.coroutineId        = 0xD34;
    noticeWait.actorId            = 0x100;
    noticeWait.eventOwner         = noticeOwner;
    noticeWait.eventType          = 5;
    noticeWait.eventName          = "noticeEvent";
    noticeWait.waitKind           = bahamut::map::MapCoroutineWaitKind::Event;
    noticeWait.expectedEventStart = bahamut::map::MapEventCoroutineWait::EventStart{ noticeOwner, 5, "noticeEvent" };
    session->eventCoroutineWait   = noticeWait;

    const auto order = BuildEventStartPacket(0x100, 0x100, talkOwner, 0x410, 0x510, 51, "talkDefault", { 0x0F });
    REQUIRE(order.has_value());
    const auto result = ProcessClientPacket(runtime, *order);

    REQUIRE(result.Succeeded());
    REQUIRE(result.clientSends.size() == 1);
    CHECK(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::EndEvent));
    CHECK(result.clientSends[0].payload[4] == 3);
    CHECK(result.clientSends[0].payload[8] == 51);
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE((session != nullptr && session->eventCoroutineWait.has_value()));
    CHECK(session->eventCoroutineWait->coroutineId == 0xD34);
    CHECK(session->currentEventOwner == 0);
    CHECK(luaRuntime.eventHookCalls.empty());
}

TEST_CASE("A queued emote is admitted before its hook", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    const std::uint32_t owner  = bahamut::map::MakeNpcActorId(23001, 8);
    const auto          queued = BuildEventStartPacket(0x100, 0x100, owner, 0x410, 0x510, 53, "emoteDefault1", { 0x0F });
    const auto          emote  = BuildEventStartPacket(0x100, 0x100, owner, 0x410, 0x510, 3, "emoteDefault1", { 0x0F });
    REQUIRE(queued.has_value());
    REQUIRE(emote.has_value());

    const auto admitted = ProcessClientPacket(runtime, *queued);
    REQUIRE(admitted.Succeeded());
    REQUIRE(admitted.clientSends.size() == 1);
    const auto& admission = admitted.clientSends[0];
    CHECK(HasOpcode(admission, bahamut::protocol::MapServerOpcode::EndEvent));
    CHECK(ReadUInt32At(admission.payload, 0) == 0x100);
    CHECK(admission.payload[4] == 2);
    CHECK(admission.payload[8] == 53);
    CHECK(PayloadMatchesString(admission, 9, "emoteDefault1"));
    CHECK(luaRuntime.eventHookCalls.empty());

    REQUIRE(ProcessClientPacket(runtime, *emote).Succeeded());
    REQUIRE(luaRuntime.eventHookCalls.size() == 1);
    CHECK(luaRuntime.eventHookCalls[0].eventOwner == owner);
    CHECK(luaRuntime.eventHookCalls[0].eventName == "emoteDefault1");
}

TEST_CASE("A rejected synthesis clears the prior craft time park", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateActive;
    PrimedMapRuntime<FakeMapLuaRuntime> primed(std::move(character));
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "rejected synthesis craft cleanup should keep its session");

    const std::uint32_t priorCraftOwner =
        bahamut::map::kStaticActorIdBase | 22012U;
    session->currentEventOwner = priorCraftOwner;
    session->currentEventType  = 2;
    session->currentEventName  = "craftTime";

    bahamut::map::MapEventCoroutineWait craftWait;
    craftWait.coroutineId            = 0xD34;
    craftWait.actorId                = 0x100;
    craftWait.eventOwner             = priorCraftOwner;
    craftWait.eventType              = 2;
    craftWait.eventName              = "craftTime";
    craftWait.waitKind               = bahamut::map::MapCoroutineWaitKind::Time;
    craftWait.waitSeconds            = 3.0;
    session->backgroundCoroutineWait = craftWait;

    const std::uint32_t synthesizeOwner =
        bahamut::map::kStaticActorIdBase | 22001U;
    const auto eventStart = BuildEventStartPacket(
        0x100,
        0x100,
        synthesizeOwner,
        0x410,
        0x510,
        2,
        "synthesisStart",
        { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "rejected synthesis craft cleanup packet should build");

    const bahamut::map::MapRuntimeResult result =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* afterStart = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "rejected synthesis should end its event cleanly");
    BAHAMUT_REQUIRE(luaRuntime.eventHookCalls.empty(), "rejected synthesis should not dispatch the Lua event hook");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xD34), "rejected synthesis should release the prior craft coroutine");
    BAHAMUT_REQUIRE((afterStart != nullptr && !afterStart->backgroundCoroutineWait.has_value() && afterStart->currentEventOwner == 0), "rejected synthesis should clear the prior craft time park");
    BAHAMUT_REQUIRE((afterStart->character.has_value() && afterStart->character->actorState == bahamut::protocol::map::kSetActorStatePassive), "rejected synthesis should reset the player state");
    BAHAMUT_REQUIRE((CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetActorState) == 1 && CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetMusic) == 1), "rejected synthesis should reset modal state and music once");
    BAHAMUT_REQUIRE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::EndEvent), "rejected synthesis should send EndEvent");
}

// One background waiter per session, and the waiter already parked wins: a
// fresh hook that parks a second signal wait is refused instead of displacing
// the duty waiter and leaking it.
TEST_CASE("A second background park is refused while a waiter holds the slot", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId         = 0xD22;
    luaRuntime.eventCoroutineActorId    = 0x100;
    luaRuntime.eventCoroutineWaitKind   = bahamut::map::MapCoroutineWaitKind::Signal;
    luaRuntime.eventCoroutineSignalName = "talkWaitSignal";

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the refused park should keep its session");

    bahamut::map::MapEventCoroutineWait dutyWait;
    dutyWait.coroutineId             = 0xD21;
    dutyWait.actorId                 = 0x100;
    dutyWait.eventOwner              = 0;
    dutyWait.waitKind                = bahamut::map::MapCoroutineWaitKind::Signal;
    dutyWait.signalName              = "minemitesRouted";
    session->backgroundCoroutineWait = dutyWait;

    const std::uint32_t                         talkOwnerActorId = bahamut::map::MakeNpcActorId(23001, 7);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, talkOwnerActorId, talkOwnerActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "the refused park packet should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* afterTalk = runtime.Sessions().GetSession(0x100);
    const bool                      waiterKept =
        afterTalk != nullptr && afterTalk->backgroundCoroutineWait.has_value() &&
        afterTalk->backgroundCoroutineWait->coroutineId == 0xD21 &&
        afterTalk->backgroundCoroutineWait->signalName == "minemitesRouted";
    const bool refusedCoroutineReleased =
        std::find(
            luaRuntime.releasedCoroutines.begin(),
            luaRuntime.releasedCoroutines.end(),
            0xD22) != luaRuntime.releasedCoroutines.end();
    const bool waiterCoroutineKept =
        std::find(
            luaRuntime.releasedCoroutines.begin(),
            luaRuntime.releasedCoroutines.end(),
            0xD21) == luaRuntime.releasedCoroutines.end();

    bool refusedEventEnded = false;
    for (const bahamut::protocol::SubPacket& packet : startResult.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent))
        {
            refusedEventEnded = true;
        }
    }
    const std::vector<bahamut::protocol::SubPacket> queued =
        runtime.DrainPendingSessionSends(0x100);
    for (const bahamut::protocol::SubPacket& packet : queued)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent))
        {
            refusedEventEnded = true;
        }
    }

    BAHAMUT_REQUIRE(startResult.Succeeded(), "the talk that cannot park should still process");
    BAHAMUT_REQUIRE(waiterKept, "the parked duty waiter must keep the background slot");
    BAHAMUT_REQUIRE(refusedCoroutineReleased, "the refused coroutine should be released rather than leaked");
    BAHAMUT_REQUIRE(waiterCoroutineKept, "the kept waiter's coroutine must not be released");
    BAHAMUT_REQUIRE(refusedEventEnded, "the refused coroutine's client event should be ended");
    BAHAMUT_REQUIRE((afterTalk != nullptr && afterTalk->currentEventOwner == 0), "the refused talk should leave no open event");
}

// A command pacing itself with wait(...) during a duty parks beside the duty's
// signal waiter instead of being refused, and both resume in turn.
TEST_CASE("A time wait parks beside a signal waiter", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId          = 0xD22;
    luaRuntime.eventCoroutineActorId     = 0x100;
    luaRuntime.eventCoroutineWaitKind    = bahamut::map::MapCoroutineWaitKind::Time;
    luaRuntime.eventCoroutineWaitSeconds = 2.0;
    for (int resume = 0; resume < 2; ++resume)
    {
        bahamut::map::MapLuaRuntimeStatus completed;
        completed.executed = true;
        luaRuntime.eventResumeStatuses.push_back(completed);
    }

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should survive both parks");

    bahamut::map::MapEventCoroutineWait dutyWait;
    dutyWait.coroutineId              = 0xD21;
    dutyWait.actorId                  = 0x100;
    dutyWait.waitKind                 = bahamut::map::MapCoroutineWaitKind::Signal;
    dutyWait.signalName               = "minemitesRouted";
    session->backgroundCoroutineWait  = dutyWait;
    session->backgroundCoroutineScope = session->ipcScope;

    const std::uint32_t                         talkOwnerActorId = bahamut::map::MakeNpcActorId(23001, 7);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, talkOwnerActorId, talkOwnerActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "the time-wait packet should build");

    const bahamut::map::MapRuntimeResult startResult = ProcessClientPacket(runtime, *eventStart);
    const auto                           released    = [&luaRuntime](const std::uint64_t coroutineId)
    {
        return std::find(luaRuntime.releasedCoroutines.begin(), luaRuntime.releasedCoroutines.end(), coroutineId) !=
               luaRuntime.releasedCoroutines.end();
    };
    BAHAMUT_REQUIRE(startResult.Succeeded(), "the talk that parks a time wait should process");
    BAHAMUT_REQUIRE(!released(0xD22), "the time wait must not be released as a refused park");
    BAHAMUT_REQUIRE(!released(0xD21), "the signal waiter must keep its coroutine");
    BAHAMUT_REQUIRE((session->currentEventOwner == talkOwnerActorId), "the time wait's event should stay open");

    // The tick stamps the park and holds it for its requested two seconds.
    runtime.TickEventCoroutines(1000);
    runtime.TickEventCoroutines(2900);
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "the time wait must not resume before its delay elapses");
    static_cast<void>(runtime.ResumeLuaTime(0x100, 1.0));
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "a short elapsed time must not resume the time wait");
    runtime.TickEventCoroutines(3000);
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.size() == 1, "the tick should resume the time wait once");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls[0].coroutineId == 0xD22, "the tick should resume the time wait coroutine");
    runtime.TickEventCoroutines(5000);
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.size() == 1, "a finished time wait must not resume again");
    BAHAMUT_REQUIRE((session->backgroundCoroutineWait.has_value() && session->backgroundCoroutineWait->coroutineId == 0xD21), "the signal waiter should stay parked after the time wait ends");

    // The signal waiter resumes once the talk event is gone.
    BAHAMUT_REQUIRE(runtime.EndCurrentEvent(0x100).Succeeded(), "the talk should end");
    static_cast<void>(runtime.ResumeLuaSignal(0x100, "minemitesRouted"));
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.size() == 2, "the signal should resume the duty waiter");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls[1].coroutineId == 0xD21, "the signal should resume the duty waiter's coroutine");
    BAHAMUT_REQUIRE(!session->backgroundCoroutineWait.has_value(), "the finished duty waiter should leave no park");
}

namespace
{

bahamut::map::MapEventCoroutineWait MakeTestWait(
    const std::uint64_t                      coroutineId,
    const bahamut::map::MapCoroutineWaitKind kind,
    const std::uint32_t                      eventOwner,
    std::string                              eventName)
{
    bahamut::map::MapEventCoroutineWait wait;
    wait.coroutineId = coroutineId;
    wait.actorId     = 0x100;
    wait.eventOwner  = eventOwner;
    wait.eventType   = 2;
    wait.eventName   = std::move(eventName);
    wait.waitKind    = kind;
    return wait;
}

} // namespace

// A timer parked beside the duty waiter resumes into its own event, not the
// duty event, once the command client event is gone.
TEST_CASE("A timed resume addresses its own event", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    const std::uint32_t commandOwner         = bahamut::map::kStaticActorIdBase | 22001U;
    const std::uint32_t dutyOwner            = bahamut::map::MakeNpcActorId(23001, 9);
    session->backgroundCoroutineWait         = MakeTestWait(0xD41, bahamut::map::MapCoroutineWaitKind::Signal, dutyOwner, "dutyNotice");
    session->backgroundCoroutineScope        = session->ipcScope;
    session->timedCoroutineWait              = MakeTestWait(0xD42, bahamut::map::MapCoroutineWaitKind::Time, commandOwner, "commandTimer");
    session->timedCoroutineWait->waitSeconds = 1.0;
    session->timedCoroutineScope             = session->ipcScope;

    bahamut::map::MapLuaRuntimeAction call;
    call.kind              = bahamut::map::MapLuaRuntimeActionKind::RunEventFunction;
    call.eventFunctionName = "playScene";
    bahamut::map::MapLuaRuntimeStatus completed;
    completed.executed       = true;
    completed.runtimeActions = { call };
    luaRuntime.eventResumeStatuses.push_back(completed);

    const bahamut::map::MapRuntimeResult result = runtime.ResumeLuaTime(0x100, 1.0);
    // A direct resume dispatches no packet-processor events, so only the error is meaningful.
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::None, "the timer resume should succeed");
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls.size() == 1 && luaRuntime.eventResumeCalls[0].coroutineId == 0xD42), "the timer coroutine should resume");
    bool addressed = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction))
        {
            addressed = ReadUInt32At(packet.payload, 0x04) == commandOwner && PayloadMatchesString(packet, 0x09, "commandTimer");
        }
    }
    BAHAMUT_REQUIRE(addressed, "the widget call must address the timer own event");
}

namespace
{

bool WasReleased(const FakeMapLuaRuntime& luaRuntime, const std::uint64_t coroutineId)
{
    return std::find(luaRuntime.releasedCoroutines.begin(), luaRuntime.releasedCoroutines.end(), coroutineId) !=
           luaRuntime.releasedCoroutines.end();
}

// The timer belongs to a mining command; crafting commands are refused a park
// beside a signal waiter, so they would not exercise the parked-timer paths.
constexpr std::uint32_t kMiningCommandOwner = bahamut::map::kStaticActorIdBase | 22002U;

void ParkDutyAndTimer(bahamut::map::MapSession& session, const std::uint64_t dutyId, const std::uint64_t timerId)
{
    session.backgroundCoroutineWait             = MakeTestWait(dutyId, bahamut::map::MapCoroutineWaitKind::Signal, bahamut::map::MakeNpcActorId(23001, 9), "dutyNotice");
    session.backgroundCoroutineWait->signalName = "dutySignal";
    session.backgroundCoroutineScope            = session.ipcScope;
    session.timedCoroutineWait                  = MakeTestWait(timerId, bahamut::map::MapCoroutineWaitKind::Time, kMiningCommandOwner, "commandTimer");
    session.timedCoroutineWait->waitSeconds     = 1.0;
    session.timedCoroutineScope                 = session.ipcScope;
}

} // namespace

// A script reload cancels a parked timer's coroutine, so its next resume
// fails. The failure clears the timed slot; the duty waiter stays parked.
TEST_CASE("A failed timed resume clears the timed slot", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    ParkDutyAndTimer(*session, 0xD71, 0xD72);

    bahamut::map::MapLuaRuntimeStatus cancelled;
    cancelled.error   = bahamut::map::MapLuaRuntimeError::HookFailed;
    cancelled.message = "coroutine was cancelled by a script reload";
    luaRuntime.eventResumeStatuses.push_back(cancelled);

    const bahamut::map::MapRuntimeResult result = runtime.ResumeLuaTime(0x100, 1.0);
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "the cancelled timer resume should fail");
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls.size() == 1 && luaRuntime.eventResumeCalls[0].coroutineId == 0xD72), "the timer coroutine should be the one resumed");
    const bahamut::map::MapSession* after = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(after != nullptr, "the session should survive the failed resume");
    BAHAMUT_REQUIRE(!after->timedCoroutineWait.has_value(), "the failed timer must leave the timed slot");
    BAHAMUT_REQUIRE((after->backgroundCoroutineWait.has_value() && after->backgroundCoroutineWait->coroutineId == 0xD71), "the duty waiter must stay parked");
}

// A direct replacement of a session that keeps its duty waiter still frees the
// command timer, and the waiter resumes under the replacement's own scope.
TEST_CASE("Replacement releases a timed wait and keeps the duty waiter", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    bahamut::ipc::PeerNonce nonce{};
    nonce[0] = 1;
    const bahamut::ipc::IpcScope oldScope{ bahamut::ipc::MessageScope::Session, 0x100, 77, 1, nonce };
    const bahamut::ipc::IpcScope currentScope{ bahamut::ipc::MessageScope::Session, 0x100, 77, 2, nonce };
    session->worldRegistrationGeneration = 77;
    session->ipcScope                    = oldScope;
    ParkDutyAndTimer(*session, 0xD61, 0xD62);
    // The replacement recomputes its retain decision from the content areas,
    // so an owner with a departed run is what keeps the duty waiter.
    bahamut::map::MapContentAreaState area;
    area.guildleveId           = 1;
    area.guildleveOwnerRemoved = true;
    area.participants.emplace_back();
    session->contentAreas.push_back(std::move(area));

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true, 0, 77 }, currentScope));
    BAHAMUT_REQUIRE(WasReleased(luaRuntime, 0xD62), "the replaced session timer must be released");
    BAHAMUT_REQUIRE(!WasReleased(luaRuntime, 0xD61), "the duty waiter must stay live");

    bahamut::map::MapLuaRuntimeStatus completed;
    completed.executed = true;
    luaRuntime.eventResumeStatuses.push_back(completed);
    static_cast<void>(runtime.ResumeLuaSignal(0x100, "dutySignal"));
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls.size() == 1 && luaRuntime.eventResumeCalls[0].coroutineId == 0xD61), "the retained duty waiter must resume under the replacement scope");
}

// A participant with no signal waiter parks a command timer in the background
// slot; replacement and suspension release it like the timed slot.
TEST_CASE("Replacement releases the background command timer", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    session->backgroundCoroutineWait              = MakeTestWait(0xD69, bahamut::map::MapCoroutineWaitKind::Time, kMiningCommandOwner, "commandTimer");
    session->backgroundCoroutineWait->waitSeconds = 1.0;
    session->backgroundCoroutineScope             = session->ipcScope;
    bahamut::map::MapContentAreaState area;
    area.guildleveId           = 1;
    area.guildleveOwnerRemoved = true;
    area.participants.emplace_back();
    session->contentAreas.push_back(std::move(area));

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));
    const bahamut::map::MapSession* replaced = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(replaced != nullptr, "the replacement should exist");
    BAHAMUT_REQUIRE(WasReleased(luaRuntime, 0xD69), "the background command timer must be released");
    BAHAMUT_REQUIRE(!replaced->backgroundCoroutineWait.has_value(), "the replacement must not inherit the timer");
}

TEST_CASE("Suspension releases the background command timer", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    session->backgroundCoroutineWait              = MakeTestWait(0xD6A, bahamut::map::MapCoroutineWaitKind::Time, kMiningCommandOwner, "commandTimer");
    session->backgroundCoroutineWait->waitSeconds = 1.0;
    session->backgroundCoroutineScope             = session->ipcScope;
    bahamut::map::MapContentAreaState area;
    area.guildleveId           = 1;
    area.guildleveOwnerRemoved = true;
    area.participants.emplace_back();
    session->contentAreas.push_back(std::move(area));

    static_cast<void>(runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }));
    const bahamut::map::MapSession* suspended = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((suspended != nullptr && suspended->guildleveSessionSuspended), "an owner with a departed run should suspend");
    BAHAMUT_REQUIRE(!suspended->backgroundCoroutineWait.has_value(), "the suspended session must hold no command timer");
    BAHAMUT_REQUIRE(WasReleased(luaRuntime, 0xD6A), "the background command timer must be released");
}

// Suspending a departed owner keeps its duty waiter and frees the timer.
TEST_CASE("Suspension releases a timed wait and keeps the duty waiter", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    ParkDutyAndTimer(*session, 0xD63, 0xD64);
    bahamut::map::MapContentAreaState area;
    area.guildleveId           = 1;
    area.guildleveOwnerRemoved = true;
    area.participants.emplace_back();
    session->contentAreas.push_back(std::move(area));

    static_cast<void>(runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }));
    const bahamut::map::MapSession* suspended = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((suspended != nullptr && suspended->guildleveSessionSuspended), "an owner with a departed run should suspend");
    BAHAMUT_REQUIRE(!suspended->timedCoroutineWait.has_value(), "the suspended session must hold no timer");
    BAHAMUT_REQUIRE(WasReleased(luaRuntime, 0xD64), "the suspended session timer must be released");
    BAHAMUT_REQUIRE((suspended->backgroundCoroutineWait.has_value() && suspended->backgroundCoroutineWait->coroutineId == 0xD63 && !WasReleased(luaRuntime, 0xD63)), "the duty waiter must survive suspension");
}

// A timer is never promoted into the background slot of a suspended session.
TEST_CASE("A suspended session does not promote a timed wait", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    ParkDutyAndTimer(*session, 0xD65, 0xD66);
    session->guildleveSessionSuspended = true;
    bahamut::map::MapLuaRuntimeStatus completed;
    completed.executed = true;
    luaRuntime.eventResumeStatuses.push_back(completed);

    static_cast<void>(runtime.ResumeLuaSignal(0x100, "dutySignal"));
    BAHAMUT_REQUIRE((!session->backgroundCoroutineWait.has_value() && !session->timedCoroutineWait.has_value()), "a finished duty waiter must leave a suspended session empty");
    BAHAMUT_REQUIRE(WasReleased(luaRuntime, 0xD66), "the unpromoted timer must be released");
}

// A link-dead session may recover, so a finished duty waiter leaves the command
// timer parked and it still resumes once the connection returns.
TEST_CASE("Link-dead keeps the timed wait for recovery", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    ParkDutyAndTimer(*session, 0xD6B, 0xD6C);
    session->isLinkDead = true;
    bahamut::map::MapLuaRuntimeStatus completed;
    completed.executed = true;
    luaRuntime.eventResumeStatuses.push_back(completed);

    static_cast<void>(runtime.ResumeLuaSignal(0x100, "dutySignal"));
    BAHAMUT_REQUIRE(!session->backgroundCoroutineWait.has_value(), "the finished duty waiter should be gone");
    BAHAMUT_REQUIRE((session->timedCoroutineWait.has_value() && session->timedCoroutineWait->coroutineId == 0xD6C), "a link-dead session must keep the timed wait");
    BAHAMUT_REQUIRE(!WasReleased(luaRuntime, 0xD6C), "the kept timer must not be released");

    session->isLinkDead = false;
    luaRuntime.eventResumeStatuses.push_back(completed);
    static_cast<void>(runtime.ResumeLuaTime(0x100, 1.0));
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls.size() == 2 && luaRuntime.eventResumeCalls[1].coroutineId == 0xD6C), "the timer should resume after recovery");
}

// A signal resume nested inside a timed resume addresses its own event.
TEST_CASE("A nested signal resume ignores timed identity", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    ParkDutyAndTimer(*session, 0xD67, 0xD68);
    session->pendingLuaSignals.push_back("dutySignal");

    bahamut::map::MapLuaRuntimeStatus reparked;
    reparked.executed                  = true;
    reparked.eventCoroutineId          = 0xD68;
    reparked.eventCoroutineActorId     = 0x100;
    reparked.eventCoroutineWaitKind    = bahamut::map::MapCoroutineWaitKind::Time;
    reparked.eventCoroutineWaitSeconds = 5.0;
    luaRuntime.eventResumeStatuses.push_back(reparked);
    bahamut::map::MapLuaRuntimeAction call;
    call.kind              = bahamut::map::MapLuaRuntimeActionKind::RunEventFunction;
    call.eventFunctionName = "playScene";
    bahamut::map::MapLuaRuntimeStatus dutyDone;
    dutyDone.executed       = true;
    dutyDone.runtimeActions = { call };
    luaRuntime.eventResumeStatuses.push_back(dutyDone);

    const bahamut::map::MapRuntimeResult result = runtime.ResumeLuaTime(0x100, 1.0);
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls.size() == 2 && luaRuntime.eventResumeCalls[1].coroutineId == 0xD67), "the queued signal should resume the duty waiter");
    bool addressed = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction))
        {
            addressed = ReadUInt32At(packet.payload, 0x04) == bahamut::map::MakeNpcActorId(23001, 9) && PayloadMatchesString(packet, 0x09, "dutyNotice");
        }
    }
    BAHAMUT_REQUIRE(addressed, "the duty dialog must address the duty event, not the command timer");
}

// A background timer elapsed time must not resume a timed-slot coroutine whose
// own wait has not run out.
TEST_CASE("A background timer does not resume a held timed wait", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "the session should exist");
    session->backgroundCoroutineWait                 = MakeTestWait(0xD51, bahamut::map::MapCoroutineWaitKind::Time, 0, "");
    session->backgroundCoroutineWait->waitSeconds    = 3.0;
    session->backgroundCoroutineWait->parkedAtMillis = 1000;
    session->backgroundCoroutineScope                = session->ipcScope;
    session->timedCoroutineWait                      = MakeTestWait(0xD52, bahamut::map::MapCoroutineWaitKind::Time, 0, "");
    session->timedCoroutineWait->waitSeconds         = 1.0;
    session->timedCoroutineWait->parkedAtMillis      = 3500;
    session->timedCoroutineScope                     = session->ipcScope;

    bahamut::map::MapLuaRuntimeStatus completed;
    completed.executed = true;
    luaRuntime.eventResumeStatuses.push_back(completed);

    runtime.TickEventCoroutines(4000);
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls.size() == 1 && luaRuntime.eventResumeCalls[0].coroutineId == 0xD51), "only the due background timer should resume");
    BAHAMUT_REQUIRE((session->backgroundCoroutineWait.has_value() && session->backgroundCoroutineWait->coroutineId == 0xD52), "the held timer should stay parked");
}

// A wait raised inside an open client event parks in the background while the
// foreground stays empty. The client's update belongs to that waiter, so a
// fresh onEventUpdate must not answer over it.
TEST_CASE("Event update skips the fresh hook under an in-event background park", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    const std::uint32_t                         talkOwnerActorId = bahamut::map::MakeNpcActorId(23001, 8);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, talkOwnerActorId, talkOwnerActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, talkOwnerActorId, 0x411, 0x511, 0x611, 1, LuaNumberTail(6));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "in-event background park packets should build");

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((startResult.Succeeded() && session != nullptr), "the talk should open its event");

    // What an in-event wait leaves behind: the open event's own identity in
    // the background slot and nothing in the foreground.
    bahamut::map::MapEventCoroutineWait inEventWait;
    inEventWait.coroutineId          = 0xD31;
    inEventWait.actorId              = 0x100;
    inEventWait.eventOwner           = talkOwnerActorId;
    inEventWait.eventType            = 1;
    inEventWait.eventName            = "talkDefault";
    inEventWait.waitKind             = bahamut::map::MapCoroutineWaitKind::Signal;
    inEventWait.signalName           = "wardNoticeAnswered";
    session->backgroundCoroutineWait = inEventWait;

    const bahamut::map::MapRuntimeResult updateResult =
        ProcessClientPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* afterUpdate = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(updateResult.Succeeded(), "the update under an in-event background park should process");
    BAHAMUT_REQUIRE(luaRuntime.eventUpdateHookCalls == 0, "no fresh onEventUpdate may run while the open event's own waiter is parked");
    BAHAMUT_REQUIRE((afterUpdate != nullptr && afterUpdate->backgroundCoroutineWait.has_value() && afterUpdate->backgroundCoroutineWait->coroutineId == 0xD31), "the in-event waiter should still be parked after the update");
    BAHAMUT_REQUIRE((afterUpdate != nullptr && afterUpdate->currentEventOwner == talkOwnerActorId), "the client event should stay open for the parked waiter");
}

TEST_CASE("A streamed partner actor event resolves", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 21;
    boundary.regionId = 101;
    boundary.zoneId1  = 23001;
    boundary.zoneId2  = 24002;
    boundary.zone1Box = { 0.000, 0.000, 10.000, 10.000 };
    boundary.zone2Box = { 20.000, 20.000, 30.000, 30.000 };
    boundary.mergeBox = { 10.000, 10.000, 20.000, 20.000 };
    bahamut::map::SeamlessBoundaryRegistry seamlessRegistry =
        MakeSeamlessBoundaryRegistry({ boundary });

    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    runtime.Movement().SetSeamlessBoundaryRegistry(seamlessRegistry);

    bahamut::map::ScriptActorSpawnDefinition rosterActor = MakeSeamlessRosterActor(24002);
    rosterActor.position                                 = { 15.000, 0.000, 15.000, 0.000 };
    runtime.SetForcedInstanceActorSpawn({ rosterActor });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 15.0F, 5.0F, 15.0F, 1.5F, 2);
    BAHAMUT_REQUIRE((login.has_value() && position.has_value()), "streamed partner actor packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *position });
    BAHAMUT_REQUIRE(bytes.has_value(), "streamed partner actor stream should build");

    bahamut::map::MapRuntimeResult mergeResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* mergedSession = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(mergeResult.Succeeded(), "streamed partner actor merge should process");
    BAHAMUT_REQUIRE((mergedSession != nullptr && std::find(mergedSession->streamedActorIds.begin(), mergedSession->streamedActorIds.end(), rosterActor.actorId) != mergedSession->streamedActorIds.end()), "partner zone roster actor should be recorded as streamed");

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, rosterActor.actorId, 0x400, 0x500, 2, "partnerZoneTalk", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "streamed partner actor event-start packet should build");

    bahamut::map::MapRuntimeResult  eventResult = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session     = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(eventResult.Succeeded(), "streamed partner actor event start should succeed");
    BAHAMUT_REQUIRE(eventResult.error == bahamut::map::MapRuntimeError::None, "streamed partner actor event start should not set a runtime error");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventOwner == rosterActor.actorId), "streamed partner actor event start should resolve the owner, not orphan-release it");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventName == "partnerZoneTalk"), "streamed partner actor event start should keep the event name active");
}

TEST_CASE("A streamed actor carries the quest graphic", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 22;
    boundary.regionId = 101;
    boundary.zoneId1  = 23001;
    boundary.zoneId2  = 24002;
    boundary.zone1Box = { 0.000, 0.000, 10.000, 10.000 };
    boundary.zone2Box = { 20.000, 20.000, 30.000, 30.000 };
    boundary.mergeBox = { 10.000, 10.000, 20.000, 20.000 };
    bahamut::map::SeamlessBoundaryRegistry seamlessRegistry =
        MakeSeamlessBoundaryRegistry({ boundary });

    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    runtime.Movement().SetSeamlessBoundaryRegistry(seamlessRegistry);

    bahamut::map::ScriptActorSpawnDefinition rosterActor = MakeSeamlessRosterActor(24002);
    rosterActor.position                                 = { 90.000, 0.000, 90.000, 0.000 };
    runtime.SetForcedInstanceActorSpawn({ rosterActor });

    luaRuntime.onRefreshQuestEnpcs =
        [&rosterActor](bahamut::map::MapSession& session)
    {
        bahamut::map::QuestEnpc enpc;
        enpc.actorClassId  = rosterActor.actorClassId;
        enpc.questFlagType = 1; // Map "!" marker
        enpc.isTalkEnabled = true;

        bahamut::map::Quest quest;
        quest.questId = 110002;
        static_cast<void>(quest.state.AddEnpc(enpc));
        session.activeQuests.emplace(quest.questId, std::move(quest));
    };

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> flipPosition =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    std::optional<bahamut::protocol::SubPacket> streamPosition =
        BuildPositionUpdatePacket(0x100, 90.0F, 5.0F, 90.0F, 1.5F, 2);
    BAHAMUT_REQUIRE((login.has_value() && flipPosition.has_value() && streamPosition.has_value()), "streamed quest-graphic packets should build");

    std::optional<std::vector<std::uint8_t>> bytes =
        MakeStream({ *login, *flipPosition, *streamPosition });
    BAHAMUT_REQUIRE(bytes.has_value(), "streamed quest-graphic stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "streamed quest-graphic stream should process");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == 1, "the dbInterface flip should refresh quest ENPCs exactly once");
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), rosterActor.actorId) != session->streamedActorIds.end()), "the roster actor should stream once the player closes within radius");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 1, "the streamed actor's spawn bundle should carry exactly one quest graphic");
}

TEST_CASE("An orphan event releases without a Lua error", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, 0x01020304, 0x403, 0x503, 2, "orphanEvent", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "orphan event-start packet should build");

    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "orphan event start should process without a runtime error");
    BAHAMUT_REQUIRE(!result.clientSends.empty(), "orphan event start should send release packets");
    BAHAMUT_REQUIRE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::EndEvent), "orphan event start should release the client with an EndEvent");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventOwner == 0), "orphan event start should clear current event owner");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventName.empty()), "orphan event start should clear current event name");
    BAHAMUT_REQUIRE(luaRuntime.eventHookCalls.empty(), "orphan event start must not invoke the Lua onEventStarted hook against cleared event state");
}

TEST_CASE("Lua param fixed width matches decode", "[map][map-runtime-event]")
{
    const std::array<std::uint8_t, 10> fixedWidthTypes = {
        0x00, 0x01, 0x03, 0x04, 0x05, 0x06, 0x07, 0x09, 0x0C, 0x1B
    };
    for (std::uint8_t type : fixedWidthTypes)
    {
        std::optional<std::size_t> width =
            bahamut::protocol::game::support::LuaParamFixedWidth(type);
        BAHAMUT_REQUIRE(width.has_value(), "every listed type should report a fixed width");

        std::vector<std::uint8_t> blob;
        blob.push_back(type);
        blob.insert(blob.end(), *width, 0x00);
        blob.push_back(0x0F);

        bahamut::map::MapLuaRuntimeParamDecodeResult decoded =
            bahamut::map::DecodeLuaParams(blob);
        BAHAMUT_REQUIRE(decoded.Succeeded(), "a fixed-width param should decode");
        BAHAMUT_REQUIRE(decoded.bytesRead == blob.size(), "decoder must consume exactly the shared fixed width plus the "
                                                          "type and terminator bytes");
    }

    BAHAMUT_REQUIRE(!bahamut::protocol::game::support::LuaParamFixedWidth(0x08).has_value(), "item reference list is variable width, not fixed");
    BAHAMUT_REQUIRE(!bahamut::protocol::game::support::LuaParamFixedWidth(0x02).has_value(), "string is variable width, not fixed");
    BAHAMUT_REQUIRE(!bahamut::protocol::game::support::LuaParamFixedWidth(0xFE).has_value(), "an unknown type has no fixed width");
}

TEST_CASE("Lua params decode tag 01 as float32", "[map][map-runtime-event]")
{
    const std::vector<std::uint8_t> encoded = { 0x01, 0x3F, 0xC0, 0x00, 0x00, 0x01, 0xC0, 0x00, 0x00, 0x00, 0x0F };

    const bahamut::map::MapLuaRuntimeParamDecodeResult decoded = bahamut::map::DecodeLuaParams(encoded);

    BAHAMUT_REQUIRE((decoded.Succeeded() && decoded.arguments.size() == 2), "float params should decode");
    BAHAMUT_REQUIRE((decoded.arguments[0].numberValue == 1.5 && decoded.arguments[1].numberValue == -2.0), "tag 01 carries float32 bits");
}

TEST_CASE("Lua params decode the event update shape", "[map][map-runtime-event]")
{
    const std::vector<std::uint8_t> encoded = {
        0x00, 0x00, 0x00, 0x00, 0x2A, 0x02, 'o', 'k', 0x00, 0x03, 0x04, 0x05, 0x06, 0x44, 0xD0, 0x00, 0x01, 0x07, 0x00, 0x00, 0x01, 0x00, 0xAA, 0x02, 0x00, 0x08, 0x44, 0xD0, 0x00, 0x02, 0x01, 0x23, 0x02, 0x02, 0x04, 0x56, 0x0D, 0x0D, 0x09, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1B, 0x34, 0x12, 0x0C, 0x7F, 0x0F
    };
    const std::array<std::uint8_t, 1> missingTerminatorBytes{ 0x03 };
    const std::array<std::uint8_t, 2> incompleteBytes{ 0x00, 0x01 };

    bahamut::map::MapLuaRuntimeParamDecodeResult decoded =
        bahamut::map::DecodeLuaParams(encoded);
    bahamut::map::MapLuaRuntimeParamDecodeResult missingTerminator =
        bahamut::map::DecodeLuaParams(missingTerminatorBytes);
    bahamut::map::MapLuaRuntimeParamDecodeResult incomplete =
        bahamut::map::DecodeLuaParams(incompleteBytes);

    BAHAMUT_REQUIRE(decoded.Succeeded(), "Lua params should decode valid event update params");
    BAHAMUT_REQUIRE(decoded.bytesRead == encoded.size(), "Lua params should report bytes read through terminator");
    BAHAMUT_REQUIRE(decoded.arguments.size() == 12, "Lua params should decode all supported values");
    BAHAMUT_REQUIRE((decoded.arguments[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && decoded.arguments[0].numberValue == 42.0), "Lua params should decode int32");
    BAHAMUT_REQUIRE((decoded.arguments[1].type == bahamut::map::MapLuaRuntimeActionArgumentType::String && decoded.arguments[1].stringValue == "ok"), "Lua params should decode string");
    BAHAMUT_REQUIRE((decoded.arguments[2].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && decoded.arguments[2].boolValue), "Lua params should decode true");
    BAHAMUT_REQUIRE((decoded.arguments[3].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && !decoded.arguments[3].boolValue), "Lua params should decode false");
    BAHAMUT_REQUIRE(decoded.arguments[4].type == bahamut::map::MapLuaRuntimeActionArgumentType::Nil, "Lua params should decode nil");
    BAHAMUT_REQUIRE((decoded.arguments[5].type == bahamut::map::MapLuaRuntimeActionArgumentType::ActorId && decoded.arguments[5].actorId == 0x44D00001), "Lua params should decode actor id");
    BAHAMUT_REQUIRE((decoded.arguments[6].type == bahamut::map::MapLuaRuntimeActionArgumentType::ItemRef && decoded.arguments[6].actorId == 0x100 && decoded.arguments[6].itemRefUnknown == 0xAA && decoded.arguments[6].itemRefSlot == 2 && decoded.arguments[6].itemRefPackageId == 0), "Lua params should decode item refs");
    BAHAMUT_REQUIRE((decoded.arguments[7].type == bahamut::map::MapLuaRuntimeActionArgumentType::ItemOffer && decoded.arguments[7].actorId == 0x44D00002 && decoded.arguments[7].offerSlot == 0x0123 && decoded.arguments[7].offerPackageId == 0x02 && decoded.arguments[7].offerUnknown1 == 2 && decoded.arguments[7].seekSlot == 0x0456 && decoded.arguments[7].seekPackageId == 0x0D && decoded.arguments[7].seekUnknown2 == 13 && decoded.arguments[7].offerReferences.size() == 2), "Lua params should decode counted item references");
    BAHAMUT_REQUIRE(decoded.arguments[8].type == bahamut::map::MapLuaRuntimeActionArgumentType::Nil, "Lua params should preserve Type8 synthetic nil");
    BAHAMUT_REQUIRE((decoded.arguments[9].type == bahamut::map::MapLuaRuntimeActionArgumentType::Type9 && decoded.arguments[9].type9Item1 == 0x0102030405060708ULL && decoded.arguments[9].type9Item2 == 0x1112131415161718ULL), "Lua params should decode Type9 two-ulong wrappers");
    BAHAMUT_REQUIRE((decoded.arguments[10].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && decoded.arguments[10].numberValue == 0x1234), "Lua params should decode short params with byte order");
    BAHAMUT_REQUIRE((decoded.arguments[11].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && decoded.arguments[11].numberValue == 127.0), "Lua params should decode byte params");
    BAHAMUT_REQUIRE((!missingTerminator.Succeeded() && missingTerminator.error == bahamut::map::MapLuaRuntimeParamDecodeError::MissingTerminator), "Lua params should reject missing terminator");
    BAHAMUT_REQUIRE((!incomplete.Succeeded() && incomplete.error == bahamut::map::MapLuaRuntimeParamDecodeError::Incomplete), "Lua params should reject incomplete params");
}

TEST_CASE("Event runtime runs the current event function", "[map][map-runtime-event]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeRuntimeCurrentEvent(runtime);

    std::vector<std::uint8_t>        luaParams{ 0x03, 0x20, 0x0F };
    bahamut::map::EventRuntimeResult result =
        runtime.RunCurrentEventFunction(0x100, "playScene", luaParams);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime run event function should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime run event function should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::RunEventFunction), "runtime run event function should send RunEventFunction");
    BAHAMUT_REQUIRE(result.clientSends[0].header.targetId == 0x100, "runtime run event function should target player session");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x100, "runtime run event function should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == kEventOwnerActorId, "runtime run event function should write current event owner");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x08) == 2, "runtime run event function should write current event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x09, "warpInn"), "runtime run event function should write current event name");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x29, "playScene"), "runtime run event function should write function name");
    BAHAMUT_REQUIRE((result.clientSends[0].payload[0x49] == 0x03 && result.clientSends[0].payload[0x4A] == 0x20 && result.clientSends[0].payload[0x4B] == 0x0F), "runtime run event function should write Lua params");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventName == "warpInn"), "runtime run event function should leave current event active");
}

TEST_CASE("Event runtime kicks an event with the expected packet", "[map][map-runtime-event]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::vector<std::uint8_t>        luaParams{ 0x04, 0x0F };
    bahamut::map::EventRuntimeResult result =
        runtime.KickEvent(0x100, 0x300, "noticeEvent", 5, luaParams);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime kick event should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime kick event should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::KickEvent), "runtime kick event should send KickEvent");
    BAHAMUT_REQUIRE(result.clientSends[0].header.targetId == 0x100, "runtime kick event should target player session");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x100, "runtime kick event should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0x300, "runtime kick event should write target event owner");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x08) == 5, "runtime kick event should write event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x10, "noticeEvent"), "runtime kick event should write event name");
    BAHAMUT_REQUIRE((result.clientSends[0].payload[0x30] == 0x04 && result.clientSends[0].payload[0x31] == 0x0F), "runtime kick event should write Lua params");
}

TEST_CASE("Event runtime kicks a command event", "[map][map-runtime-event]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::vector<std::uint8_t>        luaParams{ 0x00, 0x00, 0x00, 0x00, 0x10, 0x0F };
    bahamut::map::EventRuntimeResult result =
        runtime.KickCommandEvent(0x100, 0xA0F055F9, "commandContent", luaParams);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime kick command event should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime kick command event should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::KickEvent), "runtime kick command event should send KickEvent");
    BAHAMUT_REQUIRE(result.clientSends[0].header.targetId == 0x100, "runtime kick command event should target player session");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x100, "runtime kick command event should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0xA0F055F9, "runtime kick command event should write command event owner");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x08) == 0, "runtime kick command event should use event type zero");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x10, "commandContent"), "runtime kick command event should write event name");
    BAHAMUT_REQUIRE((result.clientSends[0].payload[0x30] == 0x00 && result.clientSends[0].payload[0x34] == 0x10 && result.clientSends[0].payload[0x35] == 0x0F), "runtime kick command event should write Lua params");
}

TEST_CASE("Event runtime sets the event status", "[map][map-runtime-event]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetEventStatus(
            0x100,
            0x300,
            "noticeEvent",
            true,
            bahamut::protocol::map::kSetEventStatusNotice);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set event status should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime set event status should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetEventStatus), "runtime set event status should send SetEventStatus");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime set event status should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 1, "runtime set event status should write enabled flag");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x04) == bahamut::protocol::map::kSetEventStatusNotice, "runtime set event status should write event status type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x05, "noticeEvent"), "runtime set event status should write condition name");
}

TEST_CASE("Setting event status without a target is rejected", "[map][map-runtime-event]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetEventStatus(
            0x100,
            0,
            "noticeEvent",
            true,
            bahamut::protocol::map::kSetEventStatusNotice);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set event status should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime set event status should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set event status should not send without actor");
}

TEST_CASE("Event runtime sets event conditions", "[map][map-runtime-event]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult talk =
        runtime.SetTalkEventCondition(
            0x100,
            0x300,
            "talkEvent",
            true);
    bahamut::map::EventRuntimeResult emote =
        runtime.SetEmoteEventCondition(
            0x100,
            0x300,
            "emoteEvent",
            0x82);

    BAHAMUT_REQUIRE(talk.Succeeded(), "runtime talk event condition should succeed");
    BAHAMUT_REQUIRE(talk.clientSends.size() == 1, "runtime talk event condition should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(talk.clientSends[0], bahamut::protocol::MapServerOpcode::SetTalkEventCondition), "runtime talk event condition should send SetTalkEventCondition");
    BAHAMUT_REQUIRE(talk.clientSends[0].header.sourceId == 0x300, "runtime talk event condition should write source actor");
    BAHAMUT_REQUIRE(ReadUInt8At(talk.clientSends[0].payload, 0x00) == 4, "runtime talk event condition should write the priority byte");
    BAHAMUT_REQUIRE(ReadUInt8At(talk.clientSends[0].payload, 0x01) == 1, "runtime talk event condition should write the nonBlocking leaf selector");
    BAHAMUT_REQUIRE(PayloadMatchesString(talk.clientSends[0], 0x02, "talkEvent"), "runtime talk event condition should write condition name");
    BAHAMUT_REQUIRE(emote.Succeeded(), "runtime emote event condition should succeed");
    BAHAMUT_REQUIRE(emote.clientSends.size() == 1, "runtime emote event condition should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(emote.clientSends[0], bahamut::protocol::MapServerOpcode::SetEmoteEventCondition), "runtime emote event condition should send SetEmoteEventCondition");
    BAHAMUT_REQUIRE(emote.clientSends[0].header.sourceId == 0x300, "runtime emote event condition should write source actor");
    BAHAMUT_REQUIRE(ReadUInt8At(emote.clientSends[0].payload, 0x00) == 4, "runtime emote event condition should write unknown1");
    BAHAMUT_REQUIRE(ReadUInt8At(emote.clientSends[0].payload, 0x01) == 0, "runtime emote event condition should write unknown2");
    BAHAMUT_REQUIRE(ReadUInt16At(emote.clientSends[0].payload, 0x02) == 0x82, "runtime emote event condition should write emote id");
    BAHAMUT_REQUIRE(PayloadMatchesString(emote.clientSends[0], 0x04, "emoteEvent"), "runtime emote event condition should write condition name");
}

TEST_CASE("Event runtime sets push event conditions", "[map][map-runtime-event]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult circle =
        runtime.SetPushEventConditionWithCircle(
            0x100,
            0x300,
            "pushCircle",
            2.5F,
            true,
            true);
    bahamut::map::EventRuntimeResult fan =
        runtime.SetPushEventConditionWithFan(
            0x100,
            0x300,
            "pushFan",
            3.5F,
            false,
            false);
    bahamut::map::EventRuntimeResult triggerBox =
        runtime.SetPushEventConditionWithTriggerBox(
            0x100,
            0x300,
            "pushBox",
            0x700,
            0x800,
            true,
            true,
            "rx");

    BAHAMUT_REQUIRE(circle.Succeeded(), "runtime push circle condition should succeed");
    BAHAMUT_REQUIRE(circle.clientSends.size() == 1, "runtime push circle condition should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(circle.clientSends[0], bahamut::protocol::MapServerOpcode::SetPushEventConditionWithCircle), "runtime push circle condition should send SetPushEventConditionWithCircle");
    BAHAMUT_REQUIRE(circle.clientSends[0].header.sourceId == 0x300, "runtime push circle condition should write source actor");
    BAHAMUT_REQUIRE(ReadFloat32At(circle.clientSends[0].payload, 0x00) == 2.5F, "runtime push circle condition should write radius");
    BAHAMUT_REQUIRE(ReadUInt32At(circle.clientSends[0].payload, 0x04) == 0x44533088, "runtime push circle condition should write unknown");
    BAHAMUT_REQUIRE(ReadFloat32At(circle.clientSends[0].payload, 0x08) == 2.5F, "runtime push circle condition should write height");
    BAHAMUT_REQUIRE(ReadUInt8At(circle.clientSends[0].payload, 0x10) == 0x11, "runtime push circle condition should write outwards flag");
    BAHAMUT_REQUIRE(ReadUInt8At(circle.clientSends[0].payload, 0x12) == 1, "runtime push circle condition should write silent flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(circle.clientSends[0], 0x13, "pushCircle"), "runtime push circle condition should write condition name");
    BAHAMUT_REQUIRE(fan.Succeeded(), "runtime push fan condition should succeed");
    BAHAMUT_REQUIRE(fan.clientSends.size() == 1, "runtime push fan condition should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(fan.clientSends[0], bahamut::protocol::MapServerOpcode::SetPushEventConditionWithFan), "runtime push fan condition should send SetPushEventConditionWithFan");
    BAHAMUT_REQUIRE(fan.clientSends[0].header.sourceId == 0x300, "runtime push fan condition should write source actor");
    BAHAMUT_REQUIRE(ReadFloat32At(fan.clientSends[0].payload, 0x00) == 3.5F, "runtime push fan condition should write radius");
    BAHAMUT_REQUIRE(ReadUInt32At(fan.clientSends[0].payload, 0x0C) == 0x300, "runtime push fan condition should write source actor in payload");
    BAHAMUT_REQUIRE(ReadFloat32At(fan.clientSends[0].payload, 0x10) == 2.0F, "runtime push fan condition should write height");
    BAHAMUT_REQUIRE(ReadUInt8At(fan.clientSends[0].payload, 0x18) == 0x01, "runtime push fan condition should write inwards flag");
    BAHAMUT_REQUIRE(ReadUInt8At(fan.clientSends[0].payload, 0x1A) == 0, "runtime push fan condition should write silent flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(fan.clientSends[0], 0x1B, "pushFan"), "runtime push fan condition should write condition name");
    BAHAMUT_REQUIRE(triggerBox.Succeeded(), "runtime push trigger-box condition should succeed");
    BAHAMUT_REQUIRE(triggerBox.clientSends.size() == 1, "runtime push trigger-box condition should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(triggerBox.clientSends[0], bahamut::protocol::MapServerOpcode::SetPushEventConditionWithTriggerBox), "runtime push trigger-box condition should send SetPushEventConditionWithTriggerBox");
    BAHAMUT_REQUIRE(triggerBox.clientSends[0].header.sourceId == 0x300, "runtime push trigger-box condition should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(triggerBox.clientSends[0].payload, 0x00) == 0x700, "runtime push trigger-box condition should write bg object");
    BAHAMUT_REQUIRE(ReadUInt32At(triggerBox.clientSends[0].payload, 0x04) == 0x800, "runtime push trigger-box condition should write layout");
    BAHAMUT_REQUIRE(ReadUInt32At(triggerBox.clientSends[0].payload, 0x08) == 4, "runtime push trigger-box condition should write actor value");
    BAHAMUT_REQUIRE(ReadUInt8At(triggerBox.clientSends[0].payload, 0x14) == 0x11, "runtime push trigger-box condition should write outwards flag");
    BAHAMUT_REQUIRE(ReadUInt8At(triggerBox.clientSends[0].payload, 0x15) == 3, "runtime push trigger-box condition should write trigger-box type");
    BAHAMUT_REQUIRE(ReadUInt8At(triggerBox.clientSends[0].payload, 0x16) == 1, "runtime push trigger-box condition should write silent flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(triggerBox.clientSends[0], 0x17, "pushBox"), "runtime push trigger-box condition should write condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(triggerBox.clientSends[0], 0x38, "rx"), "runtime push trigger-box condition should write react name");
}

TEST_CASE("An event condition without a target is rejected", "[map][map-runtime-event]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetTalkEventCondition(
            0x100,
            0,
            "talkEvent");

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime event condition should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime event condition should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime event condition should not send without actor");
}

TEST_CASE("Login routes the Lua set event status action", "[map][map-runtime-event]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction eventStatus;
    eventStatus.kind               = bahamut::map::MapLuaRuntimeActionKind::SetEventStatus;
    eventStatus.actorId            = 0x44D00001;
    eventStatus.eventConditionName = "pushDefault";
    eventStatus.eventEnabled       = true;
    eventStatus.eventType          = bahamut::protocol::map::kSetEventStatusPush;
    luaRuntime.runtimeActions      = { eventStatus };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua event status setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua event status stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua event status stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login Lua event status should send one client packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetEventStatus), "login Lua event status should route SetEventStatus");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x44D00001, "login Lua event status should use script actor source");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[0] == 1, "login Lua event status should preserve enabled flag");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[4] == bahamut::protocol::map::kSetEventStatusPush, "login Lua event status should preserve event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x05, "pushDefault"), "login Lua event status should preserve condition name");
}

TEST_CASE("Login routes the Lua kick event action", "[map][map-runtime-event]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction kickEvent;
    kickEvent.kind            = bahamut::map::MapLuaRuntimeActionKind::KickEvent;
    kickEvent.actorId         = 0x44D00001;
    kickEvent.eventName       = "noticeEvent";
    kickEvent.eventType       = 5;
    kickEvent.luaParams       = { LuaBoolean(true) };
    luaRuntime.runtimeActions = { kickEvent };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua kick event setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua kick event stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua kick event stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login Lua kick event should send one client packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::KickEvent), "login Lua kick event should route KickEvent");
    BAHAMUT_REQUIRE(result.clientSends[0].header.targetId == 0x100, "login Lua kick event should target player session");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x100, "login Lua kick event should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0x44D00001, "login Lua kick event should write event owner");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x08) == 5, "login Lua kick event should preserve event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x10, "noticeEvent"), "login Lua kick event should preserve event name");
    BAHAMUT_REQUIRE((result.clientSends[0].payload[0x30] == 0x03 && result.clientSends[0].payload[0x31] == 0x0F), "login Lua kick event should encode Lua params");
}

TEST_CASE("Login routes the Lua kick command event action", "[map][map-runtime-event]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction kickEvent;
    kickEvent.kind            = bahamut::map::MapLuaRuntimeActionKind::KickCommandEvent;
    kickEvent.actorId         = 0xA0F055F9;
    kickEvent.eventName       = "commandContent";
    kickEvent.luaParams       = { LuaNumber(16.0) };
    luaRuntime.runtimeActions = { kickEvent };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua kick event special setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua kick event special stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua kick event special stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login Lua kick event special should send one client packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::KickEvent), "login Lua kick event special should route KickEvent");
    BAHAMUT_REQUIRE(result.clientSends[0].header.targetId == 0x100, "login Lua kick event special should target player session");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x100, "login Lua kick event special should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0xA0F055F9, "login Lua kick event special should write event owner");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x08) == 0, "login Lua kick event special should use special event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x10, "commandContent"), "login Lua kick event special should preserve event name");
    BAHAMUT_REQUIRE((result.clientSends[0].payload[0x30] == 0x00 && ReadBigEndianUInt32At(result.clientSends[0].payload, 0x31) == 16 && result.clientSends[0].payload[0x35] == 0x0F), "login Lua kick event special should encode Lua params");
}

TEST_CASE("Login rejects a Lua run event function without a current event action", "[map][map-runtime-event]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction runEventFunction;
    runEventFunction.kind              = bahamut::map::MapLuaRuntimeActionKind::RunEventFunction;
    runEventFunction.eventFunctionName = "playScene";
    luaRuntime.runtimeActions          = { runEventFunction };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua run event function setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua run event function stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua run event function should reject missing current event");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua run event function should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "login Lua run event function should report action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action RunEventFunction", 0) == 0, "login Lua run event function should name failed action");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua run event function should not send client packets");
}

// endEvent with no current event is a benign script idiom, not misuse: failing
// it would abort every action queued behind it in the same batch.
TEST_CASE("Login treats a Lua end event without a current event as a no-op", "[map][map-runtime-event]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction endEvent;
    endEvent.kind             = bahamut::map::MapLuaRuntimeActionKind::EndEvent;
    luaRuntime.runtimeActions = { endEvent };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua end event setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua end event stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua end event should accept missing current event");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::None, "login Lua end event should not report an action failure");
    BAHAMUT_REQUIRE(!ContainsOpcode(result, bahamut::protocol::MapServerOpcode::EndEvent), "login Lua end event should not send EndEvent without a current event");
}

// A second endEvent in one tick must not abort the batch or strand the phase
// write and its queued ENpc icon packets.
TEST_CASE("A second end event keeps the quest phase and pending sends", "[map][map-runtime-event]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 5 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;

    bahamut::map::MapLuaRuntimeAction endEvent;
    endEvent.kind = bahamut::map::MapLuaRuntimeActionKind::EndEvent;

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId        = questActorId;
    nextPhase.questPhase     = 10;
    nextPhase.questActorName = "Man0g0";

    luaRuntime.eventRuntimeActions = { endEvent, endEvent, nextPhase };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::uint32_t enpcActorId = bahamut::map::MakeNpcActorId(23001, 1);

    std::optional<bahamut::protocol::SubPacket> graphic =
        bahamut::protocol::map::BuildSetActorQuestGraphicPacket(
            enpcActorId,
            bahamut::protocol::map::kSetActorQuestGraphicQuest);
    bahamut::map::MapSession* primedSession = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((primedSession != nullptr && graphic.has_value()), "double end event setup should seed a pending ENpc icon");
    primedSession->pendingClientSends.push_back(*graphic);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "warpInn", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "double end event EventStart should build");

    bahamut::map::MapRuntimeResult  result = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* after  = runtime.Sessions().GetSession(0x100);

    const std::optional<std::size_t> messageIndex =
        FindOpcodeIndex(
            result.clientSends,
            bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2);

    BAHAMUT_REQUIRE(result.Succeeded(), "double end event batch should process");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 1, "double end event should send exactly one EndEvent");
    BAHAMUT_REQUIRE((after != nullptr && !after->character->scenarioQuests.empty() && after->character->scenarioQuests[0].currentPhase == 10), "double end event should still apply the queued nextPhase");
    BAHAMUT_REQUIRE((SavedScenarioQuestCalls(characterInterface.db).size() == 1 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.currentPhase == 10), "double end event should still persist the queued nextPhase");
    BAHAMUT_REQUIRE(messageIndex.has_value(), "double end event should still emit the journal toast");
    ExpectQuestGameMessagePacket(result.clientSends[*messageIndex], 25116, 110005, "double end event nextPhase message");
    BAHAMUT_REQUIRE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic), "double end event should still merge pending ENpc icon sends");
    BAHAMUT_REQUIRE((after != nullptr && after->pendingClientSends.empty()), "double end event should drain the session pending sends");
}

TEST_CASE("Lua params decode the materia setup tail", "[map][map-runtime-event]")
{
    using bahamut::map::MapLuaRuntimeActionArgumentType;

    // Local preservation sentinels for the 22016 setup tail; not recovered retail operands.
    const std::vector<std::uint8_t> full = {
        0x07, 0x10, 0x20, 0x30, 0x40, 0xA6, 0x02, 0x06, 0x07, 0x10, 0x20, 0x30, 0x40, 0xB7, 0x05, 0x06, 0x00, 0x00, 0x00, 0x00, 0x23, 0x05, 0x06, 0x10, 0x20, 0x30, 0x40, 0x05, 0x05, 0x05, 0x05, 0x0F
    };
    std::vector<std::uint8_t> withoutTrailingNils(full.begin(), full.begin() + 27);
    withoutTrailingNils.push_back(0x0F);

    const bahamut::map::MapLuaRuntimeParamDecodeResult decoded = bahamut::map::DecodeLuaParams(full);
    INFO("full vector should decode and consume every byte through the terminator");
    REQUIRE(decoded.Succeeded());
    REQUIRE(decoded.bytesRead == 32);
    INFO("the four trailing Nil entries should be retained as arguments");
    REQUIRE(decoded.arguments.size() == 9);

    const std::array<std::uint8_t, 2> expectedSlots{ 2, 5 };
    const std::array<std::uint8_t, 2> expectedUnknown{ 0xA6, 0xB7 };
    for (std::size_t index = 0; index < 2; ++index)
    {
        const auto& reference = decoded.arguments[index];
        INFO("tail " << index + 1 << " should be an ItemRef with the sentinel fields");
        REQUIRE(reference.type == MapLuaRuntimeActionArgumentType::ItemRef);
        REQUIRE(reference.actorId == 0x10203040U);
        REQUIRE(reference.itemRefUnknown == expectedUnknown[index]);
        REQUIRE(reference.itemRefSlot == expectedSlots[index]);
        REQUIRE(reference.itemRefPackageId == 6);
    }
    INFO("tail 3 should be the local number 35");
    REQUIRE(decoded.arguments[2].type == MapLuaRuntimeActionArgumentType::Number);
    REQUIRE(decoded.arguments[2].numberValue == 35.0);
    INFO("tail 4 should be an explicit Nil");
    REQUIRE(decoded.arguments[3].type == MapLuaRuntimeActionArgumentType::Nil);
    INFO("tail 5 should be a plain ActorId, not an ItemRef");
    REQUIRE(decoded.arguments[4].type == MapLuaRuntimeActionArgumentType::ActorId);
    REQUIRE(decoded.arguments[4].actorId == 0x10203040U);
    for (std::size_t index = 5; index < 9; ++index)
    {
        INFO("tail " << index + 1 << " should be an explicit trailing Nil");
        REQUIRE(decoded.arguments[index].type == MapLuaRuntimeActionArgumentType::Nil);
    }

    // Only the four trailing Nil bytes are removed; the terminator stays.
    const bahamut::map::MapLuaRuntimeParamDecodeResult shortened = bahamut::map::DecodeLuaParams(withoutTrailingNils);
    INFO("absent trailing Nil entries should not be synthesized");
    REQUIRE(shortened.Succeeded());
    REQUIRE(shortened.bytesRead == 28);
    REQUIRE(shortened.arguments.size() == 5);
    REQUIRE(shortened.arguments[3].type == MapLuaRuntimeActionArgumentType::Nil);
    REQUIRE(shortened.arguments[4].type == MapLuaRuntimeActionArgumentType::ActorId);
    REQUIRE(shortened.arguments[4].actorId == 0x10203040U);
}

namespace
{

constexpr std::uint32_t kEndRequestCommandActor = bahamut::map::kStaticActorIdBase | 21001U;

std::size_t CountEndEvents(const bahamut::map::MapRuntimeResult& result)
{
    return static_cast<std::size_t>(std::count_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                                                  {
                                                      return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                                                  }));
}

bahamut::map::MapRuntimeResult StartClientEvent(
    bahamut::map::SeededMapRuntime& runtime,
    std::uint32_t                   owner,
    std::uint8_t                    type,
    const std::string&              name)
{
    const auto packet = BuildEventStartPacket(0x100, 0x100, owner, 0x410, 0x510, type, name, { 0x0F });
    REQUIRE(packet.has_value());
    return ProcessClientPacket(runtime, *packet);
}

} // namespace

TEST_CASE("An end request for an ended talk starts nothing", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    bahamut::map::MapLuaRuntimeAction endEvent;
    endEvent.kind                  = bahamut::map::MapLuaRuntimeActionKind::EndEvent;
    luaRuntime.eventRuntimeActions = { endEvent };
    const std::uint32_t owner      = bahamut::map::MakeNpcActorId(23001, 5);

    REQUIRE(CountEndEvents(StartClientEvent(runtime, owner, 1, "talkDefault")) == 1);
    const auto ended = StartClientEvent(runtime, owner, 101, "talkDefault");

    REQUIRE(ended.Succeeded());
    CHECK(ended.clientSends.empty());
    CHECK(luaRuntime.eventHookCalls.size() == 1);
    CHECK(runtime.Sessions().GetSession(0x100)->currentEventName.empty());
}

TEST_CASE("An end request ends only the open event it names", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    const std::uint32_t owner                                   = bahamut::map::MakeNpcActorId(23001, 5);

    REQUIRE(StartClientEvent(runtime, owner, 1, "talkDefault").Succeeded());
    CHECK(StartClientEvent(runtime, owner, 101, "noticeEvent").clientSends.empty());
    CHECK(StartClientEvent(runtime, owner + 1, 101, "talkDefault").clientSends.empty());
    CHECK(runtime.Sessions().GetSession(0x100)->currentEventName == "talkDefault");

    const auto ended = StartClientEvent(runtime, owner, 101, "talkDefault");

    REQUIRE(ended.Succeeded());
    REQUIRE(ended.clientSends.size() == 1);
    CHECK(HasOpcode(ended.clientSends[0], bahamut::protocol::MapServerOpcode::EndEvent));
    CHECK(ended.clientSends[0].payload[4] == 1);
    CHECK(ended.clientSends[0].payload[8] == 1);
    CHECK(PayloadMatchesString(ended.clientSends[0], 9, "talkDefault"));
    CHECK(runtime.Sessions().GetSession(0x100)->currentEventName.empty());
    CHECK(luaRuntime.eventHookCalls.size() == 1);
}

TEST_CASE("An end request leaves a parked script alone", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    luaRuntime.eventCoroutineId                                 = 0xE01;
    luaRuntime.eventCoroutineActorId                            = 0x100;
    const std::uint32_t owner                                   = bahamut::map::MakeNpcActorId(23001, 5);
    REQUIRE(StartClientEvent(runtime, owner, 1, "talkDefault").Succeeded());

    const auto talk    = StartClientEvent(runtime, owner, 101, "talkDefault");
    const auto command = StartClientEvent(runtime, kEndRequestCommandActor, 100, "commandContent");

    CHECK(talk.clientSends.empty());
    CHECK(command.clientSends.empty());
    CHECK(luaRuntime.eventHookCalls.size() == 1);
    CHECK(luaRuntime.releasedCoroutines.empty());
    const auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session->eventCoroutineWait.has_value());
    CHECK(session->eventCoroutineWait->coroutineId == 0xE01);
    CHECK(session->currentEventName == "talkDefault");
    CHECK(session->currentEventType == 1);
}

TEST_CASE("An end request during a save closes the event afterwards", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    const std::uint32_t owner                                   = bahamut::map::MakeNpcActorId(23001, 5);
    REQUIRE(StartClientEvent(runtime, owner, 1, "talkDefault").Succeeded());
    auto* session          = runtime.Sessions().GetSession(0x100);
    session->foodUseSaving = true;

    const auto held = StartClientEvent(runtime, owner, 101, "talkDefault");

    REQUIRE(held.Succeeded());
    CHECK(held.clientSends.empty());
    REQUIRE(session->pendingLuaFailureClose.has_value());
    session->foodUseSaving = false;
    runtime.TickEventCoroutines(1000);
    const auto queued = runtime.DrainPendingSessionSends(0x100);
    CHECK(std::count_if(queued.begin(), queued.end(), [](const auto& packet)
                        {
                            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent) && packet.payload[4] == 1 &&
                                   packet.payload[8] == 1;
                        }) == 1);
    CHECK(session->currentEventName.empty());
}

TEST_CASE("A command end request stops a script on a timed wait", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    luaRuntime.eventCoroutineId                                 = 0xE03;
    luaRuntime.eventCoroutineActorId                            = 0x100;
    luaRuntime.eventCoroutineWaitKind                           = bahamut::map::MapCoroutineWaitKind::Time;
    luaRuntime.eventCoroutineWaitSeconds                        = 5.0;
    REQUIRE(StartClientEvent(runtime, kEndRequestCommandActor, 0, "commandContent").Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session->backgroundCoroutineWait.has_value());

    const auto talk = StartClientEvent(runtime, kEndRequestCommandActor, 101, "commandContent");
    CHECK(talk.clientSends.empty());
    REQUIRE(session->backgroundCoroutineWait.has_value());

    const auto ended = StartClientEvent(runtime, kEndRequestCommandActor, 100, "commandContent");

    REQUIRE(ended.Succeeded());
    REQUIRE(CountEndEvents(ended) == 1);
    const auto end = std::find_if(ended.clientSends.begin(), ended.clientSends.end(), [](const auto& packet)
                                  {
                                      return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                                  });
    CHECK(end->payload[4] == 1);
    CHECK(end->payload[8] == 0);
    CHECK(PayloadMatchesString(*end, 9, "commandContent"));
    CHECK(session->currentEventName.empty());
    CHECK_FALSE(session->backgroundCoroutineWait.has_value());
    CHECK(luaRuntime.releasedCoroutines == std::vector<std::uint64_t>{ 0xE03 });
    runtime.TickEventCoroutines(1000);
    runtime.TickEventCoroutines(100000);
    CHECK(luaRuntime.eventResumeCalls.empty());
    CHECK(StartClientEvent(runtime, kEndRequestCommandActor, 100, "commandContent").clientSends.empty());

    REQUIRE(StartClientEvent(runtime, kEndRequestCommandActor, 0, "commandContent").Succeeded());
    CHECK(luaRuntime.eventHookCalls.size() == 2);
}

TEST_CASE("A command end request keeps a script that cleans up after its wait", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    luaRuntime.eventCoroutineId                                 = 0xE05;
    luaRuntime.eventCoroutineActorId                            = 0x100;
    luaRuntime.eventCoroutineWaitKind                           = bahamut::map::MapCoroutineWaitKind::Time;
    luaRuntime.eventCoroutineWaitSeconds                        = 0.1;
    const std::uint32_t owner                                   = bahamut::map::kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::TradeExecute);
    REQUIRE(StartClientEvent(runtime, owner, 0, "commandContent").Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session->backgroundCoroutineWait.has_value());

    const auto held = StartClientEvent(runtime, owner, 100, "commandContent");

    REQUIRE(held.Succeeded());
    CHECK(held.clientSends.empty());
    CHECK(luaRuntime.releasedCoroutines.empty());
    REQUIRE(session->backgroundCoroutineWait.has_value());
    CHECK(session->backgroundCoroutineWait->coroutineId == 0xE05);
    CHECK(session->currentEventName == "commandContent");
}

TEST_CASE("A command end request leaves a pending client reply alone", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    luaRuntime.eventCoroutineId                                 = 0xE04;
    luaRuntime.eventCoroutineActorId                            = 0x100;
    REQUIRE(StartClientEvent(runtime, kEndRequestCommandActor, 0, "commandContent").Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session->eventCoroutineWait.has_value());

    const auto held = StartClientEvent(runtime, kEndRequestCommandActor, 100, "commandContent");

    REQUIRE(held.Succeeded());
    CHECK(held.clientSends.empty());
    CHECK(luaRuntime.releasedCoroutines.empty());
    REQUIRE(session->eventCoroutineWait.has_value());
    CHECK(session->eventCoroutineWait->coroutineId == 0xE04);
    CHECK(session->currentEventName == "commandContent");
}

TEST_CASE("A staged command is admitted without running", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    const auto staged = StartClientEvent(runtime, kEndRequestCommandActor, 50, "commandDefault");

    REQUIRE(staged.Succeeded());
    REQUIRE(staged.clientSends.size() == 1);
    CHECK(HasOpcode(staged.clientSends[0], bahamut::protocol::MapServerOpcode::EndEvent));
    CHECK(staged.clientSends[0].payload[4] == 2);
    CHECK(staged.clientSends[0].payload[8] == 50);
    CHECK(PayloadMatchesString(staged.clientSends[0], 9, "commandDefault"));
    CHECK(luaRuntime.eventHookCalls.empty());
    CHECK(runtime.Sessions().GetSession(0x100)->currentEventName.empty());

    REQUIRE(StartClientEvent(runtime, kEndRequestCommandActor, 0, "commandDefault").Succeeded());
    CHECK(luaRuntime.eventHookCalls.size() == 1);
}

TEST_CASE("A staged command under a parked script", "[map][map-runtime-event]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    luaRuntime.eventCoroutineId                                 = 0xE02;
    luaRuntime.eventCoroutineActorId                            = 0x100;
    const std::uint32_t owner                                   = bahamut::map::MakeNpcActorId(23001, 5);
    REQUIRE(StartClientEvent(runtime, owner, 1, "talkDefault").Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session->eventCoroutineWait.has_value());

    std::uint8_t selector = 3;
    SECTION("is removed when the script did not kick it")
    {
    }
    SECTION("is admitted when the script kicked it")
    {
        selector                                        = 2;
        session->eventCoroutineWait->expectedEventStart = bahamut::map::MapEventCoroutineWait::EventStart{
            kEndRequestCommandActor, 0, "commandJudgeMode"
        };
    }

    const auto staged = StartClientEvent(runtime, kEndRequestCommandActor, 50, "commandJudgeMode");

    REQUIRE(staged.clientSends.size() == 1);
    CHECK(staged.clientSends[0].payload[4] == selector);
    CHECK(luaRuntime.eventHookCalls.size() == 1);
    REQUIRE(session->eventCoroutineWait.has_value());
    CHECK(session->eventCoroutineWait->coroutineId == 0xE02);
    CHECK(session->currentEventName == "talkDefault");

    if (selector == 2)
    {
        bahamut::map::MapLuaRuntimeStatus complete;
        complete.executed = true;
        luaRuntime.eventResumeStatuses.push_back(complete);
        REQUIRE(StartClientEvent(runtime, kEndRequestCommandActor, 0, "commandJudgeMode").Succeeded());
        REQUIRE(luaRuntime.eventResumeCalls.size() == 1);
        CHECK(luaRuntime.eventResumeCalls[0].coroutineId == 0xE02);
    }
}
