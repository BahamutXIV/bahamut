#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_game_messages.h"
#include "map_lua_runtime_tests_common.h"
#include "map_settings.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>

using namespace bahamut::test::map_lua_runtime;

TEST_CASE("Mount rental minutes use an absolute expiry", "[map][mount][map-lua-runtime-mount]")
{
    bahamut::map::CharacterChocobo chocobo;
    chocobo.rentalExpireTime = 1700000120U;
    chocobo.RefreshRental(1700000000U);
    CHECK(chocobo.rentalMinLeft == 2U);
    chocobo.RefreshRental(1700000060U);
    CHECK(chocobo.rentalMinLeft == 1U);
    chocobo.RefreshRental(1700000119U);
    CHECK(chocobo.rentalMinLeft == 1U);
    CHECK(chocobo.rentalExpireTime == 1700000120U);
    chocobo.RefreshRental(1700000120U);
    CHECK(chocobo.rentalMinLeft == 0U);
    CHECK(chocobo.rentalExpireTime == 0U);
}

static bahamut::map::ZoneRegistry MountZoneRegistry(bool permitted = true)
{
    bahamut::map::ZoneDefinition zone = MakeZoneRegistry().Zones().front();
    zone.canRideChocobo               = permitted;
    bahamut::map::ZoneRegistry registry;
    static_cast<void>(registry.AddZone(std::move(zone)));
    return registry;
}

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::vector<std::uint8_t> ChocoboRideCommandTail(bool isGoobbue)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaBoolean(bytes, isGoobbue);
    AppendLuaEnd(bytes);
    return bytes;
}

static std::vector<std::uint8_t> IssueChocoboRentalCommandTail(std::uint8_t rentalMinutes)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaNumber(bytes, rentalMinutes);
    AppendLuaEnd(bytes);
    return bytes;
}

static std::vector<std::uint8_t> ChangeChocoboAppearanceCommandTail(std::uint8_t appearanceId)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaNumber(bytes, appearanceId);
    AppendLuaEnd(bytes);
    return bytes;
}

static std::filesystem::path ChocoboHelperScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_chocobo_helpers";
}

static std::optional<bahamut::map::MapLuaRuntimeStatus> RunChocoboRideCommandHook(
    bahamut::map::MapSession session,
    bool                     isGoobbue,
    std::uint16_t            dayMusic)
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    const std::uint32_t   commandActorId =
        bahamut::map::kStaticActorIdBase | 0x000055FBU;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { commandActorId, "ChocoboRideCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    if (!staticActors.Succeeded())
    {
        return std::nullopt;
    }

    bahamut::map::LuaHostMapRuntime runtime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        {},
        {},
        { { 23001, dayMusic } });

    session.currentEventOwner     = commandActorId;
    session.currentEventType      = 0;
    session.currentEventName      = "commandContent";
    session.currentEventLuaParams = ChocoboRideCommandTail(isGoobbue);

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallEventStartedHook(session, 23001, "sea0Field01");
    return status;
}

