#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "../map_lua_runtime_tests_common.h"
#include "../map_runtime_tests_common.h"
#include "map/gathering/gathering_session.h"
#include "map/lua/gathering_catalog.h"
#include "map/map_runtime_internal.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x0131_end_event.h"

#include <algorithm>
#include <array>
#include <utility>

namespace
{

bahamut::map::gathering::GatheringPoint MiningPoint()
{
    bahamut::map::gathering::GatheringPoint point;
    point.id            = 17;
    point.zoneId        = 100;
    point.placeId       = 200;
    point.gatheringType = "mining";
    point.classId       = bahamut::map::gathering::kClassMiner;
    point.commandId     = bahamut::map::gathering::kCommandMine;
    point.grade         = 1;
    point.actorClassId  = bahamut::map::gathering::kActorMine;
    point.itemPoolId    = 9001;
    return point;
}

bahamut::map::gathering::LandGatheringPool MiningPool()
{
    return { 9001, 200, bahamut::map::gathering::kCommandMine, "mining", 1, "test pool" };
}

bahamut::map::gathering::GatheringPoint QuarryPoint()
{
    bahamut::map::gathering::GatheringPoint point = MiningPoint();
    point.gatheringType                           = "quarrying";
    point.commandId                               = bahamut::map::gathering::kCommandQuarry;
    point.actorClassId                            = bahamut::map::gathering::kActorQuarry;
    return point;
}

bahamut::map::gathering::LandGatheringPool QuarryPool()
{
    return { 9001, 200, bahamut::map::gathering::kCommandQuarry, "quarrying", 1, "test pool" };
}

struct MissRun
{
    int startBar = 0;
    int cost     = 0;
    int strikes  = 0;
    int firstBar = -1;
    int finalBar = -1;
};

// Plays every strike as a miss until the session ends.
MissRun RunMisses(
    const bahamut::map::gathering::LandGatheringStats& stats,
    const bahamut::map::gathering::GatheringPoint&     point = MiningPoint(),
    const bahamut::map::gathering::LandGatheringPool&  pool  = MiningPool())
{
    using namespace bahamut::map::gathering;
    const auto now     = SessionClock::time_point{} + std::chrono::seconds(300);
    auto       session = LandGatheringSession::Begin(61, 12, point, pool, 501, stats, now);
    REQUIRE(session.has_value());

    MissRun run;
    run.startBar    = session->NodeHp();
    run.cost        = session->StrikeCost();
    StepToken token = session->CurrentToken();
    for (int guard = 0; guard < 64; ++guard)
    {
        const LandStepResult step = session->Advance(token, 501, LandAttemptOutcome{}, now);
        REQUIRE(step.error == StepError::None);
        ++run.strikes;
        run.finalBar = step.nodeHp;
        if (run.strikes == 1)
        {
            run.firstBar = step.nodeHp;
        }
        if (step.terminal)
        {
            break;
        }
        REQUIRE(step.nextToken.has_value());
        token = *step.nextToken;
    }
    return run;
}

} // namespace

namespace
{

constexpr std::uint32_t kQuarryOffhandItemId = 7019900;

struct LandBeginRuntime final : bahamut::map::IMapLuaRuntime
{
    std::shared_ptr<const bahamut::map::GatheringCatalog>         catalog;
    std::array<bahamut::map::MapLuaGatheringPointActorBinding, 2> bindings{ { { 501, 17, 100 }, { 502, 18, 100 } } };

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind, bahamut::map::MapSession&, std::uint32_t, std::string_view) override
    {
        return {};
    }

    std::shared_ptr<const bahamut::map::GatheringCatalog> GetGatheringCatalog() const override
    {
        return catalog;
    }

    std::span<const bahamut::map::MapLuaGatheringPointActorBinding> GatheringPointActorBindings() const override
    {
        return bindings;
    }

    std::optional<bahamut::map::MapLuaItemEntry> FindItemData(std::uint32_t itemId) const override
    {
        bahamut::map::MapLuaItemEntry item;
        item.itemId   = itemId;
        item.maxStack = 99;
        if (itemId == kQuarryOffhandItemId)
        {
            item.category  = "Normal/ToolItem";
            item.mainSkill = static_cast<std::int32_t>(bahamut::ClassIdValue(bahamut::map::gathering::kClassMiner));
            item.kind      = 6104;
        }
        return item;
    }
};

struct LandBeginFixture
{
    LandBeginRuntime         runtime;
    bahamut::map::MapSession session;
    std::uint16_t            commandId = bahamut::map::gathering::kCommandMine;

    explicit LandBeginFixture(bool secondary = false, bool truth = false)
    {
        using namespace bahamut::map;
        auto point                        = secondary ? QuarryPoint() : MiningPoint();
        commandId                         = static_cast<std::uint16_t>(point.commandId);
        point.radius                      = 6.0F;
        point.minLevel                    = 1;
        point.hidden                      = truth;
        point.requiresTruth               = truth;
        runtime.bindings[0].hidden        = truth;
        runtime.bindings[0].requiresTruth = truth;
        gathering::NodeSelectionPolicy policy;
        policy.normalGroupLimit = 1;
        policy.normalSpacing    = 1.0;
        // Truth-node selection divides time by this bucket even for normal points.
        policy.truthSelectionBucketSeconds = 600;
        policy.truthRevealLeaseSeconds     = 600;
        runtime.catalog                    = std::make_shared<const GatheringCatalog>(
            std::vector{ point }, std::vector{ secondary ? QuarryPool() : MiningPool() }, std::vector<gathering::LandGatheringPoolEntry>{ { 9001, 1001, "Ore", 100, 1, 1, 0 } }, policy);
        session.sessionId = 12;
        session.zoneId    = 100;
        session.character.emplace();
        auto& character                = *session.character;
        character.id                   = 12;
        character.currentZoneId        = 100;
        character.parameters.mainSkill = gathering::kClassMiner;
        character.parameters.hp        = 100;
        character.parameters.hpMax     = 100;
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Min, 1));
        character.activeEquipment.entries = { { 0, 77, 7010001, 0 } };
        session.streamedActorIds          = { 501 };
        if (truth)
        {
            session.truthGatheringNodes.Publish(character.id, session.zoneId, point.id, 501, policy);
            session.streamedTruthGatheringActorIds = { 501 };
        }
        session.pendingLandGatheringSource = MapSession::PendingGatheringSource{ 501, commandId };
    }

    bahamut::lua::LuaHandleValue Begin(
        std::vector<bahamut::lua::LuaHandleValue> arguments = { 22002.0, 501.0 },
        bool                                      held      = false)
    {
        auto handler = bahamut::map::MakeDolMethodHandler(
            &runtime, session, bahamut::map::kStaticActorIdBase | commandId, {}, {}, [held]
            {
                return held;
            },
            {},
            {});
        const auto result = handler(12, "beginLandGatheringSession", arguments);
        REQUIRE(result);
        REQUIRE(result->AsTable());
        return *result;
    }
};

