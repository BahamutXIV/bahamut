#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map/map_runtime_movement.h"
#include "map_runtime_tests_common.h"
#include <catch2/generators/catch_generators.hpp>

#include "lua/gathering_catalog.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

static std::vector<bahamut::protocol::map::CommandResult> MakeCommandResults(std::size_t count)
{
    std::vector<bahamut::protocol::map::CommandResult> actions;
    actions.reserve(count);

    for (std::size_t index = 0; index < count; ++index)
    {
        actions.push_back(
            bahamut::protocol::map::CommandResult{
                static_cast<std::uint32_t>(0x2000 + index),
                static_cast<std::uint16_t>(100 + index),
                static_cast<std::uint16_t>(300 + index),
                static_cast<std::uint32_t>(0x5000 + index),
                static_cast<std::uint8_t>(0x10 + index),
                static_cast<std::uint8_t>(0x20 + index) });
    }

    return actions;
}

TEST_CASE("Disengage enmity clear requires an NPC target", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "disengage guard setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "disengage guard stream should build");

    static_cast<void>(RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes));

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "disengage guard should have a loaded character");

    // Enmity-clear 0x0195 crashes when sourced to a non-NPC actor.
    session->character->actorState                     = bahamut::protocol::map::kSetActorStateActive;
    session->currentTarget                             = 0x100;
    bahamut::map::EventRuntimeResult selfResult        = runtime.DisengagePlayer(0x100);
    bool                             selfHasEnmityPair = false;
    for (const bahamut::protocol::SubPacket& packet : selfResult.clientSends)
    {
        const std::uint16_t opcode = packet.GameOpcode().value_or(0);
        if (opcode == 0x0195 || opcode == 0x00DE)
        {
            selfHasEnmityPair = true;
        }
    }
    BAHAMUT_REQUIRE((selfResult.Succeeded() && !selfResult.clientSends.empty()), "self-target disengage should still flip the weapon state");
    BAHAMUT_REQUIRE(!selfHasEnmityPair, "the enmity-clear pair must not ship for a non-npc prior target");

    const std::uint32_t npcTarget              = bahamut::map::MakeNpcActorId(133, 7);
    session->character->actorState             = bahamut::protocol::map::kSetActorStateActive;
    session->currentTarget                     = npcTarget;
    bahamut::map::EventRuntimeResult npcResult = runtime.DisengagePlayer(0x100);
    std::optional<std::uint32_t>     enmitySourceId;
    bool                             hasResetHead = false;
    for (const bahamut::protocol::SubPacket& packet : npcResult.clientSends)
    {
        const std::uint16_t opcode = packet.GameOpcode().value_or(0);
        if (opcode == 0x0195)
        {
            enmitySourceId = packet.header.sourceId;
        }
        else if (opcode == 0x00DE)
        {
            hasResetHead = true;
        }
    }

    BAHAMUT_REQUIRE((enmitySourceId.has_value() && *enmitySourceId == npcTarget), "an npc prior target should ship the enmity clear sourced to it");
    BAHAMUT_REQUIRE(hasResetHead, "an npc prior target should ship the reset-head companion");
}

TEST_CASE("Disengage flushes the battle command when already passive", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStatePassive;
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "passive disengage flush setup should have a session");

    bahamut::map::BattleCommandRequest request;
    request.sourceActorId = 0x100;
    request.targetActorId = 0x300;
    request.commandType   = bahamut::map::BattleCommandType::Magic;
    const bahamut::map::BattleCommandQueueResult queueResult =
        session->activeBattleCommand.QueueWithTimings(request, 1000, 2500, 1000, 1250);
    session->attackTarget        = request.targetActorId;
    session->isAutoAttackEnabled = true;

    bahamut::map::EventRuntimeResult result = runtime.DisengagePlayer(0x100);

    bool sawCastClear = false;
    bool sawModeState = false;
    for (const auto& packet : result.clientSends)
    {
        sawModeState       = sawModeState || HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState);
        const auto command = FindProperty(packet, "playerWork.castCommandClient");
        const auto end     = FindProperty(packet, "playerWork.castEndClient");
        sawCastClear       = sawCastClear ||
                             (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) &&
                              command.has_value() && command->size == sizeof(std::uint32_t) &&
                              end.has_value() && end->size == sizeof(std::uint32_t) &&
                              ReadUInt32At(packet.payload, command->valueOffset) == 0U &&
                              ReadUInt32At(packet.payload, end->valueOffset) == 0U);
    }

    BAHAMUT_REQUIRE(queueResult == bahamut::map::BattleCommandQueueResult::Accepted, "passive disengage flush should begin with a busy command slot");
    BAHAMUT_REQUIRE(result.Succeeded(), "passive disengage flush should succeed");
    BAHAMUT_REQUIRE(!sawModeState, "an already-Passive disengage should not emit a mode packet");
    BAHAMUT_REQUIRE(sawCastClear, "an already-Passive disengage should clear its queued Magic presentation");
    BAHAMUT_REQUIRE(session->activeBattleCommand.CurrentState() == bahamut::map::BattleCommandState::Idle, "disengage should clear the in-flight battle command");
    BAHAMUT_REQUIRE(session->activeBattleCommand.CurrentRequest().commandType == bahamut::map::BattleCommandType::None, "disengage should clear the in-flight command request");
    BAHAMUT_REQUIRE((!session->isAutoAttackEnabled && session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget), "disengage should still disarm auto-attack while already Passive");
}

TEST_CASE("Map runtime adds an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.AddActor(0x100, 0x300, bahamut::protocol::map::kAddActorSpawnValue);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime add actor should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime add actor should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::AddActor), "runtime add actor should send AddActor");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime add actor should write source actor");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[0] == bahamut::protocol::map::kAddActorSpawnValue, "runtime add actor should write spawn value");
}

TEST_CASE("Map runtime removes an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.RemoveActor(0x100, 0x300);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime remove actor should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime remove actor should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::RemoveActor), "runtime remove actor should send RemoveActor");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime remove actor should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x300, "runtime remove actor should write actor id");
}

TEST_CASE("Map runtime instantiates an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const std::vector<std::uint8_t> encodedInitParams = {
        0x02,
        static_cast<std::uint8_t>('a'),
        0x00,
        bahamut::protocol::game::support::LUA_PARAM_END
    };
    bahamut::map::EventRuntimeResult result =
        runtime.ActorInstantiate(
            0x100,
            0x300,
            "actor",
            "/Chara/Player/Player",
            encodedInitParams);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor instantiate should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor instantiate should send one packet");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::ActorInstantiate), "runtime actor instantiate should send ActorInstantiate");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor instantiate should write source actor");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x00) == 0, "runtime actor instantiate should write instance id");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x02) == 0x3040, "runtime actor instantiate should write flags");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x04, "actor"), "runtime actor instantiate should write object name");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x24, "/Chara/Player/Player"), "runtime actor instantiate should write class name");
    BAHAMUT_REQUIRE((result.clientSends[0].payload[0x44] == encodedInitParams[0] && result.clientSends[0].payload[0x45] == encodedInitParams[1] && result.clientSends[0].payload[0x46] == encodedInitParams[2] && result.clientSends[0].payload[0x47] == encodedInitParams[3]), "runtime actor instantiate should write encoded init params");
}

TEST_CASE("Map runtime rejects actor instantiation with oversized params", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const std::vector<std::uint8_t>  oversizedInitParams(0xC5, 0);
    bahamut::map::EventRuntimeResult result =
        runtime.ActorInstantiate(
            0x100,
            0x300,
            "actor",
            "/Chara/Player/Player",
            oversizedInitParams);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor instantiate should reject oversized params");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::PacketBuildFailed, "runtime actor instantiate oversized params should report packet failure");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor instantiate oversized params should not send packets");
}

TEST_CASE("Map runtime sends the unknown actor helper packets", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult unknown0xF =
        runtime.Unknown0xF(0x100, 0x300);
    bahamut::map::EventRuntimeResult unknown0x132 =
        runtime.Unknown0x132(0x100, 0x300, 0x0100, "commandRequest");

    BAHAMUT_REQUIRE(unknown0xF.Succeeded(), "runtime unknown 0xF should succeed");
    BAHAMUT_REQUIRE(unknown0xF.clientSends.size() == 1, "runtime unknown 0xF should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(unknown0xF.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xF), "runtime unknown 0xF should send Unknown0xF");
    BAHAMUT_REQUIRE(unknown0xF.clientSends[0].header.sourceId == 0x300, "runtime unknown 0xF should write source actor");
    BAHAMUT_REQUIRE(unknown0x132.Succeeded(), "runtime unknown 0x132 should succeed");
    BAHAMUT_REQUIRE(unknown0x132.clientSends.size() == 1, "runtime unknown 0x132 should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(unknown0x132.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0x132), "runtime unknown 0x132 should send Unknown0x132");
    BAHAMUT_REQUIRE(unknown0x132.clientSends[0].header.sourceId == 0x300, "runtime unknown 0x132 should write source actor");
    BAHAMUT_REQUIRE(ReadUInt16At(unknown0x132.clientSends[0].payload, 0x00) == 0x0100, "runtime unknown 0x132 should write number");
    BAHAMUT_REQUIRE(PayloadMatchesString(unknown0x132.clientSends[0], 0x02, "commandRequest"), "runtime unknown 0x132 should write function name");
}

TEST_CASE("Map runtime sets the actor zoning flag", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorIsZoning(0x100, 0x300, true);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor zoning should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor zoning should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag), "runtime actor zoning should send SetActorIsZoning");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor zoning should write source actor");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[0] == 1, "runtime actor zoning should write dim flag");
}

TEST_CASE("Map runtime rejects actor lifecycle calls without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.AddActor(0x100, 0);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor lifecycle should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime actor lifecycle should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor lifecycle should not send without actor");
}

TEST_CASE("Map runtime sets actor speed", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "runtime actor speed session should exist");
    session->speedMultiplier = 3.0F;

    bahamut::map::EventRuntimeResult result =
        runtime.Movement().SetActorSpeed(0x100, 0x300, 0.0F, 1.5F, 4.5F, 6.0F);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor speed should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor speed should send one packet");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorSpeed), "runtime actor speed should send SetActorSpeed");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor speed should write source actor");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x00) == 0.0F, "runtime actor speed should write stop speed");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0, "runtime actor speed should write stop index");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x08) == 1.5F, "runtime actor speed should write walk speed");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x0C) == 1, "runtime actor speed should write walk index");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x10) == 4.5F, "runtime actor speed should write run speed");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x14) == 2, "runtime actor speed should write run index");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x18) == 6.0F, "runtime actor speed should write active speed");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x1C) == 3, "runtime actor speed should write active index");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x80) == 4, "runtime actor speed should write footer");
    BAHAMUT_REQUIRE((session->speedProfile.walk == 2.0F && session->speedProfile.run == 5.0F), "non-player actor speed should not replace player profile");
}