TEST_CASE("Lua host runtime captures the ChocoboRide command for a chocobo mount", "[map][map-lua-runtime-mount]")
{
    bahamut::map::MapSession session             = MakeSession();
    session.character->actorState                = bahamut::protocol::map::kSetActorStatePassive;
    session.character->chocobo.chocoboAppearance = 7;

    std::optional<bahamut::map::MapLuaRuntimeStatus> status =
        RunChocoboRideCommandHook(std::move(session), false, 12);
    BAHAMUT_REQUIRE(status.has_value(), "LuaHost ChocoboRide chocobo command should build");

    BAHAMUT_REQUIRE(status->Succeeded(), "LuaHost ChocoboRide chocobo command should succeed");
    BAHAMUT_REQUIRE(status->scriptPath == "commands/client/ChocoboRideCommand", "LuaHost ChocoboRide chocobo command should load real command script");
    BAHAMUT_REQUIRE(status->runtimeActions.size() == 5, "LuaHost ChocoboRide chocobo command should capture mount action sequence");
    BAHAMUT_REQUIRE(status->runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerChangeMusic, "LuaHost ChocoboRide chocobo command should change music first");
    BAHAMUT_REQUIRE(status->runtimeActions[0].musicId == 83, "LuaHost ChocoboRide chocobo command should use chocobo music");
    BAHAMUT_REQUIRE(status->runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost ChocoboRide chocobo command should send mount message");
    BAHAMUT_REQUIRE((status->runtimeActions[1].textId == 26001 && status->runtimeActions[1].log == 0x20), "LuaHost ChocoboRide chocobo command should preserve mount text");
    BAHAMUT_REQUIRE(status->runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMountState, "LuaHost ChocoboRide chocobo command should set mount state");
    BAHAMUT_REQUIRE(status->runtimeActions[2].mountState == bahamut::map::kCharacterMountStateChocobo, "LuaHost ChocoboRide chocobo command should request chocobo mount state");
    BAHAMUT_REQUIRE(status->runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerChangeState, "LuaHost ChocoboRide chocobo command should change actor state");
    BAHAMUT_REQUIRE(status->runtimeActions[3].actorState == bahamut::protocol::map::kSetActorStateMounted, "LuaHost ChocoboRide chocobo command should request mounted state");
    BAHAMUT_REQUIRE(status->runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost ChocoboRide chocobo command should end event");
}

TEST_CASE("Lua host runtime captures the ChocoboRide command for a Goobbue mount", "[map][map-lua-runtime-mount]")
{
    bahamut::map::MapSession session = MakeSession();
    session.character->actorState    = bahamut::protocol::map::kSetActorStatePassive;

    std::optional<bahamut::map::MapLuaRuntimeStatus> status =
        RunChocoboRideCommandHook(std::move(session), true, 12);
    BAHAMUT_REQUIRE(status.has_value(), "LuaHost ChocoboRide goobbue command should build");

    BAHAMUT_REQUIRE(status->Succeeded(), "LuaHost ChocoboRide goobbue command should succeed");
    BAHAMUT_REQUIRE(status->runtimeActions.size() == 5, "LuaHost ChocoboRide goobbue command should capture mount action sequence");
    BAHAMUT_REQUIRE(status->runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerChangeMusic, "LuaHost ChocoboRide goobbue command should change music first");
    BAHAMUT_REQUIRE(status->runtimeActions[0].musicId == 98, "LuaHost ChocoboRide goobbue command should use goobbue music");
    BAHAMUT_REQUIRE(status->runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost ChocoboRide goobbue command should send mount message");
    BAHAMUT_REQUIRE((status->runtimeActions[1].textId == 26019 && status->runtimeActions[1].log == 0x20), "LuaHost ChocoboRide goobbue command should preserve mount text");
    BAHAMUT_REQUIRE(status->runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMountState, "LuaHost ChocoboRide goobbue command should set mount state");
    BAHAMUT_REQUIRE(status->runtimeActions[2].mountState == bahamut::map::kCharacterMountStateGoobbue, "LuaHost ChocoboRide goobbue command should request goobbue mount state");
    BAHAMUT_REQUIRE(status->runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost ChocoboRide goobbue command should end event");
}

TEST_CASE("Lua host runtime captures the ChocoboRide command for a chocobo dismount", "[map][map-lua-runtime-mount]")
{
    bahamut::map::MapSession session      = MakeSession();
    session.character->actorState         = bahamut::protocol::map::kSetActorStateMounted;
    session.character->chocobo.mountState = bahamut::map::kCharacterMountStateChocobo;

    std::optional<bahamut::map::MapLuaRuntimeStatus> status =
        RunChocoboRideCommandHook(std::move(session), false, 12);
    BAHAMUT_REQUIRE(status.has_value(), "LuaHost ChocoboRide dismount command should build");

    BAHAMUT_REQUIRE(status->Succeeded(), "LuaHost ChocoboRide dismount command should succeed");
    BAHAMUT_REQUIRE(status->runtimeActions.size() == 5, "LuaHost ChocoboRide dismount command should capture dismount action sequence");
    BAHAMUT_REQUIRE(status->runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerChangeMusic, "LuaHost ChocoboRide dismount command should restore music first");
    BAHAMUT_REQUIRE(status->runtimeActions[0].musicId == 12, "LuaHost ChocoboRide dismount command should use zone day music");
    BAHAMUT_REQUIRE(status->runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost ChocoboRide dismount command should send dismount message");
    BAHAMUT_REQUIRE(status->runtimeActions[1].textId == 26003, "LuaHost ChocoboRide dismount command should use chocobo dismount text");
    BAHAMUT_REQUIRE(status->runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMountState, "LuaHost ChocoboRide dismount command should clear mount state");
    BAHAMUT_REQUIRE(status->runtimeActions[2].mountState == bahamut::map::kCharacterMountStateNone, "LuaHost ChocoboRide dismount command should request no mount state");
    BAHAMUT_REQUIRE(status->runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerChangeState, "LuaHost ChocoboRide dismount command should change actor state");
    BAHAMUT_REQUIRE(status->runtimeActions[3].actorState == bahamut::protocol::map::kSetActorStatePassive, "LuaHost ChocoboRide dismount command should request passive state");
    BAHAMUT_REQUIRE(status->runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost ChocoboRide dismount command should end event");
}

TEST_CASE("Lua host runtime captures the ChocoboRide command for a rental dismount", "[map][map-lua-runtime-mount]")
{
    bahamut::map::MapSession session            = MakeSession();
    session.character->actorState               = bahamut::protocol::map::kSetActorStateMounted;
    session.character->chocobo.mountState       = bahamut::map::kCharacterMountStateChocobo;
    session.character->chocobo.rentalExpireTime = 1234;

    std::optional<bahamut::map::MapLuaRuntimeStatus> status =
        RunChocoboRideCommandHook(std::move(session), false, 12);
    BAHAMUT_REQUIRE(status.has_value(), "LuaHost ChocoboRide rental command should build");

    BAHAMUT_REQUIRE(status->Succeeded(), "LuaHost ChocoboRide rental command should succeed");
    BAHAMUT_REQUIRE(status->runtimeActions.size() == 5, "LuaHost ChocoboRide rental command should capture dismount action sequence");
    BAHAMUT_REQUIRE(status->runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost ChocoboRide rental command should send dismount message");
    BAHAMUT_REQUIRE(status->runtimeActions[1].textId == 26004, "LuaHost ChocoboRide rental command should use rental dismount text");
    BAHAMUT_REQUIRE(status->runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost ChocoboRide rental command should end event");
}

TEST_CASE("Lua host runtime captures the ChocoboRide command for a Goobbue dismount", "[map][map-lua-runtime-mount]")
{
    bahamut::map::MapSession session      = MakeSession();
    session.character->actorState         = bahamut::protocol::map::kSetActorStateMounted;
    session.character->chocobo.mountState = bahamut::map::kCharacterMountStateGoobbue;

    std::optional<bahamut::map::MapLuaRuntimeStatus> status =
        RunChocoboRideCommandHook(std::move(session), true, 12);
    BAHAMUT_REQUIRE(status.has_value(), "LuaHost ChocoboRide goobbue dismount command should build");

    BAHAMUT_REQUIRE(status->Succeeded(), "LuaHost ChocoboRide goobbue dismount command should succeed");
    BAHAMUT_REQUIRE(status->runtimeActions.size() == 5, "LuaHost ChocoboRide goobbue dismount should capture dismount sequence");
    BAHAMUT_REQUIRE(status->runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost ChocoboRide goobbue dismount should send message");
    BAHAMUT_REQUIRE(status->runtimeActions[1].textId == 26021, "LuaHost ChocoboRide goobbue dismount should use goobbue dismount text");
    BAHAMUT_REQUIRE(status->runtimeActions[4].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost ChocoboRide goobbue dismount should end event");
}

TEST_CASE("Map runtime runs the ChocoboRide command chocobo mount event", "[map][map-lua-runtime-mount]")
{
    struct RestoreSettings
    {
        bahamut::map::MapSettings previous = bahamut::map::ActiveMapSettings();

        ~RestoreSettings()
        {
            bahamut::map::SetActiveMapSettings(previous);
        }
    } restore;

    auto settings       = restore.previous;
    settings.mountSpeed = 120.0;
    bahamut::map::SetActiveMapSettings(settings);
    bahamut::map::MapSession fixtureSession             = MakeSession();
    fixtureSession.character->actorState                = bahamut::protocol::map::kSetActorStatePassive;
    fixtureSession.character->chocobo.chocoboAppearance = 7;
    fixtureSession.character->chocobo.hasChocobo        = true;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::ZoneRegistry                                zoneRegistry = MountZoneRegistry();
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());

    const std::uint32_t commandActorId =
        bahamut::map::kStaticActorIdBase | 0x000055FBU;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { commandActorId, "ChocoboRideCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "MapRuntime ChocoboRide command static actor catalog should build");

    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        {},
        {},
        { { 23001, 12 } });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, commandActorId, 0x410, 0x510, 0, "commandContent", ChocoboRideCommandTail(false));

    BAHAMUT_REQUIRE(eventStart.has_value(), "MapRuntime ChocoboRide command packets should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(begin);
    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(beginResult.Succeeded(), "MapRuntime ChocoboRide command should prime session");
    BAHAMUT_REQUIRE(startResult.Succeeded(), "MapRuntime ChocoboRide command should process EventStart");
    BAHAMUT_REQUIRE(startResult.clientSends.size() == 8, "MapRuntime ChocoboRide command should send mount packet sequence");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[0], bahamut::protocol::MapServerOpcode::SetMusic), "MapRuntime ChocoboRide command should change music first");
    BAHAMUT_REQUIRE(ReadUInt64At(startResult.clientSends[0].payload, 0x00) == (83U | (static_cast<std::uint64_t>(bahamut::protocol::map::kSetMusicEffectFadeIn) << 16)), "MapRuntime ChocoboRide command should pack chocobo music");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[1], bahamut::protocol::MapServerOpcode::GameMessageWithActor1), "MapRuntime ChocoboRide command should send mount game message");
    BAHAMUT_REQUIRE(ReadUInt16At(startResult.clientSends[1].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 26001, "MapRuntime ChocoboRide command should pack mount text");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[2], bahamut::protocol::MapServerOpcode::ChocoboGrade), "MapRuntime ChocoboRide command should send chocobo appearance");
    BAHAMUT_REQUIRE(ReadUInt8At(startResult.clientSends[2].payload, 0x05) == 7, "MapRuntime ChocoboRide command should preserve chocobo appearance");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[3], bahamut::protocol::MapServerOpcode::SetActorSpeed), "MapRuntime ChocoboRide command should send mount speed");
    BAHAMUT_REQUIRE((ReadFloat32At(startResult.clientSends[3].payload, 0x08) == 4.8F && ReadFloat32At(startResult.clientSends[3].payload, 0x10) == 12.0F && ReadFloat32At(startResult.clientSends[3].payload, 0x18) == 12.0F), "real ChocoboRide should project the configured mount bands");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[4], bahamut::protocol::MapServerOpcode::SetActorState), "MapRuntime ChocoboRide command should send mounted state");
    BAHAMUT_REQUIRE(ReadUInt32At(startResult.clientSends[4].payload, 0x00) == bahamut::protocol::map::kSetActorStateMounted, "MapRuntime ChocoboRide command should pack mounted state");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[5], bahamut::protocol::MapServerOpcode::CommandResultX00), "MapRuntime ChocoboRide command should begin the state animation");
    BAHAMUT_REQUIRE(ReadUInt32At(startResult.clientSends[5].payload, 0x04) == 0x7C000062U, "MapRuntime ChocoboRide command should use the captured state animation");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[6], bahamut::protocol::MapServerOpcode::CommandResultX01), "MapRuntime ChocoboRide command should finish the state animation");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[7], bahamut::protocol::MapServerOpcode::EndEvent), "MapRuntime ChocoboRide command should end event");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo), "MapRuntime ChocoboRide command should update session mount state");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->actorState == bahamut::protocol::map::kSetActorStateMounted), "MapRuntime ChocoboRide command should update session actor state");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) }).empty(), "MapRuntime ChocoboRide command should not mutate inventory");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterScenarioQuestSql).empty(), "MapRuntime ChocoboRide command should not save quests");
}

