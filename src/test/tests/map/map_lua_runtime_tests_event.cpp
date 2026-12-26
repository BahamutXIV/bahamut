#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "harness/test_char.h"
#include "map_lua_runtime_tests_common.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "spell.h"

#include <catch2/catch_test_macros.hpp>
#include <sol/sol.hpp>

using namespace bahamut::test::map_lua_runtime;

TEST_CASE("PrivateAreaPastExit routes only the matching private exit", "[map][lua][private-area][map-lua-runtime-event]")
{
    using namespace bahamut::map;
    MapSession session                        = MakeSession();
    session.character->currentPrivateArea     = "PrivateAreaMasterPast";
    session.character->currentPrivateAreaType = 3;
    MapLuaStaticActorEntry actor{
        MakeNpcActorId(session.zoneId, 7), "past_exit_probe", 1290002, "chara/npc/object/PrivateAreaPastExit", "PrivateAreaPastExit"
    };
    actor.privateAreaName     = "PrivateAreaMasterPast";
    actor.privateAreaLevel    = 3;
    session.currentEventOwner = actor.actorId;
    session.currentEventType  = 2;
    session.currentEventName  = "exit";
    session.streamedActorIds.push_back(actor.actorId);
    bool expectWarp     = false;
    bool expectMessage  = false;
    bool expectExecuted = true;

    SECTION("exit delegates to the public-area owner")
    {
        expectWarp = true;
    }
    SECTION("caution only sends its existing message")
    {
        session.currentEventName = "caution";
        expectMessage            = true;
    }
    SECTION("exit in public space is ignored")
    {
        session.character->currentPrivateArea.reset();
        session.character->currentPrivateAreaType = 0;
        actor.privateAreaName.clear();
        actor.privateAreaLevel = 0;
    }
    SECTION("exit for another private area is ignored")
    {
        session.character->currentPrivateArea = "OtherPrivateArea";
        expectExecuted                        = false;
    }
    SECTION("exit for another private-area type is ignored")
    {
        session.character->currentPrivateAreaType = 4;
        expectExecuted                            = false;
    }
    std::vector<MapLuaStaticActorEntry> actors{ actor };

    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.PreloadGlobalScript().Succeeded());
    LuaHostMapRuntime         luaRuntime(host, ProjectStaticActors(), std::move(actors));
    const MapLuaRuntimeStatus status =
        luaRuntime.CallEventStartedHook(session, session.zoneId, "sea0Field01");
    REQUIRE(status.Succeeded());
    CHECK(status.executed == expectExecuted);
    CHECK(status.runtimeActions.size() == static_cast<std::size_t>(expectExecuted + expectWarp + expectMessage));
    CHECK(std::count_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const MapLuaRuntimeAction& action)
                        {
                            return action.kind == MapLuaRuntimeActionKind::WorldManagerWarpToPublicArea;
                        }) == (expectWarp ? 1 : 0));
    CHECK(std::count_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const MapLuaRuntimeAction& action)
                        {
                            return action.kind == MapLuaRuntimeActionKind::SendGameMessage && action.textId == 34109;
                        }) == (expectMessage ? 1 : 0));
    CHECK(std::count_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const MapLuaRuntimeAction& action)
                        {
                            return action.kind == MapLuaRuntimeActionKind::EndEvent;
                        }) == (expectExecuted ? 1 : 0));
}

TEST_CASE("PrivateAreaPastExit leaves to the parent zone public position", "[map][lua][private-area][map-lua-runtime-event]")
{
    using namespace bahamut::map;
    MapSession              fixture          = MakeSession();
    bahamut::test::TestChar characterFixture = bahamut::test::TestChar::Create(*fixture.character);
    ZoneRegistry            zones            = MakeZoneRegistry();
    MapLuaStaticActorEntry  actor{
        MakeNpcActorId(fixture.zoneId, 7), "past_exit_probe", 1290002, "chara/npc/object/PrivateAreaPastExit", "PrivateAreaPastExit"
    };
    actor.privateAreaName  = "PrivateAreaMasterPast";
    actor.privateAreaLevel = 3;
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.PreloadGlobalScript().Succeeded());
    LuaHostMapRuntime luaRuntime(host, ProjectStaticActors(), { actor });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    SeededMapRuntime runtime(zones, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded());
    MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    session->character->currentPrivateArea     = actor.privateAreaName;
    session->character->currentPrivateAreaType = actor.privateAreaLevel;
    session->character->position               = { 9.0, 8.0, 7.0, 1.5 };
    session->streamedActorIds.push_back(actor.actorId);
    std::uint32_t     expectedZone     = fixture.zoneId;
    CharacterPosition expectedPosition = session->character->position;
    REQUIRE_FALSE(session->character->scenarioQuests.empty());
    const auto quest = session->character->scenarioQuests.front();
    const auto event = BuildEventStartPacket(0x100, actor.actorId, actor.actorId, 0x410, 0x510, 2, "exit", { 0x0F });
    REQUIRE(event.has_value());
    const MapRuntimeResult result = ProcessClientSubPacket(runtime, *event);
    REQUIRE(result.error == MapRuntimeError::None);
    REQUIRE(result.zoneInPlans.size() == 1);
    CHECK(result.zoneInPlans.front().areaKind == ZoneAreaKind::PublicZone);
    CHECK(result.zoneInPlans.front().zoneId == expectedZone);
    CHECK(session->character->currentZoneId == expectedZone);
    CHECK_FALSE(session->character->currentPrivateArea.has_value());
    CHECK(session->character->currentPrivateAreaType == 0);
    CHECK(session->character->currentContentInstanceId == 0);
    CHECK_FALSE(session->character->contentReturn.has_value());
    CHECK(session->character->position.x == expectedPosition.x);
    CHECK(session->character->position.y == expectedPosition.y);
    CHECK(session->character->position.z == expectedPosition.z);
    CHECK(session->character->position.rotation == expectedPosition.rotation);
    REQUIRE_FALSE(session->character->scenarioQuests.empty());
    CHECK(session->character->scenarioQuests.front().questId == quest.questId);
    CHECK(session->character->scenarioQuests.front().currentPhase == quest.currentPhase);
}

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

// EndEvent carries no owner on the wire: the event type is at 0x08 and the
// event name starts at 0x09.
[[nodiscard]] static bool SendsEndEventFor(
    const bahamut::map::MapRuntimeResult& result,
    std::uint8_t                          eventType,
    std::string_view                      eventName)
{
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [eventType, eventName](const bahamut::protocol::SubPacket& sent)
        {
            return HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent) &&
                   sent.payload.size() > 0x09 &&
                   ReadUInt8At(sent.payload, 0x08) == eventType &&
                   PayloadContainsString(sent, eventName);
        });
}

[[nodiscard]] static std::filesystem::path TraceEventsLogDir()
{
    return std::filesystem::temp_directory_path() / "bahamut_map_lua_runtime_tests";
}

class TraceEventsCapture
{
public:
    TraceEventsCapture(bool traceEvents, std::string& output, std::string_view logFileName)
    : previousSettings_(bahamut::common::ActiveLogSettings())
    , output_(output)
    {
        bahamut::common::LogSettings settings;
        settings.debugEvents = traceEvents;
        bahamut::common::SetActiveLogSettings(settings);

        std::error_code errorCode;
        std::filesystem::create_directories(TraceEventsLogDir(), errorCode);
        bahamut::common::InitializeLog("maplogcapture", (TraceEventsLogDir() / logFileName).string());
        bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);

        capture_.emplace();
    }

    ~TraceEventsCapture()
    {
        bahamut::common::ShutdownLog();
        output_ = capture_->Text();
        capture_.reset();
        bahamut::common::SetActiveLogSettings(previousSettings_);
    }

    TraceEventsCapture(const TraceEventsCapture&)            = delete;
    TraceEventsCapture& operator=(const TraceEventsCapture&) = delete;

private:
    bahamut::common::LogSettings             previousSettings_;
    std::string&                             output_;
    std::optional<bahamut::test::LogCapture> capture_;
};

static void SeedStarterContentRoster(
    bahamut::map::MapSession& session,
    std::uint32_t             directorActorId,
    std::uint32_t             zoneId)
{
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.parentZoneId    = session.zoneId;
    contentArea.directorActorId = directorActorId;

    for (const bahamut::map::MapContentBattleSpawnPoint& spawnPoint :
         ProductionMobSpawnPoints().SpawnPoints())
    {
        if (spawnPoint.zoneId != zoneId)
        {
            continue;
        }
        bahamut::map::MapContentActorState rosterActor;
        rosterActor.contentAreaId = 0;
        rosterActor.actorNumber   = spawnPoint.battleNpcId;
        rosterActor.actorId       = bahamut::map::MakeContentBattleNpcActorId(
            spawnPoint.zoneId, 0, spawnPoint.battleNpcId);
        rosterActor.actorClassId    = spawnPoint.actorClassId;
        rosterActor.battleNpcId     = spawnPoint.battleNpcId;
        rosterActor.battleNpcPoolId = spawnPoint.battleNpcPoolId;
        rosterActor.isBattleNpc     = true;
        rosterActor.isHostile       = spawnPoint.isHostile;
        rosterActor.uniqueId        = std::string(spawnPoint.uniqueId);
        rosterActor.position        = spawnPoint.position;
        contentArea.spawnedActorIds.push_back(rosterActor.actorId);
        contentArea.spawnedActors.push_back(std::move(rosterActor));
    }

    session.contentAreas.push_back(std::move(contentArea));
}

static std::filesystem::path EventBridgeScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_event_bridge";
}

struct LuaEventFailureFixture
{
    bahamut::map::MapSession                                fixtureSession   = MakeSession();
    bahamut::test::TestChar                                 characterFixture = bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry                              zoneRegistry     = MakeZoneRegistry();
    bahamut::lua::LuaHost                                   host{ EventBridgeScriptsRoot() };
    const std::uint32_t                                     actorId = bahamut::map::MakeNpcActorId(23001, 7);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> actors  = {
        { actorId, "event_failure_actor", 1000457, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime{ host, {}, actors };
    bahamut::map::SeededMapRuntime  runtime{ zoneRegistry, luaRuntime };

    LuaEventFailureFixture()
    {
        sol::state_view state(host.RawState());
        REQUIRE(state.safe_script(R"(
local entity = bahamut.actorTemplate._byClassPath['actor_templates/populace/PopulaceStandard']
local failedOnce = false
entity.onEventStarted = function(player, npc, eventName)
    if eventName == 'failStart' then
        error('event failure probe')
    end
    if eventName == 'failOnce' and not failedOnce then
        failedOnce = true
        error('event failure probe')
    end
    if eventName == 'directUpdate' then
        return
    end
    if eventName == 'signalFailure' then
        coroutine.yield('_WAIT_SIGNAL', 'eventFailure')
    elseif eventName == 'timeFailure' then
        coroutine.yield('_WAIT_TIME', 1)
    elseif eventName == 'kickFailure' then
        player:kickEvent(npc, 'resumeFailure')
        coroutine.yield('_WAIT_EVENT', player)
    else
        player:runEventFunction('openChoice')
        coroutine.yield('_WAIT_EVENT', player)
    end
    error('event failure probe')
end
entity.onEventUpdate = function(player, npc)
    error('event failure probe')
end
)",
                                  sol::script_pass_on_error)
                    .valid());
        luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
        runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
        REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    }

    bahamut::map::MapRuntimeResult Start(std::string_view name, std::uint8_t type = 3)
    {
        const auto packet = BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, type, name, { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    }

    bahamut::map::MapRuntimeResult Update(const std::vector<std::uint8_t>& params = { 0x0F })
    {
        const auto packet = BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, params);
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    }

    void RequireClosed(const bahamut::map::MapRuntimeResult& result)
    {
        REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
        REQUIRE(std::count_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                              {
                                  return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                              }) == 1);
        REQUIRE(ContainsOpcodeWithString(result, bahamut::protocol::MapServerOpcode::SendMessage, "[LuaError]"));
        for (const auto& packet : result.clientSends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent) ||
                HasOpcode(packet, bahamut::protocol::MapServerOpcode::SendMessage))
            {
                REQUIRE(packet.header.targetId == 0x100);
            }
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SendMessage))
            {
                REQUIRE(ReadUInt32At(packet.payload, bahamut::protocol::map::kSendMessageTypeOffset) == bahamut::protocol::map::kMessageTypeSystemError);
            }
        }
        const auto* session = runtime.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        REQUIRE(session->currentEventOwner == 0);
        REQUIRE(session->currentEventName.empty());
        REQUIRE_FALSE(session->eventCoroutineWait.has_value());
        REQUIRE_FALSE(session->backgroundCoroutineWait.has_value());
        REQUIRE_FALSE(session->eventCoroutineScope.has_value());
        REQUIRE_FALSE(session->backgroundCoroutineScope.has_value());
    }
};

static std::filesystem::path WorldVarsScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_world_vars";
}

static std::filesystem::path EnpcDrainOrderScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_enpc_drain_order";
}

static std::filesystem::path EventResultScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_event_result";
}

static std::filesystem::path ContentActorTalkScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_content_actor_talk";
}

static std::optional<bahamut::protocol::SubPacket> BuildChatMessagePacket(
    std::uint32_t    sessionId,
    std::string_view message)
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kChatMessagePrefixSize + bahamut::protocol::map::kChatMessageTextSize);
    const std::vector<std::uint8_t> messageBytes(message.begin(), message.end());
    if (!payload.WriteUInt64(0) || !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) || !payload.WriteUInt32(bahamut::protocol::map::kMessageTypeGeneralInfo) || !payload.WriteBytes(messageBytes) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
        sessionId,
        payload.Bytes());
}

static std::filesystem::path EscortWalkScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_escort_walk";
}

struct EnpcDrainOrderProbe
{
    bool                        dispatched      = false;
    bool                        updateSucceeded = false;
    std::optional<double>       derivedPhase;
    std::uint32_t               journalPhase = 0;
    std::optional<std::uint8_t> ydaFlag;
};

// Drives one onEventUpdate that records a phase transition and an ENpc
// re-derivation, then reports what the re-derivation saw. The nested variant
// prepends an incrementCounter whose completion check fires a same-session
// nested hook before the transition.
static EnpcDrainOrderProbe RunEnpcDrainOrderProbe(bool failQuestPersistence, bool nestedActor = false)
{
    EnpcDrainOrderProbe                                       probe;
    bahamut::map::MapSession                                  fixtureSession = MakeSession();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    if (failQuestPersistence)
    {
        characterInterface.db.onFailure(
            std::string(bahamut::map::kSaveCharacterScenarioQuestSql), 1146);
    }

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EnpcDrainOrderScriptsRoot());

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(23001, 9);
    const std::string                                       classPath          = nestedActor
                                                                                     ? "chara/npc/populace/PopulaceEnpcDrainOrderNested"
                                                                                     : "chara/npc/populace/PopulaceEnpcDrainOrder";
    const std::string                                       templateName       = nestedActor ? "PopulaceEnpcDrainOrderNested" : "PopulaceEnpcDrainOrder";
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId,
          "enpc_drain_order",
          1000457,
          classPath,
          templateName }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, npcActorId, 0x411, 0x511, 0x611, 3, LuaNumberTail({ 1 }));
    if (!eventStart.has_value() || !eventUpdate.has_value())
    {
        return probe;
    }

    if (!runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded())
    {
        return probe;
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr || !session->character.has_value())
    {
        return probe;
    }
    bahamut::map::HydrateActiveQuestsFromCharacter(*session);

    if (!ProcessClientSubPacket(runtime, *eventStart).Succeeded())
    {
        return probe;
    }

    probe.dispatched      = true;
    probe.updateSucceeded = ProcessClientSubPacket(runtime, *eventUpdate).Succeeded();
    probe.derivedPhase    = host.GetGlobalNumber("ENPC_DRAIN_ORDER_DERIVED_PHASE");

    const bahamut::map::MapSession* settled = runtime.Sessions().GetSession(0x100);
    if (settled == nullptr || !settled->character.has_value())
    {
        return probe;
    }
    for (const bahamut::map::CharacterScenarioQuest& quest : settled->character->scenarioQuests)
    {
        if (quest.questId == 110001)
        {
            probe.journalPhase = quest.currentPhase;
        }
    }
    const auto active = settled->activeQuests.find(110001);
    if (active != settled->activeQuests.end())
    {
        const bahamut::map::QuestEnpc* yda = active->second.state.GetEnpc(1001000);
        if (yda != nullptr)
        {
            probe.ydaFlag = yda->questFlagType;
        }
    }
    return probe;
}

struct EventResultProbe
{
    bool                  dispatched      = false;
    bool                  updateSucceeded = false;
    std::optional<double> seenResult;
    std::optional<double> marker;
};

// Drives one onEventUpdate carrying a numeric client choice and reports what
// content read back through player:getEventResult(), proving the decoded result
// survives the event-update pipeline into keyed completion ownership.
static EventResultProbe RunEventResultProbe(std::int32_t choice)
{
    EventResultProbe         probe;
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EventResultScriptsRoot());

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(23001, 9);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId,
          "event_result",
          1000457,
          "chara/npc/populace/PopulaceEventResultProbe",
          "PopulaceEventResultProbe" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, npcActorId, 0x411, 0x511, 0x611, 3, LuaNumberTail({ choice }));
    if (!eventStart.has_value() || !eventUpdate.has_value())
    {
        return probe;
    }

    if (!runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded())
    {
        return probe;
    }

    if (!ProcessClientSubPacket(runtime, *eventStart).Succeeded())
    {
        return probe;
    }

    probe.dispatched      = true;
    probe.updateSucceeded = ProcessClientSubPacket(runtime, *eventUpdate).Succeeded();
    probe.seenResult      = host.GetGlobalNumber("EVENT_RESULT_PROBE_SEEN");
    probe.marker          = host.GetGlobalNumber("EVENT_RESULT_PROBE_MARKER");
    return probe;
}

struct SceneCancelProbe
{
    std::optional<double> resumed;
    std::optional<double> nextStart;
};

// Parks a talk on a client call, answers it with the given kind word, then talks
// again. Records player:isSceneCancelled() after the reply and at the next start.
static SceneCancelProbe RunSceneCancelProbe(std::uint32_t kind)
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EventResultScriptsRoot());

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(23001, 13);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId,
          "scene_cancel",
          1000457,
          "chara/npc/populace/PopulaceSceneCancelProbe",
          "PopulaceSceneCancelProbe" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, npcActorId, 0x411, kind, 0x611, 1, { 0x0F });
    if (!eventStart.has_value() || !eventUpdate.has_value() ||
        !runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded() ||
        !ProcessClientSubPacket(runtime, *eventStart).Succeeded() ||
        !ProcessClientSubPacket(runtime, *eventUpdate).Succeeded())
    {
        return {};
    }

    SceneCancelProbe probe;
    probe.resumed = host.GetGlobalNumber("SCENE_CANCEL_PROBE_SEEN");
    if (host.ClearGlobal("SCENE_CANCEL_PROBE_AT_START").Succeeded() && ProcessClientSubPacket(runtime, *eventStart).Succeeded())
    {
        probe.nextStart = host.GetGlobalNumber("SCENE_CANCEL_PROBE_AT_START");
    }
    return probe;
}

// Routes a real packet through a PopulaceStandard-shaped template into the
// production quest_dispatch, so the recorded value is the trailing result a
// registered section's completion handler actually received.
struct InterfaceEventResultProbe
{
    bool                  dispatched = false;
    std::optional<double> handlerResult;
    bool                  sawHandlerResult = false;
};

static InterfaceEventResultProbe RunInterfaceEventResultProbe(const std::vector<std::uint8_t>& luaTail)
{
    InterfaceEventResultProbe probe;
    bahamut::map::MapSession  fixtureSession = MakeSession();
    bahamut::test::TestChar   characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EventResultScriptsRoot());

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(23001, 12);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId,
          "event_result_interface",
          1000457,
          "chara/npc/populace/PopulaceEventResultInterface",
          "PopulaceEventResultInterface" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, npcActorId, 0x411, 0x511, 0x611, 3, luaTail);
    if (!eventStart.has_value() || !eventUpdate.has_value())
    {
        return probe;
    }

    if (!runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded())
    {
        return probe;
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr || !session->character.has_value())
    {
        return probe;
    }
    bahamut::map::HydrateActiveQuestsFromCharacter(*session);

    if (!ProcessClientSubPacket(runtime, *eventStart).Succeeded())
    {
        return probe;
    }

    probe.dispatched       = ProcessClientSubPacket(runtime, *eventUpdate).Succeeded();
    probe.handlerResult    = host.GetGlobalNumber("EVENT_RESULT_INTERFACE_HANDLER");
    probe.sawHandlerResult = probe.handlerResult.has_value();
    return probe;
}

// Answers one event with a choice, parks its coroutine, then resumes it with a
// fresh EventStart that carries no params of its own.
struct StaleEventResultProbe
{
    bool                  resumed = false;
    std::optional<double> beforePark;
    std::optional<double> afterResume;
    bool                  sawAfterResume = false;
};

static StaleEventResultProbe RunStaleEventResultProbe()
{
    StaleEventResultProbe    probe;
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EventResultScriptsRoot());

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(23001, 11);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId,
          "event_result_stale",
          1000457,
          "chara/npc/populace/PopulaceEventResultStale",
          "PopulaceEventResultStale" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> firstStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 3, "staleEventA", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> answeredUpdate =
        BuildEventUpdatePacket(0x100, npcActorId, 0x411, 0x511, 0x611, 3, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> resumingStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x412, 0x512, 5, "staleEventB", { 0x0F });
    if (!firstStart.has_value() || !answeredUpdate.has_value() ||
        !resumingStart.has_value())
    {
        return probe;
    }

    if (!runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded())
    {
        return probe;
    }

    if (!ProcessClientSubPacket(runtime, *firstStart).Succeeded() ||
        !ProcessClientSubPacket(runtime, *answeredUpdate).Succeeded())
    {
        return probe;
    }

    probe.beforePark     = host.GetGlobalNumber("EVENT_RESULT_STALE_BEFORE_PARK");
    probe.resumed        = ProcessClientSubPacket(runtime, *resumingStart).Succeeded() &&
                           host.GetGlobalNumber("EVENT_RESULT_STALE_RESUMED") == 1.0;
    probe.afterResume    = host.GetGlobalNumber("EVENT_RESULT_STALE_AFTER_RESUME");
    probe.sawAfterResume = probe.afterResume.has_value();
    return probe;
}

