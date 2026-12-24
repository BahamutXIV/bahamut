#include <catch2/catch_test_macros.hpp>

#include "ai/helpers/target_find.h"
#include "harness/test_application.h"
#include "mob/ambient_mobs.h"
#include "mob/mob_registry.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace
{

using namespace bahamut::map;

constexpr TargetFilter hostileAlive{ TargetRelation::Hostile, TargetLife::Alive };

MobState& AddMob(MobRegistry& mobs, std::uint32_t id, CharacterPosition position = {})
{
    auto& mob     = mobs.GetOrCreate(id);
    mob.zoneId    = 131;
    mob.hp        = 100;
    mob.isHostile = true;
    mob.position  = position;
    return mob;
}

bool Contains(const std::vector<ActorHandle>& targets, std::uint32_t id)
{
    return std::any_of(targets.begin(), targets.end(), [id](const auto& target)
                       {
                           return target.actorId == id;
                       });
}

} // namespace

TEST_CASE("TargetFind filters targets and height-banded areas", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile = false;
    AddMob(mobs, 2, { 3.000, 4.000, 0.000, 0.000 });
    AddMob(mobs, 3, { 3.000, 4.010, 0.000, 0.000 });
    AddMob(mobs, 4, { 0.000, 0.000, 1.000, 0.000 }).zoneId    = 132;
    AddMob(mobs, 5, { 0.000, 0.000, 1.000, 0.000 }).hp        = 0;
    AddMob(mobs, 6, { 0.000, 0.000, 1.000, 0.000 }).isHostile = false;
    const TargetFind find(sessions, mobs, 1);
    const auto       target = find.FindSingleTarget(2, hostileAlive);
    REQUIRE(target);
    REQUIRE(find.IsValidTarget(*target, hostileAlive));
    REQUIRE_FALSE(find.FindSingleTarget(99, hostileAlive));
    REQUIRE_FALSE(find.FindSingleTarget(1, hostileAlive));
    REQUIRE(find.FindSingleTarget(1, { TargetRelation::Self, TargetLife::Alive }));
    REQUIRE_FALSE(find.FindSingleTarget(4, hostileAlive));
    REQUIRE_FALSE(find.FindSingleTarget(5, hostileAlive));
    REQUIRE(find.FindSingleTarget(5, { TargetRelation::Hostile, TargetLife::Dead }));
    REQUIRE_FALSE(find.FindSingleTarget(6, hostileAlive));

    // Circles are XZ with a separate height band: 2 and 3 share an XZ point,
    // 2 sits on the 4y band edge and 3 just above it.
    const auto banded = find.FindWithinArea(2, TargetContext::Mobs, TargetOrigin::Caster, 5, hostileAlive, 4.0);
    REQUIRE(banded.size() == 1);
    REQUIRE(banded.front() == *target);
    const auto unbanded = find.FindWithinArea(2, TargetContext::Mobs, TargetOrigin::Caster, 5, hostileAlive);
    REQUIRE(unbanded.size() == 2);
    REQUIRE(Contains(unbanded, 3));
    const auto centered = find.FindWithinArea(2, TargetContext::Mobs, TargetOrigin::Target, 0.02, hostileAlive);
    REQUIRE(centered.size() == 2);
    REQUIRE(centered.front() == *target);
    REQUIRE(Contains(centered, 3));
    REQUIRE(find.FindWithinArea(2, TargetContext::Mobs, TargetOrigin::Caster, -1, hostileAlive).empty());
    REQUIRE(find.FindWithinArea(99, TargetContext::Mobs, TargetOrigin::Caster, 5, hostileAlive).empty());
    REQUIRE(find.FindWithinArea(2, TargetContext::Mobs, TargetOrigin::Caster, std::numeric_limits<double>::quiet_NaN(), hostileAlive).empty());
}