std::vector<std::uint8_t> LandMinigameParams(std::uint32_t target)
{
    using namespace bahamut::protocol::game::support;
    std::vector<std::uint8_t> tail;
    for (const auto value : { 0, 0, 0, 0, 0x4E26, 0 })
    {
        AppendLuaInt32(tail, value);
    }
    AppendLuaNil(tail);
    AppendLuaInt32(tail, 15);
    AppendLuaActor(tail, target);
    AppendLuaEnd(tail);
    return tail;
}

std::vector<std::uint8_t> PlaceRequestParams(std::int32_t variation, std::uint32_t target, bool actorTarget = true)
{
    using namespace bahamut::protocol::game::support;
    std::vector<std::uint8_t> tail;
    AppendLuaInt32(tail, variation);
    AppendLuaInt32(tail, 0);
    AppendLuaNil(tail);
    AppendLuaNil(tail);
    if (actorTarget)
    {
        AppendLuaActor(tail, target);
    }
    else
    {
        AppendLuaInt32(tail, static_cast<std::int32_t>(target));
    }
    AppendLuaNil(tail);
    AppendLuaNil(tail);
    AppendLuaNil(tail);
    AppendLuaNil(tail);
    AppendLuaEnd(tail);
    return tail;
}

} // namespace

TEST_CASE("Gathering begin binds the pending source to the minigame target", "[map][gathering][gathering-session]")
{
    LandBeginFixture fixture;
    const auto       result = fixture.Begin();
    CHECK_FALSE(std::get<bool>(result.AsTable()->fields.at("terminal").value));
    REQUIRE(fixture.session.activeLandGatheringSession);
    CHECK(fixture.session.activeLandGatheringSession->SourceActorId() == 501);
    CHECK_FALSE(fixture.session.pendingLandGatheringSource);
}

TEST_CASE("Replaced gathering requests cannot begin on another minigame target", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map;
    for (const bool newerFirst : { false, true })
    {
        CAPTURE(newerFirst);
        LandBeginFixture fixture;
        auto             points = fixture.runtime.catalog->Points();
        auto             second = points.front();
        second.id               = 18;
        second.posX             = 2.0F;
        points.push_back(second);
        auto policy             = *fixture.runtime.catalog->Policy();
        policy.normalGroupLimit = 2;
        fixture.runtime.catalog = std::make_shared<const GatheringCatalog>(
            points, fixture.runtime.catalog->Pools(), fixture.runtime.catalog->Entries(), policy);
        auto& session = fixture.session;
        session.pendingLandGatheringSource.reset();
        session.streamedActorIds.push_back(502);
        auto handler = MakeDolMethodHandler(&fixture.runtime, session, kStaticActorIdBase | 24301U, {}, {}, {}, {}, {});
        for (const double source : { 501.0, 502.0 })
        {
            const std::vector<bahamut::lua::LuaHandleValue> arguments{ source, 22002.0 };
            const auto                                      stored = handler(12, "setPendingLandGatheringSource", arguments);
            REQUIRE(stored);
            REQUIRE(std::get<bool>(stored->value));
        }
        const auto checkOlder = [&]
        {
            const auto result = fixture.Begin({ 22002.0, 501.0 });
            CHECK(std::get<std::string>(result.AsTable()->fields.at("error").value) == "sourceMismatch");
        };
        if (!newerFirst)
        {
            checkOlder();
            CHECK_FALSE(session.activeLandGatheringSession);
            REQUIRE(session.pendingLandGatheringSource);
            CHECK(session.pendingLandGatheringSource->actorId == 502);
        }
        const auto result = fixture.Begin({ 22002.0, 502.0 });
        CHECK_FALSE(std::get<bool>(result.AsTable()->fields.at("terminal").value));
        REQUIRE(session.activeLandGatheringSession);
        CHECK(session.activeLandGatheringSession->SourceActorId() == 502);
        CHECK_FALSE(session.pendingLandGatheringSource);
        if (newerFirst)
        {
            checkOlder();
            REQUIRE(session.activeLandGatheringSession);
            CHECK(session.activeLandGatheringSession->SourceActorId() == 502);
        }
    }
}