static void RunMapRuntimeCommandEndEventPreservesBackgroundPark(
    bool         traceEvents,
    std::string& traceOutput)
{
    TraceEventsCapture       capture(traceEvents, traceOutput, "command-end-event-park.log");
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 166;
    fixtureSession.character->currentZoneId = 166;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->actorState    = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::uint32_t commandActorId =
        bahamut::map::kStaticActorIdBase | 0x00005209U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest },
        { commandActorId, "ActivateCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "command endEvent park static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value()), "command endEvent park packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "command endEvent park should keep session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    static_cast<void>(ProcessClientSubPacket(runtime, *eventStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));

    const bahamut::map::MapSession* onSignal = runtime.Sessions().GetSession(0x100);
    const bool                      parkedOnPlayerActive =
        onSignal != nullptr && onSignal->backgroundCoroutineWait.has_value() && onSignal->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal && onSignal->backgroundCoroutineWait->signalName == "playerActive";
    BAHAMUT_REQUIRE(parkedOnPlayerActive, "quest coroutine should park on waitForSignal(playerActive) before the F press");

    std::optional<bahamut::protocol::SubPacket> commandEventStart =
        BuildEventStartPacket(0x100, 0x100, commandActorId, 0x410, 0x510, 2, "commandForced", { 0x0F });
    BAHAMUT_REQUIRE(commandEventStart.has_value(), "command endEvent park F-press packet should build");

    bahamut::map::MapRuntimeResult commandResult =
        ProcessClientSubPacket(runtime, *commandEventStart);

    bool sawEndEvent = false;
    for (const bahamut::protocol::SubPacket& sent : commandResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent))
        {
            sawEndEvent = true;
            break;
        }
    }

    const bahamut::map::MapSession* afterCommand = runtime.Sessions().GetSession(0x100);
    const bool                      stillParkedOnTimeWait =
        afterCommand != nullptr && afterCommand->backgroundCoroutineWait.has_value() && afterCommand->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && afterCommand->backgroundCoroutineWait->waitSeconds == 1.0;

    runtime.TickEventCoroutines(1000);
    runtime.TickEventCoroutines(2100);
    const bool hasPendingSends = runtime.HasPendingSessionSends(0x100);

    std::vector<bahamut::protocol::SubPacket> drained =
        runtime.DrainPendingSessionSends(0x100);
    bool                         sawKickEventContinue = false;
    std::optional<std::uint32_t> kickedOwner;
    for (const bahamut::protocol::SubPacket& sent : drained)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::KickEvent))
        {
            sawKickEventContinue = true;
            // KickEvent carries the owner the client answers at payload 0x04.
            kickedOwner = ReadUInt32At(sent.payload, 0x04);
            break;
        }
    }

    // The re-arm parks with no client event open, so only the kick lets the
    // kicked owner's EventStart resume it.
    const bahamut::map::MapSession* afterKick = runtime.Sessions().GetSession(0x100);
    const bool                      parkedOnKick =
        kickedOwner.has_value() && afterKick != nullptr &&
        afterKick->eventCoroutineWait.has_value() &&
        afterKick->eventCoroutineWait->eventOwner != *kickedOwner &&
        afterKick->eventCoroutineWait->expectedEventStart.has_value() &&
        afterKick->eventCoroutineWait->expectedEventStart->eventOwner == *kickedOwner &&
        afterKick->eventCoroutineWait->expectedEventStart->eventType == 5 &&
        afterKick->eventCoroutineWait->expectedEventStart->eventName == "noticeEvent";

    std::optional<bahamut::protocol::SubPacket> kickAnswer =
        BuildEventStartPacket(0x100, 0x100, kickedOwner.value_or(0), 0x412, 0x512, 5, "noticeEvent", { 0x0F });
    BAHAMUT_REQUIRE(kickAnswer.has_value(), "command endEvent park kick-answer packet should build");
    bahamut::map::MapRuntimeResult kickAnswerResult =
        ProcessClientSubPacket(runtime, *kickAnswer);
    const bahamut::map::MapSession* afterKickAnswer = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(commandResult.Succeeded(), "command endEvent park F-press dispatch should succeed");
    BAHAMUT_REQUIRE(sawEndEvent, "the real ActivateCommand should send its own EndEvent");
    BAHAMUT_REQUIRE(stillParkedOnTimeWait, "the background quest's wait(1) park must survive the command's endEvent");
    BAHAMUT_REQUIRE(hasPendingSends, "the resumed quest coroutine should accumulate sends after the wait(1) elapses");
    BAHAMUT_REQUIRE(sawKickEventContinue, "the resumed quest coroutine should reach its kickEventContinue re-arm");
    BAHAMUT_REQUIRE(parkedOnKick, "the kickEventContinue park should record the kicked director, not own it");
    BAHAMUT_REQUIRE(kickAnswerResult.Succeeded(), "the kicked director's EventStart should process");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(kickAnswerResult, "processTtrBtl002"), "the kicked director's EventStart should resume the park into the followup stage");
    BAHAMUT_REQUIRE(!ContainsOpcode(kickAnswerResult, bahamut::protocol::MapServerOpcode::EndEvent), "the kicked director's EventStart must not be ended as a stray");
    BAHAMUT_REQUIRE((afterKickAnswer != nullptr && afterKickAnswer->eventCoroutineWait.has_value() && kickedOwner == afterKickAnswer->currentEventOwner), "the followup stage should park under the kicked director's event");
}

static void RunMapRuntimeSessionEndPurgesPark(
    std::uint32_t destinationZoneId,
    std::string&  traceOutput)
{
    TraceEventsCapture capture(
        true,
        traceOutput,
        "session-end-purges-park-" + std::to_string(destinationZoneId) + ".log");
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 166;
    fixtureSession.character->currentZoneId = 166;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "session end park static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    bahamut::ipc::ZoneTransferDestination destination;
    destination.destinationZoneId = destinationZoneId;
    bahamut::ipc::SessionEnd sessionEnd{ 0x100, destination };
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value()), "session end park packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "session end park should keep session before teardown");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    static_cast<void>(ProcessClientSubPacket(runtime, *eventStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));

    bahamut::map::MapSession* parked = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((parked != nullptr && parked->backgroundCoroutineWait.has_value()), "session end scenario should park before teardown");

    // A dialog left open over the duty waiter occupies the other slot, and a
    // teardown owes both of them a purge.
    bahamut::map::MapEventCoroutineWait dialogWait;
    dialogWait.coroutineId     = 0xDEAD;
    dialogWait.actorId         = 0x100;
    dialogWait.eventOwner      = 0x200;
    dialogWait.eventType       = 1;
    dialogWait.eventName       = "talkDefault";
    parked->eventCoroutineWait = dialogWait;

    const std::uint64_t            coroutineId       = parked->backgroundCoroutineWait->coroutineId;
    const bool                     retainedBeforeEnd = host.HasCoroutine(coroutineId);
    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(sessionEnd);

    BAHAMUT_REQUIRE(retainedBeforeEnd, "Lua host should retain the parked coroutine before session end");
    BAHAMUT_REQUIRE(endResult.Succeeded(), "session end with a parked coroutine should succeed");
    BAHAMUT_REQUIRE(runtime.Sessions().GetSession(0x100) == nullptr, "session end should erase the map session");
    BAHAMUT_REQUIRE(!host.HasCoroutine(coroutineId), "session end should release the parked Lua coroutine");
}

static void DriveGridaniaDisciplineTutorialToPhase10(
    std::uint8_t     mainSkill,
    std::string_view disciplineSignal,
    std::uint32_t    finalBlowAttackerId      = 0x100,
    bool             assertRedamageIdempotent = false)
{
    bahamut::map::MapSession fixtureSession        = MakeSession();
    fixtureSession.zoneId                          = 166;
    fixtureSession.character->currentZoneId        = 166;
    fixtureSession.character->initialTown          = 0;
    fixtureSession.character->parameters.mainSkill = bahamut::ClassIdFromValue(mainSkill);
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "Gridania discipline tutorial static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t                         directorActorId = bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> timeKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x412, 0x512, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> secondTutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x413, 0x513, 0x613, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value() && timeKickStart.has_value() && secondTutorialUpdate.has_value()), "Gridania discipline tutorial packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "Gridania discipline tutorial should prime session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    SeedStarterContentRoster(*session, directorActorId, 166);

    static_cast<void>(ProcessClientSubPacket(runtime, *eventStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));
    static_cast<void>(runtime.ResumeLuaSignal(0x100, "playerActive"));
    static_cast<void>(runtime.ResumeLuaTime(0x100, 1.0));
    static_cast<void>(ProcessClientSubPacket(runtime, *timeKickStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *secondTutorialUpdate));

    const auto signalWait = [&runtime]() -> std::string
    {
        const bahamut::map::MapSession* current = runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->backgroundCoroutineWait.has_value() || current->backgroundCoroutineWait->waitKind != bahamut::map::MapCoroutineWaitKind::Signal)
        {
            return {};
        }
        return current->backgroundCoroutineWait->signalName;
    };

    const std::uint32_t mob1 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000);
    const std::uint32_t mob2 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166001);
    const std::uint32_t mob3 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166002);
    for (const std::uint32_t mobId : { mob1, mob2, mob3 })
    {
        bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobId);
        mob.actorId                 = mobId;
        mob.classId                 = 2;
        mob.hpMax                   = 100;
        mob.hp                      = 100;
        mob.currentAIState          = bahamut::map::MobAIState::Idle;
    }

    const bool atDisciplineSignal = signalWait() == disciplineSignal;
    static_cast<void>(runtime.ResumeLuaSignal(0x100, std::string(disciplineSignal)));
    const bool atBattleComplete = signalWait() == "battleComplete";

    static_cast<void>(runtime.DamageMob(mob1, 0x100, 100));
    const bahamut::map::MobState* mob1State                = runtime.Mobs().Get(mob1);
    const bool                    mob1Dead                 = mob1State != nullptr && mob1State->currentAIState == bahamut::map::MobAIState::Dead;
    const bool                    afterKill1BattleComplete = signalWait() == "battleComplete";
    static_cast<void>(runtime.DamageMob(mob2, 0x100, 100));
    const bool afterKill2BattleComplete = signalWait() == "battleComplete";
    static_cast<void>(runtime.DamageMob(mob3, finalBlowAttackerId, 100));

    const auto waitKind = [&runtime]()
        -> std::optional<bahamut::map::MapCoroutineWaitKind>
    {
        const bahamut::map::MapSession* current =
            runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->backgroundCoroutineWait.has_value())
        {
            return std::nullopt;
        }
        return current->backgroundCoroutineWait->waitKind;
    };
    const auto phaseOf = [&runtime]() -> std::uint32_t
    {
        const bahamut::map::MapSession* current =
            runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->character.has_value())
        {
            return 0;
        }
        for (const bahamut::map::CharacterScenarioQuest& quest :
             current->character->scenarioQuests)
        {
            if (quest.questId == 110005U)
            {
                return quest.currentPhase;
            }
        }
        return 0;
    };
    bool redamageWasIdempotent = true;
    if (assertRedamageIdempotent)
    {
        const std::optional<bahamut::map::MapCoroutineWaitKind> kindBefore =
            waitKind();
        const std::uint32_t phaseBefore = phaseOf();
        static_cast<void>(runtime.DamageMob(mob3, finalBlowAttackerId, 100));
        redamageWasIdempotent =
            kindBefore.has_value() && *kindBefore == bahamut::map::MapCoroutineWaitKind::Time && waitKind() == kindBefore && phaseOf() == phaseBefore;
    }

    const bahamut::map::MapSession* afterKillSession =
        runtime.Sessions().GetSession(0x100);
    const double afterKill3WaitSeconds =
        afterKillSession != nullptr && afterKillSession->backgroundCoroutineWait.has_value() ? afterKillSession->backgroundCoroutineWait->waitSeconds : 0.0;
    static_cast<void>(runtime.ResumeLuaTime(0x100, 3.0));

    const bahamut::map::MapSession* afterRenderSettleSession =
        runtime.Sessions().GetSession(0x100);
    const bool afterRenderSettleTimeWait = afterRenderSettleSession != nullptr && afterRenderSettleSession->backgroundCoroutineWait.has_value() && afterRenderSettleSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && afterRenderSettleSession->backgroundCoroutineWait->waitSeconds == 2.0;

    std::optional<bahamut::protocol::SubPacket> winKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x414, 0x514, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> winDelegateUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x415, 0x515, 0x615, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((winKickStart.has_value() && winDelegateUpdate.has_value()), "Gridania discipline win-sequence packets should build");
    static_cast<void>(runtime.ResumeLuaTime(0x100, 2.0));
    static_cast<void>(ProcessClientSubPacket(runtime, *winKickStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *winDelegateUpdate));

    const bahamut::map::MapSession* finalSession =
        runtime.Sessions().GetSession(0x100);
    std::uint32_t questPhase = 0;
    if (finalSession != nullptr && finalSession->character.has_value())
    {
        for (const bahamut::map::CharacterScenarioQuest& quest :
             finalSession->character->scenarioQuests)
        {
            if (quest.questId == 110005U)
            {
                questPhase = quest.currentPhase;
            }
        }
    }

    BAHAMUT_REQUIRE(atDisciplineSignal, "the non-DoW opener should wait on its discipline signal");
    BAHAMUT_REQUIRE(atBattleComplete, "the discipline signal should advance the director to the battleComplete gate");
    BAHAMUT_REQUIRE(mob1Dead, "the first content mob should die from real lethal damage");
    BAHAMUT_REQUIRE(afterKill1BattleComplete, "the first kill should hold the director on the battleComplete gate");
    BAHAMUT_REQUIRE(afterKill2BattleComplete, "the second kill should hold the director on the battleComplete gate");
    BAHAMUT_REQUIRE(redamageWasIdempotent, "re-damaging a defeated hostile should not re-advance the director");
    BAHAMUT_REQUIRE(afterKill3WaitSeconds == 3.0, "the last hostile kill should park the discipline opener on the render-settle wait(3) beat");
    BAHAMUT_REQUIRE(afterRenderSettleTimeWait, "the render-settle beat should resume into the win-tail wait(2) park");
    BAHAMUT_REQUIRE(questPhase == 10, "the win sequence should advance Sundered Skies to phase 10");
}

static void DriveGridaniaMagicTutorialToPhase10(bool firstSpellFinishesBattle = false, bool spellBeforeDelay = false)
{
    bahamut::map::MapSession fixtureSession        = MakeSession();
    fixtureSession.zoneId                          = 166;
    fixtureSession.character->currentZoneId        = 166;
    fixtureSession.character->initialTown          = 0;
    fixtureSession.character->parameters.mainSkill = bahamut::ClassId::Cnj;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back(
        { .slot = 0, .questId = 110005, .questData = "{}", .currentPhase = 5 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest },
        { bahamut::map::kStaticActorIdBase | 21001U, "ActivateCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "Gridania magic tutorial static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t                         directorActorId = bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> magicUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> magicKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x412, 0x512, 5, "noticeEvent", { 0x0F });
    BAHAMUT_REQUIRE((eventStart.has_value() && magicUpdate.has_value() && magicKickStart.has_value()), "Gridania magic tutorial packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "Gridania magic tutorial should prime session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    SeedStarterContentRoster(*session, directorActorId, 166);

    const bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);
    const bool delegatesBattleIntro = ContainsRunEventFunction(startResult, "processTtrBtl001");
    BAHAMUT_REQUIRE((startResult.Succeeded() && delegatesBattleIntro), "Conjurer should first delegate the common battle intro");

    static_cast<void>(ProcessClientSubPacket(runtime, *magicUpdate));
    const auto activeCommand = BuildEventStartPacket(0x100, 0x100, bahamut::map::kStaticActorIdBase | 21001U, 0x411, 0x511, 2, "commandForced", { 0x0F });
    BAHAMUT_REQUIRE(activeCommand.has_value(), "Conjurer active command should build");
    const auto active       = ProcessClientSubPacket(runtime, *activeCommand);
    const bool entersActive = active.Succeeded() && session->character->actorState == 2;
    BAHAMUT_REQUIRE((entersActive && session->backgroundCoroutineWait.has_value() && session->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time), "Conjurer ActivateCommand should resume playerActive into its time wait");
    static_cast<void>(runtime.ResumeLuaTime(0x100, 1.0));
    const auto retainedId = session->eventCoroutineWait.has_value()
                                ? session->eventCoroutineWait->coroutineId
                                : 0;
    static_cast<void>(ProcessClientSubPacket(runtime, *activeCommand));
    const bool retainsNotice = retainedId != 0 && session->eventCoroutineWait.has_value() &&
                               session->eventCoroutineWait->coroutineId == retainedId;

    const auto pendingNotice =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x412, 0x512, 55, "noticeEvent", { 0x0F });
    BAHAMUT_REQUIRE(pendingNotice.has_value(), "Conjurer pending notice packet should build");
    for (const auto& strayNotice : {
             BuildEventStartPacket(0x100, directorActorId, directorActorId + 1U, 0x412, 0x512, 55, "noticeEvent", { 0x0F }),
             BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x412, 0x512, 55, "talkDefault", { 0x0F }) })
    {
        BAHAMUT_REQUIRE(strayNotice.has_value(), "mismatched pending notice packet should build");
        const auto ignoredNotice = ProcessClientSubPacket(runtime, *strayNotice);
        BAHAMUT_REQUIRE((ignoredNotice.Succeeded() && ignoredNotice.clientSends.size() == 1 && HasOpcode(ignoredNotice.clientSends[0], bahamut::protocol::MapServerOpcode::EndEvent) && ignoredNotice.clientSends[0].payload[4] == 3 && ignoredNotice.clientSends[0].payload[8] == 55 && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == retainedId), "a pending notice with the wrong owner or name must be removed and retain the tutorial wait");
    }
    const auto admittedNotice      = ProcessClientSubPacket(runtime, *pendingNotice);
    const bool admitsPendingNotice = std::any_of(
        admittedNotice.clientSends.begin(), admittedNotice.clientSends.end(), [](const bahamut::protocol::SubPacket& sent)
        {
            return HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent) &&
                   sent.payload.size() > 0x09 && ReadUInt32At(sent.payload, 0) == 0x100 &&
                   sent.payload[4] == 2 && sent.payload[8] == 55 &&
                   PayloadContainsString(sent, "noticeEvent");
        });
    BAHAMUT_REQUIRE((admittedNotice.Succeeded() && admitsPendingNotice && !ContainsOpcode(admittedNotice, bahamut::protocol::MapServerOpcode::UserData) && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == retainedId && session->eventCoroutineWait->expectedEventStart.has_value() && session->eventCoroutineWait->expectedEventStart->eventType == 5 && session->currentEventOwner == 0 && session->currentEventName.empty()), "a pending Conjurer notice must be admitted without consuming the normal notice callback");

    const auto pendingReply = BuildEventUpdatePacket(0x100, directorActorId, 0x414, 0x514, 0x614, 55, { 0x0F });
    BAHAMUT_REQUIRE(pendingReply.has_value(), "pending notice reply packet should build");
    const auto ignoredReply = ProcessClientSubPacket(runtime, *pendingReply);
    BAHAMUT_REQUIRE((ignoredReply.Succeeded() && ignoredReply.clientSends.empty() && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == retainedId), "a pending notice reply must not consume the later normal notice callback");

    const auto followup             = ProcessClientSubPacket(runtime, *magicKickStart);
    const bool delegatesTargetIntro = ContainsRunEventFunction(followup, "processTtrBtl002");
    BAHAMUT_REQUIRE((followup.Succeeded() && delegatesTargetIntro), "Conjurer should delegate the target intro before magic");
    const auto followupUpdate = BuildEventUpdatePacket(0x100, directorActorId, 0x413, 0x513, 0x613, 5, { 0x0F });
    BAHAMUT_REQUIRE(followupUpdate.has_value(), "Conjurer target reply should build");
    const auto targetFinished    = ProcessClientSubPacket(runtime, *followupUpdate);
    const bool replaysMagicEntry = ContainsRunEventFunction(targetFinished, "processTtrBtlMagic001");
    BAHAMUT_REQUIRE((targetFinished.Succeeded() && ContainsOpcode(targetFinished, bahamut::protocol::MapServerOpcode::EndEvent)), "Conjurer target dialogue reply should close its notice");
    const auto combatReadyResult = spellBeforeDelay ? bahamut::map::MapRuntimeResult{} : runtime.ResumeLuaTime(0x100, 1.0);

    const auto signalWait = [&runtime]() -> std::string
    {
        const bahamut::map::MapSession* current = runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->backgroundCoroutineWait.has_value() || current->backgroundCoroutineWait->waitKind != bahamut::map::MapCoroutineWaitKind::Signal)
        {
            return {};
        }
        return current->backgroundCoroutineWait->signalName;
    };

    const std::uint32_t mob1 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000);
    const std::uint32_t mob2 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166001);
    const std::uint32_t mob3 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166002);
    for (const std::uint32_t mobId : { mob1, mob2, mob3 })
    {
        bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobId);
        mob.actorId                 = mobId;
        mob.classId                 = 2;
        mob.hpMax                   = 100;
        mob.hp                      = 100;
        mob.currentAIState          = bahamut::map::MobAIState::Idle;
    }

    const bool waitsForFirstSpell = spellBeforeDelay
                                        ? session->backgroundCoroutineWait.has_value() &&
                                              session->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time
                                        : signalWait() == "spellUsed" &&
                                              session->backgroundCoroutineWait->alternateSignalName == "battleComplete";
    const bool releasesMagicNotice =
        !ContainsOpcode(combatReadyResult, bahamut::protocol::MapServerOpcode::KickEvent) &&
        !session->eventCoroutineWait.has_value() &&
        session->currentEventOwner == 0 && session->currentEventName.empty();
    auto& caster         = *session->character;
    caster.parameters.hp = caster.parameters.hpMax = 1000U;
    caster.parameters.mp = caster.parameters.mpMax = 1000U;
    caster.parameters.mainSkillLevel               = 50U;
    static_cast<void>(caster.classLevels.SetLevelForClassId(bahamut::ClassId::Cnj, 50U));
    caster.currentJob       = bahamut::ClassId::Whm;
    caster.acquiredCommands = { 27355U };
    caster.hotbar.classId   = bahamut::ClassId::Cnj;
    caster.hotbar.entries   = { { 0U, 27355U, 0U } };
    runtime.Commands()      = bahamut::map::LoadCommandAcquisition();
    for (const auto& spell : bahamut::map::LoadSpellList())
    {
        static_cast<void>(runtime.BattleCommands().Register(spell.id, spell.battle));
    }
    auto& spellTarget  = runtime.Mobs().GetOrCreate(mob1);
    spellTarget.zoneId = session->zoneId;
    spellTarget.hp = spellTarget.hpMax = 3000U;
    spellTarget.isHostile              = true;
    spellTarget.position               = caster.position;
    session->magicAccuracy             = 1000U;
    if (firstSpellFinishesBattle)
    {
        static_cast<void>(runtime.DamageMob(mob2, 0x100, 100));
        static_cast<void>(runtime.DamageMob(mob3, 0x100, 100));
        spellTarget.hp = 1U;
    }
    sol::state_view state(host.RawState());
    state.script("math.random = function() return 0.5 end");
    // The draw armed its presentation gate on the wall clock; casts here use a test clock.
    session->activeBattleCommand.SetWeaponDrawReadyAt(0U);
    const auto firstCast = runtime.ProcessCommandRequest(0x100, 27355U, mob1, 1000U);
    BAHAMUT_REQUIRE(firstCast.Succeeded(), "the first tutorial Stone should start with its notice closed");
    auto       firstSpell               = runtime.TickBattleCommandsAt(0x100, 10000U);
    const bool waitsWithoutEarlyMessage = !spellBeforeDelay || std::none_of(
                                                                   firstSpell.clientSends.begin(), firstSpell.clientSends.end(), [](const auto& sent)
                                                                   {
                                                                       return HasOpcode(sent, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender1);
                                                                   });
    if (spellBeforeDelay)
    {
        const auto delayed = runtime.ResumeLuaTime(0x100, 1.0);
        firstSpell.clientSends.insert(firstSpell.clientSends.end(), delayed.clientSends.begin(), delayed.clientSends.end());
    }
    bahamut::map::MapRuntimeResult firstSpellPackets;
    firstSpellPackets.clientSends = firstSpell.clientSends;
    const auto ydaMessageCount    = [questActorId](const auto& result)
    {
        return std::count_if(result.clientSends.begin(), result.clientSends.end(), [questActorId](const auto& sent)
                             {
                                 return HasOpcode(sent, bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender1) &&
                                        sent.payload.size() == 16U && ReadUInt32At(sent.payload, 0) == 1100457U &&
                                        ReadUInt32At(sent.payload, 4) == questActorId && ReadUInt16At(sent.payload, 8) == 89U &&
                                        ReadUInt16At(sent.payload, 10) == 1U && ReadUInt32At(sent.payload, 12) == 0U;
                             });
    };
    const bool sendsYdaOnce           = firstSpell.finalized && ydaMessageCount(firstSpell) == 1;
    const bool opensDefeatEnemyWidget = ContainsOpcode(firstSpellPackets, bahamut::protocol::MapServerOpcode::UserData);
    const bool atBattleComplete       = firstSpellFinishesBattle || signalWait() == "battleComplete";
    const bool leavesCastingAvailable = !ContainsOpcode(firstSpellPackets, bahamut::protocol::MapServerOpcode::KickEvent) &&
                                        !ContainsRunEventFunction(firstSpellPackets, "processTtrBtlMagic001") &&
                                        !session->eventCoroutineWait.has_value() && session->currentEventOwner == 0;
    bool       doesNotRepeatYda       = true;
    if (!firstSpellFinishesBattle)
    {
        session->battleCommandReadyAt.erase(27355U);
        const auto secondCast = runtime.ProcessCommandRequest(0x100, 27355U, mob1, 20000U);
        BAHAMUT_REQUIRE(secondCast.Succeeded(), "Yda's message must leave a second Stone available");
        const auto secondSpell = runtime.TickBattleCommandsAt(0x100, 30000U);
        doesNotRepeatYda       = secondSpell.finalized && ydaMessageCount(secondSpell) == 0 && signalWait() == "battleComplete";
    }

    static_cast<void>(runtime.DamageMob(mob1, 0x100, 3000));
    const bahamut::map::MobState* mob1State                = runtime.Mobs().Get(mob1);
    const bool                    mob1Dead                 = mob1State != nullptr && mob1State->currentAIState == bahamut::map::MobAIState::Dead;
    const bool                    afterKill1BattleComplete = firstSpellFinishesBattle || signalWait() == "battleComplete";
    static_cast<void>(runtime.DamageMob(mob2, 0x100, 100));
    const bool afterKill2BattleComplete = firstSpellFinishesBattle || signalWait() == "battleComplete";
    static_cast<void>(runtime.DamageMob(mob3, 0x100, 100));

    const bahamut::map::MapSession* afterKillSession =
        runtime.Sessions().GetSession(0x100);
    const double afterKill3WaitSeconds =
        afterKillSession != nullptr && afterKillSession->backgroundCoroutineWait.has_value() ? afterKillSession->backgroundCoroutineWait->waitSeconds : 0.0;

    const bahamut::map::MapRuntimeResult renderSettleResult =
        runtime.ResumeLuaTime(0x100, 3.0);
    std::size_t userDataSends = 0;
    for (const bahamut::protocol::SubPacket& sent : renderSettleResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::UserData))
        {
            ++userDataSends;
        }
    }
    const bool renderSettleClosesThenShowsSuccess = userDataSends >= 2;

    const bahamut::map::MapSession* afterRenderSettleSession =
        runtime.Sessions().GetSession(0x100);
    const bool afterRenderSettleEventWait = afterRenderSettleSession != nullptr && afterRenderSettleSession->eventCoroutineWait.has_value() && afterRenderSettleSession->eventCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Event;

    std::optional<bahamut::protocol::SubPacket> domReKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x416, 0x516, 5, "noticeEvent", { 0x0F });
    BAHAMUT_REQUIRE(domReKickStart.has_value(), "Gridania magic win-sequence DoM re-kick packet should build");
    static_cast<void>(ProcessClientSubPacket(runtime, *domReKickStart));

    const bahamut::map::MapSession* afterDomReKickSession =
        runtime.Sessions().GetSession(0x100);
    const bool afterRenderSettleTimeWait = afterDomReKickSession != nullptr && afterDomReKickSession->backgroundCoroutineWait.has_value() && afterDomReKickSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && afterDomReKickSession->backgroundCoroutineWait->waitSeconds == 2.0;

    std::optional<bahamut::protocol::SubPacket> winKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x414, 0x514, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> winDelegateUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x415, 0x515, 0x615, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((winKickStart.has_value() && winDelegateUpdate.has_value()), "Gridania magic win-sequence packets should build");
    static_cast<void>(runtime.ResumeLuaTime(0x100, 2.0));
    static_cast<void>(ProcessClientSubPacket(runtime, *winKickStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *winDelegateUpdate));

    const bahamut::map::MapSession* finalSession =
        runtime.Sessions().GetSession(0x100);
    std::uint32_t questPhase = 0;
    if (finalSession != nullptr && finalSession->character.has_value())
    {
        for (const bahamut::map::CharacterScenarioQuest& quest :
             finalSession->character->scenarioQuests)
        {
            if (quest.questId == 110005U)
            {
                questPhase = quest.currentPhase;
            }
        }
    }

    BAHAMUT_REQUIRE(!replaysMagicEntry, "the post-draw Conjurer lesson must not restart the entry cutscene");
    BAHAMUT_REQUIRE((delegatesBattleIntro && delegatesTargetIntro && entersActive), "Conjurer should draw and learn targeting before its magic stage");
    BAHAMUT_REQUIRE(retainsNotice, "an independent command end should retain the tutorial notice wait");
    BAHAMUT_REQUIRE(opensDefeatEnemyWidget, "the first spell should open the DEFEATENEMY tutorial widget");
    BAHAMUT_REQUIRE((waitsForFirstSpell && waitsWithoutEarlyMessage && ydaMessageCount(combatReadyResult) == 0), "the closed notice should wait for a spell or early battle completion before Yda speaks");
    BAHAMUT_REQUIRE((sendsYdaOnce && leavesCastingAvailable && doesNotRepeatYda), "the first finalized Stone should send captured Yda text 89 once without blocking the second cast");
    BAHAMUT_REQUIRE(releasesMagicNotice, "the DoM combat wait must not reopen a notice while the client can cast");
    BAHAMUT_REQUIRE(atBattleComplete, "the first spell should advance the director to the battleComplete gate");
    BAHAMUT_REQUIRE(mob1Dead, "the first content mob should die from real lethal damage");
    BAHAMUT_REQUIRE(afterKill1BattleComplete, "the first kill should hold the director on the battleComplete gate");
    BAHAMUT_REQUIRE(afterKill2BattleComplete, "the second kill should hold the director on the battleComplete gate");
    BAHAMUT_REQUIRE(afterKill3WaitSeconds == 3.0, "the last hostile kill should park the DoM opener on the render-settle wait(3) beat");
    BAHAMUT_REQUIRE(renderSettleClosesThenShowsSuccess, "the render-settle beat should close the widget and show success widget 9050");
    BAHAMUT_REQUIRE(afterRenderSettleEventWait, "the success widget should hand off to the DoM post-fight kickEventContinue Event park");
    BAHAMUT_REQUIRE(afterRenderSettleTimeWait, "the DoM re-kick's EndEvent should resume into the win-tail wait(2) park");
    BAHAMUT_REQUIRE(questPhase == 10, "the win sequence should advance Sundered Skies to phase 10");
}

