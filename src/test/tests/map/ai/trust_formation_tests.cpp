#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "ai/trust/trust_formation.h"
#include "navigation/navmesh_provider.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <vector>

namespace
{

using namespace bahamut::map::trust;
using bahamut::map::CharacterPosition;
using Catch::Approx;

constexpr double kPi = std::numbers::pi;

// Walls at fixed x on both sides of the leader's column; open along z.
Terrain Corridor(double left, double right)
{
    Terrain terrain;
    terrain.clearanceTowards = [left, right](const Vec3& from, const Vec3& to)
    {
        const double dx    = to.x - from.x;
        const double dz    = to.z - from.z;
        const double total = std::hypot(dx, dz);
        if (total < 1e-9 || from.x < left || from.x > right)
        {
            return total;
        }
        double reach = total;
        if (dx > 1e-9)
        {
            reach = std::min(reach, (right - from.x) / dx * total);
        }
        else if (dx < -1e-9)
        {
            reach = std::min(reach, (left - from.x) / dx * total);
        }
        return std::max(0.0, reach);
    };
    return terrain;
}

RosterTrust Trust(std::uint32_t id, Role role)
{
    return RosterTrust{ id, role };
}

// A formation stepped at the runtime's 333 ms tick.
struct Rig
{
    Formation                formation;
    std::uint64_t            now = 0U;
    std::vector<RosterTrust> roster;
    bool                     hasNavmesh = false;
    Terrain                  terrain;
    LeaderSample             leader;

    void Tick(std::uint64_t millis = 333U)
    {
        formation.Update(now, leader, roster, hasNavmesh, terrain);
        now += millis;
    }

    void Step(double dx, double dz)
    {
        leader.position.x += dx;
        leader.position.z += dz;
        Tick();
    }
};

class ShortSightProvider final : public bahamut::map::NavmeshProvider
{
public:
    [[nodiscard]] double Clearance(const CharacterPosition&, double, double, double maxDist) const override
    {
        return std::min(maxDist, 3.0);
    }

    [[nodiscard]] std::vector<CharacterPosition> GetPath(
        const CharacterPosition&, const CharacterPosition&, double, std::size_t) const override
    {
        return {};
    }

    [[nodiscard]] std::optional<CharacterPosition> SnapToGround(const CharacterPosition&) const override
    {
        return std::nullopt;
    }
};

} // namespace

TEST_CASE("Clearance towards a point is capped at its distance", "[map][trust][trust-formation]")
{
    const ShortSightProvider short_;
    CHECK(short_.ClearanceTowards({ 0.0, 0.0, 0.0, 0.0 }, { 0.0, 0.0, 10.0, 0.0 }) == Approx(3.0));
    CHECK(short_.ClearanceTowards({ 0.0, 0.0, 0.0, 0.0 }, { 0.0, 0.0, 2.0, 0.0 }) == Approx(2.0));
    CHECK(short_.ClearanceTowards({ 1.0, 0.0, 1.0, 0.0 }, { 1.0, 0.0, 1.0, 0.0 }) == Approx(0.0));

    const bahamut::map::StraightLineNavmesh open;
    CHECK(open.ClearanceTowards({ 0.0, 0.0, 0.0, 0.0 }, { 3.0, 0.0, 4.0, 0.0 }) == Approx(5.0));
}

TEST_CASE("Leader motion is measured from positions", "[map][trust][trust-formation]")
{
    SECTION("a running leader moves and does not walk")
    {
        Rig rig;
        for (int i = 0; i < 4; ++i)
        {
            rig.Step(2.0, 0.0);
        }
        const std::uint64_t last = rig.now - 333U;
        CHECK(rig.formation.LeaderMoving(last));
        CHECK_FALSE(rig.formation.LeaderWalking(last));
        CHECK(rig.formation.LeaderSpeed() == Approx(2.0 / 0.333).epsilon(0.01));
    }

    SECTION("a slow leader walks")
    {
        Rig rig;
        for (int i = 0; i < 4; ++i)
        {
            rig.Step(0.8, 0.0);
        }
        const std::uint64_t last = rig.now - 333U;
        CHECK(rig.formation.LeaderWalking(last));
    }

    SECTION("moving ends 0.8 s after the last position change")
    {
        Rig rig;
        rig.Step(2.0, 0.0);
        rig.Step(2.0, 0.0);
        const std::uint64_t moved = rig.now - 333U;
        CHECK(rig.formation.LeaderMoving(moved + 799U));
        CHECK_FALSE(rig.formation.LeaderMoving(moved + 800U));
    }

    SECTION("a leader that never moved is not moving")
    {
        Rig rig;
        rig.Tick();
        rig.Tick();
        CHECK_FALSE(rig.formation.LeaderMoving(rig.now));
    }
}

