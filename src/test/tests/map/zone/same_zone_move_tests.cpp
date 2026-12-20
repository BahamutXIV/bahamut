#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include "actor/player_registry.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/opcodes.h"
#include "session_lifecycle.h"
#include "zone/same_zone_move.h"
#include "zone/zone_in.h"

namespace
{

std::optional<std::uint16_t> ReadUInt16At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset + 1 >= packet.payload.size())
    {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(packet.payload[offset]) | (static_cast<std::uint16_t>(packet.payload[offset + 1]) << 8));
}

bahamut::map::CharacterCore MakeCharacter()
{
    bahamut::map::CharacterCore character;
    character.id            = 0x100;
    character.name          = "Aldric";
    character.currentZoneId = 23001;
    character.position      = { 1.000, 2.000, 3.000, 4.000 };
    return character;
}

bahamut::map::MapSession MakeSession(bahamut::map::CharacterCore character = MakeCharacter())
{
    bahamut::map::MapSession session;
    session.sessionId = character.id;
    session.zoneId    = character.currentZoneId;
    session.character = std::move(character);
    return session;
}

TEST_CASE("Same-zone move plans lock and control and teleport and unlock and instance update in order", "[map][same-zone-move]")
{
    bahamut::map::MapSession        session = MakeSession();
    bahamut::map::CharacterPosition position;
    position.x        = 11.500;
    position.y        = 22.250;
    position.z        = -33.750;
    position.rotation = 1.500;

    bahamut::map::SameZoneMovePlan plan =
        bahamut::map::PlanSameZoneMove(
            session,
            position,
            bahamut::protocol::map::kSetActorPositionSpawnTypeWarpYellow);

    BAHAMUT_REQUIRE(plan.Succeeded(), "same-zone move plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 5, "same-zone move should model runtime and packet order");

    const bahamut::map::SameZoneMoveEntry& lockUpdates    = plan.entries[0];
    const bahamut::map::SameZoneMoveEntry& control        = plan.entries[1];
    const bahamut::map::SameZoneMoveEntry& teleport       = plan.entries[2];
    const bahamut::map::SameZoneMoveEntry& unlockUpdates  = plan.entries[3];
    const bahamut::map::SameZoneMoveEntry& instanceUpdate = plan.entries[4];

    BAHAMUT_REQUIRE(control.HasPacket(), "same-zone move should queue _0xE2Packet");
    BAHAMUT_REQUIRE(teleport.HasPacket(), "same-zone move should queue CreateSpawnTeleport packet");

    bahamut::protocol::ByteReader teleportReader(teleport.packet->payload);
    std::optional<std::uint32_t>  leadingZero  = teleportReader.ReadUInt32();
    std::optional<std::uint32_t>  actorIdField = teleportReader.ReadUInt32();
    std::optional<float>          x            = teleportReader.ReadFloat32();
    std::optional<float>          y            = teleportReader.ReadFloat32();
    std::optional<float>          z            = teleportReader.ReadFloat32();
    std::optional<float>          rotation     = teleportReader.ReadFloat32();
    std::optional<std::uint16_t>  spawnType    = ReadUInt16At(*teleport.packet, 0x24);
    std::optional<std::uint16_t>  isZoning     = ReadUInt16At(*teleport.packet, 0x26);

    BAHAMUT_REQUIRE(plan.sessionId == 0x100, "same-zone move should preserve session id");
    BAHAMUT_REQUIRE(plan.actorId == 0x100, "same-zone move should preserve actor id");
    BAHAMUT_REQUIRE(plan.zoneId == 23001, "same-zone move should preserve active zone");
    BAHAMUT_REQUIRE(lockUpdates.kind == bahamut::map::SameZoneMoveEntryKind::LockUpdates, "same-zone move should first lock updates");
    BAHAMUT_REQUIRE(control.kind == bahamut::map::SameZoneMoveEntryKind::Unknown0xE2Packet, "same-zone move should queue _0xE2 control before teleport");
    BAHAMUT_REQUIRE(HasOpcode(*control.packet, bahamut::protocol::MapServerOpcode::Unknown0xE2), "same-zone move control should use _0xE2 opcode");
    BAHAMUT_REQUIRE(control.packet->payload[0] == bahamut::map::kSameZoneMoveControlValue, "same-zone move control should use 0x10 value");
    BAHAMUT_REQUIRE(teleport.kind == bahamut::map::SameZoneMoveEntryKind::SetActorPositionPacket, "same-zone move should queue SetActorPosition teleport");
    BAHAMUT_REQUIRE(HasOpcode(*teleport.packet, bahamut::protocol::MapServerOpcode::SetActorPosition), "same-zone move teleport should use SetActorPosition opcode");
    BAHAMUT_REQUIRE((leadingZero.has_value() && *leadingZero == 0), "same-zone teleport should preserve leading zero");
    BAHAMUT_REQUIRE((actorIdField.has_value() && *actorIdField == 0xFFFFFFFF), "same-zone teleport should use self actor field");
    BAHAMUT_REQUIRE((x.has_value() && *x == 11.5F), "same-zone teleport should preserve x");
    BAHAMUT_REQUIRE((y.has_value() && *y == 22.25F), "same-zone teleport should preserve y");
    BAHAMUT_REQUIRE((z.has_value() && *z == -33.75F), "same-zone teleport should preserve z");
    BAHAMUT_REQUIRE((rotation.has_value() && *rotation == 1.5F), "same-zone teleport should preserve rotation");
    BAHAMUT_REQUIRE((spawnType.has_value() && *spawnType == bahamut::protocol::map::kSetActorPositionSpawnTypeWarpYellow), "same-zone teleport should preserve spawn type");
    BAHAMUT_REQUIRE((isZoning.has_value() && *isZoning == 0), "same-zone teleport should not set zoning flag");
    BAHAMUT_REQUIRE(unlockUpdates.kind == bahamut::map::SameZoneMoveEntryKind::UnlockUpdates, "same-zone move should unlock updates after teleport");
    BAHAMUT_REQUIRE(instanceUpdate.kind == bahamut::map::SameZoneMoveEntryKind::SendInstanceUpdate, "same-zone move should finish with instance update");
}

TEST_CASE("Same-zone move uses the default spawn type", "[map][same-zone-move]")
{
    bahamut::map::MapSession        session = MakeSession();
    bahamut::map::CharacterPosition position;
    position.x        = 1.000;
    position.y        = 2.000;
    position.z        = 3.000;
    position.rotation = 4.000;

    bahamut::map::SameZoneMovePlan plan = bahamut::map::PlanSameZoneMove(session, position);
    BAHAMUT_REQUIRE(plan.Succeeded(), "same-zone default spawn setup should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 5, "same-zone default spawn setup should include teleport packet");

    const bahamut::map::SameZoneMoveEntry& teleport  = plan.entries[2];
    std::optional<std::uint16_t>           spawnType = ReadUInt16At(*teleport.packet, 0x24);

    BAHAMUT_REQUIRE(plan.spawnType == bahamut::map::kSameZoneMoveDefaultSpawnType, "same-zone move should store default spawn type");
    BAHAMUT_REQUIRE((spawnType.has_value() && *spawnType == bahamut::map::kSameZoneMoveDefaultSpawnType), "same-zone move should write default spawn type");
}

TEST_CASE("Applying a same-zone move updates the session position", "[map][same-zone-move]")
{
    bahamut::map::MapSession session = MakeSession();
    session.updatesLocked            = true;
    bahamut::map::CharacterPosition position;
    position.x        = 44.000;
    position.y        = 55.000;
    position.z        = 66.000;
    position.rotation = 2.250;

    bahamut::map::SameZoneMovePlan        plan = bahamut::map::PlanSameZoneMove(session, position);
    bahamut::map::SameZoneMoveApplyResult result =
        bahamut::map::ApplySameZoneMovePlan(session, plan);

    BAHAMUT_REQUIRE(plan.Succeeded(), "same-zone apply setup should plan");
    BAHAMUT_REQUIRE(result.Succeeded(), "same-zone apply should succeed");
    BAHAMUT_REQUIRE(session.character.has_value(), "same-zone apply should keep character");
    BAHAMUT_REQUIRE(session.character->position.x == 44.0, "same-zone apply should update x");
    BAHAMUT_REQUIRE(session.character->position.y == 55.0, "same-zone apply should update y");
    BAHAMUT_REQUIRE(session.character->position.z == 66.0, "same-zone apply should update z");
    BAHAMUT_REQUIRE(session.character->position.rotation == 2.25, "same-zone apply should update rotation");
    BAHAMUT_REQUIRE(session.zoneId == 23001, "same-zone apply should preserve session zone");
    BAHAMUT_REQUIRE(session.character->currentZoneId == 23001, "same-zone apply should preserve current zone");
    BAHAMUT_REQUIRE(!session.updatesLocked, "same-zone apply should leave updates unlocked like");
    BAHAMUT_REQUIRE(session.updatesUnlockCount == 1, "same-zone apply should record update unlock");
    BAHAMUT_REQUIRE(session.instanceUpdateCount == 1, "same-zone apply should record instance update");
    BAHAMUT_REQUIRE(!session.lastInstanceUpdateForced, "same-zone apply should not force the instance update");
}

TEST_CASE("Applying a same-zone move updates the live player registry", "[map][same-zone-move]")
{
    bahamut::map::MapSession session = MakeSession();
    bahamut::map::ZoneInPlan zoneInPlan;
    zoneInPlan.sessionId   = session.sessionId;
    zoneInPlan.characterId = session.character->id;
    zoneInPlan.zoneId      = session.character->currentZoneId;
    bahamut::map::PlayerRegistry       players;
    bahamut::map::PlayerRegistryResult addResult = players.AddOrMovePlayer(session, zoneInPlan);

    bahamut::map::CharacterPosition position;
    position.x        = 101.000;
    position.y        = 202.000;
    position.z        = 303.000;
    position.rotation = 1.250;

    bahamut::map::SameZoneMovePlan        plan = bahamut::map::PlanSameZoneMove(session, position);
    bahamut::map::SameZoneMoveApplyResult result =
        bahamut::map::ApplySameZoneMovePlan(session, players, plan);
    const bahamut::map::MapPlayer* player = players.GetPlayer(session.sessionId);

    BAHAMUT_REQUIRE(addResult.Succeeded(), "same-zone registry setup should add player");
    BAHAMUT_REQUIRE(plan.Succeeded(), "same-zone registry setup should plan");
    BAHAMUT_REQUIRE(result.Succeeded(), "same-zone registry apply should succeed");
    BAHAMUT_REQUIRE(player != nullptr, "same-zone registry apply should keep player");
    BAHAMUT_REQUIRE((player != nullptr && player->position.x == 101.0), "same-zone registry apply should update x");
    BAHAMUT_REQUIRE((player != nullptr && player->position.y == 202.0), "same-zone registry apply should update y");
    BAHAMUT_REQUIRE((player != nullptr && player->position.z == 303.0), "same-zone registry apply should update z");
    BAHAMUT_REQUIRE((player != nullptr && player->position.rotation == 1.25), "same-zone registry apply should update rotation");
    BAHAMUT_REQUIRE(players.ZonePlayerCount(23001) == 1, "same-zone registry apply should preserve zone membership");
}

TEST_CASE("Same-zone move rejects a missing character", "[map][same-zone-move]")
{
    bahamut::map::MapSession session;
    session.sessionId = 0x100;
    session.zoneId    = 23001;
    bahamut::map::CharacterPosition position;

    bahamut::map::SameZoneMovePlan plan = bahamut::map::PlanSameZoneMove(session, position);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "same-zone move should reject missing character");
    BAHAMUT_REQUIRE(plan.error == bahamut::map::SameZoneMoveError::MissingCharacter, "same-zone move should report missing character");
    BAHAMUT_REQUIRE(plan.entries.empty(), "same-zone move should not queue packets without a character");
}

TEST_CASE("Same-zone move rejects a zone mismatch", "[map][same-zone-move]")
{
    bahamut::map::MapSession session = MakeSession();
    session.zoneId                   = 23002;
    bahamut::map::CharacterPosition position;

    bahamut::map::SameZoneMovePlan plan = bahamut::map::PlanSameZoneMove(session, position);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "same-zone move should reject zone mismatch");
    BAHAMUT_REQUIRE(plan.error == bahamut::map::SameZoneMoveError::ZoneMismatch, "same-zone move should report zone mismatch");
    BAHAMUT_REQUIRE(plan.entries.empty(), "same-zone move should not queue packets for another zone");
}

} // namespace