TEST_CASE("Map runtime bridges event coroutine from packets", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EventBridgeScriptsRoot());

    const std::uint32_t                                     actorId            = bahamut::map::MakeNpcActorId(23001, 7);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { actorId,
          "event_bridge_actor",
          1000457,
          "chara/npc/populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        {},
        scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x00, 0x00, 0x00, 0x00, 0x2A, 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, { 0x00, 0x00, 0x00, 0x00, 0x07, 0x0F });

    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "MapRuntime event coroutine bridge packets should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(begin);
    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);
    const bahamut::map::MapSession* waitingSession =
        runtime.Sessions().GetSession(0x100);
    const bool                     retainedWait = waitingSession != nullptr && waitingSession->eventCoroutineWait.has_value();
    bahamut::map::MapRuntimeResult updateResult =
        ProcessClientSubPacket(runtime, *eventUpdate);
    const bahamut::map::MapSession* completedSession =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(beginResult.Succeeded(), "MapRuntime event coroutine bridge should prime session");
    BAHAMUT_REQUIRE(startResult.Succeeded(), "MapRuntime event coroutine bridge should process EventStart");
    BAHAMUT_REQUIRE(startResult.clientSends.size() == 1, "MapRuntime event coroutine bridge should send initial client call");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[0], bahamut::protocol::MapServerOpcode::RunEventFunction), "MapRuntime event coroutine bridge should send RunEventFunction");
    BAHAMUT_REQUIRE(PayloadContainsString(startResult.clientSends[0], "openChoice"), "MapRuntime event coroutine bridge should send first function name");
    BAHAMUT_REQUIRE(retainedWait, "MapRuntime event coroutine bridge should retain event coroutine");
    BAHAMUT_REQUIRE(updateResult.Succeeded(), "MapRuntime event coroutine bridge should process EventUpdate");
    BAHAMUT_REQUIRE(updateResult.clientSends.size() == 2, "MapRuntime event coroutine bridge should send continuation and EndEvent");
    BAHAMUT_REQUIRE(HasOpcode(updateResult.clientSends[0], bahamut::protocol::MapServerOpcode::RunEventFunction), "MapRuntime event coroutine bridge should send continuation RunEventFunction");
    BAHAMUT_REQUIRE(PayloadContainsString(updateResult.clientSends[0], "afterChoice"), "MapRuntime event coroutine bridge should send continuation function name");
    BAHAMUT_REQUIRE(HasOpcode(updateResult.clientSends[1], bahamut::protocol::MapServerOpcode::EndEvent), "MapRuntime event coroutine bridge should send EndEvent after completion");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->eventCoroutineWait.has_value()), "MapRuntime event coroutine bridge should clear event coroutine");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentEventOwner == 0 && completedSession->currentEventName.empty()), "MapRuntime event coroutine bridge should clear current event");
}

TEST_CASE("Map runtime ends failed Lua event start", "[map][lua][event-failure][map-lua-runtime-event]")
{
    LuaEventFailureFixture         fixture;
    bahamut::map::MapRuntimeResult result;
    SECTION("a fresh hook error ends the event once")
    {
        result = fixture.Start("failStart");
    }
    SECTION("a kicked EventStart resume error ends the event")
    {
        REQUIRE(fixture.Start("kickFailure").Succeeded());
        const auto* session = fixture.runtime.Sessions().GetSession(0x100);
        REQUIRE(session->eventCoroutineWait.has_value());
        REQUIRE(session->eventCoroutineWait->expectedEventStart.has_value());
        result = fixture.Start("resumeFailure", 5);
    }
    REQUIRE(result.luaRuntimeStatus.message.find("event failure probe") != std::string::npos);
    fixture.RequireClosed(result);
}

TEST_CASE("Map runtime ends failed Lua event update", "[map][lua][event-failure][map-lua-runtime-event]")
{
    LuaEventFailureFixture fixture;
    bool                   resumed     = false;
    bool                   unsupported = false;
    bool                   replaced    = false;
    SECTION("an unparked hook error ends the event")
    {
    }
    SECTION("a coroutine resume error ends the event")
    {
        resumed = true;
    }
    SECTION("unsupported unparked Lua parameters end the event")
    {
        unsupported = true;
    }
    SECTION("unsupported resume parameters release the wait and event")
    {
        resumed     = true;
        unsupported = true;
    }
    SECTION("a replacement wait survives the old hook failure")
    {
        replaced = true;
    }
    REQUIRE(fixture.Start(resumed ? "resumeUpdate" : "directUpdate").Succeeded());
    const auto* session = fixture.runtime.Sessions().GetSession(0x100);
    REQUIRE(session->currentEventOwner == fixture.actorId);
    REQUIRE(session->eventCoroutineWait.has_value() == resumed);
    if (replaced)
    {
        sol::state_view state(fixture.host.RawState());
        state.set_function("replaceEventWait", [&fixture]
                           {
                               auto*                               current = fixture.runtime.Sessions().GetSession(0x100);
                               bahamut::map::MapEventCoroutineWait replacement;
                               replacement.coroutineId      = 0xFE1;
                               replacement.actorId          = current->ActorId();
                               replacement.eventOwner       = current->currentEventOwner;
                               replacement.eventType        = current->currentEventType;
                               replacement.eventName        = current->currentEventName;
                               current->eventCoroutineWait  = std::move(replacement);
                               current->eventCoroutineScope = current->ipcScope;
                           });
        REQUIRE(state.safe_script(R"(
bahamut.actorTemplate._byClassPath['actor_templates/populace/PopulaceStandard'].onEventUpdate = function(player, npc)
    replaceEventWait()
    error('event failure probe')
end
)",
                                  sol::script_pass_on_error)
                    .valid());
    }
    // Item-by-value is a valid wire parameter that the event Lua decoder rejects.
    const auto result = fixture.Update(unsupported ? std::vector<std::uint8_t>{ 0x0A, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0x0F } : std::vector<std::uint8_t>{ 0x0F });
    REQUIRE(result.luaRuntimeStatus.message.find(unsupported ? "failed to decode" : "event failure probe") != std::string::npos);
    if (replaced)
    {
        REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
        REQUIRE_FALSE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::EndEvent));
        REQUIRE(session->currentEventOwner == fixture.actorId);
        REQUIRE(session->eventCoroutineWait.has_value());
        REQUIRE(session->eventCoroutineWait->coroutineId == 0xFE1);
        return;
    }
    fixture.RequireClosed(result);
}

TEST_CASE("Map runtime ends failed Lua event background resume", "[map][lua][event-failure][map-lua-runtime-event]")
{
    LuaEventFailureFixture fixture;
    bool                   timed = false;
    SECTION("a signal resume error ends its own open event")
    {
    }
    SECTION("a timed resume error ends its own open event")
    {
        timed = true;
    }
    REQUIRE(fixture.Start(timed ? "timeFailure" : "signalFailure").Succeeded());
    const auto* session = fixture.runtime.Sessions().GetSession(0x100);
    REQUIRE(session->currentEventOwner == fixture.actorId);
    REQUIRE(session->backgroundCoroutineWait.has_value());
    const auto result = timed ? fixture.runtime.ResumeLuaTime(0x100, 1.0) : fixture.runtime.ResumeLuaSignal(0x100, "eventFailure");
    REQUIRE(result.luaRuntimeStatus.message.find("event failure probe") != std::string::npos);
    fixture.RequireClosed(result);
}

TEST_CASE("Map runtime ends failed Lua event after save clears", "[map][lua][event-failure][map-lua-runtime-event]")
{
    LuaEventFailureFixture fixture;
    auto*                  session = fixture.runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    session->foodUseSaving = true;

    const auto result = fixture.Start("failStart");
    REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
    REQUIRE(session->currentEventOwner == fixture.actorId);
    fixture.runtime.TickEventCoroutines(1000);
    REQUIRE(session->currentEventOwner == fixture.actorId);

    session->foodUseSaving = false;
    fixture.runtime.TickEventCoroutines(1001);
    REQUIRE(session->currentEventOwner == 0);
    REQUIRE(session->currentEventName.empty());
    const auto pending = fixture.runtime.ProcessDrainPendingSends(0x100);
    REQUIRE(std::count_if(pending.clientSends.begin(), pending.clientSends.end(), [](const auto& packet)
                          {
                              return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                          }) == 1);
}

