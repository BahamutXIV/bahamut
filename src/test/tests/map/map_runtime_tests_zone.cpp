#include "fixtures/log_capture.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/temp_directory.h"
#include "log/logging_settings.h"
#include "map/map_runtime_movement.h"
#include "map_runtime_tests_common.h"

#include "actor/script/script_actor_init_params.h"
#include "harness/test_application.h"
#include "zone/seamless_boundaries.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

static std::optional<bahamut::protocol::SubPacket> BuildSetTargetPacket(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t attackTarget)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(attackTarget))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::SetTarget),
        sessionId,
        payload.Bytes());
}

static std::optional<bahamut::protocol::SubPacket> BuildLockTargetPacket(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t otherVal)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(otherVal))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget),
        sessionId,
        payload.Bytes());
}

static std::optional<bahamut::protocol::SubPacket> BuildCountdownRequestPacket(
    std::uint32_t sessionId,
    std::uint8_t  countdownLength,
    std::uint64_t syncTime)
{
    bahamut::protocol::ByteWriter payload(0x10);
    if (!payload.WriteUInt8(countdownLength))
    {
        return std::nullopt;
    }

    while (payload.Size() < 0x08)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    if (!payload.WriteUInt64(syncTime))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::CountdownRequest),
        sessionId,
        payload.Bytes());
}

static std::optional<bahamut::protocol::SubPacket> BuildItemPackageRequestPacket(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t packageId)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(packageId))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ItemPackageRequest),
        sessionId,
        payload.Bytes());
}

TEST_CASE("Map runtime forwards item package request client sends", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithItemPackage());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> request =
        BuildItemPackageRequestPacket(0x100, 0x100, bahamut::map::kCharacterItemPackageNormal);

    BAHAMUT_REQUIRE(request.has_value(), "runtime item package packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *request });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime item package stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime item package stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 2, "runtime item package should keep packet events");
    BAHAMUT_REQUIRE(result.events[1].action == bahamut::map::MapSessionAction::SendItemPackage, "runtime item package should preserve packet action");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "runtime item package should expose client sends");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "runtime item package should start inventory change");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "runtime item package should start requested package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX01), "runtime item package should include requested package list");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::InventorySetEnd), "runtime item package should end requested package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::InventoryEndChange), "runtime item package should end inventory change");
    BAHAMUT_REQUIRE(result.zoneInClientSends.empty(), "runtime item package should not route through zone-in sends");
}

TEST_CASE("Map runtime records zone in complete", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> zoneInComplete =
        BuildZoneInCompletePacket(0x100, 0x11223344);

    BAHAMUT_REQUIRE((login.has_value() && zoneInComplete.has_value()), "runtime zone-in complete packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *zoneInComplete });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime zone-in complete stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime zone-in complete stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 3, "runtime zone-in complete should keep packet events");
    BAHAMUT_REQUIRE(result.events[2].action == bahamut::map::MapSessionAction::ZoneInComplete, "runtime zone-in complete should preserve packet action");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneInComplete), "runtime zone-in complete should mark session complete");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneInCompleteTimestamp == 0x11223344), "runtime zone-in complete should preserve timestamp");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneInArrivalValue == -1), "runtime zone-in complete should preserve signed arrival value");
    BAHAMUT_REQUIRE(result.backendSends.size() == 1, "runtime zone-in complete should retain only the login acknowledgement");
    const auto* loginConfirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&result.backendSends[0]);
    REQUIRE(loginConfirm != nullptr);
    CHECK(loginConfirm->sessionId == 0x100);
    CHECK(loginConfirm->errorCode == 0);
    CHECK_FALSE(loginConfirm->requestId.Valid());
    CHECK_FALSE(bahamut::ipc::HasAirshipTransferContext(loginConfirm->airshipTransfer));
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime zone-in complete should not send direct client packets");
}

TEST_CASE("Map runtime login places a seam save in the zone that owns it", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.currentZoneId               = 23001;
    character.position                    = { 25.000, 0.000, 25.000, 0.000 };
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 23;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "seam login packet should build");
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "seam login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "seam login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "a save inside the partner zone box should log into the partner zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->currentZoneId == 24002), "the character record should follow the owning zone");
}

TEST_CASE("Map runtime zone in complete reestablishes quest ENPCs once then latches", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "zone-in-complete reestablish login packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "zone-in-complete reestablish login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr), "zone-in-complete reestablish login should succeed");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == 1, "login arrival should fire OnZoneIn once (reestablish baseline)");
    BAHAMUT_REQUIRE(session->zoneInArrivalCount == 1, "login arrival should record exactly one CallLuaOnZoneIn dispatch");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == 0, "login alone must not run the ZoneInComplete re-establish");

    const std::size_t callsAfterLogin = luaRuntime.calls.size();

    std::optional<bahamut::protocol::SubPacket> firstAck =
        BuildZoneInCompletePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>> firstAckBytes =
        firstAck.has_value() ? MakeStream({ *firstAck }) : std::nullopt;
    BAHAMUT_REQUIRE(firstAckBytes.has_value(), "zone-in-complete first ack stream should build");

    bahamut::map::MapRuntimeResult firstAckResult =
        runtime.ProcessClientPacketStream(*firstAckBytes);
    BAHAMUT_REQUIRE(firstAckResult.Succeeded(), "zone-in-complete first ack should process");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == 2, "first zone-in-complete ack should re-fire OnZoneIn once");
    BAHAMUT_REQUIRE(session->zoneInArrivalCount == 1, "a repeated ack is not a new arrival; zoneInArrivalCount must stay flat");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == 1, "first zone-in-complete ack should run the ENPC re-establish once");
    BAHAMUT_REQUIRE(luaRuntime.calls.size() == callsAfterLogin + 2, "first zone-in-complete ack should record one OnZoneIn and one OnZoneInComplete call");
    BAHAMUT_REQUIRE((luaRuntime.calls[callsAfterLogin].hook == bahamut::map::MapLuaHookKind::OnZoneIn), "the reestablish call should be an OnZoneIn hook");
    BAHAMUT_REQUIRE((luaRuntime.calls[callsAfterLogin].zoneId == 23001), "the reestablish call should target the session's current zone");
    BAHAMUT_REQUIRE((luaRuntime.calls.back().hook == bahamut::map::MapLuaHookKind::OnZoneInComplete), "the arrival should end with the OnZoneInComplete player hook");

    std::optional<bahamut::protocol::SubPacket> secondAck =
        BuildZoneInCompletePacket(0x100, 2);
    std::optional<std::vector<std::uint8_t>> secondAckBytes =
        secondAck.has_value() ? MakeStream({ *secondAck }) : std::nullopt;
    BAHAMUT_REQUIRE(secondAckBytes.has_value(), "zone-in-complete second ack stream should build");

    bahamut::map::MapRuntimeResult secondAckResult =
        runtime.ProcessClientPacketStream(*secondAckBytes);
    BAHAMUT_REQUIRE(secondAckResult.Succeeded(), "zone-in-complete second ack should process");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == 2, "repeated zone-in-complete ack must not re-fire OnZoneIn again");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == 1, "repeated zone-in-complete ack must not re-run the ENPC re-establish");
    BAHAMUT_REQUIRE(luaRuntime.calls.size() == callsAfterLogin + 2, "repeated zone-in-complete ack must not record another arrival hook call");
}

TEST_CASE("Loading stage reports do not complete an arrival", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto login = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    const auto loginBytes = MakeStream({ *login });
    REQUIRE(loginBytes.has_value());
    REQUIRE(RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }), *loginBytes).Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    session->returnRevivePending = true;
    const auto callsAfterLogin   = luaRuntime.calls.size();

    const auto report = [&](const std::uint32_t value)
    {
        const auto packet = BuildZoneInCompletePacket(0x100, 1, value);
        REQUIRE(packet.has_value());
        const auto bytes = MakeStream({ *packet });
        REQUIRE(bytes.has_value());
        return runtime.ProcessClientPacketStream(*bytes);
    };
    for (const std::uint32_t stage : { 0x100U, 0x102U, 0x10FU, 0x300U, 0x30FU, 0x4FEU, 0x4FFU })
    {
        const auto result = report(stage);
        REQUIRE(result.Succeeded());
        CHECK(result.clientSends.empty());
        CHECK_FALSE(session->zoneInComplete);
        CHECK(session->zoneInCompleteAtMillis == 0);
        CHECK(session->returnReviveAtMs == 0);
        CHECK(luaRuntime.calls.size() == callsAfterLogin);
    }

    REQUIRE(report(0xFFFFFFFFU).Succeeded());
    CHECK(session->zoneInComplete);
    CHECK(session->returnReviveAtMs != 0);
    CHECK(luaRuntime.calls.size() == callsAfterLogin + 2);
    REQUIRE(report(0xFFFFFFFFU).Succeeded());
    CHECK(luaRuntime.calls.size() == callsAfterLogin + 2);
}

TEST_CASE("Map runtime zone in complete reestablish skips inside a content instance", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "zone-in-complete content-instance guard login packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "zone-in-complete content-instance guard login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr && session->character.has_value()), "zone-in-complete content-instance guard login should succeed");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == 1, "login arrival should fire OnZoneIn once (guard baseline)");

    session->character->currentPrivateArea     = "SimpleContent30010";
    session->character->currentPrivateAreaType = 1;
    session->currentContentGroupId             = 0x123;
    const std::size_t callsBeforeAck           = luaRuntime.calls.size();
    const std::size_t refreshCallsBeforeAck    = luaRuntime.refreshQuestEnpcsCalls;

    std::optional<bahamut::protocol::SubPacket> ack = BuildZoneInCompletePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    ackBytes =
        ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
    BAHAMUT_REQUIRE(ackBytes.has_value(), "zone-in-complete content-instance guard ack stream should build");

    bahamut::map::MapRuntimeResult ackResult = runtime.ProcessClientPacketStream(*ackBytes);
    BAHAMUT_REQUIRE(ackResult.Succeeded(), "zone-in-complete content-instance guard ack should process");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == 1, "zone-in-complete inside a content instance must not re-fire OnZoneIn");
    BAHAMUT_REQUIRE(luaRuntime.calls.size() == callsBeforeAck, "zone-in-complete inside a content instance must not record a new OnZoneIn call");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == refreshCallsBeforeAck, "zone-in-complete inside a content instance must not run the ENPC re-establish");
}

TEST_CASE("Map runtime zone in complete reestablish runs in a plain private area", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 0, 110002, "{}", 0, 0 });

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "plain private-area re-establish login packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "plain private-area re-establish login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr && session->character.has_value()), "plain private-area re-establish login should succeed");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == 1, "login arrival should fire OnZoneIn once (plain-area baseline)");

    session->character->currentPrivateArea     = "PrivateAreaMasterPast";
    session->character->currentPrivateAreaType = 2;
    const std::size_t refreshCallsBeforeAck    = luaRuntime.refreshQuestEnpcsCalls;

    std::optional<bahamut::protocol::SubPacket> ack = BuildZoneInCompletePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    ackBytes =
        ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
    BAHAMUT_REQUIRE(ackBytes.has_value(), "plain private-area re-establish ack stream should build");

    bahamut::map::MapRuntimeResult ackResult = runtime.ProcessClientPacketStream(*ackBytes);
    BAHAMUT_REQUIRE(ackResult.Succeeded(), "plain private-area re-establish ack should process");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == 2, "zone-in-complete in a plain private area must re-fire OnZoneIn to land quest icons");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == refreshCallsBeforeAck + 1, "zone-in-complete in a plain private area must run the ENPC re-establish -- "
                                                                                    "the core PA-landing scenario this fix unblocks");
}

TEST_CASE("Map runtime private area landing defers quest overlay to zone in complete", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t    kSisipuClassId  = 1000155;
    constexpr std::uint32_t    kQuestId        = 110002;
    constexpr std::string_view kSisipuUniqueId = "Man0l1_Fsh_Sisipu";

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(230));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 230 });

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kSisipuClassId;
    entry.uniqueId     = std::string(kSisipuUniqueId);
    entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
    entry.conditions.emoteEventConditions.push_back({ 4, 0, 0, "emoteDefault" });
    registry.Register(std::move(entry));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.questEnpcs = std::move(registry);

    const std::uint32_t sisipuActorId = bahamut::map::MakeNpcActorId(230, 1);
    luaRuntime.onRefreshQuestEnpcs =
        [sisipuActorId](bahamut::map::MapSession& session)
    {
        std::optional<bahamut::protocol::SubPacket> graphic =
            bahamut::protocol::map::BuildSetActorQuestGraphicPacket(
                sisipuActorId, bahamut::protocol::map::kSetActorQuestGraphicQuest);
        if (graphic.has_value())
        {
            session.pendingClientSends.push_back(std::move(*graphic));
        }
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> spawnTemplates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    bahamut::map::ScriptActorSpawnDefinition sisipuActor = spawnTemplates[0];
    sisipuActor.actorId                                  = sisipuActorId;
    sisipuActor.actorClassId                             = kSisipuClassId;
    sisipuActor.uniqueId                                 = std::string(kSisipuUniqueId);
    sisipuActor.zoneId                                   = 230;
    sisipuActor.privateAreaName                          = "PrivateAreaMasterPast";
    sisipuActor.privateAreaLevel                         = 5;
    sisipuActor.eventConditions                          = std::nullopt;
    runtime.SetForcedInstanceActorSpawn({ sisipuActor });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "PA-landing login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr && session->character.has_value()), "PA-landing login should succeed");

    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    (void)quest.state.AddEnpc(
        bahamut::map::QuestEnpc{ kSisipuClassId, 1, true, true, true, false });
    session->activeQuests.emplace(kQuestId, std::move(quest));

    bahamut::map::MapRuntimeResult warpResult;
    BAHAMUT_REQUIRE(runtime.Movement().ChangePlayerZone(warpResult, 0x100, 230, bahamut::map::CharacterPosition{}, 3, std::string("PrivateAreaMasterPast"), 5), "PA-landing warp should succeed");
    BAHAMUT_REQUIRE(warpResult.error == bahamut::map::MapRuntimeError::None, "PA-landing warp result should carry no error");

    BAHAMUT_REQUIRE(ContainsAddActorFromSource(warpResult.zoneInClientSends, sisipuActorId), "the PA landing burst should spawn Sisipu");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(warpResult.zoneInClientSends, bahamut::protocol::MapServerOpcode::SetEventStatus, sisipuActorId), "the PA landing burst must carry only Sisipu's class-default conditions -- "
                                                                                                                                                "her fixture declares none, so the burst carries no enable");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(warpResult.zoneInClientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic, sisipuActorId), "the zone-in burst carries no quest graphic; it rides the ZoneInComplete re-establish");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(warpResult.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic, sisipuActorId), "the graphic must not already be present before the ZoneInComplete ack");

    std::optional<bahamut::protocol::SubPacket> ack = BuildZoneInCompletePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    ackBytes =
        ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
    BAHAMUT_REQUIRE(ackBytes.has_value(), "PA-landing ack stream should build");

    bahamut::map::MapRuntimeResult firstAckResult = runtime.ProcessClientPacketStream(*ackBytes);
    BAHAMUT_REQUIRE(firstAckResult.Succeeded(), "PA-landing first ack should process");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(firstAckResult.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic, sisipuActorId), "the ZoneInComplete re-establish must land Sisipu's quest icon -- "
                                                                                                                                                   "the still-loading client drops icon packets sent inside the burst itself");

    std::optional<bahamut::protocol::SubPacket> secondAck = BuildZoneInCompletePacket(0x100, 2);
    std::optional<std::vector<std::uint8_t>>    secondAckBytes =
        secondAck.has_value() ? MakeStream({ *secondAck }) : std::nullopt;
    BAHAMUT_REQUIRE(secondAckBytes.has_value(), "PA-landing repeat ack stream should build");

    bahamut::map::MapRuntimeResult secondAckResult = runtime.ProcessClientPacketStream(*secondAckBytes);
    BAHAMUT_REQUIRE(secondAckResult.Succeeded(), "PA-landing repeat ack should process");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(secondAckResult.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic, sisipuActorId), "a repeated ack for the same arrival must not re-broadcast the icon");
}

TEST_CASE("Map runtime private area zone in carries no inline quest overlay", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t    kTriggerClassId  = 1090144;
    constexpr std::uint32_t    kQuestId         = 110012;
    constexpr std::string_view kTriggerUniqueId = "Man2u0_Phrontistery_Return";

    const std::uint32_t triggerActorId = bahamut::map::MakeNpcActorId(230, 2);

    const auto runWarp =
        [&](bool                                       attachEnpcRegistry,
            std::vector<bahamut::protocol::SubPacket>& zoneInSends,
            std::size_t&                               refreshCallsForAck,
            bool&                                      succeeded)
    {
        bahamut::test::TestChar characterFixture =
            bahamut::test::TestChar::Create(MakeCharacter(230));
        bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 230 });

        FakeMapLuaRuntime luaRuntime;
        if (attachEnpcRegistry)
        {
            bahamut::map::QuestEnpcRegistry      registry;
            bahamut::map::QuestEnpcRegistryEntry entry;
            entry.actorClassId = kTriggerClassId;
            entry.uniqueId     = std::string(kTriggerUniqueId);
            entry.conditions.pushWithCircleEventConditions.push_back(
                { "pushDefault", 3.0F, false, true, false });
            registry.Register(std::move(entry));
            luaRuntime.questEnpcs = std::move(registry);
        }

        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

        const std::vector<bahamut::map::ScriptActorSpawnDefinition> spawnTemplates =
            bahamut::test::ProductionActorSpawnDefinitions(166);
        if (spawnTemplates.empty())
        {
            succeeded = false;
            return;
        }

        bahamut::map::ScriptActorSpawnDefinition trigger = spawnTemplates[0];
        trigger.actorId                                  = triggerActorId;
        trigger.actorClassId                             = kTriggerClassId;
        trigger.uniqueId                                 = std::string(kTriggerUniqueId);
        trigger.zoneId                                   = 230;
        trigger.privateAreaName                          = "PrivateAreaMasterPast";
        trigger.privateAreaLevel                         = 8;
        bahamut::map::ActorEventConditions triggerConditions;
        triggerConditions.pushWithCircleEventConditions.push_back(
            { "pushDefault", 3.0F, false, true, false });
        trigger.eventConditions = triggerConditions;
        runtime.SetForcedInstanceActorSpawn({ trigger });

        std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    loginBytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        if (!loginBytes.has_value())
        {
            succeeded = false;
            return;
        }

        bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *loginBytes);
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        if (!loginResult.Succeeded() || session == nullptr || !session->character.has_value())
        {
            succeeded = false;
            return;
        }

        // Re-entry shape: the quest state already holds the area's ENpc before the zone-in
        // burst is built, which is the case that can carry an inline overlay.
        bahamut::map::Quest quest;
        quest.questId = kQuestId;
        quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
        (void)quest.state.AddEnpc(
            bahamut::map::QuestEnpc{ kTriggerClassId, 3, true, false, false, true });
        session->activeQuests.emplace(kQuestId, std::move(quest));

        bahamut::map::MapRuntimeResult warpResult;
        if (!runtime.Movement().ChangePlayerZone(
                warpResult,
                0x100,
                230,
                bahamut::map::CharacterPosition{},
                3,
                std::string("PrivateAreaMasterPast"),
                8) ||
            warpResult.error != bahamut::map::MapRuntimeError::None)
        {
            succeeded = false;
            return;
        }

        zoneInSends = warpResult.zoneInClientSends;

        const std::size_t refreshCallsBeforeAck = luaRuntime.refreshQuestEnpcsCalls;

        std::optional<bahamut::protocol::SubPacket> ack = BuildZoneInCompletePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    ackBytes =
            ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
        if (!ackBytes.has_value())
        {
            succeeded = false;
            return;
        }

        bahamut::map::MapRuntimeResult ackResult = runtime.ProcessClientPacketStream(*ackBytes);
        refreshCallsForAck                       = luaRuntime.refreshQuestEnpcsCalls - refreshCallsBeforeAck;
        succeeded                                = ackResult.Succeeded() &&
                                                   ContainsAddActorFromSource(zoneInSends, triggerActorId);
    };

    std::vector<bahamut::protocol::SubPacket> withRegistrySends;
    std::vector<bahamut::protocol::SubPacket> withoutRegistrySends;
    std::size_t                               withRegistryRefreshCalls    = 0;
    std::size_t                               withoutRegistryRefreshCalls = 0;
    bool                                      withRegistryOk              = false;
    bool                                      withoutRegistryOk           = false;
    runWarp(true, withRegistrySends, withRegistryRefreshCalls, withRegistryOk);
    runWarp(false, withoutRegistrySends, withoutRegistryRefreshCalls, withoutRegistryOk);

    const auto samePacket =
        [](const bahamut::protocol::SubPacket& left, const bahamut::protocol::SubPacket& right)
    {
        return left.GameOpcode() == right.GameOpcode() &&
               left.header.sourceId == right.header.sourceId && left.payload == right.payload;
    };

    bool burstsMatch = withRegistrySends.size() == withoutRegistrySends.size();
    for (std::size_t index = 0; burstsMatch && index < withRegistrySends.size(); ++index)
    {
        burstsMatch = samePacket(withRegistrySends[index], withoutRegistrySends[index]);
    }

    BAHAMUT_REQUIRE((withRegistryOk && withoutRegistryOk), "the private-area re-entry fixture should spawn the trigger in both runs");
    BAHAMUT_REQUIRE(burstsMatch, "the zone-in burst must be identical with and without the quest ENpc catalog -- "
                                 "an overlay interleaved with the spawn blocks was the one difference between an acknowledged zone-in and a hung one");
    BAHAMUT_REQUIRE(CountOpcode(withRegistrySends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 0, "the zone-in burst must carry no quest graphic");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(withRegistrySends, bahamut::protocol::MapServerOpcode::SetEventStatus, triggerActorId), "the burst still carries the trigger's class-default condition status, so the "
                                                                                                                                     "identity above is not an empty comparison");
    BAHAMUT_REQUIRE((withRegistryRefreshCalls == 1 && withoutRegistryRefreshCalls == 1), "the ZoneInComplete ack must run the ENPC re-establish that lands the enables "
                                                                                         "and the graphic");
}

// A private area the player has already visited must arrive the same way it did
// the first time: the spawn blocks ship as one uninterrupted run, with quest
// enables and graphics deferred to the ZoneInComplete re-establish.
TEST_CASE("Map runtime private area reentry zone in matches first entry", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t    kZoneId            = 230;
    constexpr std::uint32_t    kPrivateAreaLevel  = 8;
    constexpr std::uint32_t    kTriggerClassId    = 1090144;
    constexpr std::uint32_t    kCompanionClassId  = 1090145;
    constexpr std::uint32_t    kQuestId           = 110012;
    constexpr std::string_view kTriggerUniqueId   = "Man2u0_Phrontistery_Return";
    constexpr std::string_view kCompanionUniqueId = "Man2u0_Phrontistery_Bystander";
    const std::string          kPrivateAreaName   = "PrivateAreaMasterPast";

    const std::uint32_t triggerActorId   = bahamut::map::MakeNpcActorId(kZoneId, 2);
    const std::uint32_t companionActorId = bahamut::map::MakeNpcActorId(kZoneId, 3);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kZoneId));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ kZoneId });

    // The zone-in spawn builds an inline overlay only from this catalog, so it has
    // to be attached for the assertions below to be able to observe one.
    FakeMapLuaRuntime                    luaRuntime;
    bahamut::map::QuestEnpcRegistry      enpcRegistry;
    bahamut::map::QuestEnpcRegistryEntry enpcEntry;
    enpcEntry.actorClassId = kTriggerClassId;
    enpcEntry.uniqueId     = std::string(kTriggerUniqueId);
    enpcEntry.conditions.pushWithCircleEventConditions.push_back(
        { "pushDefault", 3.0F, false, true, false });
    enpcRegistry.Register(std::move(enpcEntry));
    luaRuntime.questEnpcs = std::move(enpcRegistry);

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> spawnTemplates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    BAHAMUT_REQUIRE(!spawnTemplates.empty(), "the re-entry fixture needs a spawn template");

    // Neither row declares class defaults: a class-default status packet trails
    // its own actor's instantiate, so with a row behind it the scan below could
    // not tell one from an overlay by position.
    bahamut::map::ScriptActorSpawnDefinition trigger = spawnTemplates[0];
    trigger.actorId                                  = triggerActorId;
    trigger.actorClassId                             = kTriggerClassId;
    trigger.uniqueId                                 = std::string(kTriggerUniqueId);
    trigger.zoneId                                   = kZoneId;
    trigger.privateAreaName                          = kPrivateAreaName;
    trigger.privateAreaLevel                         = kPrivateAreaLevel;
    trigger.eventConditions                          = bahamut::map::ActorEventConditions{};

    // A second row behind the trigger: an overlay built for the trigger lands
    // between the two actors' spawn blocks, which is the interleave under test.
    bahamut::map::ScriptActorSpawnDefinition companion = trigger;
    companion.actorId                                  = companionActorId;
    companion.actorClassId                             = kCompanionClassId;
    companion.uniqueId                                 = std::string(kCompanionUniqueId);

    runtime.SetForcedInstanceActorSpawn({ trigger, companion });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "private-area re-entry login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "private-area re-entry login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "private-area re-entry login should leave a session with a character");

    // The quest owns the area's ENpc before the first warp, so both bursts are
    // built from the state an inline overlay would be drawn from.
    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    (void)quest.state.AddEnpc(
        bahamut::map::QuestEnpc{ kTriggerClassId, 3, true, false, false, true });
    session->activeQuests.emplace(kQuestId, std::move(quest));

    std::uint32_t ackTimestamp       = 0;
    const auto    acknowledgeArrival = [&]()
    {
        ++ackTimestamp;
        std::optional<bahamut::protocol::SubPacket> ack =
            BuildZoneInCompletePacket(0x100, ackTimestamp);
        std::optional<std::vector<std::uint8_t>> ackBytes =
            ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
        if (!ackBytes.has_value())
        {
            return false;
        }

        return runtime.ProcessClientPacketStream(*ackBytes).Succeeded();
    };

    const auto warp =
        [&](const std::optional<std::string>&          privateArea,
            std::uint32_t                              privateAreaLevel,
            std::vector<bahamut::protocol::SubPacket>& zoneInSends)
    {
        bahamut::map::MapRuntimeResult warpResult;
        if (!runtime.Movement().ChangePlayerZone(
                warpResult,
                0x100,
                kZoneId,
                bahamut::map::CharacterPosition{},
                3,
                privateArea,
                privateAreaLevel) ||
            warpResult.error != bahamut::map::MapRuntimeError::None)
        {
            return false;
        }

        zoneInSends = warpResult.zoneInClientSends;
        return acknowledgeArrival();
    };

    std::vector<bahamut::protocol::SubPacket> firstEntrySends;
    std::vector<bahamut::protocol::SubPacket> publicSends;
    std::vector<bahamut::protocol::SubPacket> reentrySends;
    BAHAMUT_REQUIRE(warp(kPrivateAreaName, kPrivateAreaLevel, firstEntrySends), "the first private-area entry should warp and acknowledge");
    BAHAMUT_REQUIRE(warp(std::nullopt, 0, publicSends), "leaving to the public zone should warp and acknowledge");
    BAHAMUT_REQUIRE(warp(kPrivateAreaName, kPrivateAreaLevel, reentrySends), "the private-area re-entry should warp and acknowledge");

    BAHAMUT_REQUIRE((ContainsAddActorFromSource(firstEntrySends, triggerActorId) && ContainsAddActorFromSource(reentrySends, triggerActorId) && ContainsAddActorFromSource(firstEntrySends, companionActorId) && ContainsAddActorFromSource(reentrySends, companionActorId)), "both private-area bursts should spawn the trigger and the actor behind it, "
                                                                                                                                                                                                                                                                              "so the comparison below is not an empty one");

    bool sameShape = firstEntrySends.size() == reentrySends.size();
    for (std::size_t index = 0; sameShape && index < firstEntrySends.size(); ++index)
    {
        sameShape = firstEntrySends[index].GameOpcode() == reentrySends[index].GameOpcode() &&
                    firstEntrySends[index].header.sourceId == reentrySends[index].header.sourceId;
    }

    // An empty scan and a clean one are different results: no spawn block at all
    // would otherwise read as an absent overlay.
    enum class OverlayScan
    {
        Clean,
        Overlay,
        NoInstantiate
    };

    const auto scanSpawnBlocks = [](std::span<const bahamut::protocol::SubPacket> packets)
    {
        std::optional<std::size_t> lastInstantiate;
        for (std::size_t index = 0; index < packets.size(); ++index)
        {
            if (HasOpcode(packets[index], bahamut::protocol::MapServerOpcode::ActorInstantiate))
            {
                lastInstantiate = index;
            }
        }

        if (!lastInstantiate.has_value())
        {
            return OverlayScan::NoInstantiate;
        }

        for (std::size_t index = 0; index < *lastInstantiate; ++index)
        {
            if (HasOpcode(packets[index], bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) ||
                HasOpcode(packets[index], bahamut::protocol::MapServerOpcode::SetEventStatus))
            {
                return OverlayScan::Overlay;
            }
        }

        return OverlayScan::Clean;
    };

    const OverlayScan firstEntryScan = scanSpawnBlocks(firstEntrySends);
    const OverlayScan reentryScan    = scanSpawnBlocks(reentrySends);

    BAHAMUT_REQUIRE(sameShape, "a private-area re-entry burst must carry the same opcodes from the same "
                               "actors as the first entry");
    BAHAMUT_REQUIRE((firstEntryScan != OverlayScan::NoInstantiate && reentryScan != OverlayScan::NoInstantiate), "both bursts must instantiate actors, or the overlay scan has nothing to "
                                                                                                                 "scan");
    BAHAMUT_REQUIRE(firstEntryScan == OverlayScan::Clean, "the first-entry burst must keep quest graphics and event status out of the "
                                                          "spawn blocks");
    BAHAMUT_REQUIRE(reentryScan == OverlayScan::Clean, "the re-entry burst must keep quest graphics and event status out of the "
                                                       "spawn blocks");
}