TEST_CASE("The trail keeps 80 breadcrumbs and restarts after a stop", "[map][trust][trust-formation]")
{
    Rig rig;
    for (int i = 0; i < 100; ++i)
    {
        rig.Step(2.0, 0.0);
    }
    CHECK(rig.formation.TrailSize() == 80U);

    SECTION("a jump over 8 yalms starts a fresh column")
    {
        rig.Step(20.0, 0.0);
        CHECK(rig.formation.TrailSize() == 1U);
    }

    SECTION("a walk after a real stop starts from where the leader stood")
    {
        for (int i = 0; i < 12; ++i)
        {
            rig.Tick();
        }
        CHECK(rig.formation.TrailSize() == 80U);
        rig.Step(2.0, 0.0);
        CHECK(rig.formation.TrailSize() == 2U);
    }

    SECTION("a short pause keeps the trail")
    {
        rig.Tick();
        rig.Tick();
        rig.Step(2.0, 0.0);
        CHECK(rig.formation.TrailSize() == 80U);
    }

    SECTION("points behind the leader follow the footsteps")
    {
        double     hx    = 0.0;
        double     hz    = 0.0;
        const Vec3 point = rig.formation.At(4.0, hx, hz);
        CHECK(point.x == Approx(rig.leader.position.x - 4.0).margin(1e-6));
        CHECK(hx == Approx(1.0).margin(1e-6));
        CHECK(hz == Approx(0.0).margin(1e-6));
    }
}

TEST_CASE("Ranks follow role order, then summon order", "[map][trust][trust-formation]")
{
    Rig rig;
    rig.roster = { Trust(10U, Role::Healer), Trust(11U, Role::Melee), Trust(12U, Role::Tank), Trust(13U, Role::Caster), Trust(14U, Role::Ranged), Trust(15U, Role::Melee) };
    rig.Tick();

    CHECK(rig.formation.RankOf(12U) == 0U);
    CHECK(rig.formation.RankOf(11U) == 1U);
    CHECK(rig.formation.RankOf(15U) == 2U);
    CHECK(rig.formation.RankOf(14U) == 3U);
    CHECK(rig.formation.RankOf(13U) == 4U);
    CHECK(rig.formation.RankOf(10U) == 5U);
    CHECK(rig.formation.RankOf(99U) == 6U);
    CHECK(rig.formation.Count() == 6U);

    // The first two front-line trusts take the flank idle slots, the rest the slots behind.
    CHECK(rig.formation.IdleSlotOf(12U) == 0);
    CHECK(rig.formation.IdleSlotOf(11U) == 1);
    CHECK(rig.formation.IdleSlotOf(15U) == 2);
    CHECK(rig.formation.IdleSlotOf(14U) == 3);
    CHECK(rig.formation.IdleSlotOf(13U) == 4);
    CHECK(rig.formation.IdleSlotOf(10U) == 5);
}