TEST_CASE("Map runtime deferred Lua failure close skips the replacement event", "[map][lua][event-failure][map-lua-runtime-event]")
{
    LuaEventFailureFixture fixture;
    auto*                  session = fixture.runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    session->foodUseSaving = true;

    REQUIRE(fixture.Start("failOnce").error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
    REQUIRE(session->pendingLuaFailureClose.has_value());
    REQUIRE(fixture.Start("failOnce").error == bahamut::map::MapRuntimeError::None);
    REQUIRE(session->currentEventName == "failOnce");

    session->foodUseSaving = false;
    fixture.runtime.TickEventCoroutines(1000);
    REQUIRE(session->currentEventOwner == fixture.actorId);
    REQUIRE(session->currentEventName == "failOnce");
}

TEST_CASE("Map runtime refreshes world player vars after the action drain", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(WorldVarsScriptsRoot());

    const std::uint32_t writerActorId = bahamut::map::MakeNpcActorId(23001, 7);
    const std::uint32_t readerActorId = bahamut::map::MakeNpcActorId(23001, 8);

    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { writerActorId,
          "world_var_writer",
          1000457,
          "chara/npc/populace/PopulaceWorldVarWriter",
          "PopulaceWorldVarWriter" },
        { readerActorId,
          "world_var_reader",
          1000457,
          "chara/npc/populace/PopulaceWorldVarReader",
          "PopulaceWorldVarReader" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        {},
        scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> writeStart =
        BuildEventStartPacket(0x100, writerActorId, writerActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> readStart =
        BuildEventStartPacket(0x100, readerActorId, readerActorId, 0x411, 0x511, 3, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE((writeStart.has_value() && readStart.has_value()), "world var snapshot probe packets should build");

    const bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapRuntimeResult writeResult =
        ProcessClientSubPacket(runtime, *writeStart);
    const bahamut::map::MapSession* writtenSession =
        runtime.Sessions().GetSession(0x100);
    const bool sessionHoldsProbe =
        writtenSession != nullptr && writtenSession->character.has_value() &&
        std::any_of(
            writtenSession->character->vars.begin(),
            writtenSession->character->vars.end(),
            [](const bahamut::map::CharacterVar& var)
            {
                return var.name == "WorldVarProbe" && var.value == 7;
            });

    // No automatic refresh runs between the two event dispatches, so only the
    // drain-side dirty flag can carry the write into the world snapshot.
    const bahamut::map::MapRuntimeResult readResult =
        ProcessClientSubPacket(runtime, *readStart);
    const std::optional<double> worldRead = host.GetGlobalNumber("WORLD_VAR_PROBE_READ");

    BAHAMUT_REQUIRE(beginResult.Succeeded(), "world var snapshot probe should prime session");
    BAHAMUT_REQUIRE(writeResult.Succeeded(), "world var snapshot probe should process the writing EventStart");
    BAHAMUT_REQUIRE(sessionHoldsProbe, "world var snapshot probe should write the char var into the session");
    BAHAMUT_REQUIRE(readResult.Succeeded(), "world var snapshot probe should process the reading EventStart");
    BAHAMUT_REQUIRE(worldRead.has_value(), "world var snapshot probe should reach the world lookup read");
    BAHAMUT_REQUIRE((worldRead.has_value() && NearlyEqual(*worldRead, 7.0)), "a mid-session char var write must be visible through the world handle");
}

TEST_CASE("Map runtime derives quest ENPCs after a same-dispatch transition", "[map][map-lua-runtime-event]")
{
    const EnpcDrainOrderProbe probe = RunEnpcDrainOrderProbe(false);

    BAHAMUT_REQUIRE(probe.dispatched, "ENpc drain-order probe should reach its event update dispatch");
    BAHAMUT_REQUIRE(probe.updateSucceeded, "ENpc drain-order probe should process the transitioning event update");
    BAHAMUT_REQUIRE(probe.journalPhase == 35, "ENpc drain-order probe should save the journal phase from the transition");
    BAHAMUT_REQUIRE(probe.derivedPhase.has_value(), "ENpc drain-order probe should run onStateChange for the re-derivation");
    BAHAMUT_REQUIRE((probe.derivedPhase.has_value() && NearlyEqual(*probe.derivedPhase, 35.0)), "quest:updateENpcs() must re-derive from the phase its own dispatch transitioned to");
    BAHAMUT_REQUIRE((probe.ydaFlag.has_value() && *probe.ydaFlag == 1), "the re-derived ENpc marker must be the post-transition one");
}

TEST_CASE("a cancel kind word resumes the script with a cancelled scene", "[map][map-lua-runtime-event]")
{
    const SceneCancelProbe completed = RunSceneCancelProbe(0);
    const SceneCancelProbe cancelled = RunSceneCancelProbe(1);
    BAHAMUT_REQUIRE((completed.resumed.has_value() && NearlyEqual(*completed.resumed, 0.0)), "a completion reply should not read as cancelled");
    BAHAMUT_REQUIRE((cancelled.resumed.has_value() && NearlyEqual(*cancelled.resumed, 1.0)), "kind 1 should resume the script and read as cancelled");
    BAHAMUT_REQUIRE((cancelled.nextStart.has_value() && NearlyEqual(*cancelled.nextStart, 0.0)), "a new event should not inherit the cancel");
}

TEST_CASE("Map runtime exposes the event result to content", "[map][map-lua-runtime-event]")
{
    const EventResultProbe chose1 = RunEventResultProbe(1);
    const EventResultProbe chose2 = RunEventResultProbe(2);

    BAHAMUT_REQUIRE((chose1.dispatched && chose2.dispatched), "event-result probe should process its event start");
    BAHAMUT_REQUIRE((chose1.updateSucceeded && chose2.updateSucceeded), "event-result probe should process the event update");
    BAHAMUT_REQUIRE((chose1.seenResult.has_value() && NearlyEqual(*chose1.seenResult, 1.0)), "content should read client choice 1 via player:getEventResult()");
    BAHAMUT_REQUIRE((chose1.marker.has_value() && NearlyEqual(*chose1.marker, 1.0)), "a result == 1 branch should register its marker");
    BAHAMUT_REQUIRE((chose2.seenResult.has_value() && NearlyEqual(*chose2.seenResult, 2.0)), "content should read client choice 2 via player:getEventResult()");
    BAHAMUT_REQUIRE(!chose2.marker.has_value(), "a result ~= 1 branch must not register the marker");
}

TEST_CASE("Map runtime routes the event result into a section handler", "[map][map-lua-runtime-event]")
{
    const InterfaceEventResultProbe answered = RunInterfaceEventResultProbe(LuaNumberTail({ 1 }));
    const InterfaceEventResultProbe silent   = RunInterfaceEventResultProbe({ 0x0F });

    BAHAMUT_REQUIRE((answered.dispatched && silent.dispatched), "dbInterface probe should process its event update");
    BAHAMUT_REQUIRE((answered.sawHandlerResult && NearlyEqual(*answered.handlerResult, 1.0)), "the packet result should reach the section completion handler");
    BAHAMUT_REQUIRE(!silent.sawHandlerResult, "an update carrying no client result should thread nil");
}

TEST_CASE("Map runtime drops the event result on a paramless resume", "[map][map-lua-runtime-event]")
{
    const StaleEventResultProbe probe = RunStaleEventResultProbe();

    BAHAMUT_REQUIRE(probe.resumed, "stale-result probe should process the resuming event start");
    BAHAMUT_REQUIRE((probe.beforePark.has_value() && NearlyEqual(*probe.beforePark, 1.0)), "the answering update should deliver its own result");
    BAHAMUT_REQUIRE(!probe.sawAfterResume, "a resume carrying no params must not serve the parked event's result");
}

TEST_CASE("Map runtime discards the quest ENPC derive when actions fail", "[map][map-lua-runtime-event]")
{
    const EnpcDrainOrderProbe probe = RunEnpcDrainOrderProbe(true);

    BAHAMUT_REQUIRE(probe.dispatched, "rejected ENpc drain-order probe should reach its event update dispatch");
    BAHAMUT_REQUIRE(!probe.updateSucceeded, "a failed quest transition persist should reject the action batch");
    BAHAMUT_REQUIRE(probe.journalPhase == 0, "a rejected transition should leave the journal phase untouched");
    BAHAMUT_REQUIRE(!probe.derivedPhase.has_value(), "a rejected action batch must discard its deferred ENpc re-derivation");
    BAHAMUT_REQUIRE(!probe.ydaFlag.has_value(), "a rejected action batch must not register ENpc markers");
}

TEST_CASE("Map runtime defers the ENPC derive across a nested same-session hook", "[map][map-lua-runtime-event]")
{
    // incrementCounter's completion check fires a nested same-session hook
    // BEFORE the transition applies. Only the batch-depth guard keeps that
    // nested hook from settling the deferred derive at the stale phase.
    const EnpcDrainOrderProbe probe = RunEnpcDrainOrderProbe(false, true);

    BAHAMUT_REQUIRE(probe.dispatched, "nested drain-order probe should reach its event update dispatch");
    BAHAMUT_REQUIRE(probe.updateSucceeded, "nested drain-order probe should process the transitioning event update");
    BAHAMUT_REQUIRE(probe.journalPhase == 35, "nested drain-order probe should save the phase-35 transition");
    BAHAMUT_REQUIRE((probe.derivedPhase.has_value() && NearlyEqual(*probe.derivedPhase, 35.0)), "a mid-batch nested hook must not settle the derive at the pre-transition phase");
    BAHAMUT_REQUIRE((probe.ydaFlag.has_value() && *probe.ydaFlag == 1), "the derived marker must be the post-transition one despite the nested hook");
}

TEST_CASE("Lua host runtime settles deferred commands per session", "[map][map-lua-runtime-event]")
{
    // One runtime, two sessions. B's zone-in queues B's derive; settling A must
    // not touch B's queue, and B's derive must land on B - never on A.
    bahamut::map::MapSession             sessionA = MakeSession();
    bahamut::map::MapSession             sessionB = MakeSession();
    std::vector<bahamut::test::TestChar> characterFixtures;

    sessionA.sessionId     = 0x100;
    sessionA.character->id = 0x100;
    sessionA.character->scenarioQuests.clear();
    sessionA.character->scenarioQuests.push_back({ 2, 110001, "{}", 0, 0 });

    sessionB.sessionId     = 0x200;
    sessionB.character->id = 0x200;
    sessionB.character->scenarioQuests.clear();
    // { slot, questId, questData, questFlags, currentPhase }: B starts at 35.
    sessionB.character->scenarioQuests.push_back({ 2, 110001, "{}", 0, 35 });
    characterFixtures.emplace_back(
        bahamut::test::TestChar::Create(*sessionA.character));
    characterFixtures.emplace_back(
        bahamut::test::TestChar::Create(*sessionB.character));

    bahamut::lua::LuaHost           host(EnpcDrainOrderScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host);

    // B's login arm queues one updateENpcs per B's active quest, deferred.
    const bahamut::map::MapLuaRuntimeStatus zoneStatus =
        luaRuntime.CallPlayerHook(bahamut::map::MapLuaHookKind::OnBeginLogin, sessionB, sessionB.zoneId, "sea0Field01");

    const bool deferredOnB = !sessionB.deferredQuestEnpcCommands.Empty();
    const bool nothingOnA  = sessionA.deferredQuestEnpcCommands.Empty();

    // Settling A must drain only A's (empty) queue and leave B's intact.
    luaRuntime.SettleDeferredCommands(sessionA, true);
    const bool bStillQueuedAfterA = !sessionB.deferredQuestEnpcCommands.Empty();
    const auto aQuest             = sessionA.activeQuests.find(110001);
    const bool aHasNoMarker =
        aQuest == sessionA.activeQuests.end() || aQuest->second.state.GetEnpc(1001000) == nullptr;

    // Settling B applies B's derive to B.
    luaRuntime.SettleDeferredCommands(sessionB, true);
    const auto                  bQuest = sessionB.activeQuests.find(110001);
    std::optional<std::uint8_t> bFlag;
    if (bQuest != sessionB.activeQuests.end())
    {
        const bahamut::map::QuestEnpc* yda = bQuest->second.state.GetEnpc(1001000);
        if (yda != nullptr)
        {
            bFlag = yda->questFlagType;
        }
    }
    const auto aQuestAfter = sessionA.activeQuests.find(110001);
    const bool aStillNoMarker =
        aQuestAfter == sessionA.activeQuests.end() ||
        aQuestAfter->second.state.GetEnpc(1001000) == nullptr;

    BAHAMUT_REQUIRE(zoneStatus.Succeeded(), "cross-session probe should run B's login hook");
    BAHAMUT_REQUIRE(deferredOnB, "B's login should defer B's ENpc derive onto B's own queue");
    BAHAMUT_REQUIRE(nothingOnA, "B's login must not queue anything on A");
    BAHAMUT_REQUIRE(bStillQueuedAfterA, "settling A must not consume B's deferred derive");
    BAHAMUT_REQUIRE(aHasNoMarker, "settling A must not derive B's markers onto A");
    BAHAMUT_REQUIRE((bFlag.has_value() && *bFlag == 1), "settling B must derive B's phase-35 marker onto B");
    BAHAMUT_REQUIRE(aStillNoMarker, "A must remain untouched after B settles");
}

TEST_CASE("Map runtime drops a leaked deferred derive between dispatches", "[map][map-lua-runtime-event]")
{
    // A rejected dispatch that deferred a derive must not leave it queued for
    // an unrelated later dispatch to settle at a stale phase.
    const EnpcDrainOrderProbe rejected = RunEnpcDrainOrderProbe(true);

    bahamut::map::MapSession                                  fixtureSession = MakeSession();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    characterInterface.db.onFailure(
        std::string(bahamut::map::kSaveCharacterScenarioQuestSql), 1146);

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EnpcDrainOrderScriptsRoot());

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(23001, 9);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId, "enpc_drain_order", 1000457, "chara/npc/populace/PopulaceEnpcDrainOrder", "PopulaceEnpcDrainOrder" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> rejectedUpdate =
        BuildEventUpdatePacket(0x100, npcActorId, 0x411, 0x511, 0x611, 3, LuaNumberTail({ 1 }));
    if (!eventStart.has_value() || !rejectedUpdate.has_value())
    {
        BAHAMUT_REQUIRE(false, "leak probe packets should build");
        return;
    }
    if (!runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded())
    {
        BAHAMUT_REQUIRE(false, "leak probe session should begin");
        return;
    }
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr || !session->character.has_value())
    {
        BAHAMUT_REQUIRE(false, "leak probe should retain session");
        return;
    }
    bahamut::map::HydrateActiveQuestsFromCharacter(*session);
    if (!ProcessClientSubPacket(runtime, *eventStart).Succeeded())
    {
        BAHAMUT_REQUIRE(false, "leak probe should process the event start");
        return;
    }

    // Dispatch 1: transition persistence fails, rejecting the batch.
    static_cast<void>(ProcessClientSubPacket(runtime, *rejectedUpdate));
    const bool queueEmptyAfterReject =
        session->deferredQuestEnpcCommands.Empty();

    // Dispatch 2: a plain event start that queues no derive. If dispatch 1
    // leaked its derive, this dispatch's settle would run onStateChange.
    std::optional<bahamut::protocol::SubPacket> plainStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x412, 0x512, 3, "talkDefault", { 0x0F });
    if (!plainStart.has_value())
    {
        BAHAMUT_REQUIRE(false, "leak probe second packet should build");
        return;
    }
    static_cast<void>(ProcessClientSubPacket(runtime, *plainStart));

    const bahamut::map::MapSession* settled   = runtime.Sessions().GetSession(0x100);
    bool                            hasMarker = false;
    if (settled != nullptr)
    {
        const auto active = settled->activeQuests.find(110001);
        hasMarker         = active != settled->activeQuests.end() &&
                            active->second.state.GetEnpc(1001000) != nullptr;
    }

    BAHAMUT_REQUIRE(!rejected.updateSucceeded, "leak probe dispatch one should reject the batch");
    BAHAMUT_REQUIRE(queueEmptyAfterReject, "a rejected batch must not leave its deferred derive queued");
    BAHAMUT_REQUIRE(!hasMarker, "an unrelated later dispatch must not re-derive a leaked stale queue");
}

TEST_CASE("Map runtime bridges quest director event helpers", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry      zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost           host(EventBridgeScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 3, "noticeEvent", { 0x0F });
    const auto kickStart = BuildEventStartPacket(
        0x100, directorActorId, directorActorId, 0x411, 0x511, 5, "noticeContinue", { 0x0F });
    const auto wrongOwner = BuildEventStartPacket(
        0x100, directorActorId, directorActorId + 1, 0x411, 0x511, 5, "noticeContinue", { 0x0F });
    const auto wrongType = BuildEventStartPacket(
        0x100, directorActorId, directorActorId, 0x411, 0x511, 3, "noticeContinue", { 0x0F });
    const auto wrongName = BuildEventStartPacket(
        0x100, directorActorId, directorActorId, 0x411, 0x511, 5, "talkDefault", { 0x0F });
    const auto prematureUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 3, LuaNumberTail({ 6 }));
    std::optional<bahamut::protocol::SubPacket> delegateUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x412, 0x512, 0x612, 5, LuaNumberTail({ 7 }));

    BAHAMUT_REQUIRE((eventStart.has_value() && kickStart.has_value() && delegateUpdate.has_value() && wrongOwner.has_value() && wrongType.has_value() && wrongName.has_value() && prematureUpdate.has_value()), "MapRuntime quest-director event helper packets should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(begin);
    bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(beginResult.Succeeded(), "MapRuntime quest-director event helper should prime session");
    BAHAMUT_REQUIRE(session != nullptr, "MapRuntime quest-director event helper should keep session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 23001;
    director.scriptPath = "Quest/QuestDirectorMan0u001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);
    const bahamut::map::MapSession* afterStartSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedAfterStart = afterStartSession != nullptr && afterStartSession->eventCoroutineWait.has_value();

    BAHAMUT_REQUIRE((retainedAfterStart && afterStartSession->eventCoroutineWait->expectedEventStart.has_value()), "a Kick continuation should await its requested EventStart");
    const std::uint64_t kickCoroutineId = afterStartSession->eventCoroutineWait->coroutineId;
    for (const auto& unexpected : { *wrongOwner, *wrongType, *wrongName, *prematureUpdate })
    {
        const auto ignored = ProcessClientSubPacket(runtime, unexpected);
        BAHAMUT_REQUIRE((ignored.Succeeded() && ignored.clientSends.empty() && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == kickCoroutineId && session->currentEventOwner == directorActorId && session->currentEventType == 3 && session->currentEventName == "noticeEvent"), "only the matching Kick EventStart should consume its wait");
    }

    bahamut::map::MapRuntimeResult kickResult =
        ProcessClientSubPacket(runtime, *kickStart);
    const bahamut::map::MapSession* afterKickSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedAfterKick    = afterKickSession != nullptr && afterKickSession->eventCoroutineWait.has_value();
    const bool delegateAwaitsUpdate = retainedAfterKick &&
                                      !afterKickSession->eventCoroutineWait->expectedEventStart.has_value();

    bahamut::map::MapRuntimeResult delegateResult =
        ProcessClientSubPacket(runtime, *delegateUpdate);
    const bahamut::map::MapSession* completedSession =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "MapRuntime quest-director event helper should process EventStart");
    BAHAMUT_REQUIRE(ContainsOpcode(startResult, bahamut::protocol::MapServerOpcode::KickEvent), "MapRuntime quest-director event helper should send kickEventContinue KickEvent");
    BAHAMUT_REQUIRE(retainedAfterStart, "MapRuntime quest-director event helper should retain wait after kickEventContinue");
    BAHAMUT_REQUIRE(kickResult.Succeeded(), "MapRuntime quest-director event helper should process the requested EventStart");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(kickResult, "delegateEvent"), "MapRuntime quest-director event helper should send delegateEvent");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(kickResult, "processTtrBtl002"), "MapRuntime quest-director event helper should preserve delegate target");
    BAHAMUT_REQUIRE(retainedAfterKick, "MapRuntime quest-director event helper should retain wait after delegateEvent");
    BAHAMUT_REQUIRE(delegateAwaitsUpdate, "the delegate should await EventUpdate after the Kick handshake");
    BAHAMUT_REQUIRE(delegateResult.Succeeded(), "MapRuntime quest-director event helper should process second EventUpdate");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(delegateResult, "afterQuestDirector"), "MapRuntime quest-director event helper should run completion function");
    BAHAMUT_REQUIRE(ContainsOpcode(delegateResult, bahamut::protocol::MapServerOpcode::EndEvent), "MapRuntime quest-director event helper should send EndEvent");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->eventCoroutineWait.has_value()), "MapRuntime quest-director event helper should clear retained wait");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentEventOwner == 0 && completedSession->currentEventName.empty()), "MapRuntime quest-director event helper should clear current event");
}

TEST_CASE("Map runtime resumes a command kick wait", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost                             host(EventBridgeScriptsRoot());
    const std::uint32_t                               commandActorId = bahamut::map::kStaticActorIdBase | 0x000055F7U;
    const std::vector<bahamut::map::StaticActorEntry> entries        = {
        { commandActorId, "CommandKickProbe", bahamut::map::StaticActorKind::Command }
    };
    const auto staticActors = bahamut::map::BuildStaticActors(entries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "command Kick catalog should build");
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host, bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors), {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(23001, 0);
    const auto          start           = BuildEventStartPacket(
        0x100, directorActorId, directorActorId, 0x410, 0x510, 3, "commandKick", { 0x0F });
    const auto reply = BuildEventStartPacket(
        0x100, commandActorId, commandActorId, 0x411, 0x511, 0, "commandContinue", { 0x0F });
    const auto wrongOwner = BuildEventStartPacket(
        0x100, directorActorId, directorActorId + 1, 0x411, 0x511, 0, "commandContinue", { 0x0F });
    const auto wrongType = BuildEventStartPacket(
        0x100, commandActorId, commandActorId, 0x411, 0x511, 1, "commandContinue", { 0x0F });
    const auto wrongName = BuildEventStartPacket(
        0x100, commandActorId, commandActorId, 0x411, 0x511, 0, "otherCommand", { 0x0F });
    const auto prematureUpdate = BuildEventUpdatePacket(
        0x100, directorActorId, 0x411, 0x511, 0x611, 3, LuaNumberTail({ 6 }));
    const auto delegateUpdate = BuildEventUpdatePacket(
        0x100, commandActorId, 0x412, 0x512, 0x612, 0, LuaNumberTail({ 7 }));
    BAHAMUT_REQUIRE((start.has_value() && reply.has_value() && wrongOwner.has_value() && wrongType.has_value() && wrongName.has_value() && prematureUpdate.has_value() && delegateUpdate.has_value()), "command Kick packets should build");
    BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded(), "command Kick should prime its session");
    auto* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "command Kick should keep its session");
    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 23001;
    director.scriptPath = "Quest/QuestDirectorMan0u001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));
    const auto started = ProcessClientSubPacket(runtime, *start);
    BAHAMUT_REQUIRE((started.Succeeded() && ContainsOpcode(started, bahamut::protocol::MapServerOpcode::KickEvent) && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->expectedEventStart.has_value() && session->eventCoroutineWait->expectedEventStart->eventOwner == commandActorId && session->eventCoroutineWait->expectedEventStart->eventType == 0 && session->eventCoroutineWait->expectedEventStart->eventName == "commandContinue"), "a yielded command Kick should await its type-0 EventStart");
    const std::uint64_t coroutineId = session->eventCoroutineWait->coroutineId;
    for (const auto& unexpected : { *wrongOwner, *prematureUpdate })
    {
        const auto ignored = ProcessClientSubPacket(runtime, unexpected);
        BAHAMUT_REQUIRE((ignored.Succeeded() && ignored.clientSends.empty() && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == coroutineId), "unrelated replies should preserve the command Kick wait");
    }
    for (const auto& freshCommand : { *wrongType, *wrongName })
    {
        const auto dispatched = ProcessClientSubPacket(runtime, freshCommand);
        BAHAMUT_REQUIRE((dispatched.Succeeded() && ContainsRunEventFunction(dispatched, "freshCommand") && !ContainsRunEventFunction(dispatched, "delegateCommand") && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == coroutineId), "a nonmatching command should dispatch its hook without consuming the Kick wait");
    }
    const auto resumed = ProcessClientSubPacket(runtime, *reply);
    BAHAMUT_REQUIRE((resumed.Succeeded() && ContainsRunEventFunction(resumed, "delegateCommand") && !ContainsRunEventFunction(resumed, "freshCommand") && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == coroutineId && !session->eventCoroutineWait->expectedEventStart.has_value()), "the matching command reply should resume the original coroutine and await its delegate");
    const auto completed = ProcessClientSubPacket(runtime, *delegateUpdate);
    BAHAMUT_REQUIRE((completed.Succeeded() && ContainsRunEventFunction(completed, "afterCommandKick") && ContainsOpcode(completed, bahamut::protocol::MapServerOpcode::EndEvent) && !session->eventCoroutineWait.has_value() && session->currentEventOwner == 0), "the command delegate update should complete the resumed coroutine");
}