TEST_CASE("TargetFind boxes use full width and height and inclusive forward bounds", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    auto&               caster = AddMob(mobs, 1);
    caster.isHostile           = false;
    AddMob(mobs, 2, { 0, 0, 3, 0 });
    AddMob(mobs, 3, { 1, 5, 5, 0 });
    AddMob(mobs, 4, { -1, -5, 1, 0 });
    AddMob(mobs, 5, { 1.01, 0, 3, 0 });
    AddMob(mobs, 6, { 0, 5.01, 3, 0 });
    AddMob(mobs, 7, { 0, 0, 0.99, 0 });
    AddMob(mobs, 8, { 0, 0, 5.01, 0 });
    for (std::uint32_t id = 2; id <= 8; ++id)
    {
        mobs.GetOrCreate(id).bodyRadius = 0.0;
    }
    const TargetFind find(sessions, mobs, 1);
    const auto       box = find.FindWithinBoxAtPosition(caster.position, TargetContext::Mobs, 1, 5, 2, 10, hostileAlive);
    REQUIRE(box.size() == 3U);
    CHECK(Contains(box, 2));
    CHECK(Contains(box, 3));
    CHECK(Contains(box, 4));
    CHECK_FALSE(Contains(box, 5));
    CHECK_FALSE(Contains(box, 6));
    CHECK_FALSE(Contains(box, 7));
    CHECK_FALSE(Contains(box, 8));
    const auto noHeight = find.FindWithinBoxAtPosition(caster.position, TargetContext::Mobs, 1, 5, 2, 0, hostileAlive);
    CHECK(Contains(noHeight, 6));
    caster.position.rotation = std::numbers::pi / 2;
    AddMob(mobs, 9, { 3, 0, 0, 0 });
    const auto turned = find.FindWithinBoxAtPosition(caster.position, TargetContext::Mobs, 1, 5, 2, 10, hostileAlive);
    CHECK(Contains(turned, 9));
    CHECK_FALSE(Contains(turned, 2));
    const CharacterPosition snapshot{};
    CHECK(Contains(find.FindWithinBoxAtPosition(snapshot, TargetContext::Mobs, 1, 5, 2, 10, hostileAlive), 2));
}

TEST_CASE("TargetFind boxes take a body when its edge reaches the box", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile                     = false;
    AddMob(mobs, 2, { 1.25, 0, 3, 0 }).bodyRadius = 0.5;
    AddMob(mobs, 3, { 1.51, 0, 3, 0 }).bodyRadius = 0.5;
    AddMob(mobs, 4, { 0, 0, 0.6, 0 }).bodyRadius  = 0.5;
    // Past the corner diagonally: inside the box grown by 0.5 on each axis,
    // but the circle misses the corner itself.
    AddMob(mobs, 5, { 1.4, 0, 5.4, 0 }).bodyRadius = 0.5;
    const TargetFind find(sessions, mobs, 1);
    const auto       box = find.FindWithinBoxAtPosition({}, TargetContext::Mobs, 1, 5, 2, 10, hostileAlive);
    CHECK(Contains(box, 2));
    CHECK_FALSE(Contains(box, 3));
    CHECK(Contains(box, 4));
    CHECK_FALSE(Contains(box, 5));
}

TEST_CASE("TargetFind area limit retains the main target and seven nearest", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile = false;
    for (std::uint32_t id = 2; id <= 12; ++id)
    {
        AddMob(mobs, id, { 0, 0, static_cast<double>(13U - id), 0 });
    }
    const TargetFind find(sessions, mobs, 1);
    auto             targets = find.FindWithinArea(2, TargetContext::Mobs, TargetOrigin::Caster, 20, hostileAlive);
    find.LimitAreaTargets(targets, {}, 2);
    REQUIRE(targets.size() == 8U);
    CHECK(targets.front().actorId == 2U);
    for (std::size_t index = 1; index < targets.size(); ++index)
    {
        CHECK(targets[index].actorId == 13U - index);
    }
    CHECK_FALSE(Contains(targets, 3));
    CHECK_FALSE(Contains(targets, 4));
    CHECK_FALSE(Contains(targets, 5));
}