TEST_CASE("Real Lua gathering minigame reaches the first native swing", "[map][gathering][lua][gathering-session]")
{
    using namespace bahamut::map;
    LandBeginFixture                      fixture;
    bahamut::lua::LuaHost                 host(bahamut::test::map_lua_runtime::ProjectScriptsRoot());
    const std::array<StaticActorEntry, 2> entries{ {
        { kStaticActorIdBase | 22002U, "DummyCommand", StaticActorKind::Command },
        { kStaticActorIdBase | 320004U, "HarvestJudge", StaticActorKind::Judge },
    } };
    const auto                            actors = BuildStaticActors(entries);
    REQUIRE(actors.Succeeded());
    LuaHostMapRuntime luaRuntime(host, BuildMapLuaStaticActorEntries(actors.actors), {});
    auto&             session     = fixture.session;
    session.currentEventOwner     = kStaticActorIdBase | 22002U;
    session.currentEventType      = 0;
    session.currentEventName      = "commandJudgeMode";
    session.currentEventLuaParams = LandMinigameParams(501);
    luaRuntime.SetDolMethodHandler(MakeDolMethodHandler(
        &fixture.runtime, session, session.currentEventOwner, {}, {}, {}, {}, {}, []
        {
            return 1.0;
        }));
    const auto checkDelegate = [](const MapLuaRuntimeStatus& status, std::string_view name) -> const MapLuaRuntimeAction&
    {
        REQUIRE(status.Succeeded());
        REQUIRE(status.eventCoroutineId != 0);
        const auto call = std::find_if(status.runtimeActions.begin(), status.runtimeActions.end(), [name](const auto& action)
                                       {
                                           return action.kind == MapLuaRuntimeActionKind::RunEventFunction &&
                                                  action.eventFunctionName == "delegateCommand" && action.luaParams.size() >= 2 &&
                                                  action.luaParams[1].stringValue == name;
                                       });
        REQUIRE(call != status.runtimeActions.end());
        CHECK(call->luaParams[0].actorId == (kStaticActorIdBase | 320004U));
        return *call;
    };
    auto status = luaRuntime.CallEventStartedHook(session, 100, "");
    checkDelegate(status, "loadTextData");
    const auto resume = [&](std::vector<MapLuaRuntimeActionArgument> arguments)
    {
        status = luaRuntime.ResumeEventCoroutine(session, 100, "", status.eventCoroutineId, arguments);
    };
    const MapLuaRuntimeActionArgument accepted{ .type = MapLuaRuntimeActionArgumentType::Boolean, .boolValue = true };
    const auto                        number = [](double value)
    {
        return MapLuaRuntimeActionArgument{ .type = MapLuaRuntimeActionArgumentType::Number, .numberValue = value };
    };
    resume({ {} });
    checkDelegate(status, "openInputWidget");
    REQUIRE(session.activeLandGatheringSession);
    CHECK(session.activeLandGatheringSession->SourceActorId() == 501);
    resume({ accepted });
    checkDelegate(status, "orderInputWidget");
    resume({ accepted });
    checkDelegate(status, "textInputWidget");
    resume({ {} });
    checkDelegate(status, "askInputWidget");
    resume({ number(22701), number(20), accepted });
    checkDelegate(status, "orderInputWidget");
    resume({ accepted });
    checkDelegate(status, "askInputWidget");
    resume({ number(22703), number(50), accepted });
    const auto& result = checkDelegate(status, "textInputWidget");
    REQUIRE(result.luaParams.size() > 5);
    CHECK(result.luaParams[5].numberValue == gathering::kMsgMiss);
    CHECK(session.activeLandGatheringSession->NodeHp() < 100);
    CHECK(session.activeLandGatheringSession->CurrentToken().sequence == 2);
    static_cast<void>(host.ReleaseCoroutine(status.eventCoroutineId));
}

TEST_CASE("Gathering begin refusals carry plain text and a reason", "[map][gathering][gathering-session]")
{
    for (const std::string reason : { "persistenceFailed", "invalidArguments", "sourceMismatch", "invalidPoint", "wrongClass", "missingTool", "invalidState", "rankTooLow", "sessionLimit", "alreadyActive" })
    {
        CAPTURE(reason);
        LandBeginFixture fixture;
        auto&            session = fixture.session;
        if (reason == "sourceMismatch")
        {
            session.pendingLandGatheringSource.reset();
        }
        else if (reason == "invalidPoint")
        {
            session.streamedActorIds.clear();
        }
        else if (reason == "wrongClass")
        {
            session.character->parameters.mainSkill = bahamut::map::gathering::kClassBotanist;
        }
        else if (reason == "missingTool")
        {
            session.character->activeEquipment.entries.clear();
        }
        else if (reason == "invalidState")
        {
            session.character->parameters.hp = 0;
        }
        else if (reason == "rankTooLow")
        {
            auto pool               = MiningPool();
            pool.minLevel           = 2;
            fixture.runtime.catalog = std::make_shared<const bahamut::map::GatheringCatalog>(
                fixture.runtime.catalog->Points(), std::vector{ pool }, fixture.runtime.catalog->Entries(), fixture.runtime.catalog->Policy());
        }
        else if (reason == "sessionLimit")
        {
            session.nextDolSessionSequence = 0;
        }
        else if (reason == "alreadyActive")
        {
            session.activeLandGatheringSession = bahamut::map::gathering::LandGatheringSession::Begin(
                91, 12, MiningPoint(), MiningPool(), 501, {});
            REQUIRE(session.activeLandGatheringSession);
        }
        const auto  result = fixture.Begin(reason == "invalidArguments"
                                               ? std::vector<bahamut::lua::LuaHandleValue>{}
                                               : std::vector<bahamut::lua::LuaHandleValue>{ 22002.0, 501.0 },
                                           reason == "persistenceFailed");
        const auto& fields = result.AsTable()->fields;
        CHECK(std::get<bool>(fields.at("terminal").value));
        CHECK(std::get<std::string>(fields.at("error").value) == reason);
        CHECK(std::get<double>(fields.at("messageId").value) == 0);
        CHECK_FALSE(std::get<std::string>(fields.at("failureText").value).empty());
    }
}

TEST_CASE("Gathering pending source refusals send feedback", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map;
    for (const std::string reason : { "invalidArguments", "sourceMismatch", "invalidPoint" })
    {
        CAPTURE(reason);
        LandBeginFixture fixture;
        auto&            session = fixture.session;
        const auto       owner   = reason == "sourceMismatch" ? 502U : kStaticActorIdBase | 24301U;
        auto             handler = MakeDolMethodHandler(
            &fixture.runtime, session, owner, {}, {}, {}, {}, {});
        std::vector<bahamut::lua::LuaHandleValue> arguments{ 501.0, 22002.0 };
        if (reason == "invalidArguments")
        {
            arguments.clear();
        }
        else if (reason == "invalidPoint")
        {
            session.streamedActorIds.clear();
        }
        const auto result = handler(12, "setPendingLandGatheringSource", arguments);
        REQUIRE(result);
        CHECK_FALSE(std::get<bool>(result->value));
        REQUIRE(session.pendingClientSends.size() == 1);
        const auto expected = bahamut::protocol::map::BuildSendMessagePacket(
            12, bahamut::protocol::map::kMessageTypeSystemError, "", reason == "invalidArguments" ? "You cannot gather right now. Please try again." : reason == "sourceMismatch" ? "You cannot begin gathering at the selected point. Please select it again."
                                                                                                                                                                                  : "You cannot gather at that point right now.");
        REQUIRE(expected);
        CHECK(session.pendingClientSends[0].GameOpcode() == expected->GameOpcode());
        CHECK(session.pendingClientSends[0].payload == expected->payload);
    }
}

TEST_CASE("Gathering secondary begin explains a missing offhand", "[map][gathering][gathering-session]")
{
    LandBeginFixture fixture(true);
    const auto       result = fixture.Begin({ 22006.0, 501.0 });
    const auto&      fields = result.AsTable()->fields;
    CHECK(std::get<std::string>(fields.at("error").value) == "missingOffhand");
    CHECK(std::get<double>(fields.at("messageId").value) == 0);
    CHECK(std::get<std::string>(fields.at("failureText").value) == "You must equip the appropriate offhand gathering tool.");
}