TEST_CASE("Width decides the formation mode", "[map][trust][trust-formation]")
{
    SECTION("no navmesh fans out over a width of 8")
    {
        Rig rig;
        rig.Tick();
        CHECK(rig.formation.Mode() == FormationMode::Fan);
        CHECK(rig.formation.Width() == Approx(8.0));
    }

    SECTION("widening needs two samples in a row, narrowing is immediate")
    {
        Rig rig;
        rig.hasNavmesh = true;
        rig.terrain    = Corridor(-5.0, 5.0);
        rig.Tick(); // t 0: first sample
        CHECK(rig.formation.Mode() == FormationMode::TwoWide);
        rig.Tick(); // t 333: no sample
        rig.Tick(); // t 666: second sample
        CHECK(rig.formation.Mode() == FormationMode::Fan);

        rig.terrain = Corridor(-0.8, 0.8);
        for (int i = 0; i < 8; ++i)
        {
            rig.Tick();
        }
        CHECK(rig.formation.Mode() == FormationMode::SingleFile);
        CHECK(rig.formation.Width() == Approx(1.6));
        // The layout blend narrows at 1.5 per second.
        CHECK(rig.formation.Spread() == Approx(0.0).margin(1e-9));
    }

    SECTION("a corridor of 3 yalms is two wide")
    {
        Rig rig;
        rig.hasNavmesh = true;
        rig.terrain    = Corridor(-0.8, 0.8);
        for (int i = 0; i < 4; ++i)
        {
            rig.Tick();
        }
        REQUIRE(rig.formation.Mode() == FormationMode::SingleFile);
        rig.terrain = Corridor(-1.5, 1.5);
        for (int i = 0; i < 4; ++i)
        {
            rig.Tick();
        }
        CHECK(rig.formation.Mode() == FormationMode::TwoWide);
    }

    SECTION("a fan only collapses below 3.6")
    {
        Rig rig;
        rig.hasNavmesh = true;
        rig.terrain    = Corridor(-5.0, 5.0);
        for (int i = 0; i < 4; ++i)
        {
            rig.Tick();
        }
        REQUIRE(rig.formation.Mode() == FormationMode::Fan);
        rig.terrain = Corridor(-2.0, 2.0); // width 4.0: between 3.6 and 4.6
        for (int i = 0; i < 6; ++i)
        {
            rig.Tick();
        }
        CHECK(rig.formation.Mode() == FormationMode::Fan);
        rig.terrain = Corridor(-1.7, 1.7); // width 3.4
        for (int i = 0; i < 6; ++i)
        {
            rig.Tick();
        }
        CHECK(rig.formation.Mode() == FormationMode::TwoWide);
    }
}

TEST_CASE("Moving layouts", "[map][trust][trust-formation]")
{
    SECTION("single file in a narrow corridor trails the footsteps")
    {
        Rig rig;
        rig.hasNavmesh = true;
        rig.terrain    = Corridor(-0.8, 0.8);
        rig.roster     = { Trust(1U, Role::Melee), Trust(2U, Role::Melee), Trust(3U, Role::Melee) };
        for (int i = 0; i < 6; ++i)
        {
            rig.Tick();
        }
        REQUIRE(rig.formation.Spread() == Approx(0.0).margin(1e-9));
        double     radius = 0.0;
        const Vec3 slot   = rig.formation.MovingSlot(2U, rig.terrain, radius);
        CHECK(slot.x == Approx(0.0).margin(1e-6));
        CHECK(slot.z == Approx(-(2.3 + 2.0 * 1.2)).margin(1e-6));
        CHECK(radius == Approx(2.3 + 2.0 * 1.2));
    }

    SECTION("open ground fans out with per-rank jitter")
    {
        Rig rig;
        rig.roster = { Trust(1U, Role::Tank), Trust(2U, Role::Melee), Trust(3U, Role::Ranged), Trust(4U, Role::Healer) };
        rig.Tick();
        rig.Tick();
        rig.Tick();
        REQUIRE(rig.formation.Spread() == Approx(1.0));
        double back    = 0.0;
        double lateral = 0.0;
        rig.formation.Layout(3U, back, lateral);
        CHECK(back == Approx(3.6 - 0.3));
        CHECK(lateral == Approx(-2.6 + 0.35));
        rig.formation.Layout(0U, back, lateral);
        CHECK(back == Approx(2.0 - 0.15));
        CHECK(lateral == Approx(-1.4 + 0.175));
    }

    SECTION("a wall beside a place pulls it in and tucks it back")
    {
        Rig rig;
        rig.hasNavmesh = true;
        rig.roster     = { Trust(1U, Role::Melee), Trust(2U, Role::Melee) };
        rig.Tick(); // open ground: stays two wide after one widening vote
        REQUIRE(rig.formation.Mode() == FormationMode::TwoWide);
        REQUIRE(rig.formation.Spread() == Approx(0.5));

        double     radius = 0.0;
        const Vec3 open   = rig.formation.MovingSlot(1U, Terrain{}, radius);
        CHECK(open.x == Approx(0.55).margin(1e-6));
        CHECK(open.z == Approx(-2.6).margin(1e-6));

        const Vec3 squeezed = rig.formation.MovingSlot(1U, Corridor(-100.0, 0.7), radius);
        CHECK(squeezed.x == Approx(0.2).margin(1e-6));
        CHECK(squeezed.z == Approx(-(2.6 + (0.55 - 0.2) * 0.9)).margin(1e-6));
    }
}