TEST_CASE("Player speed profile and multiplier share state", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const bahamut::map::EventRuntimeResult mount =
        runtime.Movement().SetActorSpeed(0x100, 0x100, 0.0F, 5.0F, 10.0F, 10.0F);
    const bahamut::map::EventRuntimeResult speedUp =
        runtime.Movement().SetPlayerSpeedMultiplier(0x100, 0x100, 3.0F);
    const bahamut::map::EventRuntimeResult dismount =
        runtime.Movement().SetActorSpeed(0x100, 0x100, 0.0F, 2.0F, 5.0F, 5.0F);
    const bahamut::map::EventRuntimeResult wrongTarget =
        runtime.Movement().SetPlayerSpeedMultiplier(0x100, 0x300, 4.0F);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(mount.Succeeded(), "player mounted speed profile should apply");
    BAHAMUT_REQUIRE(mount.clientSends.size() == 1, "mount should send one speed packet");
    BAHAMUT_REQUIRE(ReadFloat32At(mount.clientSends[0].payload, 0x00) == 0.0F, "mount should send stop 0");
    BAHAMUT_REQUIRE(ReadFloat32At(mount.clientSends[0].payload, 0x08) == 5.0F, "mount should send walk 5");
    BAHAMUT_REQUIRE(ReadFloat32At(mount.clientSends[0].payload, 0x10) == 10.0F, "mount should send run 10");
    BAHAMUT_REQUIRE(ReadFloat32At(mount.clientSends[0].payload, 0x18) == 10.0F, "mount should send active 10");
    BAHAMUT_REQUIRE(ReadUInt32At(mount.clientSends[0].payload, 0x80) == 4, "mount should preserve the four-band packet layout");
    BAHAMUT_REQUIRE(speedUp.Succeeded(), "player speed multiplier should apply to mounted profile");
    BAHAMUT_REQUIRE(speedUp.clientSends.size() == 1, "mounted multiplier should send one speed packet");
    BAHAMUT_REQUIRE(ReadFloat32At(speedUp.clientSends[0].payload, 0x08) == 12.75F, "3x explicit mounted profile should cap walk proportionally");
    BAHAMUT_REQUIRE(ReadFloat32At(speedUp.clientSends[0].payload, 0x10) == 25.5F, "3x mounted profile should cap run at 25.5");
    BAHAMUT_REQUIRE(ReadFloat32At(speedUp.clientSends[0].payload, 0x18) == 25.5F, "3x mounted profile should cap active at 25.5");
    BAHAMUT_REQUIRE(dismount.Succeeded(), "player dismounted speed profile should apply");
    BAHAMUT_REQUIRE(dismount.clientSends.size() == 1, "dismount should send one speed packet");
    BAHAMUT_REQUIRE(ReadFloat32At(dismount.clientSends[0].payload, 0x08) == 6.0F, "dismount should retain 3x multiplier for walk");
    BAHAMUT_REQUIRE(ReadFloat32At(dismount.clientSends[0].payload, 0x10) == 15.0F, "dismount should retain 3x multiplier for run");
    BAHAMUT_REQUIRE(ReadFloat32At(dismount.clientSends[0].payload, 0x18) == 15.0F, "dismount should retain 3x multiplier for active");
    BAHAMUT_REQUIRE((session != nullptr && session->speedMultiplier == 3.0F), "profile changes should preserve the session multiplier");
    BAHAMUT_REQUIRE((!wrongTarget.Succeeded() && wrongTarget.error == bahamut::map::EventRuntimeError::MissingEventTarget && wrongTarget.clientSends.empty()), "player multiplier should reject a non-player actor target");
    BAHAMUT_REQUIRE((session != nullptr && session->speedMultiplier == 3.0F), "wrong-target multiplier should not mutate player state");
    BAHAMUT_REQUIRE((session != nullptr && session->speedProfile.walk == 2.0F && session->speedProfile.run == 5.0F && session->speedProfile.active == 5.0F), "dismount should persist the raw on-foot profile");
}

TEST_CASE("Map runtime sets actor position", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::CharacterPosition position;
    position.x        = 1.500F;
    position.y        = 2.250F;
    position.z        = 3.750F;
    position.rotation = 1.250F;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorPosition(
            0x100,
            0x300,
            0xFFFFFFFF,
            position,
            bahamut::protocol::map::kSetActorPositionSpawnTypeWarpDuty,
            true);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor position should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor position should send one packet");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorPosition), "runtime actor position should send SetActorPosition");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor position should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0, "runtime actor position should write leading zero");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0xFFFFFFFF, "runtime actor position should write actor id field");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x08) == 1.5F, "runtime actor position should write x");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x0C) == 2.25F, "runtime actor position should write y");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x10) == 3.75F, "runtime actor position should write z");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x14) == 1.25F, "runtime actor position should write rotation");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x24) == bahamut::protocol::map::kSetActorPositionSpawnTypeWarpDuty, "runtime actor position should write spawn type");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x26) == 1, "runtime actor position should write zoning-player flag");
}

TEST_CASE("Map runtime moves an actor to a position", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::CharacterPosition position;
    position.x        = 11.500F;
    position.y        = 12.250F;
    position.z        = 13.750F;
    position.rotation = 2.250F;

    bahamut::map::EventRuntimeResult result =
        runtime.MoveActorToPosition(0x100, 0x300, position, 2);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime move actor should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime move actor should send one packet");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::MoveActorToPosition), "runtime move actor should send MoveActorToPosition");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime move actor should write source actor");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == 0, "runtime move actor should zero leading payload");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x08) == 11.5F, "runtime move actor should write x");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x0C) == 12.25F, "runtime move actor should write y");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x10) == 13.75F, "runtime move actor should write z");
    BAHAMUT_REQUIRE(ReadFloat32At(result.clientSends[0].payload, 0x14) == 2.25F, "runtime move actor should write rotation");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x18) == 2, "runtime move actor should write move state");
}

TEST_CASE("Map runtime starts a countdown", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.StartCountdown(0x100, 0x300, 10, 0x1122334455667788);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime start countdown should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime start countdown should send one packet");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::StartCountdown), "runtime start countdown should send StartCountdown");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime start countdown should write source actor");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[0] == 10, "runtime start countdown should write countdown length");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x08) == 0x1122334455667788, "runtime start countdown should write sync time");
    for (std::size_t offset = 0x18; offset < 0x38; ++offset)
    {
        BAHAMUT_REQUIRE(result.clientSends[0].payload[offset] == 0, "runtime start countdown should default to empty text");
    }
}