// A return to the zone the client left last is not the same arrival as the
// first entry: the client still holds that geometry, so the public leave hop and
// the private-area re-entry both wipe and reload where the first entry streamed
// into a fresh load. The spawn burst itself stays identical between the two
// private-area entries.
TEST_CASE("Map runtime cross zone reentry reloads resident geometry", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t    kHomeZoneId        = 230;
    constexpr std::uint32_t    kAreaZoneId        = 24002;
    constexpr std::uint32_t    kPrivateAreaLevel  = 8;
    constexpr std::uint32_t    kTriggerClassId    = 1090144;
    constexpr std::uint32_t    kCompanionClassId  = 1090145;
    constexpr std::uint32_t    kQuestId           = 110012;
    constexpr std::string_view kTriggerUniqueId   = "Man2u0_Phrontistery_Return";
    constexpr std::string_view kCompanionUniqueId = "Man2u0_Phrontistery_Bystander";
    const std::string          kPrivateAreaName   = "PrivateAreaMasterPast";

    const std::uint32_t triggerActorId   = bahamut::map::MakeNpcActorId(kAreaZoneId, 2);
    const std::uint32_t companionActorId = bahamut::map::MakeNpcActorId(kAreaZoneId, 3);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kHomeZoneId));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ kHomeZoneId, kAreaZoneId });

    // The zone-in spawn builds an inline overlay only from this catalog, so it
    // has to be attached for the scan below to be able to observe one.
    FakeMapLuaRuntime                    luaRuntime;
    bahamut::map::QuestEnpcRegistry      enpcRegistry;
    bahamut::map::QuestEnpcRegistryEntry enpcEntry;
    enpcEntry.actorClassId = kTriggerClassId;
    enpcEntry.uniqueId     = std::string(kTriggerUniqueId);
    enpcEntry.conditions.pushWithCircleEventConditions.push_back(
        { "pushDefault", 3.0F, false, true, false });
    enpcRegistry.Register(std::move(enpcEntry));
    luaRuntime.questEnpcs = std::move(enpcRegistry);

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> spawnTemplates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    BAHAMUT_REQUIRE(!spawnTemplates.empty(), "the round-trip fixture needs a spawn template");

    bahamut::map::ScriptActorSpawnDefinition trigger = spawnTemplates[0];
    trigger.actorId                                  = triggerActorId;
    trigger.actorClassId                             = kTriggerClassId;
    trigger.uniqueId                                 = std::string(kTriggerUniqueId);
    trigger.zoneId                                   = kAreaZoneId;
    trigger.privateAreaName                          = kPrivateAreaName;
    trigger.privateAreaLevel                         = kPrivateAreaLevel;
    trigger.eventConditions                          = bahamut::map::ActorEventConditions{};

    bahamut::map::ScriptActorSpawnDefinition companion = trigger;
    companion.actorId                                  = companionActorId;
    companion.actorClassId                             = kCompanionClassId;
    companion.uniqueId                                 = std::string(kCompanionUniqueId);

    runtime.SetForcedInstanceActorSpawn({ trigger, companion });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "cross-zone round-trip login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "cross-zone round-trip login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "cross-zone round-trip login should leave a session with a character");

    const std::uint32_t previousZoneAfterLogin = session->previousZoneId;

    // The quest owns the area's ENpc before the first warp, so every burst is
    // built from the state an inline overlay would be drawn from.
    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    (void)quest.state.AddEnpc(
        bahamut::map::QuestEnpc{ kTriggerClassId, 3, true, false, false, true });
    session->activeQuests.emplace(kQuestId, std::move(quest));

    std::uint32_t ackTimestamp       = 0;
    const auto    acknowledgeArrival = [&]()
    {
        ++ackTimestamp;
        std::optional<bahamut::protocol::SubPacket> ack =
            BuildZoneInCompletePacket(0x100, ackTimestamp);
        std::optional<std::vector<std::uint8_t>> ackBytes =
            ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
        if (!ackBytes.has_value())
        {
            return false;
        }

        return runtime.ProcessClientPacketStream(*ackBytes).Succeeded();
    };

    const auto warp =
        [&](std::uint32_t                              zoneId,
            const std::optional<std::string>&          privateArea,
            std::uint32_t                              privateAreaLevel,
            std::vector<bahamut::protocol::SubPacket>& zoneInSends)
    {
        bahamut::map::MapRuntimeResult warpResult;
        if (!runtime.Movement().ChangePlayerZone(
                warpResult,
                0x100,
                zoneId,
                bahamut::map::CharacterPosition{},
                3,
                privateArea,
                privateAreaLevel) ||
            warpResult.error != bahamut::map::MapRuntimeError::None)
        {
            return false;
        }

        zoneInSends = warpResult.zoneInClientSends;
        return acknowledgeArrival();
    };

    std::vector<bahamut::protocol::SubPacket> firstEntrySends;
    std::vector<bahamut::protocol::SubPacket> publicSends;
    std::vector<bahamut::protocol::SubPacket> reentrySends;
    BAHAMUT_REQUIRE(warp(kAreaZoneId, kPrivateAreaName, kPrivateAreaLevel, firstEntrySends), "the first cross-zone entry should warp and acknowledge");

    const std::uint32_t previousZoneAfterFirstEntry = session->previousZoneId;

    BAHAMUT_REQUIRE(warp(kHomeZoneId, std::nullopt, 0, publicSends), "leaving back to the home zone should warp and acknowledge");

    const std::uint32_t previousZoneAfterLeaving = session->previousZoneId;

    BAHAMUT_REQUIRE(warp(kAreaZoneId, kPrivateAreaName, kPrivateAreaLevel, reentrySends), "the cross-zone re-entry should warp and acknowledge");

    const std::uint32_t previousZoneAfterReentry = session->previousZoneId;

    const auto lastIndexOf =
        [](std::span<const bahamut::protocol::SubPacket> packets,
           bahamut::protocol::MapServerOpcode            opcode) -> std::optional<std::size_t>
    {
        std::optional<std::size_t> found;
        for (std::size_t index = 0; index < packets.size(); ++index)
        {
            if (HasOpcode(packets[index], opcode))
            {
                found = index;
            }
        }

        return found;
    };

    const std::optional<std::size_t> firstEntryAddActor =
        FindOpcodeIndex(firstEntrySends, bahamut::protocol::MapServerOpcode::AddActor);
    const std::optional<std::size_t> reentryAddActor =
        FindOpcodeIndex(reentrySends, bahamut::protocol::MapServerOpcode::AddActor);
    const std::optional<std::size_t> firstEntryInstantiate =
        lastIndexOf(firstEntrySends, bahamut::protocol::MapServerOpcode::ActorInstantiate);
    const std::optional<std::size_t> reentryInstantiate =
        lastIndexOf(reentrySends, bahamut::protocol::MapServerOpcode::ActorInstantiate);
    BAHAMUT_REQUIRE((firstEntryAddActor.has_value() && reentryAddActor.has_value() && firstEntryInstantiate.has_value() && reentryInstantiate.has_value()), "both cross-zone bursts must spawn and instantiate actors, or the comparisons "
                                                                                                                                                            "below scan nothing");
    BAHAMUT_REQUIRE((ContainsAddActorFromSource(firstEntrySends, triggerActorId) && ContainsAddActorFromSource(reentrySends, triggerActorId) && ContainsAddActorFromSource(firstEntrySends, companionActorId) && ContainsAddActorFromSource(reentrySends, companionActorId)), "both cross-zone bursts should spawn the area's actors");

    const std::optional<std::size_t> firstEntryWipe =
        FindOpcodeIndex(firstEntrySends, bahamut::protocol::MapServerOpcode::DeleteAllActors);
    const std::optional<std::size_t> reentryWipe =
        FindOpcodeIndex(reentrySends, bahamut::protocol::MapServerOpcode::DeleteAllActors);
    const std::optional<std::size_t> firstEntryZoneChange =
        FindOpcodeIndex(firstEntrySends, bahamut::protocol::MapServerOpcode::Unknown0xE2);
    const std::optional<std::size_t> reentryZoneChange =
        FindOpcodeIndex(reentrySends, bahamut::protocol::MapServerOpcode::Unknown0xE2);
    const std::optional<std::size_t> publicZoneChange =
        FindOpcodeIndex(publicSends, bahamut::protocol::MapServerOpcode::Unknown0xE2);
    const std::optional<std::size_t> publicAddActor =
        FindOpcodeIndex(publicSends, bahamut::protocol::MapServerOpcode::AddActor);
    const std::optional<std::size_t> publicWipe =
        FindOpcodeIndex(publicSends, bahamut::protocol::MapServerOpcode::DeleteAllActors);
    BAHAMUT_REQUIRE((firstEntryZoneChange.has_value() && reentryZoneChange.has_value() && publicZoneChange.has_value() && publicAddActor.has_value()), "all three cross-zone bursts should carry the _0xE2 zone-change state and spawn");

    const std::uint8_t firstEntryZoneChangeState =
        ReadUInt8At(firstEntrySends[*firstEntryZoneChange].payload, 0);
    const std::uint8_t reentryZoneChangeState =
        ReadUInt8At(reentrySends[*reentryZoneChange].payload, 0);
    const std::uint8_t publicZoneChangeState =
        ReadUInt8At(publicSends[*publicZoneChange].payload, 0);

    // The instance notice is text 34108 at payload offset 4, after the text owner.
    constexpr std::uint16_t kInstanceEntryTextId = 34108;
    const auto              instanceNoticeCount =
        [](std::span<const bahamut::protocol::SubPacket> packets)
    {
        std::size_t count = 0;
        for (const bahamut::protocol::SubPacket& packet : packets)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1) &&
                ReadUInt16At(packet.payload, 4) == kInstanceEntryTextId)
            {
                ++count;
            }
        }

        return count;
    };

    // The spawn run itself is the part that must not change between arrivals. The
    // instance notice is not part of it: a resident-geometry arrival ships it
    // inline where a plain one routes it through the keep-list mass delete, so it is
    // dropped here and counted on its own below.
    const auto spawnBurst =
        [](std::span<const bahamut::protocol::SubPacket> packets, std::size_t begin, std::size_t end)
    {
        std::vector<std::pair<std::uint16_t, std::uint32_t>> burst;
        for (std::size_t index = begin; index <= end && index < packets.size(); ++index)
        {
            if (HasOpcode(packets[index], bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1))
            {
                continue;
            }

            burst.emplace_back(
                packets[index].GameOpcode().value_or(0),
                packets[index].header.sourceId);
        }

        return burst;
    };

    const bool sameSpawnBurst =
        spawnBurst(firstEntrySends, *firstEntryAddActor, *firstEntryInstantiate) ==
        spawnBurst(reentrySends, *reentryAddActor, *reentryInstantiate);

    const auto overlayBeforeSpawnEnd =
        [](std::span<const bahamut::protocol::SubPacket> packets, std::size_t lastInstantiate)
    {
        for (std::size_t index = 0; index < lastInstantiate; ++index)
        {
            if (HasOpcode(packets[index], bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) ||
                HasOpcode(packets[index], bahamut::protocol::MapServerOpcode::SetEventStatus))
            {
                return true;
            }
        }

        return false;
    };

    BAHAMUT_REQUIRE(previousZoneAfterLogin == 0, "a session that has not moved yet should hold no previous zone");
    BAHAMUT_REQUIRE(previousZoneAfterFirstEntry == kHomeZoneId, "the first entry should record the home zone as the previous one");
    BAHAMUT_REQUIRE(previousZoneAfterLeaving == kAreaZoneId, "leaving should record the area zone as the previous one");
    BAHAMUT_REQUIRE(previousZoneAfterReentry == kHomeZoneId, "the re-entry should record the home zone as the previous one");
    BAHAMUT_REQUIRE((!firstEntryWipe.has_value() || *firstEntryWipe > *firstEntryAddActor), "a first cross-zone entry must not wipe the client before the spawn burst: "
                                                                                            "the destination is a fresh map-resource load");
    BAHAMUT_REQUIRE(firstEntryZoneChangeState == 0x2, "a first cross-zone entry should carry the plain zone-change state");
    BAHAMUT_REQUIRE(CountOpcode(firstEntrySends, bahamut::protocol::MapServerOpcode::MassDeleteActorStart) == 1, "a first cross-zone entry should close with the keep-list mass delete");
    BAHAMUT_REQUIRE((publicWipe.has_value() && *publicWipe < *publicZoneChange && *publicWipe < *publicAddActor), "a public return to the zone just left must wipe upfront, before the "
                                                                                                                  "_0xE2 and the spawn burst");
    BAHAMUT_REQUIRE(publicZoneChangeState == 0x10, "a public return to the zone just left should carry the reload "
                                                   "zone-change state");
    BAHAMUT_REQUIRE((CountOpcode(publicSends, bahamut::protocol::MapServerOpcode::MassDeleteActorStart) == 0 && CountOpcode(publicSends, bahamut::protocol::MapServerOpcode::MassDeleteActorX11) == 0), "a public return to the zone just left should not mass delete a keep list");
    BAHAMUT_REQUIRE(instanceNoticeCount(publicSends) == 0, "a public return to the zone just left should ship no instance notice");
    BAHAMUT_REQUIRE((reentryWipe.has_value() && *reentryWipe < *reentryZoneChange && *reentryWipe < *reentryAddActor), "a private-area re-entry into the zone the client just left must wipe "
                                                                                                                       "upfront, or the client never acknowledges the arrival");
    BAHAMUT_REQUIRE(reentryZoneChangeState == 0x10, "a private-area re-entry into the zone the client just left should carry "
                                                    "the reload zone-change state");
    BAHAMUT_REQUIRE((CountOpcode(reentrySends, bahamut::protocol::MapServerOpcode::MassDeleteActorStart) == 0 && CountOpcode(reentrySends, bahamut::protocol::MapServerOpcode::MassDeleteActorX11) == 0), "a wipe-and-reload re-entry should not also mass delete a keep list");
    BAHAMUT_REQUIRE(sameSpawnBurst, "a re-entry burst must carry the same opcodes from the same actors as the "
                                    "first entry");
    BAHAMUT_REQUIRE((instanceNoticeCount(firstEntrySends) == 1 && instanceNoticeCount(reentrySends) == 1 && CountOpcode(firstEntrySends, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1) == 1 && CountOpcode(reentrySends, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1) == 1), "each private-area arrival should ship one instance notice, so dropping it "
                                                                                                                                                                                                                                                                                                              "from the burst comparison hides no loss");
    BAHAMUT_REQUIRE(!overlayBeforeSpawnEnd(firstEntrySends, *firstEntryInstantiate), "the first-entry burst must keep quest graphics and event status out of the "
                                                                                     "spawn blocks");
    BAHAMUT_REQUIRE(!overlayBeforeSpawnEnd(reentrySends, *reentryInstantiate), "the re-entry burst must keep quest graphics and event status out of the "
                                                                               "spawn blocks");
}

namespace
{

// The asynchronous logger is readable only after ShutdownLog flushes it, so each
// drain closes the private log, reads what it captured and opens a fresh one.
class ZoneInStallLog
{
public:
    ZoneInStallLog()
    : previousSettings_(bahamut::common::ActiveLogSettings())
    , directory_("bahamut_map_runtime_tests_zone", "ZoneInStallLog")
    {
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
        Open();
    }

    ~ZoneInStallLog()
    {
        bahamut::common::ShutdownLog();
        capture_.reset();
        bahamut::common::SetActiveLogSettings(previousSettings_);
    }

    ZoneInStallLog(const ZoneInStallLog&)            = delete;
    ZoneInStallLog& operator=(const ZoneInStallLog&) = delete;

    // Returns the stall warnings logged since the previous drain.
    [[nodiscard]] std::size_t DrainWarnings()
    {
        bahamut::common::ShutdownLog();
        const std::string text = capture_->Text();
        capture_.reset();
        Open();

        constexpr std::string_view kWarning = "zone-in never acknowledged";
        std::size_t                count    = 0;
        for (std::size_t at = text.find(kWarning); at != std::string::npos; at = text.find(kWarning, at + kWarning.size()))
        {
            ++count;
        }
        return count;
    }

private:
    void Open()
    {
        bahamut::common::InitializeLog("mapruntimezoneinstall", (directory_.Path() / "zone-in-stall.log").string());
        capture_.emplace();
    }

    bahamut::common::LogSettings                  previousSettings_;
    bahamut::tests::harness::ProcessTempDirectory directory_;
    std::optional<bahamut::test::LogCapture>      capture_;
};

} // namespace

TEST_CASE("Map runtime zone in stall warns once after thirty seconds", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t kOriginZoneId      = 23001;
    constexpr std::uint32_t kDestinationZoneId = 24002;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kOriginZoneId));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ kOriginZoneId, kDestinationZoneId });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);
    ZoneInStallLog                 stallLog;

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "zone-in stall login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "zone-in stall login should process");

    bahamut::map::MapRuntimeResult warpResult;
    BAHAMUT_REQUIRE(runtime.Movement().ChangePlayerZone(warpResult, 0x100, kDestinationZoneId, bahamut::map::CharacterPosition{}, 2, std::nullopt, 0), "zone-in stall warp should dispatch");
    BAHAMUT_REQUIRE(warpResult.error == bahamut::map::MapRuntimeError::None, "zone-in stall warp should carry no error");

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->pendingZoneIn.has_value()), "a dispatched zone-in should be recorded as pending");

    // The runtime reads wall time only from the tick, so the wait starts at the
    // first tick after the dispatch; in the server that is one tick interval.
    runtime.TickEventCoroutines(0);
    const bool stampedAtFirstTick =
        session->pendingZoneIn.has_value() && session->pendingZoneIn->hasDispatchMillis &&
        session->pendingZoneIn->dispatchedAtMillis == 0;

    runtime.TickEventCoroutines(29000);
    const std::size_t warnCountAt29Seconds = stallLog.DrainWarnings();

    runtime.TickEventCoroutines(31000);
    const std::size_t warnCountAt31Seconds = warnCountAt29Seconds + stallLog.DrainWarnings();

    runtime.TickEventCoroutines(60000);
    const std::size_t warnCountAt60Seconds = warnCountAt31Seconds + stallLog.DrainWarnings();
    const bool        latchedAfterWarning =
        session->pendingZoneIn.has_value() && session->pendingZoneIn->stallWarned;

    std::optional<bahamut::protocol::SubPacket> ack = BuildZoneInCompletePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    ackBytes =
        ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
    BAHAMUT_REQUIRE(ackBytes.has_value(), "zone-in stall ack stream should build");

    bahamut::map::MapRuntimeResult ackResult = runtime.ProcessClientPacketStream(*ackBytes);

    BAHAMUT_REQUIRE(stampedAtFirstTick, "the first tick after a dispatch should stamp the pending zone-in");
    BAHAMUT_REQUIRE(warnCountAt29Seconds == 0, "a zone-in pending for less than the warning age should emit no warning");
    BAHAMUT_REQUIRE(warnCountAt31Seconds == 1, "a zone-in pending past the warning age should emit exactly one warning");
    BAHAMUT_REQUIRE(warnCountAt60Seconds == 1, "later ticks on the same pending zone-in must not emit a second warning");
    BAHAMUT_REQUIRE(latchedAfterWarning, "the warned zone-in should keep the once-flag that guards the count");
    BAHAMUT_REQUIRE(ackResult.Succeeded(), "zone-in stall ack should process");
    BAHAMUT_REQUIRE(session->pendingZoneIn.has_value() == false, "the client's ZoneInComplete should clear the pending zone-in");
}

// A client that has not answered a zone-in keeps reporting from the zone it is
// leaving, and persisting one of those updates strands the character at the
// old zone's coordinates inside the new area.
TEST_CASE("Map runtime pending zone in ignores stale position updates", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t kZoneId           = 230;
    constexpr std::uint32_t kPrivateAreaLevel = 8;
    constexpr float         kStaleX           = -216.186F;
    constexpr float         kStaleY           = 229.591F;
    constexpr float         kStaleZ           = 301.565F;
    constexpr float         kStaleRotation    = -0.262F;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kZoneId));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ kZoneId });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    INFO("stale-position login stream should build");
    REQUIRE(loginBytes.has_value());

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    INFO("stale-position login should leave a session with a character");
    REQUIRE(loginResult.Succeeded());
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());

    std::uint32_t ackTimestamp       = 0;
    const auto    acknowledgeArrival = [&]()
    {
        ++ackTimestamp;
        std::optional<bahamut::protocol::SubPacket> ack =
            BuildZoneInCompletePacket(0x100, ackTimestamp);
        std::optional<std::vector<std::uint8_t>> ackBytes =
            ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
        return ackBytes.has_value() && runtime.ProcessClientPacketStream(*ackBytes).Succeeded();
    };

    INFO("the login arrival should be acknowledged");
    REQUIRE(acknowledgeArrival());

    const bahamut::map::CharacterPosition landing{ -250.694, 202.050, 201.440, 2.704 };
    bahamut::map::MapRuntimeResult        warpResult;
    INFO("the private-area warp should dispatch and await acknowledgement");
    REQUIRE(runtime.Movement().ChangePlayerZone(warpResult, 0x100, kZoneId, landing, 3, std::string("PrivateAreaMasterPast"), kPrivateAreaLevel));
    REQUIRE(warpResult.error == bahamut::map::MapRuntimeError::None);
    REQUIRE(session->pendingZoneIn.has_value());
    REQUIRE(session->zoneInArrivalCount == 2);
    REQUIRE_FALSE(session->zoneInComplete);
    REQUIRE_FALSE(session->updatesLocked);

    constexpr std::uint64_t kPreviousTimestamp = 7;
    constexpr std::uint16_t kPreviousMoveState = 1;
    session->positionUpdateTimestamp           = kPreviousTimestamp;
    session->moveState                         = kPreviousMoveState;
    const bahamut::map::MapPlayer* player      = runtime.Players().GetPlayer(0x100);
    REQUIRE(player != nullptr);
    const std::uint16_t playerMoveState = player->moveState;

    std::optional<bahamut::protocol::SubPacket> update =
        BuildPositionUpdatePacket(0x100, kStaleX, kStaleY, kStaleZ, kStaleRotation, 2);
    std::optional<std::vector<std::uint8_t>> updateBytes =
        update.has_value() ? MakeStream({ *update }) : std::nullopt;
    INFO("stale-position update stream should build");
    REQUIRE(updateBytes.has_value());

    for (const bool movedBefore : { false, true })
    {
        INFO("pre-ack movement must preserve all movement state; naturalRecoveryMoved=" << movedBefore);
        session->naturalRecoveryMoved                    = movedBefore;
        const bahamut::map::MapRuntimeResult staleResult = runtime.ProcessClientPacketStream(*updateBytes);
        REQUIRE(staleResult.Succeeded());
        REQUIRE(staleResult.events.size() == 1);
        REQUIRE(staleResult.events.front().action == bahamut::map::MapSessionAction::PositionUpdated);
        REQUIRE(session->character->position.x == landing.x);
        REQUIRE(session->character->position.y == landing.y);
        REQUIRE(session->character->position.z == landing.z);
        REQUIRE(session->character->position.rotation == landing.rotation);
        REQUIRE(session->positionUpdateTimestamp == kPreviousTimestamp);
        REQUIRE(session->moveState == kPreviousMoveState);
        REQUIRE(session->naturalRecoveryMoved == movedBefore);
        REQUIRE(player->position.x == landing.x);
        REQUIRE(player->position.y == landing.y);
        REQUIRE(player->position.z == landing.z);
        REQUIRE(player->position.rotation == landing.rotation);
        REQUIRE(player->moveState == playerMoveState);
    }

    INFO("the warp arrival should be acknowledged");
    REQUIRE(acknowledgeArrival());
    REQUIRE(session->zoneInComplete);
    REQUIRE_FALSE(session->pendingZoneIn.has_value());
    session->naturalRecoveryMoved = false;

    INFO("the same movement must update every field after acknowledgement");
    const bahamut::map::MapRuntimeResult appliedResult = runtime.ProcessClientPacketStream(*updateBytes);
    REQUIRE(appliedResult.Succeeded());
    REQUIRE(appliedResult.events.size() == 1);
    REQUIRE(appliedResult.events.front().action == bahamut::map::MapSessionAction::PositionUpdated);
    REQUIRE(session->character->position.x == static_cast<double>(kStaleX));
    REQUIRE(session->character->position.y == static_cast<double>(kStaleY));
    REQUIRE(session->character->position.z == static_cast<double>(kStaleZ));
    REQUIRE(session->character->position.rotation == static_cast<double>(kStaleRotation));
    REQUIRE(session->positionUpdateTimestamp == 0x1122334455667788ULL);
    REQUIRE(session->moveState == 2);
    REQUIRE(session->naturalRecoveryMoved);
    player = runtime.Players().GetPlayer(0x100);
    REQUIRE(player != nullptr);
    REQUIRE(player->position.x == static_cast<double>(kStaleX));
    REQUIRE(player->position.y == static_cast<double>(kStaleY));
    REQUIRE(player->position.z == static_cast<double>(kStaleZ));
    REQUIRE(player->position.rotation == static_cast<double>(kStaleRotation));
    REQUIRE(player->moveState == 2);
}

TEST_CASE("Map runtime applies position update", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 10.0F, 20.0F, 30.0F, 1.5F, 2);

    BAHAMUT_REQUIRE((login.has_value() && position.has_value()), "runtime position update packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *position });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime position update stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime position update stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 3, "runtime position update should keep packet events");
    BAHAMUT_REQUIRE(result.events[2].action == bahamut::map::MapSessionAction::PositionUpdated, "runtime position update should preserve packet action");
    BAHAMUT_REQUIRE((session != nullptr && !session->updatesLocked), "runtime login zone-in should unlock updates");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.x == 10.0), "runtime position update should update session x");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.y == 20.0), "runtime position update should update session y");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.z == 30.0), "runtime position update should update session z");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.rotation == 1.5), "runtime position update should update session rotation");
    BAHAMUT_REQUIRE((session != nullptr && session->moveState == 2), "runtime position update should update session move state");
    BAHAMUT_REQUIRE((player != nullptr && player->position.x == 10.0), "runtime position update should update live player x");
    BAHAMUT_REQUIRE((player != nullptr && player->position.y == 20.0), "runtime position update should update live player y");
    BAHAMUT_REQUIRE((player != nullptr && player->position.z == 30.0), "runtime position update should update live player z");
    BAHAMUT_REQUIRE((player != nullptr && player->position.rotation == 1.5), "runtime position update should update live player rotation");
    BAHAMUT_REQUIRE((player != nullptr && player->moveState == 2), "runtime position update should update live player move state");
}