TEST_CASE("same-zone moves record and replace pending repositions", "[map][zone][same-zone-move]")
{
    using namespace bahamut::map;
    MapSession              session = MakeSession();
    const CharacterPosition destination{ 44.000, 55.000, 66.000, 2.250 };
    const auto              beforeMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
    REQUIRE(ApplySameZoneMovePlan(session, PlanSameZoneMove(session, destination)).Succeeded());
    const auto afterMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
    REQUIRE(session.pendingReposition.has_value());
    const MapSessionPendingReposition& pending = *session.pendingReposition;
    CHECK(pending.zoneId == 23001U);
    CHECK(pending.sourceX == 1.000);
    CHECK(pending.sourceY == 2.000);
    CHECK(pending.sourceZ == 3.000);
    CHECK(pending.destinationX == destination.x);
    CHECK(pending.destinationY == destination.y);
    CHECK(pending.destinationZ == destination.z);
    CHECK(pending.expiresAtMillis >= beforeMillis + kSameZoneMoveStaleSampleWindowMillis);
    CHECK(pending.expiresAtMillis <= afterMillis + kSameZoneMoveStaleSampleWindowMillis);
    CHECK(pending.expiresAtMillis > afterMillis);

    SECTION("a second move replaces the source destination and deadline")
    {
        session.pendingReposition->expiresAtMillis = 1U;
        const CharacterPosition second{ 77.000, 88.000, 99.000, 1.000 };
        REQUIRE(ApplySameZoneMovePlan(session, PlanSameZoneMove(session, second)).Succeeded());
        REQUIRE(session.pendingReposition.has_value());
        CHECK(session.pendingReposition->zoneId == 23001U);
        CHECK(session.pendingReposition->sourceX == destination.x);
        CHECK(session.pendingReposition->sourceY == destination.y);
        CHECK(session.pendingReposition->sourceZ == destination.z);
        CHECK(session.pendingReposition->destinationX == second.x);
        CHECK(session.pendingReposition->destinationY == second.y);
        CHECK(session.pendingReposition->destinationZ == second.z);
        CHECK(session.pendingReposition->expiresAtMillis >= afterMillis + kSameZoneMoveStaleSampleWindowMillis);
    }

    SECTION("identical coordinates clear a prior record even when rotation changes")
    {
        CharacterPosition same = destination;
        same.rotation          = 0.500;
        REQUIRE(ApplySameZoneMovePlan(session, PlanSameZoneMove(session, same)).Succeeded());
        CHECK_FALSE(session.pendingReposition.has_value());
    }
}

TEST_CASE("same-zone moves to identical coordinates record nothing", "[map][zone][same-zone-move]")
{
    using namespace bahamut::map;
    MapSession session = MakeSession();
    REQUIRE(ApplySameZoneMovePlan(session, PlanSameZoneMove(session, session.character->position)).Succeeded());
    CHECK_FALSE(session.pendingReposition.has_value());
}
