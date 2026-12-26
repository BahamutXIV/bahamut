#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/character_state.h"
#include "actor/player_registry.h"
#include "harness/require.h"
#include "session_lifecycle.h"
#include "zone/zone_in.h"
#include "zone/zone_registry.h"

namespace
{

bahamut::map::CharacterCore MakeCharacter(std::uint32_t currentZoneId = 23001)
{
    bahamut::map::CharacterCore character;
    character.id                = 0x100;
    character.name              = "Aldric";
    character.currentZoneId     = currentZoneId;
    character.position.x        = 1.000;
    character.position.y        = 2.000;
    character.position.z        = 3.000;
    character.position.rotation = 4.000;
    return character;
}

bahamut::map::MapSession MakeSession(bahamut::map::CharacterCore character = MakeCharacter())
{
    bahamut::map::MapSession session;
    session.sessionId = character.id;
    session.zoneId    = character.EffectiveZoneId();
    session.moveState = 0;
    session.character = std::move(character);
    return session;
}

bahamut::map::ZoneDefinition MakeZone(std::uint32_t id)
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = id;
    zone.zoneName  = "sea0Field01";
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

TEST_CASE("Player registry adds a login player", "[map][player-registry]")
{
    bahamut::map::MapSession     session      = MakeSession();
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    bahamut::map::PlayerRegistryResult result       = registry.AddOrMovePlayer(session, plan);
    const bahamut::map::MapPlayer*     player       = registry.GetPlayer(0x100);
    std::vector<std::uint32_t>         zoneSessions = registry.SessionsInZone(23001);

    BAHAMUT_REQUIRE(plan.Succeeded(), "player registry login setup should plan zone-in");
    BAHAMUT_REQUIRE(result.Succeeded(), "player registry should add login player");
    BAHAMUT_REQUIRE(registry.PlayerCount() == 1, "player registry should track one player");
    BAHAMUT_REQUIRE(registry.ZonePlayerCount(23001) == 1, "player registry should track zone count");
    BAHAMUT_REQUIRE((zoneSessions.size() == 1 && zoneSessions[0] == 0x100), "player registry should index player by zone");
    BAHAMUT_REQUIRE(player != nullptr, "player registry should return added player");
    BAHAMUT_REQUIRE((player != nullptr && player->actorId == 0x100), "player registry should use character id as actor id");
    BAHAMUT_REQUIRE((player != nullptr && player->characterId == 0x100), "player registry should preserve character id");
    BAHAMUT_REQUIRE((player != nullptr && player->zoneId == 23001), "player registry should preserve zone id");
    BAHAMUT_REQUIRE((player != nullptr && player->areaKind == bahamut::map::ZoneAreaKind::PublicZone), "player registry should preserve area kind");
    BAHAMUT_REQUIRE((player != nullptr && player->position.x == 1.0), "player registry should preserve position");
    BAHAMUT_REQUIRE((player != nullptr && player->moveState == 0), "player registry should preserve move state");
}

TEST_CASE("Player registry moves a transfer player", "[map][player-registry]")
{
    bahamut::map::MapSession     session           = MakeSession();
    bahamut::map::ZoneRegistry   startZoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     loginPlan         = bahamut::map::PlanLoginZoneIn(session, startZoneRegistry);
    bahamut::map::PlayerRegistry registry;

    BAHAMUT_REQUIRE(registry.AddOrMovePlayer(session, loginPlan).Succeeded(), "player registry move setup should add login player");

    session.character->destinationZoneId            = 24002;
    session.character->destinationSpawnType         = 3;
    session.character->currentPrivateArea           = "innRoom";
    session.character->currentPrivateAreaType       = 7;
    bahamut::map::ZoneRegistry transferZoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::ZoneInPlan   transferPlan         = bahamut::map::PlanTransferZoneIn(session, transferZoneRegistry);

    bahamut::map::PlayerRegistryResult result = registry.AddOrMovePlayer(session, transferPlan);
    const bahamut::map::MapPlayer*     player = registry.GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "player registry should move transfer player");
    BAHAMUT_REQUIRE(registry.PlayerCount() == 1, "player registry move should not duplicate player");
    BAHAMUT_REQUIRE(registry.ZonePlayerCount(23001) == 0, "player registry move should remove player from old zone");
    BAHAMUT_REQUIRE(registry.ZonePlayerCount(24002) == 1, "player registry move should add player to new zone");
    BAHAMUT_REQUIRE((player != nullptr && player->zoneId == 24002), "player registry move should update player zone");
    BAHAMUT_REQUIRE((player != nullptr && player->areaKind == bahamut::map::ZoneAreaKind::PrivateArea), "player registry move should preserve private area kind");
    BAHAMUT_REQUIRE((player != nullptr && player->privateArea.has_value() && *player->privateArea == "innRoom"), "player registry move should preserve private area name");
    BAHAMUT_REQUIRE((player != nullptr && player->privateAreaType == 7), "player registry move should preserve private area type");
}