TEST_CASE("Map runtime broadcasts player move to zone", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore mover =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::map::CharacterCore observer =
        bahamut::test::MakeTestCharacter(2, 0x200, "Naoki");
    bahamut::map::CharacterCore roamer =
        bahamut::test::MakeTestCharacter(2, 0x300, "Roaming");

    const float startX        = static_cast<float>(mover.position.x);
    const float startY        = static_cast<float>(mover.position.y);
    const float startZ        = static_cast<float>(mover.position.z);
    const float startRotation = static_cast<float>(mover.position.rotation);

    bahamut::test::TestChar moverFixture =
        bahamut::test::TestChar::Create(std::move(mover));
    bahamut::test::TestChar observerFixture =
        bahamut::test::TestChar::Create(std::move(observer));
    bahamut::test::TestChar roamerFixture =
        bahamut::test::TestChar::Create(std::move(roamer));

    const bahamut::map::ZoneRegistry zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime   runtime(zoneRegistry);

    constexpr std::uint32_t kMover    = 0x100;
    constexpr std::uint32_t kObserver = 0x200;
    constexpr std::uint32_t kFar      = 0x300;

    BAHAMUT_REQUIRE(EstablishPeerVisibilityPair(runtime, kMover, kObserver), "player-move test should establish the mover and observer");

    auto loginAndAck = [&runtime](std::uint32_t sessionId)
    {
        const auto login = BuildLanguageCodePacket(sessionId, 1);
        const auto loginBytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        if (!loginBytes.has_value() ||
            !RunControlThenClientStream(
                 runtime,
                 runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ sessionId, true }),
                 *loginBytes)
                 .Succeeded())
        {
            return false;
        }
        const auto ack = BuildZoneInCompletePacket(sessionId, 1);
        const auto ackBytes =
            ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
        return ackBytes.has_value() && runtime.ProcessClientPacketStream(*ackBytes).Succeeded();
    };
    BAHAMUT_REQUIRE(loginAndAck(kFar), "player-move test should establish the roaming player");

    // Park the roaming player far outside the area of interest, then flush
    // every queue so only the mover's next update is under test.
    const std::optional<bahamut::protocol::SubPacket> park =
        BuildPositionUpdatePacket(kFar, startX + 500.0F, startY, startZ, startRotation, 2);
    const std::optional<std::vector<std::uint8_t>> parkBytes =
        park.has_value() ? MakeStream({ *park }) : std::nullopt;
    BAHAMUT_REQUIRE((parkBytes.has_value() && runtime.ProcessClientPacketStream(*parkBytes).Succeeded()), "parking the roaming player should process");
    static_cast<void>(runtime.ProcessDrainPendingSends(kMover));
    static_cast<void>(runtime.ProcessDrainPendingSends(kObserver));
    static_cast<void>(runtime.ProcessDrainPendingSends(kFar));

    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(kMover, startX + 1.0F, startY, startZ, startRotation, 2);
    std::optional<std::vector<std::uint8_t>> moveBytes =
        position.has_value() ? MakeStream({ *position }) : std::nullopt;
    BAHAMUT_REQUIRE((moveBytes.has_value() && runtime.ProcessClientPacketStream(*moveBytes).Succeeded()), "position update should process");

    std::vector<bahamut::protocol::SubPacket> drainObserver = DrainViaStageBPoll(runtime, kObserver);
    std::vector<bahamut::protocol::SubPacket> drainMover    = DrainViaStageBPoll(runtime, kMover);
    std::vector<bahamut::protocol::SubPacket> drainFar      = DrainViaStageBPoll(runtime, kFar);

    const auto isMoveStampedTo =
        [](const std::vector<bahamut::protocol::SubPacket>& sends,
           std::uint32_t                                    source,
           std::uint32_t                                    target)
    {
        return sends.size() == 1 && HasOpcode(sends[0], bahamut::protocol::MapServerOpcode::MoveActorToPosition) && sends[0].header.sourceId == source && sends[0].header.targetId == target;
    };

    BAHAMUT_REQUIRE(isMoveStampedTo(drainObserver, kMover, kObserver), "the move should reach the in-range observer, sourced from the mover, stamped to it");
    BAHAMUT_REQUIRE(drainMover.empty(), "the mover must not receive its own move broadcast");
    BAHAMUT_REQUIRE(drainFar.empty(), "the move must not reach a player outside the area of interest");
}

// Capture-derived header-bundle order (retail evidence
// sets/zone-mechanic-cross-zone-travel, sub-events from_gridania_to_blackshroud
// 719, gridania_to_coerthas 435 and 3304). Music is the only member retail omits.
static bool SeamlessHeaderOrderMatches(const std::vector<bahamut::protocol::SubPacket>& clientSends)
{
    static constexpr std::array<bahamut::protocol::MapServerOpcode, 5> expectedOrder = {
        bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag,
        bahamut::protocol::MapServerOpcode::SetDalamud,
        bahamut::protocol::MapServerOpcode::SetMusic,
        bahamut::protocol::MapServerOpcode::SetWeather,
        bahamut::protocol::MapServerOpcode::SetMap
    };

    if (clientSends.size() < expectedOrder.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < expectedOrder.size(); ++index)
    {
        if (!HasOpcode(clientSends[index], expectedOrder[index]))
        {
            return false;
        }
    }

    return true;
}

// AppendSeamlessResyncBundle (map_runtime_movement.cpp) re-adds the
// crossing player inside a single 0x00CA..0x00CC rebuild bracket: command
// palette, speed, appearance, name, and Unknown0xF ship first, then the
// optional group block, then actor state/status/icon/zoning-flag, then
// the empty inventory change -- ActorInstantiate closes the bracket as the bundle's
// last packet (checked separately by callers, ahead of the keep-list
// mass delete).
static bool SeamlessResyncOrderMatches(
    const std::vector<bahamut::protocol::SubPacket>& clientSends,
    std::size_t                                      startIndex,
    bool                                             withGroupBlock = false)
{
    std::vector<bahamut::protocol::MapServerOpcode> expectedOrder = {
        bahamut::protocol::MapServerOpcode::AddActor,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::SetActorSpeed,
        bahamut::protocol::MapServerOpcode::SetActorAppearance,
        bahamut::protocol::MapServerOpcode::SetDisplayName,
        bahamut::protocol::MapServerOpcode::Unknown0xF
    };
    if (withGroupBlock)
    {
        expectedOrder.push_back(bahamut::protocol::MapServerOpcode::GroupHeader);
        expectedOrder.push_back(bahamut::protocol::MapServerOpcode::GroupMembersBegin);
        expectedOrder.push_back(bahamut::protocol::MapServerOpcode::GroupMembersX08);
        expectedOrder.push_back(bahamut::protocol::MapServerOpcode::GroupMembersEnd);
    }
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::SetActorState);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::SetActorSubStat);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::SetActorStatusAll);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::SetActorIcon);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::InventoryBeginChange);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::InventorySetBegin);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::InventorySetEnd);
    expectedOrder.push_back(bahamut::protocol::MapServerOpcode::InventoryEndChange);

    if (clientSends.size() < startIndex + expectedOrder.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < expectedOrder.size(); ++index)
    {
        if (!HasOpcode(clientSends[startIndex + index], expectedOrder[index]))
        {
            return false;
        }
    }

    const std::size_t inventoryBeginChangeIndex = expectedOrder.size() - 4;
    return ReadUInt8At(clientSends[startIndex + inventoryBeginChangeIndex].payload, 0x00) == 0;
}

// Sorted ids named by every keep-list chunk: counted 0x0008, uncounted 0x0009 and 0x000A.
static std::vector<std::uint32_t> DecodeKeepListActorIds(const std::vector<bahamut::protocol::SubPacket>& clientSends)
{
    namespace pm = bahamut::protocol::map;
    std::vector<std::uint32_t> actorIds;
    for (const bahamut::protocol::SubPacket& packet : clientSends)
    {
        std::size_t first = 0;
        std::size_t count = 0;
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::MassDeleteActorX11))
        {
            first = pm::kMassDeleteActorX11ActorsOffset;
            count = ReadUInt32At(packet.payload, pm::kMassDeleteActorX11CountOffset);
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::MassDeleteActorX16))
        {
            count = pm::kMassDeleteActorX16Capacity;
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::MassDeleteActorX32))
        {
            count = pm::kMassDeleteActorX32Capacity;
        }
        for (std::size_t slot = 0; slot < count; ++slot)
        {
            const std::size_t offset = first + slot * 4;
            if (offset + 4 <= packet.payload.size())
            {
                actorIds.push_back(ReadUInt32At(packet.payload, offset));
            }
        }
    }
    std::sort(actorIds.begin(), actorIds.end());
    return actorIds;
}

// Chunk opcodes for a keep list of keepCount ids: uncounted 32 or 16 id blocks
// while more than 16 remain, then counted chunks of at most 8.
static std::vector<bahamut::protocol::MapServerOpcode> ExpectedKeepListChunkOpcodes(std::size_t keepCount)
{
    std::vector<bahamut::protocol::MapServerOpcode> opcodes;
    while (keepCount > 16)
    {
        const bool wide = keepCount >= 32;
        opcodes.push_back(wide ? bahamut::protocol::MapServerOpcode::MassDeleteActorX32
                               : bahamut::protocol::MapServerOpcode::MassDeleteActorX16);
        keepCount -= wide ? 32 : 16;
    }
    for (std::size_t chunk = 0; chunk < (keepCount + 7) / 8; ++chunk)
    {
        opcodes.push_back(bahamut::protocol::MapServerOpcode::MassDeleteActorX11);
    }
    return opcodes;
}

// A crossing's keep-list mass delete: 0x0006, the chunks for keepCount ids, then 0x0007.
static bool SeamlessKeepListMassDeleteAt(
    const std::vector<bahamut::protocol::SubPacket>& clientSends,
    std::size_t                                      startIndex,
    std::size_t                                      keepCount)
{
    using bahamut::protocol::MapServerOpcode;
    const std::vector<MapServerOpcode> chunks     = ExpectedKeepListChunkOpcodes(keepCount);
    const std::size_t                  chunkCount = chunks.size();
    if (clientSends.size() < startIndex + chunkCount + 2 ||
        !HasOpcode(clientSends[startIndex], MapServerOpcode::MassDeleteActorStart) ||
        !HasOpcode(clientSends[startIndex + chunkCount + 1], MapServerOpcode::DeleteAllActors))
    {
        return false;
    }
    for (std::size_t chunk = 0; chunk < chunkCount; ++chunk)
    {
        if (!HasOpcode(clientSends[startIndex + 1 + chunk], chunks[chunk]))
        {
            return false;
        }
    }
    const auto countChunks = [&chunks](MapServerOpcode opcode)
    {
        return static_cast<std::size_t>(std::count(chunks.begin(), chunks.end(), opcode));
    };
    return CountOpcode(clientSends, MapServerOpcode::MassDeleteActorStart) == 1 &&
           CountOpcode(clientSends, MapServerOpcode::MassDeleteActorX11) == countChunks(MapServerOpcode::MassDeleteActorX11) &&
           CountOpcode(clientSends, MapServerOpcode::MassDeleteActorX16) == countChunks(MapServerOpcode::MassDeleteActorX16) &&
           CountOpcode(clientSends, MapServerOpcode::MassDeleteActorX32) == countChunks(MapServerOpcode::MassDeleteActorX32) &&
           CountOpcode(clientSends, MapServerOpcode::DeleteAllActors) == 1 &&
           DecodeKeepListActorIds(clientSends).size() == keepCount;
}

static std::size_t CountEventStatusEntries(const bahamut::map::ScriptActorSpawnDefinition& actor)
{
    const bahamut::map::ScriptActorSpawnPlan plan = bahamut::map::BuildScriptActorSpawnAndInitPlan(actor);
    return static_cast<std::size_t>(std::count_if(
        plan.entries.begin(),
        plan.entries.end(),
        [](const bahamut::map::ScriptActorSpawnEntry& entry)
        {
            return entry.kind == bahamut::map::ScriptActorSpawnEntryKind::ActorEventStatusPacket;
        }));
}

TEST_CASE("Map runtime seamless crossing dismounts a renter only into a no-ride zone", "[map][map-runtime-zone]")
{
    const bool destinationRides = GENERATE(true, false);
    const bool sourceRides      = GENERATE(true, false);
    CAPTURE(sourceRides, destinationRides);
    const bool                                                dismounts = sourceRides && !destinationRides;
    const auto                                                now       = static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(
                                                                                                         std::chrono::system_clock::now().time_since_epoch())
                                                                                                         .count());
    bahamut::map::CharacterCore                               rider     = MakeCharacter();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(rider);
    bahamut::map::ZoneRegistry                                zoneRegistry;
    bahamut::map::ZoneDefinition                              startZone = MakeZone(23001, "sea0Field01");
    startZone.regionId                                                  = 101;
    startZone.canRideChocobo                                            = sourceRides;
    bahamut::map::ZoneDefinition destinationZone                        = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                                            = 101;
    destinationZone.canRideChocobo                                      = destinationRides;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
    boundary.regionId = 101;
    boundary.zoneId1  = 23001;
    boundary.zoneId2  = 24002;
    boundary.zone1Box = { 0.000, 0.000, 10.000, 10.000 };
    boundary.zone2Box = { 20.000, 20.000, 30.000, 30.000 };
    boundary.mergeBox = { 10.000, 10.000, 20.000, 20.000 };

    bahamut::map::SeamlessBoundaryRegistry seamlessRegistry = MakeSeamlessBoundaryRegistry({ boundary });

    bahamut::map::SeededMapRuntime runtime(zoneRegistry);
    runtime.Movement().SetSeamlessBoundaryRegistry(seamlessRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    BAHAMUT_REQUIRE((login.has_value() && position.has_value()), "seamless rider packets should build");
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *position });
    BAHAMUT_REQUIRE(bytes.has_value(), "seamless rider stream should build");

    // The rider mounts after login, which always arrives on foot.
    bahamut::map::MapRuntimeResult begin = runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    bahamut::map::MapSession*      rides = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((rides != nullptr && bahamut::map::StartChocoboRental(*rides->character, 10U, now).Succeeded()), "rental should persist");
    rides->character->chocobo.mountState = bahamut::map::kCharacterMountStateChocobo;
    rides->character->actorState         = bahamut::protocol::map::kSetActorStateMounted;

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(runtime, std::move(begin), *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "seamless rider crossing should process");
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002 && session->character->chocobo.rentalExpireTime != 0U), "the rider should cross with the rental running");

    const auto state = std::find_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& send)
                                    {
                                        return HasOpcode(send, bahamut::protocol::MapServerOpcode::SetActorState) &&
                                               send.header.sourceId == 0x100;
                                    });
    BAHAMUT_REQUIRE(state != result.clientSends.end(), "seamless resync should publish the rider's state");
    CHECK(ReadUInt32At(state->payload, 0x00) == (dismounts ? bahamut::protocol::map::kSetActorStatePassive : bahamut::protocol::map::kSetActorStateMounted));
    CHECK(session->character->chocobo.mountState == (dismounts ? bahamut::map::kCharacterMountStateNone : bahamut::map::kCharacterMountStateChocobo));
}

TEST_CASE("Map runtime applies seamless boundary zone change", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry;
    bahamut::map::ZoneDefinition                              startZone = MakeZone(23001, "sea0Field01");
    startZone.regionId                                                  = 101;
    startZone.dayMusic                                                  = 60;
    bahamut::map::ZoneDefinition destinationZone                        = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                                            = 101;
    destinationZone.dayMusic                                            = 88;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    const bahamut::map::ScriptActorSpawnDefinition rosterActor = MakeSeamlessRosterActor(24002);
    runtime.SetForcedInstanceActorSpawn({ rosterActor });
    bahamut::map::ScriptActorSpawnPlan rosterPlan = bahamut::map::BuildScriptActorSpawnAndInitPlan(rosterActor);
    BAHAMUT_REQUIRE(rosterPlan.Succeeded(), "seamless zone-change roster actor plan should build");
    const std::size_t rosterPacketCount = rosterPlan.entries.size();

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);

    BAHAMUT_REQUIRE((login.has_value() && position.has_value()), "runtime seamless zone-change packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *position });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime seamless zone-change stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);
    const std::uint64_t             expectedMusic =
        88 | (static_cast<std::uint64_t>(
                  bahamut::protocol::map::kSetMusicEffectFadeIn)
              << 16);
    const std::uint64_t expectedWeather =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherClear) | (static_cast<std::uint64_t>(
                                                                                    bahamut::protocol::map::kSetWeatherTransitionImmediate)
                                                                                << 16);

    const std::size_t selfAddActorCount =
        static_cast<std::size_t>(std::count_if(
            result.clientSends.begin(),
            result.clientSends.end(),
            [&](const bahamut::protocol::SubPacket& send)
            {
                return HasOpcode(send, bahamut::protocol::MapServerOpcode::AddActor) && send.header.sourceId == 0x100;
            }));
    const std::size_t selfPositionCount =
        static_cast<std::size_t>(std::count_if(
            result.clientSends.begin(),
            result.clientSends.end(),
            [&](const bahamut::protocol::SubPacket& send)
            {
                return HasOpcode(send, bahamut::protocol::MapServerOpcode::SetActorPosition) && send.header.sourceId == 0x100;
            }));
    const auto selfOpcodeIndex =
        [&](bahamut::protocol::MapServerOpcode opcode) -> std::optional<std::size_t>
    {
        for (std::size_t index = 0; index < result.clientSends.size(); ++index)
        {
            if (HasOpcode(result.clientSends[index], opcode) &&
                result.clientSends[index].header.sourceId == 0x100)
            {
                return index;
            }
        }

        return std::nullopt;
    };
    const std::optional<std::size_t> selfAddActorIndex =
        selfOpcodeIndex(bahamut::protocol::MapServerOpcode::AddActor);
    const std::optional<std::size_t> selfInstantiateIndex =
        selfOpcodeIndex(bahamut::protocol::MapServerOpcode::ActorInstantiate);
    std::vector<std::uint32_t> expectedKeep = {
        0x100,
        bahamut::map::MakeAreaMasterActorId(24002),
        bahamut::map::kWorldMasterActorId,
        bahamut::map::kDebugActorId
    };
    std::sort(expectedKeep.begin(), expectedKeep.end());

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime seamless zone-change stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 3, "runtime seamless zone-change should keep packet events");
    BAHAMUT_REQUIRE(result.events[2].action == bahamut::map::MapSessionAction::PositionUpdated, "runtime seamless zone-change should preserve position action");
    BAHAMUT_REQUIRE(result.backendSends.size() == 1, "runtime seamless zone-change should retain only the login acknowledgement");
    const auto* loginConfirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&result.backendSends[0]);
    REQUIRE(loginConfirm != nullptr);
    CHECK(loginConfirm->sessionId == 0x100);
    CHECK(loginConfirm->errorCode == 0);
    CHECK_FALSE(loginConfirm->requestId.Valid());
    CHECK_FALSE(bahamut::ipc::HasAirshipTransferContext(loginConfirm->airshipTransfer));
    BAHAMUT_REQUIRE(result.clientSends.size() == 38, "runtime seamless zone-change should send the zone header bundle, area-master "
                                                     "spawn, player resync and keep-list mass delete -- the roster actor sits over 50y "
                                                     "away and must not stream yet");
    BAHAMUT_REQUIRE(SeamlessKeepListMassDeleteAt(result.clientSends, 35, 4), "runtime seamless zone-change should close with a one-chunk keep-list mass delete");
    BAHAMUT_REQUIRE(DecodeKeepListActorIds(result.clientSends) == expectedKeep, "runtime seamless zone-change should keep only self, the destination area master, "
                                                                                "the world master and the debug actor");
    BAHAMUT_REQUIRE(SeamlessResyncOrderMatches(result.clientSends, 12), "runtime seamless zone-change should follow the area master with the retail "
                                                                        "post-SetMap resync order");
    BAHAMUT_REQUIRE(SeamlessHeaderOrderMatches(result.clientSends), "runtime seamless zone-change header bundle should follow the retail crossing "
                                                                    "order: shadow flag, dalamud, music, weather, SetMap");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[2].payload, 0x00) == expectedMusic, "runtime seamless zone-change should fade in destination day music");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[3].payload, 0x00) == expectedWeather, "runtime seamless zone-change should send clear weather");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, 0x00) == bahamut::protocol::map::kSetDalamudHiddenLevel, "runtime seamless zone-change should hide the moon by default");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x100, "runtime seamless zone-change shadow flag should target the crossing player");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[4].payload, 0x00) == 101, "runtime seamless zone-change SetMap should write the destination region");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[4].payload, 0x04) == 24002, "runtime seamless zone-change SetMap should write the destination zone");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::AddActor) && result.clientSends[5].header.sourceId == bahamut::map::MakeAreaMasterActorId(24002)), "runtime seamless zone-change should spawn the destination area master");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[11], bahamut::protocol::MapServerOpcode::ActorInstantiate) && result.clientSends[11].header.sourceId == bahamut::map::MakeAreaMasterActorId(24002)), "runtime seamless zone-change should end the area-master spawn with ActorInstantiate");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SendMessage) == 0, "runtime seamless zone-change should no longer send the debug message");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "runtime seamless zone-change should update session zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character->currentZoneId == 24002), "runtime seamless zone-change should update character zone");
    BAHAMUT_REQUIRE(selfAddActorCount == 1, "runtime seamless resync should re-add the crossing player once");
    BAHAMUT_REQUIRE((selfInstantiateIndex.has_value() && selfAddActorIndex.has_value() && *selfInstantiateIndex > *selfAddActorIndex), "runtime seamless resync should close the self re-add bracket with "
                                                                                                                                       "ActorInstantiate");
    BAHAMUT_REQUIRE((selfInstantiateIndex.has_value() && *selfInstantiateIndex == 34), "runtime seamless resync should leave no self packet between the closing "
                                                                                       "ActorInstantiate and the keep-list mass delete");
    BAHAMUT_REQUIRE(selfPositionCount == 0, "runtime seamless resync should not re-anchor the crossing player");
    BAHAMUT_REQUIRE((session != nullptr && session->lastSeamlessBoundaryId == 13), "runtime seamless zone-change should record boundary id");
    BAHAMUT_REQUIRE((session != nullptr && session->seamlessZoneChangeCount == 1), "runtime seamless zone-change should record change count");
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), rosterActor.actorId) == session->streamedActorIds.end()), "runtime seamless zone-change should not yet mark the distant roster actor streamed");
    BAHAMUT_REQUIRE((player != nullptr && player->zoneId == 24002), "runtime seamless zone-change should move live player zone");
    BAHAMUT_REQUIRE(runtime.Players().ZonePlayerCount(23001) == 0, "runtime seamless zone-change should leave old zone index");
    BAHAMUT_REQUIRE(runtime.Players().ZonePlayerCount(24002) == 1, "runtime seamless zone-change should enter destination zone index");

    const std::size_t                          seamlessSaveCountBefore = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult seamlessFlush =
        runtime.Movement().FlushDirtyPositions();
    const std::size_t seamlessSaveCountAfter = SavedPositionCalls(characterInterface.db).size();
    BAHAMUT_REQUIRE((seamlessFlush.Succeeded() && seamlessSaveCountAfter == seamlessSaveCountBefore + 1), "seamless zone change should flush the post-change zone snapshot");

    std::optional<bahamut::protocol::SubPacket> approachPosition =
        BuildPositionUpdatePacket(
            0x100,
            static_cast<float>(rosterActor.position.x),
            static_cast<float>(rosterActor.position.y),
            static_cast<float>(rosterActor.position.z),
            1.5F,
            2);
    std::optional<std::vector<std::uint8_t>> approachBytes =
        approachPosition.has_value() ? MakeStream({ *approachPosition }) : std::nullopt;
    BAHAMUT_REQUIRE(approachBytes.has_value(), "roster-actor approach stream should build");

    bahamut::map::MapRuntimeResult approach = runtime.ProcessClientPacketStream(*approachBytes);
    BAHAMUT_REQUIRE(approach.Succeeded(), "roster-actor approach should process");
    BAHAMUT_REQUIRE(approach.clientSends.size() == rosterPacketCount, "roster-actor approach should stream exactly the roster actor's chain");
    BAHAMUT_REQUIRE((HasOpcode(approach.clientSends[0], bahamut::protocol::MapServerOpcode::AddActor) && approach.clientSends[0].header.sourceId == rosterActor.actorId), "roster-actor approach should spawn the roster actor");

    bahamut::map::MapRuntimeResult reapproach = runtime.ProcessClientPacketStream(*approachBytes);
    BAHAMUT_REQUIRE(reapproach.Succeeded(), "roster-actor re-approach should process");
    BAHAMUT_REQUIRE(reapproach.clientSends.empty(), "roster-actor re-approach should dedup against the streamed set");
}

TEST_CASE("Map runtime revive stages cross zone homepoint position", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 230 });
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("cross-zone revive setup should login session");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::AetheryteSpawn spawn;
    spawn.aetheryteId                                      = 1280001U;
    spawn.zoneId                                           = 230U;
    spawn.position                                         = { -407.000, 42.500, 337.000, 0.000 };
    const std::vector<bahamut::map::AetheryteSpawn> spawns = { spawn };
    bahamut::map::AetheryteSpawnRegistryBuildResult spawnBuild =
        bahamut::map::BuildAetheryteSpawnRegistry(spawns);
    BAHAMUT_REQUIRE(spawnBuild.Succeeded(), "cross-zone revive setup should build homepoint registry");
    runtime.SetAetheryteSpawns(std::move(*spawnBuild.registry));

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->homepoint        = 1280001U;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "cross-zone revive setup should put player in KO state");

    const bahamut::map::MapPlayerReviveResult  revive      = runtime.RevivePlayer(0x100);
    const std::size_t                          beforeFlush = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult flush       = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       calls       = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE((revive.Succeeded() && revive.warpKind == bahamut::map::MapPlayerReviveWarpKind::CrossZone), "cross-zone revive should request a homepoint transfer");
    BAHAMUT_REQUIRE((session->character->position.x == -407.0 && session->character->position.y == 42.5 && session->character->position.z == 337.0 && session->character->destinationZoneId == 230U && session->character->destinationSpawnType == 2U), "cross-zone revive should stage the in-transit destination snapshot");
    BAHAMUT_REQUIRE((flush.Succeeded() && calls.size() == beforeFlush + 1), "cross-zone revive should flush its staged destination snapshot");
    BAHAMUT_REQUIRE((!calls.empty() && calls.back().currentZoneId == 23001 && calls.back().destinationZoneId == 230U && calls.back().destinationSpawnType == 2U && calls.back().positionX == -407.000), "cross-zone revive flush should persist transfer state before zone-in");
}

TEST_CASE("Map runtime seamless zone change skips already streamed roster", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 17;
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
    BAHAMUT_REQUIRE(login.has_value(), "seamless approach-then-change login packet should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "seamless approach-then-change login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "seamless approach-then-change login should process");

    const auto sendPosition =
        [&runtime](float x, float z) -> std::optional<bahamut::map::MapRuntimeResult>
    {
        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(0x100, x, 5.0F, z, 1.5F, 2);
        std::optional<std::vector<std::uint8_t>> bytes =
            position.has_value() ? MakeStream({ *position }) : std::nullopt;
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        return runtime.ProcessClientPacketStream(*bytes);
    };

    std::optional<bahamut::map::MapRuntimeResult> approach   = sendPosition(15.0F, 15.0F);
    std::optional<bahamut::map::MapRuntimeResult> zoneChange = sendPosition(25.0F, 25.0F);

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((approach.has_value() && approach->Succeeded()), "the approach step should process");
    BAHAMUT_REQUIRE(!approach->clientSends.empty(), "the approach step should deliver the roster");
    BAHAMUT_REQUIRE((zoneChange.has_value() && zoneChange->Succeeded()), "the zone-change step should process");
    BAHAMUT_REQUIRE(zoneChange->clientSends.size() == 38 + CountEventStatusEntries(rosterActor), "the zone change should send the header bundle, area-master spawn, player resync, keep-list mass delete and the "
                                                                                                 "kept roster's statuses, no duplicate roster");
    BAHAMUT_REQUIRE(SeamlessKeepListMassDeleteAt(zoneChange->clientSends, 35, 5), "the zone change should mass delete a keep list after the resync");
    BAHAMUT_REQUIRE(std::ranges::binary_search(DecodeKeepListActorIds(zoneChange->clientSends), rosterActor.actorId), "the zone change should keep the already-streamed roster actor");
    BAHAMUT_REQUIRE(CountOpcode(zoneChange->clientSends, bahamut::protocol::MapServerOpcode::AddActor) == 2, "the zone change should re-add only the area master and the player");
    BAHAMUT_REQUIRE(SeamlessResyncOrderMatches(zoneChange->clientSends, 12), "the zone change should carry the retail post-SetMap resync order");
    BAHAMUT_REQUIRE(SeamlessHeaderOrderMatches(zoneChange->clientSends), "the zone change should send the retail header bundle order");
    BAHAMUT_REQUIRE((HasOpcode(zoneChange->clientSends[5], bahamut::protocol::MapServerOpcode::AddActor) && zoneChange->clientSends[5].header.sourceId == bahamut::map::MakeAreaMasterActorId(24002)), "the zone change should spawn the destination area master");
    BAHAMUT_REQUIRE((HasOpcode(zoneChange->clientSends[11], bahamut::protocol::MapServerOpcode::ActorInstantiate) && zoneChange->clientSends[11].header.sourceId == bahamut::map::MakeAreaMasterActorId(24002)), "the zone change should end the area-master spawn with ActorInstantiate");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "the zone change should land in the destination zone");
    BAHAMUT_REQUIRE((session != nullptr && session->seamlessZoneChangeCount == 1), "the zone change should record one change");
}

