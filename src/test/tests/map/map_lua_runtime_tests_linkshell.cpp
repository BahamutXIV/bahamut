#include "harness/starter_actions.h"
#include "map/map_runtime_social.h"
#include "map_lua_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

using namespace bahamut::test::map_lua_runtime;

namespace
{

constexpr std::uint32_t kLinkshellCreateProbeActorId =
    bahamut::map::kStaticActorIdBase | 0x00005607U;
constexpr std::uint32_t kLinkshellDisbandProbeActorId =
    bahamut::map::kStaticActorIdBase | 0x00005608U;

struct LinkshellCreateProbe
{
    bahamut::lua::LuaHost           host;
    bahamut::map::LuaHostMapRuntime runtime;

    explicit LinkshellCreateProbe(const bahamut::map::StaticActorsBuildResult& staticActors)
    : host(CommandScriptsRoot())
    , runtime(host, bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors), {})
    {
    }
};

bahamut::map::StaticActorsBuildResult BuildProbeStaticActors()
{
    const std::vector<bahamut::map::StaticActorEntry> entries = {
        { kLinkshellCreateProbeActorId, "LinkshellCreateProbe", bahamut::map::StaticActorKind::Command },
        { kLinkshellDisbandProbeActorId, "LinkshellDisbandProbe", bahamut::map::StaticActorKind::Command }
    };
    return bahamut::map::BuildStaticActors(entries);
}

bahamut::map::MapLuaRuntimeStatus StartCreate(bahamut::map::LuaHostMapRuntime& runtime)
{
    std::vector<std::uint8_t> luaParams;
    AppendLuaStringParam(luaParams, "Bahamut");
    AppendLuaNumber(luaParams, 4);
    AppendLuaEnd(luaParams);

    bahamut::map::MapSession session = MakeSession();
    session.currentEventOwner        = kLinkshellCreateProbeActorId;
    session.currentEventType         = 2;
    session.currentEventName         = "commandContent";
    session.currentEventLuaParams    = std::move(luaParams);
    return runtime.CallEventStartedHook(session, 23001, "sea0Field01");
}

const bahamut::map::MapLuaRuntimeAction* FindAction(
    const bahamut::map::MapLuaRuntimeStatus& status,
    bahamut::map::MapLuaRuntimeActionKind    kind)
{
    const auto found = std::find_if(
        status.runtimeActions.begin(),
        status.runtimeActions.end(),
        [kind](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == kind;
        });
    return found == status.runtimeActions.end() ? nullptr : &*found;
}

bahamut::map::MapLuaRuntimeStatus ResumeWithResult(
    bahamut::map::LuaHostMapRuntime& runtime,
    std::uint64_t                    coroutineId,
    double                           resultCode)
{
    bahamut::map::MapLuaRuntimeActionArgument argument;
    argument.type                                                          = bahamut::map::MapLuaRuntimeActionArgumentType::Number;
    argument.numberValue                                                   = resultCode;
    const std::vector<bahamut::map::MapLuaRuntimeActionArgument> arguments = { argument };

    bahamut::map::MapSession session = MakeSession();
    return runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", coroutineId, arguments);
}

bool RanEventFunction(const bahamut::map::MapLuaRuntimeStatus& status, std::string_view functionName)
{
    return std::any_of(
        status.runtimeActions.begin(),
        status.runtimeActions.end(),
        [functionName](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction &&
                   action.eventFunctionName == functionName;
        });
}

bool HasOwnedEventFunction(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       owner,
    std::uint8_t                        eventType,
    std::string_view                    eventName,
    std::string_view                    functionName)
{
    if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction) ||
        packet.payload.size() < 9 + eventName.size() + 1 ||
        ReadUInt32At(packet.payload, 0x04) != owner ||
        ReadUInt8At(packet.payload, 0x08) != eventType ||
        !std::equal(eventName.begin(), eventName.end(), packet.payload.begin() + 0x09) ||
        packet.payload[0x09 + eventName.size()] != 0)
    {
        return false;
    }
    return PayloadContainsString(packet, functionName);
}

} // namespace

TEST_CASE("requestWorldLinkshellCreate records the request and parks on the linkshell result", "[map][lua][linkshell][map-lua-runtime-linkshell]")
{
    const bahamut::map::StaticActorsBuildResult staticActors = BuildProbeStaticActors();
    REQUIRE(staticActors.Succeeded());
    LinkshellCreateProbe probe(staticActors);

    const bahamut::map::MapLuaRuntimeStatus started = StartCreate(probe.runtime);
    REQUIRE(started.Succeeded());

    const bahamut::map::MapLuaRuntimeAction* request =
        FindAction(started, bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCreate);
    REQUIRE(request != nullptr);
    CHECK(request->linkshellName == "Bahamut");
    CHECK(request->linkshellCrestId == 4);
    CHECK(started.eventCoroutineId != 0);
    CHECK(started.eventCoroutineWaitKind == bahamut::map::MapCoroutineWaitKind::Signal);
    CHECK(started.eventCoroutineSignalName == "ls_result");
}