TEST_CASE("Lua host runtime captures chocobo helper commands", "[map][map-lua-runtime-mount]")
{
    bahamut::lua::LuaHost host(ChocoboHelperScriptsRoot());
    const std::uint32_t   changeActorId =
        bahamut::map::kStaticActorIdBase | 0x0000F102U;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { changeActorId,
          "ChangeChocoboAppearanceCommand",
          bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost Chocobo helper static actor catalog should build");

    bahamut::map::LuaHostMapRuntime runtime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        {});

    bahamut::map::MapSession changeSession = MakeSession();
    changeSession.currentEventOwner        = changeActorId;
    changeSession.currentEventType         = 0;
    changeSession.currentEventName         = "commandContent";
    changeSession.currentEventLuaParams    = ChangeChocoboAppearanceCommandTail(9);

    bahamut::map::MapLuaRuntimeStatus change =
        runtime.CallEventStartedHook(changeSession, 23001, "sea0Field01");

    BAHAMUT_REQUIRE(change.Succeeded(), "LuaHost ChangeChocoboAppearance command should succeed");
    BAHAMUT_REQUIRE(change.runtimeActions.size() == 2, "LuaHost ChangeChocoboAppearance command should capture helper and EndEvent");
    BAHAMUT_REQUIRE(change.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetChocoboAppearance, "LuaHost ChangeChocoboAppearance command should capture helper");
    BAHAMUT_REQUIRE(change.runtimeActions[0].chocoboAppearance == 9, "LuaHost ChangeChocoboAppearance command should preserve appearance");
    BAHAMUT_REQUIRE(change.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost ChangeChocoboAppearance command should end event");
}

TEST_CASE("Lua player handle reads the stored chocobo appearance", "[map][map-lua-runtime-mount]")
{
    SingleCommandRuntimeBuilder commandBuilder(ChocoboHelperScriptsRoot(), bahamut::map::kStaticActorIdBase | 0x0000F103U, "NextChocoboAppearanceCommand");
    auto& [host, commandActorId, staticActorEntries, staticActors] = commandBuilder;
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost NextChocoboAppearance static actor catalog should build");
    bahamut::map::LuaHostMapRuntime runtime = commandBuilder.BuildRuntime();

    bahamut::map::MapSession session = MakeSession();
    session.currentEventOwner        = commandActorId;
    session.currentEventType         = 0;
    session.currentEventName         = "commandContent";

    session.character->chocobo.chocoboAppearance = 31;
    bahamut::map::MapLuaRuntimeStatus stored =
        runtime.CallEventStartedHook(session, 23001, "sea0Field01");
    BAHAMUT_REQUIRE(stored.Succeeded(), "stored appearance read should succeed");
    BAHAMUT_REQUIRE(stored.runtimeActions.size() == 2, "stored appearance read should capture set and end");
    CHECK(stored.runtimeActions[0].chocoboAppearance == 32);

    session.character->chocobo.chocoboAppearance.reset();
    bahamut::map::MapLuaRuntimeStatus missing =
        runtime.CallEventStartedHook(session, 23001, "sea0Field01");
    BAHAMUT_REQUIRE(missing.Succeeded(), "missing appearance read should succeed");
    BAHAMUT_REQUIRE(missing.runtimeActions.size() == 2, "missing appearance read should capture set and end");
    CHECK(missing.runtimeActions[0].chocoboAppearance == 1);
}

TEST_CASE("Lua host runtime captures the chocobo rental action", "[map][map-lua-runtime-mount]")
{
    SingleCommandRuntimeBuilder commandBuilder(ChocoboHelperScriptsRoot(), bahamut::map::kStaticActorIdBase | 0x00007101U, "IssueChocoboCommand");
    auto& [host, commandActorId, staticActorEntries, staticActors] = commandBuilder;
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "LuaHost Chocobo rental command static actor catalog should build");
    bahamut::map::LuaHostMapRuntime runtime = commandBuilder.BuildRuntime();

    bahamut::map::MapSession session = MakeSession();
    session.currentEventOwner        = commandActorId;
    session.currentEventType         = 0;
    session.currentEventName         = "commandContent";
    session.currentEventLuaParams =
        IssueChocoboRentalCommandTail(1);

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallEventStartedHook(session, 23001, "sea0Field01");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost Chocobo rental command should succeed");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 3, "LuaHost Chocobo rental command should capture rental, mount, and end");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerStartChocoboRental, "LuaHost Chocobo rental command should capture startChocoboRental");
    BAHAMUT_REQUIRE(status.runtimeActions[0].rentalMinutes == 1, "LuaHost Chocobo rental command should preserve rental minutes");
    BAHAMUT_REQUIRE(status.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetMountState, "LuaHost Chocobo rental command should project mount state after rental");
    BAHAMUT_REQUIRE(status.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost Chocobo rental command should end event");
}

TEST_CASE("Map runtime runs the chocobo rental action before mount projection", "[map][map-lua-runtime-mount]")
{
    bahamut::map::MapSession fixtureSession             = MakeSession();
    fixtureSession.character->chocobo.hasChocobo        = true;
    fixtureSession.character->chocobo.chocoboAppearance = 7;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry  zoneRegistry = MountZoneRegistry();
    SingleCommandRuntimeBuilder commandBuilder(ChocoboHelperScriptsRoot(), bahamut::map::kStaticActorIdBase | 0x00007101U, "IssueChocoboCommand");
    auto& [host, commandActorId, staticActorEntries, staticActors] = commandBuilder;
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "MapRuntime Chocobo rental command static actor catalog should build");
    bahamut::map::LuaHostMapRuntime luaRuntime = commandBuilder.BuildRuntime();
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, commandActorId, 0x410, 0x510, 0, "commandContent", IssueChocoboRentalCommandTail(1));
    BAHAMUT_REQUIRE(eventStart.has_value(), "MapRuntime Chocobo rental command packets should build");

    bahamut::map::MapRuntimeResult beginResult = runtime.ProcessSessionBegin(begin);
    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(beginResult.Succeeded(), "MapRuntime Chocobo rental command should prime session");
    BAHAMUT_REQUIRE(startResult.Succeeded(), "MapRuntime Chocobo rental command should process");
    BAHAMUT_REQUIRE(startResult.clientSends.size() == 3, "MapRuntime Chocobo rental command should send mount and end projections");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[0], bahamut::protocol::MapServerOpcode::ChocoboGrade), "MapRuntime Chocobo rental command should send chocobo appearance");
    BAHAMUT_REQUIRE(ReadUInt8At(startResult.clientSends[0].payload, 0x04) == 1, "MapRuntime Chocobo rental command should project rental minutes");
    BAHAMUT_REQUIRE(ReadUInt8At(startResult.clientSends[0].payload, 0x05) == 0, "an owner's rental should carry grade 0 so the client keeps the timer");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[1], bahamut::protocol::MapServerOpcode::SetActorSpeed), "rental mount should use the native speed owner");
    BAHAMUT_REQUIRE(ReadFloat32At(startResult.clientSends[1].payload, 0x10) == 9.0F, "rental mount should use the configured default run band");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[2], bahamut::protocol::MapServerOpcode::EndEvent), "MapRuntime Chocobo rental command should end event");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->chocobo.rentalExpireTime != 0 && session->character->chocobo.rentalMinLeft == 1), "MapRuntime Chocobo rental command should retain rental state in memory");
    const auto reloaded = bahamut::map::LoadCharacterCore(0x100U);
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->chocobo.rentalExpireTime == session->character->chocobo.rentalExpireTime);
}

