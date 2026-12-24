#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "ai/trust/trust_brain.h"
#include "ai/trust/trust_encounter.h"

#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <vector>

namespace
{

using namespace bahamut::map::trust;
using Catch::Approx;

constexpr double kPi = std::numbers::pi;

constexpr std::uint32_t kSelfId   = 1U;
constexpr std::uint32_t kLeaderId = 2U;
constexpr std::uint32_t kTankId   = 5U;
constexpr std::uint32_t kHealerId = 6U;
constexpr std::uint32_t kBossId   = 200U;
constexpr std::uint32_t kAddId    = 201U;

constexpr std::uint64_t kNow = 100000U;

constexpr std::uint8_t kPgl = 2U;
constexpr std::uint8_t kGla = 3U;
constexpr std::uint8_t kArc = 7U;
constexpr std::uint8_t kLnc = 8U;
constexpr std::uint8_t kCnj = 23U;

constexpr std::uint32_t kCure            = 27346U;
constexpr std::uint32_t kStoneskin       = 27350U;
constexpr std::uint32_t kRegen           = 27358U;
constexpr std::uint32_t kSacredPrism     = 27340U;
constexpr std::uint32_t kStatusPrism     = 223300U;
constexpr std::uint32_t kStatusStoneskin = 223133U;

Hazard Circle(double x, double z, double radius, std::uint64_t endsAt = kNow + 3000U)
{
    Hazard hazard;
    hazard.shape        = HazardShape::Circle;
    hazard.a            = { x, 0.0, z };
    hazard.radius       = radius;
    hazard.endsAtMillis = endsAt;
    return hazard;
}

MemberView MakeMember(std::uint32_t id, std::uint8_t classId, Vec3 position)
{
    MemberView member;
    member.actorId  = id;
    member.role     = RoleOfClass(classId);
    member.hp       = 1000U;
    member.hpMax    = 1000U;
    member.mp       = 1000U;
    member.mpMax    = 1000U;
    member.tp       = 1000U;
    member.position = position;
    member.isTrust  = true;
    return member;
}

ActionInfo MakeAction(std::uint32_t id, ActionKind kind, ActionTarget target, std::uint32_t castMillis = 0U)
{
    ActionInfo action;
    action.id         = id;
    action.kind       = kind;
    action.target     = target;
    action.level      = 1U;
    action.range      = 20.0F;
    action.castMillis = castMillis;
    return action;
}

// The trust (id 1) and its pugilist leader (id 2) at the origin; tests add the rest.
struct Scene
{
    View   view;
    Memory memory;

    explicit Scene(std::uint8_t classId, Vec3 selfPosition = { 0.0, 0.0, -3.0 })
    {
        view.nowMillis      = kNow;
        view.self           = MakeMember(kSelfId, classId, selfPosition);
        view.leader         = MakeMember(kLeaderId, kPgl, { 0.0, 0.0, 0.0 });
        view.leader.isTrust = false;
        view.party          = { view.self, view.leader };
    }

    Intent Think()
    {
        const CanUse canUse = [](std::uint32_t, std::uint32_t)
        {
            return true;
        };
        return bahamut::map::trust::Think(view, memory, canUse, terrain);
    }

    Intent ThinkAt(std::uint64_t nowMillis)
    {
        view.nowMillis = nowMillis;
        return Think();
    }

    MemberView& AddMember(std::uint32_t id, std::uint8_t classId, Vec3 position)
    {
        view.party.push_back(MakeMember(id, classId, position));
        return view.party.back();
    }

    MobView& AddMob(std::uint32_t id, double x, double z, std::uint32_t target)
    {
        MobView mob;
        mob.actorId       = id;
        mob.position      = { x, 0.0, z };
        mob.targetActorId = target;
        mob.hatesParty    = true;
        view.mobs.push_back(mob);
        return view.mobs.back();
    }

    // An encounter on a circle of radius 20 around the origin with a boss at (0, 10).
    void StartEncounter()
    {
        view.encounter.active      = true;
        view.encounter.arenaCenter = { 0.0, 0.0, 0.0 };
        view.encounter.arenaRadius = 20.0;
        view.encounter.bossActorId = kBossId;
    }

    Terrain terrain;
};

} // namespace