TEST_CASE("Map runtime resumes quest director signal and time waits", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 166;
    fixtureSession.character->currentZoneId = 166;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "Gridania signal wait static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> timeKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x412, 0x512, 5, "noticeEvent", { 0x0F });

    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value() && timeKickStart.has_value()), "Gridania signal wait packets should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(begin);
    bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(beginResult.Succeeded(), "Gridania signal wait should prime session");
    BAHAMUT_REQUIRE(session != nullptr, "Gridania signal wait should keep session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);
    const bahamut::map::MapSession* afterStartSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedEventWait =
        afterStartSession != nullptr && afterStartSession->eventCoroutineWait.has_value() && afterStartSession->eventCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Event;

    bahamut::map::MapRuntimeResult tutorialResult =
        ProcessClientSubPacket(runtime, *tutorialUpdate);
    const bahamut::map::MapSession* afterTutorialSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedSignalWait =
        afterTutorialSession != nullptr && afterTutorialSession->backgroundCoroutineWait.has_value() && afterTutorialSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal && afterTutorialSession->backgroundCoroutineWait->signalName == "playerActive" && afterTutorialSession->backgroundCoroutineWait->alternateSignalName == "battleComplete";

    bahamut::map::MapRuntimeResult wrongSignalResult =
        runtime.ResumeLuaSignal(0x100, "mobkill");
    const bool wrongSignalNoOp =
        wrongSignalResult.error == bahamut::map::MapRuntimeError::None && wrongSignalResult.events.empty() && wrongSignalResult.backendSends.empty() && wrongSignalResult.clientSends.empty();
    const bahamut::map::MapSession* afterWrongSignalSession =
        runtime.Sessions().GetSession(0x100);
    const bool wrongSignalPreservedWait =
        afterWrongSignalSession != nullptr && afterWrongSignalSession->backgroundCoroutineWait.has_value() && afterWrongSignalSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal && afterWrongSignalSession->backgroundCoroutineWait->signalName == "playerActive";

    bahamut::map::MapRuntimeResult signalResult =
        runtime.ResumeLuaSignal(0x100, "playerActive");
    const bahamut::map::MapSession* afterSignalSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedTimeWait =
        afterSignalSession != nullptr && afterSignalSession->backgroundCoroutineWait.has_value() && afterSignalSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && afterSignalSession->backgroundCoroutineWait->waitSeconds == 1.0;
    bahamut::map::MapRuntimeResult earlyTimeResult =
        runtime.ResumeLuaTime(0x100, 0.5);
    const bool earlyTimeNoOp =
        earlyTimeResult.error == bahamut::map::MapRuntimeError::None && earlyTimeResult.events.empty() && earlyTimeResult.backendSends.empty() && earlyTimeResult.clientSends.empty();
    const bahamut::map::MapSession* afterEarlyTimeSession =
        runtime.Sessions().GetSession(0x100);
    const bool earlyTimePreservedWait =
        afterEarlyTimeSession != nullptr && afterEarlyTimeSession->backgroundCoroutineWait.has_value() && afterEarlyTimeSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && afterEarlyTimeSession->backgroundCoroutineWait->waitSeconds == 1.0;

    bahamut::map::MapRuntimeResult timeResult =
        runtime.ResumeLuaTime(0x100, 1.0);
    const bahamut::map::MapSession* afterTimeSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedKickWait =
        afterTimeSession != nullptr && afterTimeSession->eventCoroutineWait.has_value() && afterTimeSession->eventCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Event;

    bahamut::map::MapRuntimeResult kickStartResult =
        ProcessClientSubPacket(runtime, *timeKickStart);
    const bahamut::map::MapSession* afterKickStartSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedDelegateWait =
        afterKickStartSession != nullptr && afterKickStartSession->eventCoroutineWait.has_value() && afterKickStartSession->eventCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Event && afterKickStartSession->eventCoroutineWait->eventName == "noticeEvent";

    std::optional<bahamut::protocol::SubPacket> secondTutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x413, 0x513, 0x613, 5, LuaNumberTail({ 1 }));
    bahamut::map::MapRuntimeResult dowBranchResult;
    bool                           reachedPlayerAttackWait = false;
    if (secondTutorialUpdate.has_value())
    {
        dowBranchResult = ProcessClientSubPacket(runtime, *secondTutorialUpdate);
        const bahamut::map::MapSession* afterDowBranchSession =
            runtime.Sessions().GetSession(0x100);
        reachedPlayerAttackWait =
            afterDowBranchSession != nullptr && afterDowBranchSession->backgroundCoroutineWait.has_value() && afterDowBranchSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal && afterDowBranchSession->backgroundCoroutineWait->signalName == "playerAttack";
    }

    BAHAMUT_REQUIRE(startResult.Succeeded(), "Gridania signal wait should process EventStart");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(startResult, "delegateEvent"), "Gridania signal wait should send opening delegateEvent");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(startResult, "processTtrBtl001"), "Gridania signal wait should preserve first tutorial event");
    BAHAMUT_REQUIRE(retainedEventWait, "Gridania signal wait should retain initial event wait");
    BAHAMUT_REQUIRE(tutorialResult.Succeeded(), "Gridania signal wait should process first EventUpdate");
    BAHAMUT_REQUIRE(ContainsOpcode(tutorialResult, bahamut::protocol::MapServerOpcode::EndEvent), "Gridania signal wait should end event before waiting on signal");
    BAHAMUT_REQUIRE(retainedSignalWait, "Gridania signal wait should retain playerActive signal");
    BAHAMUT_REQUIRE(wrongSignalNoOp, "Gridania wrong signal should be a no-op");
    BAHAMUT_REQUIRE(wrongSignalPreservedWait, "Gridania wrong signal should not resume playerActive wait");
    BAHAMUT_REQUIRE(signalResult.error == bahamut::map::MapRuntimeError::None, "Gridania signal wait should resume playerActive");
    BAHAMUT_REQUIRE(retainedTimeWait, "Gridania signal resume should retain following time wait");
    BAHAMUT_REQUIRE(earlyTimeNoOp, "Gridania early time resume should be a no-op");
    BAHAMUT_REQUIRE(earlyTimePreservedWait, "Gridania early time resume should preserve time wait");
    BAHAMUT_REQUIRE(timeResult.error == bahamut::map::MapRuntimeError::None, "Gridania time wait should resume after elapsed time");
    BAHAMUT_REQUIRE(ContainsOpcode(timeResult, bahamut::protocol::MapServerOpcode::KickEvent), "Gridania time resume should send noticeEvent kick");
    BAHAMUT_REQUIRE(retainedKickWait, "Gridania time resume should retain kick event wait");
    BAHAMUT_REQUIRE(kickStartResult.Succeeded(), "Gridania time kick should process EventStart");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(kickStartResult, "delegateEvent"), "Gridania time kick should send delegateEvent");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(kickStartResult, "processTtrBtl002"), "Gridania time kick should continue to second tutorial event");
    BAHAMUT_REQUIRE(retainedDelegateWait, "Gridania time kick should retain delegate event wait");
    BAHAMUT_REQUIRE(secondTutorialUpdate.has_value(), "Gridania DoW branch second tutorial update should build");
    BAHAMUT_REQUIRE(dowBranchResult.Succeeded(), "Gridania DoW branch should resume second tutorial event");
    BAHAMUT_REQUIRE(reachedPlayerAttackWait, "Gridania DoW (IsDiscipleOfWar) should wait on playerAttack signal");
}

TEST_CASE("Map runtime tick OnUpdate runs a Lua escort walk", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();

    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries;
    bahamut::map::StaticActorsBuildResult             staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "escort walk static actor catalog should build");

    bahamut::lua::LuaHost           host(EscortWalkScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    constexpr std::uint32_t        kEntityActorId = 0x700;
    bahamut::map::UpdatableEntity& entity =
        runtime.Updatables().GetOrCreate(kEntityActorId);
    entity.actorId    = kEntityActorId;
    entity.classId    = 1;
    entity.zoneId     = 23001;
    entity.zoneName   = "sea0Field01";
    entity.scriptPath = "globals/escort_walk"; // walks toward (100, 0, 0) at 5 y/s
    entity.position   = bahamut::map::CharacterPosition{ 0.000, 0.000, 0.000, 0.000 };

    runtime.TickOnUpdate(1000); // stamp the clock (no delta yet)
    const bahamut::map::UpdatableEntity* afterStamp =
        runtime.Updatables().Get(kEntityActorId);
    const bool unmovedAfterStamp = afterStamp != nullptr && afterStamp->position.x == 0.0;

    runtime.TickOnUpdate(2000); // dt = 1s -> one 5y step from x=0 toward x=100.000
    const bahamut::map::UpdatableEntity* afterStep =
        runtime.Updatables().Get(kEntityActorId);
    const bool steppedOneTick = afterStep != nullptr && afterStep->position.x > 4.99 && afterStep->position.x < 5.01;

    BAHAMUT_REQUIRE(unmovedAfterStamp, "the first onUpdate tick should stamp the clock without stepping");
    BAHAMUT_REQUIRE(steppedOneTick, "the real escort_walk onUpdate should advance the entity ~5y toward its waypoint");
}

TEST_CASE("Map runtime tick resumes a time wait and accumulates sends", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 166;
    fixtureSession.character->currentZoneId = 166;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "tick time wait static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value()), "tick time wait packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "tick time wait should keep session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    static_cast<void>(ProcessClientSubPacket(runtime, *eventStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));

    runtime.TickEventCoroutines(500);
    const bahamut::map::MapSession* onSignal = runtime.Sessions().GetSession(0x100);
    const bool                      signalWaitUntouched =
        onSignal != nullptr && onSignal->backgroundCoroutineWait.has_value() && onSignal->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal && onSignal->backgroundCoroutineWait->signalName == "playerActive" && onSignal->backgroundCoroutineWait->parkedAtMillis == 0 && !runtime.HasPendingSessionSends(0x100);

    static_cast<void>(runtime.ResumeLuaSignal(0x100, "playerActive"));

    const bahamut::map::MapSession* parked = runtime.Sessions().GetSession(0x100);
    const bool                      reachedTimeWait =
        parked != nullptr && parked->backgroundCoroutineWait.has_value() && parked->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && parked->backgroundCoroutineWait->waitSeconds == 1.0 && parked->backgroundCoroutineWait->parkedAtMillis == 0;

    const std::uint64_t timeWaitCoroutineId =
        parked != nullptr && parked->backgroundCoroutineWait.has_value() ? parked->backgroundCoroutineWait->coroutineId : 0;

    // Same coroutine, kind, duration and given stamp; no sends or progress.
    const auto timeWaitHeld = [&](std::uint64_t expectedStamp)
    {
        const bahamut::map::MapSession* held = runtime.Sessions().GetSession(0x100);
        return held != nullptr && held->backgroundCoroutineWait.has_value() && held->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && held->backgroundCoroutineWait->waitSeconds == 1.0 && held->backgroundCoroutineWait->coroutineId == timeWaitCoroutineId && held->backgroundCoroutineWait->parkedAtMillis == expectedStamp && !runtime.HasPendingSessionSends(0x100);
    };

    runtime.TickEventCoroutines(1000);
    const bool stampedNoResume = timeWaitCoroutineId != 0 && timeWaitHeld(1000);

    // Backward samples must not underflow the unsigned elapsed time.
    runtime.TickEventCoroutines(999);
    const bool backwardHeld = timeWaitHeld(1000);
    runtime.TickEventCoroutines(999);
    const bool backwardRepeatHeld = timeWaitHeld(1000);

    // Equal time keeps the stamp and does not rebase the deadline.
    runtime.TickEventCoroutines(1000);
    const bool equalHeld = timeWaitHeld(1000);

    runtime.TickEventCoroutines(1999);
    const bool earlyHeld = timeWaitHeld(1000);

    runtime.TickEventCoroutines(2000);
    const bahamut::map::MapSession* afterResume = runtime.Sessions().GetSession(0x100);
    const bool                      resumedPastTimeWait =
        afterResume != nullptr && afterResume->eventCoroutineWait.has_value() && afterResume->eventCoroutineWait->waitKind != bahamut::map::MapCoroutineWaitKind::Time;
    const bool accumulatedSends = runtime.HasPendingSessionSends(0x100);

    std::vector<bahamut::protocol::SubPacket> drained =
        runtime.DrainPendingSessionSends(0x100);
    const bool drainReturnedSends = !drained.empty();
    const bool drainCleared       = !runtime.HasPendingSessionSends(0x100);

    const std::uint64_t resumedCoroutineId =
        resumedPastTimeWait ? afterResume->eventCoroutineWait->coroutineId : 0;
    const auto resumedKind = resumedPastTimeWait ? afterResume->eventCoroutineWait->waitKind : bahamut::map::MapCoroutineWaitKind::Time;
    runtime.TickEventCoroutines(2000);
    const bahamut::map::MapSession* afterRepeat = runtime.Sessions().GetSession(0x100);
    const bool                      repeatNoProgress =
        resumedPastTimeWait && afterRepeat != nullptr && afterRepeat->eventCoroutineWait.has_value() && afterRepeat->eventCoroutineWait->coroutineId == resumedCoroutineId && afterRepeat->eventCoroutineWait->waitKind == resumedKind && !runtime.HasPendingSessionSends(0x100);

    BAHAMUT_REQUIRE(signalWaitUntouched, "a tick should leave a non-Time (Signal) wait untouched");
    BAHAMUT_REQUIRE(reachedTimeWait, "director should park on the wait(1) Time wait, unstamped");
    BAHAMUT_REQUIRE(stampedNoResume, "first tick should lazy-stamp the park time without resuming");
    BAHAMUT_REQUIRE(backwardHeld, "a backward sample should hold the same Time wait and stamp");
    BAHAMUT_REQUIRE(backwardRepeatHeld, "a repeated backward sample should still hold the Time wait");
    BAHAMUT_REQUIRE(equalHeld, "a sample equal to the stamp should hold without rebasing");
    BAHAMUT_REQUIRE(earlyHeld, "a tick before the delay elapses should hold the Time wait");
    BAHAMUT_REQUIRE(resumedPastTimeWait, "the tick at the elapsed delay should resume past the Time wait");
    BAHAMUT_REQUIRE(accumulatedSends, "the resumed sends should accumulate in the session bucket");
    BAHAMUT_REQUIRE(drainReturnedSends, "draining should return the accumulated sends");
    BAHAMUT_REQUIRE(drainCleared, "draining should clear the session bucket");
    BAHAMUT_REQUIRE(repeatNoProgress, "a duplicate tick at the resume time should not progress the next wait");
}

TEST_CASE("Map runtime command end event preserves the background park", "[map][map-lua-runtime-event]")
{
    std::string traceOnOutput;
    std::string traceOffOutput;
    {
        INFO("trace-events enabled scenario should succeed");
        RunMapRuntimeCommandEndEventPreservesBackgroundPark(true, traceOnOutput);
    }
    {
        INFO("trace-events disabled scenario should succeed");
        RunMapRuntimeCommandEndEventPreservesBackgroundPark(false, traceOffOutput);
    }

    BAHAMUT_REQUIRE(traceOnOutput.find("trace-events action=PARK") != std::string::npos, "trace-events enabled scenario should emit PARK");
    BAHAMUT_REQUIRE(traceOnOutput.find("trace-events action=RESUME_SIGNAL result=hit") != std::string::npos, "trace-events enabled scenario should emit signal resume");
    BAHAMUT_REQUIRE(traceOnOutput.find("trace-events action=CLEAR") != std::string::npos, "trace-events enabled scenario should emit CLEAR");
    BAHAMUT_REQUIRE(traceOnOutput.find(" kickOwner=") != std::string::npos, "trace-events enabled scenario should name the expected Kick owner on PARK");
    BAHAMUT_REQUIRE(traceOnOutput.find("reason=owner-mismatch") == std::string::npos, "the kicked director's EventStart must not trace as a stray");
    BAHAMUT_REQUIRE(traceOffOutput.find("trace-events") == std::string::npos, "trace-events disabled scenario should be silent");
}

struct TalkDuringSignalParkProbe
{
    bool ready                    = false;
    bool waiterParkedOnSignal     = false;
    bool talkSucceeded            = false;
    bool talkRanItsHandler        = false;
    bool waiterSurvivedTalk       = false;
    bool foregroundFreeAfterTalk  = false;
    bool waiterAdvancedToTimeWait = false;
    bool stashDrained             = false;
};

// Drives the Gridania tutorial to its waitForSignal(playerActive) park, then
// talks to an unrelated populace actor. With the signal stashed first, the
// talk's own event end is what releases the waiter.
static TalkDuringSignalParkProbe RunMapRuntimeTalkDuringSignalPark(
    bool stashPlayerActiveBeforeTalk)
{
    TalkDuringSignalParkProbe probe;

    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 166;
    fixtureSession.character->currentZoneId = 166;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->actorState    = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "talk during signal park static actor catalog should build");

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(166, 1);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId, "someNpc", 1000000, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" }
    };

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> npcEventStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x412, 0x512, 1, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value() && npcEventStart.has_value()), "talk during signal park packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "talk during signal park should keep session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    static_cast<void>(ProcessClientSubPacket(runtime, *eventStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));

    session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr)
    {
        return probe;
    }
    probe.waiterParkedOnSignal =
        session->backgroundCoroutineWait.has_value() && session->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal && session->backgroundCoroutineWait->signalName == "playerActive" && !session->eventCoroutineWait.has_value();

    if (stashPlayerActiveBeforeTalk)
    {
        session->pendingLuaSignals.emplace_back("playerActive");
    }

    const bahamut::map::MapRuntimeResult talkResult =
        ProcessClientSubPacket(runtime, *npcEventStart);
    probe.talkSucceeded = talkResult.Succeeded();
    for (const bahamut::protocol::SubPacket& sent : talkResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent))
        {
            probe.talkRanItsHandler = true;
            break;
        }
    }

    const bahamut::map::MapSession* afterTalk = runtime.Sessions().GetSession(0x100);
    if (afterTalk == nullptr)
    {
        return probe;
    }
    probe.foregroundFreeAfterTalk = !afterTalk->eventCoroutineWait.has_value();
    probe.waiterSurvivedTalk =
        afterTalk->backgroundCoroutineWait.has_value() && afterTalk->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal && afterTalk->backgroundCoroutineWait->signalName == "playerActive";
    probe.waiterAdvancedToTimeWait =
        afterTalk->backgroundCoroutineWait.has_value() && afterTalk->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && afterTalk->backgroundCoroutineWait->waitSeconds == 1.0;
    probe.stashDrained = afterTalk->pendingLuaSignals.empty();
    probe.ready        = true;
    return probe;
}

// A talk raised under a duty waiter runs the talk's hook instead of being
// answered with RESUME_EVENT miss=wait-kind.
TEST_CASE("Map runtime talk during a signal park keeps the waiter", "[map][map-lua-runtime-event]")
{
    const TalkDuringSignalParkProbe probe =
        RunMapRuntimeTalkDuringSignalPark(false);

    BAHAMUT_REQUIRE(probe.ready, "talk during signal park scenario should run");
    BAHAMUT_REQUIRE(probe.waiterParkedOnSignal, "the tutorial should park on playerActive in the background slot");
    BAHAMUT_REQUIRE(probe.talkSucceeded, "a talk raised while the waiter is parked should process");
    BAHAMUT_REQUIRE(probe.talkRanItsHandler, "the talk must dispatch its own event hook instead of being dropped");
    BAHAMUT_REQUIRE(probe.waiterSurvivedTalk, "the talk and its event end must leave the duty waiter parked");
    BAHAMUT_REQUIRE(probe.foregroundFreeAfterTalk, "the finished talk should leave the foreground slot free");
}

// A win signal raised while the player reads a duty dialog survives the
// dialog: the event-end clear must not wipe the stash.
TEST_CASE("Map runtime talk end delivers the stashed signal to the waiter", "[map][map-lua-runtime-event]")
{
    const TalkDuringSignalParkProbe probe =
        RunMapRuntimeTalkDuringSignalPark(true);

    BAHAMUT_REQUIRE(probe.ready, "stashed signal scenario should run");
    BAHAMUT_REQUIRE(probe.waiterParkedOnSignal, "the tutorial should park on playerActive before the talk");
    BAHAMUT_REQUIRE((probe.talkSucceeded && probe.talkRanItsHandler), "the talk should still dispatch with a signal stashed");
    BAHAMUT_REQUIRE(probe.waiterAdvancedToTimeWait, "the talk's event end should deliver the stashed signal and advance the waiter");
    BAHAMUT_REQUIRE(probe.stashDrained, "the delivered signal should leave the stash empty");
}

// Release clears a parked command coroutine even without current-event state.
TEST_CASE("Map runtime GM release during a command parked cutscene unwedges future events", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 166;
    fixtureSession.character->currentZoneId = 166;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->actorState    = 0;
    fixtureSession.character->gmLevel       = 2;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::uint32_t commandActorId =
        bahamut::map::kStaticActorIdBase | 0x00005209U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest },
        { commandActorId, "ActivateCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "gm release park static actor catalog should build");

    const std::uint32_t                                     npcActorId         = bahamut::map::MakeNpcActorId(166, 1);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { npcActorId, "someNpc", 1000000, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" }
    };

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::map::GmCommandRegistryLoadResult gmLoad = runtime.LoadGmCommands(host);
    BAHAMUT_REQUIRE(gmLoad.succeeded, "gm release park should load the real gm commands");

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value()), "gm release park packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "gm release park should keep session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    static_cast<void>(ProcessClientSubPacket(runtime, *eventStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));

    std::optional<bahamut::protocol::SubPacket> commandEventStart =
        BuildEventStartPacket(0x100, 0x100, commandActorId, 0x410, 0x510, 2, "commandForced", { 0x0F });
    BAHAMUT_REQUIRE(commandEventStart.has_value(), "gm release park F-press packet should build");
    static_cast<void>(ProcessClientSubPacket(runtime, *commandEventStart));

    const bahamut::map::MapSession* parked = runtime.Sessions().GetSession(0x100);
    const std::uint64_t             parkedCoroutineId =
        (parked != nullptr && parked->backgroundCoroutineWait.has_value())
            ? parked->backgroundCoroutineWait->coroutineId
            : 0;
    BAHAMUT_REQUIRE((parked != nullptr && parked->backgroundCoroutineWait.has_value() && parked->currentEventOwner == 0), "the F-press should leave a dangling background park with no current event");

    std::optional<bahamut::protocol::SubPacket> releaseChat =
        BuildChatMessagePacket(0x100, "!release");
    BAHAMUT_REQUIRE(releaseChat.has_value(), "gm release chat packet should build");
    bahamut::map::MapRuntimeResult releaseResult =
        ProcessClientSubPacket(runtime, *releaseChat);
    BAHAMUT_REQUIRE(releaseResult.Succeeded(), "!release dispatch should succeed");

    const bahamut::map::MapSession* afterRelease   = runtime.Sessions().GetSession(0x100);
    const bool                      parkCleared    = afterRelease != nullptr &&
                                                     !afterRelease->eventCoroutineWait.has_value() &&
                                                     !afterRelease->backgroundCoroutineWait.has_value();
    const bool                      coroutineFreed = !host.HasCoroutine(parkedCoroutineId);

    std::optional<bahamut::protocol::SubPacket> npcEventStart =
        BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(npcEventStart.has_value(), "gm release park follow-up npc packet should build");
    bahamut::map::MapRuntimeResult npcResult =
        ProcessClientSubPacket(runtime, *npcEventStart);

    bool sawFollowUpEndEvent = false;
    for (const bahamut::protocol::SubPacket& sent : npcResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent))
        {
            sawFollowUpEndEvent = true;
            break;
        }
    }

    BAHAMUT_REQUIRE(parkCleared, "!release must clear the dangling background coroutine park");
    BAHAMUT_REQUIRE(coroutineFreed, "!release must release the dangling park's underlying Lua coroutine");
    BAHAMUT_REQUIRE(npcResult.Succeeded(), "the follow-up npc event should process without a Lua failure");
    BAHAMUT_REQUIRE(sawFollowUpEndEvent, "the follow-up npc event's onEventStarted must actually run after release, "
                                         "proving the session is not wedged");
}

TEST_CASE("Map runtime session end purges the park", "[map][map-lua-runtime-event]")
{
    std::string logoutTrace;
    std::string zoneTransferTrace;
    {
        INFO("logout should purge the parked Lua coroutine");
        RunMapRuntimeSessionEndPurgesPark(0, logoutTrace);
    }
    {
        INFO("zone transfer should purge the parked Lua coroutine");
        RunMapRuntimeSessionEndPurgesPark(184, zoneTransferTrace);
    }

    BAHAMUT_REQUIRE(logoutTrace.find("trace-events action=SESSION_END_PARK boundary=logout") != std::string::npos, "logout should trace the surviving park boundary");
    BAHAMUT_REQUIRE(zoneTransferTrace.find("trace-events action=SESSION_END_PARK boundary=zone-transfer") != std::string::npos, "zone transfer should trace the surviving park boundary");
    BAHAMUT_REQUIRE(logoutTrace.find("trace-events action=CLEAR reason=session-end") != std::string::npos, "logout should trace the park purge reason");
    BAHAMUT_REQUIRE(zoneTransferTrace.find("trace-events action=CLEAR reason=session-end") != std::string::npos, "zone transfer should trace the park purge reason");
    BAHAMUT_REQUIRE((logoutTrace.find("reason=session-end kind=Event slot=foreground") != std::string::npos && logoutTrace.find("reason=session-end kind=Signal slot=background") != std::string::npos), "logout should purge both park slots");
    BAHAMUT_REQUIRE((zoneTransferTrace.find("reason=session-end kind=Event slot=foreground") != std::string::npos && zoneTransferTrace.find("reason=session-end kind=Signal slot=background") != std::string::npos), "zone transfer should purge both park slots");
}