TEST_CASE("A duplicate gathering commandRequest preserves the open minigame", "[map][gathering][database][gathering-session]")
{
    for (const int stage : { 0, 1, 2 })
    {
        for (const bool actorTarget : { false, true })
        {
            const bool begun = stage != 0;
            CAPTURE(stage);
            CAPTURE(actorTarget);
            PrimedMapRuntime<FakeMapLuaRuntime> fixture(MakeCharacter());
            auto*                               session = fixture.runtime.Sessions().GetSession(0x100);
            REQUIRE(session);
            const auto minigameOwner       = bahamut::map::kStaticActorIdBase | 22002U;
            session->currentEventOwner     = minigameOwner;
            session->currentEventName      = "commandJudgeMode";
            session->currentEventType      = 0;
            session->currentEventLuaParams = LandMinigameParams(501);
            session->eventCoroutineWait    = bahamut::map::MapEventCoroutineWait{
                .coroutineId = 99, .actorId = session->ActorId(), .eventOwner = minigameOwner, .eventType = 0, .eventName = "commandJudgeMode"
            };
            session->pendingLandGatheringSource = bahamut::map::MapSession::PendingGatheringSource{ 501, 22002 };
            if (begun)
            {
                session->activeLandGatheringSession = bahamut::map::gathering::LandGatheringSession::Begin(
                    91, session->ActorId(), MiningPoint(), MiningPool(), 501, {});
                session->pendingLandGatheringSource.reset();
                REQUIRE(session->activeLandGatheringSession);
                if (stage == 2)
                {
                    // The final strike leaves the minigame parked on its closing widget reply.
                    auto& active = *session->activeLandGatheringSession;
                    REQUIRE(active.Cancel(active.CurrentToken(), 501).terminal);
                }
            }
            const auto callsBefore = fixture.luaRuntime.eventHookCalls.size();
            const auto packet      = BuildEventStartPacket(
                session->sessionId, session->ActorId(), bahamut::map::kStaticActorIdBase | 24301U, 0, 0, 0, "commandRequest", PlaceRequestParams(20001, 501, actorTarget));
            REQUIRE(packet);
            const auto result = bahamut::test::map_lua_runtime::ProcessClientSubPacket(fixture.runtime, *packet);
            REQUIRE(result.Succeeded());
            const auto end = bahamut::protocol::map::BuildEndEventPacket(
                session->ActorId(), bahamut::map::kStaticActorIdBase | 24301U, "commandRequest", 0);
            REQUIRE(end);
            CHECK(std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                              {
                                  return packet.GameOpcode() == end->GameOpcode() && packet.payload == end->payload;
                              }));
            const auto minigameEnd = bahamut::protocol::map::BuildEndEventPacket(
                session->ActorId(), minigameOwner, "commandJudgeMode", 0);
            REQUIRE(minigameEnd);
            CHECK(std::none_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                               {
                                   return packet.GameOpcode() == minigameEnd->GameOpcode() && packet.payload == minigameEnd->payload;
                               }));
            CHECK(fixture.luaRuntime.eventHookCalls.size() == callsBefore);
            CHECK(session->currentEventOwner == minigameOwner);
            CHECK(session->currentEventName == "commandJudgeMode");
            REQUIRE(session->eventCoroutineWait);
            CHECK(session->eventCoroutineWait->coroutineId == 99);
            CHECK(session->activeLandGatheringSession.has_value() == begun);
            CHECK(session->pendingLandGatheringSource.has_value() != begun);
        }
    }
}

TEST_CASE("Unrelated ingress during gathering follows normal event dispatch", "[map][gathering][database][gathering-session]")
{
    using namespace bahamut::map;
    for (const std::string scenario : { "noWait", "staleOwner", "staleName", "staleType", "waitType", "fishing", "differentTrigger", "differentOwner", "differentName", "differentTarget", "differentVariation", "freeFishing", "emptyTail", "differentMinigameTarget" })
    {
        for (const bool begun : { false, true })
        {
            CAPTURE(scenario);
            CAPTURE(begun);
            PrimedMapRuntime<FakeMapLuaRuntime> fixture(MakeCharacter());
            auto*                               session = fixture.runtime.Sessions().GetSession(0x100);
            REQUIRE(session);
            const auto minigameOwner            = kStaticActorIdBase | (scenario == "fishing" ? 22004U : 22002U);
            session->currentEventOwner          = minigameOwner;
            session->currentEventName           = "commandJudgeMode";
            session->currentEventType           = 0;
            session->currentEventLuaParams      = LandMinigameParams(scenario == "differentMinigameTarget" ? 502 : 501);
            session->pendingLandGatheringSource = MapSession::PendingGatheringSource{ 501, 22002 };
            if (begun)
            {
                session->activeLandGatheringSession = gathering::LandGatheringSession::Begin(
                    91, session->ActorId(), MiningPoint(), MiningPool(), 501, {});
                REQUIRE(session->activeLandGatheringSession);
                session->pendingLandGatheringSource.reset();
            }
            session->eventCoroutineWait = MapEventCoroutineWait{
                .coroutineId = 99, .actorId = session->ActorId(), .eventOwner = minigameOwner, .eventType = 0, .eventName = "commandJudgeMode"
            };
            if (scenario == "noWait")
            {
                session->eventCoroutineWait.reset();
            }
            else if (scenario == "staleOwner")
            {
                session->currentEventOwner = 0;
            }
            else if (scenario == "staleName")
            {
                session->currentEventName.clear();
            }
            else if (scenario == "staleType")
            {
                session->currentEventType = 5;
            }
            else if (scenario == "waitType")
            {
                session->eventCoroutineWait->eventType = 5;
            }
            const auto        trigger   = scenario == "differentTrigger" ? session->ActorId() + 1 : session->ActorId();
            const auto        owner     = kStaticActorIdBase | (scenario == "differentOwner" ? 22003U : 24301U);
            const std::string name      = scenario == "differentName" ? "commandForced" : "commandRequest";
            const auto        variation = scenario == "freeFishing" ? 30003 : scenario == "differentVariation" ? 20002
                                                                                                               : 20001;
            const auto        target    = scenario == "differentTarget" ? 502U : 501U;
            const auto        tail      = scenario == "emptyTail" ? std::vector<std::uint8_t>{ 0x0F } : PlaceRequestParams(variation, target);
            const auto        packet    = BuildEventStartPacket(session->sessionId, trigger, owner, 0, 0, 0, name, tail);
            REQUIRE(packet);
            const auto callsBefore = fixture.luaRuntime.eventHookCalls.size();
            const auto result      = bahamut::test::map_lua_runtime::ProcessClientSubPacket(fixture.runtime, *packet);
            REQUIRE(result.Succeeded());
            if (scenario == "differentTarget")
            {
                // A second request for another node is refused while the minigame is open; no script runs.
                CHECK(fixture.luaRuntime.eventHookCalls.size() == callsBefore);
                CHECK(std::count_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                                    {
                                        return packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::EndEvent);
                                    }) == 1);
                CHECK(session->eventCoroutineWait.has_value());
                CHECK(session->currentEventName == "commandJudgeMode");
                continue;
            }
            REQUIRE(fixture.luaRuntime.eventHookCalls.size() == callsBefore + 1);
            CHECK(fixture.luaRuntime.eventHookCalls.back().eventOwner == owner);
            CHECK(fixture.luaRuntime.eventHookCalls.back().eventName == name);
        }
    }
}