TEST_CASE("Map runtime does a battle action", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::vector<bahamut::protocol::map::CommandResult> oneAction       = MakeCommandResults(1);
    std::vector<bahamut::protocol::map::CommandResult> nineActions     = MakeCommandResults(9);
    std::vector<bahamut::protocol::map::CommandResult> tenActions      = MakeCommandResults(10);
    std::vector<bahamut::protocol::map::CommandResult> nineteenActions = MakeCommandResults(19);
    bahamut::map::EventRuntimeResult                   zero =
        runtime.SendBattleActionResult(0x100, 0x300, 22104, 0x11223344);
    bahamut::map::EventRuntimeResult one =
        runtime.SendBattleActionResult(0x100, 0x300, 22104, 0x11223344, oneAction);
    bahamut::map::EventRuntimeResult nine =
        runtime.SendBattleActionResult(0x100, 0x300, 22104, 0x11223344, nineActions);
    bahamut::map::EventRuntimeResult ten =
        runtime.SendBattleActionResult(0x100, 0x300, 22104, 0x11223344, tenActions);
    bahamut::map::EventRuntimeResult nineteen =
        runtime.SendBattleActionResult(0x100, 0x300, 22104, 0x11223344, nineteenActions);

    BAHAMUT_REQUIRE(zero.Succeeded(), "runtime battle action with no results should succeed");
    BAHAMUT_REQUIRE(zero.clientSends.size() == 1, "runtime battle action with no results should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(zero.clientSends[0], bahamut::protocol::MapServerOpcode::CommandResultX00), "runtime battle action with no results should send CommandResultX00");
    BAHAMUT_REQUIRE(ReadUInt32At(zero.clientSends[0].payload, bahamut::protocol::map::kCommandResultSourceActorOffset) == 0x300, "runtime battle action should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(zero.clientSends[0].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x11223344, "runtime battle action should write animation");
    BAHAMUT_REQUIRE(ReadUInt16At(zero.clientSends[0].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 22104, "runtime battle action should write command id");
    BAHAMUT_REQUIRE(one.Succeeded(), "runtime battle action with one result should succeed");
    BAHAMUT_REQUIRE(one.clientSends.size() == 1, "runtime battle action with one result should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(one.clientSends[0], bahamut::protocol::MapServerOpcode::CommandResultX01), "runtime battle action with one result should send CommandResultX01");
    BAHAMUT_REQUIRE(ReadUInt32At(one.clientSends[0].payload, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == oneAction[0].targetId, "runtime battle action should write single target");
    BAHAMUT_REQUIRE(nine.Succeeded(), "runtime battle action with nine results should succeed");
    BAHAMUT_REQUIRE(nine.clientSends.size() == 1, "runtime battle action with nine results should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(nine.clientSends[0], bahamut::protocol::MapServerOpcode::CommandResultX10), "runtime battle action with nine results should send CommandResultX10");
    BAHAMUT_REQUIRE(ReadUInt32At(nine.clientSends[0].payload, bahamut::protocol::map::kCommandResultCountOffset) == 9, "runtime battle action X10 should write remaining count");
    BAHAMUT_REQUIRE(ReadUInt32At(nine.clientSends[0].payload, bahamut::protocol::map::kCommandResultX10TargetIdsOffset) == nineActions[0].targetId, "runtime battle action X10 should write first target");
    BAHAMUT_REQUIRE(ReadUInt8At(nine.clientSends[0].payload, bahamut::protocol::map::kCommandResultX10HitNumsOffset + 8) == nineActions[8].hitNum, "runtime battle action X10 should write final hit number");
    BAHAMUT_REQUIRE(ten.Succeeded(), "runtime battle action with ten results should succeed");
    BAHAMUT_REQUIRE(ten.clientSends.size() == 1, "runtime battle action with ten results should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(ten.clientSends[0], bahamut::protocol::MapServerOpcode::CommandResultX18), "runtime battle action with ten results should send CommandResultX18");
    BAHAMUT_REQUIRE(ReadUInt32At(ten.clientSends[0].payload, bahamut::protocol::map::kCommandResultCountOffset) == 10, "runtime battle action X18 should write remaining count");
    BAHAMUT_REQUIRE(ReadUInt32At(ten.clientSends[0].payload, bahamut::protocol::map::kCommandResultX18TargetIdsOffset) == tenActions[0].targetId, "runtime battle action X18 should write first target");
    BAHAMUT_REQUIRE(nineteen.Succeeded(), "runtime battle action with nineteen results should succeed");
    BAHAMUT_REQUIRE(nineteen.clientSends.size() == 2, "runtime battle action with nineteen results should chunk packets");
    BAHAMUT_REQUIRE(HasOpcode(nineteen.clientSends[0], bahamut::protocol::MapServerOpcode::CommandResultX18), "runtime battle action should send first CommandResultX18 chunk");
    BAHAMUT_REQUIRE(HasOpcode(nineteen.clientSends[1], bahamut::protocol::MapServerOpcode::CommandResultX01), "runtime battle action should send one-result tail");
    BAHAMUT_REQUIRE(ReadUInt32At(nineteen.clientSends[0].payload, bahamut::protocol::map::kCommandResultCountOffset) == 18, "runtime battle action first chunk should write eighteen results");
    BAHAMUT_REQUIRE(ReadUInt32At(nineteen.clientSends[0].payload, bahamut::protocol::map::kCommandResultX18TargetIdsOffset) == nineteenActions[0].targetId, "runtime battle action first chunk should start at zero");
    BAHAMUT_REQUIRE(ReadUInt32At(nineteen.clientSends[1].payload, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == nineteenActions[18].targetId, "runtime battle action tail should use final result");
}

TEST_CASE("Map runtime rejects a battle action without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::vector<bahamut::protocol::map::CommandResult> actions = MakeCommandResults(1);
    bahamut::map::EventRuntimeResult                   result =
        runtime.SendBattleActionResult(0x100, 0, 22104, 0x11223344, actions);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime battle action should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime battle action should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime battle action should not send without actor");
}

TEST_CASE("Map runtime rejects actor movement without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.Movement().SetActorSpeed(0x100, 0);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor movement should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime actor movement should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor movement should not send without actor");
}

TEST_CASE("Map runtime does an actor emote", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.DoActorEmote(0x100, 0x300, 0x400, 0x123, 10100);
    const std::uint32_t expectedAnimationId =
        0x05000000U | (0x123U << 12);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor emote should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor emote should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xE1), "runtime actor emote should use unknown 0x00E1");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor emote should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == expectedAnimationId, "runtime actor emote should pack animation id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0x400, "runtime actor emote should write targeted actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x08) == 10100, "runtime actor emote should write description id");
}

TEST_CASE("Map runtime does a self-target actor emote", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.DoActorEmote(0x100, 0x300, 0, 0x01, 10100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime self actor emote should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime self actor emote should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xE1), "runtime self actor emote should use unknown 0x00E1");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0x300, "runtime self actor emote should default target to source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x08) == 10101, "runtime self actor emote should apply description increment");
}

TEST_CASE("Map runtime rejects an actor emote without a source", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.DoActorEmote(0x100, 0, 0x400, 0x123, 10100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor emote should reject missing source actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime actor emote should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor emote should not send without source actor");
}

TEST_CASE("Map runtime broadcasts an actor emote to same-zone same-private-area peers", "[map][map-runtime-actor-lifecycle]")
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
    PrimeSecondSession(characterFixtures, runtime, 0x600);

    bahamut::map::MapSession* peerSameArea  = runtime.Sessions().GetSession(0x200);
    bahamut::map::MapSession* peerOtherArea = runtime.Sessions().GetSession(0x300);
    bahamut::map::MapSession* peerOtherZone = runtime.Sessions().GetSession(0x400);
    bahamut::map::MapSession* peerFarPublic = runtime.Sessions().GetSession(0x500);
    bahamut::map::MapSession* peerMidLoad   = runtime.Sessions().GetSession(0x600);
    BAHAMUT_REQUIRE((peerSameArea != nullptr && peerOtherArea != nullptr && peerOtherZone != nullptr && peerFarPublic != nullptr && peerMidLoad != nullptr), "all peer sessions should be populated");

    peerSameArea->zoneInComplete = true;

    peerOtherArea->character->currentPrivateArea     = "Man0l1";
    peerOtherArea->character->currentPrivateAreaType = 1;
    peerOtherArea->zoneInComplete                    = true;

    peerOtherZone->character->currentZoneId = 24002;
    peerOtherZone->zoneInComplete           = true;

    peerFarPublic->character->position.x = 1000.000;
    peerFarPublic->character->position.z = 1000.000;
    peerFarPublic->zoneInComplete        = true;
    bahamut::map::ZoneInPlan farPublicPlan =
        bahamut::map::PlanLoginZoneIn(*peerFarPublic, zoneRegistry);
    BAHAMUT_REQUIRE(runtime.Players().AddOrMovePlayer(*peerFarPublic, farPublicPlan).Succeeded(), "far public-zone peer should re-register at its moved position");

    bahamut::map::EventRuntimeResult result =
        runtime.DoActorEmote(0x100, 0x100, 0, 0x01, 10100);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor emote broadcast should succeed");

    std::vector<bahamut::protocol::SubPacket> sameAreaSends =
        runtime.DrainPendingSessionSends(0x200);
    std::vector<bahamut::protocol::SubPacket> otherAreaSends =
        runtime.DrainPendingSessionSends(0x300);
    std::vector<bahamut::protocol::SubPacket> otherZoneSends =
        runtime.DrainPendingSessionSends(0x400);
    std::vector<bahamut::protocol::SubPacket> farPublicSends =
        runtime.DrainPendingSessionSends(0x500);
    std::vector<bahamut::protocol::SubPacket> midLoadSends =
        runtime.DrainPendingSessionSends(0x600);
    std::vector<bahamut::protocol::SubPacket> selfPendingSends =
        runtime.DrainPendingSessionSends(0x100);

    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "emoter should still receive exactly one self send");
    BAHAMUT_REQUIRE(sameAreaSends.size() == 1, "same-zone same-private-area zoned-in peer should receive the emote");
    BAHAMUT_REQUIRE(HasOpcode(sameAreaSends[0], bahamut::protocol::MapServerOpcode::Unknown0xE1), "peer's queued send should use unknown 0x00E1");
    BAHAMUT_REQUIRE(otherAreaSends.empty(), "peer in a different private area should receive nothing");
    BAHAMUT_REQUIRE(otherZoneSends.empty(), "peer in a different zone should receive nothing");
    BAHAMUT_REQUIRE(farPublicSends.empty(), "far public-zone peer outside the area-of-interest radius should receive nothing");
    BAHAMUT_REQUIRE(midLoadSends.empty(), "mid-load peer that has not sent ZoneInComplete should receive nothing");
    BAHAMUT_REQUIRE(selfPendingSends.empty(), "emoter should not double-queue a copy to itself");
}

TEST_CASE("Map runtime plays an animation on an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.PlayAnimationOnActor(0x100, 0x300, 0x200);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime play animation should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime play animation should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xDA), "runtime play animation should use unknown 0x00DA");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime play animation should write source actor");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == 0x200, "runtime play animation should write animation id");
}

TEST_CASE("Map runtime rejects an animation without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.PlayAnimationOnActor(0x100, 0, 0x200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime play animation should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime play animation should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime play animation should not send without actor");
}

TEST_CASE("Map runtime plays a BG animation", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.PlayBGAnimation(0x100, 0x300, "bg_loop");

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime play bg animation should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime play bg animation should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::PlayBGAnimation), "runtime play bg animation should send PlayBGAnimation");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime play bg animation should write source actor");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x00, "bg_loop"), "runtime play bg animation should write animation name");
}

TEST_CASE("Map runtime starts a BG animation part way in for a late viewer", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    // An offset, zero included, sends the client scheduler call alone.
    for (const std::uint32_t offset : { 12U, 0U })
    {
        bahamut::map::EventRuntimeResult result =
            runtime.PlayBGAnimation(0x100, 0x300, "spot", offset);

        BAHAMUT_REQUIRE(result.Succeeded(), "runtime offset bg animation should succeed");
        BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime offset bg animation should send only the scheduler call");
        BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::RunEventFunction), "runtime offset bg animation should call the client scheduler");
        BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0x300, "runtime offset bg animation should address the actor");
        BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x09, "noticeEvent"), "runtime offset bg animation should use the notice event");
        BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x29, "_runBgSchedulerFromMidstream"), "runtime offset bg animation should name the scheduler call");
        BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x49 + 1, "spot"), "runtime offset bg animation should pass the clip name first");
        // The offset follows the name as a big-endian int32 parameter (type 0x00).
        const auto& payload = result.clientSends[0].payload;
        BAHAMUT_REQUIRE(payload[0x4F] == 0x00, "runtime offset bg animation should pass an int32 offset");
        const std::uint32_t wireOffset = (static_cast<std::uint32_t>(payload[0x50]) << 24) | (static_cast<std::uint32_t>(payload[0x51]) << 16) |
                                         (static_cast<std::uint32_t>(payload[0x52]) << 8) | static_cast<std::uint32_t>(payload[0x53]);
        BAHAMUT_REQUIRE(wireOffset == offset, "runtime offset bg animation should carry the requested offset");
    }

    // plainFirst puts the plain animation ahead of the call.
    bahamut::map::EventRuntimeResult both =
        runtime.PlayBGAnimation(0x100, 0x300, "fdin", 0U, true);
    BAHAMUT_REQUIRE(both.Succeeded(), "runtime paired bg animation should succeed");
    BAHAMUT_REQUIRE(both.clientSends.size() == 2, "runtime paired bg animation should send both packets");
    BAHAMUT_REQUIRE(HasOpcode(both.clientSends[0], bahamut::protocol::MapServerOpcode::PlayBGAnimation), "runtime paired bg animation should send the plain animation first");
    BAHAMUT_REQUIRE(PayloadMatchesString(both.clientSends[0], 0x00, "fdin"), "runtime paired bg animation should name the clip");
    BAHAMUT_REQUIRE(HasOpcode(both.clientSends[1], bahamut::protocol::MapServerOpcode::RunEventFunction), "runtime paired bg animation should then call the scheduler");
}

TEST_CASE("Map runtime sends a route-land idle pose without a midstream scheduler call", "[map][map-runtime-actor-lifecycle][ferry]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const bahamut::map::EventRuntimeResult result = runtime.PlayBGAnimation(0x100, 0x300, "set0");
    BAHAMUT_REQUIRE(result.Succeeded(), "ferry idle pose should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "ferry idle pose is an instantaneous timeline");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::PlayBGAnimation), "ferry idle pose should send only the BG animation");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "ferry idle pose should address its coast actor");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x00, "set0"), "ferry idle pose should preserve the exact four-byte alias");
}

TEST_CASE("Map runtime rejects a BG animation without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.PlayBGAnimation(0x100, 0, "bg_loop");

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime play bg animation should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime play bg animation should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime play bg animation should not send without actor");
}

TEST_CASE("Map runtime sets an actor target", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorTarget(0x100, 0x300, 0x400);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set actor target should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime set actor target should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorTarget), "runtime set actor target should send SetActorTarget");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime set actor target should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x400, "runtime set actor target should write target id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0x3F800000U, "runtime set actor target should write a full look-at weight");
}

TEST_CASE("Map runtime sets an animated actor target", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorTargetAnimated(0x100, 0x300, 0x400);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set actor target animated should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime set actor target animated should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorTargetAnimated), "runtime set actor target animated should send SetActorTargetAnimated");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime set actor target animated should write source actor");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == 0x400, "runtime set actor target animated should write target id");
}

TEST_CASE("Map runtime rejects an actor target without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorTarget(0x100, 0, 0x400);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set actor target should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime set actor target should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set actor target should not send without actor");
}

