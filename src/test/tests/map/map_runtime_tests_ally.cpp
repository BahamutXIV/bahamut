#include "data/enums/mob_modifier.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using namespace bahamut::map;

constexpr std::uint32_t kPlayerSessionId = 0x100;
constexpr std::uint32_t kFoeId           = 0x701;
constexpr std::uint32_t kAllyId          = 0x702;

struct AllyAssistFixture
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed;
    MapSession*                         player = nullptr;
    MobState*                           foe    = nullptr;
    MobState*                           ally   = nullptr;

    AllyAssistFixture()
    : primed(MakeCharacter())
    {
        auto& runtime = primed.runtime;
        player        = runtime.Sessions().GetSession(kPlayerSessionId);
        REQUIRE((player != nullptr && player->character.has_value()));
        player->character->parameters.hp    = 100;
        player->character->parameters.hpMax = 100;
        MapContentAreaState area;
        area.contentAreaId   = 1U;
        area.ownerSessionId  = kPlayerSessionId;
        area.parentZoneId    = player->zoneId;
        area.areaName        = "AllyAssistArea";
        area.privateAreaType = 1U;
        player->contentAreas.push_back(area);
        player->character->currentContentInstanceId = ContentInstanceIdOf(area);
        player->character->currentPrivateArea       = area.areaName;
        player->character->currentPrivateAreaType   = area.privateAreaType;

        foe                  = &Place(kFoeId, true);
        foe->position        = { 10.0, 0.0, 0.0, 0.0 };
        foe->homePosition    = foe->position;
        ally                 = &Place(kAllyId, false);
        ally->assistsPlayers = true;
        ally->position       = { 2.0, 0.0, 0.0, 0.0 };
        ally->homePosition   = { 0.0, 0.0, 0.0, 0.0 };
    }

    MobState& Place(const std::uint32_t actorId, const bool hostile)
    {
        MobState& mob           = primed.runtime.Mobs().GetOrCreate(actorId);
        mob.actorId             = actorId;
        mob.zoneId              = player->zoneId;
        mob.hpMax               = 500U;
        mob.hp                  = 500U;
        mob.isHostile           = hostile;
        mob.owningSessionId     = kPlayerSessionId;
        mob.owningContentAreaId = 1U;
        return mob;
    }

    void PlayerFights()
    {
        foe->enmity.AddEnmity(player->character->id, 10.0);
        foe->currentAIState = MobAIState::Engaged;
    }

    void Tick(const std::uint64_t now)
    {
        REQUIRE(primed.runtime.TickMobAt(kAllyId, now).Succeeded());
    }
};

} // namespace

TEST_CASE("ally assist engages the foe a player fights", "[map][mob][ally][map-runtime-mob]")
{
    AllyAssistFixture fixture;
    fixture.Tick(1000U);
    CHECK_FALSE(fixture.ally->enmity.EnmityForEntity(kFoeId).has_value());

    fixture.PlayerFights();
    fixture.Tick(2000U);
    CHECK(fixture.ally->enmity.EnmityForEntity(kFoeId).has_value());

    SECTION("an ally without the modifier stays out of the fight")
    {
        fixture.ally->enmity.Reset();
        fixture.ally->assistsPlayers = false;
        fixture.Tick(3000U);
        CHECK_FALSE(fixture.ally->enmity.EnmityForEntity(kFoeId).has_value());
    }
}

TEST_CASE("ally assist prefers the foe a player targets", "[map][mob][ally][map-runtime-mob]")
{
    AllyAssistFixture fixture;
    MobState&         other = fixture.Place(0x703U, true);
    other.position          = { 12.0, 0.0, 0.0, 0.0 };
    other.enmity.AddEnmity(fixture.player->character->id, 10.0);
    other.currentAIState = MobAIState::Engaged;
    fixture.PlayerFights();
    fixture.player->attackTarget = 0x703U;
    fixture.Tick(1000U);
    CHECK(fixture.ally->enmity.EnmityForEntity(0x703U).has_value());
    CHECK_FALSE(fixture.ally->enmity.EnmityForEntity(kFoeId).has_value());
}

TEST_CASE("ally assist drops a foe no player hates", "[map][mob][ally][map-runtime-mob]")
{
    AllyAssistFixture fixture;
    fixture.foe->currentAIState = MobAIState::Engaged;
    fixture.ally->enmity.AddEnmity(kFoeId, 30.0);
    fixture.ally->currentAIState = MobAIState::Engaged;
    fixture.Tick(1000U);
    CHECK_FALSE(fixture.ally->enmity.EnmityForEntity(kFoeId).has_value());
}

TEST_CASE("ally assist re-homes where the fight ended", "[map][mob][ally][map-runtime-mob]")
{
    AllyAssistFixture fixture;
    fixture.PlayerFights();
    fixture.Tick(1000U);
    REQUIRE(fixture.ally->enmity.EnmityForEntity(kFoeId).has_value());

    fixture.foe->hp             = 0U;
    fixture.foe->currentAIState = MobAIState::Dead;
    fixture.Tick(2000U);
    CHECK(fixture.ally->enmity.Size() == 0U);
    CHECK(fixture.ally->homePosition.x == fixture.ally->position.x);
    CHECK(fixture.ally->homePosition.z == fixture.ally->position.z);
    CHECK(fixture.ally->currentAIState != MobAIState::Returning);
}

TEST_CASE("ally generates no TP from damage taken", "[map][mob][ally][map-runtime-mob]")
{
    AllyAssistFixture fixture;
    MobState&         plain = fixture.Place(0x704U, false);
    REQUIRE(fixture.primed.runtime.DamageMob(kAllyId, fixture.player->ActorId(), 100U).Succeeded());
    REQUIRE(fixture.primed.runtime.DamageMob(0x704U, fixture.player->ActorId(), 100U).Succeeded());
    CHECK(plain.tp > 0U);
    CHECK(fixture.ally->tp == 0U);
}