TEST_CASE("hazard clearance is signed for circles, rings, lines and cones", "[map][trust][trust-encounter]")
{
    const Hazard circle = Circle(0.0, 0.0, 5.0);
    CHECK(HazardClearance(circle, 8.0, 0.0) == Approx(3.0));
    CHECK(HazardClearance(circle, 2.0, 0.0) == Approx(-3.0));

    Hazard ring      = Circle(0.0, 0.0, 10.0);
    ring.innerRadius = 4.0;
    CHECK(HazardClearance(ring, 1.0, 0.0) == Approx(3.0));
    CHECK(HazardClearance(ring, 5.0, 0.0) == Approx(-1.0));
    CHECK(HazardClearance(ring, 12.0, 0.0) == Approx(2.0));

    Hazard line;
    line.shape  = HazardShape::Line;
    line.a      = { 0.0, 0.0, 0.0 };
    line.b      = { 0.0, 0.0, 10.0 };
    line.radius = 2.0;
    CHECK(HazardClearance(line, 5.0, 5.0) == Approx(3.0));
    CHECK(HazardClearance(line, 1.0, 5.0) == Approx(-1.0));
    CHECK(HazardClearance(line, 0.0, 13.0) == Approx(1.0)); // past the end: distance to the end point

    Hazard cone;
    cone.shape     = HazardShape::Cone;
    cone.a         = { 0.0, 0.0, 0.0 };
    cone.facing    = 0.0; // +Z
    cone.halfAngle = kPi / 4.0;
    cone.radius    = 10.0;
    CHECK(HazardClearance(cone, 0.0, 12.0) == Approx(2.0));                        // beyond the reach, on the axis
    CHECK(HazardClearance(cone, 0.0, 5.0) < 0.0);                                  // inside
    CHECK(HazardClearance(cone, 0.0, -5.0) == Approx(5.0));                        // behind the apex
    CHECK(HazardClearance(cone, 10.0, 0.0) == Approx(10.0 * std::sin(kPi / 4.0))); // beside the side edge
    cone.innerRadius = 4.0;
    CHECK(HazardClearance(cone, 0.0, 1.0) == Approx(3.0)); // short of the inner radius
    CHECK(HazardClearance(cone, 0.0, 5.0) == Approx(-1.0));

    CHECK(HazardsClearance({}, Vec3{ 0.0, 0.0, 0.0 }) > 1.0e9);
}

TEST_CASE("active hazards keep a short grace after they resolve", "[map][trust][trust-encounter]")
{
    const std::vector<Hazard> hazards{ Circle(0.0, 0.0, 3.0, kNow + 500U), Circle(9.0, 0.0, 3.0, kNow - 600U), Circle(18.0, 0.0, 3.0, kNow - 800U) };
    const auto                active = ActiveHazards(hazards, kNow);
    REQUIRE(active.size() == 2U);
    CHECK(active[1].a.x == Approx(9.0));
    CHECK(InsideHazard(active, { 0.0, 0.0, 2.0 }));
    CHECK_FALSE(InsideHazard(active, { 0.0, 0.0, 3.8 })); // inside the margin, not inside the telegraph
}

TEST_CASE("the safe point is clear, inside the arena and cheap to reach", "[map][trust][trust-encounter]")
{
    const std::vector<Hazard> hazards{ Circle(0.0, 0.0, 5.0) };
    Arena                     arena;
    arena.bounded = true;
    arena.center  = { 0.0, 0.0, 0.0 };
    arena.radius  = 20.0;
    const Vec3 position{ 1.0, 0.0, 0.0 };

    const auto point = FindSafePoint(position, position, hazards, arena, Terrain{});
    REQUIRE(point.has_value());
    CHECK(HazardsClearance(hazards, Vec3{ point->x, 0.0, point->z }) >= kHazardMargin);
    CHECK(HorizontalDistance(*point, arena.center) <= arena.radius - kArenaEdgeMargin);
    CHECK(HorizontalDistance(position, *point) < 8.0);

    SECTION("only standable points count and the snap is used")
    {
        Terrain terrain;
        terrain.standable = [](const Vec3& p) -> std::optional<Vec3>
        {
            if (p.x < 0.0)
            {
                return std::nullopt;
            }
            return Vec3{ p.x, 1.5, p.z };
        };
        const auto spot = FindSafePoint(position, position, hazards, arena, terrain);
        REQUIRE(spot.has_value());
        CHECK(spot->x >= 0.0);
        CHECK(spot->y == Approx(1.5));
    }

    SECTION("a telegraph over the whole arena leaves no point")
    {
        const std::vector<Hazard> all{ Circle(0.0, 0.0, 60.0) };
        CHECK_FALSE(FindSafePoint(position, position, all, arena, Terrain{}).has_value());
    }

    SECTION("avoid hazards leaves a clear spot alone and moves a covered one")
    {
        const Vec3 clear{ 9.0, 0.0, 0.0 };
        CHECK(AvoidHazards(clear, position, hazards, arena, Terrain{}).x == Approx(9.0));
        const Vec3 covered{ 2.0, 0.0, 0.0 };
        const Vec3 moved = AvoidHazards(covered, position, hazards, arena, Terrain{});
        CHECK(HazardsClearance(hazards, Vec3{ moved.x, 0.0, moved.z }) >= kHazardMargin);
    }
}

TEST_CASE("a cast is caught when a telegraph over the trust resolves before it finishes", "[map][trust][trust-encounter]")
{
    const Vec3                position{ 0.0, 0.0, 0.0 };
    const std::vector<Hazard> hazards{ Circle(0.0, 0.0, 3.0, kNow + 2000U) };

    CHECK(CastWouldBeCaught(hazards, position, kNow, 1500U));
    CHECK(CastWouldBeCaught(hazards, position, kNow, 1000U)); // ends 1 s after the telegraph: still caught
    CHECK_FALSE(CastWouldBeCaught(hazards, position, kNow, 900U));
    CHECK_FALSE(CastWouldBeCaught(hazards, position, kNow, 0U)); // instants are never caught
    CHECK_FALSE(CastWouldBeCaught(hazards, { 20.0, 0.0, 0.0 }, kNow, 1500U));
    CHECK_FALSE(CastWouldBeCaught({}, position, kNow, 1500U));
}