TEST_CASE("Map runtime rejects an animated actor target without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorTargetAnimated(0x100, 0, 0x400);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set actor target animated should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime set actor target animated should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set actor target animated should not send without actor");
}

TEST_CASE("Map runtime sets actor state", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorState(
            0x100,
            0x300,
            bahamut::protocol::map::kSetActorStateActive,
            bahamut::protocol::map::kSetActorSubStatePlayer);
    const std::uint64_t expectedState =
        bahamut::protocol::map::kSetActorStateActive | (bahamut::protocol::map::kSetActorSubStatePlayer << 8);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set actor state should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime set actor state should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState), "runtime set actor state should send SetActorState");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime set actor state should write source actor");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == expectedState, "runtime set actor state should pack main and sub state");
}

TEST_CASE("Map runtime changes player state", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStatePassive;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(character);
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);
    const std::size_t savedCharacterCount =
        SavedPositionCalls(characterInterface.db).size();
    const std::size_t savedItemChangeCount =
        SavedItemChangeCalls(characterInterface.db).size();
    const std::size_t savedScenarioQuestCount =
        SavedScenarioQuestCalls(characterInterface.db).size();

    bahamut::map::EventRuntimeResult result =
        runtime.ChangePlayerState(
            0x100,
            bahamut::protocol::map::kSetActorStateSittingObject);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime player ChangeState should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 3, "runtime player ChangeState should send the Sit state trio");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState), "runtime player ChangeState should send SetActorState");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x100, "runtime player ChangeState should use player actor as source");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetActorStateSittingObject, "runtime player ChangeState should pack sourced main state with zero substate");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->actorState == bahamut::protocol::map::kSetActorStateSittingObject), "runtime player ChangeState should update session-local actor state");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == savedCharacterCount, "runtime player ChangeState should not save new saved character rows");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == savedItemChangeCount, "runtime player ChangeState should not mutate new inventory rows");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == savedScenarioQuestCount, "runtime player ChangeState should not mutate new quest rows");
}

TEST_CASE("Weapon draw emits the state and mode packet pair", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStatePassive;
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.ChangePlayerState(
            0x100,
            bahamut::protocol::map::kSetActorStateActive);

    BAHAMUT_REQUIRE(result.Succeeded(), "weapon-draw ChangeState should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "weapon draw should emit the retail 0x0134 + 0x0139 pair");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState), "weapon draw should begin with SetActorState (0x0134)");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::CommandResultX01), "weapon draw should end with CommandResultX01 (0x0139)");
    BAHAMUT_REQUIRE(result.clientSends[1].header.sourceId == 0x100, "weapon-draw reply should source from the player actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U, "weapon draw X01 should carry the retail animation id");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 21001U, "weapon draw X01 should echo the Active Mode command id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == 0x100U, "weapon draw X01 self-hit row should target the player");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultX01EffectIdOffset) == 1U, "weapon draw X01 self-hit row should carry effectId 1");
    BAHAMUT_REQUIRE(result.clientSends[1].payload[bahamut::protocol::map::kCommandResultX01HitNumOffset] == 1U, "weapon draw X01 self-hit row should carry hitNum 1");
}