TEST_CASE("Land strike scores read the aim and the strike gauge", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    const std::vector<LandGatheringPoolEntry> entries{
        { 9001, 1, "low", 100, 1, 1, std::int8_t{ -2 } },
        { 9001, 2, "high", 100, 1, 1, std::int8_t{ 3 } },
    };
    INFO("notch s is aim value 50 + 10s, so these sit at 30 and 80");
    CHECK(AimAccuracy(30.0, entries) == 100.0);
    CHECK(AimAccuracy(80.0, entries) == 100.0);
    CHECK(AimAccuracy(70.0, entries) == 90.0);
    CHECK(AimAccuracy(0.0, entries) == 70.0);
    CHECK(AimAccuracy(10.0, { { 9001, 1, "any", 100, 1, 1, std::nullopt } }) == 100.0);

    CHECK(MiningGaugeScore(-1.0) == 0.0);
    CHECK(MiningGaugeScore(64.0) == 64.0);
    CHECK(MiningGaugeScore(101.0) == 100.0);

    CHECK(LoggingGaugeScore(0.0) == 100.0);
    CHECK(LoggingGaugeScore(5.0) == 100.0);
    CHECK(LoggingGaugeScore(25.0) == 50.0);
    CHECK(LoggingGaugeScore(45.0) == 0.0);
    CHECK(LoggingGaugeScore(91.0) == 0.0);
    CHECK_THAT(AverageLoggingGaugeScore(), Catch::Matchers::WithinAbs(190825.0 / 4186.0, 1e-9));
}

TEST_CASE("Logging targets cover the sweep and feedback follows the distance", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    CHECK(LoggingTargetAngle(0.0) == -45);
    CHECK(LoggingTargetAngle(0.5) == 0);
    CHECK(LoggingTargetAngle(1.0) == 45);

    CHECK(LoggingFeedbackMessage(std::nullopt, 30.0) == kMsgMiss);
    CHECK(LoggingFeedbackMessage(40.0, std::nullopt) == kMsgMiss);
    CHECK(LoggingFeedbackMessage(40.0, 40.0) == kMsgMiss);
    CHECK(LoggingFeedbackMessage(30.0, 40.0) == kMsgCloser);
    CHECK(LoggingFeedbackMessage(50.0, 40.0) == kMsgFarther);
    CHECK(LoggingFeedbackMessage(15.0, 10.0) == kMsgPromising);
    CHECK(LoggingFeedbackMessage(5.0, std::nullopt) == kMsgNearFinalCut);
}

TEST_CASE("A logging swing keeps its hidden target until a strike succeeds", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    const auto now     = SessionClock::time_point{} + std::chrono::seconds(100);
    auto       session = LandGatheringSession::Begin(77, 12, MiningPoint(), MiningPool(), 501, {}, now);
    REQUIRE(session);
    session->Swing() = LogSwing{ 12, 30.0 };

    const LandStepResult miss = session->Advance(session->CurrentToken(), 501, {}, now);
    REQUIRE(miss.nextToken);
    REQUIRE(session->Swing());
    CHECK(session->Swing()->targetAngle == 12);
    CHECK(session->Swing()->lastDistance == 30.0);

    const LandStepResult hit = session->Advance(*miss.nextToken, 501, { true, 1001, 1, 1, 0 }, now);
    REQUIRE(hit.error == StepError::None);
    CHECK_FALSE(session->Swing());
}

TEST_CASE("land strike chance keeps the base chance for average play", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    using Catch::Matchers::WithinAbs;

    const std::vector<LandGatheringPoolEntry> centred{ { 9001, 1, "mid", 100, 1, 1, std::int8_t{ 0 } } };
    const std::vector<LandGatheringPoolEntry> edge{ { 9001, 1, "low", 100, 1, 1, std::int8_t{ -5 } } };
    const std::vector<LandGatheringPoolEntry> pair{
        { 9001, 1, "low", 100, 1, 1, std::int8_t{ -2 } },
        { 9001, 2, "high", 100, 1, 1, std::int8_t{ 3 } },
    };
    const std::vector<LandGatheringPoolEntry> unaimed{ { 9001, 1, "any", 100, 1, 1, std::nullopt } };

    CHECK(AverageAimAccuracy(centred) == 75.0);
    CHECK(AverageAimAccuracy(edge) == 50.0);
    CHECK(AverageAimAccuracy(pair) == 87.25);
    CHECK(AverageAimAccuracy(unaimed) == 100.0);

    const auto chance = [](double base, double aim, double gauge, const std::vector<LandGatheringPoolEntry>& entries)
    {
        return StrikeSuccessChance(
            base, AimAccuracy(aim, entries), MiningGaugeScore(gauge), AverageAimAccuracy(entries), 50.0);
    };

    // Every logging target, reading and aim value averages back to the base chance.
    double total = 0.0;
    for (int target = kMinLogTargetAngle; target <= kMaxLogTargetAngle; ++target)
    {
        for (int angle = kMinLogAngle; angle <= kMaxLogAngle; ++angle)
        {
            for (int aim = 0; aim <= 100; ++aim)
            {
                const double weight = aim == 0 || aim == 100 ? 0.5 : 1.0;
                total += weight * StrikeSuccessChance(
                                      0.30, AimAccuracy(aim, centred), LoggingGaugeScore(std::abs(angle - target)), AverageAimAccuracy(centred), AverageLoggingGaugeScore());
            }
        }
    }
    CHECK_THAT(total / (100.0 * (kMaxLogTargetAngle - kMinLogTargetAngle + 1) * (kMaxLogAngle - kMinLogAngle + 1)), WithinAbs(0.30, 1e-9));

    // Perfect: on the sweet spot with a full gauge, never above certainty.
    CHECK_THAT(chance(0.50, 50.0, 100.0, centred), WithinAbs(0.80, 1e-9));
    CHECK(chance(0.70, 50.0, 100.0, centred) == 1.0);
    CHECK(chance(0.70, 0.0, 100.0, edge) == 1.0);
    CHECK_THAT(chance(0.50, 100.0, 100.0, unaimed), WithinAbs(2.0 / 3.0, 1e-9));

    // Average: an accuracy and a gauge score that sum to their expected values.
    CHECK(chance(0.50, 25.0, 50.0, centred) == 0.50);
    CHECK(chance(0.70, 50.0, 25.0, centred) == 0.70);
    CHECK(chance(0.50, 50.0, 50.0, edge) == 0.50);
    CHECK(chance(0.50, 100.0, 50.0, unaimed) == 0.50);

    // Worst: the aim value farthest from the sweet spot with an empty gauge.
    CHECK_THAT(chance(0.50, 0.0, 0.0, centred), WithinAbs(0.20, 1e-9));
    CHECK(chance(0.50, 100.0, 0.0, edge) == 0.0);
    CHECK_THAT(chance(0.50, 0.0, 0.0, unaimed), WithinAbs(1.0 / 3.0, 1e-9));
}

