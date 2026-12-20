#include "harness/starter_actions.h"
#include "map/map_runtime_social.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace
{

constexpr std::uint32_t kCreatorSessionId = 0x100;
constexpr std::uint32_t kPeerSessionId    = 0x200;

void ParkOnSignal(
    bahamut::map::MapRuntime& runtime,
    std::uint64_t             coroutineId,
    std::string_view          signalName)
{
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(session != nullptr);
    bahamut::map::MapEventCoroutineWait wait;
    wait.coroutineId                   = coroutineId;
    wait.actorId                       = kCreatorSessionId;
    wait.eventOwner                    = session->currentEventOwner;
    wait.eventType                     = session->currentEventType;
    wait.eventName                     = session->currentEventName;
    wait.eventTriggerActor             = session->currentEventTriggerActor;
    wait.eventServerCodes              = session->currentEventServerCodes;
    wait.eventUnknown                  = session->currentEventUnknown;
    wait.waitKind                      = bahamut::map::MapCoroutineWaitKind::Signal;
    wait.signalName                    = std::string(signalName);
    session->backgroundCoroutineWait   = wait;
    session->pendingLinkshellOperation = bahamut::map::MapLinkshellOperation{
        0xA01,
        session->registrationGeneration,
        session->currentEventOwner,
        session->currentEventType,
        session->currentEventName,
        coroutineId
    };
}

std::vector<std::uint8_t> PropertyBytes(std::initializer_list<std::uint8_t> head, std::string_view target)
{
    std::vector<std::uint8_t> bytes(head);
    bytes.insert(bytes.end(), target.begin(), target.end());
    return bytes;
}

bool PayloadStartsWith(const bahamut::protocol::SubPacket& packet, const std::vector<std::uint8_t>& prefix)
{
    return packet.payload.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), packet.payload.begin());
}

// Payload prefixes of the two SetActorProperty packets sent by the server
// after creating a linkshell with crest 4.
const std::vector<std::uint8_t> kCapturedGameParameter =
    PropertyBytes({ 0x1E, 0x01, 0x0F, 0x23, 0x09, 0xF5, 0x01, 0x99 }, "charaWork/gameParameter");
const std::vector<std::uint8_t> kCapturedLinkshellIcon = PropertyBytes(
    { 0x28, 0x02, 0x1D, 0x94, 0x98, 0xBC, 0x04, 0x00, 0x04, 0xD3, 0x1C, 0x2C, 0x00, 0x11, 0x09, 0xF5, 0xA0, 0x99 },
    "charaWork/linkshellIcon");

bool IsCapturedPlate(std::span<const bahamut::protocol::SubPacket> packets, std::uint32_t sourceActorId)
{
    return packets.size() == 2 &&
           HasOpcode(packets[0], bahamut::protocol::MapServerOpcode::SetActorProperty) &&
           HasOpcode(packets[1], bahamut::protocol::MapServerOpcode::SetActorProperty) &&
           packets[0].header.sourceId == sourceActorId && packets[1].header.sourceId == sourceActorId &&
           PayloadStartsWith(packets[0], kCapturedGameParameter) &&
           PayloadStartsWith(packets[1], kCapturedLinkshellIcon);
}

std::vector<std::uint8_t> LinkshellCreateParams(std::string_view name, std::int32_t crest)
{
    std::vector<std::uint8_t> params;
    bahamut::test::map_lua_runtime::AppendLuaStringParam(params, name);
    bahamut::test::map_lua_runtime::AppendLuaNumber(params, crest);
    bahamut::test::map_lua_runtime::AppendLuaEnd(params);
    return params;
}

} // namespace

TEST_CASE("linkshell plate packets match the captured crest properties", "[map][linkshell][map-runtime-linkshell]")
{
    const std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::map::BuildLinkshellPlatePackets(kCreatorSessionId, 4);
    REQUIRE(packets.has_value());
    CHECK(IsCapturedPlate(*packets, kCreatorSessionId));
}