TEST_CASE("Sitting to passive publishes the state trio", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateSittingFloor;
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.ChangePlayerState(
            0x100,
            bahamut::protocol::map::kSetActorStatePassive);

    BAHAMUT_REQUIRE(result.Succeeded(), "sit-to-passive ChangeState should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 3, "sit-to-passive should send the state, X00 and X01 trio");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState), "sit-to-passive should send SetActorState (0x0134)");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetActorStatePassive, "sit-to-passive should pack main state 0 (Passive)");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::CommandResultX00), "sit-to-passive should follow state with X00");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x72000062U, "sit-to-passive X00 should carry its posture animation");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 0U, "sit-to-passive X00 should carry command 0");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::CommandResultX01), "sit-to-passive should finish with X01");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U, "sit-to-passive X01 should carry its posture animation");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[2].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 12002U, "sit-to-passive X01 should carry Disengage 12002");
    BAHAMUT_REQUIRE((ReadUInt32At(result.clientSends[2].payload, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == 0x100U && ReadUInt32At(result.clientSends[2].payload, bahamut::protocol::map::kCommandResultX01EffectIdOffset) == 1U && result.clientSends[2].payload[bahamut::protocol::map::kCommandResultX01HitNumOffset] == 1U), "sit-to-passive X01 should retain its single self-hit row");
}

TEST_CASE("Mount family and rental expiry reach visible peers", "[map][mount][map-runtime-actor-lifecycle]")
{
    std::vector<bahamut::test::TestChar> characters;
    auto                                 character = MakeCharacter();
    character.actorState                           = bahamut::protocol::map::kSetActorStatePassive;
    characters.push_back(bahamut::test::TestChar::Create(std::move(character)));
    auto                           zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    for (const std::uint32_t sessionId : { 0x100U, 0x200U })
    {
        const auto arrived = BuildZoneInCompletePacket(sessionId, 1);
        REQUIRE(arrived.has_value());
        REQUIRE(ProcessClientPacket(runtime, *arrived).Succeeded());
    }
    auto* owner    = runtime.Sessions().GetSession(0x100);
    auto* observer = runtime.Sessions().GetSession(0x200);
    REQUIRE(owner != nullptr);
    REQUIRE(observer != nullptr);
    observer->knownPlayerActorIds = { owner->ActorId() };
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    const auto received = [](const auto& packets, bahamut::protocol::MapServerOpcode opcode)
    {
        return std::any_of(packets.begin(), packets.end(), [opcode](const auto& packet)
                           {
                               return HasOpcode(packet, opcode);
                           });
    };

    const auto runSpeeds = [](const auto& packets, std::uint32_t actorId)
    {
        std::vector<float> speeds;
        for (const auto& packet : packets)
        {
            if (packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed))
            {
                speeds.push_back(ReadFloat32At(packet.payload, 0x10).value_or(-1.0F));
            }
        }
        return speeds;
    };
    const auto mountRun = static_cast<float>(bahamut::map::ActiveMapSettings().mountSpeed / 10.0);
    const auto footRun  = static_cast<float>(bahamut::map::ActiveMapSettings().baseSpeed / 10.0);

    const auto goobbue = runtime.SetPlayerMountState(0x100, bahamut::map::kCharacterMountStateGoobbue);
    REQUIRE(goobbue.Succeeded());
    runtime.MirrorPeerVisibleSends(0x100, goobbue.clientSends);
    auto seen = runtime.DrainPendingSessionSends(0x200);
    CHECK(received(seen, bahamut::protocol::MapServerOpcode::SetCurrentMountGoobbue));
    CHECK_FALSE(received(seen, bahamut::protocol::MapServerOpcode::VehicleGrade));
    CHECK(runSpeeds(seen, owner->ActorId()) == std::vector<float>{ mountRun });

    // A mob's speed has its own senders.
    constexpr std::uint32_t kMobActorId = 0x7101;
    auto&                   mob         = runtime.Mobs().GetOrCreate(kMobActorId);
    mob.actorId                         = kMobActorId;
    mob.zoneId                          = owner->zoneId;
    const auto mobSpeed                 = bahamut::protocol::map::BuildSetActorSpeedPacket(kMobActorId);
    REQUIRE(mobSpeed.has_value());
    runtime.MirrorPeerVisibleSends(0x100, std::vector<bahamut::protocol::SubPacket>{ *mobSpeed });
    CHECK(runSpeeds(runtime.DrainPendingSessionSends(0x200), kMobActorId).empty());

    owner->character->chocobo.mountState       = bahamut::map::kCharacterMountStateChocobo;
    owner->character->chocobo.rentalExpireTime = 1U;
    owner->character->actorState               = bahamut::protocol::map::kSetActorStateMounted;
    runtime.TickWorld(2000U);
    seen = runtime.DrainPendingSessionSends(0x200);
    CHECK(received(seen, bahamut::protocol::MapServerOpcode::SetActorState));
    CHECK_FALSE(received(seen, bahamut::protocol::MapServerOpcode::SetHasChocobo));
    CHECK(runSpeeds(seen, owner->ActorId()) == std::vector<float>{ footRun });

    // A speed status restores the peers' speed when its timer runs out.
    const auto& rule    = bahamut::kSpeedRules.front();
    const auto  applied = runtime.AddActorStatusEffect(0x100, owner->ActorId(), rule.id, 1U, 0U, 60U, 0U);
    REQUIRE(applied.Succeeded());
    runtime.MirrorPeerVisibleSends(0x100, applied.clientSends);
    CHECK(runSpeeds(runtime.DrainPendingSessionSends(0x200), owner->ActorId()) != std::vector<float>{ footRun });
    runtime.TickStatusEffects(std::numeric_limits<std::uint64_t>::max());
    CHECK(runSpeeds(runtime.DrainPendingSessionSends(0x200), owner->ActorId()) == std::vector<float>{ footRun });
}

TEST_CASE("Passive recovery and TP decay reach visible peers", "[map][map-runtime-actor-lifecycle]")
{
    std::vector<bahamut::test::TestChar> characters;
    auto                                 first  = MakeCharacter();
    auto                                 second = first;
    second.id                                   = 0x200U;
    second.name                                 = "Naoki";
    characters.push_back(bahamut::test::TestChar::Create(std::move(first)));
    characters.push_back(bahamut::test::TestChar::Create(std::move(second)));
    bahamut::map::ZoneRegistry     zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    for (const std::uint32_t sessionId : { 0x100U, 0x200U })
    {
        const auto arrived = BuildZoneInCompletePacket(sessionId, 1);
        REQUIRE(arrived.has_value());
        REQUIRE(ProcessClientPacket(runtime, *arrived).Succeeded());
    }
    auto* owner    = runtime.Sessions().GetSession(0x100);
    auto* observer = runtime.Sessions().GetSession(0x200);
    REQUIRE(owner != nullptr);
    REQUIRE(observer != nullptr);
    observer->knownPlayerActorIds = { owner->ActorId() };
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    const auto quickStates = [owner](const auto& packets)
    {
        return std::count_if(packets.begin(), packets.end(), [owner](const auto& packet)
                             {
                                 return packet.header.sourceId == owner->ActorId() &&
                                        bahamut::protocol::map::IsSetActorPropertyTarget(packet, "charaWork/stateAtQuicklyForAll");
                             });
    };
    owner->character->actorState       = bahamut::protocol::map::kSetActorStatePassive;
    owner->character->parameters.hpMax = 100;
    owner->SetHp(1);
    runtime.TickPassiveRegen(1000U);
    CHECK(quickStates(runtime.DrainPendingSessionSends(0x200)) == 1);
    CHECK(quickStates(runtime.DrainPendingSessionSends(0x100)) == 1);

    owner->character->parameters.tp = 250;
    runtime.TickPassiveTpDecay(2000U);
    CHECK(quickStates(runtime.DrainPendingSessionSends(0x200)) == 1);
}

TEST_CASE("Tool draw and sheathe publish state and position to visible peers", "[map][gathering][crafting][map-runtime-actor-lifecycle]")
{
    std::vector<bahamut::test::TestChar> characters;
    auto                                 character = MakeCharacter();
    character.actorState                           = bahamut::protocol::map::kSetActorStatePassive;
    character.position                             = { 12.5, 3.0, -7.25, 0.5 };
    characters.push_back(bahamut::test::TestChar::Create(std::move(character)));
    auto                           zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    PrimeSecondSession(characters, runtime, 0x300);
    for (const std::uint32_t sessionId : { 0x100U, 0x200U, 0x300U })
    {
        const auto arrived = BuildZoneInCompletePacket(sessionId, 1);
        REQUIRE(arrived.has_value());
        REQUIRE(ProcessClientPacket(runtime, *arrived).Succeeded());
    }
    auto* owner    = runtime.Sessions().GetSession(0x100);
    auto* observer = runtime.Sessions().GetSession(0x200);
    auto* unknown  = runtime.Sessions().GetSession(0x300);
    REQUIRE(owner != nullptr);
    REQUIRE(observer != nullptr);
    REQUIRE(unknown != nullptr);
    for (auto* session : { owner, observer, unknown })
    {
        static_cast<void>(runtime.DrainPendingSessionSends(session->sessionId));
    }
    observer->knownPlayerActorIds = { owner->ActorId() };
    unknown->knownPlayerActorIds.clear();

    for (const std::uint32_t toolState : { 50U, 30U, 31U, 32U })
    {
        owner->character->parameters.mainSkill = toolState == 50U ? bahamut::ClassId::Min : bahamut::ClassId::Bsm;
        for (const std::uint32_t state : { toolState, 0U })
        {
            CAPTURE(toolState, state);
            if (toolState == 50U && state == 0U)
            {
                owner->character->parameters.mainSkill = bahamut::map::gathering::kClassFisher;
            }
            const auto result = runtime.ChangePlayerState(0x100, state);
            REQUIRE(result.Succeeded());
            REQUIRE(result.clientSends.size() == 3);
            CHECK(owner->character->actorState == state);
            const auto& packets = result.clientSends;
            CHECK(HasOpcode(packets[0], bahamut::protocol::MapServerOpcode::SetActorState));
            CHECK(ReadUInt64At(packets[0].payload, 0) == state);
            CHECK(HasOpcode(packets[1], bahamut::protocol::MapServerOpcode::CommandResultX00));
            CHECK(ReadUInt32At(packets[1].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x72000062U);
            CHECK(ReadUInt16At(packets[1].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 0U);
            CHECK(HasOpcode(packets[2], bahamut::protocol::MapServerOpcode::CommandResultX01));
            CHECK(ReadUInt32At(packets[2].payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x7C000062U);
            CHECK(ReadUInt16At(packets[2].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 12002U);
            CHECK(ReadUInt32At(packets[2].payload, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == owner->ActorId());
            CHECK(ReadUInt32At(packets[2].payload, bahamut::protocol::map::kCommandResultX01EffectIdOffset) == 1U);
            CHECK(packets[2].payload[bahamut::protocol::map::kCommandResultX01HitNumOffset] == 1U);
            const auto position = bahamut::protocol::map::BuildMoveActorToPositionPacket(
                owner->ActorId(),
                static_cast<float>(owner->character->position.x),
                static_cast<float>(owner->character->position.y),
                static_cast<float>(owner->character->position.z),
                static_cast<float>(owner->character->position.rotation),
                owner->moveState);
            REQUIRE(position.has_value());
            const auto peerPackets = runtime.DrainPendingSessionSends(0x200);
            // Only peers get the 0x00CF.
            REQUIRE(peerPackets.size() == packets.size() + 1U);
            CHECK(HasOpcode(peerPackets.back(), bahamut::protocol::MapServerOpcode::MoveActorToPosition));
            CHECK(peerPackets.back().payload == position->payload);
            for (std::size_t index = 0; index < packets.size(); ++index)
            {
                CHECK(packets[index].header.sourceId == owner->ActorId());
                CHECK(peerPackets[index].header.sourceId == packets[index].header.sourceId);
                CHECK(peerPackets[index].GameOpcode() == packets[index].GameOpcode());
                CHECK(peerPackets[index].payload == packets[index].payload);
            }
            CHECK(runtime.DrainPendingSessionSends(0x300).empty());
            CHECK(runtime.DrainPendingSessionSends(0x100).empty());
            CHECK(runtime.ChangePlayerState(0x100, state).clientSends.empty());
            CHECK(runtime.DrainPendingSessionSends(0x200).empty());
        }
    }

    owner->character->parameters.mainSkill = bahamut::map::gathering::kClassFisher;
    const auto fishingDraw                 = runtime.ChangePlayerState(0x100, 50U);
    REQUIRE(fishingDraw.Succeeded());
    REQUIRE(fishingDraw.clientSends.size() == 1);
    CHECK(HasOpcode(fishingDraw.clientSends.front(), bahamut::protocol::MapServerOpcode::SetActorState));
    CHECK(runtime.DrainPendingSessionSends(0x200).empty());
}

TEST_CASE("Land node marker events survive zone-in and class changes", "[map][gathering][map-runtime-actor-lifecycle]")
{
    using namespace bahamut::map;

    class NodeRuntime final : public IMapLuaRuntime
    {
    public:
        FakeMapLuaRuntime                             hooks;
        std::shared_ptr<const GatheringCatalog>       catalog;
        std::vector<MapLuaGatheringPointActorBinding> bindings;

        std::shared_ptr<const GatheringCatalog> GetGatheringCatalog() const override
        {
            return catalog;
        }

        std::span<const MapLuaGatheringPointActorBinding> GatheringPointActorBindings() const override
        {
            return bindings;
        }

        MapLuaRuntimeStatus CallPlayerHook(MapLuaHookKind hook, MapSession& session, std::uint32_t zoneId, std::string_view zoneName) override
        {
            return hooks.CallPlayerHook(hook, session, zoneId, zoneName);
        }

        MapLuaRuntimeStatus CallEventStartedHook(MapSession& session, std::uint32_t zoneId, std::string_view zoneName) override
        {
            return hooks.CallEventStartedHook(session, zoneId, zoneName);
        }
    } lua;

    auto character = MakeCharacter();
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Min, 1));
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Btn, 1));
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    gathering::GatheringPoint                                 point;
    point.id            = 701;
    point.zoneId        = character.currentZoneId;
    point.placeId       = 2012;
    point.classId       = gathering::kClassMiner;
    point.gatheringType = "quarrying";
    point.commandId     = gathering::kCommandQuarry;
    point.actorClassId  = gathering::kActorQuarry;
    point.grade         = 1;
    point.minLevel      = 1;
    point.itemPoolId    = 702;
    lua.catalog         = std::make_shared<GatheringCatalog>(
        std::vector{ point },
        std::vector<gathering::LandGatheringPool>{ { 702, 2012, gathering::kCommandQuarry, "quarrying", 1, "Test quarry" } },
        std::vector<gathering::LandGatheringPoolEntry>{ { 702, 1000001, "Test item", 100, 1, 1, 0 } },
        gathering::NodeSelectionPolicy{ 48U, 20.0, 2U, true, 48U, 20.0, 600U, 600U });
    ScriptActorSpawnDefinition actor;
    actor.actorId       = MakeNpcActorId(point.zoneId, 701);
    actor.actorNumber   = 701;
    actor.actorClassId  = gathering::kActorQuarry;
    actor.propertyFlags = 3;
    actor.zoneId        = point.zoneId;
    actor.zoneName      = zones.GetZone(point.zoneId)->zoneName;
    actor.classPath     = "/Chara/Npc/Object/MiningPoint";
    actor.className     = "MiningPoint";
    actor.uniqueId      = "test_quarry";
    actor.pushCommand   = 20005;
    actor.eventConditions.emplace();
    actor.eventConditions->talkEventConditions.push_back({ 4, 0, "talkDefault" });
    actor.eventConditions->noticeEventConditions.push_back({ 6, 0, "pushCommand" });
    actor.eventConditions->noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
    actor.eventConditions->pushWithCircleEventConditions.push_back({ "pushCommandIn", 4.0F, false, true, true });
    actor.eventConditions->pushWithCircleEventConditions.push_back({ "pushCommandOut", 4.0F, true, true, true });
    lua.bindings.push_back({ actor.actorId, point.id, point.zoneId });
    SeededMapRuntime runtime(zones, lua);
    runtime.SetForcedInstanceActorSpawn({ actor });
    const auto login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto entered = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ character.id, true }), *bytes);
    REQUIRE(entered.Succeeded());
    const auto arrived = BuildZoneInCompletePacket(character.id, 1);
    REQUIRE(arrived.has_value());
    const auto completed = ProcessClientPacket(runtime, *arrived);
    REQUIRE(completed.Succeeded());
    auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actor.actorId) != session->streamedActorIds.end());

    const auto requireNodeStatuses = [&](const std::vector<bahamut::protocol::SubPacket>& packets, bool pushEnabled)
    {
        std::size_t statuses = 0;
        for (const auto& packet : packets)
        {
            if (packet.header.sourceId != actor.actorId || !HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus))
            {
                continue;
            }
            REQUIRE(packet.payload.size() >= 5);
            const bool push = packet.payload[4] == bahamut::protocol::map::kSetEventStatusPush;
            CHECK(ReadUInt32At(packet.payload, 0) == (push ? static_cast<std::uint32_t>(pushEnabled) : 1U));
            ++statuses;
        }
        CHECK(statuses >= 5);
    };
    auto spawnPackets = entered.zoneInClientSends;
    spawnPackets.insert(spawnPackets.end(), entered.clientSends.begin(), entered.clientSends.end());
    spawnPackets.insert(spawnPackets.end(), completed.clientSends.begin(), completed.clientSends.end());
    requireNodeStatuses(spawnPackets, false);

    for (const bahamut::ClassId classId : { gathering::kClassMiner, gathering::kClassBotanist })
    {
        CAPTURE(classId);
        MapLuaRuntimeAction change;
        change.kind                   = MapLuaRuntimeActionKind::PlayerSetClassJob;
        change.playerClassId          = bahamut::ClassIdValue<std::uint8_t>(classId);
        lua.hooks.eventRuntimeActions = { change };
        const auto event              = BuildEventStartPacket(character.id, character.id, kEventOwnerActorId, 0, 0, 2, "talkDefault", { 0x0F });
        REQUIRE(event.has_value());
        const auto changed = ProcessClientPacket(runtime, *event);
        REQUIRE(changed.Succeeded());
        CHECK(session->character->parameters.mainSkill == classId);
        requireNodeStatuses(changed.clientSends, classId == gathering::kClassMiner);
        CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actor.actorId) != session->streamedActorIds.end());
        REQUIRE(runtime.EndCurrentEvent(character.id).Succeeded());
    }
}