TEST_CASE("Gathering session tokens bind actor and reward each accepted step once", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    const auto         now = SessionClock::time_point{} + std::chrono::seconds(100);
    LandGatheringStats stats;
    auto               session = LandGatheringSession::Begin(77, 12, MiningPoint(), MiningPool(), 501, stats, now);

    REQUIRE(session.has_value());
    const StepToken      firstToken = session->CurrentToken();
    LandAttemptOutcome   firstAttempt{ true, 1001, 1, 1, 0 };
    const LandStepResult wrongActor = session->Advance(firstToken, 502, firstAttempt, now);
    CHECK(wrongActor.error == StepError::ActorMismatch);
    CHECK(session->AttemptsRemaining() == 2);

    const LandStepResult first = session->Advance(firstToken, 501, firstAttempt, now);
    REQUIRE(first.error == StepError::None);
    REQUIRE(first.nextToken.has_value());
    CHECK(first.success);
    CHECK(first.itemId == 1001);
    CHECK(first.awardToken == firstToken);
    CHECK_FALSE(first.terminal);

    const LandStepResult replay = session->Advance(firstToken, 501, firstAttempt, now);
    CHECK(replay.error == StepError::StaleToken);
    CHECK_FALSE(replay.awardToken.has_value());
    CHECK(session->AttemptsRemaining() == 1);

    LandAttemptOutcome   finalAttempt{ true, 1002, 2, 4, 100 };
    const LandStepResult final = session->Advance(*first.nextToken, 501, finalAttempt, now);
    CHECK(final.error == StepError::None);
    CHECK(final.terminal);
    CHECK(final.depleted);
    CHECK(final.depletionToken == first.nextToken);
    CHECK(final.awardToken == first.nextToken);

    const LandStepResult terminalReplay = session->Advance(*first.nextToken, 501, finalAttempt, now);
    CHECK(terminalReplay.error == StepError::Terminal);
    CHECK_FALSE(terminalReplay.depleted);
    CHECK_FALSE(terminalReplay.awardToken.has_value());
}

TEST_CASE("Gathering session main-hand strikes equal the attempt count without status", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    // Output 0, 35, 70 and 105 give AttemptCount 2, 3, 4 and 5.
    const std::array<std::pair<int, int>, 4> cases = { { { 0, 2 }, { 35, 3 }, { 70, 4 }, { 105, 5 } } };
    for (const auto& entry : cases)
    {
        INFO("output=" << entry.first);
        LandGatheringStats stats;
        stats.output = entry.first;
        REQUIRE(AttemptCount(stats, 1, false) == entry.second);

        const MissRun run = RunMisses(stats);
        CHECK(run.startBar == 100);
        CHECK(run.strikes == entry.second);
        CHECK(run.finalBar == 0);
    }

    // At five strikes each one costs 20, so the first leaves 80.
    LandGatheringStats five;
    five.output               = 105;
    const MissRun fiveStrikes = RunMisses(five);
    CHECK(fiveStrikes.cost == 20);
    CHECK(fiveStrikes.firstBar == 80);
}

TEST_CASE("Gathering session Resolve lowers the strike cost and adds strikes", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;

    // Cost is ceil(ceil(100 / N) * 80 / 100): 40, 28, 20 and 16 for N = 2..5.
    struct Case
    {
        int output;
        int cost;
        int strikes;
    };

    const std::array<Case, 4> cases = { { { 0, 40, 3 }, { 35, 28, 4 }, { 70, 20, 5 }, { 105, 16, 7 } } };
    for (const Case& expected : cases)
    {
        INFO("output=" << expected.output);
        LandGatheringStats stats;
        stats.output                        = expected.output;
        stats.remainderCostReductionPercent = 20;
        REQUIRE(LandStrikeCost(stats, 1) == expected.cost);

        const MissRun run = RunMisses(stats);
        CHECK(run.startBar == 100);
        CHECK(run.cost == expected.cost);
        CHECK(run.strikes == expected.strikes);
        CHECK(run.finalBar == 0);
    }

    // Reductions above 75 percent are capped, so the cost stays at ceil(20 * 25 / 100) = 5.
    LandGatheringStats capped;
    capped.output                        = 105;
    capped.remainderCostReductionPercent = 200;
    const MissRun cappedRun              = RunMisses(capped);
    CHECK(cappedRun.cost == 5);
    CHECK(cappedRun.strikes == 20);
}