TEST_CASE("TargetFind lets Transfixion bearers resolve themselves", "[map][target_find][target-find]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime  = app.Runtime();
    auto&                          sessions = runtime.Sessions();
    REQUIRE(sessions.ApplySessionBegin({ 0x100, true }, runtime.Zones()).Succeeded());
    auto& player = *sessions.GetSession(0x100);
    auto& mob    = AddMob(runtime.Mobs(), 2);
    mob.zoneId   = player.zoneId;
    StatusEffect effect;
    effect.id = ToEffectId(223012U);
    player.statusEffects.Add(effect);
    mob.statusEffects.Add(effect);

    const TargetFilter selfAlive{ TargetRelation::Self, TargetLife::Alive };
    const TargetFind   playerFind(sessions, runtime.Mobs(), player.ActorId());
    const auto         playerHandle = playerFind.FindSingleTarget(player.ActorId(), selfAlive);
    REQUIRE(playerHandle);
    CHECK(playerFind.IsValidTarget(*playerHandle, selfAlive));
    CHECK(playerFind.FindSingleTarget(player.ActorId(), { TargetRelation::Friendly, TargetLife::Alive }));
    CHECK_FALSE(playerFind.FindSingleTarget(mob.actorId, hostileAlive));

    const TargetFind mobFind(sessions, runtime.Mobs(), mob.actorId);
    const auto       mobHandle = mobFind.FindSingleTarget(mob.actorId, selfAlive);
    REQUIRE(mobHandle);
    CHECK(mobFind.IsValidTarget(*mobHandle, selfAlive));
    CHECK_FALSE(mobFind.FindSingleTarget(player.ActorId(), hostileAlive));
}

TEST_CASE("TargetFind excludes Transfixion bearers until expiry or removal", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile = false;
    auto&        target       = AddMob(mobs, 2);
    StatusEffect effect;
    effect.id = ToEffectId(223012U);
    target.statusEffects.Add(effect);
    const TargetFind find(sessions, mobs, 1);
    CHECK_FALSE(find.FindSingleTarget(2, hostileAlive));
    CHECK(find.FindWithinAreaAtPosition({}, TargetContext::Mobs, 5, hostileAlive).empty());
    SECTION("removal restores targeting")
    {
        target.statusEffects.Remove(effect.id);
        CHECK(find.FindSingleTarget(2, hostileAlive));
    }
    SECTION("expiry restores targeting before the status is swept")
    {
        effect.appliedAt  = 1000U;
        effect.durationMs = 1000U;
        target.statusEffects.Add(effect);
        const TargetFind beforeExpiry(sessions, mobs, 1, 1999U);
        CHECK_FALSE(beforeExpiry.FindSingleTarget(2, hostileAlive));
        CHECK(beforeExpiry.FindWithinAreaAtPosition({}, TargetContext::Mobs, 5, hostileAlive).empty());
        const TargetFind atExpiry(sessions, mobs, 1, 2000U);
        CHECK(atExpiry.FindSingleTarget(2, hostileAlive));
        CHECK(Contains(atExpiry.FindWithinAreaAtPosition({}, TargetContext::Mobs, 5, hostileAlive), 2));
        CHECK(target.statusEffects.Has(effect.id));
        CHECK(TargetFind(sessions, mobs, 1).FindSingleTarget(2, hostileAlive));
    }
}

TEST_CASE("TargetFind separates passive aggression from mob allegiance", "[map][target_find][target-find]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime  = app.Runtime();
    auto&                          sessions = runtime.Sessions();
    REQUIRE(sessions.ApplySessionBegin({ 0x100, true }, runtime.Zones()).Succeeded());
    auto&         caster = *sessions.GetSession(0x100);
    AmbientMobRow enemy;
    enemy.bnpcId       = 1;
    enemy.zoneId       = caster.zoneId;
    enemy.actorClassId = 2201407;
    enemy.classPath    = "/Chara/Npc/Monster/Lemming/LemmingStandard";
    enemy.position     = caster.character->position;
    enemy.isHostile    = false;
    enemy.allegiance   = kEnemyTargetingAllegiance;
    AmbientMobRow ally = enemy;
    ally.bnpcId        = 2;
    ally.allegiance    = kPlayerTargetingAllegiance;
    const auto spawns  = BuildAmbientMobSpawns({ enemy, ally }, {}, runtime.Zones());
    REQUIRE(spawns.size() == 2);
    runtime.SetAmbientMobSpawns(spawns);
    const auto enemyId = spawns[0].spawn.actorId;
    const auto allyId  = spawns[1].spawn.actorId;
    REQUIRE(runtime.Mobs().Get(enemyId) != nullptr);
    REQUIRE(runtime.Mobs().Get(allyId) != nullptr);
    CHECK_FALSE(runtime.Mobs().Get(enemyId)->isHostile);
    CHECK(IsMobEnemyToPlayer(*runtime.Mobs().Get(enemyId)));

    const TargetFind find(sessions, runtime.Mobs(), caster.character->id);
    CHECK(find.FindSingleTarget(enemyId, hostileAlive));
    CHECK_FALSE(find.FindSingleTarget(allyId, hostileAlive));
    CHECK(find.FindSingleTarget(allyId, { TargetRelation::Friendly, TargetLife::Alive }));
    CHECK(runtime.EngagePlayer(caster.sessionId, enemyId).Succeeded());
    CHECK(runtime.EngagePlayer(caster.sessionId, allyId).error == EventRuntimeError::InvalidArgument);

    caster.attackTarget        = allyId;
    caster.isAutoAttackEnabled = true;
    const auto allyHp          = runtime.Mobs().Get(allyId)->hp;
    CHECK(runtime.TickBattleCommandsAt(caster.sessionId, 1000).Succeeded());
    CHECK_FALSE(caster.isAutoAttackEnabled);
    CHECK(runtime.Mobs().Get(allyId)->hp == allyHp);
}