TEST_CASE("Setting player battle mode sheathes when already passive", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStatePassive;
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    // A client/server desync: the server already believes Passive but
    // auto-attack is still armed. The client's request must win.
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "battle-mode desync setup should have a session");
    session->attackTarget        = 0x300;
    session->isAutoAttackEnabled = true;

    bahamut::map::EventRuntimeResult result =
        runtime.SetPlayerBattleMode(0x100, 21002U);

    BAHAMUT_REQUIRE(result.Succeeded(), "setBattleMode(21002) should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "setBattleMode(21002) should emit the 0x0134 + 0x0139 pair even when already Passive");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetActorStatePassive, "setBattleMode(21002) should send main state 0 (Passive)");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 21002U, "setBattleMode(21002) X01 should echo the Passive Mode command id");
    BAHAMUT_REQUIRE((!session->isAutoAttackEnabled && session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget), "setBattleMode(21002) should disarm auto-attack even from an already-Passive state");
}

TEST_CASE("Setting player battle mode reaffirms when already active", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateActive;
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetPlayerBattleMode(0x100, 21001U);

    BAHAMUT_REQUIRE(result.Succeeded(), "setBattleMode(21001) should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "setBattleMode(21001) should emit the 0x0134 + 0x0139 pair even when already Active");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetActorStateActive, "setBattleMode(21001) should send main state 2 (Active)");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 21001U, "setBattleMode(21001) X01 should echo the Active Mode command id");
}

TEST_CASE("Setting player battle mode to passive from an NPC target ships the enmity clear", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateActive;
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const std::uint32_t       npcTarget = bahamut::map::MakeNpcActorId(133, 7);
    bahamut::map::MapSession* session   = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "battle-mode npc-target setup should have a session");
    session->currentTarget       = npcTarget;
    session->attackTarget        = npcTarget;
    session->isAutoAttackEnabled = true;

    bahamut::map::EventRuntimeResult result =
        runtime.SetPlayerBattleMode(0x100, 21002U);

    bool hasEnmityClear = false;
    bool hasResetHead   = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        const std::uint16_t opcode = packet.GameOpcode().value_or(0);
        if (opcode == 0x0195)
        {
            hasEnmityClear = packet.header.sourceId == npcTarget;
        }
        else if (opcode == 0x00DE)
        {
            hasResetHead = true;
        }
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "setBattleMode(21002) with an npc target should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 4, "setBattleMode(21002) with an npc target should ship the pair plus the enmity/reset-head tail");
    BAHAMUT_REQUIRE(hasEnmityClear, "setBattleMode(21002) should clear enmity sourced to the prior npc target");
    BAHAMUT_REQUIRE(hasResetHead, "setBattleMode(21002) should ship the reset-head companion");
}

TEST_CASE("Setting player battle mode rejects an invalid command id", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetPlayerBattleMode(0x100, 12345U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "setBattleMode with an unrecognized command id should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::InvalidArgument, "setBattleMode with an unrecognized command id should report InvalidArgument");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "setBattleMode with an unrecognized command id should not send any packet");
}

TEST_CASE("A knocked out player's mode request is explained", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    session->playerState  = bahamut::map::PlayerLifeState::KO;
    const auto actorState = session->character->actorState;
    const auto result     = runtime.SetPlayerBattleMode(0x100, 21002U);

    REQUIRE(result.Succeeded());
    REQUIRE(result.clientSends.size() == 1);
    CHECK(HasOpcode(result.clientSends.front(), bahamut::protocol::MapServerOpcode::GameMessageWithActor4));
    CHECK(ReadUInt16At(result.clientSends.front().payload, 8) == 32509U);
    CHECK(session->character->actorState == actorState);
}

TEST_CASE("Changing player state to revive ships the passive mode reply", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateDead;
    // Login restores KO only from Dead with zero HP; positive HP keeps the session alive.
    character.parameters.hp = 100U;
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.ChangePlayerState(
            0x100,
            bahamut::protocol::map::kSetActorStatePassive);

    BAHAMUT_REQUIRE(result.Succeeded(), "revive ChangeState(Passive) should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "revive from Dead to Passive should emit the 0x0134 + 0x0139 pair");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState), "revive should begin with SetActorState (0x0134)");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::CommandResultX01), "revive should end with CommandResultX01 (0x0139)");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[1].payload, bahamut::protocol::map::kCommandResultCommandIdOffset) == 21002U, "revive Dead -> Passive should echo the Passive Mode command id");
}

TEST_CASE("Map runtime player state is a no-op when unchanged", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.actorState                  = bahamut::protocol::map::kSetActorStateSittingFloor;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(character);
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);
    const std::size_t savedCharacterCount =
        SavedPositionCalls(characterInterface.db).size();

    bahamut::map::EventRuntimeResult result =
        runtime.ChangePlayerState(
            0x100,
            bahamut::protocol::map::kSetActorStateSittingFloor);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime same player state should succeed");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime same player state should not send a packet");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->actorState == bahamut::protocol::map::kSetActorStateSittingFloor), "runtime same player state should keep session state");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == savedCharacterCount, "runtime same player state should not save new saved rows");
}

TEST_CASE("Map runtime rejects player state without a session", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::map::EventRuntimeResult result =
        runtime.ChangePlayerState(
            0x100,
            bahamut::protocol::map::kSetActorStateSittingObject);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime player ChangeState should reject missing session");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingSession, "runtime player ChangeState should report missing session");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime player ChangeState should not send without session");
}

TEST_CASE("Map runtime rejects player state without a character", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "runtime player ChangeState test should have session");

    session->character.reset();
    bahamut::map::EventRuntimeResult result =
        runtime.ChangePlayerState(
            0x100,
            bahamut::protocol::map::kSetActorStateSittingObject);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime player ChangeState should reject missing character");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingCharacter, "runtime player ChangeState should report missing character");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime player ChangeState should not send without character");
}

TEST_CASE("Map runtime sets actor sub stat", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::protocol::map::ActorSubStat subStat;
    subStat.breakage   = 1;
    subStat.chantId    = 2;
    subStat.guard      = 0x13;
    subStat.waste      = 4;
    subStat.mode       = 5;
    subStat.motionPack = 0x6677;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorSubStat(0x100, 0x300, subStat);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set actor substat should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime set actor substat should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorSubStat), "runtime set actor substat should send SetActorSubStat");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime set actor substat should write source actor");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x00) == subStat.breakage, "runtime set actor substat should write breakage");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x01) == subStat.chantId, "runtime set actor substat should write chant id");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x02) == 0x13, "runtime set actor substat should preserve the full guard byte");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x03) == subStat.waste, "runtime set actor substat should write waste");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x04) == subStat.mode, "runtime set actor substat should write mode");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x05) == 0, "runtime set actor substat should zero unknown field");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x06) == subStat.motionPack, "runtime set actor substat should write motion pack");
}

TEST_CASE("Map runtime sets actor status", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorStatus(0x100, 0x300, 3, 23129, 0x12345678);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set actor status should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "runtime set actor status should send status and timer packets");

    const bahamut::protocol::SubPacket& status     = result.clientSends[0];
    const bahamut::protocol::SubPacket& statusTime = result.clientSends[1];
    const std::optional<PropertyView>   shownTime =
        FindProperty(statusTime, "charaWork.statusShownTime[3]");

    BAHAMUT_REQUIRE(HasOpcode(status, bahamut::protocol::MapServerOpcode::SetActorStatus), "runtime set actor status should send SetActorStatus");
    BAHAMUT_REQUIRE(status.header.sourceId == 0x300, "runtime set actor status should write source actor");
    BAHAMUT_REQUIRE(ReadUInt16At(status.payload, 0x00) == 3, "runtime set actor status should write status slot");
    BAHAMUT_REQUIRE(ReadUInt16At(status.payload, 0x02) == 23129, "runtime set actor status should write status code");
    BAHAMUT_REQUIRE(HasOpcode(statusTime, bahamut::protocol::MapServerOpcode::SetActorProperty), "runtime set actor status should send status time property");
    BAHAMUT_REQUIRE(statusTime.header.sourceId == 0x300, "runtime set actor status time should write source actor");
    BAHAMUT_REQUIRE((shownTime.has_value() && shownTime->size == sizeof(std::uint32_t)), "runtime set actor status time should include shown time property");
    BAHAMUT_REQUIRE((shownTime.has_value() && ReadUInt32At(statusTime.payload, shownTime->valueOffset) == 0x12345678), "runtime set actor status time should write shown time");
}

TEST_CASE("Map runtime clears actor status", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.ClearActorStatus(0x100, 0x300, 3);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime clear actor status should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "runtime clear actor status should send status and timer packets");

    const bahamut::protocol::SubPacket& status     = result.clientSends[0];
    const bahamut::protocol::SubPacket& statusTime = result.clientSends[1];
    const std::optional<PropertyView>   shownTime =
        FindProperty(statusTime, "charaWork.statusShownTime[3]");

    BAHAMUT_REQUIRE(HasOpcode(status, bahamut::protocol::MapServerOpcode::SetActorStatus), "runtime clear actor status should send SetActorStatus");
    BAHAMUT_REQUIRE(status.header.sourceId == 0x300, "runtime clear actor status should write source actor");
    BAHAMUT_REQUIRE(ReadUInt16At(status.payload, 0x00) == 3, "runtime clear actor status should write status slot");
    BAHAMUT_REQUIRE(ReadUInt16At(status.payload, 0x02) == 0, "runtime clear actor status should zero status code");
    BAHAMUT_REQUIRE(HasOpcode(statusTime, bahamut::protocol::MapServerOpcode::SetActorProperty), "runtime clear actor status should send status time property");
    BAHAMUT_REQUIRE((shownTime.has_value() && shownTime->size == sizeof(std::uint32_t)), "runtime clear actor status should include shown time property");
    BAHAMUT_REQUIRE((shownTime.has_value() && ReadUInt32At(statusTime.payload, shownTime->valueOffset) == 0), "runtime clear actor status should zero shown time");
}

TEST_CASE("Sleep wakes only after positive final damage", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    bahamut::map::MapRuntime&           runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "Sleep test session should resolve");
    session->character->parameters.hpMax   = 100U;
    session->character->parameters.hp      = 100U;
    constexpr std::uint32_t kSleepStatusId = 228001U;
    const auto              hasSleep       = [&]
    {
        return std::any_of(
            session->character->statusEffects.begin(),
            session->character->statusEffects.end(),
            [](const bahamut::map::CharacterStatusEffect& effect)
            {
                return effect.statusId == kSleepStatusId;
            });
    };
    BAHAMUT_REQUIRE(runtime.AddActorStatusEffect(0x100, session->ActorId(), kSleepStatusId, 1, 0, 30, 0).Succeeded(), "Sleep should apply before damage");
    const std::uint32_t hpBefore = session->character->parameters.hp;
    static_cast<void>(runtime.DamagePlayer(
        0x100, 0x500, 0, 1000U, bahamut::map::DamageActionType::Spell));
    BAHAMUT_REQUIRE(hasSleep(), "zero final damage should preserve Sleep");
    const bahamut::map::MapPlayerDamageResult positiveDamage = runtime.DamagePlayer(
        0x100, 0x500, 1, 2000U, bahamut::map::DamageActionType::Spell);
    BAHAMUT_REQUIRE((positiveDamage.actualDamageTaken == 1U && session->character->parameters.hp == hpBefore - 1U), "positive spell damage should reach the defender");
    BAHAMUT_REQUIRE(!hasSleep(), "positive final damage should wake Sleep through its damage-taken hook");
}