TEST_CASE("Following", "[map][trust][trust-formation]")
{
    SECTION("a back rank sets off a beat after the rank ahead")
    {
        Rig rig;
        rig.leader.rotation = kPi / 2.0;
        rig.roster          = { Trust(1U, Role::Melee), Trust(2U, Role::Melee), Trust(3U, Role::Melee) };
        const FollowTrust trust{ 3U, { -20.0, 0.0, 0.0 }, kPi / 2.0, false };

        rig.Tick();
        rig.Step(2.0, 0.0); // moving since t 333
        rig.formation.Follow(rig.now - 333U, trust, {}, rig.terrain);
        {
            const auto goal = rig.formation.GoalOf(3U);
            REQUIRE(goal.has_value());
            CHECK(goal->point.x == Approx(-20.0));
            CHECK(goal->stopRing == Approx(0.5));
        }

        rig.Step(2.0, 0.0);
        rig.formation.Follow(rig.now - 333U, trust, {}, rig.terrain);
        const auto goal = rig.formation.GoalOf(3U);
        REQUIRE(goal.has_value());
        CHECK(goal->stopRing == Approx(0.3));
        CHECK(goal->moveState == 2U);
        CHECK(goal->point.x < rig.leader.position.x);
    }

    SECTION("a walking leader is matched at a walk, unless the trust is far behind")
    {
        Rig rig;
        rig.leader.rotation = kPi / 2.0;
        rig.roster          = { Trust(1U, Role::Melee) };
        rig.Tick();
        for (int i = 0; i < 4; ++i)
        {
            rig.Step(0.8, 0.0);
        }
        const std::uint64_t now = rig.now - 333U;

        rig.formation.Follow(now, FollowTrust{ 1U, { rig.leader.position.x - 3.0, 0.0, 0.0 }, 0.0, false }, {}, rig.terrain);
        const auto nearGoal = rig.formation.GoalOf(1U);
        REQUIRE(nearGoal.has_value());
        CHECK(nearGoal->stopRing == Approx(0.3));
        CHECK(nearGoal->moveState == 1U);

        rig.formation.Follow(now, FollowTrust{ 1U, { rig.leader.position.x - 12.0, 0.0, 0.0 }, 0.0, false }, {}, rig.terrain);
        const auto farGoal = rig.formation.GoalOf(1U);
        REQUIRE(farGoal.has_value());
        CHECK(farGoal->moveState == 2U);
    }

    SECTION("a trust past the warp distance gets no goal")
    {
        Rig rig;
        rig.roster = { Trust(1U, Role::Melee) };
        rig.Tick();
        rig.formation.Follow(rig.now, FollowTrust{ 1U, { 50.0, 0.0, 0.0 }, 0.0, false }, {}, rig.terrain);
        CHECK_FALSE(rig.formation.GoalOf(1U).has_value());
    }

    SECTION("a leader that walks into the trust stops it instead of circling")
    {
        Rig rig;
        rig.leader.rotation = kPi / 2.0;
        rig.roster          = { Trust(1U, Role::Melee) };
        rig.Tick();
        for (int i = 0; i < 4; ++i)
        {
            rig.Step(2.0, 0.0);
        }
        const std::uint64_t now = rig.now - 333U;
        rig.formation.Follow(now, FollowTrust{ 1U, { rig.leader.position.x - 8.0, 0.0, 0.0 }, 0.0, false }, {}, rig.terrain);
        REQUIRE(rig.formation.GoalOf(1U).has_value());
        REQUIRE(rig.formation.GoalOf(1U)->stopRing == Approx(0.3));

        const Vec3 close{ rig.leader.position.x - 1.0, 0.0, 0.0 };
        rig.formation.Follow(now, FollowTrust{ 1U, close, 0.0, false }, {}, rig.terrain);
        const auto goal = rig.formation.GoalOf(1U);
        REQUIRE(goal.has_value());
        CHECK(goal->point.x == Approx(close.x));
        CHECK(goal->stopRing == Approx(0.5));
    }

    SECTION("a trust back from a fight runs straight to its place")
    {
        Rig rig;
        rig.leader.rotation = kPi / 2.0;
        rig.roster          = { Trust(1U, Role::Tank) };
        rig.Tick();
        rig.Step(2.0, 0.0);
        rig.formation.Follow(rig.now - 333U, FollowTrust{ 1U, { -20.0, 0.0, 0.0 }, 0.0, true }, {}, rig.terrain);
        const auto goal = rig.formation.GoalOf(1U);
        REQUIRE(goal.has_value());
        CHECK(goal->stopRing == Approx(0.3));
        CHECK(goal->moveState == 2U);
    }
}