TEST_CASE("Map runtime runs the ChangeChocoboAppearance command event", "[map][map-lua-runtime-mount]")
{
    bahamut::map::MapSession fixtureSession             = MakeSession();
    fixtureSession.character->chocobo.hasChocobo        = true;
    fixtureSession.character->chocobo.chocoboAppearance = 7;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    SingleCommandRuntimeBuilder                               commandBuilder(ChocoboHelperScriptsRoot(), bahamut::map::kStaticActorIdBase | 0x0000F102U, "ChangeChocoboAppearanceCommand");
    auto& [host, commandActorId, staticActorEntries, staticActors] = commandBuilder;
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "MapRuntime ChangeChocoboAppearance static actor catalog should build");
    bahamut::map::LuaHostMapRuntime luaRuntime = commandBuilder.BuildRuntime();
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, commandActorId, 0x410, 0x510, 0, "commandContent", ChangeChocoboAppearanceCommandTail(9));

    BAHAMUT_REQUIRE(eventStart.has_value(), "MapRuntime ChangeChocoboAppearance command packets should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(begin);
    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> setChocoboCalls =
        characterInterface.db.callsMatching(bahamut::map::kSetChocoboAppearanceSql);

    BAHAMUT_REQUIRE(beginResult.Succeeded(), "MapRuntime ChangeChocoboAppearance command should prime session");
    BAHAMUT_REQUIRE(startResult.Succeeded(), "MapRuntime ChangeChocoboAppearance command should process");
    BAHAMUT_REQUIRE(setChocoboCalls.size() == 1, "MapRuntime ChangeChocoboAppearance command should persist appearance helper");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(setChocoboCalls[0].params.at(1)) == 0x100, "MapRuntime ChangeChocoboAppearance command should persist character");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(setChocoboCalls[0].params.at(0)) == 9, "MapRuntime ChangeChocoboAppearance command should persist appearance");
    BAHAMUT_REQUIRE(startResult.clientSends.size() == 1, "MapRuntime ChangeChocoboAppearance command should only send EndEvent");
    BAHAMUT_REQUIRE(HasOpcode(startResult.clientSends[0], bahamut::protocol::MapServerOpcode::EndEvent), "MapRuntime ChangeChocoboAppearance command should end event");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->chocobo.chocoboAppearance.has_value() && *session->character->chocobo.chocoboAppearance == 9), "MapRuntime ChangeChocoboAppearance command should update session appearance");
}