TEST_CASE("Player registry removes a player", "[map][player-registry]")
{
    bahamut::map::MapSession     session      = MakeSession();
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    BAHAMUT_REQUIRE(registry.AddOrMovePlayer(session, plan).Succeeded(), "player registry remove setup should add player");

    registry.RemovePlayer(0x100);

    BAHAMUT_REQUIRE(!registry.Contains(0x100), "player registry should remove player");
    BAHAMUT_REQUIRE(registry.PlayerCount() == 0, "player registry remove should clear count");
    BAHAMUT_REQUIRE(registry.ZonePlayerCount(23001) == 0, "player registry remove should clear zone index");
}

TEST_CASE("Player registry updates position", "[map][player-registry]")
{
    bahamut::map::MapSession     session      = MakeSession();
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    BAHAMUT_REQUIRE(registry.AddOrMovePlayer(session, plan).Succeeded(), "player registry position setup should add player");

    session.character->position.x        = 10.000;
    session.character->position.y        = 20.000;
    session.character->position.z        = 30.000;
    session.character->position.rotation = 1.500;
    session.moveState                    = 2;

    bahamut::map::PlayerRegistryResult result = registry.UpdatePlayerPosition(session);
    const bahamut::map::MapPlayer*     player = registry.GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "player registry should update player position");
    BAHAMUT_REQUIRE((player != nullptr && player->position.x == 10.0), "player registry update should store x");
    BAHAMUT_REQUIRE((player != nullptr && player->position.y == 20.0), "player registry update should store y");
    BAHAMUT_REQUIRE((player != nullptr && player->position.z == 30.0), "player registry update should store z");
    BAHAMUT_REQUIRE((player != nullptr && player->position.rotation == 1.5), "player registry update should store rotation");
    BAHAMUT_REQUIRE((player != nullptr && player->moveState == 2), "player registry update should store move state");
}

TEST_CASE("Player registry preserves target state on add", "[map][player-registry]")
{
    bahamut::map::MapSession session          = MakeSession();
    session.currentTarget                     = 0x200;
    session.attackTarget                      = 0x300;
    session.isAutoAttackEnabled               = true;
    session.currentLockedTarget               = 0x400;
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    bahamut::map::PlayerRegistryResult result = registry.AddOrMovePlayer(session, plan);
    const bahamut::map::MapPlayer*     player = registry.GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "player registry target add should succeed");
    BAHAMUT_REQUIRE((player != nullptr && player->currentTarget == 0x200), "player registry add should preserve current target");
    BAHAMUT_REQUIRE((player != nullptr && player->attackTarget == 0x300), "player registry add should preserve attack target");
    BAHAMUT_REQUIRE((player != nullptr && player->isAutoAttackEnabled), "player registry add should preserve auto attack state");
    BAHAMUT_REQUIRE((player != nullptr && player->currentLockedTarget == 0x400), "player registry add should preserve locked target");
}