TEST_CASE("the stack forms off the centre away from the boss", "[map][trust][trust-encounter]")
{
    const Vec3 centre{ 0.0, 0.0, 0.0 };
    const Vec3 boss{ 0.0, 0.0, 10.0 };

    const Vec3 slot0 = StackSpot(centre, &boss, 0U, 0.0);
    CHECK(slot0.x == Approx(0.0));
    CHECK(slot0.z == Approx(-4.0 + 2.0));

    const Vec3 slot1 = StackSpot(centre, &boss, 1U, 0.0);
    CHECK(slot1.x == Approx(std::sin(kGoldenAngle) * 3.75));
    CHECK(slot1.z == Approx(-4.0 + std::cos(kGoldenAngle) * 3.75));

    const Vec3 central{ 0.5, 0.0, 0.5 };
    const Vec3 onCentre = StackSpot(centre, &central, 0U, 0.0);
    CHECK(onCentre.z == Approx(2.0)); // a boss at the centre leaves the stack on it
    const Vec3 noBoss = StackSpot(centre, nullptr, 0U, 0.0);
    CHECK(noBoss.z == Approx(2.0));

    const Vec3 outward = OutwardDirection(centre, &boss, { 5.0, 0.0, 5.0 });
    CHECK(outward.x == Approx(0.0));
    CHECK(outward.z == Approx(1.0));
    CHECK(OutwardDirection(centre, nullptr, { 0.0, 0.0, 0.2 }).x == Approx(1.0));
}

TEST_CASE("the main tank pulls, lures and holds the boss on its ring", "[map][trust][trust-encounter]")
{
    TankSpotInput in;
    in.center = { 0.0, 0.0, 0.0 };
    in.boss   = { 0.0, 0.0, 15.0 };
    in.self   = { 0.0, 0.0, -5.0 };
    in.ring   = 10.0;
    in.main   = true;

    SECTION("out of pull range it closes to just inside it")
    {
        const TankSpotResult r = TankSpot(in);
        CHECK(r.spot.z == Approx(15.0 - kPullRange + 1.0));
        CHECK_FALSE(r.luring);
    }

    SECTION("in pull range it stays put")
    {
        in.self = { 0.0, 0.0, 5.0 };
        CHECK(TankSpot(in).spot.z == Approx(5.0));
    }

    SECTION("holding the boss off the ring it stands past the ring so the boss walks on")
    {
        in.holding             = true;
        in.boss                = { 0.0, 0.0, 3.0 }; // inside the ring
        const TankSpotResult r = TankSpot(in);
        CHECK(r.luring);
        CHECK(r.spot.z == Approx(10.0 + kBossApproach + 0.5));
    }

    SECTION("a boss outside the ring is lured inwards")
    {
        in.holding             = true;
        in.boss                = { 0.0, 0.0, 15.0 };
        const TankSpotResult r = TankSpot(in);
        CHECK(r.luring);
        CHECK(r.spot.z == Approx(10.0 - kBossApproach - 0.5));
    }

    SECTION("on the ring the tank stands a gap outside the boss")
    {
        in.holding             = true;
        in.boss                = { 0.0, 0.0, 10.0 };
        in.luring              = true;
        const TankSpotResult r = TankSpot(in);
        CHECK_FALSE(r.luring);
        CHECK(r.spot.x == Approx(0.0));
        CHECK(r.spot.z == Approx(10.0 + kTankGap));
    }

    SECTION("a lure continues inside the tolerance band")
    {
        in.holding = true;
        in.boss    = { 0.0, 0.0, 12.0 }; // 2 off the ring: not far enough to start, not close enough to end
        in.luring  = true;
        CHECK(TankSpot(in).luring);
        in.luring = false;
        CHECK_FALSE(TankSpot(in).luring);
    }

    SECTION("the other tank stands beside the boss, angled by its slot")
    {
        in.main                = false;
        in.boss                = { 0.0, 0.0, 10.0 };
        in.slot                = 0U;
        const TankSpotResult a = TankSpot(in);
        CHECK(a.spot.x == Approx(std::sin(kOffTankAngle) * kTankGap));
        in.slot                = 1U;
        const TankSpotResult b = TankSpot(in);
        CHECK(b.spot.x == Approx(-std::sin(kOffTankAngle) * kTankGap));
    }
}