TEST_CASE("Idle arcs and spacing", "[map][trust][trust-formation]")
{
    SECTION("a still leader's front-line trust takes its flank arc and faces about the leader's way")
    {
        Rig rig;
        rig.leader.position = { 5.0, 0.0, -5.0 };
        rig.leader.rotation = 0.5;
        rig.roster          = { Trust(1U, Role::Tank) };
        rig.Tick();
        rig.Tick(); // open ground: the arcs need a spread of 0.75
        REQUIRE(rig.formation.Spread() >= 0.75);

        rig.formation.Follow(rig.now, FollowTrust{ 1U, { 0.0, 0.0, -20.0 }, 0.0, false }, {}, rig.terrain);
        const auto goal = rig.formation.GoalOf(1U);
        REQUIRE(goal.has_value());
        const double dx     = goal->point.x - 5.0;
        const double dz     = goal->point.z + 5.0;
        const double radius = std::hypot(dx, dz);
        CHECK(radius >= 2.3 - 0.25 - 1e-6);
        CHECK(radius <= 2.3 + 0.25 + 1e-6);
        const double bearing = std::atan2(dx, dz);
        CHECK(std::abs(std::remainder(bearing - (0.5 + 1.83), 2.0 * kPi)) <= 0.14 + 1e-6);
        CHECK(goal->stopRing == Approx(0.1));
        CHECK(goal->moveState == 2U); // far from the slot
        REQUIRE(goal->hasFaceRotation);
        CHECK(std::abs(std::remainder(goal->faceRotation - 0.5, 2.0 * kPi)) <= 0.3 + 0.25 + 1e-6);
    }

    SECTION("it waits out the settle delay after the leader stops")
    {
        Rig rig;
        rig.leader.rotation = kPi / 2.0;
        rig.roster          = { Trust(1U, Role::Tank) };
        rig.Tick();
        for (int i = 0; i < 3; ++i)
        {
            rig.Step(2.0, 0.0);
        }
        const std::uint64_t moved = rig.now - 333U;
        const FollowTrust   trust{ 1U, { rig.leader.position.x - 2.3, 0.0, 0.0 }, 0.0, false };

        rig.Tick();
        rig.formation.Follow(moved + 100U, trust, {}, rig.terrain);
        const auto waiting = rig.formation.GoalOf(1U);
        REQUIRE(waiting.has_value());
        CHECK(waiting->point.x == Approx(trust.position.x));

        const std::uint64_t later = moved + 2000U;
        rig.formation.Update(later, rig.leader, rig.roster, false, rig.terrain);
        rig.formation.Follow(later, FollowTrust{ 1U, { rig.leader.position.x - 8.0, 0.0, 0.0 }, 0.0, false }, {}, rig.terrain);
        const auto settling = rig.formation.GoalOf(1U);
        REQUIRE(settling.has_value());
        CHECK(settling->stopRing == Approx(0.1));
    }

    SECTION("a settled trust steps away from a lower id trust that stands too close")
    {
        Rig rig;
        rig.roster = { Trust(5U, Role::Tank) };
        rig.Tick();
        rig.Tick();

        rig.formation.Follow(rig.now, FollowTrust{ 5U, { 0.0, 0.0, -20.0 }, 0.0, false }, {}, rig.terrain);
        const auto idle = rig.formation.GoalOf(5U);
        REQUIRE(idle.has_value());

        // It arrives, then a lower id trust stands half a yalm away.
        const Vec3 here = idle->point;
        rig.now += 333U;
        rig.formation.Follow(rig.now, FollowTrust{ 5U, here, 0.0, false }, {}, rig.terrain);
        rig.now += 333U;
        const std::vector<FormationPeer> peers{ { 2U, true, { here.x + 0.5, here.y, here.z } } };
        rig.formation.Follow(rig.now, FollowTrust{ 5U, here, 0.0, false }, peers, rig.terrain);
        const auto step = rig.formation.GoalOf(5U);
        REQUIRE(step.has_value());
        CHECK(step->moveState == 1U);
        CHECK(std::hypot(step->point.x - (here.x + 0.5), step->point.z - here.z) == Approx(1.7).margin(1e-6));
    }

    SECTION("a lower id trust stays put for a higher id trust, a player is yielded to by anyone")
    {
        for (const bool peerIsTrust : { true, false })
        {
            Rig rig;
            rig.roster = { Trust(5U, Role::Tank) };
            rig.Tick();
            rig.Tick();
            rig.formation.Follow(rig.now, FollowTrust{ 5U, { 0.0, 0.0, -20.0 }, 0.0, false }, {}, rig.terrain);
            const Vec3 here = rig.formation.GoalOf(5U)->point;
            rig.now += 333U;
            rig.formation.Follow(rig.now, FollowTrust{ 5U, here, 0.0, false }, {}, rig.terrain);
            rig.now += 333U;
            // The peer's id is above the trust's: only a player makes the trust move.
            const std::vector<FormationPeer> peers{ { 9U, peerIsTrust, { here.x + 0.5, here.y, here.z } } };
            rig.formation.Follow(rig.now, FollowTrust{ 5U, here, 0.0, false }, peers, rig.terrain);
            const auto goal = rig.formation.GoalOf(5U);
            REQUIRE(goal.has_value());
            INFO("peer is a trust: " << peerIsTrust);
            if (peerIsTrust)
            {
                CHECK(goal->point.x == Approx(here.x));
            }
            else
            {
                CHECK(goal->point.x < here.x - 0.5);
            }
        }
    }
}