namespace
{

std::uint32_t MountTestNowSeconds()
{
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(
                                          std::chrono::system_clock::now().time_since_epoch())
                                          .count());
}

struct MountRequestFixture
{
    static constexpr std::uint32_t kCommandActorId         = bahamut::map::kStaticActorIdBase | 0x000055FBU;
    static constexpr std::uint32_t kMountCommandActorId    = bahamut::map::kStaticActorIdBase | 12014U;
    static constexpr std::uint32_t kDismountCommandActorId = bahamut::map::kStaticActorIdBase | 12015U;

    bahamut::map::MapSession                                  seed = MakeSession();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database{ *seed.character };
    bahamut::map::ZoneRegistry                                zones;
    bahamut::lua::LuaHost                                     host{ ProjectScriptsRoot() };
    bahamut::map::StaticActorsBuildResult                     actors = bahamut::map::BuildStaticActors(
        std::vector<bahamut::map::StaticActorEntry>{
            { kCommandActorId, "ChocoboRideCommand", bahamut::map::StaticActorKind::Command },
            { kMountCommandActorId, "ChocoboRideCommand", bahamut::map::StaticActorKind::Command },
            { kDismountCommandActorId, "ChocoboRideCommand", bahamut::map::StaticActorKind::Command } });
    bahamut::map::LuaHostMapRuntime lua{ host, bahamut::map::BuildMapLuaStaticActorEntries(actors.actors), {}, {}, { { 23001, 12 } } };
    bahamut::map::SeededMapRuntime  runtime;

    explicit MountRequestFixture(bool permitted = true)
    : zones(MountZoneRegistry(permitted))
    , runtime(zones, lua)
    {
        REQUIRE(actors.Succeeded());
        REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
        Player().character->actorState = bahamut::protocol::map::kSetActorStatePassive;
    }

    bahamut::map::MapSession& Player()
    {
        auto* session = runtime.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    bahamut::map::MapRuntimeResult Ride(bool goobbue, std::uint32_t commandActorId = kCommandActorId)
    {
        const auto packet = BuildEventStartPacket(
            0x100, 0x100, commandActorId, 0x410, 0x510, 0, "commandContent", ChocoboRideCommandTail(goobbue));
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    }
};

void CheckMountRefusal(const bahamut::map::MapRuntimeResult& result, bool goobbue)
{
    REQUIRE(result.Succeeded());
    CHECK(std::none_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::ChocoboGrade) ||
                                  HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetCurrentMountGoobbue) ||
                                  HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMusic);
                       }));
    CHECK(bahamut::test::HasGameMessage(result.clientSends, goobbue ? 26020 : 26002));
    REQUIRE_FALSE(result.clientSends.empty());
    CHECK(HasOpcode(result.clientSends.back(), bahamut::protocol::MapServerOpcode::EndEvent));
}

} // namespace

TEST_CASE("Mount request for an owned mount succeeds", "[map][mount][map-lua-runtime-mount]")
{
    for (bool goobbue : { false, true })
    {
        MountRequestFixture fixture;
        auto&               player              = fixture.Player();
        player.character->chocobo.hasChocobo    = !goobbue;
        player.character->chocobo.hasGoobbue    = goobbue;
        player.character->chocobo.rentalMinLeft = 1;
        REQUIRE(fixture.Ride(goobbue).Succeeded());
        CHECK(player.character->chocobo.mountState == (goobbue ? bahamut::map::kCharacterMountStateGoobbue : bahamut::map::kCharacterMountStateChocobo));
        CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateMounted);
        CHECK(player.character->chocobo.rentalExpireTime == 0U);
        CHECK(player.character->chocobo.rentalMinLeft == 0U);
    }
}