TEST_CASE("TargetFind resolves ground telegraphs around queue-time snapshots", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile = false;
    AddMob(mobs, 2, { 3.000, 4.000, 0.000, 0.000 });
    AddMob(mobs, 3, { 3.000, 4.010, 0.000, 0.000 });
    AddMob(mobs, 7, { 0.000, 0.000, 5.000, 0.000 });
    AddMob(mobs, 8, { 5.000, 0.000, 0.000, 0.000 });
    const TargetFind find(sessions, mobs, 1);

    // The locked target may move after the snapshot; the circle stays where
    // the cast started.
    const CharacterPosition snapshot{ 3.000, 4.000, 0.000, 0.000 };
    const auto              pinned =
        find.FindWithinAreaAtPosition(snapshot, TargetContext::Mobs, 0.005, hostileAlive, 0.005);
    REQUIRE(pinned.size() == 1);
    REQUIRE(pinned.front().actorId == 2);

    const auto wide =
        find.FindWithinAreaAtPosition(snapshot, TargetContext::Mobs, 5, hostileAlive);
    REQUIRE(Contains(wide, 2));
    REQUIRE(Contains(wide, 3));

    // Cones snapshot the caster facing, not the live target position.
    const CharacterPosition origin{ 0.000, 0.000, 0.000, 0.000 };
    const auto              cone = find.FindWithinConeAtPosition(
        origin, 0.0, TargetContext::Mobs, { 10, std::numbers::pi / 2 }, 10, hostileAlive);
    REQUIRE(Contains(cone, 7));
    REQUIRE_FALSE(Contains(cone, 8));

    REQUIRE(find.FindWithinAreaAtPosition(snapshot, TargetContext::Mobs, -1, hostileAlive).empty());
}

TEST_CASE("TargetFind rejects handles after registry replacement", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile = false;
    AddMob(mobs, 2);
    const TargetFind find(sessions, mobs, 1);
    const auto       target = find.FindSingleTarget(2, hostileAlive);
    REQUIRE(target);

    mobs.Remove(2);
    AddMob(mobs, 2);
    REQUIRE_FALSE(find.IsValidTarget(*target, hostileAlive));
    REQUIRE(find.FindSingleTarget(2, hostileAlive));
    mobs.Remove(1);
    AddMob(mobs, 1).isHostile = false;
    REQUIRE_FALSE(find.FindSingleTarget(2, hostileAlive));
    REQUIRE_FALSE(TargetFind(sessions, mobs, 99).FindSingleTarget(2, hostileAlive));
}