TEST_CASE("Player registry updates target state", "[map][player-registry]")
{
    bahamut::map::MapSession     session      = MakeSession();
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    BAHAMUT_REQUIRE(registry.AddOrMovePlayer(session, plan).Succeeded(), "player registry target update setup should add player");

    session.currentTarget       = 0x200;
    session.attackTarget        = 0x300;
    session.isAutoAttackEnabled = true;
    session.currentLockedTarget = 0x400;

    bahamut::map::PlayerRegistryResult targetResult = registry.UpdatePlayerTargetState(session);
    bahamut::map::PlayerRegistryResult lockResult   = registry.UpdatePlayerLockedTarget(session);
    const bahamut::map::MapPlayer*     player       = registry.GetPlayer(0x100);

    BAHAMUT_REQUIRE(targetResult.Succeeded(), "player registry should update target state");
    BAHAMUT_REQUIRE(lockResult.Succeeded(), "player registry should update locked target");
    BAHAMUT_REQUIRE((player != nullptr && player->currentTarget == 0x200), "player registry target update should store current target");
    BAHAMUT_REQUIRE((player != nullptr && player->attackTarget == 0x300), "player registry target update should store attack target");
    BAHAMUT_REQUIRE((player != nullptr && player->isAutoAttackEnabled), "player registry target update should store auto attack state");
    BAHAMUT_REQUIRE((player != nullptr && player->currentLockedTarget == 0x400), "player registry locked target update should store locked target");
}

TEST_CASE("Player registry updates countdown", "[map][player-registry]")
{
    bahamut::map::MapSession     session      = MakeSession();
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    BAHAMUT_REQUIRE(registry.AddOrMovePlayer(session, plan).Succeeded(), "player registry countdown update setup should add player");

    session.countdownLength   = 10;
    session.countdownSyncTime = 0x1122334455667788;

    bahamut::map::PlayerRegistryResult result = registry.UpdatePlayerCountdown(session);
    const bahamut::map::MapPlayer*     player = registry.GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "player registry should update countdown");
    BAHAMUT_REQUIRE((player != nullptr && player->countdownLength == 10), "player registry countdown update should store length");
    BAHAMUT_REQUIRE((player != nullptr && player->countdownSyncTime == 0x1122334455667788), "player registry countdown update should store sync time");
}

TEST_CASE("Player registry preserves event state on add", "[map][player-registry]")
{
    bahamut::map::MapSession session          = MakeSession();
    session.currentEventTriggerActor          = 0x200;
    session.currentEventOwner                 = 0x300;
    session.currentEventServerCodes           = 0x400;
    session.currentEventUnknown               = 0x500;
    session.currentEventType                  = 2;
    session.currentEventName                  = "warpInn";
    session.currentEventLuaParams             = { 0x02, 0x44, 0x0F };
    session.lastEventUpdateTriggerActor       = 0x210;
    session.lastEventUpdateServerCodes        = 0x410;
    session.lastEventUpdateKind               = 0x510;
    session.lastEventUpdateUnknown2           = 0x610;
    session.lastEventUpdateType               = 3;
    session.lastEventUpdateLuaParams          = { 0x04, 0x10, 0x0F };
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    bahamut::map::PlayerRegistryResult result = registry.AddOrMovePlayer(session, plan);
    const bahamut::map::MapPlayer*     player = registry.GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "player registry event add should succeed");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventName == "warpInn"), "player registry add should preserve current event name");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventOwner == 0x300), "player registry add should preserve current event owner");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventLuaParams == std::vector<std::uint8_t>({ 0x02, 0x44, 0x0F })), "player registry add should preserve current event Lua params");
    BAHAMUT_REQUIRE((player != nullptr && player->lastEventUpdateServerCodes == 0x410), "player registry add should preserve event update server codes");
    BAHAMUT_REQUIRE((player != nullptr && player->lastEventUpdateLuaParams == std::vector<std::uint8_t>({ 0x04, 0x10, 0x0F })), "player registry add should preserve event update Lua params");
}