TEST_CASE("LinkshellPlate sends the crest to the player and to players in range", "[map][linkshell][map-runtime-linkshell]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterFixtures, runtime, kPeerSessionId);
    for (const auto id : { kCreatorSessionId, kPeerSessionId })
    {
        const auto acknowledged = BuildZoneInCompletePacket(id, 1, 0);
        REQUIRE(acknowledged.has_value());
        REQUIRE(ProcessClientPacket(runtime, *acknowledged).Succeeded());
    }
    static_cast<void>(runtime.DrainPendingSessionSends(kPeerSessionId));

    const bahamut::map::MapRuntimeResult result =
        runtime.Social().ProcessLinkshellPlate(bahamut::ipc::LinkshellPlate{ kCreatorSessionId, 4 });
    const std::vector<bahamut::protocol::SubPacket> peerSends =
        runtime.DrainPendingSessionSends(kPeerSessionId);

    CHECK(result.error == bahamut::map::MapRuntimeError::None);
    CHECK(IsCapturedPlate(result.clientSends, kCreatorSessionId));
    INFO("peer sends " << peerSends.size());
    INFO("creator zone " << runtime.Sessions().GetSession(kCreatorSessionId)->zoneId << " peer zone " << runtime.Sessions().GetSession(kPeerSessionId)->zoneId);
    CHECK(IsCapturedPlate(peerSends, kCreatorSessionId));
}

TEST_CASE("LinkshellResult resumes the ls result park with the numeric result code", "[map][linkshell][map-runtime-linkshell]")
{
    bahamut::test::TestChar           characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry        zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime                 luaRuntime;
    bahamut::map::MapLuaRuntimeStatus completed;
    completed.executed = true;
    luaRuntime.eventResumeStatuses.push_back(completed);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);
    ParkOnSignal(runtime, 0xD11, "ls_result");

    const bahamut::map::MapRuntimeResult result =
        runtime.Social().ProcessLinkshellResult(bahamut::ipc::LinkshellResult{ kCreatorSessionId, 1, 0xA01, runtime.Sessions().GetSession(kCreatorSessionId)->registrationGeneration });

    CHECK(result.error == bahamut::map::MapRuntimeError::None);
    REQUIRE(luaRuntime.eventResumeCalls.size() == 1);
    CHECK(luaRuntime.eventResumeCalls[0].coroutineId == 0xD11);
    REQUIRE(luaRuntime.eventResumeCalls[0].arguments.size() == 1);
    CHECK(luaRuntime.eventResumeCalls[0].arguments[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number);
    CHECK(luaRuntime.eventResumeCalls[0].arguments[0].numberValue == 1.0);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(session != nullptr);
    CHECK_FALSE(session->backgroundCoroutineWait.has_value());
}

TEST_CASE("LinkshellResult leaves a park on another signal waiting", "[map][linkshell][map-runtime-linkshell]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;
    ParkOnSignal(runtime, 0xD12, "playerActive");

    const bahamut::map::MapRuntimeResult result =
        runtime.Social().ProcessLinkshellResult(bahamut::ipc::LinkshellResult{ kCreatorSessionId, 0, 0xA01, runtime.Sessions().GetSession(kCreatorSessionId)->registrationGeneration });

    CHECK(result.error == bahamut::map::MapRuntimeError::None);
    CHECK(luaRuntime.eventResumeCalls.empty());
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->backgroundCoroutineWait.has_value());
    CHECK(session->backgroundCoroutineWait->coroutineId == 0xD12);
}

TEST_CASE("requestWorldLinkshellCreate routes to ipc CreateLinkshell", "[map][linkshell][map-runtime-linkshell]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction create;
    create.kind               = bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCreate;
    create.linkshellName      = "Bahamut";
    create.linkshellCrestId   = 4;
    luaRuntime.runtimeActions = { create };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(kCreatorSessionId, 1);
    REQUIRE(login.has_value());
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kCreatorSessionId, true }),
        *bytes);

    REQUIRE(result.Succeeded());
    REQUIRE(result.backendSends.size() == 2);
    const auto* loginConfirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&result.backendSends[0]);
    REQUIRE(loginConfirm != nullptr);
    CHECK(loginConfirm->sessionId == kCreatorSessionId);
    CHECK(loginConfirm->errorCode == 0);
    CHECK_FALSE(loginConfirm->requestId.Valid());
    CHECK_FALSE(bahamut::ipc::HasAirshipTransferContext(loginConfirm->airshipTransfer));
    const bahamut::ipc::CreateLinkshell* sent = std::get_if<bahamut::ipc::CreateLinkshell>(&result.backendSends[1]);
    REQUIRE(sent != nullptr);
    CHECK(sent->sessionId == kCreatorSessionId);
    CHECK(sent->name == "Bahamut");
    CHECK(sent->crestId == 4);
}