TEST_CASE("TargetFind areas and cones reach a body's surface", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile                                   = false;
    AddMob(mobs, 2, { 6.000, 0.000, 0.000, 0.000 }).bodyRadius  = 1.5;
    AddMob(mobs, 3, { 6.000, 0.000, 2.000, 0.000 }).bodyRadius  = 0.0;
    AddMob(mobs, 4, { 0.000, 0.000, 11.000, 0.000 }).bodyRadius = 1.5;
    const TargetFind find(sessions, mobs, 1);

    // A 5y circle around the caster reaches the big body 6y out (surface at
    // 4.5y) but not a point body at the same distance.
    const auto area = find.FindWithinArea(2, TargetContext::Mobs, TargetOrigin::Caster, 5, hostileAlive);
    REQUIRE(Contains(area, 2));
    REQUIRE_FALSE(Contains(area, 3));

    // The cone's 10y sector reaches the full range. A 1.5y body centred at
    // 11.6y stays out; at 11y its surface reaches the arc.
    const ConeArea cone{ 10, std::numbers::pi / 2 };
    mobs.GetOrCreate(4).position.z = 11.6;
    REQUIRE_FALSE(Contains(find.FindWithinCone(2, TargetContext::Mobs, cone, 2, hostileAlive), 4));
    mobs.GetOrCreate(4).position.z = 11.0;
    REQUIRE(Contains(find.FindWithinCone(2, TargetContext::Mobs, cone, 2, hostileAlive), 4));
}

TEST_CASE("TargetFind cones use facing and sector reach and explicit height", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    auto&               caster = AddMob(mobs, 1);
    caster.isHostile           = false;
    AddMob(mobs, 2, { 0.000, 0.000, 5.000, 0.000 });
    AddMob(mobs, 3, { 0.000, 0.000, 10.600, 0.000 });
    AddMob(mobs, 4, { 0.000, 0.000, -1.000, 0.000 });
    AddMob(mobs, 5, { 6.000, 0.000, 5.000, 0.000 });
    AddMob(mobs, 6, { 0.000, 2.000, 5.000, 0.000 });
    AddMob(mobs, 7, { 0.000, 2.010, 5.000, 0.000 });
    AddMob(mobs, 8, { 0.000, 0.000, 10.400, 0.000 });
    const ConeArea   area{ 10, std::numbers::pi / 2 };
    const TargetFind find(sessions, mobs, 1);
    const auto       cone = find.FindWithinCone(2, TargetContext::Mobs, area, 2, hostileAlive);
    REQUIRE(cone.size() == 3);
    REQUIRE(cone.front().actorId == 2);
    REQUIRE(Contains(cone, 6));
    REQUIRE(Contains(cone, 8));
    REQUIRE_FALSE(Contains(cone, 3));
    REQUIRE_FALSE(Contains(cone, 4));
    REQUIRE_FALSE(Contains(cone, 5));
    REQUIRE_FALSE(Contains(cone, 7));

    caster.position.rotation = std::numbers::pi / 2;
    AddMob(mobs, 9, { 5.000, 0.000, 0.000, 0.000 });
    const auto turned = find.FindWithinCone(9, TargetContext::Mobs, area, 2, hostileAlive);
    REQUIRE(Contains(turned, 9));
    REQUIRE_FALSE(Contains(turned, 2));
    for (const ConeArea& invalid : { ConeArea{ 0, area.angle }, ConeArea{ 10, 0 }, ConeArea{ 10, std::numbers::pi }, ConeArea{ 10, area.angle, 0, -1 }, ConeArea{ 10, area.angle, 0, 11 } })
    {
        REQUIRE(find.FindWithinCone(9, TargetContext::Mobs, invalid, 2, hostileAlive).empty());
    }
    REQUIRE(find.FindWithinCone(9, TargetContext::Mobs, area, -1, hostileAlive).empty());
}

TEST_CASE("TargetFind cone bodies overlap the sector's edges, arcs and apex", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile = false;
    const auto body           = [&](const std::uint32_t id, const double x, const double z)
    {
        AddMob(mobs, id, { x, 0.000, z, 0.000 }).bodyRadius = 0.5;
    };
    // 0.45y outside the 45 degree edge, and 0.55y outside it.
    body(2, 3.854, 3.217);
    body(3, 3.925, 3.147);
    // Behind and beside the apex, 0.6y away.
    body(4, 0.000, -0.600);
    body(5, 0.600, -0.150);
    // Diagonally ahead at the full range.
    body(6, 6.000, 8.000);
    const TargetFind find(sessions, mobs, 1);
    const auto       cone = find.FindWithinConeAtPosition({}, 0.0, TargetContext::Mobs, { 10, std::numbers::pi / 2 }, 2, hostileAlive);
    REQUIRE(Contains(cone, 2));
    REQUIRE_FALSE(Contains(cone, 3));
    REQUIRE_FALSE(Contains(cone, 4));
    REQUIRE_FALSE(Contains(cone, 5));
    REQUIRE(Contains(cone, 6));
}