TEST_CASE("Map runtime drain poll flushes only the owner bucket", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry            zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost                 host(ProjectScriptsRoot());
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors({});
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    constexpr std::uint32_t kOwnerSessionId    = 0x100;
    constexpr std::uint32_t kOtherSessionId    = 0x200;
    constexpr std::uint16_t kOwnerMarkerOpcode = 0x0150;
    constexpr std::uint16_t kOtherMarkerOpcode = 0x0151;

    std::optional<bahamut::protocol::SubPacket> ownerSendA =
        bahamut::protocol::MakeGameMessageSubPacket(kOwnerMarkerOpcode, 0);
    std::optional<bahamut::protocol::SubPacket> ownerSendB =
        bahamut::protocol::MakeGameMessageSubPacket(kOwnerMarkerOpcode, 0);
    std::optional<bahamut::protocol::SubPacket> otherSend =
        bahamut::protocol::MakeGameMessageSubPacket(kOtherMarkerOpcode, 0);
    BAHAMUT_REQUIRE((ownerSendA.has_value() && ownerSendB.has_value() && otherSend.has_value()), "drain poll marker packets should build");

    std::vector<bahamut::protocol::SubPacket> ownerSends;
    ownerSends.push_back(*ownerSendA);
    ownerSends.push_back(*ownerSendB);
    std::vector<bahamut::protocol::SubPacket> otherSends;
    otherSends.push_back(*otherSend);
    runtime.AppendPendingSessionSends(kOwnerSessionId, std::move(ownerSends));
    runtime.AppendPendingSessionSends(kOtherSessionId, std::move(otherSends));

    bahamut::map::MapRuntimeResult drainResult =
        runtime.ProcessDrainPendingSends(kOwnerSessionId);

    const bool ownerFlushed = drainResult.clientSends.size() == 2;
    bool       ownerOnly    = true;
    bool       ownerStamped = true;
    for (const bahamut::protocol::SubPacket& packet : drainResult.clientSends)
    {
        if (packet.GameOpcode().value_or(0) != kOwnerMarkerOpcode)
        {
            ownerOnly = false;
        }
        if (packet.header.targetId != kOwnerSessionId)
        {
            ownerStamped = false;
        }
    }
    const bool ownerCleared   = !runtime.HasPendingSessionSends(kOwnerSessionId);
    const bool otherUntouched = runtime.HasPendingSessionSends(kOtherSessionId);
    const bool drainProducedNoEvents =
        drainResult.events.empty() && drainResult.backendSends.empty();

    BAHAMUT_REQUIRE(ownerFlushed, "draining the owner should return exactly its accumulated sends");
    BAHAMUT_REQUIRE(ownerOnly, "the drain response should carry only the owner session's sends");
    BAHAMUT_REQUIRE(ownerStamped, "drained sends should be stamped with the owner session targetId");
    BAHAMUT_REQUIRE(ownerCleared, "draining should clear the owner session bucket");
    BAHAMUT_REQUIRE(otherUntouched, "draining one session must leave another session's bucket intact");
    BAHAMUT_REQUIRE(drainProducedNoEvents, "a drain poll should produce no events or backend sends");
}

TEST_CASE("Map runtime session begin clears stale pending sends", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry            zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost                 host(ProjectScriptsRoot());
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors({});
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> staleSend =
        bahamut::protocol::MakeGameMessageSubPacket(0x0150, 0);
    BAHAMUT_REQUIRE(staleSend.has_value(), "stale send marker should build");
    std::vector<bahamut::protocol::SubPacket> stale;
    stale.push_back(*staleSend);
    runtime.AppendPendingSessionSends(0x100, std::move(stale));
    const bool seeded = runtime.HasPendingSessionSends(0x100);

    bahamut::ipc::SessionBegin begin{ 0x100, true };
    static_cast<void>(runtime.ProcessSessionBegin(begin));
    const bool                      clearedOnBegin  = !runtime.HasPendingSessionSends(0x100);
    const bahamut::map::MapSession* firstSession    = runtime.Sessions().GetSession(0x100);
    const std::uint64_t             firstGeneration = firstSession == nullptr
                                                          ? 0
                                                          : firstSession->registrationGeneration;
    static_cast<void>(runtime.ProcessSessionBegin(begin));
    const bahamut::map::MapSession* secondSession    = runtime.Sessions().GetSession(0x100);
    const std::uint64_t             secondGeneration = secondSession == nullptr
                                                           ? 0
                                                           : secondSession->registrationGeneration;

    BAHAMUT_REQUIRE(seeded, "the stale bucket should seed before the re-login");
    BAHAMUT_REQUIRE(clearedOnBegin, "a session begin should clear any stale pending sends for that id");
    BAHAMUT_REQUIRE((firstGeneration != 0 && secondGeneration != 0 && firstGeneration != secondGeneration), "repeated session begin should assign a fresh registration generation");
}

TEST_CASE("Map backend stream delivers drained sends", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry            zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost                 host(ProjectScriptsRoot());
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors({});
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    constexpr std::uint32_t kOwnerSessionId = 0x100;
    constexpr std::uint16_t kMarkerOpcode   = 0x0150;
    REQUIRE(runtime.ProcessSessionBegin({ kOwnerSessionId, true, 0, 1 }).Succeeded());
    bahamut::tests::harness::ScopedMapEndpoint  endpoint(runtime);
    const auto                                  scope = endpoint.Attach(kOwnerSessionId, 1);
    std::optional<bahamut::protocol::SubPacket> seed =
        bahamut::protocol::MakeGameMessageSubPacket(kMarkerOpcode, 0);
    BAHAMUT_REQUIRE(seed.has_value(), "drain delivery marker should build");
    std::vector<bahamut::protocol::SubPacket> sends;
    sends.push_back(*seed);
    runtime.AppendPendingSessionSends(kOwnerSessionId, std::move(sends));

    endpoint.Pump(scope, bahamut::ipc::MapDrainPendingSends{ kOwnerSessionId });

    const bool bucketCleared = !runtime.HasPendingSessionSends(kOwnerSessionId);

    std::optional<bahamut::ipc::ClientBoundPackets> envelope;
    const auto                                      published = endpoint.TakePublished();
    REQUIRE(published.size() == 1);
    CHECK(published.front().scope == scope);
    envelope             = std::get<bahamut::ipc::ClientBoundPackets>(published.front().message);
    const bool delivered = envelope.has_value() && !envelope->stream.empty();

    bool carriesMarker = false;
    if (delivered)
    {
        bahamut::protocol::SubPacketStreamParseResult parsed =
            bahamut::protocol::ParseSubPacketStream(envelope->stream);
        if (parsed.Succeeded())
        {
            for (const bahamut::protocol::SubPacket& packet : parsed.packets)
            {
                if (packet.GameOpcode().value_or(0) == kMarkerOpcode)
                {
                    carriesMarker = true;
                }
            }
        }
    }

    BAHAMUT_REQUIRE(delivered, "a drain-only exchange must leave a non-empty ClientBoundPackets stream, not be dropped");
    BAHAMUT_REQUIRE(bucketCleared, "the ipc drain should clear the owner bucket");
    BAHAMUT_REQUIRE(carriesMarker, "the drained send should survive into the response bytes");
}

TEST_CASE("Map runtime Limsa Rostnsthal talk chain ends the event", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 193;
    fixtureSession.character->currentZoneId = 193;
    fixtureSession.character->initialTown   = 1;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110001, "{}", 0, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition limsaBattle;
    limsaBattle.id        = 193;
    limsaBattle.zoneName  = "ocn0Battle02";
    limsaBattle.regionId  = 111;
    limsaBattle.classPath = "/Area/Zone/ZoneMasterBattleOcnO0";
    (void)zoneRegistry.AddZone(std::move(limsaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0l0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "limsa talk chain statics should build");

    const std::uint32_t                                     rostnsthalId       = bahamut::map::MakeNpcActorId(193, 1);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { rostnsthalId, "Rostnsthal", 1001652, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" },
        { bahamut::map::MakeNpcActorId(193, 2), "Voluptuous_Vixen", 1000447, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" },
        { bahamut::map::MakeNpcActorId(193, 3), "Baby_Faced_Adventurer", 1000442, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" }
    };

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, rostnsthalId, rostnsthalId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, rostnsthalId, 0x411, 0x511, 0x611, 1, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "limsa talk chain packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "limsa talk chain should prime session");

    bahamut::map::MapDirectorState director;
    director.actorId    = bahamut::map::MakeDirectorActorId(193, 0);
    director.zoneId     = 193;
    director.scriptPath = "OpeningDirector";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    const bahamut::map::MapRuntimeResult talkResult =
        ProcessClientSubPacket(runtime, *eventStart);
    bool delegateSent = false;
    for (const bahamut::protocol::SubPacket& sent : talkResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::RunEventFunction))
        {
            delegateSent = true;
            break;
        }
    }
    {
        INFO("  limsa-talk detail: message=\""
             << talkResult.luaRuntimeStatus.message << "\"");
        BAHAMUT_REQUIRE(talkResult.Succeeded(), "limsa first talk should process without a Lua failure");
        BAHAMUT_REQUIRE(delegateSent, "limsa first talk should delegate processTtrNomal003");
    }

    const bahamut::map::MapRuntimeResult resumeResult =
        ProcessClientSubPacket(runtime, *eventUpdate);
    bool endEventSent = false;
    for (const bahamut::protocol::SubPacket& sent : resumeResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent))
        {
            endEventSent = true;
            break;
        }
    }
    {
        INFO("  limsa-talk resume detail: message=\""
             << resumeResult.luaRuntimeStatus.message << "\""
             << " executed=" << (resumeResult.luaRuntimeStatus.executed ? "yes" : "no")
             << " actions=" << resumeResult.luaRuntimeStatus.runtimeActions.size()
             << " clientSends=" << resumeResult.clientSends.size());
        BAHAMUT_REQUIRE(resumeResult.Succeeded(), "limsa first-talk resume should process without a Lua failure");
        BAHAMUT_REQUIRE(endEventSent, "limsa first-talk resume should reach EndEvent");
    }
}

TEST_CASE("Map runtime Limsa Rostnsthal push chain delegates the tab tutorial", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 193;
    fixtureSession.character->currentZoneId = 193;
    fixtureSession.character->initialTown   = 1;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110001, "{}", 0, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition limsaBattle;
    limsaBattle.id        = 193;
    limsaBattle.zoneName  = "ocn0Battle02";
    limsaBattle.regionId  = 111;
    limsaBattle.classPath = "/Area/Zone/ZoneMasterBattleOcnO0";
    (void)zoneRegistry.AddZone(std::move(limsaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0l0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "limsa push chain statics should build");

    const std::uint32_t                                     rostnsthalId       = bahamut::map::MakeNpcActorId(193, 1);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { rostnsthalId, "Rostnsthal", 1001652, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" }
    };

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::vector<std::uint8_t> liveNameFieldJunk = {
        0xCC, 0x22, 0xA0, 0xF0, 0x79, 0x18, 0x20, 0x00, 0x00, 0x00, 0x80, 0x0F, 0xE6, 0x02, 0xF0, 0x74, 0x5D, 0x28, 0xA0, 0x7C
    };
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x01, rostnsthalId, 0x30400000, 0x1DD99EDD, 2, "pushDefault", { 0x0F }, liveNameFieldJunk);
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, rostnsthalId, 0x411, 0x511, 0x611, 2, LuaNumberTail({ 1 }));
    const auto talkStart = BuildEventStartPacket(
        0x100, rostnsthalId, rostnsthalId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
    const auto queuedTalkStart = BuildEventStartPacket(
        0x100, rostnsthalId, rostnsthalId, 0x410, 0x510, 51, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value() && talkStart.has_value() && queuedTalkStart.has_value()), "limsa push chain packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "limsa push chain should prime session");
    session->streamedActorIds.push_back(rostnsthalId);

    const bahamut::map::MapRuntimeResult pushResult =
        ProcessClientSubPacket(runtime, *eventStart);
    {
        INFO("  limsa-push detail: eventName=\""
             << (session != nullptr ? session->currentEventName : std::string())
             << "\" message=\""
             << pushResult.luaRuntimeStatus.message << "\"");
        BAHAMUT_REQUIRE(pushResult.Succeeded(), "limsa push should process without a Lua failure");
        BAHAMUT_REQUIRE(ContainsRunEventFunction(pushResult, "processTtrNomal002"), "limsa push should delegate processTtrNomal002");
        BAHAMUT_REQUIRE(session->eventCoroutineWait.has_value(), "the initial target tutorial should remain parked");
    }

    const std::uint64_t                  targetCoroutineId = session->eventCoroutineWait->coroutineId;
    const bahamut::map::MapRuntimeResult earlyTalk =
        ProcessClientSubPacket(runtime, *talkStart);
    BAHAMUT_REQUIRE((earlyTalk.Succeeded() && earlyTalk.clientSends.empty()), "an early talk must not consume the target delegate or send EndEvent");
    BAHAMUT_REQUIRE((session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == targetCoroutineId && session->currentEventOwner == rostnsthalId && session->currentEventType == 2 && session->currentEventName == "pushDefault"), "an early talk must preserve the parked push event identity");

    const auto earlyQueuedTalk = ProcessClientSubPacket(runtime, *queuedTalkStart);
    BAHAMUT_REQUIRE((earlyQueuedTalk.Succeeded() && !ContainsRunEventFunction(earlyQueuedTalk, "processTtrNomal003") && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == targetCoroutineId && session->currentEventOwner == rostnsthalId && session->currentEventType == 2 && session->currentEventName == "pushDefault"), "an early queued talk must not consume or relabel the target delegate");
    REQUIRE(earlyQueuedTalk.clientSends.size() == 1);
    const auto& removal = earlyQueuedTalk.clientSends[0];
    CHECK(HasOpcode(removal, bahamut::protocol::MapServerOpcode::EndEvent));
    CHECK(ReadUInt32At(removal.payload, 0) == 0x100);
    CHECK(removal.payload[4] == 3);
    CHECK(removal.payload[8] == 51);
    CHECK(std::string(removal.payload.begin() + 9, removal.payload.begin() + 20) == "talkDefault");

    const bahamut::map::MapRuntimeResult resumeResult =
        ProcessClientSubPacket(runtime, *eventUpdate);
    bool endEventSent = false;
    for (const bahamut::protocol::SubPacket& sent : resumeResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent))
        {
            endEventSent = true;
            break;
        }
    }
    {
        INFO("  limsa-push resume detail: message=\""
             << resumeResult.luaRuntimeStatus.message << "\""
             << " executed=" << (resumeResult.luaRuntimeStatus.executed ? "yes" : "no")
             << " clientSends=" << resumeResult.clientSends.size());
        BAHAMUT_REQUIRE(resumeResult.Succeeded(), "limsa push resume should process without a Lua failure");
        BAHAMUT_REQUIRE(endEventSent, "limsa push resume should reach EndEvent");
    }

    const bahamut::map::MapRuntimeResult talkResult =
        ProcessClientSubPacket(runtime, *talkStart);
    BAHAMUT_REQUIRE((talkResult.Succeeded() && ContainsRunEventFunction(talkResult, "processTtrNomal003") && session->eventCoroutineWait.has_value() && session->currentEventName == "talkDefault"), "talk after target completion should start its own tutorial delegate");
}

TEST_CASE("Map runtime Uldah talk request admits before the delegate", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 184;
    fixtureSession.character->currentZoneId = 184;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110009, "{}", 0, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition uldahOpening;
    uldahOpening.id        = 184;
    uldahOpening.zoneName  = "wil0Battle01";
    uldahOpening.regionId  = 107;
    uldahOpening.classPath = "/Area/Zone/ZoneMasterBattleWilW0";
    (void)zoneRegistry.AddZone(std::move(uldahOpening));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110009U;
    const auto staticActors = bahamut::map::BuildStaticActors(
        std::vector<bahamut::map::StaticActorEntry>{
            { questActorId, "Man0u0", bahamut::map::StaticActorKind::Quest } });
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "Ul'dah target tutorial statics should build");
    const std::uint32_t                                     asciliaId          = bahamut::map::MakeNpcActorId(184, 1);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { asciliaId, "Ascilia", 1000042, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" }
    };
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host, bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors), scriptActorEntries);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto push = BuildEventStartPacket(
        0x100, 0x100, asciliaId, 0x30400000, 0x1DD99EDD, 2, "pushDefault", { 0x0F });
    const auto pushUpdate = BuildEventUpdatePacket(
        0x100, 0x100, 0x30400000, 0, 0x2B9EBC42, 2, { 0x05, 0x0F });
    const auto request = BuildEventStartPacket(
        0x100, 0x100, asciliaId, 0x30400000, 0x1DD99EDD, 51, "talkDefault", { 0x0F });
    const auto requestUpdate = BuildEventUpdatePacket(
        0x100, 0x100, 0x30400000, 1, 0x2B9EBC42, 51, { 0x0F });
    const auto talk = BuildEventStartPacket(
        0x100, 0x100, asciliaId, 0x30400000, 0x1DD99EDD, 1, "talkDefault", { 0x0F });
    const auto talkUpdate = BuildEventUpdatePacket(
        0x100, 0x100, 0x30400000, 0, 0x2B9EBC42, 1, { 0x05, 0x0F });
    BAHAMUT_REQUIRE((push && pushUpdate && request && requestUpdate && talk && talkUpdate), "Ul'dah target-to-talk packets should build");
    static_cast<void>(runtime.ProcessSessionBegin({ 0x100, true }));
    auto* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "Ul'dah target tutorial should prime a session");
    session->streamedActorIds.push_back(asciliaId);
    const auto talkedToAscilia = [session]()
    {
        return std::any_of(
            session->character->vars.begin(), session->character->vars.end(), [](const bahamut::map::CharacterVar& var)
            {
                return var.name == "Quest[110009]TalkedToAscilia" && var.value == 1;
            });
    };
    const auto pushResult   = ProcessClientSubPacket(runtime, *push);
    const auto pushFinished = ProcessClientSubPacket(runtime, *pushUpdate);
    BAHAMUT_REQUIRE((pushResult.Succeeded() && ContainsRunEventFunction(pushResult, "processTtrNomal002") && pushFinished.Succeeded() && !session->eventCoroutineWait.has_value()), "Ascilia's target delegate should complete before the captured talk request");

    const auto requestResult = ProcessClientSubPacket(runtime, *request);
    const bool admitted      = std::any_of(
        requestResult.clientSends.begin(), requestResult.clientSends.end(), [](const bahamut::protocol::SubPacket& sent)
        {
            return HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent) &&
                   sent.payload.size() >= 20 && ReadUInt32At(sent.payload, 0) == 0x100 &&
                   sent.payload[4] == 2 && sent.payload[8] == 51 &&
                   std::string(sent.payload.begin() + 9, sent.payload.begin() + 20) == "talkDefault";
        });
    BAHAMUT_REQUIRE((requestResult.Succeeded() && admitted && !ContainsRunEventFunction(requestResult, "processTtrNomal003") && !session->eventCoroutineWait.has_value() && !talkedToAscilia()), "a server-order talk request must be admitted before dispatching its delegate");
    const auto lateRequestUpdate = ProcessClientSubPacket(runtime, *requestUpdate);
    BAHAMUT_REQUIRE((lateRequestUpdate.Succeeded() && lateRequestUpdate.clientSends.empty() && !session->eventCoroutineWait.has_value() && !talkedToAscilia()), "the captured queued-talk update must not complete an admitted request");
    const auto talkResult = ProcessClientSubPacket(runtime, *talk);
    BAHAMUT_REQUIRE((talkResult.Succeeded() && ContainsRunEventFunction(talkResult, "processTtrNomal003") && session->eventCoroutineWait.has_value() && session->currentEventType == 1 && !talkedToAscilia()), "the admitted normal talk should start Ascilia's own delegate wait");
    const auto normalTalkCoroutine = session->eventCoroutineWait->coroutineId;
    const auto staleRequestUpdate  = ProcessClientSubPacket(runtime, *requestUpdate);
    BAHAMUT_REQUIRE((staleRequestUpdate.Succeeded() && staleRequestUpdate.clientSends.empty() && session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == normalTalkCoroutine && session->currentEventType == 1 && !talkedToAscilia()), "a queued-talk update must not consume the later normal talk delegate");
    const auto talkFinished = ProcessClientSubPacket(runtime, *talkUpdate);
    {
        INFO("  uldah-talk completion: message=\"" << talkFinished.luaRuntimeStatus.message
                                                   << "\" wait=" << session->eventCoroutineWait.has_value()
                                                   << " talked=" << talkedToAscilia()
                                                   << " actions=" << talkFinished.luaRuntimeStatus.runtimeActions.size());
        BAHAMUT_REQUIRE((talkFinished.Succeeded() && !session->eventCoroutineWait.has_value() && talkedToAscilia()), "Ascilia's talk flag should follow completion of the normal talk delegate");
    }
}