TEST_CASE("the boss gate opens after a tank holds the placed boss, or after the fallback", "[map][trust][trust-encounter]")
{
    const Vec3 centre{ 0.0, 0.0, 0.0 };
    CHECK(BossPlaced(centre, 0.0, { 0.0, 0.0, 30.0 }));
    CHECK(BossPlaced(centre, 10.0, { 0.0, 0.0, 13.0 }));
    CHECK_FALSE(BossPlaced(centre, 10.0, { 0.0, 0.0, 14.0 }));

    Memory memory;
    CHECK(UpdateBossGate(memory, kNow, 0U, false, true)); // no boss: open
    CHECK_FALSE(UpdateBossGate(memory, kNow, kBossId, true, true));
    CHECK_FALSE(UpdateBossGate(memory, kNow + 5000U, kBossId, true, true));
    CHECK(UpdateBossGate(memory, kNow + 6000U, kBossId, true, true));
    CHECK(UpdateBossGate(memory, kNow + 7000U, kBossId, false, true)); // stays open for that boss

    Memory dropped;
    CHECK_FALSE(UpdateBossGate(dropped, kNow, kBossId, true, true));
    CHECK_FALSE(UpdateBossGate(dropped, kNow + 5000U, kBossId, false, true)); // the hold resets
    CHECK_FALSE(UpdateBossGate(dropped, kNow + 9000U, kBossId, true, true));
    CHECK_FALSE(UpdateBossGate(dropped, kNow + 14000U, kBossId, true, true));
    CHECK(UpdateBossGate(dropped, kNow + 15000U, kBossId, true, true));

    Memory idle;
    CHECK_FALSE(UpdateBossGate(idle, kNow, kBossId, false, false)); // no fight: nothing runs, nothing opens
    CHECK_FALSE(UpdateBossGate(idle, kNow + 40000U, kBossId, false, false));
    CHECK_FALSE(UpdateBossGate(idle, kNow + 41000U, kBossId, false, true)); // the fallback clock starts with the fight
    CHECK_FALSE(UpdateBossGate(idle, kNow + 65000U, kBossId, false, true));
    CHECK(UpdateBossGate(idle, kNow + 66000U, kBossId, false, true));
    CHECK_FALSE(UpdateBossGate(idle, kNow + 67000U, kBossId, false, false)); // the fight ended: closed again
    CHECK(idle.openedBossId == 0U);

    Memory fallback;
    CHECK_FALSE(UpdateBossGate(fallback, kNow, kBossId, false, true));
    CHECK_FALSE(UpdateBossGate(fallback, kNow + 24000U, kBossId, false, true));
    CHECK(UpdateBossGate(fallback, kNow + 25000U, kBossId, false, true));
}

TEST_CASE("the bard sings among the melee and the retreat spot follows the trust", "[map][trust][trust-encounter]")
{
    CHECK_FALSE(MeleeSongSpot({}, 0.0).has_value());
    const auto spot = MeleeSongSpot({ { 0.0, 0.0, 0.0 }, { 4.0, 0.0, 2.0 } }, 1.0);
    REQUIRE(spot.has_value());
    CHECK(spot->x == Approx(2.0));
    CHECK(spot->z == Approx(1.0));
    CHECK(spot->y == Approx(1.0));

    const Vec3 centre{ 0.0, 0.0, 0.0 };
    const Vec3 out = RetreatSpot(centre, { 5.0, 0.0, 0.0 }, 15.0, 0U);
    CHECK(out.x == Approx(15.0));
    CHECK(out.z == Approx(0.0).margin(1e-9));
    const Vec3 bySlot = RetreatSpot(centre, centre, 15.0, 1U);
    CHECK(bySlot.x == Approx(std::sin(kGoldenAngle) * 15.0));

    const Vec3 gather = GatherSpot({ 10.0, 0.0, 10.0 }, 0U, 0.0);
    CHECK(gather.x == Approx(10.0));
    CHECK(gather.z == Approx(12.0));
}

TEST_CASE("a telegraph over the trust wins over every goal and the trust rethinks every tick", "[map][trust][trust-encounter]")
{
    Scene scene(kLnc);
    scene.view.hazards = { Circle(0.0, -3.0, 4.0) };
    scene.view.mobs.push_back(MobView{});
    scene.view.mobs.back().actorId       = 150U;
    scene.view.mobs.back().position      = { 0.0, 0.0, -2.0 };
    scene.view.mobs.back().targetActorId = kSelfId;
    scene.view.self.engaged              = true;
    scene.view.self.targetActorId        = 150U;
    scene.view.leader.engaged            = true;
    scene.view.leader.targetActorId      = 150U;

    const Intent intent = scene.Think();
    CHECK(intent.kind == IntentKind::None);
    REQUIRE(scene.memory.goal.has_value());
    CHECK(HazardsClearance(scene.view.hazards, scene.memory.goal->point) >= kHazardMargin);
    CHECK(scene.memory.goal->moveState == 2U);
    CHECK(scene.memory.nextThinkMillis == kNow);
    REQUIRE(scene.memory.dodgeDest.has_value());

    SECTION("it keeps heading for the same point on the next tick")
    {
        const Vec3 first = *scene.memory.dodgeDest;
        scene.view.self.position.z -= 0.5;
        scene.view.party.front() = scene.view.self;
        scene.Think();
        REQUIRE(scene.memory.dodgeDest.has_value());
        CHECK(scene.memory.dodgeDest->x == Approx(first.x));
        CHECK(scene.memory.dodgeDest->z == Approx(first.z));
    }

    SECTION("a new telegraph over the escape point picks another")
    {
        const Vec3 first = *scene.memory.dodgeDest;
        scene.view.hazards.push_back(Circle(first.x, first.z, 2.0));
        scene.Think();
        REQUIRE(scene.memory.dodgeDest.has_value());
        CHECK(HazardsClearance(scene.view.hazards, Vec3{ scene.memory.dodgeDest->x, 0.0, scene.memory.dodgeDest->z }) >= kHazardMargin);
    }
}