TEST_CASE("requestWorldLinkshellDisband records the request and parks on the linkshell result", "[map][lua][linkshell][map-lua-runtime-linkshell]")
{
    const bahamut::map::StaticActorsBuildResult staticActors = BuildProbeStaticActors();
    REQUIRE(staticActors.Succeeded());
    LinkshellCreateProbe probe(staticActors);

    std::vector<std::uint8_t> luaParams;
    AppendLuaStringParam(luaParams, "Bahamut");
    AppendLuaEnd(luaParams);
    bahamut::map::MapSession session = MakeSession();
    session.currentEventOwner        = kLinkshellDisbandProbeActorId;
    session.currentEventType         = 2;
    session.currentEventName         = "commandContent";
    session.currentEventLuaParams    = std::move(luaParams);

    const bahamut::map::MapLuaRuntimeStatus started =
        probe.runtime.CallEventStartedHook(session, 23001, "sea0Field01");
    REQUIRE(started.Succeeded());

    const bahamut::map::MapLuaRuntimeAction* request =
        FindAction(started, bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestLinkshellDisband);
    REQUIRE(request != nullptr);
    CHECK(request->linkshellName == "Bahamut");
    CHECK(started.eventCoroutineId != 0);
    CHECK(started.eventCoroutineWaitKind == bahamut::map::MapCoroutineWaitKind::Signal);
    CHECK(started.eventCoroutineSignalName == "ls_result");
}

TEST_CASE("waitForSignal on the linkshell result returns the numeric result it is resumed with", "[map][lua][linkshell][map-lua-runtime-linkshell]")
{
    const bahamut::map::StaticActorsBuildResult staticActors = BuildProbeStaticActors();
    REQUIRE(staticActors.Succeeded());

    for (const auto& [resultCode, expectedFunction] :
         { std::pair<double, std::string_view>{ 0.0, "eventTalkStepMakeupDone" },
           std::pair<double, std::string_view>{ 1.0, "eventTalkStepBreakDone" } })
    {
        LinkshellCreateProbe                    probe(staticActors);
        const bahamut::map::MapLuaRuntimeStatus started = StartCreate(probe.runtime);
        REQUIRE(started.Succeeded());
        REQUIRE(started.eventCoroutineId != 0);

        const bahamut::map::MapLuaRuntimeStatus resumed =
            ResumeWithResult(probe.runtime, started.eventCoroutineId, resultCode);
        REQUIRE(resumed.Succeeded());
        CHECK(RanEventFunction(resumed, expectedFunction));
    }
}