TEST_CASE("Mount request for an unowned mount is refused", "[map][mount][map-lua-runtime-mount]")
{
    for (bool goobbue : { false, true })
    {
        MountRequestFixture fixture;
        CheckMountRefusal(fixture.Ride(goobbue), goobbue);
        CHECK(fixture.Player().character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
        CHECK(fixture.Player().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
        CHECK(fixture.Player().currentEventOwner == 0U);
    }
}

TEST_CASE("Mount combat request is refused", "[map][mount][map-lua-runtime-mount]")
{
    for (bool goobbue : { false, true })
    {
        for (bool drawn : { false, true })
        {
            MountRequestFixture fixture;
            auto&               player           = fixture.Player();
            player.character->chocobo.hasChocobo = true;
            player.character->chocobo.hasGoobbue = true;
            if (drawn)
            {
                player.character->actorState = bahamut::protocol::map::kSetActorStateActive;
            }
            else
            {
                auto& mob  = fixture.runtime.Mobs().GetOrCreate(0x500U);
                mob.zoneId = player.zoneId;
                mob.enmity.AddEnmity(player.character->id, 1.0);
            }
            const auto oldState = player.character->actorState;
            CheckMountRefusal(fixture.Ride(goobbue), goobbue);
            CHECK(player.character->actorState == oldState);
            CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
        }
    }
}

TEST_CASE("Mount forbidden zone request is refused", "[map][mount][map-lua-runtime-mount]")
{
    for (bool goobbue : { false, true })
    {
        MountRequestFixture fixture(false);
        fixture.Player().character->chocobo.hasChocobo = true;
        fixture.Player().character->chocobo.hasGoobbue = true;
        CheckMountRefusal(fixture.Ride(goobbue), goobbue);
        CHECK(fixture.Player().character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
        CHECK(fixture.Player().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    }
}

TEST_CASE("Mount rental request before expiry succeeds", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    REQUIRE(fixture.Ride(false).Succeeded());
    const auto& chocobo = fixture.Player().character->chocobo;
    CHECK(chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK_FALSE(chocobo.hasChocobo);
    CHECK_FALSE(chocobo.hasGoobbue);
    CHECK(chocobo.rentalExpireTime > MountTestNowSeconds());
}

TEST_CASE("Mount rental-only Goobbue request is refused", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    CheckMountRefusal(fixture.Ride(true), true);
    CHECK(fixture.Player().character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(fixture.Player().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
}

TEST_CASE("Mount rental dismount clears the owned remount timer", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    auto&               player           = fixture.Player();
    player.character->chocobo.hasChocobo = true;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    const auto expiry = player.character->chocobo.rentalExpireTime;
    REQUIRE(fixture.Ride(false).Succeeded());
    CHECK(player.character->chocobo.rentalExpireTime == expiry);
    const auto dismount = fixture.Ride(false);
    REQUIRE(dismount.Succeeded());
    CHECK(bahamut::test::HasGameMessage(dismount.clientSends, 26004));
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    const auto surrendered = bahamut::map::LoadCharacterCore(0x100U);
    REQUIRE(surrendered.Succeeded());
    CHECK(surrendered.character->chocobo.rentalExpireTime == 0U);
    const auto remount = fixture.Ride(false);
    REQUIRE(remount.Succeeded());
    const auto appearance = std::find_if(remount.clientSends.begin(), remount.clientSends.end(), [](const auto& packet)
                                         {
                                             return HasOpcode(packet, bahamut::protocol::MapServerOpcode::ChocoboGrade);
                                         });
    REQUIRE(appearance != remount.clientSends.end());
    CHECK(ReadUInt32At(appearance->payload, 0) == 0U);
    CHECK(ReadUInt8At(appearance->payload, 4) == 0U);
    fixture.runtime.TickWorld(static_cast<std::uint64_t>(expiry) * 1000U);
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateMounted);
}

TEST_CASE("Mount owned Goobbue clears a pending rental", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    auto&               player           = fixture.Player();
    player.character->chocobo.hasGoobbue = true;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    const auto expiry = player.character->chocobo.rentalExpireTime;
    REQUIRE(fixture.Ride(true).Succeeded());
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    fixture.runtime.TickWorld(static_cast<std::uint64_t>(expiry) * 1000U);
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateGoobbue);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateMounted);
}

TEST_CASE("Mount real command ids preserve mount and dismount intent", "[map][mount][map-lua-runtime-mount]")
{
    using Fixture             = MountRequestFixture;
    const auto rideSpeedSends = [](const bahamut::map::MapRuntimeResult& result)
    {
        return std::count_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                             {
                                 return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed) ||
                                        HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMusic) ||
                                        HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState) ||
                                        HasOpcode(packet, bahamut::protocol::MapServerOpcode::ChocoboGrade);
                             });
    };

    MountRequestFixture fixture;
    auto&               player                  = fixture.Player();
    player.character->chocobo.hasChocobo        = true;
    player.character->chocobo.chocoboAppearance = 7;

    // Mount, then dismount, then a redundant dismount must do nothing.
    REQUIRE(fixture.Ride(false, Fixture::kMountCommandActorId).Succeeded());
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateMounted);

    const auto dismount = fixture.Ride(false, Fixture::kDismountCommandActorId);
    REQUIRE(dismount.Succeeded());
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStatePassive);

    const auto redundantDismount = fixture.Ride(false, Fixture::kDismountCommandActorId);
    REQUIRE(redundantDismount.Succeeded());
    CHECK(rideSpeedSends(redundantDismount) == 0);
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    CHECK(player.currentEventOwner == 0U);
    REQUIRE_FALSE(redundantDismount.clientSends.empty());
    CHECK(HasOpcode(redundantDismount.clientSends.back(), bahamut::protocol::MapServerOpcode::EndEvent));

    // A mount while already mounted must not dismount.
    REQUIRE(fixture.Ride(false, Fixture::kMountCommandActorId).Succeeded());
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    const auto redundantMount = fixture.Ride(false, Fixture::kMountCommandActorId);
    REQUIRE(redundantMount.Succeeded());
    CHECK(rideSpeedSends(redundantMount) == 0);
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateMounted);

    // A matching dismount still works.
    REQUIRE(fixture.Ride(false, Fixture::kDismountCommandActorId).Succeeded());
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
}

TEST_CASE("Mount ride dismount bypasses mount validation", "[map][mount][map-lua-runtime-mount]")
{
    for (bool mountStateOnly : { false, true })
    {
        MountRequestFixture fixture(false);
        auto&               player           = fixture.Player();
        player.character->chocobo.mountState = mountStateOnly ? bahamut::map::kCharacterMountStateChocobo : bahamut::map::kCharacterMountStateNone;
        player.character->actorState         = mountStateOnly ? bahamut::protocol::map::kSetActorStatePassive : bahamut::protocol::map::kSetActorStateMounted;
        auto& mob                            = fixture.runtime.Mobs().GetOrCreate(0x500U);
        mob.zoneId                           = player.zoneId;
        mob.enmity.AddEnmity(player.character->id, 1.0);
        const auto result = fixture.Ride(false);
        REQUIRE(result.Succeeded());
        CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
        CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
        CHECK(player.currentEventOwner == 0U);
        CHECK(std::none_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                           {
                               return HasOpcode(packet, bahamut::protocol::MapServerOpcode::ChocoboGrade) ||
                                      HasOpcode(packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1);
                           }));
    }
}