TEST_CASE("a trust clear of every telegraph carries on and thinks on its normal cadence without any", "[map][trust][trust-encounter]")
{
    Scene scene(kLnc);
    scene.view.hazards = { Circle(30.0, 30.0, 3.0) };
    scene.Think();
    CHECK_FALSE(scene.memory.dodgeDest.has_value());
    REQUIRE(scene.memory.goal.has_value());
    CHECK(scene.memory.nextThinkMillis == kNow); // a telegraph in view: every tick

    Scene quiet(kLnc);
    quiet.Think();
    CHECK(quiet.memory.nextThinkMillis == kNow + kThinkIntervalMillis);
}

TEST_CASE("a cast that a telegraph over the trust would catch is refused", "[map][trust][trust-encounter]")
{
    Scene scene(kCnj);
    scene.view.actions.push_back(MakeAction(kCure, ActionKind::Spell, ActionTarget::Friendly, 1500U));
    scene.view.leader.hp = 300U;

    SECTION("without a telegraph the heal goes out")
    {
        const Intent intent = scene.Think();
        CHECK(intent.kind == IntentKind::UseAction);
        CHECK(intent.actionId == kCure);
    }

    SECTION("a telegraph resolving before the cast ends, near the trust but not on it, stops the cast")
    {
        scene.view.hazards  = { Circle(5.9, -3.0, 5.0, kNow + 1000U) }; // 0.9 clear of the trust
        const Intent intent = scene.Think();
        CHECK(intent.kind != IntentKind::UseAction);
        CHECK_FALSE(scene.memory.dodgeDest.has_value());
    }

    SECTION("an instant ability is not stopped")
    {
        scene.view.actions.clear();
        scene.view.actions.push_back(MakeAction(kCure, ActionKind::Spell, ActionTarget::Friendly, 0U));
        scene.view.hazards = { Circle(5.9, -3.0, 5.0, kNow + 1000U) };
        CHECK(scene.Think().kind == IntentKind::UseAction);
    }

    SECTION("an avoided command is refused inside an encounter")
    {
        scene.StartEncounter();
        scene.view.encounter.avoidedCommands = { kCure };
        CHECK(scene.Think().kind != IntentKind::UseAction);
    }
}

TEST_CASE("damage dealers swarm the most hurt priority add, tanks do not switch", "[map][trust][trust-encounter]")
{
    Scene scene(kLnc);
    scene.StartEncounter();
    scene.AddMob(kBossId, 0.0, 12.0, kLeaderId);
    scene.AddMob(kAddId, 5.0, 5.0, kLeaderId);
    scene.AddMob(kAddId + 1U, 2.0, 2.0, kLeaderId);
    scene.view.mobs[1].hpPercent         = 80.0;
    scene.view.mobs[2].hpPercent         = 60.0;
    scene.view.encounter.priorityTargets = { kAddId, kAddId + 1U };

    const Intent intent = scene.Think();
    CHECK(intent.kind == IntentKind::Engage);
    CHECK(intent.targetActorId == kAddId + 1U);

    SECTION("an equal add is picked by distance to the leader, then id")
    {
        scene.memory                 = Memory{};
        scene.view.mobs[1].hpPercent = 60.0;
        CHECK(scene.Think().targetActorId == kAddId + 1U);
    }

    SECTION("a tank leaves the adds to the others")
    {
        Scene tank(kGla);
        tank.StartEncounter();
        tank.AddMob(kBossId, 0.0, 12.0, kLeaderId);
        tank.AddMob(kAddId, 15.0, 15.0, kLeaderId); // farther from the tank than the boss
        tank.view.encounter.priorityTargets = { kAddId };
        const Intent tankIntent             = tank.Think();
        CHECK(tankIntent.kind == IntentKind::Engage);
        CHECK(tankIntent.targetActorId == kBossId);

        Scene dealer(kLnc);
        dealer.StartEncounter();
        dealer.AddMob(kBossId, 0.0, 12.0, kLeaderId);
        dealer.AddMob(kAddId, 15.0, 15.0, kLeaderId);
        dealer.view.encounter.priorityTargets = { kAddId };
        CHECK(dealer.Think().targetActorId == kAddId);
    }
}