TEST_CASE("TargetFind cones turn by their rotation and skip the inner radius", "[map][target_find][target-find]")
{
    MapSessionContainer sessions;
    MobRegistry         mobs;
    AddMob(mobs, 1).isHostile = false;
    AddMob(mobs, 2, { 0.000, 0.000, 6.000, 0.000 });
    AddMob(mobs, 3, { 0.000, 0.000, -6.000, 0.000 });
    AddMob(mobs, 4, { 6.000, 0.000, 0.000, 0.000 });
    AddMob(mobs, 5, { -6.000, 0.000, 0.000, 0.000 });
    AddMob(mobs, 6, { 0.000, 0.000, -2.000, 0.000 });
    const TargetFind find(sessions, mobs, 1);
    const auto       hit = [&](const ConeArea& cone)
    {
        std::vector<std::uint32_t> ids;
        for (const auto& handle : find.FindWithinConeAtPosition({}, 0.0, TargetContext::Mobs, cone, 2, hostileAlive))
        {
            ids.push_back(handle.actorId);
        }
        std::sort(ids.begin(), ids.end());
        return ids;
    };
    constexpr double kQuarter = std::numbers::pi / 2;
    CHECK(hit({ 10, kQuarter }) == std::vector<std::uint32_t>{ 2 });
    CHECK(hit({ 10, kQuarter, std::numbers::pi }) == std::vector<std::uint32_t>{ 3, 6 });
    CHECK(hit({ 10, kQuarter, kQuarter }) == std::vector<std::uint32_t>{ 4 });
    CHECK(hit({ 10, kQuarter, -kQuarter }) == std::vector<std::uint32_t>{ 5 });
    CHECK(hit({ 10, kQuarter, std::numbers::pi, 3 }) == std::vector<std::uint32_t>{ 3 });
}

TEST_CASE("TargetFind reads production sessions and party context", "[map][target_find][target-find]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime  = app.Runtime();
    auto&                          sessions = runtime.Sessions();
    REQUIRE(sessions.ApplySessionBegin({ 0x100, true }, runtime.Zones()).Succeeded());
    bahamut::test::PlayerSpec peer;
    peer.sessionId = 0x101;
    peer.name      = "TargetPeer";
    app.RegisterPlayer(peer);
    REQUIRE(sessions.ApplySessionBegin({ peer.sessionId, true }, runtime.Zones()).Succeeded());
    auto& caster               = *sessions.GetSession(0x100);
    auto& other                = *sessions.GetSession(peer.sessionId);
    caster.character->position = {};
    other.character->position  = { 1.000, 0.000, 0.000, 0.000 };
    const TargetFind   find(sessions, runtime.Mobs(), caster.character->id);
    const TargetFilter friendlyAlive{ TargetRelation::Friendly, TargetLife::Alive };
    const auto         peerHandle = find.FindSingleTarget(peer.sessionId, friendlyAlive);
    REQUIRE(peerHandle);
    REQUIRE_FALSE(find.FindSingleTarget(peer.sessionId, hostileAlive));
    REQUIRE(sessions.ApplyPartySync({ peer.sessionId, 123, 0x100, { 0x100, peer.sessionId, peer.sessionId } }).Succeeded());
    const auto party = find.FindWithinArea(peer.sessionId, TargetContext::Party, TargetOrigin::Caster, 2, friendlyAlive);
    REQUIRE(party.size() == 2);
    REQUIRE(party.front() == *peerHandle);
    other.character->currentContentInstanceId = 123;
    REQUIRE_FALSE(find.FindSingleTarget(peer.sessionId, friendlyAlive));
    other.character->currentContentInstanceId = 0;
    other.character->currentPrivateArea       = "OtherArea";
    REQUIRE_FALSE(find.FindSingleTarget(peer.sessionId, friendlyAlive));
    other.character->currentPrivateArea.reset();
    other.playerState = PlayerLifeState::KO;
    REQUIRE_FALSE(find.FindSingleTarget(peer.sessionId, friendlyAlive));
    REQUIRE(find.FindSingleTarget(peer.sessionId, { TargetRelation::Friendly, TargetLife::Dead }));
    REQUIRE(sessions.ApplySessionBegin({ peer.sessionId, true }, runtime.Zones()).Succeeded());
    REQUIRE_FALSE(find.IsValidTarget(*peerHandle, friendlyAlive));
}