TEST_CASE("Map runtime seamless zone change delivers destination roster", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 17;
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
    rosterActor.position                                 = { 25.000, 0.000, 25.000, 0.000 };
    runtime.SetForcedInstanceActorSpawn({ rosterActor });
    bahamut::map::ScriptActorSpawnPlan rosterPlan = bahamut::map::BuildScriptActorSpawnAndInitPlan(rosterActor);
    BAHAMUT_REQUIRE(rosterPlan.Succeeded(), "seamless zone-change roster actor plan should build");
    const std::size_t rosterPacketCount = rosterPlan.entries.size();

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    BAHAMUT_REQUIRE((login.has_value() && position.has_value()), "seamless zone-change without merge packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *position });
    BAHAMUT_REQUIRE(bytes.has_value(), "seamless zone-change without merge stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "seamless zone-change without merge should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 38 + rosterPacketCount, "seamless zone-change without merge should send the zone header, area-master spawn, player resync, the roster "
                                                                         "and the keep-list mass delete");
    BAHAMUT_REQUIRE(SeamlessKeepListMassDeleteAt(result.clientSends, 35 + rosterPacketCount - CountEventStatusEntries(rosterActor), 5), "seamless zone-change without merge should mass delete the keep list after the roster spawn, with the roster's "
                                                                                                                                        "statuses held behind it");
    BAHAMUT_REQUIRE(std::ranges::binary_search(DecodeKeepListActorIds(result.clientSends), rosterActor.actorId), "seamless zone-change without merge should keep the roster it just spawned");
    BAHAMUT_REQUIRE(CountOpcode(std::span(result.clientSends).subspan(result.clientSends.size() - CountEventStatusEntries(rosterActor)), bahamut::protocol::MapServerOpcode::SetEventStatus) == CountEventStatusEntries(rosterActor), "seamless zone-change without merge should send the roster's statuses once, after the mass delete");
    BAHAMUT_REQUIRE(SeamlessResyncOrderMatches(result.clientSends, 12), "seamless zone-change without merge should carry the retail post-SetMap resync order");
    BAHAMUT_REQUIRE(SeamlessHeaderOrderMatches(result.clientSends), "seamless zone-change without merge should send the retail header bundle order");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::AddActor) && result.clientSends[5].header.sourceId == bahamut::map::MakeAreaMasterActorId(24002)), "seamless zone-change without merge should spawn the destination area master");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[11], bahamut::protocol::MapServerOpcode::ActorInstantiate) && result.clientSends[11].header.sourceId == bahamut::map::MakeAreaMasterActorId(24002)), "seamless zone-change without merge should end the area-master spawn with ActorInstantiate");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[35], bahamut::protocol::MapServerOpcode::AddActor), "seamless zone-change without merge should follow the resync with the roster's AddActor");
    BAHAMUT_REQUIRE(result.clientSends[35].header.sourceId == rosterActor.actorId, "seamless zone-change without merge should spawn the destination roster actor");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "seamless zone-change without merge should land in the destination zone");
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), rosterActor.actorId) != session->streamedActorIds.end()), "seamless zone-change without merge should record the roster actor as streamed");
}

TEST_CASE("Map runtime seamless crossing sends keep list after population", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore peerCharacter = MakeCharacter();
    peerCharacter.id                          = 0x200;
    peerCharacter.name                        = "Naoki";
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(peerCharacter)));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002, 25003 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 17;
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

    bahamut::map::ActorEventConditions talkConditions;
    talkConditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });

    // Out of spawn range until the crossing lands at (25, 25).
    bahamut::map::ScriptActorSpawnDefinition rosterActor = MakeSeamlessRosterActor(24002);
    rosterActor.position                                 = { 25.000, 0.000, 60.000, 0.000 };
    rosterActor.eventConditions                          = talkConditions;

    bahamut::map::ScriptActorSpawnDefinition preStreamedActor = MakeSeamlessRosterActor(23001);
    preStreamedActor.actorNumber                              = 603;
    preStreamedActor.actorId                                  = bahamut::map::MakeNpcActorId(23001, 603);
    preStreamedActor.uniqueId                                 = "SeamlessRosterNpcPreStreamed";
    preStreamedActor.position                                 = { 5.000, 0.000, 5.000, 0.000 };
    preStreamedActor.eventConditions                          = talkConditions;
    runtime.SetForcedInstanceActorSpawn({ rosterActor, preStreamedActor });

    BAHAMUT_REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200), "seamless keep-list fixture should log in both players");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), preStreamedActor.actorId) != session->streamedActorIds.end()), "the login replay should stream the near actor before the crossing");

    const std::uint32_t            directorActorId = bahamut::map::MakeDirectorActorId(23001, 1);
    bahamut::map::MapDirectorState director;
    director.directorId = 1;
    director.actorId    = directorActorId;
    director.zoneId     = 23001;
    director.scriptPath = "Quest/QuestDirectorMan0l001";
    director.isOwned    = true;
    director.isStarted  = true;
    session->directors.push_back(director);

    // Bound to neither zone of the crossing, so the client never held it.
    const std::uint32_t foreignDirectorActorId = bahamut::map::MakeDirectorActorId(25003, 2);
    director.directorId                        = 2;
    director.actorId                           = foreignDirectorActorId;
    director.zoneId                            = 25003;
    session->directors.push_back(std::move(director));

    const auto sendPosition = [&runtime](std::uint32_t sessionId, float x, float z)
    {
        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(sessionId, x, 5.0F, z, 1.5F, 2);
        if (!position.has_value())
        {
            bahamut::map::MapRuntimeResult failed;
            failed.error = bahamut::map::MapRuntimeError::PacketBuildFailed;
            return failed;
        }
        return ProcessClientPacket(runtime, *position);
    };
    const auto hasMassDelete = [](const bahamut::map::MapRuntimeResult& result)
    {
        return ContainsOpcode(result, bahamut::protocol::MapServerOpcode::MassDeleteActorStart) ||
               ContainsOpcode(result, bahamut::protocol::MapServerOpcode::MassDeleteActorX11) ||
               ContainsOpcode(result, bahamut::protocol::MapServerOpcode::DeleteAllActors);
    };

    // The peer crosses first so it is visible in the destination zone.
    const bahamut::map::MapRuntimeResult peerCrossing = sendPosition(0x200, 25.0F, 25.0F);
    static_cast<void>(runtime.ProcessDrainPendingSends(0x100));
    static_cast<void>(runtime.ProcessDrainPendingSends(0x200));

    const bahamut::map::MapRuntimeResult inZoneMove = sendPosition(0x100, 1.0F, 1.0F);
    const bahamut::map::MapRuntimeResult crossing   = sendPosition(0x100, 25.0F, 25.0F);
    const bahamut::map::MapRuntimeResult repeat     = sendPosition(0x100, 26.0F, 26.0F);

    BAHAMUT_REQUIRE((peerCrossing.Succeeded() && hasMassDelete(peerCrossing)), "the peer's own crossing should process with its keep-list mass delete");
    BAHAMUT_REQUIRE((inZoneMove.Succeeded() && !hasMassDelete(inZoneMove)), "a position update that does not cross must send no keep-list mass delete");
    BAHAMUT_REQUIRE((crossing.Succeeded() && session->zoneId == 24002 && session->seamlessZoneChangeCount == 1), "the crossing should land in the destination zone once");
    BAHAMUT_REQUIRE((repeat.Succeeded() && !hasMassDelete(repeat)), "a later update inside the destination zone must send no keep-list mass delete");

    const std::vector<bahamut::protocol::SubPacket>& sends = crossing.clientSends;
    std::optional<std::size_t>                       rosterAddIndex;
    for (std::size_t index = 0; index < sends.size(); ++index)
    {
        if (HasOpcode(sends[index], bahamut::protocol::MapServerOpcode::AddActor) &&
            sends[index].header.sourceId == rosterActor.actorId)
        {
            rosterAddIndex = index;
        }
    }
    const std::optional<std::size_t> startIndex =
        FindOpcodeIndex(sends, bahamut::protocol::MapServerOpcode::MassDeleteActorStart);
    const std::optional<std::size_t> massDeleteIndex =
        FindOpcodeIndex(sends, bahamut::protocol::MapServerOpcode::DeleteAllActors);
    BAHAMUT_REQUIRE((rosterAddIndex.has_value() && startIndex.has_value() && massDeleteIndex.has_value() && *rosterAddIndex < *startIndex && *startIndex < *massDeleteIndex), "the keep-list mass delete should trail the destination roster's AddActor");

    std::vector<std::uint32_t> expectedKeep = {
        0x100,
        0x200,
        bahamut::map::MakeAreaMasterActorId(24002),
        bahamut::map::kDebugActorId,
        bahamut::map::kWorldMasterActorId,
        rosterActor.actorId,
        preStreamedActor.actorId,
        directorActorId,
        foreignDirectorActorId
    };
    std::sort(expectedKeep.begin(), expectedKeep.end());
    const std::vector<std::uint32_t> keepIds = DecodeKeepListActorIds(sends);

    const auto statusCountFrom = [&sends](std::size_t first, std::size_t last, std::uint32_t actorId)
    {
        std::size_t count = 0;
        for (std::size_t index = first; index < last && index < sends.size(); ++index)
        {
            if (HasOpcode(sends[index], bahamut::protocol::MapServerOpcode::SetEventStatus) &&
                (actorId == 0 || sends[index].header.sourceId == actorId))
            {
                ++count;
            }
        }
        return count;
    };

    BAHAMUT_REQUIRE((SeamlessHeaderOrderMatches(sends) && SeamlessResyncOrderMatches(sends, 12)), "the crossing should keep the retail header and resync order ahead of the mass delete");
    BAHAMUT_REQUIRE(SeamlessKeepListMassDeleteAt(sends, *startIndex, expectedKeep.size()), "the crossing should send one 0x0006, its 0x0008 chunks and one 0x0007 in order");
    BAHAMUT_REQUIRE(keepIds == expectedKeep, "the keep list should name self, the peer, the destination area master, the debug and world "
                                             "masters, the new and pre-streamed actors and the owned directors");
    BAHAMUT_REQUIRE(!std::ranges::binary_search(keepIds, bahamut::map::MakeAreaMasterActorId(23001)), "the keep list must drop the old zone's area master");
    BAHAMUT_REQUIRE(statusCountFrom(0, *massDeleteIndex, 0) == 0, "no event status may precede the mass delete");
    BAHAMUT_REQUIRE(statusCountFrom(*massDeleteIndex, sends.size(), rosterActor.actorId) == 1, "the new roster actor's status should follow the mass delete once");
    BAHAMUT_REQUIRE(statusCountFrom(*massDeleteIndex, sends.size(), preStreamedActor.actorId) == 1, "the pre-streamed actor's status should be re-sent after the mass delete");
    BAHAMUT_REQUIRE(statusCountFrom(0, sends.size(), directorActorId) == 0, "an owned director gets no event status, since the client acts only on talk, push and emote status types");
    BAHAMUT_REQUIRE(statusCountFrom(0, sends.size(), foreignDirectorActorId) == 0, "a director bound to neither zone of the crossing should get no status");
}

namespace
{

// Both sides allow riding, so a crossing keeps a rider mounted.
bahamut::map::ZoneRegistry RidableSeamlessZones()
{
    const bahamut::map::ZoneRegistry source = MakeZoneRegistry({ 23001, 24002 });
    bahamut::map::ZoneRegistry       registry;
    for (bahamut::map::ZoneDefinition zone : source.Zones())
    {
        zone.canRideChocobo = true;
        static_cast<void>(registry.AddZone(std::move(zone)));
    }
    return registry;
}

struct SeamlessPeerFixture
{
    static constexpr std::uint64_t kStartMillis = 10000U;

    std::uint64_t                          nowMillis = kStartMillis;
    std::vector<bahamut::test::TestChar>   characters;
    bahamut::map::ZoneRegistry             zones = RidableSeamlessZones();
    bahamut::map::SeamlessBoundaryRegistry boundaries;
    bahamut::map::SeededMapRuntime         runtime{ zones };

    SeamlessPeerFixture()
    {
        runtime.SetSeamlessPeerRetentionClock([this]()
                                              {
                                                  return nowMillis;
                                              });
        auto first     = MakeCharacter();
        first.position = { 5.0, 0.0, 5.0, 0.0 };
        auto second    = first;
        second.id      = 0x200U;
        second.name    = "Naoki";
        characters.push_back(bahamut::test::TestChar::Create(std::move(first)));
        characters.push_back(bahamut::test::TestChar::Create(std::move(second)));
        bahamut::map::SeamlessBoundary boundary;
        boundary.id       = 17;
        boundary.regionId = 101;
        boundary.zoneId1  = 23001;
        boundary.zoneId2  = 24002;
        boundary.zone1Box = { 0.0, 0.0, 10.0, 10.0 };
        boundary.zone2Box = { 20.0, 20.0, 30.0, 30.0 };
        boundary.mergeBox = { 10.0, 10.0, 20.0, 20.0 };
        boundaries.AddBoundary(boundary);
        runtime.Movement().SetSeamlessBoundaryRegistry(boundaries);
    }

    bool Establish()
    {
        runtime.TickWorld(kStartMillis);
        return EstablishPeerVisibilityPair(runtime, 0x100U, 0x200U);
    }

    bahamut::map::MapRuntimeResult Move(std::uint32_t id, float coordinate)
    {
        const auto packet = BuildPositionUpdatePacket(id, coordinate, 0.0F, coordinate, 0.0F, 2);
        if (!packet)
        {
            bahamut::map::MapRuntimeResult failed;
            failed.error = bahamut::map::MapRuntimeError::PacketBuildFailed;
            return failed;
        }
        return ProcessClientPacket(runtime, *packet);
    }

    bool Knows(std::uint32_t viewer, std::uint32_t actorId) const
    {
        const auto* session = runtime.Sessions().GetSession(viewer);
        return session && std::ranges::find(session->knownPlayerActorIds, actorId) != session->knownPlayerActorIds.end();
    }
};

} // namespace

TEST_CASE("Seamless crossing retains mutually known peers", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE(fixture.Establish(), "seamless peer fixture should establish mutual visibility");
    const auto crossing         = fixture.Move(0x100U, 25.0F);
    const auto crossingViewer   = fixture.runtime.ProcessDrainPendingSends(0x100U);
    const auto stationaryViewer = fixture.runtime.ProcessDrainPendingSends(0x200U);
    const auto keepIds          = DecodeKeepListActorIds(crossing.clientSends);
    BAHAMUT_REQUIRE((crossing.Succeeded() && fixture.runtime.Sessions().GetSession(0x100U)->zoneId == 24002U), "the mover should cross the registered public boundary");
    BAHAMUT_REQUIRE((fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "a genuine crossing should retain both known actors");
    BAHAMUT_REQUIRE(std::ranges::binary_search(keepIds, 0x200U), "the crossing keep list should retain the stationary peer");
    BAHAMUT_REQUIRE((!ContainsOpcodeFromSource(crossing.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x200U) && !ContainsOpcodeFromSource(crossing.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && !ContainsOpcodeFromSource(crossingViewer.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && !ContainsOpcodeFromSource(crossingViewer.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x200U) && !ContainsOpcodeFromSource(stationaryViewer.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x100U) && !ContainsOpcodeFromSource(stationaryViewer.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x100U)), "the crossing must not remove or re-add either retained peer");
    BAHAMUT_REQUIRE((fixture.Move(0x100U, 26.0F).Succeeded() && fixture.Move(0x200U, 6.0F).Succeeded()), "both retained peers should continue moving in their primary zones");
    const auto movingView     = fixture.runtime.ProcessDrainPendingSends(0x100U);
    const auto stationaryView = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((ContainsOpcodeFromSource(movingView.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x200U) && ContainsOpcodeFromSource(stationaryView.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U)), "retained peers should receive movement in both directions");
    BAHAMUT_REQUIRE((fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "movement must preserve the retained actor membership");
}

TEST_CASE("A peer spawn carries the target the player already holds", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis);
    const auto enter = [&fixture](std::uint32_t sessionId)
    {
        const auto language = BuildLanguageCodePacket(sessionId, 1);
        const auto zoneIn   = BuildZoneInCompletePacket(sessionId, 1);
        REQUIRE((language.has_value() && zoneIn.has_value()));
        const auto begin = fixture.runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ sessionId, true });
        REQUIRE(begin.Succeeded());
        auto result = ProcessClientPacket(fixture.runtime, *language);
        REQUIRE(result.Succeeded());
        auto arrived = ProcessClientPacket(fixture.runtime, *zoneIn);
        REQUIRE(arrived.Succeeded());
        result    = MergeRuntimeResults(std::move(result), std::move(arrived));
        auto seen = result.clientSends;
        seen.insert(seen.end(), result.zoneInClientSends.begin(), result.zoneInClientSends.end());
        return seen;
    };
    static_cast<void>(enter(0x100U));
    auto* holder = fixture.runtime.Sessions().GetSession(0x100U);
    REQUIRE(holder != nullptr);
    holder->currentTarget = 0x300U;

    auto       sends   = enter(0x200U);
    const auto pending = fixture.runtime.ProcessDrainPendingSends(0x200U);
    sends.insert(sends.end(), pending.clientSends.begin(), pending.clientSends.end());

    const auto fromHolder = [](bahamut::protocol::MapServerOpcode opcode)
    {
        return [opcode](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == 0x100U && HasOpcode(packet, opcode);
        };
    };
    const auto spawn  = std::find_if(sends.begin(), sends.end(), fromHolder(bahamut::protocol::MapServerOpcode::ActorInstantiate));
    const auto target = std::find_if(sends.begin(), sends.end(), fromHolder(bahamut::protocol::MapServerOpcode::SetActorTargetAnimated));
    REQUIRE(spawn != sends.end());
    REQUIRE(target != sends.end());
    CHECK(spawn < target);
    CHECK(ReadUInt64At(target->payload, 0) == 0x300U);
}

TEST_CASE("Bazaar tax follows the inn and ward flags at each arrival and peer spawn", "[map][map-runtime-zone]")
{
    std::vector<bahamut::test::TestChar> characters;
    auto                                 first  = MakeCharacter();
    auto                                 second = first;
    second.id                                   = 0x200U;
    second.name                                 = "Naoki";
    characters.push_back(bahamut::test::TestChar::Create(std::move(first)));
    characters.push_back(bahamut::test::TestChar::Create(std::move(second)));

    bahamut::map::ZoneRegistry   zones;
    bahamut::map::ZoneDefinition field = MakeZone(23001);
    bahamut::map::ZoneDefinition inn   = MakeZone(24002, "prv0Inn01");
    inn.isInn                          = true;
    bahamut::map::ZoneDefinition ward  = MakeZone(13401, "sea0Market01");
    ward.isWard                        = true;
    REQUIRE(zones.AddZone(std::move(field)) == bahamut::map::ZoneRegistryError::None);
    REQUIRE(zones.AddZone(std::move(inn)) == bahamut::map::ZoneRegistryError::None);
    REQUIRE(zones.AddZone(std::move(ward)) == bahamut::map::ZoneRegistryError::None);
    bahamut::map::SeededMapRuntime runtime(zones);

    const auto process = [&runtime](const std::optional<bahamut::protocol::SubPacket>& packet)
    {
        REQUIRE(packet.has_value());
        auto result = ProcessClientPacket(runtime, *packet);
        REQUIRE(result.Succeeded());
        return result;
    };
    const auto taxFrom = [](const bahamut::map::MapRuntimeResult& result, std::uint32_t actorId)
    {
        std::optional<std::uint8_t> tax;
        for (const auto* sends : { &result.clientSends, &result.zoneInClientSends })
        {
            for (const bahamut::protocol::SubPacket& packet : *sends)
            {
                if (packet.header.sourceId != actorId || !HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty))
                {
                    continue;
                }
                if (const auto property = FindProperty(packet, "charaWork.eventSave.bazaarTax"))
                {
                    tax = packet.payload[property->valueOffset];
                }
            }
        }
        return tax;
    };
    // Confirms the arrival and returns every send the viewer got for it.
    const auto confirm = [&](std::uint32_t sessionId)
    {
        auto result  = process(BuildZoneInCompletePacket(sessionId, 1));
        auto pending = runtime.ProcessDrainPendingSends(sessionId);
        return MergeRuntimeResults(std::move(result), std::move(pending));
    };
    const auto enter = [&](std::uint32_t sessionId)
    {
        REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ sessionId, true }).Succeeded());
        return process(BuildLanguageCodePacket(sessionId, 1));
    };
    const auto move = [&](std::uint32_t sessionId, std::uint32_t zoneId)
    {
        bahamut::map::MapRuntimeResult result;
        REQUIRE(runtime.Movement().ChangePlayerZone(result, sessionId, zoneId, { 5.0, 0.0, 5.0, 0.0 }, 0, std::nullopt, 0));
        return result;
    };

    CHECK(taxFrom(enter(0x100U), 0x100U) == std::uint8_t{ 10 });
    static_cast<void>(confirm(0x100U));
    CHECK(taxFrom(enter(0x200U), 0x200U) == std::uint8_t{ 10 });
    CHECK(taxFrom(confirm(0x200U), 0x100U) == std::uint8_t{ 10 });

    CHECK(taxFrom(move(0x100U, 24002U), 0x100U) == std::uint8_t{ 5 });
    static_cast<void>(confirm(0x100U));
    CHECK(taxFrom(move(0x200U, 24002U), 0x200U) == std::uint8_t{ 5 });
    CHECK(taxFrom(confirm(0x200U), 0x100U) == std::uint8_t{ 5 });

    CHECK(taxFrom(move(0x100U, 23001U), 0x100U) == std::uint8_t{ 10 });
    static_cast<void>(confirm(0x100U));

    CHECK(taxFrom(move(0x100U, 13401U), 0x100U) == std::uint8_t{ 5 });
    static_cast<void>(confirm(0x100U));
    CHECK(taxFrom(move(0x200U, 13401U), 0x200U) == std::uint8_t{ 5 });
    CHECK(taxFrom(confirm(0x200U), 0x100U) == std::uint8_t{ 5 });
}

TEST_CASE("Seamless crossing keeps mounted music", "[map][music][map-runtime-zone]")
{
    const std::uint16_t expected = GENERATE(std::uint16_t{ 64 }, std::uint16_t{ 83 }, std::uint16_t{ 98 });
    SeamlessPeerFixture fixture;
    REQUIRE(fixture.Establish());
    auto* session = fixture.runtime.Sessions().GetSession(0x100U);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    session->character->actorState               = bahamut::protocol::map::kSetActorStateMounted;
    session->character->chocobo.mountState       = expected == 98U ? bahamut::map::kCharacterMountStateGoobbue
                                                                   : bahamut::map::kCharacterMountStateChocobo;
    session->character->chocobo.rentalExpireTime = expected == 64U ? 0xFFFFFFFFU : 0U;
    const auto crossing                          = fixture.Move(0x100U, 25.0F);
    REQUIRE(crossing.Succeeded());
    REQUIRE(session->zoneId == 24002U);
    std::size_t count = 0;
    for (const auto& packet : crossing.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMusic))
        {
            CHECK(ReadUInt64At(packet.payload, 0) ==
                  (expected | (static_cast<std::uint64_t>(bahamut::protocol::map::kSetMusicEffectFadeIn) << 16)));
            ++count;
        }
    }
    CHECK(count == 1);
    CHECK_FALSE(session->personalMusic.has_value());
}

TEST_CASE("Seamless peer retention expires", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE((fixture.Establish() && fixture.Move(0x100U, 25.0F).Succeeded()), "expiry fixture should cross with known peers");
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
    const auto deadline = SeamlessPeerFixture::kStartMillis + bahamut::map::kSeamlessPeerRetentionMillis;
    fixture.runtime.TickWorld(deadline - 1U);
    BAHAMUT_REQUIRE((fixture.Move(0x100U, 26.0F).Succeeded() && fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "synthetic world time just before expiry should preserve retention on use");
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
    fixture.runtime.TickWorld(deadline);
    const auto movingView     = fixture.runtime.ProcessDrainPendingSends(0x100U);
    const auto stationaryView = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((!fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U)), "retention expiry should remove both known actors without another move");
    BAHAMUT_REQUIRE((ContainsOpcodeFromSource(movingView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && ContainsOpcodeFromSource(stationaryView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x100U)), "expiry should publish removals to both viewers");
    BAHAMUT_REQUIRE(fixture.Move(0x100U, 26.0F).Succeeded(), "movement after expiry should process");
    const auto afterExpiry = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((!ContainsOpcodeFromSource(afterExpiry.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U) && !fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U)), "later movement must not renew expired retention");
}

TEST_CASE("Seamless peer retention starts between ticks", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE(fixture.Establish(), "the between-tick fixture should establish mutual visibility");
    fixture.nowMillis   = SeamlessPeerFixture::kStartMillis + 950U;
    const auto deadline = fixture.nowMillis + bahamut::map::kSeamlessPeerRetentionMillis;
    BAHAMUT_REQUIRE(fixture.Move(0x100U, 25.0F).Succeeded(), "the player should cross 950 ms after the tick");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 2000U);
    fixture.nowMillis = deadline - 1U;
    BAHAMUT_REQUIRE((fixture.Move(0x100U, 26.0F).Succeeded() && fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "retention should remain valid until 2000 ms after the between-tick crossing");
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
    fixture.nowMillis = deadline;
    const auto state  = bahamut::protocol::map::BuildSetActorStatePacket(0x100U, 2U, 0U);
    BAHAMUT_REQUIRE(state.has_value(), "the expiry state packet should build");
    fixture.runtime.BroadcastToZone(24002U, { *state }, 0x100U, std::nullopt, bahamut::map::PublicBroadcastScope());
    BAHAMUT_REQUIRE(!fixture.runtime.HasPendingSessionSends(0x200U), "validity should expire between ticks at the crossing deadline");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 2000U);
    const auto mover = fixture.runtime.ProcessDrainPendingSends(0x100U);
    const auto peer  = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((!fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U) && ContainsOpcodeFromSource(mover.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && ContainsOpcodeFromSource(peer.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x100U)), "expiry should use the current clock even when the supplied tick time lags");
}

TEST_CASE("Seamless peer retention does not renew on another crossing", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE((fixture.Establish() && fixture.Move(0x100U, 25.0F).Succeeded()), "the first crossing should capture the mutually known pair");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 300U);
    BAHAMUT_REQUIRE((fixture.Move(0x100U, 5.0F).Succeeded() && fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "returning to the same zone should preserve mutual visibility");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 1000U);
    BAHAMUT_REQUIRE((fixture.Move(0x100U, 25.0F).Succeeded() && fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "an identical destination pair should reuse the original capture");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + bahamut::map::kSeamlessPeerRetentionMillis - 1U);
    BAHAMUT_REQUIRE((fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "the original deadline should remain active until expiry");
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + bahamut::map::kSeamlessPeerRetentionMillis);
    const auto moverView = fixture.runtime.ProcessDrainPendingSends(0x100U);
    const auto peerView  = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((!fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U) && ContainsOpcodeFromSource(moverView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && ContainsOpcodeFromSource(peerView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x100U)), "repeating a matching capture must not extend the original deadline");
}