TEST_CASE("Map runtime drives the Limsa Seq000 marker beat chain", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 193;
    fixtureSession.character->currentZoneId = 193;
    fixtureSession.character->initialTown   = 1;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110001, "{}", 0, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition limsaBattle;
    limsaBattle.id        = 193;
    limsaBattle.zoneName  = "ocn0Battle02";
    limsaBattle.regionId  = 111;
    limsaBattle.classPath = "/Area/Zone/ZoneMasterBattleOcnO0";
    (void)zoneRegistry.AddZone(std::move(limsaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110001U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0l0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "limsa beat chain statics should build");

    const std::uint32_t                                     rostnsthalId       = bahamut::map::MakeNpcActorId(193, 1);
    const std::uint32_t                                     vixenId            = bahamut::map::MakeNpcActorId(193, 2);
    const std::uint32_t                                     babyfacedId        = bahamut::map::MakeNpcActorId(193, 3);
    const std::uint32_t                                     exitDoorId         = bahamut::map::MakeNpcActorId(193, 4);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { rostnsthalId, "Rostnsthal", 1001652, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" },
        { vixenId, "Voluptuous_Vixen", 1000447, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" },
        { babyfacedId, "Baby_Faced_Adventurer", 1000442, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" },
        { exitDoorId, "Exit_Door", 1090025, "chara/npc/populace/PopulaceStandard", "PopulaceStandard" }
    };

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin begin{ 0x100, true };
    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "limsa beat chain should prime session");
    session->zoneInComplete = true;
    bahamut::map::HydrateActiveQuestsFromCharacter(*session);

    const auto lastGraphicIcon =
        [](const std::vector<bahamut::protocol::SubPacket>& sends,
           std::uint32_t                                    actorId) -> std::optional<std::uint32_t>
    {
        std::optional<std::uint32_t> icon;
        for (const bahamut::protocol::SubPacket& sent : sends)
        {
            if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) && sent.header.sourceId == actorId && sent.payload.size() >= 4)
            {
                icon = static_cast<std::uint32_t>(sent.payload[0]) | (static_cast<std::uint32_t>(sent.payload[1]) << 8) | (static_cast<std::uint32_t>(sent.payload[2]) << 16) | (static_cast<std::uint32_t>(sent.payload[3]) << 24);
            }
        }
        return icon;
    };
    const auto lastEventStatus =
        [](const std::vector<bahamut::protocol::SubPacket>& sends,
           std::uint32_t                                    actorId,
           std::string_view                                 conditionName) -> std::optional<bool>
    {
        std::optional<bool> enabled;
        for (const bahamut::protocol::SubPacket& sent : sends)
        {
            if (!HasOpcode(sent, bahamut::protocol::MapServerOpcode::SetEventStatus) || sent.header.sourceId != actorId || sent.payload.size() < 5 + conditionName.size())
            {
                continue;
            }
            const std::string_view name(
                reinterpret_cast<const char*>(sent.payload.data()) + 5,
                conditionName.size());
            if (name == conditionName)
            {
                enabled = sent.payload[0] != 0;
            }
        }
        return enabled;
    };
    const auto driveTalk =
        [&runtime](std::uint32_t npcActorId)
        -> std::vector<bahamut::protocol::SubPacket>
    {
        std::vector<bahamut::protocol::SubPacket>   sends;
        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, npcActorId, npcActorId, 0x410, 0x510, 1, "talkDefault", { 0x0F });
        std::optional<bahamut::protocol::SubPacket> eventUpdate =
            BuildEventUpdatePacket(0x100, npcActorId, 0x411, 0x511, 0x611, 1, LuaNumberTail({ 1 }));
        if (!eventStart.has_value() || !eventUpdate.has_value())
        {
            return sends;
        }
        bahamut::map::MapRuntimeResult startResult =
            ProcessClientSubPacket(runtime, *eventStart);
        for (bahamut::protocol::SubPacket& sent : startResult.clientSends)
        {
            sends.push_back(std::move(sent));
        }
        bahamut::map::MapRuntimeResult resumeResult =
            ProcessClientSubPacket(runtime, *eventUpdate);
        for (bahamut::protocol::SubPacket& sent : resumeResult.clientSends)
        {
            sends.push_back(std::move(sent));
        }
        return sends;
    };

    const std::vector<bahamut::protocol::SubPacket> talk1 = driveTalk(rostnsthalId);
    if (lastGraphicIcon(talk1, vixenId) != 0x2U)
    {
        std::cout << "  beat1 detail: sends=" << talk1.size();
        for (const bahamut::protocol::SubPacket& sent : talk1)
        {
            std::cout << " [op=0x" << std::hex
                      << (sent.GameOpcode().has_value() ? *sent.GameOpcode() : 0)
                      << " src=0x" << sent.header.sourceId << std::dec << "]";
        }
        const bahamut::map::MapSession* after = runtime.Sessions().GetSession(0x100);
        if (after != nullptr && after->character.has_value() && !after->character->scenarioQuests.empty())
        {
            std::cout << " flags=0x" << std::hex
                      << after->character->scenarioQuests.front().questFlags << std::dec;
        }
        std::cout << std::endl;
    }
    BAHAMUT_REQUIRE(lastGraphicIcon(talk1, vixenId) == 0x2U, "first Rostnsthal talk should light the Vixen marker");
    BAHAMUT_REQUIRE(lastGraphicIcon(talk1, babyfacedId) == 0x2U, "first Rostnsthal talk should light the Babyfaced marker");
    BAHAMUT_REQUIRE(lastGraphicIcon(talk1, rostnsthalId) == 0x0U, "first Rostnsthal talk should darken his own marker");
    BAHAMUT_REQUIRE(lastEventStatus(talk1, rostnsthalId, "pushDefault") == false, "first Rostnsthal talk should disarm his push tutorial");
    BAHAMUT_REQUIRE(lastEventStatus(talk1, exitDoorId, "pushDefault") == false, "exit door must stay disarmed after the first talk");

    const std::vector<bahamut::protocol::SubPacket> talk2 = driveTalk(vixenId);
    BAHAMUT_REQUIRE(lastGraphicIcon(talk2, vixenId) == 0x0U, "Vixen talk should clear her marker");
    BAHAMUT_REQUIRE(!lastEventStatus(talk2, exitDoorId, "pushDefault").has_value(), "an unchanged exit door should get a graphic-only refresh, not a SetEventStatus re-disable");
    BAHAMUT_REQUIRE(lastEventStatus(talk2, exitDoorId, "pushDefault") != true, "exit door must not arm after the Vixen talk");

    const std::vector<bahamut::protocol::SubPacket> talk3 = driveTalk(babyfacedId);
    BAHAMUT_REQUIRE(lastGraphicIcon(talk3, babyfacedId) == 0x0U, "Babyfaced talk should clear his marker");
    BAHAMUT_REQUIRE(lastGraphicIcon(talk3, rostnsthalId) == 0x2U, "Babyfaced talk should relight Rostnsthal");
    BAHAMUT_REQUIRE(lastEventStatus(talk3, exitDoorId, "pushDefault") != true, "exit door must not arm before the sirens talk");

    const std::vector<bahamut::protocol::SubPacket> talk4 = driveTalk(rostnsthalId);
    BAHAMUT_REQUIRE(lastGraphicIcon(talk4, rostnsthalId) == 0x0U, "sirens talk should darken Rostnsthal");
    BAHAMUT_REQUIRE(lastEventStatus(talk4, exitDoorId, "pushDefault") == true, "sirens talk should arm the exit door push");
    BAHAMUT_REQUIRE(lastGraphicIcon(talk4, exitDoorId) == 0x3U, "armed exit door should carry the icon-suppressing graphic");
}

TEST_CASE("Map runtime drives the Gridania combat tutorial to phase 10", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 166;
    fixtureSession.character->currentZoneId = 166;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition gridaniaBattle;
    gridaniaBattle.id        = 166;
    gridaniaBattle.zoneName  = "fst0Battle03";
    gridaniaBattle.regionId  = 106;
    gridaniaBattle.classPath = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridaniaBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0g0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "Gridania combat tutorial static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t                         directorActorId = bahamut::map::MakeDirectorActorId(166, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> timeKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x412, 0x512, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> secondTutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x413, 0x513, 0x613, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value() && timeKickStart.has_value() && secondTutorialUpdate.has_value()), "Gridania combat tutorial packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "Gridania combat tutorial should prime session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 166;
    director.scriptPath = "Quest/QuestDirectorMan0g001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    SeedStarterContentRoster(*session, directorActorId, 166);

    const bahamut::map::MapRuntimeResult openerResult =
        ProcessClientSubPacket(runtime, *eventStart);
    bool openerArmsTutorialMode = false;
    for (const bahamut::protocol::SubPacket& sent : openerResult.clientSends)
    {
        if (HasOpcode(sent, bahamut::protocol::MapServerOpcode::UserData))
        {
            openerArmsTutorialMode = true;
            break;
        }
    }
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));
    static_cast<void>(runtime.ResumeLuaSignal(0x100, "playerActive"));
    static_cast<void>(runtime.ResumeLuaTime(0x100, 1.0));
    static_cast<void>(ProcessClientSubPacket(runtime, *timeKickStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *secondTutorialUpdate));

    const auto signalWait = [&runtime]() -> std::string
    {
        const bahamut::map::MapSession* current = runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->backgroundCoroutineWait.has_value() || current->backgroundCoroutineWait->waitKind != bahamut::map::MapCoroutineWaitKind::Signal)
        {
            return {};
        }
        return current->backgroundCoroutineWait->signalName;
    };

    const std::uint32_t mob1 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000);
    const std::uint32_t mob2 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166001);
    const std::uint32_t mob3 = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166002);
    for (const std::uint32_t mobId : { mob1, mob2, mob3 })
    {
        bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobId);
        mob.actorId                 = mobId;
        mob.classId                 = 2;
        mob.zoneId                  = 166;
        mob.hpMax                   = 100;
        mob.hp                      = 100;
        mob.position                = session->character->position;
        mob.isHostile               = true;
        mob.allegiance              = bahamut::map::kEnemyTargetingAllegiance;
        mob.currentAIState          = bahamut::map::MobAIState::Idle;
    }

    const bool atPlayerAttack = signalWait() == "playerAttack";
    static_cast<void>(runtime.EngagePlayer(0x100, mob1));
    // This fixture is unarmed: first swing is due 0.75 * 3000 ms after engagement.
    const std::uint64_t firstSwingAt = session->activeBattleCommand.LastAttackAt() + 3000U;
    static_cast<void>(runtime.TickBattleCommandsAt(0x100, firstSwingAt - 1U));
    const bool                                     beforeSwingStillWaiting = signalWait() == "playerAttack";
    const bahamut::map::MapBattleCommandTickResult swingResult =
        runtime.TickBattleCommandsAt(0x100, firstSwingAt);
    bool swingCarriesRetailCommand = false;
    for (const bahamut::protocol::SubPacket& packet : swingResult.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01))
        {
            swingCarriesRetailCommand =
                ReadUInt16At(packet.payload,
                             bahamut::protocol::map::kCommandResultCommandIdOffset) == 22104U &&
                ReadUInt32At(packet.payload,
                             bahamut::protocol::map::kCommandResultAnimationOffset) == 0x19001000U;
            break;
        }
    }
    const bool atTpOver1000 = signalWait() == "tpOver1000";
    static_cast<void>(runtime.AddTP(0x100, 1000));
    const bool atWeaponskill = signalWait() == "weaponskillUsed";
    static_cast<void>(runtime.ResumeLuaSignal(0x100, "weaponskillUsed"));
    const bool atBattleComplete = signalWait() == "battleComplete";

    static_cast<void>(runtime.DamageMob(mob1, 0x100, 100));
    const bahamut::map::MobState* mob1State                = runtime.Mobs().Get(mob1);
    const bool                    mob1Dead                 = mob1State != nullptr && mob1State->currentAIState == bahamut::map::MobAIState::Dead;
    const bool                    afterKill1BattleComplete = signalWait() == "battleComplete";
    static_cast<void>(runtime.DamageMob(mob2, 0x100, 100));
    const bool afterKill2BattleComplete = signalWait() == "battleComplete";
    static_cast<void>(runtime.DamageMob(mob3, 0x100, 100));

    const bahamut::map::MapSession* afterKillSession =
        runtime.Sessions().GetSession(0x100);
    const bool   afterKill3TimeWait    = afterKillSession != nullptr && afterKillSession->backgroundCoroutineWait.has_value() && afterKillSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time;
    const double afterKill3WaitSeconds = afterKillSession != nullptr && afterKillSession->backgroundCoroutineWait.has_value() ? afterKillSession->backgroundCoroutineWait->waitSeconds : 0.0;
    static_cast<void>(runtime.ResumeLuaTime(0x100, 3.0));

    const bahamut::map::MapSession* afterRenderSettleSession =
        runtime.Sessions().GetSession(0x100);
    const bool afterRenderSettleTimeWait = afterRenderSettleSession != nullptr && afterRenderSettleSession->backgroundCoroutineWait.has_value() && afterRenderSettleSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time && afterRenderSettleSession->backgroundCoroutineWait->waitSeconds == 2.0;

    std::optional<bahamut::protocol::SubPacket> winKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x414, 0x514, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> winDelegateUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x415, 0x515, 0x615, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((winKickStart.has_value() && winDelegateUpdate.has_value()), "Gridania win-sequence packets should build");
    static_cast<void>(runtime.ResumeLuaTime(0x100, 2.0));
    static_cast<void>(ProcessClientSubPacket(runtime, *winKickStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *winDelegateUpdate));

    const bahamut::map::MapSession* finalSession =
        runtime.Sessions().GetSession(0x100);
    std::uint32_t questPhase = 0;
    if (finalSession != nullptr && finalSession->character.has_value())
    {
        for (const bahamut::map::CharacterScenarioQuest& quest :
             finalSession->character->scenarioQuests)
        {
            if (quest.questId == 110005U)
            {
                questPhase = quest.currentPhase;
            }
        }
    }

    BAHAMUT_REQUIRE(atPlayerAttack, "DoW opener should wait on playerAttack");
    BAHAMUT_REQUIRE(beforeSwingStillWaiting, "playerAttack should wait until the first swing deadline");
    BAHAMUT_REQUIRE(swingCarriesRetailCommand, "player auto-attack should carry retail command id 22104 + animation 0x19001000");
    BAHAMUT_REQUIRE(atTpOver1000, "playerAttack should advance the director to tpOver1000");
    BAHAMUT_REQUIRE(atWeaponskill, "tpOver1000 should advance the director to weaponskillUsed");
    BAHAMUT_REQUIRE(atBattleComplete, "weaponskillUsed should advance the director to the battleComplete gate");
    BAHAMUT_REQUIRE(mob1Dead, "first content mob should die from real lethal damage");
    BAHAMUT_REQUIRE(afterKill1BattleComplete, "the first kill should hold the director on the battleComplete gate");
    BAHAMUT_REQUIRE(afterKill2BattleComplete, "the second kill should hold the director on the battleComplete gate");
    BAHAMUT_REQUIRE(afterKill3TimeWait, "the last hostile kill should fire battleComplete into the win-sequence time wait");
    BAHAMUT_REQUIRE(afterKill3WaitSeconds == 3.0, "the last hostile kill should park the DoW opener on the render-settle wait(3) beat");
    BAHAMUT_REQUIRE(afterRenderSettleTimeWait, "the render-settle beat should resume into the win-tail wait(2) park");
    BAHAMUT_REQUIRE(openerArmsTutorialMode, "startTutorialMode should arm active mode via a UserData (0x0133) packet");
    BAHAMUT_REQUIRE(questPhase == 10, "the win sequence should advance Sundered Skies to phase 10");
}

TEST_CASE("Map runtime drives the Uldah combat tutorial to phase 10", "[map][map-lua-runtime-event]")
{
    bahamut::map::MapSession fixtureSession = MakeSession();
    fixtureSession.zoneId                   = 184;
    fixtureSession.character->currentZoneId = 184;
    fixtureSession.character->initialTown   = 0;
    fixtureSession.character->scenarioQuests.clear();
    fixtureSession.character->scenarioQuests.push_back({ 0, 110009, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneDefinition uldahBattle;
    uldahBattle.id        = 184;
    uldahBattle.zoneName  = "wil0Battle01";
    uldahBattle.regionId  = 107;
    uldahBattle.classPath = "/Area/Zone/ZoneMasterBattleWilW0";
    (void)zoneRegistry.AddZone(std::move(uldahBattle));

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110009U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { questActorId, "Man0u0", bahamut::map::StaticActorKind::Quest }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "Uldah combat tutorial static actor catalog should build");

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host, staticActors.actors);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const std::uint32_t                         directorActorId = bahamut::map::MakeDirectorActorId(184, 0);
    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> tutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x411, 0x511, 0x611, 5, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> timeKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x412, 0x512, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> secondTutorialUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x413, 0x513, 0x613, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((eventStart.has_value() && tutorialUpdate.has_value() && timeKickStart.has_value() && secondTutorialUpdate.has_value()), "Uldah combat tutorial packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "Uldah combat tutorial should prime session");

    bahamut::map::MapDirectorState director;
    director.actorId    = directorActorId;
    director.zoneId     = 184;
    director.scriptPath = "Quest/QuestDirectorMan0u001";
    director.isOwned    = true;
    session->directors.push_back(std::move(director));

    SeedStarterContentRoster(*session, directorActorId, 184);

    static_cast<void>(ProcessClientSubPacket(runtime, *eventStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *tutorialUpdate));
    static_cast<void>(runtime.ResumeLuaSignal(0x100, "playerActive"));
    static_cast<void>(runtime.ResumeLuaTime(0x100, 1.0));
    static_cast<void>(ProcessClientSubPacket(runtime, *timeKickStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *secondTutorialUpdate));

    const auto signalWait = [&runtime]() -> std::string
    {
        const bahamut::map::MapSession* current = runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->backgroundCoroutineWait.has_value() || current->backgroundCoroutineWait->waitKind != bahamut::map::MapCoroutineWaitKind::Signal)
        {
            return {};
        }
        return current->backgroundCoroutineWait->signalName;
    };

    const std::uint32_t     mob1 = bahamut::map::MakeContentBattleNpcActorId(184, 0, 184000);
    bahamut::map::MobState& mob  = runtime.Mobs().GetOrCreate(mob1);
    mob.actorId                  = mob1;
    mob.classId                  = 8;
    mob.zoneId                   = 184;
    mob.hpMax                    = 100;
    mob.hp                       = 100;
    mob.position                 = session->character->position;
    mob.isHostile                = true;
    mob.allegiance               = bahamut::map::kEnemyTargetingAllegiance;
    mob.currentAIState           = bahamut::map::MobAIState::Idle;

    const bool atPlayerAttack = signalWait() == "playerAttack";
    static_cast<void>(runtime.EngagePlayer(0x100, mob1));
    // This fixture is unarmed: first swing is due 0.75 * 3000 ms after engagement.
    const std::uint64_t firstSwingAt = session->activeBattleCommand.LastAttackAt() + 3000U;
    static_cast<void>(runtime.TickBattleCommandsAt(0x100, firstSwingAt - 1U));
    const bool beforeSwingStillWaiting = signalWait() == "playerAttack";
    static_cast<void>(runtime.TickBattleCommandsAt(0x100, firstSwingAt));
    const bool atTpOver1000 = signalWait() == "tpOver1000";
    static_cast<void>(runtime.AddTP(0x100, 1000));
    const bool atWeaponskill = signalWait() == "weaponskillUsed";

    static_cast<void>(runtime.DamageMob(mob1, 0x100, 100));
    const bahamut::map::MobState* mob1State = runtime.Mobs().Get(mob1);
    const bool                    mob1Dead  = mob1State != nullptr && mob1State->currentAIState == bahamut::map::MobAIState::Dead;

    const bahamut::map::MapSession* afterKillSession =
        runtime.Sessions().GetSession(0x100);
    const bool   afterKillTimeWait    = afterKillSession != nullptr && afterKillSession->backgroundCoroutineWait.has_value() && afterKillSession->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Time;
    const double afterKillWaitSeconds = afterKillSession != nullptr && afterKillSession->backgroundCoroutineWait.has_value() ? afterKillSession->backgroundCoroutineWait->waitSeconds : 0.0;
    static_cast<void>(runtime.ResumeLuaTime(0x100, 3.0));

    std::optional<bahamut::protocol::SubPacket> winKickStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x414, 0x514, 5, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> winDelegateUpdate =
        BuildEventUpdatePacket(0x100, directorActorId, 0x415, 0x515, 0x615, 5, LuaNumberTail({ 1 }));
    BAHAMUT_REQUIRE((winKickStart.has_value() && winDelegateUpdate.has_value()), "Uldah win-sequence packets should build");
    static_cast<void>(runtime.ResumeLuaTime(0x100, 2.0));
    static_cast<void>(ProcessClientSubPacket(runtime, *winKickStart));
    static_cast<void>(ProcessClientSubPacket(runtime, *winDelegateUpdate));

    const bahamut::map::MapSession* finalSession =
        runtime.Sessions().GetSession(0x100);
    std::uint32_t questPhase = 0;
    if (finalSession != nullptr && finalSession->character.has_value())
    {
        for (const bahamut::map::CharacterScenarioQuest& quest :
             finalSession->character->scenarioQuests)
        {
            if (quest.questId == 110009U)
            {
                questPhase = quest.currentPhase;
            }
        }
    }

    BAHAMUT_REQUIRE(atPlayerAttack, "Uldah DoW opener should wait on playerAttack");
    BAHAMUT_REQUIRE(beforeSwingStillWaiting, "Uldah playerAttack should wait until the first swing deadline");
    BAHAMUT_REQUIRE(atTpOver1000, "Uldah playerAttack should advance the director to tpOver1000");
    BAHAMUT_REQUIRE(atWeaponskill, "Uldah tpOver1000 should advance the director to weaponskillUsed");
    BAHAMUT_REQUIRE(mob1Dead, "the goobbue should die from real lethal damage");
    BAHAMUT_REQUIRE((afterKillTimeWait && afterKillWaitSeconds == 3.0), "battleComplete should bypass the unfinished weaponskill lesson and enter the render-settle wait(3) beat");
    BAHAMUT_REQUIRE(questPhase == 10, "the Uldah win sequence should advance Flowers for All to phase 10");
}

TEST_CASE("Map runtime drives the Gridania magic tutorial to phase 10", "[map][map-lua-runtime-event]")
{
    DriveGridaniaMagicTutorialToPhase10();
    DriveGridaniaMagicTutorialToPhase10(true);
    DriveGridaniaMagicTutorialToPhase10(true, true);
}

TEST_CASE("Map runtime drives the Gridania hand tutorial to phase 10", "[map][map-lua-runtime-event]")
{
    DriveGridaniaDisciplineTutorialToPhase10(29, "abilityUsed");
}

TEST_CASE("Map runtime drives the Gridania land tutorial to phase 10", "[map][map-lua-runtime-event]")
{
    DriveGridaniaDisciplineTutorialToPhase10(39, "abilityUsed");
}

TEST_CASE("Map runtime content kill gate is single-fire on redamage", "[map][map-lua-runtime-event]")
{
    DriveGridaniaDisciplineTutorialToPhase10(29, "abilityUsed", 0x100, true);
}

TEST_CASE("Map runtime content kill gate fires battle complete on an ally killing blow", "[map][map-lua-runtime-event]")
{
    const std::uint32_t allyAttackerId = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166003);
    DriveGridaniaDisciplineTutorialToPhase10(29, "abilityUsed", allyAttackerId);
}