namespace
{

constexpr std::uint32_t kSelfId   = 1U;
constexpr std::uint32_t kLeaderId = 2U;
constexpr std::uint32_t kOtherId  = 3U;
constexpr std::uint32_t kMob      = 101U;
constexpr std::uint8_t  kGla      = 3U;
constexpr std::uint64_t kNow      = 100000U;
constexpr double        kRing     = 0.3 + 0.5 + 0.5; // body radii plus the stop gap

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
    return member;
}

// A gladiator trust and its leader fight a mob at (0, 0, 6) that faces +Z and attacks the leader.
struct MeleeScene
{
    View    view;
    Memory  memory;
    Terrain terrain;

    MeleeScene()
    {
        view.nowMillis      = kNow;
        view.self           = MakeMember(kSelfId, kGla, { 0.0, 0.0, 0.0 });
        view.self.isTrust   = true;
        view.self.engaged   = true;
        view.leader         = MakeMember(kLeaderId, 2U, { 0.0, 0.0, -2.0 });
        view.leader.engaged = true;
        view.party          = { view.self, view.leader };

        MobView mob;
        mob.actorId       = kMob;
        mob.position      = { 0.0, 0.0, 6.0 };
        mob.targetActorId = kLeaderId;
        mob.hatesParty    = true;
        view.mobs.push_back(mob);
        view.self.targetActorId   = kMob;
        view.leader.targetActorId = kMob;
        view.party                = { view.self, view.leader };
    }

    void AddTrustOnSlot(double angle)
    {
        MemberView other    = MakeMember(kOtherId, kGla, { 0.0, 0.0, 4.7 });
        other.isTrust       = true;
        other.hasMeleeSlot  = true;
        other.meleeTargetId = kMob;
        other.meleeAngle    = angle;
        view.party.push_back(other);
    }

    void Think()
    {
        const CanUse canUse = [](std::uint32_t, std::uint32_t)
        {
            return false;
        };
        static_cast<void>(bahamut::map::trust::Think(view, memory, canUse, terrain));
    }
};

} // namespace