TEST_CASE("requestWorldLinkshellDisband routes to ipc DeleteLinkshell with the pending operation", "[map][linkshell][map-runtime-linkshell]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction disband;
    disband.kind              = bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestLinkshellDisband;
    disband.linkshellName     = "Bahamut";
    luaRuntime.runtimeActions = { disband };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(kCreatorSessionId, 1);
    REQUIRE(login.has_value());
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kCreatorSessionId, true }),
        *bytes);

    REQUIRE(result.Succeeded());
    REQUIRE(result.backendSends.size() == 2);
    const auto* loginConfirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&result.backendSends[0]);
    REQUIRE(loginConfirm != nullptr);
    CHECK(loginConfirm->sessionId == kCreatorSessionId);
    CHECK(loginConfirm->errorCode == 0);
    CHECK_FALSE(loginConfirm->requestId.Valid());
    CHECK_FALSE(bahamut::ipc::HasAirshipTransferContext(loginConfirm->airshipTransfer));
    const bahamut::ipc::DeleteLinkshell* sent = std::get_if<bahamut::ipc::DeleteLinkshell>(&result.backendSends[1]);
    REQUIRE(sent != nullptr);
    CHECK(sent->sessionId == kCreatorSessionId);
    CHECK(sent->name == "Bahamut");
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->pendingLinkshellOperation.has_value());
    CHECK(sent->operationId == session->pendingLinkshellOperation->operationId);
    CHECK(sent->operationId != 0);
    CHECK(sent->sessionGeneration == session->pendingLinkshellOperation->sessionGeneration);
}

TEST_CASE("linkshell results require current operation session and event ownership", "[map][linkshell][map-runtime-linkshell]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    FakeMapLuaRuntime                 lua;
    bahamut::map::MapLuaRuntimeStatus completed;
    completed.executed = true;
    lua.eventResumeStatuses.push_back(completed);
    bahamut::map::SeededMapRuntime runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);
    auto* session = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(session != nullptr);
    session->currentEventOwner = 0x5001;
    session->currentEventType  = 3;
    session->currentEventName  = "talkDefault";
    ParkOnSignal(runtime, 0xD13, "ls_result");
    const auto operation = *session->pendingLinkshellOperation;
    CHECK(runtime.Social().ProcessLinkshellResult({ kCreatorSessionId, 0, operation.operationId + 1, operation.sessionGeneration }).error == bahamut::map::MapRuntimeError::None);
    CHECK(runtime.Social().ProcessLinkshellResult({ kCreatorSessionId, 0, operation.operationId, operation.sessionGeneration + 1 }).error == bahamut::map::MapRuntimeError::None);
    session->backgroundCoroutineWait->eventType = 2;
    CHECK(runtime.Social().ProcessLinkshellResult({ kCreatorSessionId, 0, operation.operationId, operation.sessionGeneration }).error == bahamut::map::MapRuntimeError::None);
    CHECK(lua.eventResumeCalls.empty());
    REQUIRE(session->pendingLinkshellOperation.has_value());
    session->backgroundCoroutineWait->eventType = operation.eventType;
    CHECK(runtime.Social().ProcessLinkshellResult({ kCreatorSessionId, 3, operation.operationId, operation.sessionGeneration }).error == bahamut::map::MapRuntimeError::None);
    REQUIRE(lua.eventResumeCalls.size() == 1);
    CHECK(lua.eventResumeCalls[0].arguments[0].numberValue == 3);
    CHECK_FALSE(session->pendingLinkshellOperation.has_value());
    CHECK(runtime.Social().ProcessLinkshellResult({ kCreatorSessionId, 0, operation.operationId, operation.sessionGeneration }).error == bahamut::map::MapRuntimeError::None);
    CHECK(lua.eventResumeCalls.size() == 1);
}