TEST_CASE("Gathering session Remainder raises the starting bar", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    LandGatheringStats stats;
    stats.output         = 105;
    stats.remainderBonus = 20;

    // Cost stays 20, so a 120 bar lasts ceil(120 / 20) = 6 strikes.
    const MissRun remainder = RunMisses(stats);
    CHECK(remainder.startBar == 120);
    CHECK(remainder.cost == 20);
    CHECK(remainder.firstBar == 100);
    CHECK(remainder.strikes == 6);
    CHECK(remainder.finalBar == 0);

    // With Resolve 20 as well the cost is 16, so the bar lasts ceil(120 / 16) = 8 strikes.
    stats.remainderCostReductionPercent = 20;
    const MissRun both                  = RunMisses(stats);
    CHECK(both.startBar == 120);
    CHECK(both.cost == 16);
    CHECK(both.strikes == 8);
    CHECK(both.finalBar == 0);

    LandGatheringStats negative;
    negative.remainderBonus = -50;
    CHECK(RunMisses(negative).startBar == 100);
}

TEST_CASE("Gathering session secondary commands stay one strike and drain the bar", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    LandGatheringStats stats;
    stats.output                        = 105;
    stats.remainderBonus                = 20;
    stats.remainderCostReductionPercent = 20;

    const MissRun plain = RunMisses(LandGatheringStats{}, QuarryPoint(), QuarryPool());
    CHECK(plain.startBar == 100);
    CHECK(plain.strikes == 1);
    CHECK(plain.finalBar == 0);

    const MissRun boosted = RunMisses(stats, QuarryPoint(), QuarryPool());
    CHECK(boosted.startBar == 120);
    CHECK(boosted.cost == 120);
    CHECK(boosted.strikes == 1);
    CHECK(boosted.finalBar == 0);
}

TEST_CASE("Gathering session enforces point and pool minimum rank", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    const auto         now = SessionClock::time_point{} + std::chrono::seconds(150);
    LandGatheringStats stats;
    stats.rank = 9;

    GatheringPoint point   = MiningPoint();
    point.minLevel         = 10;
    LandGatheringPool pool = MiningPool();
    pool.minLevel          = 7;
    CHECK_FALSE(LandGatheringSession::Begin(90, 12, point, pool, 501, stats, now).has_value());

    point.minLevel = 5;
    pool.minLevel  = 10;
    CHECK_FALSE(LandGatheringSession::Begin(91, 12, point, pool, 501, stats, now).has_value());

    stats.rank = 10;
    CHECK(LandGatheringSession::Begin(92, 12, point, pool, 501, stats, now).has_value());
}

TEST_CASE("Gathering session cancellation and expiry consume the live token", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    const auto         now = SessionClock::time_point{} + std::chrono::seconds(200);
    LandGatheringStats stats;
    auto               cancelled = LandGatheringSession::Begin(81, 12, MiningPoint(), MiningPool(), 501, stats, now);
    REQUIRE(cancelled.has_value());

    const StepToken      cancelToken = cancelled->CurrentToken();
    const LandStepResult wrongActor  = cancelled->Cancel(cancelToken, 777, now);
    CHECK(wrongActor.error == StepError::ActorMismatch);
    const LandStepResult cancelResult = cancelled->Cancel(cancelToken, 501, now);
    CHECK(cancelResult.error == StepError::None);
    CHECK(cancelResult.cancelled);
    CHECK(cancelResult.terminal);
    CHECK_FALSE(cancelResult.depleted);
    CHECK(cancelled->Cancel(cancelToken, 501, now).error == StepError::Terminal);

    auto expired = LandGatheringSession::Begin(82, 12, MiningPoint(), MiningPool(), 501, stats, now);
    REQUIRE(expired.has_value());
    const auto expiryResult = expired->Advance(
        expired->CurrentToken(), 501, LandAttemptOutcome{}, now + kGatheringSessionTtl);
    CHECK(expiryResult.error == StepError::Expired);
    CHECK(expiryResult.terminal);
    CHECK_FALSE(expiryResult.depleted);
}

TEST_CASE("Gathering actor cache preserves point and spawn actor identities", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    GatheringPoint point = MiningPoint();
    point.label          = "Test node";

    const auto projected = ProjectPointForActorSpawn(point, 0x1A002U);
    REQUIRE(projected.has_value());
    CHECK(projected->actorId == 0x1A002U);
    CHECK(projected->pointId == point.id);
    CHECK(projected->actorId != projected->pointId);
    CHECK(projected->actorClassId == kActorMine);
    CHECK(projected->name == "Test node");
    CHECK_FALSE(ProjectPointForActorSpawn(point, 0).has_value());
}

TEST_CASE("Gathering catalog accessors expose stable sorted lookup and pool slices", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map;
    using namespace bahamut::map::gathering;
    GatheringPoint         point = MiningPoint();
    LandGatheringPool      pool  = MiningPool();
    LandGatheringPoolEntry entry{ 9001, 1001, "ore", 2, 1, 1, std::nullopt };
    GatheringCatalog       catalog({ point }, { pool }, { entry });

    CHECK(catalog.PointById(point.id) != nullptr);
    CHECK(catalog.PointById(999) == nullptr);
    CHECK(catalog.PoolById(pool.id) != nullptr);
    CHECK(catalog.IsPointUsable(point));
    CHECK(catalog.UsablePoints().size() == 1);
    REQUIRE(catalog.EntriesForPool(pool.id).size() == 1);
    CHECK(catalog.EntriesForPool(pool.id).front().itemId == entry.itemId);
}

TEST_CASE("A secondary point spends one attempt per command", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map::gathering;
    const auto now     = SessionClock::time_point{} + std::chrono::seconds(300);
    auto       session = LandGatheringSession::Begin(93, 12, QuarryPoint(), QuarryPool(), 501, {}, now);
    REQUIRE(session);
    const LandStepResult first = session->Advance(session->CurrentToken(), 501, {}, now);
    CHECK(first.terminal);
    CHECK_FALSE(first.depleted);
    CHECK_FALSE(first.depletionToken);
    CHECK_FALSE(first.nextToken);
    CHECK(first.attemptsRemaining == 5);

    auto last = LandGatheringSession::Begin(94, 12, QuarryPoint(), QuarryPool(), 501, {}, now, 1);
    REQUIRE(last);
    const LandStepResult spent = last->Advance(last->CurrentToken(), 501, {}, now);
    CHECK(spent.terminal);
    CHECK(spent.depleted);
    CHECK(spent.attemptsRemaining == 0);
}