TEST_CASE("Mount rental survives a zone transfer and expires online", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    REQUIRE(bahamut::map::StartChocoboRental(*fixture.Player().character, 2U, 3999999880U).Succeeded());
    bahamut::map::SeededMapRuntime restarted(fixture.zones, fixture.lua);
    REQUIRE(restarted.ProcessSessionBegin({ 0x100U, false }).Succeeded());
    auto* player = restarted.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    CHECK(player->character->chocobo.rentalExpireTime == 4000000000U);
    CHECK(player->character->chocobo.rentalMinLeft == 255U);
    CHECK_FALSE(player->character->chocobo.hasChocobo);
    CHECK(player->character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK(player->character->actorState == bahamut::protocol::map::kSetActorStateMounted);
    restarted.TickWorld(3999999999000ULL);
    CHECK(player->character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK(player->character->chocobo.rentalExpireTime == 4000000000U);
    restarted.TickWorld(4000000000000ULL);
    CHECK(player->character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player->character->chocobo.rentalExpireTime == 0U);
    CHECK(player->character->chocobo.rentalMinLeft == 0U);
    CHECK(player->character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    const auto loaded = bahamut::map::LoadCharacterCore(0x100U);
    REQUIRE(loaded.Succeeded());
    CHECK(loaded.character->chocobo.rentalExpireTime == 0U);
}

namespace
{

// A new map runtime over the same rows, which is what a relog or a transfer loads.
struct ReloadFixture
{
    bahamut::map::ZoneRegistry     zones;
    bahamut::map::SeededMapRuntime runtime;

    ReloadFixture(bahamut::map::LuaHostMapRuntime& lua, bool isLogin, bool permitted = true)
    : zones(MountZoneRegistry(permitted))
    , runtime(zones, lua)
    {
        REQUIRE(runtime.ProcessSessionBegin({ 0x100U, isLogin }).Succeeded());
    }

    const bahamut::map::MapSession& Player()
    {
        auto* session = runtime.Sessions().GetSession(0x100U);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }
};

void CheckRidingRental(const bahamut::map::MapSession& player, std::uint32_t expiry)
{
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateMounted);
    CHECK(player.character->chocobo.rentalExpireTime == expiry);
    CHECK(player.character->chocobo.rentalMinLeft == 10U);
    CHECK(player.speedProfile.run == bahamut::map::kMountedPlayerSpeedProfile.run);
}

void CheckOnFoot(const bahamut::map::MapSession& player)
{
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player.character->actorState != bahamut::protocol::map::kSetActorStateMounted);
    CHECK(player.speedProfile.run != bahamut::map::kMountedPlayerSpeedProfile.run);
}

void CheckRentalSpent(const bahamut::map::MapSession& player)
{
    CheckOnFoot(player);
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    const auto loaded = bahamut::map::LoadCharacterCore(0x100U);
    REQUIRE(loaded.Succeeded());
    CHECK(loaded.character->chocobo.rentalExpireTime == 0U);
    CHECK(loaded.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
}

void StoreMountedActorState()
{
    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET actor_state = ? WHERE id = ?", bahamut::protocol::map::kSetActorStateMounted, 0x100U) != nullptr);
}

} // namespace

TEST_CASE("Mount rider is dismounted by a KO", "[map][mount][map-lua-runtime-mount]")
{
    for (const bool goobbue : { false, true })
    {
        CAPTURE(goobbue);
        MountRequestFixture fixture;
        auto&               player           = fixture.Player();
        player.character->chocobo.hasChocobo = !goobbue;
        player.character->chocobo.hasGoobbue = goobbue;
        player.character->parameters.hp      = 100U;
        REQUIRE(fixture.Ride(goobbue).Succeeded());
        const auto result = fixture.runtime.DamagePlayer(0x100, 0x200, 65535U, 1000U);
        REQUIRE(result.Succeeded());
        REQUIRE(player.IsKO());
        CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
        CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateDead);
        CHECK(std::any_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                          {
                              return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed) &&
                                     ReadFloat32At(packet.payload, 0x10) ==
                                         static_cast<float>(bahamut::map::ActiveMapSettings().baseSpeed / 10.0);
                          }));
    }
}

TEST_CASE("Mount rental login arrives on foot and spends the rental", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 10).Succeeded());
    REQUIRE(fixture.Ride(false).Succeeded());

    SECTION("after a lost client with no session end")
    {
        ReloadFixture relog(fixture.lua, true);
        CheckRentalSpent(relog.Player());
        CHECK(relog.Player().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    }

    SECTION("after a session end")
    {
        // The end saves HP, and the seeded zero would store a KO.
        fixture.Player().character->parameters.hp = 100U;
        REQUIRE(fixture.runtime.ProcessSessionEnd({ 0x100U }).Succeeded());
        ReloadFixture relog(fixture.lua, true);
        CheckRentalSpent(relog.Player());
    }

    SECTION("with the mounted actor state stored")
    {
        StoreMountedActorState();
        ReloadFixture relog(fixture.lua, true);
        CheckRentalSpent(relog.Player());
        CHECK(relog.Player().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    }

    SECTION("in a zone that forbids riding")
    {
        ReloadFixture relog(fixture.lua, true, false);
        CheckRentalSpent(relog.Player());
    }

    SECTION("a KO rider stays KO")
    {
        REQUIRE(bahamut::map::SavePlayerPools(0x100U, 0U, 0U, false).Succeeded());
        ReloadFixture relog(fixture.lua, true);
        CheckRentalSpent(relog.Player());
        CHECK(relog.Player().character->actorState == bahamut::protocol::map::kSetActorStateDead);
    }
}

TEST_CASE("Mount rental login is refused while the rental cannot be ended", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 10).Succeeded());
    fixture.database.db.onFailure(std::string(bahamut::map::kSaveChocoboRentalSql), 0U);
    bahamut::map::SeededMapRuntime restarted(fixture.zones, fixture.lua);
    CHECK_FALSE(restarted.ProcessSessionBegin({ 0x100U, true }).Succeeded());
    CHECK(restarted.Sessions().GetSession(0x100U) == nullptr);
}

TEST_CASE("Mount rental zone transfer keeps the rider mounted", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 10).Succeeded());
    REQUIRE(fixture.Ride(false).Succeeded());
    const auto expiry = fixture.Player().character->chocobo.rentalExpireTime;

    SECTION("where riding is permitted")
    {
        ReloadFixture transfer(fixture.lua, false);
        CheckRidingRental(transfer.Player(), expiry);
    }

    SECTION("in a zone that forbids riding the rider walks and the rental runs on")
    {
        {
            ReloadFixture transfer(fixture.lua, false, false);
            CheckOnFoot(transfer.Player());
            CHECK(transfer.Player().character->chocobo.rentalExpireTime == expiry);
        }
        ReloadFixture permitted(fixture.lua, false);
        CheckRidingRental(permitted.Player(), expiry);
    }

    SECTION("a KO rider arrives on foot")
    {
        REQUIRE(bahamut::map::SavePlayerPools(0x100U, 0U, 0U, false).Succeeded());
        ReloadFixture transfer(fixture.lua, false);
        CheckOnFoot(transfer.Player());
        CHECK(transfer.Player().character->actorState == bahamut::protocol::map::kSetActorStateDead);
        CHECK(transfer.Player().character->chocobo.rentalExpireTime == expiry);
    }

    SECTION("a rental that expired offline is gone")
    {
        REQUIRE(bahamut::map::SaveChocoboRental(0x100U, MountTestNowSeconds() - 1U).Succeeded());
        ReloadFixture transfer(fixture.lua, false);
        CheckOnFoot(transfer.Player());
        CHECK(transfer.Player().character->chocobo.rentalExpireTime == 0U);
    }
}