TEST_CASE("Melee slots", "[map][trust][trust-formation]")
{
    SECTION("the trust reserves the angle it comes from when nobody else is in melee")
    {
        MeleeScene scene;
        scene.Think();
        REQUIRE(scene.memory.hasMeleeSlot);
        CHECK(scene.memory.meleeTargetId == kMob);
        CHECK(std::abs(std::remainder(scene.memory.meleeAngle - kPi, 2.0 * kPi)) < 1e-6);
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(6.0 - kRing));
    }

    SECTION("a slot with room is kept")
    {
        MeleeScene scene;
        scene.memory.hasMeleeSlot  = true;
        scene.memory.meleeTargetId = kMob;
        scene.memory.meleeAngle    = 1.5;
        scene.Think();
        CHECK(scene.memory.meleeAngle == Approx(1.5));
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.x == Approx(std::sin(1.5) * kRing));
    }

    SECTION("a trust takes a slot away from the angle another trust reserved")
    {
        MeleeScene scene;
        scene.AddTrustOnSlot(kPi); // the rear, which is also where this trust stands
        scene.Think();
        REQUIRE(scene.memory.hasMeleeSlot);
        CHECK(std::abs(std::remainder(scene.memory.meleeAngle - kPi, 2.0 * kPi)) > 1.0);
    }

    SECTION("a reservation on another mob does not count")
    {
        MeleeScene scene;
        scene.AddTrustOnSlot(kPi);
        scene.view.party.back().meleeTargetId = kMob + 1U;
        scene.view.party.back().position      = { 10.0, 0.0, -10.0 };
        scene.Think();
        CHECK(std::abs(std::remainder(scene.memory.meleeAngle - kPi, 2.0 * kPi)) < 1e-6);
    }

    SECTION("slots the terrain cannot stand on are passed over")
    {
        MeleeScene scene;
        scene.terrain.standable = [](const Vec3& point) -> std::optional<Vec3>
        {
            return point.z < 6.0 - 1e-9 ? std::nullopt : std::optional<Vec3>(point);
        };
        scene.Think();
        REQUIRE(scene.memory.hasMeleeSlot);
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z >= 6.0 - 1e-6);
    }

    SECTION("with no standable slot the plain chase applies")
    {
        MeleeScene scene;
        scene.terrain.standable = [](const Vec3&) -> std::optional<Vec3>
        {
            return std::nullopt;
        };
        scene.Think();
        CHECK_FALSE(scene.memory.hasMeleeSlot);
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(6.0));
        CHECK(scene.memory.goal->stopRing == Approx(kRing));
    }

    SECTION("a trust on its slot settles and then holds where it stands")
    {
        MeleeScene scene;
        scene.view.self.position = { 0.0, 0.0, 6.0 - kRing };
        scene.view.party[0]      = scene.view.self;
        scene.Think();
        CHECK(scene.memory.meleeSettled);
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->faceActorId == kMob);

        // The mob shuffles; the settled trust stays, and its reservation follows its real angle.
        scene.view.mobs[0].position = { 0.5, 0.0, 6.0 };
        scene.view.self.position    = { 0.0, 0.0, 6.0 - kRing };
        scene.view.party[0]         = scene.view.self;
        scene.view.nowMillis += 500U;
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(6.0 - kRing));
        CHECK(scene.memory.meleeAngle == Approx(std::atan2(-0.5, -kRing)));
    }

    SECTION("a settled trust moves again when a lower id trust crowds it")
    {
        MeleeScene scene;
        scene.view.self.position = { 0.0, 0.0, 6.0 - kRing };
        scene.view.party[0]      = scene.view.self;
        scene.Think();
        REQUIRE(scene.memory.meleeSettled);

        MemberView crowd = MakeMember(0U, kGla, { 0.5, 0.0, 6.0 - kRing });
        crowd.isTrust    = true;
        scene.view.party.push_back(crowd);
        scene.view.nowMillis += 500U;
        scene.Think();
        CHECK_FALSE(scene.memory.meleeSettled);
    }

    SECTION("the reservation ends with the fight")
    {
        MeleeScene scene;
        scene.Think();
        REQUIRE(scene.memory.hasMeleeSlot);
        scene.view.mobs.clear();
        scene.view.nowMillis += 500U;
        scene.Think();
        CHECK_FALSE(scene.memory.hasMeleeSlot);
    }
}

TEST_CASE("The brain follows the formation's goal", "[map][trust][trust-formation]")
{
    MeleeScene scene;
    scene.view.self.engaged   = false;
    scene.view.leader.engaged = false;
    scene.view.mobs.clear();
    scene.view.party                          = { scene.view.self, scene.view.leader };
    scene.view.formationGoal                  = MoveGoal{ { 7.0, 0.0, 8.0 }, 0.3, 1U, 0U };
    scene.view.formationGoal->hasFaceRotation = true;
    scene.view.formationGoal->faceRotation    = 1.25;
    scene.Think();
    REQUIRE(scene.memory.goal.has_value());
    CHECK(scene.memory.goal->point.x == Approx(7.0));
    CHECK(scene.memory.goal->point.z == Approx(8.0));
    CHECK(scene.memory.goal->moveState == 1U);
    CHECK(scene.memory.goal->hasFaceRotation);
    CHECK(scene.memory.goal->faceRotation == Approx(1.25));
}