TEST_CASE("Seamless peer retention captures new group crossing", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE((fixture.Establish() && fixture.Move(0x100U, 25.0F).Succeeded()), "the first group member should cross with known peers");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 300U);
    BAHAMUT_REQUIRE((fixture.Move(0x200U, 25.0F).Succeeded() && fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "the second group member should join the first in the destination");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 1000U);
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
    const auto crossing  = fixture.Move(0x100U, 5.0F);
    const auto moverView = fixture.runtime.ProcessDrainPendingSends(0x100U);
    const auto peerView  = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((crossing.Succeeded() && fixture.runtime.Sessions().GetSession(0x100U)->zoneId == 23001U && fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "a new genuine group crossing should capture the pair's new zone identities");
    BAHAMUT_REQUIRE((!ContainsOpcodeFromSource(crossing.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && !ContainsOpcodeFromSource(moverView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && !ContainsOpcodeFromSource(peerView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x100U)), "the group's return crossing should not remove either known actor");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + bahamut::map::kSeamlessPeerRetentionMillis);
    BAHAMUT_REQUIRE((fixture.Move(0x100U, 6.0F).Succeeded() && fixture.Knows(0x100U, 0x200U) && fixture.Knows(0x200U, 0x100U)), "expiry of the older capture should leave the new crossing valid");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 1000U + bahamut::map::kSeamlessPeerRetentionMillis);
    BAHAMUT_REQUIRE((!fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U)), "the new group crossing should expire at its own fixed deadline");
}

TEST_CASE("Seamless peer retention includes non movement broadcasts", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE((fixture.Establish() && fixture.Move(0x100U, 25.0F).Succeeded()), "broadcast fixture should retain the crossing pair");
    const auto state        = bahamut::protocol::map::BuildSetActorStatePacket(0x100U, 2U, 0U);
    const auto unknownState = bahamut::protocol::map::BuildSetActorStatePacket(0x300U, 2U, 0U);
    BAHAMUT_REQUIRE((state.has_value() && unknownState.has_value()), "the state broadcasts should build");
    const auto broadcastCount = [&fixture, &state, &unknownState]()
    {
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
        fixture.runtime.BroadcastToZone(24002U, { *state, *unknownState, *state }, 0x100U, std::nullopt, bahamut::map::PublicBroadcastScope());
        const auto view = fixture.runtime.ProcessDrainPendingSends(0x200U);
        return std::count_if(view.clientSends.begin(), view.clientSends.end(), [](const auto& packet)
                             {
                                 return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState);
                             });
    };
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
    const auto emote     = fixture.runtime.DoActorEmote(0x100U, 0x100U, 0U, 5U, 21042U);
    const auto emoteView = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((emote.Succeeded() && std::count_if(emoteView.clientSends.begin(), emoteView.clientSends.end(), [](const auto& packet)
                                                        {
                                                            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::Unknown0xE1);
                                                        }) == 1),
                    "a retained peer should see the crossing player's emote once");
    BAHAMUT_REQUIRE(broadcastCount() == 2, "a retained peer should receive each known player's state packet once and omit unknown actors");
    BAHAMUT_REQUIRE(fixture.Move(0x200U, 25.0F).Succeeded(), "the retained peer should join the source zone");
    BAHAMUT_REQUIRE(broadcastCount() == 3, "same-zone recipients must receive the whole batch without retention duplicates");
    fixture.runtime.TickWorld(SeamlessPeerFixture::kStartMillis + 1000U);
    BAHAMUT_REQUIRE((fixture.Move(0x200U, 5.0F).Succeeded() && broadcastCount() == 2), "a fresh group crossing should remain in the state broadcast audience");
    ++fixture.runtime.Sessions().GetSession(0x200U)->registrationGeneration;
    BAHAMUT_REQUIRE(broadcastCount() == 0, "invalid retained identities must receive no state broadcast");
}

TEST_CASE("Seamless peer broadcast preserves zone batch", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE(fixture.Establish(), "the batch fixture should establish same-zone peers");
    const auto state   = bahamut::protocol::map::BuildSetActorStatePacket(0x100U, 2U, 0U);
    const auto unknown = bahamut::protocol::map::BuildSetActorStatePacket(0x300U, 2U, 0U);
    BAHAMUT_REQUIRE((state.has_value() && unknown.has_value()), "the mixed source batch should build");
    auto targeted            = *state;
    targeted.header.targetId = 0x200U;
    const auto checkBatch    = [&]()
    {
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
        fixture.runtime.BroadcastToZone(23001U, { *state, *unknown, targeted, *state }, 0x100U, std::nullopt, bahamut::map::PublicBroadcastScope());
        const auto view = fixture.runtime.ProcessDrainPendingSends(0x200U);
        return view.clientSends.size() == 4U &&
               view.clientSends[0].header.sourceId == 0x100U && view.clientSends[1].header.sourceId == 0x300U &&
               view.clientSends[2].header.sourceId == 0x100U && view.clientSends[3].header.sourceId == 0x100U &&
               view.clientSends[2].header.targetId == 0x200U &&
               !fixture.runtime.HasPendingSessionSends(0x100U);
    };
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    BAHAMUT_REQUIRE(checkBatch(), "no retention should preserve mixed-source packet order, direct targets and sender exclusion");
    BAHAMUT_REQUIRE(fixture.Move(0x100U, 25.0F).Succeeded(), "the batch fixture should capture retention");
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    // The retained source is outside this zone, so its packets add no audience.
    BAHAMUT_REQUIRE(checkBatch(), "retention that adds no receiver should preserve the original zone batch");
}

TEST_CASE("Seamless peer retention rejects unknown command targets", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE((fixture.Establish() && fixture.Move(0x100U, 25.0F).Succeeded()), "the command result fixture should retain the crossing pair");
    using namespace bahamut::protocol::map;
    const auto                         state = BuildSetActorStatePacket(0x100U, 2U, 0U);
    const CommandResult                self{ 0x100U };
    const CommandResult                unknown{ 0x300U };
    const auto                         selfResult    = BuildCommandResultX01Packet(0x100U, 0U, 0U, self);
    const auto                         unknownResult = BuildCommandResultX01Packet(0x100U, 0U, 0U, unknown);
    const std::array<CommandResult, 2> mixed{ self, unknown };
    const auto                         mixedX10 = BuildCommandResultX10Packet(0x100U, 0U, 0U, mixed);
    const auto                         mixedX18 = BuildCommandResultX18Packet(0x100U, 0U, 0U, mixed);
    BAHAMUT_REQUIRE((state && selfResult && unknownResult && mixedX10 && mixedX18), "the command target packets should build");
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
    fixture.runtime.BroadcastToZone(24002U, { *unknownResult, *state, *mixedX10, *selfResult, *mixedX18 }, 0U, std::nullopt, bahamut::map::PublicBroadcastScope());
    const auto retained = fixture.runtime.ProcessDrainPendingSends(0x200U);
    const auto source   = fixture.runtime.ProcessDrainPendingSends(0x100U);
    BAHAMUT_REQUIRE((retained.clientSends.size() == 2U && HasOpcode(retained.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState) && HasOpcode(retained.clientSends[1], bahamut::protocol::MapServerOpcode::CommandResultX01)), "retained peers should receive self state and self results in order, with no unknown command targets");
    BAHAMUT_REQUIRE((source.clientSends.size() == 5U && HasOpcode(source.clientSends[0], bahamut::protocol::MapServerOpcode::CommandResultX01) && HasOpcode(source.clientSends[2], bahamut::protocol::MapServerOpcode::CommandResultX10) && HasOpcode(source.clientSends[4], bahamut::protocol::MapServerOpcode::CommandResultX18)), "same-zone recipients should retain all command results in their original order");
}

TEST_CASE("Non seamless zone change removes known peers", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE(fixture.Establish(), "zone-line peer fixture should establish mutual visibility");
    bahamut::map::ZoneLine line;
    line.id                = 1;
    line.sourceZoneId      = 23001;
    line.sourceBox         = { 20.0, 20.0, 30.0, 30.0 };
    line.destinationZoneId = 24002;
    line.spawnType         = 15;
    line.destinationX      = 25.0;
    line.destinationZ      = 25.0;
    const auto lines       = MakeZoneLineRegistry({ line });
    fixture.runtime.Movement().SetZoneLineRegistry(lines);
    const auto crossing = fixture.Move(0x100U, 25.0F);
    const auto peerView = fixture.runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((crossing.Succeeded() && fixture.runtime.Sessions().GetSession(0x100U)->zoneLineCrossCount == 1U && fixture.runtime.Sessions().GetSession(0x100U)->seamlessZoneChangeCount == 0U), "the zone line should take precedence over the overlapping seamless boundary");
    BAHAMUT_REQUIRE((!fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U) && ContainsOpcodeFromSource(peerView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x100U)), "a non-seamless transfer should remove the known peer pair");
}

TEST_CASE("Seamless peer retention revalidates identity and membership", "[map][map-runtime-zone]")
{
    for (int invalidation = 0; invalidation < 5; ++invalidation)
    {
        SeamlessPeerFixture fixture;
        BAHAMUT_REQUIRE((fixture.Establish() && fixture.Move(0x100U, 25.0F).Succeeded()), "identity fixture should cross with mutually known peers");
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
        auto* peer = fixture.runtime.Sessions().GetSession(0x200U);
        switch (invalidation)
        {
            case 0:
                ++peer->registrationGeneration;
                break;
            case 1:
                ++peer->worldRegistrationGeneration;
                break;
            case 2:
                peer->knownPlayerActorIds.clear();
                break;
            case 3:
                ++peer->instanceClearCount;
                break;
            case 4:
                BAHAMUT_REQUIRE(fixture.Move(0x200U, 500.0F).Succeeded(), "retained peer should move out of range");
                break;
        }
        BAHAMUT_REQUIRE(fixture.Move(0x100U, 26.0F).Succeeded(), "movement should revalidate retained peers");
        const auto moverView = fixture.runtime.ProcessDrainPendingSends(0x100U);
        const auto peerView  = fixture.runtime.ProcessDrainPendingSends(0x200U);
        BAHAMUT_REQUIRE((!fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U)), "changed identity, membership or range should end retention");
        BAHAMUT_REQUIRE((ContainsOpcodeFromSource(moverView.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U) && !ContainsOpcodeFromSource(peerView.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U)), "invalid retention should remove the peer and suppress movement");
    }
}

TEST_CASE("Seamless crossing does not retain one way known peers", "[map][map-runtime-zone]")
{
    SeamlessPeerFixture fixture;
    BAHAMUT_REQUIRE(fixture.Establish(), "one-way fixture should start with known peers");
    fixture.runtime.Sessions().GetSession(0x200U)->knownPlayerActorIds.clear();
    const auto crossing = fixture.Move(0x100U, 25.0F);
    const auto view     = fixture.runtime.ProcessDrainPendingSends(0x100U);
    BAHAMUT_REQUIRE((crossing.Succeeded() && !fixture.Knows(0x100U, 0x200U) && !fixture.Knows(0x200U, 0x100U) && ContainsOpcodeFromSource(view.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200U)), "a crossing must retain only pairs that were already mutually known");
}

TEST_CASE("Map runtime streamed actor regains quest overlay", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t kEnpcClassId = 1000017;
    constexpr std::uint32_t kQuestId     = 110001;

    const auto runCrossing =
        [&](bool                                       attachEnpcRegistry,
            std::vector<bahamut::protocol::SubPacket>& clientSends,
            bool&                                      succeeded)
    {
        bahamut::test::TestChar characterFixture =
            bahamut::test::TestChar::Create(MakeCharacter());
        bahamut::map::ZoneRegistry   zoneRegistry;
        bahamut::map::ZoneDefinition zone        = MakeZone(23001, "sea0Field01");
        zone.regionId                            = 101;
        bahamut::map::ZoneDefinition partnerZone = MakeZone(24002, "sea0Field02");
        partnerZone.regionId                     = 101;
        (void)zoneRegistry.AddZone(std::move(zone));
        (void)zoneRegistry.AddZone(std::move(partnerZone));

        FakeMapLuaRuntime luaRuntime;
        if (attachEnpcRegistry)
        {
            bahamut::map::QuestEnpcRegistry      registry;
            bahamut::map::QuestEnpcRegistryEntry entry;
            entry.actorClassId = kEnpcClassId;
            entry.uniqueId     = "SeamlessRosterNpc";
            entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
            registry.Register(std::move(entry));
            luaRuntime.questEnpcs = std::move(registry);
        }
        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

        bahamut::map::SeamlessBoundary boundary;
        boundary.id       = 13;
        boundary.regionId = 101;
        boundary.zoneId1  = 23001;
        boundary.zoneId2  = 24002;
        boundary.zone1Box = { 200.000, 200.000, 210.000, 210.000 };
        boundary.zone2Box = { 220.000, 220.000, 230.000, 230.000 };
        boundary.mergeBox = { 210.000, 210.000, 220.000, 220.000 };
        bahamut::map::SeamlessBoundaryRegistry seamlessRegistry =
            MakeSeamlessBoundaryRegistry({ boundary });
        runtime.Movement().SetSeamlessBoundaryRegistry(seamlessRegistry);

        bahamut::map::ScriptActorSpawnDefinition actor = MakeSeamlessRosterActor(24002);
        actor.position                                 = { 25.000, 0.000, 25.000, 0.000 };

        bahamut::map::ScriptActorSpawnDefinition decoy = MakeSeamlessRosterActor(24002);
        decoy.actorNumber                              = 602;
        decoy.actorId                                  = bahamut::map::MakeNpcActorId(24002, decoy.actorNumber);
        decoy.uniqueId                                 = "SeamlessRosterNpcDecoy";
        decoy.position                                 = { 26.000, 0.000, 26.000, 0.000 };
        runtime.SetForcedInstanceActorSpawn({ actor, decoy });

        std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    loginBytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        if (!loginBytes.has_value())
        {
            succeeded = false;
            return;
        }

        bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *loginBytes);
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        if (!loginResult.Succeeded() || session == nullptr)
        {
            succeeded = false;
            return;
        }

        bahamut::map::Quest quest;
        quest.questId = kQuestId;
        quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
        (void)quest.state.AddEnpc(bahamut::map::QuestEnpc{ kEnpcClassId, 1, true, true, false, false });
        session->activeQuests.emplace(kQuestId, std::move(quest));

        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
        if (!position.has_value())
        {
            succeeded = false;
            return;
        }

        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *position);
        succeeded                             = result.Succeeded() &&
                                                std::find(
                                                    session->streamedActorIds.begin(),
                                                    session->streamedActorIds.end(),
                                                    actor.actorId) != session->streamedActorIds.end();
        clientSends                           = std::move(result.clientSends);
    };

    std::vector<bahamut::protocol::SubPacket> withRegistrySends;
    std::vector<bahamut::protocol::SubPacket> withoutRegistrySends;
    bool                                      withRegistryOk    = false;
    bool                                      withoutRegistryOk = false;
    runCrossing(true, withRegistrySends, withRegistryOk);
    runCrossing(false, withoutRegistrySends, withoutRegistryOk);

    bahamut::map::QuestEnpcBroadcast expectedOverlay =
        bahamut::map::BuildQuestEnpcUpdateBroadcast(
            bahamut::map::MakeNpcActorId(24002, 601),
            []
            {
                bahamut::map::ActorEventConditions conditions;
                conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
                return conditions;
            }(),
            bahamut::map::QuestFlagGraphicFromByte(1),
            bahamut::map::ActorEventConditionEnables{ true, true, false, false });

    const std::uint32_t matchedActorId = bahamut::map::MakeNpcActorId(24002, 601);

    const auto samePacket =
        [](const bahamut::protocol::SubPacket& left, const bahamut::protocol::SubPacket& right)
    {
        return left.GameOpcode() == right.GameOpcode() &&
               left.header.sourceId == right.header.sourceId && left.payload == right.payload;
    };

    const auto matchesRunAt = [&](std::size_t index)
    {
        for (std::size_t offset = 0; offset < expectedOverlay.packets.size(); ++offset)
        {
            if (!samePacket(withRegistrySends[index + offset], expectedOverlay.packets[offset]))
            {
                return false;
            }
        }
        return true;
    };

    std::size_t overlayStart      = withRegistrySends.size();
    bool        overlayRunMatches = false;
    if (withRegistrySends.size() >= expectedOverlay.packets.size())
    {
        for (std::size_t index = withRegistrySends.size() - expectedOverlay.packets.size() + 1;
             index-- > 0;)
        {
            if (matchesRunAt(index))
            {
                overlayStart      = index;
                overlayRunMatches = true;
                break;
            }
        }
    }

    std::vector<bahamut::protocol::SubPacket> reconstructed;
    bool                                      reconstructionMatches = overlayRunMatches;
    if (reconstructionMatches)
    {
        reconstructed.reserve(withRegistrySends.size());
        for (std::size_t index = 0; index < withoutRegistrySends.size(); ++index)
        {
            if (index == overlayStart)
            {
                for (const bahamut::protocol::SubPacket& packet : expectedOverlay.packets)
                {
                    reconstructed.push_back(packet);
                }
            }
            reconstructed.push_back(withoutRegistrySends[index]);
        }

        reconstructionMatches = reconstructed.size() == withRegistrySends.size();
        for (std::size_t index = 0; reconstructionMatches && index < reconstructed.size(); ++index)
        {
            reconstructionMatches = samePacket(reconstructed[index], withRegistrySends[index]);
        }
    }

    BAHAMUT_REQUIRE((withRegistryOk && withoutRegistryOk), "streamed quest overlay fixture should stream the actor in both runs");
    BAHAMUT_REQUIRE((expectedOverlay.Succeeded() && !expectedOverlay.packets.empty()), "streamed quest overlay expectation should build");
    BAHAMUT_REQUIRE(withRegistrySends.size() == withoutRegistrySends.size() + expectedOverlay.packets.size(), "streaming an actor named by the session's quest state should append its "
                                                                                                              "quest ENpc overlay after the spawn plan");
    BAHAMUT_REQUIRE(overlayRunMatches, "the streamed overlay should carry the quest state's own enables and graphic "
                                       "for the matched actor");
    BAHAMUT_REQUIRE(withRegistrySends[overlayStart].header.sourceId == matchedActorId, "the streamed overlay should target the matched actor");
    BAHAMUT_REQUIRE(reconstructionMatches, "the catalog run should equal the no-catalog run plus the overlay -- an actor "
                                           "the catalog does not name streams untouched");
}

TEST_CASE("Map runtime seamless arrival weather follows Dalamud setting", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition startZone       = MakeZone(23001, "sea0Field01");
    startZone.regionId                           = 101;
    bahamut::map::ZoneDefinition destinationZone = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                     = 101;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    std::optional<std::vector<std::uint8_t>> bytes =
        (login.has_value() && position.has_value()) ? MakeStream({ *login, *position })
                                                    : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "dbInterface arrival weather stream should build");

    bahamut::map::MapSettings dalamudSettings;
    dalamudSettings.arrivalWeatherDalamud = true;
    bahamut::map::SetActiveMapSettings(dalamudSettings);

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    const bool          built = result.Succeeded() && result.clientSends.size() > 3;
    const std::uint64_t weatherValue =
        built ? ReadUInt64At(result.clientSends[3].payload, 0x00) : 0;

    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});

    const std::uint64_t expectedDalamudWeather =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherDalamud) |
        (static_cast<std::uint64_t>(
             bahamut::protocol::map::kSetWeatherTransitionArrival)
         << 16);

    BAHAMUT_REQUIRE(built, "dbInterface crossing with the setting on should process");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::SetWeather), "the dbInterface header bundle should still carry weather fourth");
    BAHAMUT_REQUIRE(weatherValue == expectedDalamudWeather, "ARRIVAL_WEATHER_DALAMUD should reach the dbInterface flip too");
    BAHAMUT_REQUIRE(!bahamut::map::ActiveMapSettings().arrivalWeatherDalamud, "the arrival weather setting should default off");
}

TEST_CASE("Map runtime seamless arrival Dalamud moon follows setting", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition startZone       = MakeZone(23001, "sea0Field01");
    startZone.regionId                           = 101;
    bahamut::map::ZoneDefinition destinationZone = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                     = 101;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    std::optional<std::vector<std::uint8_t>> bytes =
        (login.has_value() && position.has_value()) ? MakeStream({ *login, *position })
                                                    : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "dbInterface arrival Dalamud stream should build");

    bahamut::map::MapSettings moonSettings;
    moonSettings.arrivalDalamudMoon = true;
    bahamut::map::SetActiveMapSettings(moonSettings);

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    constexpr std::size_t kInterfaceDalamudIndex = 1;
    const bool            built                  = result.Succeeded() && result.clientSends.size() > kInterfaceDalamudIndex;
    const std::uint32_t   dalamudValue =
        built ? ReadUInt32At(result.clientSends[kInterfaceDalamudIndex].payload, 0x00) : 0;

    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});

    BAHAMUT_REQUIRE(built, "dbInterface crossing with the moon setting on should process");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[kInterfaceDalamudIndex], bahamut::protocol::MapServerOpcode::SetDalamud), "the dbInterface header bundle should still carry Dalamud second");
    BAHAMUT_REQUIRE(dalamudValue == bahamut::protocol::map::kSetDalamudMoonLevel, "ARRIVAL_DALAMUD_MOON should reach the dbInterface flip too");
    BAHAMUT_REQUIRE(!bahamut::map::ActiveMapSettings().arrivalDalamudMoon, "the arrival Dalamud moon setting should default off");
}

TEST_CASE("Map runtime seamless resync carries speed multiplier", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition startZone       = MakeZone(23001, "sea0Field01");
    startZone.regionId                           = 101;
    bahamut::map::ZoneDefinition destinationZone = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                     = 101;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "dbInterface speed-band login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr), "dbInterface speed-band setup should login");

    session->speedMultiplier = 3.0F;
    session->speedProfile    = bahamut::map::kMountedPlayerSpeedProfile;

    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    BAHAMUT_REQUIRE(position.has_value(), "dbInterface speed-band position packet should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *position);

    constexpr std::size_t           kResyncSpeedIndex = 21;
    const bool                      built             = result.Succeeded() && result.clientSends.size() > kResyncSpeedIndex;
    const std::vector<std::uint8_t> speedPayload =
        built ? result.clientSends[kResyncSpeedIndex].payload : std::vector<std::uint8_t>{};

    BAHAMUT_REQUIRE(built, "dbInterface speed-band crossing should process");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[kResyncSpeedIndex], bahamut::protocol::MapServerOpcode::SetActorSpeed), "the resync should carry SetActorSpeed");
    BAHAMUT_REQUIRE(ReadFloat32At(speedPayload, 0x08) == 10.2F, "the mounted crossing should scale the walk band");
    BAHAMUT_REQUIRE(ReadFloat32At(speedPayload, 0x10) == 25.5F, "the mounted crossing should scale the run band");
    BAHAMUT_REQUIRE(ReadFloat32At(speedPayload, 0x18) == 25.5F, "the mounted crossing should scale the active band");
}

TEST_CASE("Map runtime seamless resync projects party block", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition startZone       = MakeZone(23001, "sea0Field01");
    startZone.regionId                           = 101;
    bahamut::map::ZoneDefinition destinationZone = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                     = 101;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "seamless party crossing login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr), "seamless party crossing setup should login");

    session->currentParty = bahamut::map::MapPartyState{
        bahamut::protocol::game::support::kPlayerWorkGroupFlag | 0x100ULL,
        0x100,
        { 0x100 },
        false
    };

    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    BAHAMUT_REQUIRE(position.has_value(), "seamless party crossing position packet should build");

    bahamut::map::MapRuntimeResult result           = ProcessClientPacket(runtime, *position);
    constexpr std::size_t          kGroupBlockIndex = 25;

    BAHAMUT_REQUIRE(result.Succeeded(), "seamless party crossing should process");
    BAHAMUT_REQUIRE(SeamlessResyncOrderMatches(result.clientSends, 12, true), "seamless party crossing should carry the resync order with the group block "
                                                                              "between Unknown0xF and SetActorState");
    BAHAMUT_REQUIRE(result.clientSends.size() == kGroupBlockIndex + 17, "seamless party crossing should add the four solo-party group packets inside "
                                                                        "the resync run");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[kGroupBlockIndex], bahamut::protocol::MapServerOpcode::GroupHeader), "seamless party crossing should open the group block at its captured slot");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[kGroupBlockIndex + 13], bahamut::protocol::MapServerOpcode::ActorInstantiate) && result.clientSends[kGroupBlockIndex + 13].header.sourceId == 0x100), "seamless party crossing should close the self re-add bracket before the mass delete");
    BAHAMUT_REQUIRE(SeamlessKeepListMassDeleteAt(result.clientSends, kGroupBlockIndex + 14, 4), "seamless party crossing should trail the resync with the keep-list mass delete");
    BAHAMUT_REQUIRE((session->currentParty.has_value() && session->currentParty->hasBeenProjected), "seamless party crossing should latch the party as projected");
}

// AppendSeamlessResyncBundle closes its 0x00CA..0x00CC bracket with
// ActorInstantiate after the command palette, speed, appearance, name,
// status, zoning flag, group, and inventory packets. The test anchors on the
// login prefix length so growth in the zone-in sequence cannot silently shift
// this slice inside the bracket.
TEST_CASE("Map runtime seamless resync bundle respects rebuild bracket", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    BAHAMUT_REQUIRE((login.has_value() && position.has_value()), "rebuild-bracket regression packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *position });
    BAHAMUT_REQUIRE(bytes.has_value(), "rebuild-bracket regression stream should build");

    // Anchor the resync-bundle slice on the actual login prefix length
    // rather than a hardcoded packet count, so growth in the login zone-in
    // sequence cannot silently shift this slice mid-bracket.
    bahamut::map::MapRuntimeResult loginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const std::size_t              loginPrefixCount = loginResult.clientSends.size();
    bahamut::map::MapRuntimeResult result =
        RunControlThenClientStream(runtime, loginResult, *bytes);
    BAHAMUT_REQUIRE((result.Succeeded() && result.clientSends.size() > loginPrefixCount), "rebuild-bracket regression crossing should process");

    const std::vector<bahamut::protocol::SubPacket> resyncSends(
        result.clientSends.begin() + static_cast<std::ptrdiff_t>(loginPrefixCount),
        result.clientSends.end());

    BAHAMUT_REQUIRE(SeamlessResyncOrderMatches(resyncSends, 12), "the seamless resync bundle must carry the retail pre-close order, "
                                                                 "login-prefix-anchored");
    BAHAMUT_REQUIRE((resyncSends.size() > 3 && SeamlessKeepListMassDeleteAt(resyncSends, resyncSends.size() - 3, 4)), "the keep-list mass delete must follow the closed resync bracket");
    BAHAMUT_REQUIRE((resyncSends.size() > 3 && HasOpcode(resyncSends[resyncSends.size() - 4], bahamut::protocol::MapServerOpcode::ActorInstantiate) && resyncSends[resyncSends.size() - 4].header.sourceId == 0x100), "the seamless resync bundle must carry zero non-whitelisted opcodes inside "
                                                                                                                                                                                                                      "the 0x00CA..0x00CC rebuild bracket -- ActorInstantiate closes it before the mass delete");
}

TEST_CASE("Map runtime real zone in resets seamless delivery epoch", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 17;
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

    bahamut::map::ScriptActorSpawnDefinition destinationRosterActor = MakeSeamlessRosterActor(23001);
    destinationRosterActor.actorNumber                              = 602;
    destinationRosterActor.actorId                                  = bahamut::map::MakeNpcActorId(23001, 602);
    destinationRosterActor.uniqueId                                 = "SeamlessRosterNpcDestination";
    destinationRosterActor.position                                 = { 15.000, 0.000, 15.000, 0.000 };

    runtime.SetForcedInstanceActorSpawn({ rosterActor, destinationRosterActor });
    bahamut::map::ScriptActorSpawnPlan rosterPlan = bahamut::map::BuildScriptActorSpawnAndInitPlan(rosterActor);
    BAHAMUT_REQUIRE(rosterPlan.Succeeded(), "zone-in epoch reset roster actor plan should build");
    const std::size_t rosterPacketCount = rosterPlan.entries.size();

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "zone-in epoch reset login packet should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "zone-in epoch reset login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "zone-in epoch reset login should process");

    const auto sendPosition =
        [&runtime](float x, float z) -> std::optional<bahamut::map::MapRuntimeResult>
    {
        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(0x100, x, 5.0F, z, 1.5F, 2);
        std::optional<std::vector<std::uint8_t>> bytes =
            position.has_value() ? MakeStream({ *position }) : std::nullopt;
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        return runtime.ProcessClientPacketStream(*bytes);
    };

    std::optional<bahamut::map::MapRuntimeResult> firstMerge = sendPosition(15.0F, 15.0F);
    BAHAMUT_REQUIRE((firstMerge.has_value() && firstMerge->Succeeded()), "the first merge should process");
    BAHAMUT_REQUIRE((firstMerge.has_value() && firstMerge->clientSends.size() == rosterPacketCount), "the first merge should deliver the roster");

    bahamut::map::MapRuntimeResult transferResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false });
    const bahamut::map::MapSession* sessionAfterTransfer = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(transferResult.Succeeded(), "the real zone-in should process");
    BAHAMUT_REQUIRE((sessionAfterTransfer != nullptr && std::find(sessionAfterTransfer->streamedActorIds.begin(), sessionAfterTransfer->streamedActorIds.end(), rosterActor.actorId) == sessionAfterTransfer->streamedActorIds.end()), "the real zone-in should clear the roster actor from the stream dedup set");
    BAHAMUT_REQUIRE((sessionAfterTransfer != nullptr && std::find(sessionAfterTransfer->streamedActorIds.begin(), sessionAfterTransfer->streamedActorIds.end(), destinationRosterActor.actorId) != sessionAfterTransfer->streamedActorIds.end()), "the real zone-in's own replay should have already repopulated the dedup set with the "
                                                                                                                                                                                                                                                  "destination zone's actor -- proves the clear ran BEFORE the replay, not after");

    // Between the spawn and removal radii of both roster actors, so the probe can neither stream nor remove.
    std::optional<bahamut::map::MapRuntimeResult> staleSweepProbe   = sendPosition(56.0F, 46.0F);
    const bahamut::map::MapSession*               sessionAfterProbe = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((staleSweepProbe.has_value() && staleSweepProbe->Succeeded()), "the post-zone-in probe should process");
    BAHAMUT_REQUIRE(staleSweepProbe->clientSends.empty(), "the post-zone-in probe must not sweep from the pre-warp sample");
    BAHAMUT_REQUIRE((sessionAfterProbe != nullptr && sessionAfterProbe->zoneId == 23001), "the post-zone-in probe must not fire a zone change");

    std::optional<bahamut::map::MapRuntimeResult> landingSpotPoke  = sendPosition(15.0F, 15.0F);
    const bahamut::map::MapSession*               sessionAfterPoke = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((landingSpotPoke.has_value() && landingSpotPoke->Succeeded()), "the landing-spot poke should process");
    BAHAMUT_REQUIRE(landingSpotPoke->clientSends.size() == rosterPacketCount, "the landing-spot poke should deliver only the fresh partner-zone roster -- zero new "
                                                                              "packets for the already-known destination actor");
    BAHAMUT_REQUIRE((HasOpcode(landingSpotPoke->clientSends[0], bahamut::protocol::MapServerOpcode::AddActor) && landingSpotPoke->clientSends[0].header.sourceId == rosterActor.actorId), "the landing-spot poke should spawn the partner-zone roster actor");
    BAHAMUT_REQUIRE((sessionAfterPoke != nullptr && std::find(sessionAfterPoke->streamedActorIds.begin(), sessionAfterPoke->streamedActorIds.end(), rosterActor.actorId) != sessionAfterPoke->streamedActorIds.end()), "an approach after a real zone-in should deliver the partner roster again");
}