TEST_CASE("Mount owned mount login arrives on foot", "[map][mount][map-lua-runtime-mount]")
{
    for (const bool goobbue : { false, true })
    {
        for (const bool isLogin : { true, false })
        {
            CAPTURE(goobbue, isLogin);
            MountRequestFixture fixture;
            REQUIRE(bahamut::db::PreparedStmt(
                        "INSERT INTO chara_chocobo (character_id, has_chocobo, has_goobbue) VALUES (?, ?, ?) "
                        "ON DUPLICATE KEY UPDATE has_chocobo = VALUES(has_chocobo), has_goobbue = VALUES(has_goobbue)",
                        0x100U,
                        !goobbue,
                        goobbue) != nullptr);
            StoreMountedActorState();
            ReloadFixture reload(fixture.lua, isLogin);
            CheckOnFoot(reload.Player());
            CHECK(reload.Player().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
        }
    }
}

TEST_CASE("Mount expired rental dismounts when cleanup fails", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    auto&               player                 = fixture.Player();
    player.character->chocobo.rentalExpireTime = 1U;
    player.character->chocobo.rentalMinLeft    = 1U;
    player.character->chocobo.mountState       = bahamut::map::kCharacterMountStateChocobo;
    player.character->actorState               = bahamut::protocol::map::kSetActorStateMounted;
    player.speedProfile                        = bahamut::map::kMountedPlayerSpeedProfile;
    fixture.database.db.onFailure(std::string(bahamut::map::kSaveChocoboRentalSql), 0U);
    fixture.runtime.TickWorld(1000U);
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
}

TEST_CASE("Mount rental tick dismounts at expiry", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    REQUIRE(fixture.Ride(false).Succeeded());
    const auto expiryMillis = static_cast<std::uint64_t>(fixture.Player().character->chocobo.rentalExpireTime) * 1000U;
    fixture.runtime.TickWorld(expiryMillis - 1U);
    CHECK(fixture.Player().character->actorState == bahamut::protocol::map::kSetActorStateMounted);
    fixture.runtime.TickWorld(expiryMillis);
    const auto& player = fixture.Player();
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    const auto sends = fixture.runtime.DrainPendingSessionSends(0x100);
    CHECK(std::any_of(sends.begin(), sends.end(), [](const auto& packet)
                      {
                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState) &&
                                 ReadUInt32At(packet.payload, 0) == bahamut::protocol::map::kSetActorStatePassive;
                      }));
    CHECK(std::any_of(sends.begin(), sends.end(), [](const auto& packet)
                      {
                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetHasChocobo) &&
                                 ReadUInt8At(packet.payload, 0) == 0U;
                      }));
    CHECK(std::any_of(sends.begin(), sends.end(), [](const auto& packet)
                      {
                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed) &&
                                 ReadFloat32At(packet.payload, 0x10) ==
                                     static_cast<float>(bahamut::map::ActiveMapSettings().baseSpeed / 10.0);
                      }));
    CheckMountRefusal(fixture.Ride(false), false);
}

TEST_CASE("Mount expired rental ride command dismounts", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    auto&               player = fixture.Player();
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    REQUIRE(fixture.Ride(false).Succeeded());
    player.character->chocobo.rentalExpireTime = MountTestNowSeconds() - 1U;
    const auto result                          = fixture.Ride(false);
    REQUIRE(result.Succeeded());
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    CHECK(player.currentEventOwner == 0U);
    CHECK(bahamut::test::CountGameMessages(result.clientSends, 26004) == 1);
    CHECK(std::none_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::ChocoboGrade);
                       }));
    REQUIRE_FALSE(result.clientSends.empty());
    CHECK(HasOpcode(result.clientSends.back(), bahamut::protocol::MapServerOpcode::EndEvent));
}

TEST_CASE("Mount unmounted rental expiry preserves speed", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    auto&               player = fixture.Player();
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    player.speedProfile     = bahamut::map::kMountedPlayerSpeedProfile;
    const auto profile      = player.speedProfile;
    const auto expiryMillis = static_cast<std::uint64_t>(player.character->chocobo.rentalExpireTime) * 1000U;
    static_cast<void>(fixture.runtime.DrainPendingSessionSends(0x100));
    fixture.runtime.TickWorld(expiryMillis);
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    CHECK(player.speedProfile.stop == profile.stop);
    CHECK(player.speedProfile.walk == profile.walk);
    CHECK(player.speedProfile.run == profile.run);
    CHECK(player.speedProfile.active == profile.active);
    CHECK(player.speedProfile.absoluteSpeed == profile.absoluteSpeed);
    const auto sends = fixture.runtime.DrainPendingSessionSends(0x100);
    CHECK(std::none_of(sends.begin(), sends.end(), [](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed) ||
                                  HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState) ||
                                  HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMusic);
                       }));
}

TEST_CASE("Mount Goobbue ignores a stale rental expiry", "[map][mount][map-lua-runtime-mount]")
{
    MountRequestFixture fixture;
    auto&               player           = fixture.Player();
    player.character->chocobo.hasGoobbue = true;
    REQUIRE(fixture.Ride(true).Succeeded());
    REQUIRE(fixture.runtime.StartChocoboRental(0x100, 0x100, 1).Succeeded());
    const auto expiryMillis = static_cast<std::uint64_t>(player.character->chocobo.rentalExpireTime) * 1000U;
    static_cast<void>(fixture.runtime.DrainPendingSessionSends(0x100));
    fixture.runtime.TickWorld(expiryMillis);
    CHECK(player.character->chocobo.rentalExpireTime == 0U);
    CHECK(player.character->chocobo.rentalMinLeft == 0U);
    CHECK(player.character->chocobo.mountState == bahamut::map::kCharacterMountStateGoobbue);
    CHECK(player.character->actorState == bahamut::protocol::map::kSetActorStateMounted);
    const auto sends = fixture.runtime.DrainPendingSessionSends(0x100);
    CHECK(std::none_of(sends.begin(), sends.end(), [](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed);
                       }));
}

TEST_CASE("Mount expired rental request is refused", "[map][mount][map-lua-runtime-mount]")
{
    for (bool goobbue : { false, true })
    {
        MountRequestFixture fixture;
        fixture.Player().character->chocobo.rentalExpireTime = MountTestNowSeconds() - 1U;
        fixture.Player().character->chocobo.rentalMinLeft    = 1;
        CheckMountRefusal(fixture.Ride(goobbue), goobbue);
        CHECK(fixture.Player().character->chocobo.rentalExpireTime == 0U);
        CHECK(fixture.Player().character->chocobo.rentalMinLeft == 0U);
        CHECK(fixture.Player().character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
        CHECK(fixture.Player().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    }
}