TEST_CASE("damage dealers leave the boss alone until a tank holds it", "[map][trust][trust-encounter]")
{
    Scene scene(kLnc);
    scene.StartEncounter();
    scene.view.encounter.fightOn  = true;
    scene.view.encounter.bossRing = 10.0;
    scene.AddMember(kTankId, kGla, { 0.0, 0.0, 6.0 });
    scene.AddMob(kBossId, 0.0, 10.0, kTankId);
    scene.view.leader.engaged       = true;
    scene.view.leader.targetActorId = kBossId;

    CHECK(scene.Think().kind != IntentKind::Engage);
    CHECK(scene.ThinkAt(kNow + 3000U).kind != IntentKind::Engage);
    CHECK(scene.ThinkAt(kNow + 5900U).kind != IntentKind::Engage);

    const Intent opened = scene.ThinkAt(kNow + 6000U);
    CHECK(opened.kind == IntentKind::Engage);
    CHECK(opened.targetActorId == kBossId);
    CHECK(scene.memory.openedBossId == kBossId);

    SECTION("a boss held off the ring does not count; the fallback opens it")
    {
        Scene late(kLnc);
        late.StartEncounter();
        late.view.encounter.fightOn  = true;
        late.view.encounter.bossRing = 10.0;
        late.AddMember(kTankId, kGla, { 0.0, 0.0, 6.0 });
        late.AddMob(kBossId, 0.0, 2.0, kTankId); // 8 off the ring
        late.view.leader.engaged       = true;
        late.view.leader.targetActorId = kBossId;
        CHECK(late.Think().kind != IntentKind::Engage);
        CHECK(late.ThinkAt(kNow + 24000U).kind != IntentKind::Engage);
        CHECK(late.ThinkAt(kNow + 25000U).kind == IntentKind::Engage);
    }

    SECTION("outside an encounter nothing is gated")
    {
        Scene plain(kLnc);
        plain.AddMob(kBossId, 0.0, 10.0, kLeaderId);
        plain.view.leader.engaged       = true;
        plain.view.leader.targetActorId = kBossId;
        CHECK(plain.Think().kind == IntentKind::Engage);
    }
}

TEST_CASE("with the fight on and nothing to hit the stack holds instead of following", "[map][trust][trust-encounter]")
{
    SECTION("a healer goes to its stack spot")
    {
        Scene scene(kCnj, { 12.0, 0.0, 5.0 });
        scene.StartEncounter();
        scene.view.encounter.fightOn = true;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        const Vec3 spot = StackSpot({ 0.0, 0.0, 0.0 }, nullptr, 0U, 0.0);
        CHECK(scene.memory.goal->point.x == Approx(spot.x));
        CHECK(scene.memory.goal->point.z == Approx(spot.z));
        CHECK(scene.memory.goal->moveState == 2U);
    }

    SECTION("a tank stays where it is")
    {
        Scene scene(kGla, { 12.0, 0.0, 5.0 });
        scene.StartEncounter();
        scene.view.encounter.fightOn = true;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.x == Approx(12.0));
        CHECK(scene.memory.goal->point.z == Approx(5.0));
    }

    SECTION("without the fight the trust follows as usual")
    {
        Scene scene(kCnj, { 12.0, 0.0, 5.0 });
        scene.StartEncounter();
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->faceActorId == kLeaderId);
    }

    SECTION("the stack spot steps around a telegraph")
    {
        Scene scene(kCnj, { 12.0, 0.0, 5.0 });
        scene.StartEncounter();
        scene.view.encounter.fightOn = true;
        const Vec3 spot              = StackSpot({ 0.0, 0.0, 0.0 }, nullptr, 0U, 0.0);
        scene.view.hazards           = { Circle(spot.x, spot.z, 3.0) };
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(HazardsClearance(scene.view.hazards, scene.memory.goal->point) >= kHazardMargin);
    }
}

TEST_CASE("in combat the stack walks to its spot and tanks to theirs", "[map][trust][trust-encounter]")
{
    SECTION("an archer holds its stack spot while the boss is in reach from it")
    {
        Scene scene(kArc, { 6.0, 0.0, -3.0 });
        scene.StartEncounter();
        scene.AddMob(kBossId, 0.0, 10.0, kLeaderId);
        scene.memory.openedBossId       = kBossId;
        scene.view.encounter.fightOn    = true;
        scene.view.self.engaged         = true;
        scene.view.self.targetActorId   = kBossId;
        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kBossId;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.x == Approx(0.0));
        CHECK(scene.memory.goal->point.z == Approx(-2.0));
        CHECK(scene.memory.goal->faceActorId == kBossId);
    }

    SECTION("a target out of reach from the spot falls back to the normal chase")
    {
        Scene scene(kArc, { 6.0, 0.0, -3.0 });
        scene.StartEncounter();
        scene.AddMob(kBossId, 0.0, 18.0, kLeaderId); // 20 from the spot
        scene.memory.openedBossId       = kBossId;
        scene.view.encounter.fightOn    = true;
        scene.view.self.engaged         = true;
        scene.view.self.targetActorId   = kBossId;
        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kBossId;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(18.0)); // the archer's own approach
    }

    SECTION("the main tank without the boss closes to the pull range")
    {
        Scene scene(kGla, { 0.0, 0.0, -3.0 });
        scene.StartEncounter();
        scene.view.encounter.bossRing = 10.0;
        scene.AddMob(kBossId, 0.0, 18.0, kLeaderId);
        scene.view.self.engaged         = true;
        scene.view.self.targetActorId   = kBossId;
        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kBossId;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(18.0 - kPullRange + 1.0));
        CHECK(scene.memory.luring == false);
    }

    SECTION("melee keep their own chase")
    {
        Scene scene(kLnc, { 0.0, 0.0, -3.0 });
        scene.StartEncounter();
        scene.AddMob(kBossId, 0.0, 10.0, kLeaderId);
        scene.memory.openedBossId       = kBossId;
        scene.view.encounter.fightOn    = true;
        scene.view.self.engaged         = true;
        scene.view.self.targetActorId   = kBossId;
        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kBossId;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(HorizontalDistance(scene.memory.goal->point, { 0.0, 0.0, 10.0 }) < 4.0);
    }
}