TEST_CASE("Map runtime streams distant actor on approach", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001, 24002 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 19;
    boundary.regionId = 101;
    boundary.zoneId1  = 23001;
    boundary.zoneId2  = 24002;
    boundary.zone1Box = { -600.000, -600.000, -590.000, -590.000 };
    boundary.zone2Box = { -580.000, -580.000, -570.000, -570.000 };
    boundary.mergeBox = { -590.000, -590.000, -580.000, -580.000 };
    bahamut::map::SeamlessBoundaryRegistry seamlessRegistry =
        MakeSeamlessBoundaryRegistry({ boundary });
    runtime.Movement().SetSeamlessBoundaryRegistry(seamlessRegistry);

    bahamut::map::ScriptActorSpawnDefinition farActor = MakeSeamlessRosterActor(24002);
    farActor.position                                 = { 200.000, 0.000, 0.000, 0.000 };
    runtime.SetForcedInstanceActorSpawn({ farActor });
    bahamut::map::ScriptActorSpawnPlan farActorPlan = bahamut::map::BuildScriptActorSpawnAndInitPlan(farActor);
    BAHAMUT_REQUIRE(farActorPlan.Succeeded(), "distant-actor approach roster plan should build");
    const std::size_t farActorPacketCount = farActorPlan.entries.size();

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "distant-actor approach login packet should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "distant-actor approach login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "distant-actor approach login should process");

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "distant-actor approach session should exist");

    const auto sendPosition =
        [&runtime](float x, float z) -> std::optional<bahamut::map::MapRuntimeResult>
    {
        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(0x100, x, 0.0F, z, 1.5F, 2);
        std::optional<std::vector<std::uint8_t>> bytes =
            position.has_value() ? MakeStream({ *position }) : std::nullopt;
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        return runtime.ProcessClientPacketStream(*bytes);
    };

    std::optional<bahamut::map::MapRuntimeResult> farProbe = sendPosition(100.0F, 0.0F);
    BAHAMUT_REQUIRE((farProbe.has_value() && farProbe->Succeeded()), "the distant probe should process");
    BAHAMUT_REQUIRE(farProbe->clientSends.empty(), "an actor 200y away should not stream at 50y+ range");

    std::optional<bahamut::map::MapRuntimeResult> approach = sendPosition(180.0F, 0.0F);
    BAHAMUT_REQUIRE((approach.has_value() && approach->Succeeded()), "the approach should process");
    BAHAMUT_REQUIRE(approach->clientSends.size() == farActorPacketCount, "the approach within 50y should stream the distant actor's full chain");
    BAHAMUT_REQUIRE((HasOpcode(approach->clientSends[0], bahamut::protocol::MapServerOpcode::AddActor) && approach->clientSends[0].header.sourceId == farActor.actorId), "the approach should spawn the distant actor");

    std::optional<bahamut::map::MapRuntimeResult> reapproach = sendPosition(185.0F, 0.0F);
    BAHAMUT_REQUIRE((reapproach.has_value() && reapproach->Succeeded()), "the re-approach should process");
    BAHAMUT_REQUIRE(reapproach->clientSends.empty(), "the re-approach should dedup against the streamed set");
}

namespace
{

bool IsActorStreamed(const bahamut::map::MapRuntime& runtime, std::uint32_t actorId)
{
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    return session != nullptr &&
           std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actorId) !=
               session->streamedActorIds.end();
}

struct RangeOutFixture
{
    bahamut::test::TestChar                  characterFixture;
    bahamut::map::ZoneRegistry               zoneRegistry;
    bahamut::map::SeededMapRuntime           runtime;
    bahamut::map::ScriptActorSpawnDefinition farActor;
    bahamut::map::ScriptActorSpawnDefinition bandActor;

    RangeOutFixture()
    : characterFixture(bahamut::test::TestChar::Create(MakeCharacter()))
    , zoneRegistry(MakeZoneRegistry({ 23001 }))
    , runtime(zoneRegistry)
    , farActor(MakeSeamlessRosterActor(23001))
    , bandActor(MakeSeamlessRosterActor(23001))
    {
        farActor.position     = { 30.000, 0.000, 0.000, 0.000 };
        bandActor.actorNumber = 602;
        bandActor.actorId     = bahamut::map::MakeNpcActorId(23001, 602);
        bandActor.uniqueId    = "SeamlessRosterNpcBand";
        bandActor.position    = { 15.000, 0.000, 0.000, 0.000 };
        runtime.SetForcedInstanceActorSpawn({ farActor, bandActor });
    }

    [[nodiscard]] bool Login()
    {
        std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    bytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        return bytes.has_value() &&
               RunControlThenClientStream(
                   runtime,
                   runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
                   *bytes)
                   .Succeeded();
    }

    [[nodiscard]] std::optional<bahamut::map::MapRuntimeResult> MoveTo(float x)
    {
        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(0x100, x, 0.0F, 0.0F, 1.5F, 2);
        std::optional<std::vector<std::uint8_t>> bytes =
            position.has_value() ? MakeStream({ *position }) : std::nullopt;
        if (!bytes.has_value())
        {
            return std::nullopt;
        }
        std::optional<bahamut::map::MapRuntimeResult> result = runtime.ProcessClientPacketStream(*bytes);
        if (!result.has_value() || !result->Succeeded())
        {
            return std::nullopt;
        }
        return result;
    }
};

} // namespace

TEST_CASE("Map runtime stream range out removes and reentry restreams", "[map][map-runtime-zone]")
{
    RangeOutFixture fixture;
    BAHAMUT_REQUIRE(fixture.Login(), "range-out login should process");
    BAHAMUT_REQUIRE((IsActorStreamed(fixture.runtime, fixture.farActor.actorId) && IsActorStreamed(fixture.runtime, fixture.bandActor.actorId)), "range-out zone-in should stream both actors");

    // farActor 70y, bandActor 55y.
    std::optional<bahamut::map::MapRuntimeResult> leave = fixture.MoveTo(-40.0F);
    BAHAMUT_REQUIRE(leave.has_value(), "the range-out move should process");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(leave->clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, fixture.farActor.actorId), "an actor past the removal radius should be removed");
    BAHAMUT_REQUIRE(CountOpcode(leave->clientSends, bahamut::protocol::MapServerOpcode::RemoveActor) == 1U, "an actor inside the removal radius should be kept");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(leave->clientSends, fixture.bandActor.actorId), "a kept actor should not be resent");
    BAHAMUT_REQUIRE((!IsActorStreamed(fixture.runtime, fixture.farActor.actorId) && IsActorStreamed(fixture.runtime, fixture.bandActor.actorId)), "only the removed actor should leave the delivered record");

    std::optional<bahamut::map::MapRuntimeResult> stay = fixture.MoveTo(-40.0F);
    BAHAMUT_REQUIRE((stay.has_value() && stay->clientSends.empty()), "a removed actor should not be removed again");

    // farActor 55y: inside the removal radius, outside the spawn radius.
    std::optional<bahamut::map::MapRuntimeResult> band = fixture.MoveTo(-25.0F);
    BAHAMUT_REQUIRE((band.has_value() && band->clientSends.empty()), "the band between the spawn and removal radii should neither add nor remove");
    BAHAMUT_REQUIRE(!IsActorStreamed(fixture.runtime, fixture.farActor.actorId), "an actor in the band should stay unstreamed");

    bahamut::map::ScriptActorSpawnPlan            farPlan = bahamut::map::BuildScriptActorSpawnAndInitPlan(fixture.farActor);
    std::optional<bahamut::map::MapRuntimeResult> reentry = fixture.MoveTo(0.0F);
    BAHAMUT_REQUIRE(farPlan.Succeeded(), "range-out re-entry plan should build");
    BAHAMUT_REQUIRE((reentry.has_value() && reentry->clientSends.size() == farPlan.entries.size()), "re-entry should resend exactly one spawn plan");
    BAHAMUT_REQUIRE((CountOpcode(reentry->clientSends, bahamut::protocol::MapServerOpcode::AddActor) == 1U && ContainsAddActorFromSource(reentry->clientSends, fixture.farActor.actorId)), "re-entry should spawn the removed actor once");
    BAHAMUT_REQUIRE(IsActorStreamed(fixture.runtime, fixture.farActor.actorId), "re-entry should record the actor as delivered");

    std::optional<bahamut::map::MapRuntimeResult> repeat = fixture.MoveTo(0.0F);
    BAHAMUT_REQUIRE((repeat.has_value() && repeat->clientSends.empty()), "a re-streamed actor should dedup on the next update");
}

TEST_CASE("Map runtime stream prune spares the event actor and the target", "[map][map-runtime-zone]")
{
    RangeOutFixture fixture;
    BAHAMUT_REQUIRE(fixture.Login(), "prune guard login should process");
    bahamut::map::MapSession* session = fixture.runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "prune guard session should exist");

    session->currentEventOwner = fixture.bandActor.actorId;
    session->currentEventName  = "talkDefault";

    std::optional<bahamut::map::MapRuntimeResult> duringEvent = fixture.MoveTo(-40.0F);
    BAHAMUT_REQUIRE((duringEvent.has_value() && CountOpcode(duringEvent->clientSends, bahamut::protocol::MapServerOpcode::RemoveActor) == 0U), "an open event should hold every streamed actor");
    BAHAMUT_REQUIRE(IsActorStreamed(fixture.runtime, fixture.farActor.actorId), "an open event should keep the delivered record");

    session->currentEventOwner = 0;
    session->currentEventName.clear();
    session->currentTarget = fixture.farActor.actorId;

    std::optional<bahamut::map::MapRuntimeResult> targeted = fixture.MoveTo(-41.0F);
    BAHAMUT_REQUIRE((targeted.has_value() && !ContainsOpcodeFromSource(targeted->clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, fixture.farActor.actorId)), "the current target should not be removed");
    BAHAMUT_REQUIRE(IsActorStreamed(fixture.runtime, fixture.farActor.actorId), "the current target should stay delivered");

    session->currentTarget = bahamut::map::kInvalidActorId;

    std::optional<bahamut::map::MapRuntimeResult> released = fixture.MoveTo(-42.0F);
    BAHAMUT_REQUIRE((released.has_value() && ContainsOpcodeFromSource(released->clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, fixture.farActor.actorId)), "a released actor past the removal radius should be removed");
    BAHAMUT_REQUIRE(!IsActorStreamed(fixture.runtime, fixture.farActor.actorId), "a released actor should leave the delivered record");
}

TEST_CASE("Map runtime stream prune spares push box actor", "[map][map-runtime-zone]")
{
    RangeOutFixture                    fixture;
    bahamut::map::ActorEventConditions boxConditions;
    boxConditions.pushWithBoxEventConditions.push_back({ 0x1234U, 0x5678U, "pushDefault", "boxReact", false, true, true });
    fixture.farActor.eventConditions = boxConditions;
    fixture.runtime.SetForcedInstanceActorSpawn({ fixture.farActor, fixture.bandActor });
    BAHAMUT_REQUIRE(fixture.Login(), "push box prune login should process");
    BAHAMUT_REQUIRE(IsActorStreamed(fixture.runtime, fixture.farActor.actorId), "push box prune zone-in should stream the box actor");

    // farActor 70y, past the removal radius.
    std::optional<bahamut::map::MapRuntimeResult> leave = fixture.MoveTo(-40.0F);
    BAHAMUT_REQUIRE((leave.has_value() && !ContainsOpcodeFromSource(leave->clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, fixture.farActor.actorId)), "an actor with a push box condition should not be removed by range");
    BAHAMUT_REQUIRE(IsActorStreamed(fixture.runtime, fixture.farActor.actorId), "an actor with a push box condition should stay delivered");
}

namespace
{

struct KeepListCrossingFixture
{
    bahamut::test::TestChar                characterFixture;
    bahamut::map::ZoneRegistry             zoneRegistry;
    bahamut::map::SeamlessBoundaryRegistry seamlessRegistry;
    bahamut::map::SeededMapRuntime         runtime;

    KeepListCrossingFixture()
    : characterFixture(bahamut::test::TestChar::Create(MakeCharacter()))
    , zoneRegistry(MakeZoneRegistry({ 23001, 24002 }))
    , seamlessRegistry(MakeSeamlessBoundaryRegistry({ MakeBoundary() }))
    , runtime(zoneRegistry)
    {
        runtime.Movement().SetSeamlessBoundaryRegistry(seamlessRegistry);
    }

    static bahamut::map::SeamlessBoundary MakeBoundary()
    {
        bahamut::map::SeamlessBoundary boundary;
        boundary.id       = 19;
        boundary.regionId = 101;
        boundary.zoneId1  = 23001;
        boundary.zoneId2  = 24002;
        boundary.zone1Box = { 0.000, 0.000, 10.000, 10.000 };
        boundary.zone2Box = { 20.000, 20.000, 30.000, 30.000 };
        boundary.mergeBox = { 10.000, 10.000, 20.000, 20.000 };
        return boundary;
    }

    [[nodiscard]] bahamut::map::MapSession* Login()
    {
        PrimeLoggedInRuntime(runtime);
        return runtime.Sessions().GetSession(0x100);
    }

    [[nodiscard]] std::optional<bahamut::map::MapRuntimeResult> Cross()
    {
        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);
        if (!position.has_value())
        {
            return std::nullopt;
        }
        bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *position);
        const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        if (!result.Succeeded() || session == nullptr || session->zoneId != 24002)
        {
            return std::nullopt;
        }
        return result;
    }
};

[[nodiscard]] std::vector<std::uint32_t> BaseCrossingKeepIds()
{
    return { 0x100, bahamut::map::MakeAreaMasterActorId(24002), bahamut::map::kDebugActorId, bahamut::map::kWorldMasterActorId };
}

} // namespace

TEST_CASE("Map runtime seamless keep list chunks a long list", "[map][map-runtime-zone]")
{
    using bahamut::protocol::MapServerOpcode;

    struct Case
    {
        std::size_t                  extraIds;
        std::vector<MapServerOpcode> chunks;
    };

    // Kept 45, 25 and 20 ids, against the retail 45-id shape 0x000A 0x0008 0x0008.
    const std::vector<Case> cases = {
        { 41, { MapServerOpcode::MassDeleteActorX32, MapServerOpcode::MassDeleteActorX11, MapServerOpcode::MassDeleteActorX11 } },
        { 21, { MapServerOpcode::MassDeleteActorX16, MapServerOpcode::MassDeleteActorX11, MapServerOpcode::MassDeleteActorX11 } },
        { 16, { MapServerOpcode::MassDeleteActorX16, MapServerOpcode::MassDeleteActorX11 } },
    };

    for (const Case& keepCase : cases)
    {
        KeepListCrossingFixture   fixture;
        bahamut::map::MapSession* session = fixture.Login();
        BAHAMUT_REQUIRE(session != nullptr, "long keep-list login should process");
        std::vector<std::uint32_t> expectedKeep = BaseCrossingKeepIds();
        for (std::size_t index = 0; index < keepCase.extraIds; ++index)
        {
            const std::uint32_t actorId = 0x4A100000U + static_cast<std::uint32_t>(index);
            session->streamedActorIds.push_back(actorId);
            expectedKeep.push_back(actorId);
        }
        std::sort(expectedKeep.begin(), expectedKeep.end());

        const std::optional<bahamut::map::MapRuntimeResult> crossing = fixture.Cross();
        BAHAMUT_REQUIRE(crossing.has_value(), "long keep-list crossing should process");
        const std::vector<bahamut::protocol::SubPacket>& sends      = crossing->clientSends;
        const std::optional<std::size_t>                 startIndex = FindOpcodeIndex(sends, MapServerOpcode::MassDeleteActorStart);
        bool                                             chunksMatch =
            startIndex.has_value() && sends.size() > *startIndex + keepCase.chunks.size() + 1 &&
            HasOpcode(sends[*startIndex + keepCase.chunks.size() + 1], MapServerOpcode::DeleteAllActors);
        for (std::size_t chunk = 0; chunksMatch && chunk < keepCase.chunks.size(); ++chunk)
        {
            chunksMatch = HasOpcode(sends[*startIndex + 1 + chunk], keepCase.chunks[chunk]);
        }
        BAHAMUT_REQUIRE(chunksMatch, "a long keep list should open with an uncounted block, then counted chunks");
        BAHAMUT_REQUIRE(SeamlessKeepListMassDeleteAt(sends, *startIndex, expectedKeep.size()), "a long keep list should form one complete mass delete");
        BAHAMUT_REQUIRE(DecodeKeepListActorIds(sends) == expectedKeep, "a long keep list should name every kept id exactly once");
    }
}

TEST_CASE("Map runtime seamless keep list despawns retainer keeps wait and director", "[map][map-runtime-zone]")
{
    constexpr std::uint32_t kRetainerActorId      = 0x4A200001U;
    constexpr std::uint32_t kWaitOwnerActorId     = 0x4A200002U;
    constexpr std::uint32_t kLoginDirectorActorId = 0x66080001U;

    KeepListCrossingFixture   fixture;
    bahamut::map::MapSession* session = fixture.Login();
    BAHAMUT_REQUIRE(session != nullptr, "keep-list owner login should process");
    bahamut::map::RetainerMeetingRetainerState retainer;
    retainer.actorId                = kRetainerActorId;
    session->currentSpawnedRetainer = retainer;
    session->sentRetainerSpawn      = true;
    bahamut::map::MapEventCoroutineWait wait;
    wait.eventOwner               = kWaitOwnerActorId;
    wait.waitKind                 = bahamut::map::MapCoroutineWaitKind::Signal;
    wait.signalName               = "keepListSignal";
    session->eventCoroutineWait   = wait;
    session->loginDirectorActorId = kLoginDirectorActorId;

    const std::optional<bahamut::map::MapRuntimeResult> crossing = fixture.Cross();
    BAHAMUT_REQUIRE(crossing.has_value(), "keep-list owner crossing should process");
    const std::vector<std::uint32_t> keepIds = DecodeKeepListActorIds(crossing->clientSends);

    // A summoned retainer despawns on zone change, so the crossing despawns it
    // instead of keeping it streamed in.
    BAHAMUT_REQUIRE(!std::ranges::binary_search(keepIds, kRetainerActorId), "the keep list should not name a despawned summoned retainer");
    BAHAMUT_REQUIRE(!session->currentSpawnedRetainer.has_value(), "the crossing should clear the summoned retainer binding");
    BAHAMUT_REQUIRE(std::ranges::binary_search(keepIds, kWaitOwnerActorId), "the keep list should name a parked coroutine's event owner");
    BAHAMUT_REQUIRE(std::ranges::binary_search(keepIds, kLoginDirectorActorId), "the keep list should name the login director");
}

TEST_CASE("Map runtime seamless boundary is skipped in a private area", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.currentPrivateArea          = "PrivateAreaMasterPast";
    character.currentPrivateAreaType      = 1;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition startZone       = MakeZone(23001, "sea0Field01");
    startZone.regionId                           = 101;
    bahamut::map::ZoneDefinition destinationZone = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                     = 101;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, 25.0F, 5.0F, 25.0F, 1.5F, 2);

    BAHAMUT_REQUIRE((login.has_value() && position.has_value()), "private-area seamless packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *position });
    BAHAMUT_REQUIRE(bytes.has_value(), "private-area seamless stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "private-area seamless stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "a private-area session landing in a public boundary box should not change zone");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetMap) == 0, "a private-area session should not receive a seamless zone-change SetMap");
}

TEST_CASE("Map runtime seamless boundary sweeps a tunneling crossing", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition startZone       = MakeZone(23001, "sea0Field01");
    startZone.regionId                           = 101;
    bahamut::map::ZoneDefinition destinationZone = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                     = 101;
    (void)zoneRegistry.AddZone(std::move(startZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));

    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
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

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "tunneling crossing login packet should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "tunneling crossing login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "tunneling crossing login should process");

    const auto sendPosition =
        [&runtime](float x, float z) -> std::optional<bahamut::map::MapRuntimeResult>
    {
        std::optional<bahamut::protocol::SubPacket> position =
            BuildPositionUpdatePacket(0x100, x, 5.0F, z, 1.5F, 2);
        std::optional<std::vector<std::uint8_t>> bytes =
            position.has_value() ? MakeStream({ *position }) : std::nullopt;
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        return runtime.ProcessClientPacketStream(*bytes);
    };

    std::optional<bahamut::map::MapRuntimeResult> approach = sendPosition(15.0F, 35.0F);
    BAHAMUT_REQUIRE((approach.has_value() && approach->Succeeded()), "the approach sample should process");
    BAHAMUT_REQUIRE((approach.has_value() && approach->clientSends.empty()), "the approach sample should not cross any boundary box");

    std::optional<bahamut::map::MapRuntimeResult> tunnel  = sendPosition(35.0F, 25.0F);
    const bahamut::map::MapSession*               session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((tunnel.has_value() && tunnel->Succeeded()), "the tunneling sample should process");

    const bool hasDestinationSetMap = std::any_of(
        tunnel->clientSends.begin(),
        tunnel->clientSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMap) &&
                   ReadUInt32At(packet.payload, 0x04) == 24002;
        });

    BAHAMUT_REQUIRE(hasDestinationSetMap, "a tunneling crossing should still send the seamless zone-change SetMap");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "a tunneling crossing should update session zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character->currentZoneId == 24002), "a tunneling crossing should update character zone");
}

// The arrival spawn type travels from the row, so the engine names no literal;
// these cases name their own expectation.
static constexpr std::uint16_t kExpectedZoneLineSpawnType = 15;

// The zone-line road crossings below share one fixture shape: two zones in
// different regions, so no seamless boundary row could express the pair.
static bahamut::map::ZoneRegistry MakeZoneLineZoneRegistry()
{
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition sourceZone      = MakeZone(23001, "sea0Field01");
    sourceZone.regionId                          = 101;
    bahamut::map::ZoneDefinition destinationZone = MakeZone(24002, "sea0Field02");
    destinationZone.regionId                     = 102;
    (void)zoneRegistry.AddZone(std::move(sourceZone));
    (void)zoneRegistry.AddZone(std::move(destinationZone));
    return zoneRegistry;
}

static bahamut::map::ZoneLine MakeOutboundZoneLine()
{
    bahamut::map::ZoneLine line;
    line.id                  = 1;
    line.sourceZoneId        = 23001;
    line.sourceBox           = { 0.000, 0.000, 10.000, 10.000 };
    line.heightMin           = -5.0;
    line.heightMax           = 5.0;
    line.destinationZoneId   = 24002;
    line.spawnType           = kExpectedZoneLineSpawnType;
    line.destinationX        = 100.000;
    line.destinationY        = 1.000;
    line.destinationZ        = 100.000;
    line.destinationRotation = 0.500;
    line.lateralSpread       = 0.0;
    return line;
}

static bahamut::map::ZoneLine MakeReturnZoneLine()
{
    bahamut::map::ZoneLine line;
    line.id                  = 2;
    line.sourceZoneId        = 24002;
    line.sourceBox           = { 95.000, 95.000, 105.000, 105.000 };
    line.heightMin           = -5.0;
    line.heightMax           = 5.0;
    line.destinationZoneId   = 23001;
    line.spawnType           = kExpectedZoneLineSpawnType;
    line.destinationX        = -50.000;
    line.destinationY        = 2.000;
    line.destinationZ        = -50.000;
    line.destinationRotation = 1.250;
    line.lateralSpread       = 0.0;
    return line;
}

// The zone-line sweep borrows the previous sample ApplySeamlessBoundaryCheck
// owns, and that write sits past the registry's own null check, so every
// fixture installs a seamless registry even when it holds no rows.
struct ZoneLineFixture
{
    bahamut::map::ZoneRegistry             zoneRegistry = MakeZoneLineZoneRegistry();
    bahamut::map::SeamlessBoundaryRegistry seamlessRegistry =
        MakeSeamlessBoundaryRegistry({});
    bahamut::map::ZoneLineRegistry                zoneLineRegistry;
    std::optional<bahamut::map::SeededMapRuntime> runtime;

    void Install(std::vector<bahamut::map::ZoneLine> lines)
    {
        zoneLineRegistry = MakeZoneLineRegistry(std::move(lines));
        runtime.emplace(zoneRegistry);
        runtime->Movement().SetSeamlessBoundaryRegistry(seamlessRegistry);
        runtime->Movement().SetZoneLineRegistry(zoneLineRegistry);
    }
};

// A live player on the road has already answered its arrival bundle, and the
// evaluator refuses to fire while one is pending.
static bool LoginAndAcknowledgeZoneIn(bahamut::map::MapRuntime& runtime)
{
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> acknowledge =
        BuildZoneInCompletePacket(0x100, 1);
    if (!login.has_value() || !acknowledge.has_value())
    {
        return false;
    }

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *acknowledge });
    if (!bytes.has_value())
    {
        return false;
    }

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    return result.Succeeded() && session != nullptr && !session->pendingZoneIn.has_value();
}