TEST_CASE("linkshell result waits for an unrelated foreground event and keeps its owner", "[map][linkshell][map-runtime-linkshell]")
{
    bahamut::test::TestChar           characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry        zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime                 lua;
    bahamut::map::MapLuaRuntimeAction create;
    create.kind                  = bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCreate;
    create.linkshellName         = "Bahamut";
    create.linkshellCrestId      = 4;
    lua.eventCoroutineId         = 0xD14;
    lua.eventCoroutineActorId    = kCreatorSessionId;
    lua.eventCoroutineWaitKind   = bahamut::map::MapCoroutineWaitKind::Signal;
    lua.eventCoroutineSignalName = "ls_result";
    lua.eventRuntimeActions      = { create };
    bahamut::map::MapLuaRuntimeStatus foregroundCompleted;
    foregroundCompleted.executed = true;
    bahamut::map::MapLuaRuntimeAction endForeground;
    endForeground.kind                 = bahamut::map::MapLuaRuntimeActionKind::EndEvent;
    foregroundCompleted.runtimeActions = { endForeground };
    bahamut::map::MapLuaRuntimeStatus originalCompleted;
    originalCompleted.executed = true;
    lua.eventResumeStatuses    = { foregroundCompleted, originalCompleted };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, lua);
    PrimeLoggedInRuntime(runtime);

    const std::uint32_t originalOwner   = bahamut::map::MakeNpcActorId(23001, 5);
    const std::uint32_t foregroundOwner = bahamut::map::MakeNpcActorId(23001, 6);
    const auto          originalStart   = BuildEventStartPacket(
        kCreatorSessionId,
        originalOwner,
        originalOwner,
        0x410,
        0x510,
        2,
        "linkshellCreate",
        LinkshellCreateParams("Bahamut", 4));
    REQUIRE(originalStart.has_value());
    REQUIRE(ProcessClientPacket(runtime, *originalStart).Succeeded());
    const bahamut::map::MapSession* parked = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(parked != nullptr);
    REQUIRE(parked->pendingLinkshellOperation.has_value());
    const bahamut::map::MapLinkshellOperation operation = *parked->pendingLinkshellOperation;

    lua.eventCoroutineId      = 0;
    lua.eventCoroutineActorId = 0;
    lua.eventCoroutineWaitKind.reset();
    lua.eventCoroutineSignalName.clear();
    lua.eventRuntimeActions.clear();
    lua.eventCoroutineId       = 0xD16;
    lua.eventCoroutineActorId  = kCreatorSessionId;
    lua.eventCoroutineWaitKind = bahamut::map::MapCoroutineWaitKind::Event;
    const auto foregroundStart = BuildEventStartPacket(
        kCreatorSessionId,
        foregroundOwner,
        foregroundOwner,
        0x610,
        0x710,
        3,
        "foregroundTalk",
        { 0x0F });
    REQUIRE(foregroundStart.has_value());
    REQUIRE(ProcessClientPacket(runtime, *foregroundStart).Succeeded());

    const bahamut::map::MapRuntimeResult deferred = runtime.Social().ProcessLinkshellResult(
        { kCreatorSessionId, 1, operation.operationId, operation.sessionGeneration });
    const bahamut::map::MapSession* underTalk = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(deferred.error == bahamut::map::MapRuntimeError::None);
    REQUIRE(underTalk != nullptr);
    CHECK_FALSE(underTalk->pendingLinkshellOperation.has_value());
    REQUIRE(underTalk->backgroundCoroutineWait.has_value());
    REQUIRE(underTalk->backgroundCoroutineWait->pendingSignalNumber.has_value());
    CHECK(*underTalk->backgroundCoroutineWait->pendingSignalNumber == 1.0);
    CHECK(lua.eventResumeCalls.empty());

    const auto foregroundUpdate = BuildEventUpdatePacket(
        kCreatorSessionId,
        foregroundOwner,
        0x611,
        0x711,
        0x811,
        3,
        { 0x0F });
    REQUIRE(foregroundUpdate.has_value());
    const bahamut::map::MapRuntimeResult completedForeground =
        ProcessClientPacket(runtime, *foregroundUpdate);
    const bahamut::map::MapSession* afterTalk = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(completedForeground.Succeeded());
    REQUIRE(lua.eventResumeCalls.size() == 2);
    CHECK(lua.eventResumeCalls[0].coroutineId == 0xD16);
    CHECK(lua.eventResumeCalls[1].coroutineId == operation.coroutineId);
    REQUIRE(lua.eventResumeCalls[1].arguments.size() == 1);
    CHECK(lua.eventResumeCalls[1].arguments[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number);
    CHECK(lua.eventResumeCalls[1].arguments[0].numberValue == 1.0);
    REQUIRE(afterTalk != nullptr);
    CHECK(afterTalk->currentEventOwner == 0);
    CHECK_FALSE(afterTalk->eventCoroutineWait.has_value());
    CHECK_FALSE(afterTalk->backgroundCoroutineWait.has_value());
}