TEST_CASE("Removing a status effect resyncs shifted slots", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    for (std::uint32_t clientId : { 23001U, 23002U, 23003U })
    {
        bahamut::map::EventRuntimeResult add =
            runtime.AddActorStatusEffect(0x100, 0x300, 200000U + clientId, 1, 0, 60, 0);
        BAHAMUT_REQUIRE(add.Succeeded(), "status effect add should succeed");
    }

    bahamut::map::EventRuntimeResult remove =
        runtime.RemoveActorStatusEffect(0x100, 0x300, 200000U + 23002U);
    BAHAMUT_REQUIRE(remove.Succeeded(), "status effect remove should succeed");

    std::optional<std::uint16_t> slot1Code;
    std::optional<std::uint16_t> slot2Code;
    for (const bahamut::protocol::SubPacket& packet : remove.clientSends)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus))
        {
            continue;
        }

        const std::optional<std::uint16_t> slot = ReadUInt16At(packet.payload, 0x00);
        const std::optional<std::uint16_t> code = ReadUInt16At(packet.payload, 0x02);
        if (slot == 1)
        {
            slot1Code = code;
        }
        else if (slot == 2)
        {
            slot2Code = code;
        }
    }

    BAHAMUT_REQUIRE((slot1Code.has_value() && *slot1Code == 23003), "removing the middle effect should re-place the tail effect into slot 1");
    BAHAMUT_REQUIRE((slot2Code.has_value() && *slot2Code == 0), "removing the middle effect should clear the vacated slot 2");
}

// Moves a held effect's start into the past and returns the second it now ends.
static std::uint32_t BackdateStatus(bahamut::map::MapRuntime& runtime, std::uint32_t statusId)
{
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    const auto effectId = bahamut::map::ToEffectId(statusId - bahamut::map::kCharacterStatusEffectIdBase);
    const auto held     = session->statusEffects.Get(effectId);
    REQUIRE(held != nullptr);
    REQUIRE(session->statusEffects.RefreshTime(effectId, held->appliedAt - 30000U));
    return static_cast<std::uint32_t>(session->statusEffects.Get(effectId)->ExpiresAt() / 1000U);
}

TEST_CASE("Status shown time follows the live effect through a slot shift", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    for (const std::uint32_t statusId : { 223001U, 223002U, 223003U })
    {
        REQUIRE(runtime.AddActorStatusEffect(0x100, 0x300, statusId, 1, 0, 60, 0).Succeeded());
    }
    const std::uint32_t expiry = BackdateStatus(runtime, 223003U);

    const auto removed = runtime.RemoveActorStatusEffect(0x100, 0x300, 223002U);
    REQUIRE(removed.Succeeded());
    CHECK(LastStatusShownTime(removed.clientSends, 0x300, 1).value_or(0U) == expiry);
}

TEST_CASE("Status shown time keeps later expiries when a replacement hides a slot", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    for (const std::uint32_t statusId : { 223001U, 223002U })
    {
        REQUIRE(runtime.AddActorStatusEffect(0x100, 0x300, statusId, 1, 0, 60, 0).Succeeded());
    }
    const std::uint32_t expiry = BackdateStatus(runtime, 223002U);

    const auto replaced = runtime.ReplaceActorStatusEffect(0x100, 0x300, 223001U, 230105U, 0, 0, 45);
    REQUIRE(replaced.Succeeded());
    CHECK(LastStatusShownTime(replaced.clientSends, 0x300, 0).value_or(0U) == expiry);
}

TEST_CASE("Status shown time on a field update comes from the updated effect", "[map][map-runtime-actor-lifecycle]")
{
    using Field = bahamut::map::MapLuaStatusUpdateField;
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    REQUIRE(runtime.AddActorStatusEffect(0x100, 0x300, 223001U, 1, 0, 60, 0).Succeeded());
    const std::uint32_t expiry = BackdateStatus(runtime, 223001U);

    for (const Field field : { Field::Magnitude, Field::Tier, Field::Extra })
    {
        CAPTURE(static_cast<int>(field));
        const auto updated = runtime.UpdateActorStatusEffect(0x100, 0x300, 223001U, field, 5U);
        REQUIRE(updated.Succeeded());
        CHECK(LastStatusShownTime(updated.clientSends, 0x300, 0).value_or(0U) == expiry);
    }
    const auto lengthened = runtime.UpdateActorStatusEffect(0x100, 0x300, 223001U, Field::Duration, 120U);
    REQUIRE(lengthened.Succeeded());
    CHECK(LastStatusShownTime(lengthened.clientSends, 0x300, 0).value_or(0U) == expiry + 60U);
}

TEST_CASE("Status shown time is all ones for an effect that never ends", "[map][map-runtime-actor-lifecycle]")
{
    constexpr std::uint32_t   kNever   = 0xFFFFFFFFU;
    const std::uint32_t       duration = GENERATE(0U, 0xFFFFFFFFU);
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    REQUIRE(runtime.AddActorStatusEffect(0x100, 0x300, 223001U, 1, 0, 60, 0).Succeeded());

    const auto added = runtime.AddActorStatusEffect(0x100, 0x300, 223002U, 1, 0, duration, 0);
    REQUIRE(added.Succeeded());
    CHECK(LastStatusShownTime(added.clientSends, 0x300, 1).value_or(0U) == kNever);

    const auto replaced = runtime.ReplaceActorStatusEffect(0x100, 0x300, 223002U, 223003U, 1, 0, duration);
    REQUIRE(replaced.Succeeded());
    CHECK(LastStatusShownTime(replaced.clientSends, 0x300, 1).value_or(0U) == kNever);

    const auto shifted = runtime.RemoveActorStatusEffect(0x100, 0x300, 223001U);
    REQUIRE(shifted.Succeeded());
    CHECK(LastStatusShownTime(shifted.clientSends, 0x300, 0).value_or(0U) == kNever);
}

TEST_CASE("Status slot shift clears a held slot before its new status", "[map][map-runtime-actor-lifecycle]")
{
    using SlotWrites = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime    = primed.runtime;
    const auto                slotWrites = [](const auto& packets)
    {
        SlotWrites writes;
        for (const auto& packet : packets)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus))
            {
                writes.emplace_back(ReadUInt16At(packet.payload, 0x00), ReadUInt16At(packet.payload, 0x02));
            }
        }
        return writes;
    };
    // Untimed statuses share one shown time.
    for (const std::uint32_t statusId : { 223001U, 223002U })
    {
        REQUIRE(runtime.AddActorStatusEffect(0x100, 0x300, statusId, 1, 0, 0, 0).Succeeded());
    }

    SECTION("removal")
    {
        const auto removed = runtime.RemoveActorStatusEffect(0x100, 0x300, 223001U);
        REQUIRE(removed.Succeeded());
        CHECK(slotWrites(removed.clientSends) == SlotWrites{ { 0U, 0U }, { 0U, 23002U }, { 1U, 0U } });
        CHECK(LastStatusShownTime(removed.clientSends, 0x300, 0).value_or(0U) == 0xFFFFFFFFU);
    }
    SECTION("replacement with a hidden status and back")
    {
        const auto hidden = runtime.ReplaceActorStatusEffect(0x100, 0x300, 223001U, 230105U, 1, 0, 0);
        REQUIRE(hidden.Succeeded());
        CHECK(slotWrites(hidden.clientSends) == SlotWrites{ { 0U, 0U }, { 0U, 23002U }, { 1U, 0U } });
        // Only slot 0 is held now, so slot 1 needs no clear.
        const auto shown = runtime.ReplaceActorStatusEffect(0x100, 0x300, 230105U, 223003U, 1, 0, 0);
        REQUIRE(shown.Succeeded());
        CHECK(slotWrites(shown.clientSends) == SlotWrites{ { 0U, 0U }, { 0U, 23003U }, { 1U, 23002U } });
    }
}

TEST_CASE("Removing a status effect handles its edge cases", "[map][map-runtime-actor-lifecycle]")
{
    {
        PrimedMapRuntime          primed(MakeCharacter());
        bahamut::map::MapRuntime& runtime = primed.runtime;

        for (std::uint32_t clientId : { 23001U, 23002U, 23003U })
        {
            BAHAMUT_REQUIRE(runtime.AddActorStatusEffect(0x100, 0x300, 200000U + clientId, 1, 0, 60, 0).Succeeded(), "remove-first add should succeed");
        }

        bahamut::map::EventRuntimeResult remove =
            runtime.RemoveActorStatusEffect(0x100, 0x300, 200000U + 23001U);
        std::optional<std::uint16_t> slot0Code;
        std::optional<std::uint16_t> slot1Code;
        std::optional<std::uint16_t> slot2Code;
        for (const bahamut::protocol::SubPacket& packet : remove.clientSends)
        {
            if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus))
            {
                continue;
            }

            const std::optional<std::uint16_t> slot = ReadUInt16At(packet.payload, 0x00);
            const std::optional<std::uint16_t> code = ReadUInt16At(packet.payload, 0x02);
            if (slot == 0)
            {
                slot0Code = code;
            }
            else if (slot == 1)
            {
                slot1Code = code;
            }
            else if (slot == 2)
            {
                slot2Code = code;
            }
        }

        BAHAMUT_REQUIRE(remove.Succeeded(), "remove-first should succeed");
        BAHAMUT_REQUIRE(slot0Code == 23002, "remove-first should re-place the second effect into slot 0");
        BAHAMUT_REQUIRE(slot1Code == 23003, "remove-first should re-place the third effect into slot 1");
        BAHAMUT_REQUIRE(slot2Code == 0, "remove-first should clear the vacated slot 2");
    }

    {
        PrimedMapRuntime          primed(MakeCharacter());
        bahamut::map::MapRuntime& runtime = primed.runtime;

        BAHAMUT_REQUIRE(runtime.AddActorStatusEffect(0x100, 0x300, 200000U + 23001U, 1, 0, 60, 0).Succeeded(), "remove-only add should succeed");

        bahamut::map::EventRuntimeResult remove =
            runtime.RemoveActorStatusEffect(0x100, 0x300, 200000U + 23001U);
        bool clearedSlot0 = false;
        bool touchedSlot1 = false;
        for (const bahamut::protocol::SubPacket& packet : remove.clientSends)
        {
            if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus))
            {
                continue;
            }

            const std::optional<std::uint16_t> slot = ReadUInt16At(packet.payload, 0x00);
            const std::optional<std::uint16_t> code = ReadUInt16At(packet.payload, 0x02);
            if (slot == 0 && code == 0)
            {
                clearedSlot0 = true;
            }
            if (slot == 1)
            {
                touchedSlot1 = true;
            }
        }

        BAHAMUT_REQUIRE(remove.Succeeded(), "remove-only should succeed");
        BAHAMUT_REQUIRE(clearedSlot0, "remove-only should clear slot 0");
        BAHAMUT_REQUIRE(!touchedSlot1, "remove-only should not emit a slot-1 packet");
        return;
    }
}