// The very first arrival of a session is pending with an arrival count of one,
// which the position handler's own drop guard does not cover, so only the
// evaluator's own pending guard stands between it and a second crossing.
static bool LoginWithoutAcknowledgingZoneIn(bahamut::map::MapRuntime& runtime)
{
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    if (!login.has_value())
    {
        return false;
    }

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    if (!bytes.has_value())
    {
        return false;
    }

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    return result.Succeeded() && session != nullptr && session->pendingZoneIn.has_value() &&
           session->zoneInArrivalCount == 1 && !session->updatesLocked;
}

static std::optional<bahamut::map::MapRuntimeResult> SendZoneLinePosition(
    bahamut::map::MapRuntime& runtime,
    float                     x,
    float                     y,
    float                     z)
{
    std::optional<bahamut::protocol::SubPacket> position =
        BuildPositionUpdatePacket(0x100, x, y, z, 1.5F, 2);
    std::optional<std::vector<std::uint8_t>> bytes =
        position.has_value() ? MakeStream({ *position }) : std::nullopt;
    if (!bytes.has_value())
    {
        return std::nullopt;
    }

    return runtime.ProcessClientPacketStream(*bytes);
}

static std::size_t CountSelfOpcode(
    const std::vector<bahamut::protocol::SubPacket>& sends,
    bahamut::protocol::MapServerOpcode               opcode)
{
    return static_cast<std::size_t>(std::count_if(
        sends.begin(),
        sends.end(),
        [&](const bahamut::protocol::SubPacket& send)
        {
            return HasOpcode(send, opcode) && send.header.sourceId == 0x100;
        }));
}

TEST_CASE("Map runtime zone line dispatches loading screen zone in", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "zone-line login should process and be acknowledged");

    std::optional<bahamut::map::MapRuntimeResult> crossing =
        SendZoneLinePosition(*fixture.runtime, 5.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((crossing.has_value() && crossing->Succeeded()), "the zone-line crossing sample should process");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);
    const bahamut::map::ZoneLine    line    = MakeOutboundZoneLine();

    BAHAMUT_REQUIRE((session != nullptr && session->pendingZoneIn.has_value()), "a zone-line crossing should await the client's arrival acknowledgement");
    BAHAMUT_REQUIRE((session != nullptr && session->pendingZoneIn.has_value() && session->pendingZoneIn->zoneId == 24002), "a zone-line crossing should await the destination zone");
    BAHAMUT_REQUIRE((session != nullptr && session->pendingZoneIn.has_value() && session->pendingZoneIn->spawnType == kExpectedZoneLineSpawnType), "a zone-line crossing should carry the row's spawn type");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "a cross-region zone line should change the session zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->position.x == line.destinationX), "a zone-line arrival should land on the row's x");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->position.y == line.destinationY), "a zone-line arrival should land on the row's y");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->position.z == line.destinationZ), "a zone-line arrival should land on the row's z");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->position.rotation == line.destinationRotation), "a zone-line arrival should face the row's rotation");
    BAHAMUT_REQUIRE((session != nullptr && session->lastZoneLineId == line.id), "a zone-line crossing should record the fired row");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneLineCrossCount == 1), "a zone-line crossing should count once");
    BAHAMUT_REQUIRE((session != nullptr && !session->seamlessHasLastSample), "a fired row should end the position pass before the seamless sample is taken");
    BAHAMUT_REQUIRE(CountSelfOpcode(crossing->zoneInClientSends, bahamut::protocol::MapServerOpcode::SetActorPosition) >= 1, "a zone-line arrival should reposition the arriving player, unlike a seamless flip");
}

TEST_CASE("Map runtime zone line returns the player to the origin zone", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine(), MakeReturnZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "zone-line reverse login should process and be acknowledged");

    std::optional<bahamut::map::MapRuntimeResult> outbound =
        SendZoneLinePosition(*fixture.runtime, 5.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((outbound.has_value() && outbound->Succeeded()), "the outbound zone-line sample should process");

    std::optional<bahamut::protocol::SubPacket> acknowledge =
        BuildZoneInCompletePacket(0x100, 2);
    std::optional<std::vector<std::uint8_t>> acknowledgeBytes =
        acknowledge.has_value() ? MakeStream({ *acknowledge }) : std::nullopt;
    BAHAMUT_REQUIRE(acknowledgeBytes.has_value(), "the outbound arrival acknowledgement should build");
    bahamut::map::MapRuntimeResult acknowledged =
        fixture.runtime->ProcessClientPacketStream(*acknowledgeBytes);
    BAHAMUT_REQUIRE(acknowledged.Succeeded(), "the outbound arrival acknowledgement should process");

    std::optional<bahamut::map::MapRuntimeResult> inbound =
        SendZoneLinePosition(*fixture.runtime, 100.0F, 0.0F, 100.0F);
    BAHAMUT_REQUIRE((inbound.has_value() && inbound->Succeeded()), "the return zone-line sample should process");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);
    const bahamut::map::ZoneLine    line    = MakeReturnZoneLine();

    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "the return zone line should resolve back to the origin zone");
    BAHAMUT_REQUIRE((session != nullptr && session->lastZoneLineId == line.id), "the return crossing should record its own row");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneLineCrossCount == 2), "the return crossing should count a second crossing");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->position.x == line.destinationX), "the return arrival should land on the return row's x");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->position.z == line.destinationZ), "the return arrival should land on the return row's z");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->position.rotation == line.destinationRotation), "the return arrival should face the return row's rotation");
}

TEST_CASE("Map runtime zone line emits overland change state", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "zone-line fade login should process and be acknowledged");

    std::optional<bahamut::map::MapRuntimeResult> crossing =
        SendZoneLinePosition(*fixture.runtime, 5.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((crossing.has_value() && crossing->Succeeded()), "the zone-line fade sample should process");
    BAHAMUT_REQUIRE((crossing.has_value() && !crossing->zoneInDispatchIntents.empty()), "the zone-line arrival should dispatch zone-in intents");

    BAHAMUT_REQUIRE(crossing->zoneInDispatchIntents[0].kind == bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet, "a zone-line arrival should open its dispatch with the _0xE2 cleanup");
    BAHAMUT_REQUIRE(crossing->zoneInDispatchIntents[0].argument == bahamut::map::kOverlandZoneLineChangeState, "a zone-line arrival should carry the overland change state, not the duty-teleport one");
}

// The return crossing lands in the zone the client left last, whose geometry it
// still holds, so it takes the wipe-and-reload recipe where the outbound
// crossing into a fresh load keeps the row's state and the keep-list mass delete.
TEST_CASE("Map runtime zone line return reloads held geometry", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine(), MakeReturnZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "zone-line return-reload login should process and be acknowledged");

    const auto hasIntent =
        [](const std::vector<bahamut::map::ZoneInDispatchIntent>& intents,
           bahamut::map::ZoneInDispatchIntentKind                 kind)
    {
        return std::any_of(
            intents.begin(),
            intents.end(),
            [&](const bahamut::map::ZoneInDispatchIntent& intent)
            {
                return intent.kind == kind;
            });
    };

    std::optional<bahamut::map::MapRuntimeResult> outbound =
        SendZoneLinePosition(*fixture.runtime, 5.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((outbound.has_value() && outbound->Succeeded()), "the outbound zone-line sample should process");
    BAHAMUT_REQUIRE((outbound.has_value() && !outbound->zoneInDispatchIntents.empty()), "the outbound zone-line crossing should dispatch zone-in intents");

    const std::vector<bahamut::map::ZoneInDispatchIntent> outboundIntents =
        outbound->zoneInDispatchIntents;

    std::optional<bahamut::protocol::SubPacket> acknowledge =
        BuildZoneInCompletePacket(0x100, 2);
    std::optional<std::vector<std::uint8_t>> acknowledgeBytes =
        acknowledge.has_value() ? MakeStream({ *acknowledge }) : std::nullopt;
    BAHAMUT_REQUIRE(acknowledgeBytes.has_value(), "the outbound arrival acknowledgement should build");
    bahamut::map::MapRuntimeResult acknowledged =
        fixture.runtime->ProcessClientPacketStream(*acknowledgeBytes);
    BAHAMUT_REQUIRE(acknowledged.Succeeded(), "the outbound arrival acknowledgement should process");

    std::optional<bahamut::map::MapRuntimeResult> inbound =
        SendZoneLinePosition(*fixture.runtime, 100.0F, 0.0F, 100.0F);
    BAHAMUT_REQUIRE((inbound.has_value() && inbound->Succeeded()), "the return zone-line sample should process");
    BAHAMUT_REQUIRE((inbound.has_value() && inbound->zoneInDispatchIntents.size() > 1), "the return zone-line crossing should dispatch zone-in intents");

    const std::vector<bahamut::map::ZoneInDispatchIntent>& returnIntents =
        inbound->zoneInDispatchIntents;
    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(outboundIntents[0].kind == bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet, "the outbound zone-line crossing should open with the _0xE2 cleanup, no upfront wipe");
    BAHAMUT_REQUIRE(outboundIntents[0].argument == bahamut::map::kOverlandZoneLineChangeState, "the outbound zone-line crossing should carry the row's overland change state");
    BAHAMUT_REQUIRE(hasIntent(outboundIntents, bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete), "the outbound zone-line crossing should mass delete the keep list");
    BAHAMUT_REQUIRE(returnIntents[0].kind == bahamut::map::ZoneInDispatchIntentKind::DeleteAllActorsPacket, "the return zone-line crossing should wipe all actors first");
    BAHAMUT_REQUIRE(returnIntents[1].kind == bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet, "the return zone-line crossing should follow the wipe with the _0xE2");
    BAHAMUT_REQUIRE(returnIntents[1].argument == bahamut::map::kContentTransferZoneChangeState, "the return zone-line crossing should carry the 0x10 reload state, not the row's");
    BAHAMUT_REQUIRE((!hasIntent(returnIntents, bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorStartPacket) && !hasIntent(returnIntents, bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorExemptChunkPacket) && !hasIntent(returnIntents, bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorEndPacket) && !hasIntent(returnIntents, bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete)), "the return zone-line crossing should not mass delete a keep list");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "the return zone-line crossing should land back in the origin zone");
    BAHAMUT_REQUIRE((session != nullptr && session->previousZoneId == 24002), "the return zone-line crossing should record the zone it left as the previous one");
}

// A login onto a pending destination dispatches its first arrival while the
// saved zone is still the character's current one, and the client never showed
// that zone, so the first transfer into it is a fresh load rather than a return.
TEST_CASE("Map runtime login onto destination records no previous zone", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore character = MakeCharacter(23001);
    character.destinationZoneId           = 24002;
    character.destinationSpawnType        = 3;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeReturnZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "destination login should process and be acknowledged");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "a login onto a pending destination should arrive in the destination");
    BAHAMUT_REQUIRE((session != nullptr && session->previousZoneId == 0), "a login onto a pending destination should record no previous zone");

    std::optional<bahamut::map::MapRuntimeResult> crossing =
        SendZoneLinePosition(*fixture.runtime, 100.0F, 0.0F, 100.0F);
    BAHAMUT_REQUIRE((crossing.has_value() && crossing->Succeeded()), "the zone-line sample into the saved zone should process");
    BAHAMUT_REQUIRE((crossing.has_value() && !crossing->zoneInDispatchIntents.empty()), "the zone-line crossing into the saved zone should dispatch zone-in intents");

    const std::vector<bahamut::map::ZoneInDispatchIntent>& intents               = crossing->zoneInDispatchIntents;
    const bool                                             hasKeepListMassDelete = std::any_of(
        intents.begin(),
        intents.end(),
        [](const bahamut::map::ZoneInDispatchIntent& intent)
        {
            return intent.kind == bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete;
        });
    session = fixture.runtime->Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(intents[0].kind == bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet, "the first transfer into a login's saved zone should open with the _0xE2 cleanup, no upfront wipe");
    BAHAMUT_REQUIRE(intents[0].argument == bahamut::map::kOverlandZoneLineChangeState, "the first transfer into a login's saved zone should carry the row's overland change state");
    BAHAMUT_REQUIRE(hasKeepListMassDelete, "the first transfer into a login's saved zone should mass delete the keep list");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "the crossing should land in the login's saved zone");
    BAHAMUT_REQUIRE((session != nullptr && session->previousZoneId == 24002), "a crossing after the first arrival should record the zone it left");
}

TEST_CASE("Map runtime zone line ignores height band miss", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "zone-line height-band login should process and be acknowledged");

    std::optional<bahamut::map::MapRuntimeResult> overhead =
        SendZoneLinePosition(*fixture.runtime, 5.0F, 50.0F, 5.0F);
    BAHAMUT_REQUIRE((overhead.has_value() && overhead->Succeeded()), "the overhead sample should process");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "a sample above the row's height band should not change zone");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneLineCrossCount == 0), "a sample above the row's height band should not count a crossing");
    BAHAMUT_REQUIRE(overhead->zoneInPlans.empty(), "a sample above the row's height band should not plan an arrival");
    BAHAMUT_REQUIRE((CountOpcode(overhead->clientSends, bahamut::protocol::MapServerOpcode::SetMap) == 0 && CountOpcode(overhead->zoneInClientSends, bahamut::protocol::MapServerOpcode::SetMap) == 0), "a sample above the row's height band should send no SetMap");
}

TEST_CASE("Map runtime zone line sweeps a tunneling crossing", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "zone-line sweep login should process and be acknowledged");

    // The approach records the previous sample the sweep needs; without it the
    // far sample would take the point-only path and pass for the wrong reason.
    std::optional<bahamut::map::MapRuntimeResult> approach =
        SendZoneLinePosition(*fixture.runtime, -15.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((approach.has_value() && approach->Succeeded()), "the approach sample should process");
    BAHAMUT_REQUIRE((approach.has_value() && approach->zoneInPlans.empty()), "the approach sample should not enter the box");

    std::optional<bahamut::map::MapRuntimeResult> tunnel =
        SendZoneLinePosition(*fixture.runtime, 25.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((tunnel.has_value() && tunnel->Succeeded()), "the tunneling sample should process");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "a segment crossing the box between samples should still change zone");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneLineCrossCount == 1), "a tunneling crossing should count once");
    BAHAMUT_REQUIRE(tunnel->zoneInPlans.size() == 1, "a tunneling crossing should plan one arrival");
}

TEST_CASE("Map runtime zone line is skipped in a private area", "[map][map-runtime-zone]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.currentPrivateArea          = "PrivateAreaMasterPast";
    character.currentPrivateAreaType      = 1;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "private-area zone-line login should process and be acknowledged");

    std::optional<bahamut::map::MapRuntimeResult> inside =
        SendZoneLinePosition(*fixture.runtime, 5.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((inside.has_value() && inside->Succeeded()), "the private-area sample should process");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "a private-area session inside a public zone-line box should not change zone");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneLineCrossCount == 0), "a private-area session should not count a zone-line crossing");
    BAHAMUT_REQUIRE(inside->zoneInPlans.empty(), "a private-area session should not plan a zone-line arrival");
    BAHAMUT_REQUIRE((CountOpcode(inside->clientSends, bahamut::protocol::MapServerOpcode::SetMap) == 0 && CountOpcode(inside->zoneInClientSends, bahamut::protocol::MapServerOpcode::SetMap) == 0), "a private-area session should receive no zone-line SetMap");
}

TEST_CASE("Map runtime zone line does not fire while pending", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine() });
    BAHAMUT_REQUIRE(LoginAndAcknowledgeZoneIn(*fixture.runtime), "zone-line pending login should process and be acknowledged");

    std::optional<bahamut::protocol::SubPacket> first =
        BuildPositionUpdatePacket(0x100, 5.0F, 0.0F, 5.0F, 1.5F, 2);
    std::optional<bahamut::protocol::SubPacket> second =
        BuildPositionUpdatePacket(0x100, 6.0F, 0.0F, 6.0F, 1.5F, 2);
    std::optional<std::vector<std::uint8_t>> bytes =
        first.has_value() && second.has_value() ? MakeStream({ *first, *second }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "the paired zone-line samples should build");

    bahamut::map::MapRuntimeResult result =
        fixture.runtime->ProcessClientPacketStream(*bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "the paired zone-line samples should process");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.zoneInPlans.size() == 1, "two samples inside the box before the acknowledgement should plan one arrival");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneLineCrossCount == 1), "a second sample before the acknowledgement should not re-fire the row");
    BAHAMUT_REQUIRE((session != nullptr && session->pendingZoneIn.has_value() && session->pendingZoneIn->zoneId == 24002), "the pending arrival should still name the first crossing's destination");
}

TEST_CASE("Map runtime zone line does not fire before first acknowledgement", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    ZoneLineFixture                                           fixture;
    fixture.Install({ MakeOutboundZoneLine() });
    BAHAMUT_REQUIRE(LoginWithoutAcknowledgingZoneIn(*fixture.runtime), "the unacknowledged login should leave one pending arrival with updates unlocked");

    std::optional<bahamut::map::MapRuntimeResult> inside =
        SendZoneLinePosition(*fixture.runtime, 5.0F, 0.0F, 5.0F);
    BAHAMUT_REQUIRE((inside.has_value() && inside->Succeeded()), "the sample inside the box should process");

    const bahamut::map::MapSession* session = fixture.runtime->Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(inside->zoneInPlans.empty(), "a sample inside the box before the login arrival is answered should plan no arrival");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneLineCrossCount == 0), "a sample inside the box before the login arrival is answered should not fire the row");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "a sample inside the box before the login arrival is answered should not change zone");
    BAHAMUT_REQUIRE((session != nullptr && session->pendingZoneIn.has_value() && session->pendingZoneIn->zoneId == 23001), "the login arrival should still be the pending one");
}

TEST_CASE("Map runtime moves player within zone", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "runtime same-zone move setup packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "runtime same-zone move login stream should build");

    bahamut::map::MapRuntimeResult loginResult =
        RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "runtime same-zone move setup should login player");

    bahamut::map::CharacterPosition position;
    position.x        = 101.500;
    position.y        = 202.250;
    position.z        = -303.750;
    position.rotation = 1.750;

    bahamut::map::SameZoneMoveRuntimeResult result =
        runtime.Movement().MovePlayerWithinZone(0x100, position);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime same-zone move should succeed");
    BAHAMUT_REQUIRE(result.plan.entries.size() == 5, "runtime same-zone move should keep action order");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "runtime same-zone move should expose packet sends only");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xE2), "runtime same-zone move should send _0xE2 control packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::SetActorPosition), "runtime same-zone move should send SetActorPosition teleport");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime same-zone move should keep session character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.x == 101.5), "runtime same-zone move should update session x");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.y == 202.25), "runtime same-zone move should update session y");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.z == -303.75), "runtime same-zone move should update session z");
    BAHAMUT_REQUIRE((session != nullptr && session->character->position.rotation == 1.75), "runtime same-zone move should update session rotation");
    BAHAMUT_REQUIRE((session != nullptr && !session->updatesLocked), "runtime same-zone move should leave updates unlocked");
    BAHAMUT_REQUIRE((session != nullptr && session->updatesUnlockCount == 2), "runtime same-zone move should record one extra update unlock");
    BAHAMUT_REQUIRE((session != nullptr && session->instanceUpdateCount == 3), "runtime same-zone move should record one extra instance update");
    BAHAMUT_REQUIRE((session != nullptr && !session->lastInstanceUpdateForced), "runtime same-zone move instance update should not be forced");
    BAHAMUT_REQUIRE((player != nullptr && player->position.x == 101.5), "runtime same-zone move should update live player x");
    BAHAMUT_REQUIRE((player != nullptr && player->position.y == 202.25), "runtime same-zone move should update live player y");
    BAHAMUT_REQUIRE((player != nullptr && player->position.z == -303.75), "runtime same-zone move should update live player z");
    BAHAMUT_REQUIRE((player != nullptr && player->position.rotation == 1.75), "runtime same-zone move should update live player rotation");
    BAHAMUT_REQUIRE(runtime.Players().ZonePlayerCount(23001) == 1, "runtime same-zone move should preserve zone membership");
}

TEST_CASE("Map runtime drops stale same zone move samples", "[map][map-runtime-zone]")
{
    for (const bool withZoneLine : { false, true })
    {
        SeamlessPeerFixture            fixture;
        bahamut::map::ZoneLineRegistry lines;
        if (withZoneLine)
        {
            bahamut::map::ZoneLine line = MakeOutboundZoneLine();
            line.sourceBox              = { 20.000, 20.000, 30.000, 30.000 };
            lines                       = MakeZoneLineRegistry({ line });
        }
        fixture.runtime.Movement().SetZoneLineRegistry(lines);
        BAHAMUT_REQUIRE((fixture.Establish() && fixture.Knows(0x200U, 0x100U)), "stale same-zone sample setup should establish a ready peer");

        bahamut::map::MapSession* session = fixture.runtime.Sessions().GetSession(0x100U);
        REQUIRE(session != nullptr);
        session->moveState = 2U;
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200U));
        const auto move = fixture.runtime.Movement().MovePlayerWithinZone(
            0x100U, bahamut::map::CharacterPosition{ -5.000, 0.000, -5.000, 0.500 });
        const bahamut::map::MapPlayer* player = fixture.runtime.Players().GetPlayer(0x100U);
        BAHAMUT_REQUIRE((move.Succeeded() && session != nullptr && session->character.has_value() && session->pendingReposition.has_value() && player != nullptr), "same-zone reposition should keep a guarded landing");
        BAHAMUT_REQUIRE(fixture.Knows(0x200U, 0x100U), "the peer should still know the repositioned player");
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100U));
        const auto warpPeer = fixture.runtime.ProcessDrainPendingSends(0x200U);
        BAHAMUT_REQUIRE(ContainsOpcodeFromSource(warpPeer.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U), "the ready peer should receive the authoritative warp movement");
        std::vector<bahamut::protocol::SubPacket> warpMoves;
        std::copy_if(warpPeer.clientSends.begin(), warpPeer.clientSends.end(), std::back_inserter(warpMoves), [](const auto& packet)
                     {
                         return packet.header.sourceId == 0x100U &&
                                (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorPosition) ||
                                 HasOpcode(packet, bahamut::protocol::MapServerOpcode::MoveActorToPosition));
                     });
        REQUIRE(warpMoves.size() == 2U);
        CHECK(HasOpcode(warpMoves[0], bahamut::protocol::MapServerOpcode::SetActorPosition));
        CHECK(ReadUInt32At(warpMoves[0].payload, 0x04) == 0x100U);
        CHECK(ReadUInt32At(warpMoves[0].payload, 0x24) == 0U);
        CHECK(HasOpcode(warpMoves[1], bahamut::protocol::MapServerOpcode::MoveActorToPosition));
        CHECK(ReadUInt16At(warpMoves[1].payload, 0x18) == 0U);
        for (const auto& packet : warpMoves)
        {
            CHECK(ReadFloat32At(packet.payload, 0x08) == -5.0F);
            CHECK(ReadFloat32At(packet.payload, 0x0C) == 0.0F);
            CHECK(ReadFloat32At(packet.payload, 0x10) == -5.0F);
            CHECK(ReadFloat32At(packet.payload, 0x14) == 0.5F);
        }
        const std::uint64_t timestamp = session->positionUpdateTimestamp;
        const std::uint16_t moveState = session->moveState;
        const std::uint64_t expiry    = session->pendingReposition->expiresAtMillis;
        const auto          streamed  = session->streamedActorIds;
        const auto          known     = session->knownPlayerActorIds;

        // This source-side sample would enter the active crossing bounds if accepted.
        const auto stale     = fixture.Move(0x100U, 25.000F);
        const auto stalePeer = fixture.runtime.ProcessDrainPendingSends(0x200U);
        BAHAMUT_REQUIRE((stale.Succeeded() && stale.events.size() == 1U && stale.events.front().action == bahamut::map::MapSessionAction::PositionRejected), "late source-side packet should report PositionRejected");
        BAHAMUT_REQUIRE((session->character->position.x == -5.000 && session->character->position.y == 0.000 && session->character->position.z == -5.000 && session->character->position.rotation == 0.500 && session->positionUpdateTimestamp == timestamp && session->moveState == moveState), "late source-side packet should leave all session movement state at the landing");
        BAHAMUT_REQUIRE((player->position.x == -5.000 && player->position.y == 0.000 && player->position.z == -5.000 && player->position.rotation == 0.500), "late source-side packet should keep the live player at the landing");
        BAHAMUT_REQUIRE((session->pendingReposition.has_value() && session->pendingReposition->expiresAtMillis == expiry), "late source-side packet should not renew the stale-sample deadline");
        BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(stalePeer.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U), "late source-side packet should send no movement to the ready peer");
        BAHAMUT_REQUIRE((stale.clientSends.empty() && stale.zoneInPlans.empty() && session->zoneId == 23001U && session->zoneLineCrossCount == 0U && session->seamlessZoneChangeCount == 0U && !session->seamlessHasLastSample && session->streamedActorIds == streamed && session->knownPlayerActorIds == known), "late source-side packet should skip crossing streaming and visibility effects");

        const auto confirmed     = fixture.Move(0x100U, -4.000F);
        const auto confirmedPeer = fixture.runtime.ProcessDrainPendingSends(0x200U);
        BAHAMUT_REQUIRE((confirmed.Succeeded() && confirmed.events.size() == 1U && confirmed.events.front().action == bahamut::map::MapSessionAction::PositionUpdated), "destination-side packet should report PositionUpdated");
        BAHAMUT_REQUIRE((!session->pendingReposition.has_value() && session->character->position.x == -4.000 && session->character->position.y == 0.000 && session->character->position.z == -4.000 && session->character->position.rotation == 0.000 && session->moveState == 2U && session->positionUpdateTimestamp == 0x1122334455667788ULL && player->position.x == -4.000 && player->position.y == 0.000 && player->position.z == -4.000 && player->position.rotation == 0.000 && session->seamlessHasLastSample), "destination-side packet should confirm and update both position owners normally");
        BAHAMUT_REQUIRE(ContainsOpcodeFromSource(confirmedPeer.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U), "destination-side packet should broadcast movement to the ready peer");
        CHECK_FALSE(ContainsOpcodeFromSource(confirmedPeer.clientSends, bahamut::protocol::MapServerOpcode::SetActorPosition, 0x100U));

        // A move to the current position is not a warp.
        REQUIRE(fixture.runtime.Movement().MovePlayerWithinZone(0x100U, session->character->position).Succeeded());
        const auto heldPeer = fixture.runtime.ProcessDrainPendingSends(0x200U);
        CHECK(ContainsOpcodeFromSource(heldPeer.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U));
        CHECK_FALSE(ContainsOpcodeFromSource(heldPeer.clientSends, bahamut::protocol::MapServerOpcode::SetActorPosition, 0x100U));

        // A real zone-in, even back into the same zone, ends the guard.
        const auto rearmed = fixture.runtime.Movement().MovePlayerWithinZone(
            0x100U, bahamut::map::CharacterPosition{ 8.000, 0.000, 8.000, 0.000 });
        BAHAMUT_REQUIRE((rearmed.Succeeded() && session->pendingReposition.has_value()), "a second same-zone move should guard its landing");
        bahamut::map::MapRuntimeResult zoneIn;
        BAHAMUT_REQUIRE((fixture.runtime.Movement().ChangePlayerZone(zoneIn, 0x100U, 23001U, session->character->position, 0U, std::nullopt, 0U) && !session->pendingReposition.has_value()), "a zone-in should clear the same-zone landing guard");
    }
}

TEST_CASE("Map runtime stages position when player registry update fails", "[map][map-runtime-zone]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("same-zone registry failure setup should login player");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "same-zone registry failure setup should keep character");

    bahamut::map::MapSession mismatchedRegistrySession = *session;
    mismatchedRegistrySession.character->id            = 0x999;
    bahamut::map::ZoneInPlan mismatchedRegistryPlan;
    mismatchedRegistryPlan.sessionId   = session->sessionId;
    mismatchedRegistryPlan.characterId = mismatchedRegistrySession.character->id;
    mismatchedRegistryPlan.zoneId      = session->character->currentZoneId;
    BAHAMUT_REQUIRE(runtime.Players().AddOrMovePlayer(mismatchedRegistrySession, mismatchedRegistryPlan).Succeeded(), "same-zone registry failure setup should replace the indexed character");

    const bahamut::map::SameZoneMoveRuntimeResult move =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 77.000, 0.000, 0.000, 0.000 });
    const std::size_t                          beforeFlush = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult flush       = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       calls       = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE((!move.Succeeded() && move.error == bahamut::map::SameZoneMoveRuntimeError::ApplyFailed && move.sameZoneMoveApplyError == bahamut::map::SameZoneMoveApplyError::PlayerRegistryFailed), "same-zone registry failure should report the rejected index update");
    BAHAMUT_REQUIRE(session->character->position.x == 77.0, "same-zone registry failure should keep the in-memory position");
    BAHAMUT_REQUIRE((flush.Succeeded() && calls.size() == beforeFlush + 1), "same-zone registry failure should retain the moved position for flush");
    BAHAMUT_REQUIRE((!calls.empty() && calls.back().characterId == 0x100 && calls.back().positionX == 77.000), "same-zone registry failure flush should save the mutated snapshot");
}