TEST_CASE("A secondary point keeps its count across commands", "[map][gathering][gathering-session]")
{
    using namespace bahamut::map;
    const auto       truth = GENERATE(false, true);
    LandBeginFixture fixture(true, truth);
    auto&            character = *fixture.session.character;
    character.activeEquipment.entries.push_back({ 1, 78, kQuarryOffhandItemId, 0 });
    CharacterInventoryItem offhand;
    offhand.serverItemId = 78;
    offhand.itemId       = kQuarryOffhandItemId;
    offhand.quantity     = 1;
    CharacterItemPackage normal;
    normal.packageId = kCharacterItemPackageNormal;
    normal.items     = { offhand };
    character.itemPackages.push_back(normal);

    double      roll = 0.99;
    std::string saveError;
    const auto  handler = [&]
    {
        return MakeDolMethodHandler(
            &fixture.runtime, fixture.session, kStaticActorIdBase | fixture.commandId, [&](std::span<const InventoryOperation>, DolExperience, std::uint32_t, gathering::StepToken)
            {
                return saveError;
            },
            {},
            {},
            {},
            {},
            [&]
            {
                return roll;
            });
    };
    const auto swing = [&]
    {
        fixture.session.pendingLandGatheringSource                = MapSession::PendingGatheringSource{ 501, fixture.commandId };
        const auto                                      begun     = fixture.Begin({ 22006.0, 501.0 });
        const auto                                      sessionId = std::get<double>(begun.AsTable()->fields.at("sessionId").value);
        const auto                                      token     = std::get<double>(begun.AsTable()->fields.at("stepToken").value);
        const std::vector<bahamut::lua::LuaHandleValue> arguments{ sessionId, 22006.0, 50.0, token };
        const auto                                      result = handler()(12, "advanceLandGatheringSession", arguments);
        REQUIRE(result);
        REQUIRE(result->AsTable());
        return *result;
    };
    const auto remaining = [](const bahamut::lua::LuaHandleValue& result)
    {
        return std::get<double>(result.AsTable()->fields.at("attemptsRemaining").value);
    };

    CHECK(remaining(swing()) == 5);
    // A yield that fails to save costs nothing.
    roll      = 0.0;
    saveError = "persistenceFailed";
    CHECK(std::get<std::string>(swing().AsTable()->fields.at("error").value) == "persistenceFailed");
    roll = 0.99;
    for (int expected = 4; expected >= 0; --expected)
    {
        CAPTURE(expected);
        CHECK(fixture.session.depletedGatheringPoints.empty());
        const auto result = swing();
        CHECK(remaining(result) == expected);
        CHECK(std::get<bool>(result.AsTable()->fields.at("depleted").value) == (expected == 0));
    }
    CHECK(fixture.session.depletedGatheringPoints.size() == (truth ? 0U : 1U));
    REQUIRE(fixture.session.pendingGatheringNodeCompletions.size() == 1U);
    const auto hasRemove = [&]
    {
        return std::count_if(fixture.session.pendingClientSends.begin(), fixture.session.pendingClientSends.end(), [](const auto& packet)
                             {
                                 return packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RemoveActor);
                             });
    };
    CHECK(hasRemove() == 0);
    CHECK(fixture.session.streamedActorIds == std::vector<std::uint32_t>{ 501 });
    if (truth)
    {
        CHECK(fixture.session.streamedTruthGatheringActorIds.empty());
        CHECK_FALSE(fixture.session.truthGatheringNodes.Reveal());
    }
    CHECK(fixture.session.secondaryGatheringAttempts.empty());
}

TEST_CASE("A spent offhand Truth node is removed only in its original zone on event close", "[map][gathering][database][gathering-session]")
{
    using namespace bahamut::map;
    const bool                         inOriginalZone = GENERATE(false, true);
    PrimedMapRuntime<LandBeginRuntime> fixture(MakeCharacter());
    auto*                              session = fixture.runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    auto point   = QuarryPoint();
    point.hidden = point.requiresTruth = true;
    point.zoneId                       = inOriginalZone ? session->character->EffectiveZoneId() : 100;
    fixture.luaRuntime.catalog         = std::make_shared<const GatheringCatalog>(
        std::vector{ point }, std::vector{ QuarryPool() }, std::vector<gathering::LandGatheringPoolEntry>{}, gathering::NodeSelectionPolicy{});
    const auto remove = bahamut::protocol::map::BuildRemoveActorPacket(501);
    REQUIRE(remove);
    session->currentEventOwner = kStaticActorIdBase | gathering::kCommandQuarry;
    session->currentEventName  = "commandJudgeMode";
    session->streamedActorIds.push_back(501);
    session->currentEventTriggerActor = 501;
    const bool            nestedTimer = GENERATE(false, true);
    MapEventCoroutineWait stow{};
    stow.coroutineId       = 73;
    stow.actorId           = session->ActorId();
    stow.eventOwner        = session->currentEventOwner;
    stow.eventType         = session->currentEventType;
    stow.eventName         = session->currentEventName;
    stow.waitKind          = MapCoroutineWaitKind::Time;
    stow.waitSeconds       = 22.0 / 3.0;
    stow.eventTriggerActor = 501;
    if (nestedTimer)
    {
        auto& duty                  = session->backgroundCoroutineWait.emplace();
        duty.coroutineId            = 74;
        duty.eventOwner             = 99;
        duty.eventName              = "duty";
        duty.waitKind               = MapCoroutineWaitKind::Signal;
        session->timedCoroutineWait = stow;
    }
    else
    {
        session->backgroundCoroutineWait = stow;
    }
    session->pendingGatheringNodeCompletions.push_back({ 1, point.zoneId, point.id, 501, session->currentEventOwner, remove });
    session->pendingClientSends.clear();
    REQUIRE(fixture.runtime.EndCurrentEvent(session->sessionId).Succeeded());
    CHECK(session->pendingGatheringNodeCompletions.empty());
    CHECK_FALSE(session->timedCoroutineWait);
    CHECK(session->backgroundCoroutineWait.has_value() == nestedTimer);
    if (nestedTimer)
    {
        REQUIRE(session->backgroundCoroutineWait);
        CHECK(session->backgroundCoroutineWait->coroutineId == 74);
    }
    CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), 501) == session->streamedActorIds.end());
    CHECK(std::count_if(session->pendingClientSends.begin(), session->pendingClientSends.end(), [&](const auto& packet)
                        {
                            return packet.GameOpcode() == remove->GameOpcode() && packet.payload == remove->payload;
                        }) == (inOriginalZone ? 1 : 0));
    CHECK_FALSE(session->normalGatheringNodes.Cached(session->ActorId(), point.zoneId));
}