TEST_CASE("TargetFind confines content targets to live instances and rosters", "[map][target_find][target-find]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime  = app.Runtime();
    auto&                          sessions = runtime.Sessions();
    REQUIRE(sessions.ApplySessionBegin({ 0x100, true }, runtime.Zones()).Succeeded());
    auto& caster               = *sessions.GetSession(0x100);
    caster.character->position = {};
    MapContentAreaState area;
    area.ownerSessionId  = caster.sessionId;
    area.contentAreaId   = 7;
    area.parentZoneId    = caster.zoneId;
    area.areaName        = "TargetArea";
    area.privateAreaType = 1;
    caster.RegisterContentArea(area);
    MapContentActorState actor;
    actor.actorId     = 0x50000001;
    actor.isBattleNpc = true;
    actor.isHostile   = true;
    caster.RegisterContentActor(actor);
    area.spawnedActors.push_back(actor);
    caster.contentAreas.push_back(area);
    auto& mob               = AddMob(runtime.Mobs(), actor.actorId);
    mob.owningSessionId     = caster.sessionId;
    mob.owningContentAreaId = area.contentAreaId;
    mob.isHostile           = false;
    const TargetFind find(sessions, runtime.Mobs(), caster.character->id);
    REQUIRE_FALSE(find.FindSingleTarget(actor.actorId, hostileAlive));
    constexpr std::uint16_t heavySwing = 27190;
    const auto              command    = runtime.BattleCommands().Lookup(heavySwing);
    REQUIRE(command);
    caster.character->parameters.mainSkill      = bahamut::ClassId::Mrd;
    caster.character->parameters.mainSkillLevel = 1;
    caster.character->classLevels.mrd           = 1;
    caster.character->currentJob                = bahamut::kNoClassId;
    caster.character->hotbar.classId            = bahamut::ClassId::Mrd;
    caster.character->hotbar.entries            = { { 0, heavySwing, 0 } };
    caster.character->actorState                = bahamut::protocol::map::kSetActorStateActive;
    caster.character->parameters.tp             = command->tpCost;
    REQUIRE(runtime.CastBattleCommand(caster.sessionId, heavySwing, actor.actorId, 0).error ==
            MapCastBattleCommandError::MissingTarget);
    caster.character->currentPrivateArea       = area.areaName;
    caster.character->currentPrivateAreaType   = area.privateAreaType;
    caster.character->currentContentInstanceId = ContentInstanceIdOf(area);
    const auto contentHandle                   = find.FindSingleTarget(actor.actorId, hostileAlive);
    REQUIRE(contentHandle);
    MapContentActorState replacement;
    replacement.actorId     = actor.actorId;
    replacement.isBattleNpc = true;
    replacement.isHostile   = true;
    caster.RegisterContentActor(replacement);
    caster.contentAreas.front().spawnedActors.front() = replacement;
    REQUIRE_FALSE(find.IsValidTarget(*contentHandle, hostileAlive));
    REQUIRE(find.FindSingleTarget(actor.actorId, hostileAlive));
    REQUIRE(runtime.CastBattleCommand(caster.sessionId, heavySwing, actor.actorId, 0).Succeeded());
    caster.contentAreas.front().spawnedActors.front().isHostile = false;
    REQUIRE_FALSE(find.FindSingleTarget(actor.actorId, hostileAlive));
    caster.contentAreas.front().spawnedActors.front().isHostile = true;
    caster.contentAreas.front().isFinished                      = true;
    REQUIRE_FALSE(find.FindSingleTarget(actor.actorId, hostileAlive));
    caster.contentAreas.clear();
    REQUIRE_FALSE(find.FindSingleTarget(actor.actorId, hostileAlive));
}