TEST_CASE("Map runtime rejects same zone move without session", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::map::SameZoneMoveRuntimeResult result =
        runtime.Movement().MovePlayerWithinZone(0x999, {});

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime same-zone move should reject missing session");
    BAHAMUT_REQUIRE(result.error == bahamut::map::SameZoneMoveRuntimeError::MissingSession, "runtime same-zone move should report missing session");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime same-zone move should not send packets without a session");
    BAHAMUT_REQUIRE(result.plan.entries.empty(), "runtime same-zone move should not plan without a session");
}

TEST_CASE("Map runtime rejects same zone move plan failure", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001, 24002 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "runtime same-zone move failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "runtime same-zone move failure login stream should build");

    bahamut::map::MapRuntimeResult loginResult =
        RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "runtime same-zone move failure setup should login");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime same-zone move failure setup should keep character");

    session->character->currentZoneId = 24002;
    bahamut::map::SameZoneMoveRuntimeResult result =
        runtime.Movement().MovePlayerWithinZone(0x100, {});

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime same-zone move should reject plan failure");
    BAHAMUT_REQUIRE(result.error == bahamut::map::SameZoneMoveRuntimeError::PlanFailed, "runtime same-zone move should report plan failure");
    BAHAMUT_REQUIRE(result.sameZoneMoveError == bahamut::map::SameZoneMoveError::ZoneMismatch, "runtime same-zone move should preserve zone mismatch");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime same-zone move should not send packets after failed plan");
}

TEST_CASE("Map runtime applies target state", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> setTarget =
        BuildSetTargetPacket(0x100, 0x200, 0x300);
    std::optional<bahamut::protocol::SubPacket> lockTarget =
        BuildLockTargetPacket(0x100, 0x400, 0x500);

    BAHAMUT_REQUIRE((login.has_value() && setTarget.has_value() && lockTarget.has_value()), "runtime target packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *setTarget, *lockTarget });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime target stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime target stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 4, "runtime target stream should keep packet events");
    BAHAMUT_REQUIRE(result.events[2].action == bahamut::map::MapSessionAction::TargetSet, "runtime target stream should preserve set target action");
    BAHAMUT_REQUIRE(result.events[3].action == bahamut::map::MapSessionAction::TargetLocked, "runtime target stream should preserve lock target action");
    BAHAMUT_REQUIRE((result.clientSends.size() == 1 && HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorTargetAnimated) && result.clientSends[0].header.sourceId == 0x100 && ReadUInt64At(result.clientSends[0].payload, 0) == 0x200), "runtime set target should echo one 0x00D3 target confirm; lock target none");
    BAHAMUT_REQUIRE((session != nullptr && session->currentTarget == 0x200), "runtime set target should update session target");
    BAHAMUT_REQUIRE((session != nullptr && session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget), "runtime set target should leave the session attack target to the weapon draw");
    BAHAMUT_REQUIRE((session != nullptr && !session->isAutoAttackEnabled), "runtime set target should leave session auto attack to the weapon draw");
    BAHAMUT_REQUIRE((session != nullptr && session->currentLockedTarget == 0x400), "runtime lock target should update session locked target");
    BAHAMUT_REQUIRE((player != nullptr && player->currentTarget == 0x200), "runtime set target should update live player target");
    BAHAMUT_REQUIRE((player != nullptr && player->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget), "runtime set target should leave the live player attack target to the weapon draw");
    BAHAMUT_REQUIRE((player != nullptr && !player->isAutoAttackEnabled), "runtime set target should leave live player auto attack to the weapon draw");
    BAHAMUT_REQUIRE((player != nullptr && player->currentLockedTarget == 0x400), "runtime lock target should update live player locked target");
}

TEST_CASE("Map runtime applies countdown request", "[map][map-runtime-zone]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<bahamut::protocol::SubPacket> countdown =
        BuildCountdownRequestPacket(0x100, 10, 0x1122334455667788);

    BAHAMUT_REQUIRE((login.has_value() && countdown.has_value()), "runtime countdown packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *countdown });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime countdown stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime countdown stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 3, "runtime countdown stream should keep packet events");
    BAHAMUT_REQUIRE(result.events[2].action == bahamut::map::MapSessionAction::CountdownRequested, "runtime countdown stream should preserve countdown action");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime countdown should forward one client packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::StartCountdown), "runtime countdown should forward start countdown");
    BAHAMUT_REQUIRE((session != nullptr && session->countdownLength == 10), "runtime countdown should update session length");
    BAHAMUT_REQUIRE((session != nullptr && session->countdownSyncTime == 0x1122334455667788), "runtime countdown should update session sync time");
    BAHAMUT_REQUIRE((player != nullptr && player->countdownLength == 10), "runtime countdown should update live player length");
    BAHAMUT_REQUIRE((player != nullptr && player->countdownSyncTime == 0x1122334455667788), "runtime countdown should update live player sync time");
}

TEST_CASE("Map runtime sends a countdown to party members who can see the requester", "[map][countdown][map-runtime-zone]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterFixtures, runtime, 0x200);
    PrimeSecondSession(characterFixtures, runtime, 0x300);
    PrimeSecondSession(characterFixtures, runtime, 0x400);
    PrimeSecondSession(characterFixtures, runtime, 0x500);

    bahamut::map::MapSession* requester         = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* memberSameZone    = runtime.Sessions().GetSession(0x200);
    bahamut::map::MapSession* memberOtherZone   = runtime.Sessions().GetSession(0x300);
    bahamut::map::MapSession* memberOtherArea   = runtime.Sessions().GetSession(0x400);
    bahamut::map::MapSession* nonMemberSameZone = runtime.Sessions().GetSession(0x500);
    BAHAMUT_REQUIRE((requester != nullptr && memberSameZone != nullptr && memberOtherZone != nullptr && memberOtherArea != nullptr && nonMemberSameZone != nullptr), "countdown party sessions should be populated");

    memberSameZone->zoneInComplete                     = true;
    memberOtherZone->character->currentZoneId          = 24002;
    memberOtherZone->zoneInComplete                    = true;
    memberOtherArea->character->currentPrivateArea     = "Man0l1";
    memberOtherArea->character->currentPrivateAreaType = 1;
    memberOtherArea->zoneInComplete                    = true;
    nonMemberSameZone->zoneInComplete                  = true;

    constexpr std::array<std::uint32_t, 5> kSessionIds{ 0x100, 0x200, 0x300, 0x400, 0x500 };
    const auto                             drainCountdowns = [&runtime](std::uint32_t sessionId)
    {
        std::vector<bahamut::protocol::SubPacket> countdowns;
        for (bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(sessionId))
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::StartCountdown))
            {
                countdowns.push_back(std::move(packet));
            }
        }
        return countdowns;
    };
    const auto drainAll = [&runtime, &kSessionIds]()
    {
        for (const std::uint32_t sessionId : kSessionIds)
        {
            static_cast<void>(runtime.DrainPendingSessionSends(sessionId));
        }
    };
    std::optional<bahamut::protocol::SubPacket> countdown =
        BuildCountdownRequestPacket(0x100, 10, 0x1122334455667788);
    BAHAMUT_REQUIRE(countdown.has_value(), "countdown party request should build");

    SECTION("a solo requester is the only receiver")
    {
        drainAll();
        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *countdown);

        BAHAMUT_REQUIRE(result.Succeeded(), "solo countdown should process");
        BAHAMUT_REQUIRE((result.clientSends.size() == 1 && HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::StartCountdown)), "solo countdown should still reply to the requester");
        for (const std::uint32_t sessionId : kSessionIds)
        {
            BAHAMUT_REQUIRE(drainCountdowns(sessionId).empty(), "solo countdown should queue no copy for any session");
        }
    }

    SECTION("party members in the requester's zone and scope receive it")
    {
        requester->currentParty = bahamut::map::MapPartyState{
            bahamut::protocol::game::support::kPlayerWorkGroupFlag | 0x100ULL,
            0x100,
            { 0x100, 0x200, 0x300, 0x400 },
            false
        };

        drainAll();
        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *countdown);

        BAHAMUT_REQUIRE(result.Succeeded(), "party countdown should process");
        BAHAMUT_REQUIRE((result.clientSends.size() == 1 && HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::StartCountdown) && result.clientSends[0].header.sourceId == 0x100), "party countdown should still reply to the requester once");

        const std::vector<bahamut::protocol::SubPacket> sameZone = drainCountdowns(0x200);
        BAHAMUT_REQUIRE(sameZone.size() == 1, "a party member in the same zone should receive the countdown");
        BAHAMUT_REQUIRE(sameZone[0].header.sourceId == 0x100, "the member's copy should carry the requester's actor id");
        BAHAMUT_REQUIRE(sameZone[0].payload == result.clientSends[0].payload, "the member's copy should match the requester's payload");
        BAHAMUT_REQUIRE(drainCountdowns(0x300).empty(), "a party member in another zone should not receive the countdown");
        BAHAMUT_REQUIRE(drainCountdowns(0x400).empty(), "a party member in another private area should not receive the countdown");
        BAHAMUT_REQUIRE(drainCountdowns(0x500).empty(), "a nearby non-member should not receive the countdown");
        BAHAMUT_REQUIRE(drainCountdowns(0x100).empty(), "the requester should not get a queued second copy");
    }

    SECTION("a link-dead party member in the same zone receives nothing")
    {
        requester->currentParty = bahamut::map::MapPartyState{
            bahamut::protocol::game::support::kPlayerWorkGroupFlag | 0x100ULL,
            0x100,
            { 0x100, 0x200 },
            false
        };
        memberSameZone->isLinkDead = true;

        drainAll();
        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *countdown);

        BAHAMUT_REQUIRE(result.Succeeded(), "countdown with a link-dead member should process");
        BAHAMUT_REQUIRE((result.clientSends.size() == 1 && HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::StartCountdown)), "countdown with a link-dead member should still reply to the requester");
        BAHAMUT_REQUIRE(drainCountdowns(0x200).empty(), "a link-dead party member should not get a queued countdown");
    }
}

TEST_CASE("Production ferry boarding NPCs register after the topic and warp to the waiting pad", "[map][lua][zone][ferry][map-runtime-zone]")
{
    using namespace bahamut::map;

    struct Route
    {
        std::uint32_t     sourceZone;
        std::uint32_t     actorClass;
        std::string_view  counter;
        CharacterPosition waiting;
    };

    // scripts/tests/systems/travel/ferry_paths.lua and scripts/data/ferry.lua.
    constexpr std::array<Route, 2> routes{ {
        { 230U, 1500004U, "Gert", { -812.644, 8.000, 234.744, -1.545 } },
        { 172U, 1500109U, "Sylviel", { -2187.191, 14.600, -400.850, -0.047 } },
    } };
    const auto&                    route = routes[GENERATE(0U, 1U)];
    INFO(route.counter);
    const auto actors  = bahamut::test::ProductionActorSpawnDefinitions(route.sourceZone);
    const auto counter = std::find_if(actors.begin(), actors.end(), [&](const ScriptActorSpawnDefinition& actor)
                                      {
                                          return actor.uniqueId == route.counter && actor.privateAreaName.empty();
                                      });
    REQUIRE(counter != actors.end());
    REQUIRE(counter->actorClassId == route.actorClass);

    constexpr std::uint32_t   sessionId = 0x200U;
    bahamut::test::PlayerSpec spec;
    spec.sessionId = sessionId;
    spec.zoneId    = route.sourceZone;
    spec.position  = counter->position;
    spec.name      = "FerryPassenger";
    auto seed      = bahamut::test::MakeTestCharacter(spec);
    seed.playTime  = 3600U;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(seed));
    bahamut::test::TestApplication                            application;
    auto&                                                     runtime = application.Runtime();
    REQUIRE(runtime.ProcessSessionBegin({ sessionId, true }).Succeeded());
    const auto language = BuildLanguageCodePacket(sessionId, 1U);
    REQUIRE(language);
    REQUIRE(ProcessClientPacket(runtime, *language).Succeeded());
    const auto ready = BuildZoneInCompletePacket(sessionId, 1U);
    REQUIRE(ready);
    REQUIRE(ProcessClientPacket(runtime, *ready).Succeeded());

    const auto start = BuildEventStartPacket(sessionId, counter->actorId, counter->actorId, 0x410U, 0x510U, 1U, "talkDefault", { 0x0FU });
    REQUIRE(start);
    const auto menu = ProcessClientPacket(runtime, *start);
    REQUIRE(menu.Succeeded());
    REQUIRE(menu.luaRuntimeStatus.Succeeded());
    auto* session = runtime.Sessions().GetSession(sessionId);
    REQUIRE(session);
    REQUIRE(session->eventCoroutineWait);
    REQUIRE(session->zoneId == route.sourceZone);

    // switchEvent answers (nav 0, row 1): the boarding topic is listed first.
    const auto choice = BuildEventUpdatePacket(sessionId, counter->actorId, 0x411U, 0x511U, 0x611U, 1U, { 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0x0FU });
    REQUIRE(choice);
    const auto registered = ProcessClientPacket(runtime, *choice);
    REQUIRE(registered.Succeeded());
    REQUIRE(registered.luaRuntimeStatus.Succeeded());

    // The topic only registers: the event is over and the passenger has not moved.
    REQUIRE(session->ferryVoyage);
    CHECK(session->ferryVoyage->registered);
    CHECK(session->ferryVoyage->phase == FerryPhase::Moving);
    CHECK(session->ferryVoyage->routeClassId == route.actorClass);
    CHECK_FALSE(session->eventCoroutineWait);
    CHECK(session->currentEventOwner == 0U);
    CHECK_FALSE(session->pendingZoneIn);
    CHECK(session->zoneId == route.sourceZone);

    // The next ferry tick warps the passenger to the dock's waiting pad.
    runtime.Movement().TickFerryVoyage(sessionId, 0);
    CHECK(session->zoneId == route.sourceZone);
    REQUIRE(session->character);
    CHECK(session->character->position.x == route.waiting.x);
    CHECK(session->character->position.y == route.waiting.y);
    CHECK(session->character->position.z == route.waiting.z);
    CHECK(session->character->position.rotation == route.waiting.rotation);
    REQUIRE(session->pendingZoneIn);
    CHECK(session->ferryVoyage->moveIssued);
    const auto arrived = BuildZoneInCompletePacket(sessionId, 2U);
    REQUIRE(arrived);
    REQUIRE(ProcessClientPacket(runtime, *arrived).Succeeded());
    CHECK(session->zoneInComplete);
    CHECK_FALSE(session->pendingZoneIn);
    runtime.Movement().TickFerryVoyage(sessionId, 1000);
    REQUIRE(session->ferryVoyage);
    CHECK(session->ferryVoyage->phase == FerryPhase::Waiting);
}

TEST_CASE("Production public login accepts the reported Reported point", "[map][zone][login][map-runtime-zone]")
{
    using namespace bahamut::map;
    using Interface = bahamut::tests::harness::CharacterInterfaceDatabase;

    // TestApplication owns 0x100; the recorder owns this separate character.
    constexpr std::uint32_t kSessionId = 0x200;
    constexpr std::uint32_t kZoneId    = 128;
    constexpr double        kX         = -65.041;
    constexpr double        kY         = 32.706;
    constexpr double        kZ         = 166.170;

    bahamut::test::PlayerSpec spec;
    spec.sessionId = kSessionId;
    spec.zoneId    = kZoneId;
    spec.position  = { kX, kY, kZ, 0.0 };
    spec.name      = "PublicArrival";

    CharacterCore seed          = bahamut::test::MakeTestCharacter(spec);
    seed.playTime               = 3600;
    seed.destinationZoneId      = 0;
    seed.destinationSpawnType   = 0;
    seed.currentPrivateArea     = std::nullopt;
    seed.currentPrivateAreaType = 0;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(seed));
    bahamut::test::TestApplication                            application;
    MapRuntime&                                               runtime = application.Runtime();

    // The recorder forwards every query to the provisioned production schema.
    REQUIRE(characterInterface.db.callsMatching(kGetMapSeamlessBoundariesSql).size() == 1);
    const auto boundaries = QuerySeamlessBoundaries{}.GetSeamlessBoundaries();
    REQUIRE(boundaries.Succeeded());
    const auto row = std::find_if(boundaries.boundaries.begin(), boundaries.boundaries.end(), [](const SeamlessBoundary& boundary)
                                  {
                                      return boundary.regionId == 101 && boundary.zoneId1 == 133 && boundary.zoneId2 == kZoneId;
                                  });
    REQUIRE(row != boundaries.boundaries.end());
    REQUIRE_FALSE(IsPointInSeamlessBounds(kX, kZ, row->zone1Box));
    REQUIRE_FALSE(IsPointInSeamlessBounds(kX, kZ, row->zone2Box));
    REQUIRE_FALSE(IsPointInSeamlessBounds(kX, kZ, row->mergeBox));
    const auto boundaryRegistry = BuildSeamlessBoundaryRegistry(boundaries.boundaries);
    REQUIRE(boundaryRegistry.Succeeded());
    REQUIRE(boundaryRegistry.registry->Evaluate(101, kZoneId, kX, kZ, kY).kind ==
            SeamlessBoundaryActionKind::None);

    const ZoneDefinition* zone = runtime.Zones().GetZone(kZoneId);
    REQUIRE(zone != nullptr);
    REQUIRE(zone->regionId == 101);
    REQUIRE(zone->zoneName == "sea0Field01");
    REQUIRE(zone->classPath == "/Area/Zone/ZoneMasterSeaS0");

    const auto begin = runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kSessionId, true });
    REQUIRE(begin.Succeeded());
    MapSession* session = runtime.Sessions().GetSession(kSessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    REQUIRE(session->zoneId == kZoneId);
    REQUIRE(session->character->EffectiveZoneId() == kZoneId);
    REQUIRE(session->character->playTime > 0);
    REQUIRE(session->character->destinationZoneId == 0);
    REQUIRE_FALSE(session->character->currentPrivateArea.has_value());
    REQUIRE(session->character->currentPrivateAreaType == 0);
    REQUIRE(std::abs(session->character->position.x - kX) < 0.0001);
    REQUIRE(std::abs(session->character->position.y - kY) < 0.0001);
    REQUIRE(std::abs(session->character->position.z - kZ) < 0.0001);
    REQUIRE(session->currentEventOwner == 0);
    REQUIRE(session->currentEventName.empty());
    REQUIRE_FALSE(session->eventCoroutineWait.has_value());
    REQUIRE_FALSE(session->backgroundCoroutineWait.has_value());
    REQUIRE_FALSE(session->pendingZoneIn.has_value());
    REQUIRE(session->zoneInArrivalCount == 0);
    REQUIRE(session->updatesLocked);
    REQUIRE(runtime.Players().GetPlayer(kSessionId) == nullptr);

    const auto language = BuildLanguageCodePacket(kSessionId, 1);
    REQUIRE(language.has_value());
    const auto login = ProcessClientPacket(runtime, *language);
    REQUIRE(login.Succeeded());
    REQUIRE(login.zoneInPlans.size() == 1);
    REQUIRE(login.zoneInPlans.front().kind == ZoneInKind::Login);
    REQUIRE(login.zoneInPlans.front().areaKind == ZoneAreaKind::PublicZone);
    REQUIRE(login.zoneInPlans.front().zoneId == kZoneId);
    REQUIRE(login.zoneInPlans.front().loginDirectorActorId == 0);
    REQUIRE(session->beginLoginLuaCallCount == 1);
    REQUIRE(session->lastBeginLoginLuaZoneId == kZoneId);
    REQUIRE(session->loginLuaCallCount == 1);
    REQUIRE(session->lastLoginLuaZoneId == kZoneId);
    REQUIRE(session->zoneInLuaCallCount == 0);
    REQUIRE(session->loginDirectorActorId == 0);
    REQUIRE(session->directors.empty());
    REQUIRE(session->currentEventOwner == 0);
    REQUIRE(session->currentEventName.empty());
    REQUIRE_FALSE(session->eventCoroutineWait.has_value());
    REQUIRE_FALSE(session->backgroundCoroutineWait.has_value());
    REQUIRE(session->loginReady);
    REQUIRE_FALSE(session->updatesLocked);
    REQUIRE(session->updatesUnlockCount == 1);
    REQUIRE_FALSE(session->zoneInComplete);
    REQUIRE(session->zoneInArrivalCount == 1);
    REQUIRE(session->pendingZoneIn.has_value());
    REQUIRE(session->pendingZoneIn->zoneId == kZoneId);
    REQUIRE_FALSE(session->pendingZoneIn->privateArea.has_value());
    REQUIRE(session->pendingZoneIn->privateAreaType == 0);

    const auto save   = std::find_if(login.zoneInRuntimeActions.begin(), login.zoneInRuntimeActions.end(), [](const ZoneInDispatchRuntimeAction& action)
                                     {
                                       return action.kind == ZoneInDispatchRuntimeActionKind::SavePlayerPosition;
                                     });
    const auto unlock = std::find_if(login.zoneInRuntimeActions.begin(), login.zoneInRuntimeActions.end(), [](const ZoneInDispatchRuntimeAction& action)
                                     {
                                         return action.kind == ZoneInDispatchRuntimeActionKind::UnlockUpdates;
                                     });
    REQUIRE(save != login.zoneInRuntimeActions.end());
    REQUIRE(unlock != login.zoneInRuntimeActions.end());
    REQUIRE(save < unlock);
    const auto saves = characterInterface.db.callsMatching(kSavePlayerPositionSql);
    REQUIRE(saves.size() == 1);
    REQUIRE(std::abs(Interface::ParamAt<double>(saves.front(), 0) - kX) < 0.0001);
    REQUIRE(std::abs(Interface::ParamAt<double>(saves.front(), 1) - kY) < 0.0001);
    REQUIRE(std::abs(Interface::ParamAt<double>(saves.front(), 2) - kZ) < 0.0001);
    REQUIRE(Interface::ParamAt<std::uint32_t>(saves.front(), 4) == 0);
    REQUIRE(Interface::ParamAt<std::uint8_t>(saves.front(), 5) == 0);
    REQUIRE(Interface::ParamAt<std::uint32_t>(saves.front(), 6) == kZoneId);
    REQUIRE(Interface::ParamAt<std::string>(saves.front(), 7).empty());
    REQUIRE(Interface::ParamAt<std::uint32_t>(saves.front(), 8) == 0);
    REQUIRE(Interface::ParamAt<std::uint32_t>(saves.front(), 18) == kSessionId);
    const auto persisted = LoadCharacterCore(kSessionId);
    REQUIRE(persisted.Succeeded());
    REQUIRE(persisted.character->currentZoneId == kZoneId);
    REQUIRE(persisted.character->destinationZoneId == 0);
    REQUIRE_FALSE(persisted.character->currentPrivateArea.has_value());
    REQUIRE(std::abs(persisted.character->position.x - kX) < 0.0001);
    REQUIRE(std::abs(persisted.character->position.y - kY) < 0.0001);
    REQUIRE(std::abs(persisted.character->position.z - kZ) < 0.0001);

    const auto setMapIndex = FindOpcodeIndex(login.zoneInClientSends,
                                             bahamut::protocol::MapServerOpcode::SetMap);
    REQUIRE(setMapIndex.has_value());
    REQUIRE(CountOpcode(login.zoneInClientSends, bahamut::protocol::MapServerOpcode::SetMap) == 1);
    const auto setMap = bahamut::protocol::map::ParseSetMapEvidence(login.zoneInClientSends[*setMapIndex]);
    REQUIRE(setMap.Succeeded());
    REQUIRE(setMap.packet->regionValue == 101);
    REQUIRE(setMap.packet->zoneId == kZoneId);
    REQUIRE(MakeAreaMasterActorId(kZoneId) == 0x44000001U);
    const auto controllerAdd = std::find_if(login.zoneInClientSends.begin(), login.zoneInClientSends.end(), [](const bahamut::protocol::SubPacket& packet)
                                            {
                                                return packet.header.sourceId == 0x44000001U &&
                                                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor);
                                            });
    REQUIRE(controllerAdd != login.zoneInClientSends.end());
    REQUIRE(static_cast<std::size_t>(controllerAdd - login.zoneInClientSends.begin()) > *setMapIndex);
    const auto controller = std::find_if(login.zoneInClientSends.begin(), login.zoneInClientSends.end(), [](const bahamut::protocol::SubPacket& packet)
                                         {
                                             return packet.header.sourceId == 0x44000001U &&
                                                    HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate);
                                         });
    REQUIRE(controller != login.zoneInClientSends.end());
    REQUIRE(controller > controllerAdd);
    const std::string controllerClass = "ZoneMasterSeaS0";
    REQUIRE(std::search(controller->payload.begin(), controller->payload.end(), controllerClass.begin(), controllerClass.end()) != controller->payload.end());
    const MapPlayer* player = runtime.Players().GetPlayer(kSessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->zoneId == kZoneId);
    REQUIRE(std::abs(player->position.x - kX) < 0.0001);
    REQUIRE(std::abs(player->position.y - kY) < 0.0001);
    REQUIRE(std::abs(player->position.z - kZ) < 0.0001);

    const auto complete = BuildZoneInCompletePacket(kSessionId, 1);
    REQUIRE(complete.has_value());
    const auto acknowledged = ProcessClientPacket(runtime, *complete);
    REQUIRE(acknowledged.Succeeded());
    REQUIRE(session->zoneInComplete);
    REQUIRE_FALSE(session->pendingZoneIn.has_value());
    REQUIRE(session->zoneInArrivalCount == 1);
    REQUIRE(session->zoneInLuaCallCount == 0);
    REQUIRE_FALSE(session->updatesLocked);
    REQUIRE(session->currentEventOwner == 0);
    REQUIRE_FALSE(session->eventCoroutineWait.has_value());
    REQUIRE_FALSE(session->backgroundCoroutineWait.has_value());

    // The same reported XYZ sample proves acceptance through rotation/move state.
    const auto position = BuildPositionUpdatePacket(kSessionId,
                                                    static_cast<float>(kX),
                                                    static_cast<float>(kY),
                                                    static_cast<float>(kZ),
                                                    0.25F,
                                                    2);
    REQUIRE(position.has_value());
    const auto moved = ProcessClientPacket(runtime, *position);
    REQUIRE(moved.Succeeded());
    REQUIRE(moved.events.size() == 1);
    REQUIRE(moved.events.front().action == MapSessionAction::PositionUpdated);
    REQUIRE(session->character->position.x == static_cast<double>(static_cast<float>(kX)));
    REQUIRE(session->character->position.y == static_cast<double>(static_cast<float>(kY)));
    REQUIRE(session->character->position.z == static_cast<double>(static_cast<float>(kZ)));
    REQUIRE(session->character->position.rotation == 0.25);
    REQUIRE(session->moveState == 2);
    REQUIRE(player->position.x == session->character->position.x);
    REQUIRE(player->position.y == session->character->position.y);
    REQUIRE(player->position.z == session->character->position.z);
    REQUIRE(player->position.rotation == 0.25);
    REQUIRE(player->moveState == 2);
    REQUIRE(session->zoneId == kZoneId);
    REQUIRE(session->character->currentZoneId == kZoneId);
    REQUIRE(player->zoneId == kZoneId);
    REQUIRE(session->seamlessZoneChangeCount == 0);
    REQUIRE(session->lastSeamlessBoundaryId == 0);
    REQUIRE(session->zoneLineCrossCount == 0);
    REQUIRE(moved.zoneInPlans.empty());
    REQUIRE(CountOpcode(moved.clientSends, bahamut::protocol::MapServerOpcode::SetMap) == 0);
    REQUIRE_FALSE(session->pendingZoneIn.has_value());
    REQUIRE(session->currentEventOwner == 0);
    REQUIRE_FALSE(session->eventCoroutineWait.has_value());
    REQUIRE_FALSE(session->backgroundCoroutineWait.has_value());
}