TEST_CASE("cancelled linkshell event rejects a late result", "[map][linkshell][map-runtime-linkshell]")
{
    bahamut::test::TestChar           characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry        zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime                 lua;
    bahamut::map::MapLuaRuntimeAction create;
    create.kind                  = bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCreate;
    create.linkshellName         = "Bahamut";
    lua.eventCoroutineId         = 0xD15;
    lua.eventCoroutineActorId    = kCreatorSessionId;
    lua.eventCoroutineWaitKind   = bahamut::map::MapCoroutineWaitKind::Signal;
    lua.eventCoroutineSignalName = "ls_result";
    lua.eventRuntimeActions      = { create };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, lua);
    PrimeLoggedInRuntime(runtime);

    const std::uint32_t owner      = bahamut::map::MakeNpcActorId(23001, 7);
    const auto          eventStart = BuildEventStartPacket(
        kCreatorSessionId,
        owner,
        owner,
        0x410,
        0x510,
        2,
        "linkshellCreate",
        LinkshellCreateParams("Bahamut", 4));
    REQUIRE(eventStart.has_value());
    REQUIRE(ProcessClientPacket(runtime, *eventStart).Succeeded());
    const bahamut::map::MapSession* beforeCancel = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(beforeCancel != nullptr);
    REQUIRE(beforeCancel->pendingLinkshellOperation.has_value());
    const bahamut::map::MapLinkshellOperation operation = *beforeCancel->pendingLinkshellOperation;

    REQUIRE(runtime.EndCurrentEvent(kCreatorSessionId).Succeeded());
    const bahamut::map::MapSession* cancelled = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(cancelled != nullptr);
    CHECK_FALSE(cancelled->pendingLinkshellOperation.has_value());
    CHECK_FALSE(cancelled->backgroundCoroutineWait.has_value());
    CHECK(runtime.Social().ProcessLinkshellResult(
                              { kCreatorSessionId, 0, operation.operationId, operation.sessionGeneration })
              .error == bahamut::map::MapRuntimeError::None);
    CHECK(lua.eventResumeCalls.empty());
}

TEST_CASE("destination SessionBegin restores and clears the active linkshell crest", "[map][linkshell][session][map-runtime-linkshell]")
{
    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    REQUIRE(runtime.ProcessSessionBegin({ kCreatorSessionId, false, 0x1234 }).Succeeded());
    const bahamut::map::MapSession* restored = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(restored != nullptr);
    REQUIRE(restored->character.has_value());
    CHECK(restored->character->activeLinkshellCrest == 0x1234);

    REQUIRE(runtime.ProcessSessionBegin({ kCreatorSessionId, false, 0 }).Succeeded());
    const bahamut::map::MapSession* cleared = runtime.Sessions().GetSession(kCreatorSessionId);
    REQUIRE(cleared != nullptr);
    REQUIRE(cleared->character.has_value());
    CHECK(cleared->character->activeLinkshellCrest == 0);
}