TEST_CASE("Lua host runtime smoke test records a delegateEvent call and pauses on an event wait", "[map][map-lua-runtime-event]")
{
    bahamut::lua::LuaHost       host(PreloadFixtureRoot());
    bahamut::lua::LuaHostStatus load = host.PreloadGlobalScript();
    BAHAMUT_REQUIRE(load.Succeeded(), "LuaHost delegateEvent smoke should load global script");

    const std::uint32_t                                    playerActorId  = 0x1234;
    const std::uint32_t                                    defaultActorId = 0xA0F00020;
    const std::array<bahamut::lua::LuaCallbackArgument, 2> startArguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", playerActorId) },
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("runEventFunction") }),
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", defaultActorId) },
            {})
    };
    const sol::function              flow = sol::state_view(host.RawState())["runDelegateEventFlow"];
    bahamut::lua::LuaCoroutineResult wait =
        host.StartCoroutineAndReadArgumentTable(
            flow,
            startArguments,
            0,
            {});

    const std::vector<std::uint8_t> luaTail = {
        0x00, 0x00, 0x00, 0x00, 0x04, 0x0F
    };
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(playerActorId, playerActorId, 0x410, 0x510, 0x610, 3, luaTail);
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

    BAHAMUT_REQUIRE(wait.Succeeded(), "LuaHost delegateEvent smoke should start coroutine");
    BAHAMUT_REQUIRE(wait.waitReason == bahamut::lua::LuaWaitReason::Event, "LuaHost delegateEvent smoke should pause on _WAIT_EVENT");
    BAHAMUT_REQUIRE(wait.recordedCalls.size() == 1, "LuaHost delegateEvent smoke should capture RunEventFunction");
    BAHAMUT_REQUIRE(wait.recordedCalls[0].arguments.size() == 7, "LuaHost delegateEvent smoke should capture delegateEvent args");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::String && wait.recordedCalls[0].arguments[0].stringValue == "delegateEvent"), "LuaHost delegateEvent smoke should preserve function name");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::ActorId && wait.recordedCalls[0].arguments[1].actorId == playerActorId), "LuaHost delegateEvent smoke should preserve player actor arg");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[2].type == bahamut::lua::LuaCallbackArgumentType::ActorId && wait.recordedCalls[0].arguments[2].actorId == defaultActorId), "LuaHost delegateEvent smoke should preserve static default actor arg");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[3].type == bahamut::lua::LuaCallbackArgumentType::String && wait.recordedCalls[0].arguments[3].stringValue == "defaultTalkWithAlaire_001"), "LuaHost delegateEvent smoke should preserve delegate event name");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[4].type == bahamut::lua::LuaCallbackArgumentType::Nil && wait.recordedCalls[0].arguments[5].type == bahamut::lua::LuaCallbackArgumentType::Nil && wait.recordedCalls[0].arguments[6].type == bahamut::lua::LuaCallbackArgumentType::Nil), "LuaHost delegateEvent smoke should preserve nil placeholders");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "LuaHost delegateEvent smoke should parse EventUpdatePacket");
    BAHAMUT_REQUIRE(decoded.Succeeded(), "LuaHost delegateEvent smoke should decode event result");
    BAHAMUT_REQUIRE(resumed.Succeeded(), "LuaHost delegateEvent smoke should resume coroutine");
    BAHAMUT_REQUIRE(resumed.completed, "LuaHost delegateEvent smoke should complete after event update");
    BAHAMUT_REQUIRE(resumed.recordedCalls.size() == 1, "LuaHost delegateEvent smoke should capture continuation call");
    BAHAMUT_REQUIRE(resumed.recordedCalls[0].arguments.size() == 2, "LuaHost delegateEvent smoke should capture continuation args");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::String && resumed.recordedCalls[0].arguments[0].stringValue == "afterDelegate"), "LuaHost delegateEvent smoke should preserve continuation function");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && resumed.recordedCalls[0].arguments[1].numberValue == 4.0), "LuaHost delegateEvent smoke should pass event update result");
}

TEST_CASE("Lua host runtime smoke test records a kickEvent call and pauses on an event wait", "[map][map-lua-runtime-event]")
{
    bahamut::lua::LuaHost       host(PreloadFixtureRoot());
    bahamut::lua::LuaHostStatus load = host.PreloadGlobalScript();
    BAHAMUT_REQUIRE(load.Succeeded(), "LuaHost kickEventContinue smoke should load global script");

    const std::uint32_t                                    playerActorId  = 0x1234;
    const std::uint32_t                                    targetActorId  = 0xA0F00030;
    const std::array<bahamut::lua::LuaCallbackArgument, 2> startArguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", playerActorId) },
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("kickEvent"),
              bahamut::lua::LuaCallbackTableFunction::RecordCall("runEventFunction") }),
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", targetActorId) },
            {})
    };
    const sol::function              flow = sol::state_view(host.RawState())["runKickEventContinueFlow"];
    bahamut::lua::LuaCoroutineResult wait =
        host.StartCoroutineAndReadArgumentTable(
            flow,
            startArguments,
            0,
            {});

    const std::vector<std::uint8_t> luaTail = {
        0x00, 0x00, 0x00, 0x00, 0x06, 0x0F
    };
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(playerActorId, playerActorId, 0x410, 0x510, 0x610, 3, luaTail);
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

    BAHAMUT_REQUIRE(wait.Succeeded(), "LuaHost kickEventContinue smoke should start coroutine");
    BAHAMUT_REQUIRE(wait.waitReason == bahamut::lua::LuaWaitReason::Event, "LuaHost kickEventContinue smoke should pause on _WAIT_EVENT");
    BAHAMUT_REQUIRE(wait.recordedCalls.size() == 1, "LuaHost kickEventContinue smoke should capture kickEvent");
    BAHAMUT_REQUIRE(wait.recordedCalls[0].name == "kickEvent", "LuaHost kickEventContinue smoke should preserve kickEvent call name");
    BAHAMUT_REQUIRE(wait.recordedCalls[0].arguments.size() == 3, "LuaHost kickEventContinue smoke should capture kickEvent args");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::ActorId && wait.recordedCalls[0].arguments[0].actorId == targetActorId), "LuaHost kickEventContinue smoke should preserve target actor");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::String && wait.recordedCalls[0].arguments[1].stringValue == "noticeEvent"), "LuaHost kickEventContinue smoke should preserve event name");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[2].type == bahamut::lua::LuaCallbackArgumentType::Boolean && wait.recordedCalls[0].arguments[2].boolValue), "LuaHost kickEventContinue smoke should preserve event param");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "LuaHost kickEventContinue smoke should parse EventUpdatePacket");
    BAHAMUT_REQUIRE(decoded.Succeeded(), "LuaHost kickEventContinue smoke should decode event result");
    BAHAMUT_REQUIRE(resumed.Succeeded(), "LuaHost kickEventContinue smoke should resume coroutine");
    BAHAMUT_REQUIRE(resumed.completed, "LuaHost kickEventContinue smoke should complete after event update");
    BAHAMUT_REQUIRE(resumed.recordedCalls.size() == 1, "LuaHost kickEventContinue smoke should capture continuation call");
    BAHAMUT_REQUIRE(resumed.recordedCalls[0].arguments.size() == 2, "LuaHost kickEventContinue smoke should capture continuation args");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::String && resumed.recordedCalls[0].arguments[0].stringValue == "afterKick"), "LuaHost kickEventContinue smoke should preserve continuation function");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && resumed.recordedCalls[0].arguments[1].numberValue == 6.0), "LuaHost kickEventContinue smoke should pass event update result");
}

// A talk on a content-area actor resolves its script from the session roster;
// neither actor catalog ever receives a content actor.
TEST_CASE("Map runtime routes content actor talk to the actor template", "[map][map-lua-runtime-event]")
{
    bahamut::lua::LuaHost           host(ContentActorTalkScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);
    bahamut::map::MapSession        session = MakeSession();

    constexpr std::uint32_t kAllyBattleNpcId  = 60;
    constexpr std::uint32_t kAllyActorClassId = 2290003;
    const std::uint32_t     allyActorId =
        bahamut::map::MakeContentBattleNpcActorId(session.zoneId, 0, kAllyBattleNpcId);

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = session.zoneId;
    contentArea.privateAreaType = 1;
    contentArea.areaName        = "SimpleContentMan2u001";

    bahamut::map::MapContentActorState ally;
    ally.contentAreaId = 0;
    ally.actorNumber   = kAllyBattleNpcId;
    ally.actorId       = allyActorId;
    ally.actorClassId  = kAllyActorClassId;
    ally.battleNpcId   = kAllyBattleNpcId;
    ally.isBattleNpc   = true;
    ally.uniqueId      = "Niellefresne";
    // What AttachContentActorSpawnMetadata stores at spawn.
    ally.classPath = "/chara/npc/monster/fighter/FighterAllyOpeningHealer";
    ally.className = "FighterAllyOpeningHealer";
    ally.position  = bahamut::map::CharacterPosition{ 1.000, 2.000, 3.000, 0.000 };
    contentArea.spawnedActorIds.push_back(ally.actorId);
    contentArea.spawnedActors.push_back(std::move(ally));

    // A contentArea:spawnActor bystander, the roster shape the Man2u0 fight
    // arm gives its two talkable allies.
    constexpr std::uint32_t kBystanderActorClassId = 1000038;
    const std::uint32_t     bystanderActorId =
        bahamut::map::MakeContentSpawnActorId(session.zoneId, 0, 0);

    bahamut::map::MapContentActorState bystander;
    bystander.contentAreaId = 0;
    bystander.actorId       = bystanderActorId;
    bystander.actorClassId  = kBystanderActorClassId;
    bystander.isBattleNpc   = false;
    bystander.uniqueId      = "Flhaminn";

    bystander.classPath = "/chara/npc/populace/PopulaceStandard";
    bystander.className = "PopulaceStandard";
    bystander.position  = bahamut::map::CharacterPosition{ 4.000, 2.000, 5.000, 0.000 };
    contentArea.spawnedActorIds.push_back(bystander.actorId);
    contentArea.spawnedActors.push_back(std::move(bystander));
    session.contentAreas.push_back(std::move(contentArea));

    session.currentEventOwner = allyActorId;
    session.currentEventType  = 0;
    session.currentEventName  = "talkDefault";

    const bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallEventStartedHook(session, session.zoneId, "sea0Field01");

    const auto recordedClass =
        [](const bahamut::map::MapLuaRuntimeStatus& hookStatus, std::uint32_t classId)
    {
        for (const bahamut::map::MapLuaRuntimeAction& action : hookStatus.runtimeActions)
        {
            if (action.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar &&
                action.varName == "ContentTalkClass" &&
                action.varValue == static_cast<std::int32_t>(classId))
            {
                return true;
            }
        }
        return false;
    };

    session.currentEventOwner = bystanderActorId;
    const bahamut::map::MapLuaRuntimeStatus bystanderStatus =
        runtime.CallEventStartedHook(session, session.zoneId, "sea0Field01");

    BAHAMUT_REQUIRE(status.Succeeded(), "a talk on a content actor should dispatch without error");
    BAHAMUT_REQUIRE(status.executed, "a talk on a content actor should reach its actor template");
    BAHAMUT_REQUIRE(status.scriptPath == "actor_templates/mob/FighterAllyOpeningHealer", "a content actor should resolve the template its roster class path names");
    BAHAMUT_REQUIRE(recordedClass(status, kAllyActorClassId), "the actor template should receive the content actor's own class id");
    BAHAMUT_REQUIRE((bystanderStatus.Succeeded() && bystanderStatus.executed), "a talk on a spawnActor roster actor should reach its actor template");
    BAHAMUT_REQUIRE(bystanderStatus.scriptPath == "actor_templates/populace/PopulaceStandard", "a spawnActor roster actor should resolve its populace template");
    BAHAMUT_REQUIRE(recordedClass(bystanderStatus, kBystanderActorClassId), "the populace template should receive the spawned actor's own class id");
}

// Parks a talk on its client function, then crosses a push fence owned by
// another actor before the talk's EventUpdate arrives. The session layer drops
// the fence's EventStart while the talk's wait is held.
static void RunMapRuntimeSessionFilterDropsStrayStartDuringTalkPark(std::string& traceOutput, std::uint8_t strayType = 2)
{
    TraceEventsCapture       capture(true, traceOutput, "stray-event-start-talk-park.log");
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(EventBridgeScriptsRoot());

    const std::uint32_t                                     talkActorId        = bahamut::map::MakeNpcActorId(23001, 7);
    const std::uint32_t                                     fenceActorId       = bahamut::map::MakeNpcActorId(23001, 8);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActorEntries = {
        { talkActorId,
          "event_bridge_actor",
          1000457,
          "chara/npc/populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, scriptActorEntries);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> talkStart =
        BuildEventStartPacket(0x100, talkActorId, talkActorId, 0x410, 0x510, 3, "talkDefault", { 0x00, 0x00, 0x00, 0x00, 0x2A, 0x0F });
    std::optional<bahamut::protocol::SubPacket> fenceStart =
        BuildEventStartPacket(0x100, 0x100, fenceActorId, 0x420, 0x520, strayType, "caution", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> talkUpdate =
        BuildEventUpdatePacket(0x100, talkActorId, 0x411, 0x511, 0x611, 3, LuaNumberTail({ 7 }));
    BAHAMUT_REQUIRE((talkStart.has_value() && fenceStart.has_value() && talkUpdate.has_value()), "stray EventStart packets should build");
    BAHAMUT_REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded(), "stray EventStart probe should prime its session");

    const bahamut::map::MapRuntimeResult talkResult = ProcessClientSubPacket(runtime, *talkStart);
    const bahamut::map::MapSession*      talking    = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((talkResult.Succeeded() && ContainsRunEventFunction(talkResult, "openChoice")), "the talk should open its client function");
    BAHAMUT_REQUIRE((talking != nullptr && talking->eventCoroutineWait.has_value()), "the talk should park on its client function");
    const std::uint64_t parkedCoroutineId = talking->eventCoroutineWait->coroutineId;

    const bahamut::map::MapRuntimeResult fenceResult = ProcessClientSubPacket(runtime, *fenceStart);
    const bahamut::map::MapSession*      afterFence  = runtime.Sessions().GetSession(0x100);
    const bool                           parkKept =
        afterFence != nullptr && afterFence->eventCoroutineWait.has_value() &&
        afterFence->eventCoroutineWait->coroutineId == parkedCoroutineId &&
        afterFence->eventCoroutineWait->eventOwner == talkActorId;
    const bool talkUnchanged =
        afterFence != nullptr && afterFence->currentEventOwner == talkActorId &&
        afterFence->currentEventName == "talkDefault" && afterFence->currentEventType == 3 &&
        afterFence->currentEventTriggerActor == talkActorId &&
        afterFence->currentEventServerCodes == 0x410 && afterFence->currentEventUnknown == 0x510;

    const bahamut::map::MapRuntimeResult updateResult = ProcessClientSubPacket(runtime, *talkUpdate);
    const bahamut::map::MapSession*      afterUpdate  = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(fenceResult.Succeeded(), "the fence's EventStart should process");
    if (strayType == 2)
    {
        BAHAMUT_REQUIRE(fenceResult.clientSends.empty(), "the dropped fence should send nothing");
    }
    else
    {
        BAHAMUT_REQUIRE((fenceResult.clientSends.size() == 1 && SendsEndEventFor(fenceResult, strayType, "caution")), "a dropped order should get one EndEvent under its own type and name");
        BAHAMUT_REQUIRE(ReadUInt32At(fenceResult.clientSends[0].payload, 0) == 0x100, "the removal should name the player");
        BAHAMUT_REQUIRE(fenceResult.clientSends[0].payload[4] == 3, "the removal should use selector 3");
    }
    BAHAMUT_REQUIRE(fenceResult.zoneInClientSends.empty(), "the dropped start should send no zone-in packets");
    BAHAMUT_REQUIRE(parkKept, "the talk's park should survive the fence");
    BAHAMUT_REQUIRE(talkUnchanged, "the talk should remain the current event across the fence");
    BAHAMUT_REQUIRE(updateResult.Succeeded(), "the talk's EventUpdate should process");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(updateResult, "afterChoice"), "the talk's EventUpdate should resume its coroutine");
    BAHAMUT_REQUIRE(SendsEndEventFor(updateResult, 3, "talkDefault"), "the talk should end under its own type and name");
    BAHAMUT_REQUIRE((afterUpdate != nullptr && !afterUpdate->eventCoroutineWait.has_value() && afterUpdate->currentEventOwner == 0), "the talk's end should clear its park and current event");
}

TEST_CASE("Map runtime session filter drops a stray start during a talk park", "[map][map-lua-runtime-event]")
{
    std::string traceOutput;
    {
        INFO("talk park stray EventStart scenario should succeed");
        RunMapRuntimeSessionFilterDropsStrayStartDuringTalkPark(traceOutput);
    }

    BAHAMUT_REQUIRE(traceOutput.find("trace-events action=EVENT_START result=ignored reason=foreground-wait") != std::string::npos, "the fence's EventStart should trace as ignored under the foreground wait");
    BAHAMUT_REQUIRE(traceOutput.find("reason=owner-mismatch") == std::string::npos, "the dropped fence must not reach the runtime owner gate");
}

TEST_CASE("Map runtime removes a stray server order during a talk park", "[map][map-lua-runtime-event]")
{
    for (const std::uint8_t orderType : { std::uint8_t{ 51 }, std::uint8_t{ 53 } })
    {
        CAPTURE(orderType);
        std::string traceOutput;
        RunMapRuntimeSessionFilterDropsStrayStartDuringTalkPark(traceOutput, orderType);
        BAHAMUT_REQUIRE(traceOutput.find("reason=owner-mismatch") == std::string::npos, "the order must not reach the runtime owner gate");
    }
}

// A command parked on a client function has no expected EventStart, so the
// session layer admits a zone NPC's EventStart and the runtime ends it as a
// stray while the command keeps its park.
static void RunMapRuntimeStrayEventStartEndsUnderCommandPark(std::string& traceOutput, std::uint8_t fenceType = 2, std::uint8_t expectedSelector = 0)
{
    TraceEventsCapture       capture(true, traceOutput, "stray-event-start-command-park.log");
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(ProjectScriptsRoot());

    const std::uint32_t commandActorId =
        bahamut::map::kStaticActorIdBase | 0x000055FBU;
    const std::uint32_t                               fenceActorId       = bahamut::map::MakeNpcActorId(23001, 8);
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { commandActorId, "LogoutCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "command park static actor catalog should build");

    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> commandStart =
        BuildEventStartPacket(0x100, 0x100, commandActorId, 0x410, 0x510, 0, "commandDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> fenceStart =
        BuildEventStartPacket(0x100, 0x100, fenceActorId, 0x420, 0x520, fenceType, "caution", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> commandUpdate =
        BuildEventUpdatePacket(0x100, commandActorId, 0x411, 0x511, 0x611, 0, LuaNumberTail({ 3 }));
    BAHAMUT_REQUIRE((commandStart.has_value() && fenceStart.has_value() && commandUpdate.has_value()), "command park stray packets should build");
    BAHAMUT_REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded(), "command park stray probe should prime its session");

    const bahamut::map::MapRuntimeResult commandResult = ProcessClientSubPacket(runtime, *commandStart);
    bahamut::map::MapSession*            parked        = runtime.Sessions().GetSession(0x100);
    if (parked != nullptr)
    {
        parked->streamedActorIds.push_back(fenceActorId);
    }
    BAHAMUT_REQUIRE((commandResult.Succeeded() && ContainsRunEventFunction(commandResult, "delegateCommand")), "the command should open its confirm client function");
    BAHAMUT_REQUIRE((parked != nullptr && parked->eventCoroutineWait.has_value() && parked->eventCoroutineWait->eventOwner == commandActorId && parked->eventCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Event && !parked->eventCoroutineWait->expectedEventStart.has_value()), "the command should park on its client function with no expected EventStart");
    const std::uint64_t parkedCoroutineId = parked->eventCoroutineWait->coroutineId;

    const bahamut::map::MapRuntimeResult fenceResult = ProcessClientSubPacket(runtime, *fenceStart);
    const bahamut::map::MapSession*      afterFence  = runtime.Sessions().GetSession(0x100);
    const bool                           parkKept =
        afterFence != nullptr && afterFence->eventCoroutineWait.has_value() &&
        afterFence->eventCoroutineWait->coroutineId == parkedCoroutineId &&
        afterFence->eventCoroutineWait->eventOwner == commandActorId;
    const bool commandRestored =
        afterFence != nullptr && afterFence->currentEventOwner == commandActorId &&
        afterFence->currentEventName == "commandDefault" && afterFence->currentEventType == 0 &&
        afterFence->currentEventTriggerActor == 0x100 &&
        afterFence->currentEventServerCodes == 0x410 && afterFence->currentEventUnknown == 0x510 &&
        afterFence->currentEventLuaParams == std::vector<std::uint8_t>{ 0x0F };

    const bahamut::map::MapRuntimeResult updateResult = ProcessClientSubPacket(runtime, *commandUpdate);
    const bahamut::map::MapSession*      afterUpdate  = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(fenceResult.Succeeded(), "the fence's EventStart should process under the command park");
    BAHAMUT_REQUIRE(SendsEndEventFor(fenceResult, fenceType, "caution"), "the fence's event should end under its own type and name");
    // Selector 0 is a no-op for server-order types 50..55, so those end with 3.
    BAHAMUT_REQUIRE(std::any_of(fenceResult.clientSends.begin(), fenceResult.clientSends.end(), [expectedSelector](const bahamut::protocol::SubPacket& sent)
                                {
                                    return HasOpcode(sent, bahamut::protocol::MapServerOpcode::EndEvent) &&
                                           sent.payload.size() > 0x09 && ReadUInt8At(sent.payload, 0x04) == expectedSelector;
                                }),
                    "the stray end should carry the selector for its event type");
    BAHAMUT_REQUIRE(!SendsEndEventFor(fenceResult, 0, "commandDefault"), "the fence must not end the parked command");
    BAHAMUT_REQUIRE(parkKept, "the command's park should survive the fence");
    BAHAMUT_REQUIRE(commandRestored, "the command should be the current event again after the fence");
    BAHAMUT_REQUIRE(updateResult.Succeeded(), "the command's EventUpdate should process");
    BAHAMUT_REQUIRE(SendsEndEventFor(updateResult, 0, "commandDefault"), "the command's EventUpdate should resume it to its own end");
    BAHAMUT_REQUIRE((afterUpdate != nullptr && !afterUpdate->eventCoroutineWait.has_value() && afterUpdate->currentEventOwner == 0), "the command's end should clear its park and current event");
}

TEST_CASE("Map runtime stray event start ends under a command park", "[map][map-lua-runtime-event]")
{
    std::string traceOutput;
    {
        INFO("command park stray EventStart scenario should succeed");
        RunMapRuntimeStrayEventStartEndsUnderCommandPark(traceOutput);
    }

    BAHAMUT_REQUIRE(traceOutput.find("trace-events action=RESUME_EVENT result=miss reason=owner-mismatch stray=") != std::string::npos, "the fence's EventStart should trace as an owner-mismatch stray");
    BAHAMUT_REQUIRE(traceOutput.find("action=EVENT_START result=ignored reason=foreground-wait") == std::string::npos, "the session layer should admit the fence under a command park");
}

TEST_CASE("Map runtime stray server-order start ends with the remove selector", "[map][map-lua-runtime-event]")
{
    std::string traceOutput;
    {
        INFO("server-order stray EventStart scenario should succeed");
        RunMapRuntimeStrayEventStartEndsUnderCommandPark(traceOutput, 53, 3);
    }

    BAHAMUT_REQUIRE(traceOutput.find("reason=owner-mismatch stray=") != std::string::npos, "the stray should reach the owner-mismatch end");
}