TEST_CASE("Player registry updates event state", "[map][player-registry]")
{
    bahamut::map::MapSession     session      = MakeSession();
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::ZoneInPlan     plan         = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::PlayerRegistry registry;

    BAHAMUT_REQUIRE(registry.AddOrMovePlayer(session, plan).Succeeded(), "player registry event update setup should add player");

    session.currentEventTriggerActor    = 0x200;
    session.currentEventOwner           = 0x300;
    session.currentEventServerCodes     = 0x400;
    session.currentEventUnknown         = 0x500;
    session.currentEventType            = 2;
    session.currentEventName            = "warpInn";
    session.currentEventLuaParams       = { 0x02, 0x44, 0x0F };
    session.lastEventUpdateTriggerActor = 0x210;
    session.lastEventUpdateServerCodes  = 0x410;
    session.lastEventUpdateKind         = 0x510;
    session.lastEventUpdateUnknown2     = 0x610;
    session.lastEventUpdateType         = 3;
    session.lastEventUpdateLuaParams    = { 0x04, 0x10, 0x0F };

    bahamut::map::PlayerRegistryResult result = registry.UpdatePlayerEventState(session);
    const bahamut::map::MapPlayer*     player = registry.GetPlayer(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "player registry should update event state");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventTriggerActor == 0x200), "player registry event update should store trigger actor");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventOwner == 0x300), "player registry event update should store owner actor");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventServerCodes == 0x400), "player registry event update should store server codes");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventUnknown == 0x500), "player registry event update should store unknown");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventType == 2), "player registry event update should store event type");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventName == "warpInn"), "player registry event update should store event name");
    BAHAMUT_REQUIRE((player != nullptr && player->currentEventLuaParams == std::vector<std::uint8_t>({ 0x02, 0x44, 0x0F })), "player registry event update should store current Lua params");
    BAHAMUT_REQUIRE((player != nullptr && player->lastEventUpdateTriggerActor == 0x210), "player registry event update should store update trigger");
    BAHAMUT_REQUIRE((player != nullptr && player->lastEventUpdateServerCodes == 0x410), "player registry event update should store update server codes");
    BAHAMUT_REQUIRE((player != nullptr && player->lastEventUpdateLuaParams == std::vector<std::uint8_t>({ 0x04, 0x10, 0x0F })), "player registry event update should store update Lua params");
}

TEST_CASE("Player registry lists active zones", "[map][player-registry]")
{
    bahamut::map::ZoneRegistry   zoneRegistry = MakeZoneRegistry({ 23001, 24001 });
    bahamut::map::PlayerRegistry registry;

    auto add = [&](std::uint32_t id, std::uint32_t zoneId)
    {
        bahamut::map::CharacterCore character = MakeCharacter(zoneId);
        character.id                          = id;
        bahamut::map::MapSession session      = MakeSession(character);
        return registry.AddOrMovePlayer(
                           session, bahamut::map::PlanLoginZoneIn(session, zoneRegistry))
            .Succeeded();
    };

    const bool                       added  = add(0x100, 23001) && add(0x200, 23001) && add(0x300, 24001);
    const std::vector<std::uint32_t> active = registry.ActiveZoneIds();

    registry.RemovePlayer(0x100);
    registry.RemovePlayer(0x200);
    const std::vector<std::uint32_t> afterRemoval = registry.ActiveZoneIds();

    BAHAMUT_REQUIRE(added, "active-zone test should register three players");
    BAHAMUT_REQUIRE(active == std::vector<std::uint32_t>({ 23001, 24001 }), "active zones should list every zone holding a player, sorted");
    BAHAMUT_REQUIRE(afterRemoval == std::vector<std::uint32_t>({ 24001 }), "emptying a zone should drop it from the active list");
}

TEST_CASE("Player registry rejects a missing character", "[map][player-registry]")
{
    bahamut::map::MapSession session;
    session.sessionId = 0x100;
    bahamut::map::ZoneInPlan plan;
    plan.sessionId   = 0x100;
    plan.characterId = 0x100;
    plan.zoneId      = 23001;
    bahamut::map::PlayerRegistry registry;

    bahamut::map::PlayerRegistryResult result = registry.AddOrMovePlayer(session, plan);

    BAHAMUT_REQUIRE(!result.Succeeded(), "player registry missing character should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::PlayerRegistryError::MissingCharacter, "player registry missing character should report missing character");
    BAHAMUT_REQUIRE(registry.PlayerCount() == 0, "player registry missing character should not add player");
}

} // namespace
