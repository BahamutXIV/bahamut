#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/character_state.h"
#include "harness/require.h"
#include "session_lifecycle.h"
#include "zone/zone_in.h"
#include "zone/zone_registry.h"

namespace
{

bahamut::map::CharacterCore MakeCharacter(std::uint32_t currentZoneId = 23001)
{
    bahamut::map::CharacterCore character;
    character.id                        = 0x100;
    character.name                      = "Aldric";
    character.currentZoneId             = currentZoneId;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 17;
    return character;
}

bahamut::map::MapSession MakeSession(bahamut::map::CharacterCore character = MakeCharacter())
{
    bahamut::map::MapSession session;
    session.sessionId = character.id;
    session.zoneId    = character.EffectiveZoneId();
    session.character = std::move(character);
    return session;
}

bahamut::map::ZoneDefinition MakeZone(std::uint32_t id, std::string zoneName = "sea0Field01")
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = id;
    zone.zoneName  = std::move(zoneName);
    zone.regionId  = 101;
    zone.classPath = "/Area/Zone/ZoneMasterSeaS0";
    return zone;
}

bahamut::map::ZoneRegistry MakeZoneRegistry(std::vector<std::uint32_t> zoneIds = { 23001 })
{
    bahamut::map::ZoneRegistry registry;
    for (std::uint32_t zoneId : zoneIds)
    {
        (void)registry.AddZone(MakeZone(zoneId));
    }

    return registry;
}

TEST_CASE("Login zone-in plans the current zone", "[map][zone-in]")
{
    bahamut::map::MapSession session = MakeSession();
    session.loginDirectorActorId     = 0x65C00000;
    bahamut::map::MapDirectorState loginDirector;
    loginDirector.actorId   = 0x65C00000;
    loginDirector.zoneId    = 23001;
    loginDirector.isOwned   = true;
    loginDirector.isStarted = true;
    session.directors.push_back(std::move(loginDirector));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();

    bahamut::map::ZoneInPlan plan = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);

    BAHAMUT_REQUIRE(plan.Succeeded(), "login zone-in plan should succeed");
    BAHAMUT_REQUIRE(plan.kind == bahamut::map::ZoneInKind::Login, "login zone-in should preserve kind");
    BAHAMUT_REQUIRE(plan.sessionId == 0x100, "login zone-in should preserve session id");
    BAHAMUT_REQUIRE(plan.characterId == 0x100, "login zone-in should preserve character id");
    BAHAMUT_REQUIRE(plan.zoneId == 23001, "login zone-in should use current zone");
    BAHAMUT_REQUIRE(plan.spawnType == bahamut::map::kLoginZoneInSpawnType, "login zone-in should use login spawn type");
    BAHAMUT_REQUIRE(plan.loginDirectorActorId == 0x65C00000, "login zone-in should preserve login director actor id");
    BAHAMUT_REQUIRE(plan.areaKind == bahamut::map::ZoneAreaKind::PublicZone, "login zone-in should default to public zone");
    BAHAMUT_REQUIRE(!plan.privateArea.has_value(), "login zone-in should not invent a private area");
    BAHAMUT_REQUIRE(plan.zoneName == "sea0Field01", "login zone-in should preserve zone name");
    BAHAMUT_REQUIRE(plan.zoneClassPath == "/Area/Zone/ZoneMasterSeaS0", "login zone-in should preserve zone class path");
}

TEST_CASE("Transfer zone-in uses the destination and plans cleanup", "[map][zone-in]")
{
    bahamut::map::CharacterCore character   = MakeCharacter();
    character.destinationZoneId             = 24002;
    character.destinationSpawnType          = 3;
    character.currentPrivateArea            = "innRoom";
    character.currentPrivateAreaType        = 7;
    bahamut::map::MapSession   session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });

    bahamut::map::ZoneInPlan plan = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);

    BAHAMUT_REQUIRE(plan.Succeeded(), "transfer zone-in plan should succeed");
    BAHAMUT_REQUIRE(plan.kind == bahamut::map::ZoneInKind::Transfer, "transfer zone-in should preserve kind");
    BAHAMUT_REQUIRE(plan.zoneId == 24002, "transfer zone-in should use destination zone");
    BAHAMUT_REQUIRE(plan.spawnType == 3, "transfer zone-in should use destination spawn type");
    BAHAMUT_REQUIRE(plan.areaKind == bahamut::map::ZoneAreaKind::PrivateArea, "transfer zone-in should preserve private area shape");
    BAHAMUT_REQUIRE((plan.privateArea.has_value() && *plan.privateArea == "innRoom"), "transfer zone-in should preserve private area name");
    BAHAMUT_REQUIRE(plan.privateAreaType == 7, "transfer zone-in should preserve private area type");
}

TEST_CASE("Zone-in rejects a missing character", "[map][zone-in]")
{
    bahamut::map::MapSession session;
    session.sessionId                       = 0x100;
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();

    bahamut::map::ZoneInPlan plan = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "missing character zone-in should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::map::ZoneInError::MissingCharacter, "missing character zone-in should report missing character");
    BAHAMUT_REQUIRE(plan.sessionId == 0x100, "missing character zone-in should preserve session id");
}

TEST_CASE("Zone-in rejects a missing zone", "[map][zone-in]")
{
    bahamut::map::MapSession   session      = MakeSession(MakeCharacter(24002));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001 });

    bahamut::map::ZoneInPlan plan = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "missing zone zone-in should fail");
    BAHAMUT_REQUIRE(plan.error == bahamut::map::ZoneInError::MissingZone, "missing zone zone-in should report missing zone");
    BAHAMUT_REQUIRE(plan.zoneId == 24002, "missing zone zone-in should report missing zone id");
    BAHAMUT_REQUIRE(plan.characterId == 0x100, "missing zone zone-in should preserve character id");
}

TEST_CASE("Applying zone-in clears the destination state", "[map][zone-in]")
{
    bahamut::map::CharacterCore character   = MakeCharacter();
    character.destinationZoneId             = 24002;
    character.destinationSpawnType          = 3;
    bahamut::map::MapSession session        = MakeSession(std::move(character));
    session.needsZoneIn                     = true;
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 24002 });

    bahamut::map::ZoneInPlan        plan        = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInApplyResult applyResult = bahamut::map::ApplyZoneInPlan(session, plan);

    BAHAMUT_REQUIRE(plan.Succeeded(), "apply setup should produce a zone-in plan");
    BAHAMUT_REQUIRE(applyResult.Succeeded(), "zone-in apply should succeed");
    BAHAMUT_REQUIRE(session.zoneId == 24002, "zone-in apply should update session zone");
    BAHAMUT_REQUIRE(!session.needsZoneIn, "zone-in apply should clear pending zone-in");
    BAHAMUT_REQUIRE(!session.updatesLocked, "zone-in apply should unlock movement updates");
    BAHAMUT_REQUIRE(session.character.has_value(), "zone-in apply should preserve character");
    BAHAMUT_REQUIRE(session.character->currentZoneId == 24002, "zone-in apply should promote destination to current zone");
    BAHAMUT_REQUIRE(session.character->destinationZoneId == 0, "zone-in apply should clear destination zone");
    BAHAMUT_REQUIRE(session.character->destinationSpawnType == 0, "zone-in apply should clear destination spawn type");
}

} // namespace