TEST_CASE("a gather shields the stack around the healer", "[map][trust][trust-encounter]")
{
    SECTION("the healer stands still and casts Sacred Prism first")
    {
        Scene scene(kCnj, { 8.0, 0.0, 8.0 });
        scene.StartEncounter();
        scene.view.leader.position     = { 6.0, 0.0, 8.0 };
        scene.view.encounter.gathering = true;
        scene.view.actions.push_back(MakeAction(kSacredPrism, ActionKind::Ability, ActionTarget::Self));
        scene.view.actions.back().statusId = kStatusPrism;
        scene.view.actions.push_back(MakeAction(kStoneskin, ActionKind::Spell, ActionTarget::Friendly, 1000U));
        const Intent intent = scene.Think();
        CHECK(intent.kind == IntentKind::UseAction);
        CHECK(intent.actionId == kSacredPrism);
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.x == Approx(8.0));

        scene.view.self.statuses = { kStatusPrism };
        scene.view.party.front() = scene.view.self;
        const Intent second      = scene.ThinkAt(kNow + 500U);
        CHECK(second.kind == IntentKind::UseAction);
        CHECK(second.actionId == kStoneskin);
        CHECK(second.targetActorId == kSelfId);

        scene.view.self.statuses = { kStatusPrism, kStatusStoneskin };
        scene.view.party.front() = scene.view.self;
        scene.view.actions.push_back(MakeAction(kRegen, ActionKind::Spell, ActionTarget::Friendly, 1000U));
        scene.view.leader.statuses = { kStatusStoneskin };
        const Intent third         = scene.ThinkAt(kNow + 1000U);
        CHECK(third.kind == IntentKind::UseAction);
        CHECK(third.actionId == kRegen);
    }

    SECTION("everyone else runs to a ring around the healer")
    {
        Scene scene(kLnc, { -8.0, 0.0, -8.0 });
        scene.StartEncounter();
        scene.view.encounter.gathering = true;
        scene.view.summonRank          = 1U;
        scene.AddMember(kHealerId, kCnj, { 10.0, 0.0, 10.0 });
        const Intent intent = scene.Think();
        CHECK(intent.kind == IntentKind::None);
        REQUIRE(scene.memory.goal.has_value());
        const Vec3 spot = GatherSpot({ 10.0, 0.0, 10.0 }, 1U, 0.0);
        CHECK(scene.memory.goal->point.x == Approx(spot.x));
        CHECK(scene.memory.goal->point.z == Approx(spot.z));
        CHECK(scene.memory.goal->moveState == 2U);
    }

    SECTION("a fighting trust sheathes first")
    {
        Scene scene(kLnc, { -8.0, 0.0, -8.0 });
        scene.StartEncounter();
        scene.view.encounter.gathering = true;
        scene.AddMember(kHealerId, kCnj, { 10.0, 0.0, 10.0 });
        scene.view.self.engaged = true;
        CHECK(scene.Think().kind == IntentKind::Disengage);
    }

    SECTION("without a healer trust the gather is ignored")
    {
        Scene scene(kLnc, { -8.0, 0.0, -8.0 });
        scene.StartEncounter();
        scene.view.encounter.gathering = true;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->faceActorId == kLeaderId);
    }
}

TEST_CASE("a trust outside any encounter or telegraph behaves as before", "[map][trust][trust-encounter]")
{
    Scene scene(kLnc);
    scene.AddMob(kBossId, 0.0, 10.0, kLeaderId);
    scene.view.leader.engaged       = true;
    scene.view.leader.targetActorId = kBossId;
    const Intent intent             = scene.Think();
    CHECK(intent.kind == IntentKind::Engage);
    CHECK(intent.targetActorId == kBossId);
    CHECK(scene.memory.nextThinkMillis == kNow + kThinkIntervalMillis);
    CHECK_FALSE(scene.memory.dodgeDest.has_value());
}

TEST_CASE("a hazard with a height band ignores a trust above or below it", "[map][trust][trust-encounter]")
{
    Hazard banded     = Circle(0.0, 0.0, 5.0);
    banded.heightBand = 4.0;
    const std::vector<Hazard> hazards{ banded };

    CHECK(InsideHazard(hazards, { 0.0, 1.5, 0.0 }));
    CHECK_FALSE(InsideHazard(hazards, { 0.0, 3.0, 0.0 }));
    CHECK_FALSE(InsideHazard(hazards, { 0.0, -3.0, 0.0 }));
    CHECK(HazardsClearance(hazards, Vec3{ 0.0, 9.0, 0.0 }) > 1.0e9);
    CHECK_FALSE(CastWouldBeCaught(hazards, { 0.0, 9.0, 0.0 }, kNow, 1500U));
    CHECK(CastWouldBeCaught(hazards, { 0.0, 0.0, 0.0 }, kNow, 3000U)); // the circle resolves at kNow + 3000

    banded.heightBand = 0.0; // every height
    CHECK(InsideHazard({ banded }, { 0.0, 50.0, 0.0 }));
}