TEST_CASE("Status effect expiry resyncs shifted slots", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const bool added =
        runtime.AddActorStatusEffect(0x100, 0x300, 200000U + 23001U, 1, 0, 0, 0).Succeeded() && runtime.AddActorStatusEffect(0x100, 0x300, 200000U + 23002U, 1, 0, 60, 0).Succeeded() && runtime.AddActorStatusEffect(0x100, 0x300, 200000U + 23003U, 1, 0, 0, 0).Succeeded();
    BAHAMUT_REQUIRE(added, "expiry-resync adds should succeed");

    bahamut::map::MapStatusTickResult tick =
        runtime.TickStatusEffectsAt(0x100, 9999999999999ULL);

    std::optional<std::uint16_t> slot1Code;
    std::optional<std::uint16_t> slot2Code;
    for (const bahamut::protocol::SubPacket& packet : tick.clientSends)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus))
        {
            continue;
        }

        const std::optional<std::uint16_t> slot = ReadUInt16At(packet.payload, 0x00);
        const std::optional<std::uint16_t> code = ReadUInt16At(packet.payload, 0x02);
        if (slot == 1)
        {
            slot1Code = code;
        }
        else if (slot == 2)
        {
            slot2Code = code;
        }
    }

    BAHAMUT_REQUIRE(slot1Code == 23003, "expiring the middle effect should re-place the tail effect into slot 1");
    BAHAMUT_REQUIRE(slot2Code == 0, "expiring the middle effect should clear the vacated slot 2");
}

TEST_CASE("Ticking status effects queues sends for delivery", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const bool added =
        runtime.AddActorStatusEffect(0x100, 0x300, 200000U + 23001U, 1, 0, 0, 0).Succeeded() && runtime.AddActorStatusEffect(0x100, 0x300, 200000U + 23002U, 1, 0, 60, 0).Succeeded() && runtime.AddActorStatusEffect(0x100, 0x300, 200000U + 23003U, 1, 0, 0, 0).Succeeded();
    BAHAMUT_REQUIRE(added, "tick-delivery adds should succeed");

    BAHAMUT_REQUIRE(!runtime.HasPendingSessionSends(0x100), "no pending sends before the tick");

    runtime.TickStatusEffects(9999999999999ULL);

    BAHAMUT_REQUIRE(runtime.HasPendingSessionSends(0x100), "void tick should queue the expiry-resync sends for delivery");

    std::vector<bahamut::protocol::SubPacket> drained =
        runtime.DrainPendingSessionSends(0x100);

    std::optional<std::uint16_t> slot1Code;
    std::optional<std::uint16_t> slot2Code;
    for (const bahamut::protocol::SubPacket& packet : drained)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus))
        {
            continue;
        }

        const std::optional<std::uint16_t> slot = ReadUInt16At(packet.payload, 0x00);
        const std::optional<std::uint16_t> code = ReadUInt16At(packet.payload, 0x02);
        if (slot == 1)
        {
            slot1Code = code;
        }
        else if (slot == 2)
        {
            slot2Code = code;
        }
    }

    BAHAMUT_REQUIRE(slot1Code == 23003, "delivered tick should re-place the tail effect into slot 1");
    BAHAMUT_REQUIRE(slot2Code == 0, "delivered tick should clear the vacated slot 2");
    BAHAMUT_REQUIRE(!runtime.HasPendingSessionSends(0x100), "drain should empty the pending queue");
}

TEST_CASE("Map runtime rejects actor status without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorStatus(0x100, 0, 3, 23129, 0x12345678);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set actor status should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime set actor status should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set actor status should not send without actor");
}

TEST_CASE("Map runtime rejects actor status with an invalid slot", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorStatus(
            0x100,
            0x300,
            static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStatusAllCount),
            23129,
            0x12345678);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set actor status should reject invalid slot");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::PacketBuildFailed, "runtime set actor status invalid slot should report packet failure");
    BAHAMUT_REQUIRE(result.actorStatusUpdateError == bahamut::map::ActorStatusUpdateError::InvalidStatusSlot, "runtime set actor status should preserve status update error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set actor status invalid slot should not send packets");
}

TEST_CASE("Map runtime replaces actor status", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.ReplaceActorStatus(0x100, 0x300, 3, 23129, 0x12345678);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime replace actor status should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 3, "runtime replace actor status should send clear, status, and timer packets");

    const bahamut::protocol::SubPacket& clear      = result.clientSends[0];
    const bahamut::protocol::SubPacket& status     = result.clientSends[1];
    const bahamut::protocol::SubPacket& statusTime = result.clientSends[2];
    const std::optional<PropertyView>   shownTime =
        FindProperty(statusTime, "charaWork.statusShownTime[3]");

    BAHAMUT_REQUIRE(HasOpcode(clear, bahamut::protocol::MapServerOpcode::SetActorStatus), "runtime replace actor status should clear with SetActorStatus");
    BAHAMUT_REQUIRE(HasOpcode(status, bahamut::protocol::MapServerOpcode::SetActorStatus), "runtime replace actor status should set with SetActorStatus");
    BAHAMUT_REQUIRE((clear.header.sourceId == 0x300 && status.header.sourceId == 0x300 && statusTime.header.sourceId == 0x300), "runtime replace actor status should write source actor");
    BAHAMUT_REQUIRE((ReadUInt16At(clear.payload, 0x00) == 3 && ReadUInt16At(clear.payload, 0x02) == 0), "runtime replace actor status should clear slot first");
    BAHAMUT_REQUIRE((ReadUInt16At(status.payload, 0x00) == 3 && ReadUInt16At(status.payload, 0x02) == 23129), "runtime replace actor status should set status second");
    BAHAMUT_REQUIRE(HasOpcode(statusTime, bahamut::protocol::MapServerOpcode::SetActorProperty), "runtime replace actor status should send status time property");
    BAHAMUT_REQUIRE((shownTime.has_value() && shownTime->size == sizeof(std::uint32_t)), "runtime replace actor status time should include shown time property");
    BAHAMUT_REQUIRE((shownTime.has_value() && ReadUInt32At(statusTime.payload, shownTime->valueOffset) == 0x12345678), "runtime replace actor status time should write shown time");
}

TEST_CASE("Map runtime sets all actor status", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::vector<bahamut::map::CharacterStatusEffect> statusEffects(2);
    statusEffects[0].statusId = 223129;
    statusEffects[1].statusId = 223130;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorStatusAll(0x100, 0x300, statusEffects);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set actor status all should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime set actor status all should send one packet");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorStatusAll), "runtime set actor status all should send SetActorStatusAll");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime set actor status all should write source actor");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x00) == 23129, "runtime set actor status all should write first status");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x02) == 23130, "runtime set actor status all should write second status");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x04) == 0, "runtime set actor status all should zero empty status slots");
}

TEST_CASE("Map runtime rejects all-actor status with an invalid status effect id", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::vector<bahamut::map::CharacterStatusEffect> statusEffects(1);
    statusEffects[0].statusId = 23129;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorStatusAll(0x100, 0x300, statusEffects);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set actor status all should reject raw status ids");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::PacketBuildFailed, "runtime set actor status all should report packet build failure");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set actor status all should not send invalid status packets");
}

TEST_CASE("Map runtime rejects actor state without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorState(
            0x100,
            0,
            bahamut::protocol::map::kSetActorStateActive,
            bahamut::protocol::map::kSetActorSubStatePlayer);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set actor state should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime set actor state should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set actor state should not send without actor");
}

TEST_CASE("Map runtime rejects actor sub stat without an actor", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorSubStat(0x100, 0, {});

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set actor substat should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime set actor substat should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set actor substat should not send without actor");
}

TEST_CASE("Map runtime ends the current event", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeRuntimeCurrentEvent(runtime);

    bahamut::map::EventRuntimeResult result  = runtime.EndCurrentEvent(0x100);
    const bahamut::map::MapSession*  session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*   player  = runtime.Players().GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime end current event should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime end current event should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::EndEvent), "runtime end current event should send EndEvent");
    BAHAMUT_REQUIRE(result.clientSends[0].header.targetId == 0x100, "runtime end current event should target player session");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x100, "runtime end current event should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0, "runtime end current event should match owner placeholder");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x08) == 2, "runtime end current event should write event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x09, "warpInn"), "runtime end current event should write event name");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventOwner == 0), "runtime end current event should clear session event owner");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventName.empty()), "runtime end current event should clear session event name");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventLuaParams.empty()), "runtime end current event should clear session Lua params");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventOwner == 0), "runtime end current event should clear live player event owner");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventName.empty()), "runtime end current event should clear live player event name");
}

TEST_CASE("Map runtime rejects running an event function without a current event", "[map][map-runtime-actor-lifecycle]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.RunCurrentEventFunction(0x100, "playScene");

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime run event function should reject missing current event");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingCurrentEvent, "runtime run event function should report missing current event");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime run event function should not send when current event is missing");
}

TEST_CASE("Tick onUpdate broadcasts a Lua-driven move", "[map][map-runtime-actor-lifecycle]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.updateResultPosition =
        bahamut::map::CharacterPosition{ 50.000, 0.000, 0.000, 1.000 };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    constexpr std::uint32_t kZoneA         = 23001;
    constexpr std::uint32_t kEntityActorId = 0x700;
    constexpr std::uint32_t kObserver      = 0x100;

    BAHAMUT_REQUIRE(RegisterZonePlayer(runtime, zoneRegistry, kObserver, kZoneA, 40.0, 0.0), "onUpdate test should register a nearby observer");

    bahamut::map::UpdatableEntity& entity =
        runtime.Updatables().GetOrCreate(kEntityActorId);
    entity.actorId    = kEntityActorId;
    entity.classId    = 1;
    entity.zoneId     = kZoneA;
    entity.zoneName   = "sea0Field01";
    entity.scriptPath = "globals/escort_walk";
    entity.position   = bahamut::map::CharacterPosition{ 0.000, 0.000, 0.000, 0.000 };

    runtime.TickOnUpdate(1000);
    const bool quietFirstTick =
        luaRuntime.updateCallActorIds.empty() && !runtime.HasPendingSessionSends(kObserver);

    runtime.TickOnUpdate(2000);
    const bahamut::map::UpdatableEntity* afterTick =
        runtime.Updatables().Get(kEntityActorId);
    std::vector<bahamut::protocol::SubPacket> drained =
        DrainViaStageBPoll(runtime, kObserver);

    const bool moveBroadcast = drained.size() == 1 && HasOpcode(drained[0], bahamut::protocol::MapServerOpcode::MoveActorToPosition) && drained[0].header.sourceId == kEntityActorId && drained[0].header.targetId == kObserver;

    BAHAMUT_REQUIRE(quietFirstTick, "the first onUpdate tick should stamp the clock without firing or broadcasting");
    BAHAMUT_REQUIRE((luaRuntime.updateCallActorIds.size() == 1 && luaRuntime.updateCallActorIds[0] == kEntityActorId), "the second tick should fire onUpdate for the registered entity");
    BAHAMUT_REQUIRE((afterTick != nullptr && afterTick->position.x == 50.0), "the entity should apply the position the script wrote back");
    BAHAMUT_REQUIRE(moveBroadcast, "the new position should broadcast a MoveActorToPosition to the nearby observer");
}