TEST_CASE("linkshell result resumes the original Lua event after an unrelated foreground event", "[map][lua][linkshell][map-lua-runtime-linkshell]")
{
    const bahamut::map::StaticActorsBuildResult staticActors = BuildProbeStaticActors();
    REQUIRE(staticActors.Succeeded());
    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry      zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost           host(CommandScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        {});
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());

    const std::vector<std::uint8_t> createParams = []
    {
        std::vector<std::uint8_t> params;
        AppendLuaStringParam(params, "Bahamut");
        AppendLuaNumber(params, 4);
        AppendLuaEnd(params);
        return params;
    }();
    const auto createStart = BuildEventStartPacket(
        0x100,
        kLinkshellCreateProbeActorId,
        kLinkshellCreateProbeActorId,
        0x410,
        0x510,
        2,
        "linkshellCreate",
        createParams);
    REQUIRE(createStart.has_value());
    const bahamut::map::MapRuntimeResult createResult =
        ProcessClientSubPacket(runtime, *createStart);
    REQUIRE(createResult.Succeeded());
    REQUIRE(createResult.backendSends.size() == 1);
    const auto* createRequest =
        std::get_if<bahamut::ipc::CreateLinkshell>(&createResult.backendSends[0]);
    REQUIRE(createRequest != nullptr);
    const bahamut::map::MapSession* parked = runtime.Sessions().GetSession(0x100);
    REQUIRE(parked != nullptr);
    REQUIRE(parked->pendingLinkshellOperation.has_value());
    const bahamut::map::MapLinkshellOperation currentOperation = *parked->pendingLinkshellOperation;

    const bahamut::map::MapRuntimeResult currentResult = runtime.Social().ProcessLinkshellResult(
        { 0x100, 1, currentOperation.operationId, currentOperation.sessionGeneration });
    REQUIRE(currentResult.error == bahamut::map::MapRuntimeError::None);
    const auto currentFunction = std::find_if(
        currentResult.clientSends.begin(),
        currentResult.clientSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOwnedEventFunction(
                packet,
                kLinkshellCreateProbeActorId,
                2,
                "linkshellCreate",
                "eventTalkStepBreakDone");
        });
    CHECK(currentFunction != currentResult.clientSends.end());
    const bahamut::map::MapSession* currentFinished = runtime.Sessions().GetSession(0x100);
    REQUIRE(currentFinished != nullptr);
    REQUIRE(currentFinished->eventCoroutineWait.has_value());
    CHECK(currentFinished->eventCoroutineWait->eventOwner == kLinkshellCreateProbeActorId);
    CHECK(currentFinished->eventCoroutineWait->eventType == 2);
    CHECK(currentFinished->eventCoroutineWait->eventName == "linkshellCreate");
    CHECK(currentFinished->currentEventOwner == kLinkshellCreateProbeActorId);

    const auto currentUpdate = BuildEventUpdatePacket(
        0x100,
        kLinkshellCreateProbeActorId,
        0x412,
        0x712,
        0x812,
        2,
        { 0x0F });
    REQUIRE(currentUpdate.has_value());
    REQUIRE(ProcessClientSubPacket(runtime, *currentUpdate).Succeeded());
    const bahamut::map::MapSession* currentSettled = runtime.Sessions().GetSession(0x100);
    REQUIRE(currentSettled != nullptr);
    CHECK_FALSE(currentSettled->eventCoroutineWait.has_value());
    CHECK_FALSE(currentSettled->backgroundCoroutineWait.has_value());
    CHECK(currentSettled->currentEventOwner == 0);

    REQUIRE(ProcessClientSubPacket(runtime, *createStart).Succeeded());
    const bahamut::map::MapSession* parkedAgain = runtime.Sessions().GetSession(0x100);
    REQUIRE(parkedAgain != nullptr);
    REQUIRE(parkedAgain->pendingLinkshellOperation.has_value());
    const bahamut::map::MapLinkshellOperation operation = *parkedAgain->pendingLinkshellOperation;

    const std::vector<std::uint8_t> foregroundParams = []
    {
        std::vector<std::uint8_t> params;
        AppendLuaStringParam(params, "Foreground");
        AppendLuaNumber(params, 0);
        AppendLuaEnd(params);
        return params;
    }();
    const auto foregroundStart = BuildEventStartPacket(
        0x100,
        kLinkshellCreateProbeActorId,
        kLinkshellCreateProbeActorId,
        0x610,
        0x710,
        3,
        "foregroundTalk",
        foregroundParams);
    REQUIRE(foregroundStart.has_value());
    REQUIRE(ProcessClientSubPacket(runtime, *foregroundStart).Succeeded());

    REQUIRE(runtime.Social().ProcessLinkshellResult(
                                { 0x100, 1, operation.operationId, operation.sessionGeneration })
                .error == bahamut::map::MapRuntimeError::None);
    const bahamut::map::MapSession* underForeground = runtime.Sessions().GetSession(0x100);
    REQUIRE(underForeground != nullptr);
    REQUIRE(underForeground->backgroundCoroutineWait.has_value());
    REQUIRE(underForeground->backgroundCoroutineWait->pendingSignalNumber.has_value());
    CHECK(*underForeground->backgroundCoroutineWait->pendingSignalNumber == 1.0);

    const auto foregroundUpdate = BuildEventUpdatePacket(
        0x100,
        kLinkshellCreateProbeActorId,
        0x611,
        0x711,
        0x811,
        3,
        { 0x0F });
    REQUIRE(foregroundUpdate.has_value());
    const bahamut::map::MapRuntimeResult finished =
        ProcessClientSubPacket(runtime, *foregroundUpdate);
    REQUIRE(finished.Succeeded());
    const auto ownedFunction = std::find_if(
        finished.clientSends.begin(),
        finished.clientSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOwnedEventFunction(
                packet,
                kLinkshellCreateProbeActorId,
                2,
                "linkshellCreate",
                "eventTalkStepBreakDone");
        });
    CHECK(ownedFunction != finished.clientSends.end());

    const bahamut::map::MapSession* rearmed = runtime.Sessions().GetSession(0x100);
    REQUIRE(rearmed != nullptr);
    REQUIRE(rearmed->eventCoroutineWait.has_value());
    CHECK(rearmed->eventCoroutineWait->eventOwner == kLinkshellCreateProbeActorId);
    CHECK(rearmed->eventCoroutineWait->eventType == 2);
    CHECK(rearmed->eventCoroutineWait->eventName == "linkshellCreate");

    const auto originalUpdate = BuildEventUpdatePacket(
        0x100,
        kLinkshellCreateProbeActorId,
        0x412,
        0x712,
        0x812,
        2,
        { 0x0F });
    REQUIRE(originalUpdate.has_value());
    const bahamut::map::MapRuntimeResult completed =
        ProcessClientSubPacket(runtime, *originalUpdate);
    CHECK(completed.Succeeded());
    const bahamut::map::MapSession* settled = runtime.Sessions().GetSession(0x100);
    REQUIRE(settled != nullptr);
    CHECK_FALSE(settled->eventCoroutineWait.has_value());
    CHECK_FALSE(settled->backgroundCoroutineWait.has_value());
    CHECK(settled->currentEventOwner == 0);
}