TEST_CASE("a safe point must be reachable in a straight line", "[map][trust][trust-encounter]")
{
    const std::vector<Hazard> hazards{ Circle(0.0, 0.0, 5.0) };
    const Vec3                position{ 1.0, 0.0, 0.0 };

    Terrain walled;
    walled.clearanceTowards = [](const Vec3& from, const Vec3& to)
    {
        return to.x < 0.0 ? 0.0 : HorizontalDistance(from, to); // a wall west of the origin
    };
    const auto point = FindSafePoint(position, position, hazards, Arena{}, walled);
    REQUIRE(point.has_value());
    CHECK(point->x >= 0.0);

    Terrain island;
    island.clearanceTowards = [](const Vec3&, const Vec3&)
    {
        return 0.0;
    };
    CHECK_FALSE(FindSafePoint(position, position, hazards, Arena{}, island).has_value());
}

TEST_CASE("a dodge that makes no progress drops its destination", "[map][trust][trust-encounter]")
{
    Scene scene(kLnc);
    scene.view.hazards = { Circle(0.0, -3.0, 4.0, kNow + 20000U) };
    scene.Think();
    REQUIRE(scene.memory.dodgeDest.has_value());
    const Vec3 first = *scene.memory.dodgeDest;

    scene.ThinkAt(kNow + 1000U);
    REQUIRE(scene.memory.dodgeDest.has_value());
    CHECK(scene.memory.dodgeDest->x == Approx(first.x));

    scene.ThinkAt(kNow + 2000U); // two seconds without getting any closer
    CHECK_FALSE(scene.memory.dodgeDest.has_value());
}

TEST_CASE("a normal goal inside a telegraph becomes a hold", "[map][trust][trust-encounter]")
{
    Scene scene(kLnc, { -8.0, 0.0, -8.0 });
    scene.StartEncounter();
    scene.view.encounter.gathering = true;
    scene.AddMember(kHealerId, kCnj, { 10.0, 0.0, 10.0 });
    const Vec3 spot    = GatherSpot({ 10.0, 0.0, 10.0 }, 0U, 0.0);
    scene.view.hazards = { Circle(spot.x, spot.z, 2.0, kNow + 20000U) };
    scene.Think();
    REQUIRE(scene.memory.goal.has_value());
    CHECK(scene.memory.goal->point.x == Approx(-8.0));
    CHECK(scene.memory.goal->point.z == Approx(-8.0));
}

TEST_CASE("the gather healer waits for the stack and shields whoever lacks Stoneskin", "[map][trust][trust-encounter]")
{
    Scene scene(kCnj, { 8.0, 0.0, 8.0 });
    scene.StartEncounter();
    scene.view.encounter.gathering = true;
    scene.view.actions.push_back(MakeAction(kStoneskin, ActionKind::Spell, ActionTarget::Friendly, 1000U));

    SECTION("members out of reach hold the shield until the wait runs out")
    {
        CHECK(scene.Think().kind == IntentKind::None); // the leader is 11 away
        CHECK(scene.ThinkAt(kNow + 3900U).kind == IntentKind::None);
        const Intent late = scene.ThinkAt(kNow + 4000U);
        CHECK(late.kind == IntentKind::UseAction);
        CHECK(late.targetActorId == kSelfId);
    }

    SECTION("a known window end shortens the wait")
    {
        scene.view.encounter.gatherEndsAtMillis = kNow + 10000U;
        CHECK(scene.ThinkAt(kNow + 6900U).kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + 7000U).kind == IntentKind::UseAction);
    }

    SECTION("a member without the shield gets it though the healer has its own")
    {
        scene.view.leader.position = { 6.0, 0.0, 8.0 };
        scene.view.self.statuses   = { kStatusStoneskin };
        scene.view.party.front()   = scene.view.self;
        const Intent intent        = scene.Think();
        CHECK(intent.kind == IntentKind::UseAction);
        CHECK(intent.actionId == kStoneskin);
        CHECK(intent.targetActorId == kLeaderId);
    }
}

TEST_CASE("a tank pulls the encounter boss when nothing else is fighting", "[map][trust][trust-encounter]")
{
    Scene scene(kGla);
    scene.StartEncounter();
    scene.AddMob(kBossId, 0.0, 15.0, 0U);
    const Intent intent = scene.Think();
    CHECK(intent.kind == IntentKind::Engage);
    CHECK(intent.targetActorId == kBossId);

    Scene dealer(kLnc);
    dealer.StartEncounter();
    dealer.AddMob(kBossId, 0.0, 15.0, 0U);
    CHECK(dealer.Think().kind != IntentKind::Engage);
}
