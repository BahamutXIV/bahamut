#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "ai/trust/trust_brain.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{

using namespace bahamut::map::trust;
using Catch::Approx;

constexpr std::uint32_t kSelfId   = 1U;
constexpr std::uint32_t kLeaderId = 2U;
constexpr std::uint32_t kThirdId  = 3U;
constexpr std::uint32_t kFourthId = 4U;
constexpr std::uint32_t kMobA     = 101U;
constexpr std::uint32_t kMobB     = 102U;
constexpr std::uint32_t kMobC     = 103U;

constexpr std::uint64_t kNow = 100000U;

constexpr std::uint8_t kPgl = 2U;
constexpr std::uint8_t kGla = 3U;
constexpr std::uint8_t kMrd = 4U;
constexpr std::uint8_t kArc = 7U;
constexpr std::uint8_t kLnc = 8U;
constexpr std::uint8_t kThm = 22U;
constexpr std::uint8_t kCnj = 23U;

constexpr double kPi = std::numbers::pi;

// Action ids and statuses used by the scenarios (the spec's action table).
constexpr std::uint32_t kCure          = 27346U;
constexpr std::uint32_t kCura          = 27347U;
constexpr std::uint32_t kCuraga        = 27348U;
constexpr std::uint32_t kRaise         = 27349U;
constexpr std::uint32_t kProtect       = 27351U;
constexpr std::uint32_t kFlash         = 27145U;
constexpr std::uint32_t kProvoke       = 27180U;
constexpr std::uint32_t kFastBlade     = 27150U;
constexpr std::uint32_t kFlatBlade     = 27151U;
constexpr std::uint32_t kSavageBlade   = 27152U;
constexpr std::uint32_t kBenediction   = 27345U;
constexpr std::uint32_t kFreeze        = 27319U;
constexpr std::uint32_t kLightShot     = 27259U;
constexpr std::uint32_t kBallad        = 27237U;
constexpr std::uint32_t kPaeon         = 27238U;
constexpr std::uint32_t kMinuet        = 27239U;
constexpr std::uint32_t kStatusProtect = 223129U;
constexpr std::uint32_t kStatusBallad  = 223254U;
constexpr std::uint32_t kStatusPaeon   = 223255U;
constexpr std::uint32_t kStatusMinuet  = 223256U;
constexpr std::uint32_t kStatusPower   = 223212U;
constexpr std::uint32_t kStatusBliss   = 223242U;
constexpr std::uint32_t kStatusSleep   = 228001U;

// Ids with no special meaning to the brain.
constexpr std::uint32_t kStone    = 30001U;
constexpr std::uint32_t kThunder  = 30010U;
constexpr std::uint32_t kThundara = 30011U;
constexpr std::uint32_t kBlizzard = 30012U;
constexpr std::uint32_t kSleep    = 30020U;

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

ActionInfo MakeAction(std::uint32_t id, ActionKind kind, ActionTarget target, std::uint8_t level = 1U)
{
    ActionInfo action;
    action.id     = id;
    action.kind   = kind;
    action.target = target;
    action.level  = level;
    action.range  = 20.0F;
    return action;
}

ActionInfo Skill(std::uint32_t id, std::uint8_t level = 1U)
{
    ActionInfo action = MakeAction(id, ActionKind::WeaponSkill, ActionTarget::Hostile, level);
    action.tpCost     = 1000U;
    return action;
}

ActionInfo Ability(std::uint32_t id, ActionTarget target = ActionTarget::Self)
{
    return MakeAction(id, ActionKind::Ability, target);
}

ActionInfo Spell(std::uint32_t id, ActionTarget target, std::uint8_t level = 1U)
{
    return MakeAction(id, ActionKind::Spell, target, level);
}

// One trust (id 1), its leader (id 2, a pugilist) and nothing else; tests add members, mobs and actions.
struct Scene
{
    View                              view;
    Memory                            memory;
    std::unordered_set<std::uint32_t> blocked; // actions canUse refuses
    bool                              denyAll = false;
    std::vector<std::uint32_t>        probed; // action ids canUse was asked about

    explicit Scene(std::uint8_t classId)
    {
        view.nowMillis    = kNow;
        view.self         = MakeMember(kSelfId, classId, { 0.0, 0.0, -3.0 });
        view.self.isTrust = true;
        view.leader       = MakeMember(kLeaderId, kPgl, { 0.0, 0.0, 0.0 });
        view.party        = { view.self, view.leader };
    }

    Intent Think()
    {
        const CanUse canUse = [this](std::uint32_t actionId, std::uint32_t)
        {
            probed.push_back(actionId);
            return !denyAll && blocked.count(actionId) == 0U;
        };
        return bahamut::map::trust::Think(view, memory, canUse);
    }

    // Advances the clock and thinks again, as the runtime does at each think tick.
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

    void Engage(std::uint32_t mobId)
    {
        view.self.engaged         = true;
        view.self.targetActorId   = mobId;
        view.leader.engaged       = true;
        view.leader.targetActorId = mobId;
    }

    void Give(const ActionInfo& action)
    {
        view.actions.push_back(action);
    }
};

// A fight already underway: mob A in front of the trust, attacking `victim`.
Scene Fight(std::uint8_t classId, std::uint32_t victim = kLeaderId, double mobZ = 8.0)
{
    Scene scene(classId);
    scene.AddMob(kMobA, 0.0, mobZ, victim);
    scene.Engage(kMobA);
    return scene;
}

bool Used(const Intent& intent, std::uint32_t actionId)
{
    return intent.kind == IntentKind::UseAction && intent.actionId == actionId;
}

} // namespace

TEST_CASE("RoleOfClass maps classes to roles", "[map][trust][trust-brain]")
{
    struct Row
    {
        std::uint8_t classId;
        Role         role;
    };

    const std::vector<Row> rows{
        { 2U, Role::Melee },   // PGL
        { 3U, Role::Tank },    // GLA
        { 4U, Role::Tank },    // MRD
        { 7U, Role::Ranged },  // ARC
        { 8U, Role::Melee },   // LNC
        { 22U, Role::Caster }, // THM
        { 23U, Role::Healer }, // CNJ
        { 0U, Role::Melee },
        { 99U, Role::Melee },
    };
    for (const Row& row : rows)
    {
        INFO("class " << static_cast<int>(row.classId));
        CHECK(RoleOfClass(row.classId) == row.role);
    }
}

TEST_CASE("SideOf uses the hit direction quadrants", "[map][trust][trust-brain]")
{
    struct Row
    {
        Vec3   attacker;
        double rotation;
        Side   side;
    };

    const Vec3             target{ 0.0, 0.0, 0.0 };
    const std::vector<Row> rows{
        { { 0.0, 0.0, 5.0 }, 0.0, Side::Front },
        { { 5.0, 0.0, 0.0 }, 0.0, Side::Right },
        { { 0.0, 0.0, -5.0 }, 0.0, Side::Rear },
        { { -5.0, 0.0, 0.0 }, 0.0, Side::Left },
        { { 5.0, 0.0, 0.0 }, kPi / 2.0, Side::Front }, // the target turned to face +X
        { { 0.0, 0.0, 5.0 }, kPi / 2.0, Side::Left },
        { { 0.0, 0.0, -5.0 }, -kPi / 2.0, Side::Left },
    };
    for (const Row& row : rows)
    {
        INFO("attacker " << row.attacker.x << "," << row.attacker.z << " rotation " << row.rotation);
        CHECK(SideOf(row.attacker, target, row.rotation) == row.side);
    }
}

TEST_CASE("Facing and distance helpers", "[map][trust][trust-brain]")
{
    const Vec3 origin{ 0.0, 0.0, 0.0 };
    CHECK(FacingTowards(origin, { 0.0, 0.0, 5.0 }) == Approx(0.0));
    CHECK(FacingTowards(origin, { 5.0, 0.0, 0.0 }) == Approx(kPi / 2.0));
    CHECK(HorizontalDistance(origin, { 3.0, 99.0, 4.0 }) == Approx(5.0));

    MemberView member = MakeMember(1U, kPgl, origin);
    member.hp         = 250U;
    CHECK(member.HpPercent() == Approx(25.0));
    member.statuses = { kStatusProtect };
    CHECK(member.HasStatus(kStatusProtect));
    CHECK_FALSE(member.HasStatus(0U));
}

TEST_CASE("Think schedules the next think and always sets a goal", "[map][trust][trust-brain]")
{
    Scene  scene(kPgl);
    Intent intent = scene.Think();
    CHECK(intent.kind == IntentKind::None);
    CHECK(scene.memory.nextThinkMillis == kNow + kThinkIntervalMillis);
    CHECK(scene.memory.goal.has_value());
}

TEST_CASE("Follow slots", "[map][trust][trust-brain]")
{
    SECTION("single file behind a moving leader grows with the rank")
    {
        for (std::uint32_t rank = 0U; rank < 3U; ++rank)
        {
            Scene scene(kPgl);
            scene.view.leader.position = { 10.0, 0.0, 10.0 };
            scene.view.leader.rotation = kPi / 2.0; // facing +X
            scene.view.leaderMoving    = true;
            scene.view.summonRank      = rank;
            scene.view.self.position   = { 4.0, 0.0, 10.0 };
            scene.Think();
            REQUIRE(scene.memory.goal.has_value());
            const double back = 2.3 + static_cast<double>(rank) * 1.2;
            INFO("rank " << rank);
            CHECK(scene.memory.goal->point.x == Approx(10.0 - back).margin(1e-6));
            CHECK(scene.memory.goal->point.z == Approx(10.0).margin(1e-6));
            CHECK(scene.memory.goal->stopRing == Approx(0.3));
            CHECK(scene.memory.goal->moveState == 2U);
        }
    }

    SECTION("idle arc slots by rank, facing the leader")
    {
        const double angles[] = { 105.0, -105.0, 145.0, -145.0, 180.0, 160.0, -160.0 };
        const double radii[]  = { 2.3, 2.3, 2.7, 2.7, 3.1, 4.4, 4.4 };
        for (std::uint32_t rank = 0U; rank < 7U; ++rank)
        {
            Scene scene(kPgl);
            scene.view.leader.position = { 5.0, 0.0, -5.0 };
            scene.view.leader.rotation = 0.5;
            scene.view.summonRank      = rank;
            scene.Think();
            REQUIRE(scene.memory.goal.has_value());
            const double angle = scene.view.leader.rotation + angles[rank] * kPi / 180.0;
            INFO("rank " << rank);
            CHECK(scene.memory.goal->point.x == Approx(5.0 + std::sin(angle) * radii[rank]).margin(1e-6));
            CHECK(scene.memory.goal->point.z == Approx(-5.0 + std::cos(angle) * radii[rank]).margin(1e-6));
            CHECK(scene.memory.goal->faceActorId == kLeaderId);
        }
    }

    SECTION("the idle approach walks, and runs when far from the slot")
    {
        Scene near(kPgl);
        near.view.self.position = { 0.0, 0.0, -1.0 };
        near.Think();
        CHECK(near.memory.goal->moveState == 1U);

        Scene far(kPgl);
        far.view.self.position = { 0.0, 0.0, 30.0 };
        far.Think();
        CHECK(far.memory.goal->moveState == 2U);
    }
}

TEST_CASE("Leash, warp and leader availability", "[map][trust][trust-brain]")
{
    SECTION("a trust far from its leader warps")
    {
        Scene scene(kPgl);
        scene.view.self.position = { 0.0, 0.0, -41.0 };
        CHECK(scene.Think().kind == IntentKind::Warp);

        Scene closer(kPgl);
        closer.view.self.position = { 0.0, 0.0, -39.0 };
        CHECK(closer.Think().kind == IntentKind::None);
    }

    SECTION("a fighting trust sheathes before the warp")
    {
        Scene scene              = Fight(kPgl);
        scene.view.self.position = { 0.0, 0.0, -41.0 };
        CHECK(scene.Think().kind == IntentKind::Disengage);
        CHECK(scene.memory.engagedTargetId == 0U);
    }

    SECTION("an unavailable leader ends the fight")
    {
        Scene scene                 = Fight(kPgl);
        scene.view.leader.available = false;
        CHECK(scene.Think().kind == IntentKind::Disengage);

        Scene idle(kPgl);
        idle.view.leader.available = false;
        CHECK(idle.Think().kind == IntentKind::None);
    }
}

TEST_CASE("Target selection", "[map][trust][trust-brain]")
{
    SECTION("a non-tank assists the leader's target even before it attacks anyone")
    {
        Scene scene(kPgl);
        scene.AddMob(kMobA, 0.0, 6.0, 0U);
        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kMobA;
        const Intent intent             = scene.Think();
        CHECK(intent.kind == IntentKind::Engage);
        CHECK(intent.targetActorId == kMobA);
        CHECK(scene.memory.engagedTargetId == kMobA);
    }

    SECTION("an idle trust with no attacker stays out of the fight")
    {
        Scene scene(kPgl);
        scene.AddMob(kMobA, 0.0, 6.0, 0U);
        CHECK(scene.Think().kind == IntentKind::None);
    }

    SECTION("the scan picks the nearest mob attacking the party")
    {
        Scene scene(kPgl);
        scene.AddMob(kMobA, 0.0, 12.0, kLeaderId); // 15 from the trust
        scene.AddMob(kMobB, 0.0, 6.0, kLeaderId);  // 9 from the trust
        scene.AddMob(kMobC, 0.0, 2.0, 0U);         // nearest but attacking nobody
        const Intent intent = scene.Think();
        CHECK(intent.kind == IntentKind::Engage);
        CHECK(intent.targetActorId == kMobB);
    }

    SECTION("the scan runs once a second")
    {
        Scene scene(kPgl);
        scene.memory.lastScanMillis = kNow - 400U;
        scene.AddMob(kMobA, 0.0, 6.0, kLeaderId);
        CHECK(scene.Think().kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + 700U).kind == IntentKind::Engage);
    }

    SECTION("a trust far behind a sheathed leader does not engage")
    {
        Scene scene(kPgl);
        scene.view.self.position = { 0.0, 0.0, -20.0 };
        scene.AddMob(kMobA, 0.0, 6.0, kLeaderId);
        CHECK(scene.Think().kind == IntentKind::None);

        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kMobA;
        CHECK(scene.Think().kind == IntentKind::Engage);
    }

    SECTION("a refused engage blacklists the mob for three seconds")
    {
        Scene scene(kPgl);
        scene.AddMob(kMobA, 0.0, 6.0, kLeaderId);
        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kMobA;

        CHECK(scene.Think().kind == IntentKind::Engage);
        // The trust is still sheathed at the next think.
        CHECK(scene.ThinkAt(kNow + 500U).kind == IntentKind::None);
        CHECK(scene.memory.failedUntilMillis[kMobA] == kNow + 500U + kEngageRetryMillis);
        CHECK(scene.ThinkAt(kNow + 3000U).kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + 3500U).kind == IntentKind::Engage);
    }

    SECTION("a fight with a vanished target ends")
    {
        Scene scene(kPgl);
        scene.view.self.engaged       = true;
        scene.view.self.targetActorId = 999U;
        CHECK(scene.Think().kind == IntentKind::Disengage);
    }

    SECTION("a fighting trust keeps its target while it attacks the party")
    {
        Scene scene(kPgl);
        scene.AddMob(kMobA, 0.0, 6.0, kLeaderId);
        scene.AddMob(kMobB, 0.0, 4.0, kLeaderId);
        scene.view.self.engaged       = true;
        scene.view.self.targetActorId = kMobA;
        CHECK(scene.Think().kind != IntentKind::Engage);
        CHECK(scene.memory.engagedTargetId == kMobA);
    }
}

TEST_CASE("Tank pickup order", "[map][trust][trust-brain]")
{
    // Mob A (10 yalms away) hits a melee ally, mob B (13 away) hits the healer.
    const auto build = [](std::uint32_t victimA, std::uint32_t victimB)
    {
        Scene scene(kGla);
        scene.AddMember(kThirdId, kPgl, { 0.0, 0.0, 0.0 });
        scene.AddMember(kFourthId, kCnj, { 0.0, 0.0, 0.0 });
        scene.AddMob(kMobA, 0.0, 7.0, victimA);
        scene.AddMob(kMobB, 13.0, -3.0, victimB);
        return scene;
    };

    SECTION("a mob on the healer moves up")
    {
        Scene      scene = build(kThirdId, kFourthId);
        const auto i     = scene.Think();
        CHECK(i.kind == IntentKind::Engage);
        CHECK(i.targetActorId == kMobB);
    }

    SECTION("otherwise the nearest wins")
    {
        Scene      scene = build(kThirdId, kThirdId);
        const auto i     = scene.Think();
        CHECK(i.targetActorId == kMobA);
    }

    SECTION("mobs on a tank or on the trust are not picked up")
    {
        Scene scene              = build(kSelfId, kThirdId);
        scene.view.party[2].role = Role::Tank; // the third member holds mob B
        // Only the scan is left, and it takes the mob already on the trust.
        const auto i = scene.Think();
        CHECK(i.kind == IntentKind::Engage);
        CHECK(i.targetActorId == kMobA);
    }

    SECTION("the current target keeps its bonus")
    {
        Scene scene                   = build(kThirdId, kFourthId);
        scene.view.self.engaged       = true;
        scene.view.self.targetActorId = kMobA;
        scene.view.mobs[0].position   = { 0.0, 0.0, 11.0 }; // 14 away: B (13 - 5) would win without the bonus
        const auto i                  = scene.Think();
        CHECK(i.kind != IntentKind::Engage);
        CHECK(scene.memory.engagedTargetId == kMobA);
    }
}

TEST_CASE("Tank enmity tools", "[map][trust][trust-brain]")
{
    SECTION("Flash first when the mob is on the tank, Provoke first when it is not")
    {
        Scene held = Fight(kGla, kSelfId);
        held.Give(Ability(kFlash, ActionTarget::Hostile));
        held.Give(Ability(kProvoke, ActionTarget::Hostile));
        CHECK(Used(held.Think(), kFlash));

        Scene loose = Fight(kGla, kLeaderId);
        loose.Give(Ability(kFlash, ActionTarget::Hostile));
        loose.Give(Ability(kProvoke, ActionTarget::Hostile));
        const Intent intent = loose.Think();
        CHECK(Used(intent, kProvoke));
        CHECK(intent.targetActorId == kMobA);
    }

    SECTION("a tool on recast falls through to the other")
    {
        Scene scene = Fight(kGla, kLeaderId);
        scene.Give(Ability(kFlash, ActionTarget::Hostile));
        scene.Give(Ability(kProvoke, ActionTarget::Hostile));
        scene.blocked.insert(kProvoke);
        CHECK(Used(scene.Think(), kFlash));
    }

    SECTION("an action missing from the bar is never used")
    {
        Scene scene = Fight(kGla, kLeaderId);
        scene.Give(Ability(kFlash, ActionTarget::Hostile));
        scene.denyAll       = false;
        const Intent intent = scene.Think();
        CHECK(Used(intent, kFlash));
        CHECK(std::all_of(scene.probed.begin(), scene.probed.end(), [](std::uint32_t id)
                          {
                              return id == kFlash;
                          }));
    }
}

TEST_CASE("Weaponskill choice", "[map][trust][trust-brain]")
{
    SECTION("a tank takes its enmity follow-up over the other combo step")
    {
        Scene      scene  = Fight(kGla, kSelfId);
        ActionInfo fast   = Skill(kFastBlade);
        fast.comboStep    = 1U;
        fast.comboNext1   = kSavageBlade;
        fast.comboNext2   = kFlatBlade;
        ActionInfo savage = Skill(kSavageBlade);
        savage.comboStep  = 2U;
        ActionInfo flat   = Skill(kFlatBlade);
        flat.comboStep    = 2U;
        scene.Give(fast);
        scene.Give(savage);
        scene.Give(flat);
        scene.view.comboFromActionId = kFastBlade;
        scene.view.self.tp           = 0U; // follow-ups cost nothing
        CHECK(Used(scene.Think(), kFlatBlade));
    }

    SECTION("a self-aimed area skill waits until the mob is inside it")
    {
        ActionInfo pulse = Skill(kFastBlade);
        pulse.target     = ActionTarget::Self;
        pulse.aoeRadius  = 8.0F;
        Scene far        = Fight(kPgl, kLeaderId, 10.0);
        far.Give(pulse);
        far.view.self.tp = 3000U;
        CHECK_FALSE(Used(far.Think(), kFastBlade));
        Scene close = Fight(kPgl, kLeaderId, 2.0);
        close.Give(pulse);
        close.view.self.tp = 3000U;
        CHECK(Used(close.Think(), kFastBlade));
        // The area reaches a large mob's edge, as admission's target search does.
        Scene large = Fight(kPgl, kLeaderId, 10.0);
        large.Give(pulse);
        large.view.self.tp            = 3000U;
        large.view.mobs[0].bodyRadius = 6.0F;
        CHECK(Used(large.Think(), kFastBlade));
    }

    SECTION("a self-aimed cone skill waits until the trust faces the mob within its range")
    {
        ActionInfo sweep = Skill(kFastBlade);
        sweep.target     = ActionTarget::Self;
        sweep.aoeRadius  = 8.0F;
        sweep.cone       = { 8.0, std::numbers::pi / 2.0 };
        const auto uses  = [&](const double distance, const double turn)
        {
            Scene scene = Fight(kPgl, kLeaderId, distance);
            scene.Give(sweep);
            scene.view.self.tp       = 3000U;
            const auto& self         = scene.view.self.position;
            const auto& mob          = scene.view.mobs[0].position;
            scene.view.self.rotation = std::atan2(mob.x - self.x, mob.z - self.z) + turn;
            return Used(scene.Think(), kFastBlade);
        };
        CHECK(uses(2.0, 0.0));
        CHECK_FALSE(uses(2.0, std::numbers::pi));
        CHECK_FALSE(uses(10.0, 0.0));
    }

    SECTION("a targeted cone skill is skipped when its sector would not cover the foe")
    {
        const auto uses = [](const double distance, const double rotate, const float bodyRadius)
        {
            ActionInfo sweep = Skill(kFastBlade, 10U);
            sweep.aoeRadius  = 8.0F;
            sweep.cone       = { 8.0, kPi / 2.0, rotate };
            Scene scene      = Fight(kPgl, kLeaderId, distance - 3.0);
            scene.Give(sweep);
            scene.Give(Skill(5000U));
            scene.view.self.tp            = 3000U;
            scene.view.self.rotation      = kPi; // the server turns a targeted cone to the foe
            scene.view.mobs[0].bodyRadius = bodyRadius;
            const Intent intent           = scene.Think();
            // A skipped cone leaves the next skill to use.
            REQUIRE((Used(intent, kFastBlade) || Used(intent, 5000U)));
            return Used(intent, kFastBlade);
        };
        CHECK(uses(8.0, 0.0, 0.5F));
        CHECK_FALSE(uses(10.0, 0.0, 0.5F));
        CHECK(uses(10.0, 0.0, 2.5F));
        CHECK_FALSE(uses(5.0, kPi, 0.5F));
    }

    SECTION("a melee trust takes the first follow-up on its bar")
    {
        Scene      scene  = Fight(kPgl, kLeaderId);
        ActionInfo fast   = Skill(kFastBlade);
        fast.comboStep    = 1U;
        fast.comboNext1   = kSavageBlade;
        fast.comboNext2   = kFlatBlade;
        ActionInfo savage = Skill(kSavageBlade);
        savage.comboStep  = 2U;
        ActionInfo flat   = Skill(kFlatBlade);
        flat.comboStep    = 2U;
        scene.Give(fast);
        scene.Give(savage);
        scene.Give(flat);
        scene.view.comboFromActionId = kFastBlade;
        CHECK(Used(scene.Think(), kSavageBlade));
    }

    SECTION("a tank opens with the enmity combo, not the higher level skill")
    {
        Scene      scene = Fight(kGla, kSelfId);
        ActionInfo fast  = Skill(kFastBlade, 1U);
        fast.comboStep   = 1U;
        fast.comboNext1  = kFlatBlade;
        ActionInfo flat  = Skill(kFlatBlade, 10U);
        flat.comboStep   = 2U;
        scene.Give(Skill(5000U, 30U));
        scene.Give(fast);
        scene.Give(flat);
        CHECK(Used(scene.Think(), kFastBlade));
    }

    SECTION("openers need their TP")
    {
        Scene scene = Fight(kPgl);
        scene.Give(Skill(5000U));
        scene.view.self.tp = 999U;
        CHECK(scene.Think().kind == IntentKind::None);
        scene.view.self.tp = 1000U;
        CHECK(Used(scene.Think(), 5000U));
    }

    SECTION("a positional bonus from the trust's side outweighs a few levels")
    {
        const auto build = [](double trustZ)
        {
            Scene scene(kPgl);
            scene.view.self.position = { 0.0, 0.0, trustZ };
            scene.AddMob(kMobA, 0.0, 2.0, kLeaderId); // faces +Z
            scene.Engage(kMobA);
            ActionInfo plain = Skill(5000U, 10U);
            ActionInfo rear  = Skill(5001U, 5U);
            rear.sideMask    = 4U;
            scene.Give(plain);
            scene.Give(rear);
            return scene;
        };
        Scene behind = build(0.0);
        CHECK(Used(behind.Think(), 5001U));
        Scene front = build(4.0);
        CHECK(Used(front.Think(), 5000U));
    }

    SECTION("an opener that starts a combo on the bar beats a stronger loose skill")
    {
        Scene      scene   = Fight(kPgl);
        ActionInfo starter = Skill(5000U, 5U);
        starter.comboStep  = 1U;
        starter.comboNext1 = 5001U;
        ActionInfo second  = Skill(5001U, 6U);
        second.comboStep   = 2U;
        scene.Give(Skill(5002U, 20U));
        scene.Give(starter);
        scene.Give(second);
        CHECK(Used(scene.Think(), 5000U));
    }

    SECTION("a proc skill beats the openers")
    {
        Scene      scene = Fight(kPgl);
        ActionInfo proc  = Skill(5003U, 1U);
        proc.procOnly    = true;
        scene.Give(Skill(5000U, 40U));
        scene.Give(proc);
        CHECK(Used(scene.Think(), 5003U));
    }

    SECTION("an area skill is held back when it would pull a bystander")
    {
        Scene      scene = Fight(kPgl);
        ActionInfo wide  = Skill(5000U);
        wide.aoeRadius   = 5.0F;
        scene.Give(wide);
        MobView& bystander   = scene.AddMob(kMobB, 0.0, 10.0, 0U);
        bystander.hatesParty = false;
        CHECK(scene.Think().kind == IntentKind::None);

        scene.view.mobs[1].hatesParty = true; // someone already fights it
        CHECK(Used(scene.Think(), 5000U));
    }

    SECTION("nothing is used when the runtime refuses")
    {
        Scene scene = Fight(kPgl);
        scene.Give(Skill(5000U));
        scene.denyAll = true;
        CHECK(scene.Think().kind == IntentKind::None);
    }
}

TEST_CASE("Support abilities", "[map][trust][trust-brain]")
{
    struct Row
    {
        const char*                 name;
        std::uint8_t                classId;
        std::uint32_t               abilityId;
        ActionTarget                target;
        std::function<void(Scene&)> setup;
        bool                        expected;
    };

    const auto attacked = [](Scene& scene)
    {
        scene.view.mobs[0].targetActorId = kSelfId;
    };
    const auto withTank = [](Scene& scene)
    {
        scene.AddMember(kThirdId, kGla, { 1.0, 0.0, 0.0 });
    };

    const std::vector<Row> rows{
        { "Rampart once the mob hates the trust", kGla, 27142U, ActionTarget::Self, [](Scene& s)
          {
              s.view.mobs[0].trustEnmity = 50U;
          },
          true },
        { "Rampart before it has any enmity", kGla, 27142U, ActionTarget::Self, [](Scene&)
          {
          },
          false },
        { "Aegis Boon when attacked", kGla, 27141U, ActionTarget::Self, attacked, true },
        { "Aegis Boon when not attacked", kGla, 27141U, ActionTarget::Self, [](Scene&)
          {
          },
          false },
        { "Hallowed Ground at 20 percent", kGla, 27148U, ActionTarget::Self, [&](Scene& s)
          {
              attacked(s);
              s.view.self.hp = 200U;
          },
          true },
        { "Hallowed Ground at 21 percent", kGla, 27148U, ActionTarget::Self, [&](Scene& s)
          {
              attacked(s);
              s.view.self.hp = 210U;
          },
          false },
        { "Second Wind under half", kPgl, 27100U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.hp = 400U;
          },
          true },
        { "Second Wind at 60 percent", kPgl, 27100U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.hp = 600U;
          },
          false },
        { "Invigorate without TP", kLnc, 27260U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.tp = 500U;
          },
          true },
        { "Invigorate with TP", kLnc, 27260U, ActionTarget::Self, [](Scene&)
          {
          },
          false },
        { "Hawk's Eye with a weaponskill ready", kArc, 27220U, ActionTarget::Self, [](Scene&)
          {
          },
          true },
        { "Hawk's Eye without TP", kArc, 27220U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.tp = 999U;
          },
          false },
        { "Parsimony when MP is low", kThm, 27304U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.mp = 600U;
          },
          true },
        { "Parsimony when MP is high", kThm, 27304U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.mp = 900U;
          },
          false },
        { "Blissful Mind when short on MP and safe", kCnj, 27343U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.mp = 500U;
          },
          true },
        { "Blissful Mind when MP is fine", kCnj, 27343U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.mp = 800U;
          },
          false },
        { "Blissful Mind cashes in", kCnj, 27343U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.statuses = { kStatusBliss };
          },
          true },
        { "Elusive Jump needs a tank", kLnc, 27267U, ActionTarget::Hostile, attacked, false },
        { "Elusive Jump with a tank", kLnc, 27267U, ActionTarget::Hostile, [&](Scene& s)
          {
              attacked(s);
              withTank(s);
          },
          true },
        { "Berserk off the tank", kMrd, 27183U, ActionTarget::Self, [](Scene&)
          {
          },
          true },
        { "Berserk while holding the mob", kMrd, 27183U, ActionTarget::Self, attacked, false },
        { "Blindside from the rear", kPgl, 27101U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.position = { 0.0, 0.0, 4.0 };
          },
          true }, // mob at z=8 faces +Z: trust is behind
        { "Blindside from the front", kPgl, 27101U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.position = { 0.0, 0.0, 12.0 };
          },
          false },
        { "Power Surge when down", kLnc, 27261U, ActionTarget::Self, [](Scene&)
          {
          },
          true },
        { "Power Surge while up", kLnc, 27261U, ActionTarget::Self, [](Scene& s)
          {
              s.view.self.statuses = { kStatusPower };
          },
          false },
        { "Taunt is never used", kPgl, 27102U, ActionTarget::Hostile, [](Scene&)
          {
          },
          false },
    };

    for (const Row& row : rows)
    {
        INFO(row.name);
        Scene      scene   = Fight(row.classId, kLeaderId);
        ActionInfo ability = Ability(row.abilityId, row.target);
        // Power Surge carries its status so that the already-up check applies.
        if (row.abilityId == 27261U)
        {
            ability.statusId = kStatusPower;
        }
        scene.Give(ability);
        row.setup(scene);
        const Intent intent = scene.Think();
        CHECK(Used(intent, row.abilityId) == row.expected);
        if (row.expected)
        {
            CHECK(intent.targetActorId == (row.target == ActionTarget::Self ? kSelfId : kMobA));
        }
    }
}

TEST_CASE("Healing", "[map][trust][trust-brain]")
{
    const auto healerKit = [](Scene& scene)
    {
        ActionInfo cure   = Spell(kCure, ActionTarget::Friendly, 2U);
        cure.mpCost       = 100U;
        ActionInfo cura   = Spell(kCura, ActionTarget::Friendly, 30U);
        cura.mpCost       = 200U;
        ActionInfo curaga = Spell(kCuraga, ActionTarget::Friendly, 46U);
        curaga.aoeRadius  = 8.0F;
        curaga.mpCost     = 400U;
        scene.Give(cure);
        scene.Give(cura);
        scene.Give(curaga);
    };

    SECTION("Cure above 40 percent, Cura below it")
    {
        Scene mild(kCnj);
        healerKit(mild);
        mild.view.leader.hp = 500U;
        const Intent intent = mild.Think();
        CHECK(Used(intent, kCure));
        CHECK(intent.targetActorId == kLeaderId);

        Scene hurt(kCnj);
        healerKit(hurt);
        hurt.view.leader.hp = 300U;
        CHECK(Used(hurt.Think(), kCura));
    }

    SECTION("the idle threshold is 80 percent, the combat threshold 60")
    {
        Scene idle(kCnj);
        healerKit(idle);
        idle.view.leader.hp = 700U;
        CHECK(Used(idle.Think(), kCure));

        Scene fight = Fight(kCnj);
        healerKit(fight);
        fight.view.leader.hp = 700U;
        CHECK_FALSE(Used(fight.Think(), kCure));

        fight.view.leader.hp = 590U;
        CHECK(Used(fight.Think(), kCure));
    }

    SECTION("a member under attack is healed ahead of an equally hurt one")
    {
        Scene scene = Fight(kCnj, kThirdId);
        healerKit(scene);
        scene.blocked.insert(kCuraga);
        scene.AddMember(kThirdId, kLnc, { 1.0, 0.0, 0.0 }).hp = 500U;
        scene.view.leader.hp                                  = 500U;
        const Intent intent                                   = scene.Think();
        CHECK(Used(intent, kCure));
        CHECK(intent.targetActorId == kThirdId);
    }

    SECTION("the leader is nudged ahead of an equally hurt member")
    {
        Scene scene(kCnj);
        healerKit(scene);
        scene.blocked.insert(kCuraga);
        scene.AddMember(kThirdId, kLnc, { 1.0, 0.0, 0.0 }).hp = 500U;
        scene.view.leader.hp                                  = 500U;
        CHECK(Used(scene.Think(), kCure));
        CHECK(scene.Think().targetActorId == kLeaderId);
    }

    SECTION("Curaga when it reaches two patients")
    {
        Scene scene(kCnj);
        healerKit(scene);
        scene.AddMember(kThirdId, kLnc, { 2.0, 0.0, 0.0 }).hp = 500U;
        scene.view.leader.hp                                  = 500U;
        CHECK(Used(scene.Think(), kCuraga));

        Scene far(kCnj);
        healerKit(far);
        far.AddMember(kThirdId, kLnc, { 30.0, 0.0, 0.0 }).hp = 500U; // outside the circle
        far.view.leader.hp                                   = 500U;
        CHECK(Used(far.Think(), kCure));
    }

    SECTION("a patient out of range is approached instead")
    {
        Scene scene(kCnj);
        healerKit(scene);
        scene.view.actions[0].range = 6.0F;
        scene.view.actions[1].range = 6.0F;
        scene.view.leader.position  = { 0.0, 0.0, 12.0 };
        scene.view.leader.hp        = 500U;
        const Intent intent         = scene.Think();
        CHECK(intent.kind == IntentKind::None);
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(12.0));
        CHECK(scene.memory.goal->stopRing == Approx(3.0));
    }

    SECTION("the healer does not attack while a heal cannot be cast")
    {
        Scene scene = Fight(kCnj);
        healerKit(scene);
        scene.Give(Spell(kStone, ActionTarget::Hostile));
        scene.view.leader.hp = 400U;
        scene.blocked.insert(kCure);
        scene.blocked.insert(kCura);
        scene.blocked.insert(kCuraga);
        CHECK(scene.Think().kind == IntentKind::None);

        scene.blocked.clear();
        scene.view.leader.hp = 1000U;
        CHECK(Used(scene.Think(), kStone));
    }

    SECTION("the healer keeps MP for two Cures before attacking")
    {
        Scene scene = Fight(kCnj);
        healerKit(scene);
        ActionInfo stone = Spell(kStone, ActionTarget::Hostile);
        stone.mpCost     = 100U;
        scene.Give(stone);
        scene.view.self.mp = 299U; // 299 - 100 < 2 * 100
        CHECK(scene.Think().kind == IntentKind::None);
        scene.view.self.mp = 300U;
        CHECK(Used(scene.Think(), kStone));
    }

    SECTION("Benediction when three members are at or below 40 percent nearby")
    {
        Scene scene = Fight(kCnj);
        healerKit(scene);
        ActionInfo benediction = Ability(kBenediction);
        benediction.aoeRadius  = 10.0F;
        scene.Give(benediction);
        scene.AddMember(kThirdId, kLnc, { 1.0, 0.0, 0.0 }).hp = 400U;
        scene.view.leader.hp                                  = 300U;
        scene.view.self.hp                                    = 200U;
        const Intent intent                                   = scene.Think();
        CHECK(Used(intent, kBenediction));
        CHECK(intent.targetActorId == kSelfId);

        scene.view.leader.hp = 450U; // only two now
        CHECK_FALSE(Used(scene.Think(), kBenediction));
    }

    SECTION("Holy Succor only while holding the mob")
    {
        Scene      held   = Fight(kGla, kSelfId);
        ActionInfo succor = Spell(27149U, ActionTarget::Friendly, 40U);
        held.Give(succor);
        held.view.leader.hp = 200U;
        CHECK(Used(held.Think(), 27149U));

        Scene loose = Fight(kGla, kLeaderId);
        loose.Give(succor);
        loose.view.leader.hp = 200U;
        CHECK_FALSE(Used(loose.Think(), 27149U));
    }
}

TEST_CASE("Protect gather rule", "[map][trust][trust-brain]")
{
    const auto build = [](double thirdZ)
    {
        Scene      scene(kCnj);
        ActionInfo protect = Spell(kProtect, ActionTarget::Friendly, 6U);
        protect.aoeRadius  = 8.0F;
        protect.mpCost     = 50U;
        protect.statusId   = kStatusProtect;
        scene.Give(protect);
        scene.AddMember(kThirdId, kLnc, { 0.0, 0.0, thirdZ });
        return scene;
    };

    SECTION("everyone fits in one circle: cast at once, on the leader")
    {
        Scene        scene  = build(3.0);
        const Intent intent = scene.Think();
        CHECK(Used(intent, kProtect));
        CHECK(intent.targetActorId == kLeaderId);
    }

    SECTION("a straggler: wait, then cover whoever one cast reaches")
    {
        Scene scene = build(30.0);
        CHECK(scene.Think().kind == IntentKind::None);
        CHECK(scene.memory.protectWaitSince == kNow);

        CHECK(scene.ThinkAt(kNow + 14500U).kind == IntentKind::None);
        const Intent intent = scene.ThinkAt(kNow + 15000U);
        CHECK(Used(intent, kProtect));
        CHECK(intent.targetActorId == kLeaderId);
        CHECK(scene.memory.protectWaitSince == 0U);
    }

    SECTION("a gathered party resets the wait")
    {
        Scene scene = build(30.0);
        scene.Think();
        REQUIRE(scene.memory.protectWaitSince == kNow);
        scene.view.party[0].statuses.clear();
        for (MemberView& member : scene.view.party)
        {
            member.statuses = { kStatusProtect };
        }
        scene.view.self.statuses   = { kStatusProtect };
        scene.view.leader.statuses = { kStatusProtect };
        CHECK(scene.ThinkAt(kNow + 500U).kind == IntentKind::None);
        CHECK(scene.memory.protectWaitSince == 0U);
    }
}

TEST_CASE("Out of combat Raise", "[map][trust][trust-brain]")
{
    const auto build = []()
    {
        Scene      scene(kCnj);
        ActionInfo raise = Spell(kRaise, ActionTarget::Friendly, 18U);
        raise.castMillis = 10000U;
        scene.Give(raise);
        return scene;
    };

    SECTION("the healer raises a KO member and stands still to cast")
    {
        Scene scene          = build();
        scene.view.leader.ko = true;
        const Intent intent  = scene.Think();
        CHECK(Used(intent, kRaise));
        CHECK(intent.targetActorId == kLeaderId);
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->faceActorId == kLeaderId);
        CHECK(scene.memory.goal->point.z == Approx(scene.view.self.position.z));
    }

    SECTION("it does not raise while the leader fights")
    {
        Scene scene                                           = build();
        scene.AddMember(kThirdId, kPgl, { 1.0, 0.0, 0.0 }).ko = true;
        scene.AddMob(kMobA, 0.0, 6.0, kLeaderId);
        scene.view.leader.engaged       = true;
        scene.view.leader.targetActorId = kMobA;
        CHECK_FALSE(Used(scene.Think(), kRaise));
    }

    SECTION("a casting trust does not start another action")
    {
        Scene scene          = build();
        scene.view.leader.ko = true;
        scene.view.casting   = true;
        CHECK(scene.Think().kind == IntentKind::None);
    }
}

TEST_CASE("Caster spell offense", "[map][trust][trust-brain]")
{
    const auto build = [](std::uint32_t victim)
    {
        Scene      scene    = Fight(kThm, victim);
        ActionInfo thunder  = Spell(kThunder, ActionTarget::Hostile, 10U);
        thunder.comboStep   = 1U;
        thunder.comboNext1  = kThundara;
        thunder.mpCost      = 80U;
        thunder.statusId    = 223301U;
        ActionInfo thundara = Spell(kThundara, ActionTarget::Hostile, 20U);
        thundara.comboStep  = 2U;
        thundara.mpCost     = 150U;
        ActionInfo blizzard = Spell(kBlizzard, ActionTarget::Hostile, 15U);
        blizzard.comboStep  = 1U;
        blizzard.mpCost     = 50U;
        scene.Give(thunder);
        scene.Give(thundara);
        scene.Give(blizzard);
        return scene;
    };

    SECTION("an opener that starts a combo beats a higher level one")
    {
        Scene scene = build(kLeaderId);
        CHECK(Used(scene.Think(), kThunder));
    }

    SECTION("the live follow-up comes first")
    {
        Scene scene                  = build(kLeaderId);
        scene.view.comboFromActionId = kThunder;
        CHECK(Used(scene.Think(), kThundara));
    }

    SECTION("a status already on the target sends the caster to another opener")
    {
        Scene scene                 = build(kLeaderId);
        scene.view.mobs[0].statuses = { 223301U };
        CHECK(Used(scene.Think(), kBlizzard));
    }

    SECTION("low MP picks the cheapest opener")
    {
        Scene scene        = build(kLeaderId);
        scene.view.self.mp = 200U; // 20 percent
        CHECK(Used(scene.Think(), kBlizzard));
    }

    SECTION("a sleep spell is never cast as damage")
    {
        Scene      scene = build(kLeaderId);
        ActionInfo sleep = Spell(kSleep, ActionTarget::Hostile, 50U);
        sleep.statusId   = kStatusSleep;
        scene.Give(sleep);
        CHECK(Used(scene.Think(), kThunder));
        scene.blocked = { kThunder, kBlizzard };
        CHECK(scene.Think().kind == IntentKind::None);
    }

    SECTION("an area spell is held back near an uninvolved mob")
    {
        Scene scene = build(kLeaderId);
        for (ActionInfo& action : scene.view.actions)
        {
            action.aoeRadius = 5.0F;
        }
        scene.AddMob(kMobB, 0.0, 12.0, 0U).hatesParty = false;
        CHECK(scene.Think().kind == IntentKind::None);

        scene.view.mobs[1].hatesParty = true;
        CHECK(Used(scene.Think(), kThunder));
    }

    SECTION("hate discipline with a tank in the party")
    {
        Scene scene = build(kLeaderId);
        scene.AddMember(kThirdId, kGla, { 2.0, 0.0, 0.0 });

        scene.view.mobs[0].topEnmity   = 100U;
        scene.view.mobs[0].trustEnmity = 80U;
        CHECK(Used(scene.Think(), kThunder));

        scene.view.mobs[0].trustEnmity = 90U;
        CHECK(scene.Think().kind == IntentKind::None); // holds at 90 percent

        scene.Give(Spell(kFreeze, ActionTarget::Hostile, 35U));
        CHECK(Used(scene.Think(), kFreeze));

        scene.view.mobs[0].trustEnmity   = 0U;
        scene.view.mobs[0].targetActorId = kSelfId; // already on the trust
        CHECK(Used(scene.Think(), kFreeze));
    }

    SECTION("without a tank there is nothing to hold for")
    {
        Scene scene                    = build(kLeaderId);
        scene.view.mobs[0].topEnmity   = 100U;
        scene.view.mobs[0].trustEnmity = 100U;
        CHECK(Used(scene.Think(), kThunder));
    }

    SECTION("a caster stands at spell range minus two, capped at 18")
    {
        Scene scene = Fight(kThm, kLeaderId, 25.0);
        scene.Give(Spell(kThunder, ActionTarget::Hostile));
        scene.blocked.insert(kThunder);
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(25.0));
        CHECK(scene.memory.goal->stopRing == Approx(18.0));
        CHECK(scene.memory.goal->faceActorId == kMobA);

        Scene near = Fight(kThm, kLeaderId, 10.0);
        near.Give(Spell(kThunder, ActionTarget::Hostile));
        near.blocked.insert(kThunder);
        near.Think();
        CHECK(near.memory.goal->point.z == Approx(near.view.self.position.z));
        CHECK(near.memory.goal->faceActorId == kMobA);
    }

    SECTION("a cast keeps the trust in place facing its target")
    {
        Scene      scene   = Fight(kThm, kLeaderId, 25.0);
        ActionInfo thunder = Spell(kThunder, ActionTarget::Hostile);
        thunder.castMillis = 2000U;
        scene.Give(thunder);
        CHECK(Used(scene.Think(), kThunder));
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(scene.view.self.position.z));
        CHECK(scene.memory.goal->faceActorId == kMobA);
    }
}

TEST_CASE("Archer", "[map][trust][trust-brain]")
{
    SECTION("Light Shot is the filler")
    {
        Scene scene = Fight(kArc, kLeaderId, 10.0);
        scene.Give(Ability(kLightShot, ActionTarget::Hostile));
        const Intent intent = scene.Think();
        CHECK(Used(intent, kLightShot));
        CHECK(intent.targetActorId == kMobA);
    }

    SECTION("it backs off when the mob is too close and not on the archer")
    {
        Scene scene = Fight(kArc, kLeaderId, 2.0); // 5 from the trust
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.x == Approx(0.0).margin(1e-6));
        CHECK(scene.memory.goal->point.z == Approx(2.0 - 11.0));
        CHECK(scene.memory.goal->stopRing == Approx(0.1));
    }

    SECTION("kiting a chaser is limited to once per cooldown")
    {
        Scene scene                 = Fight(kArc, kSelfId, 2.0);
        scene.memory.lastKiteMillis = kNow - 5000U;
        scene.Think();
        CHECK(scene.memory.goal->point.z == Approx(scene.view.self.position.z));

        scene.memory.lastKiteMillis = kNow - 20000U;
        scene.Think();
        CHECK(scene.memory.goal->point.z == Approx(2.0 - 11.0));
        CHECK(scene.memory.lastKiteMillis == kNow);
    }

    SECTION("it closes in on a distant target")
    {
        Scene scene = Fight(kArc, kLeaderId, 25.0);
        scene.Think();
        CHECK(scene.memory.goal->stopRing == Approx(13.0));
        CHECK(scene.memory.goal->point.z == Approx(25.0));
    }
}

TEST_CASE("Songs", "[map][trust][trust-brain]")
{
    const auto bard = [](std::uint8_t leaderClass)
    {
        Scene scene            = Fight(kArc, kLeaderId, 10.0);
        scene.view.leader.role = RoleOfClass(leaderClass);
        scene.Give(Spell(kBallad, ActionTarget::Self, 30U));
        scene.Give(Spell(kPaeon, ActionTarget::Self, 40U));
        scene.Give(Spell(kMinuet, ActionTarget::Self, 35U));
        scene.Give(Ability(kLightShot, ActionTarget::Hostile));
        return scene;
    };

    SECTION("Ballad for a caster within reach")
    {
        Scene scene = bard(kPgl);
        scene.AddMember(kThirdId, kThm, { 1.0, 0.0, -3.0 });
        const Intent intent = scene.Think();
        CHECK(Used(intent, kBallad));
        CHECK(intent.targetActorId == kSelfId);

        Scene far = bard(kPgl);
        far.AddMember(kThirdId, kThm, { 30.0, 0.0, -3.0 });
        CHECK_FALSE(Used(far.Think(), kBallad));
    }

    SECTION("Paeon for melee that lack it")
    {
        Scene scene = bard(kPgl);
        CHECK(Used(scene.Think(), kPaeon));

        scene.view.leader.statuses = { kStatusPaeon };
        CHECK(Used(scene.Think(), kLightShot));
    }

    SECTION("Paeon waits while a Ballad reaches a caster")
    {
        Scene scene                                                  = bard(kPgl);
        scene.AddMember(kThirdId, kThm, { 1.0, 0.0, -3.0 }).statuses = { kStatusBallad };
        CHECK(Used(scene.Think(), kLightShot));
    }

    SECTION("a bard with nobody to sing for keeps Minuet up")
    {
        Scene scene = bard(kGla);
        CHECK(Used(scene.Think(), kMinuet));

        scene.view.self.statuses = { kStatusMinuet };
        CHECK(Used(scene.Think(), kLightShot));
    }
}

TEST_CASE("Melee positioning", "[map][trust][trust-brain]")
{
    const double ring = 0.3 + 0.5 + 0.5; // body radii plus the stop gap

    SECTION("a tank closes in on the mob")
    {
        Scene scene              = Fight(kGla, kSelfId, 6.0);
        scene.view.self.position = { 0.0, 0.0, 0.0 };
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        // Its melee slot sits on the line it comes from, one ring out from the mob.
        CHECK(scene.memory.goal->point.z == Approx(6.0 - ring));
        CHECK(scene.memory.goal->stopRing == Approx(0.6));
        CHECK(scene.memory.goal->moveState == 3U);
        CHECK(scene.memory.goal->faceActorId == kMobA);
    }

    SECTION("a melee trust walks to the mob's rear")
    {
        Scene scene              = Fight(kPgl, kLeaderId, 6.0);
        scene.view.self.position = { 0.0, 0.0, 3.0 };
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.x == Approx(0.0).margin(1e-6));
        CHECK(scene.memory.goal->point.z == Approx(6.0 - ring));
        CHECK(scene.memory.goal->stopRing == Approx(0.6));
    }

    SECTION("from the front it goes around instead of through")
    {
        Scene scene              = Fight(kPgl, kLeaderId, 6.0);
        scene.view.self.position = { 0.0, 0.0, 9.0 };
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.x == Approx(3.0 * std::sin(80.0 * kPi / 180.0)).margin(1e-6));
        CHECK(scene.memory.goal->point.z == Approx(6.0 + 3.0 * std::cos(80.0 * kPi / 180.0)).margin(1e-6));
    }

    SECTION("a settled trust holds position facing the mob")
    {
        Scene scene              = Fight(kPgl, kLeaderId, 6.0);
        scene.view.self.position = { 0.0, 0.0, 6.0 - ring };
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(6.0 - ring));
        CHECK(scene.memory.goal->faceActorId == kMobA);
    }

    SECTION("a trust the mob attacks does not circle behind it")
    {
        Scene scene              = Fight(kPgl, kSelfId, 6.0);
        scene.view.self.position = { 0.0, 0.0, 9.0 };
        scene.Think();
        REQUIRE(scene.memory.goal.has_value());
        CHECK(scene.memory.goal->point.z == Approx(6.0 + ring));
        CHECK(scene.memory.goal->stopRing == Approx(0.6));
    }

    SECTION("a flank skill keeps the trust on the side")
    {
        ActionInfo flank = Skill(5000U);
        flank.sideMask   = 2U | 8U;
        ActionInfo rear  = Skill(5000U);
        rear.sideMask    = 4U;

        Scene onFlank              = Fight(kPgl, kLeaderId, 6.0);
        onFlank.view.self.position = { 1.0, 0.0, 6.3 }; // to the mob's right
        onFlank.blocked.insert(5000U);                  // keep the skill from firing, only the goal matters
        onFlank.Give(flank);
        onFlank.Think();
        CHECK(onFlank.memory.goal->point.x == Approx(1.0));
        CHECK(onFlank.memory.goal->faceActorId == kMobA);

        Scene wantsRear              = Fight(kPgl, kLeaderId, 6.0);
        wantsRear.view.self.position = { 1.0, 0.0, 6.3 };
        wantsRear.blocked.insert(5000U);
        wantsRear.Give(rear);
        wantsRear.Think();
        CHECK(wantsRear.memory.goal->stopRing == Approx(0.6));
        CHECK(wantsRear.memory.goal->point.z < 6.0); // heads round behind the mob
    }
}

TEST_CASE("KO handling", "[map][trust][trust-brain]")
{
    const auto knockedOut = []()
    {
        Scene scene(kPgl);
        scene.view.self.ko = true;
        return scene;
    };

    SECTION("a raise offer is accepted after two seconds")
    {
        Scene scene             = knockedOut();
        scene.view.raiseOffered = true;
        CHECK(scene.Think().kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + 1500U).kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + 2000U).kind == IntentKind::AcceptRaise);
        CHECK_FALSE(scene.memory.goal.has_value());
    }

    SECTION("a vanished offer restarts the two second wait")
    {
        Scene scene             = knockedOut();
        scene.view.raiseOffered = true;
        scene.Think();
        scene.view.raiseOffered = false;
        scene.ThinkAt(kNow + 1000U);
        scene.view.raiseOffered = true;
        CHECK(scene.ThinkAt(kNow + 2500U).kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + 4500U).kind == IntentKind::AcceptRaise);
    }

    SECTION("the trust raises itself after twenty quiet seconds")
    {
        Scene scene = knockedOut();
        CHECK(scene.Think().kind == IntentKind::None);
        CHECK(scene.memory.koSinceMillis == kNow);
        CHECK(scene.ThinkAt(kNow + kAutoRaiseMillis - 500U).kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + kAutoRaiseMillis).kind == IntentKind::AutoRaise);
        CHECK(scene.memory.koSinceMillis == 0U);
    }

    SECTION("combat or a dead leader restarts the quiet time")
    {
        Scene scene = knockedOut();
        scene.Think();
        scene.AddMob(kMobA, 0.0, 6.0, kLeaderId);
        scene.ThinkAt(kNow + 10000U);
        CHECK(scene.memory.koSinceMillis == 0U);
        scene.view.mobs.clear();
        scene.ThinkAt(kNow + 10500U);
        CHECK(scene.memory.koSinceMillis == kNow + 10500U);
        CHECK(scene.ThinkAt(kNow + 30000U).kind == IntentKind::None);
        CHECK(scene.ThinkAt(kNow + 30500U).kind == IntentKind::AutoRaise);

        Scene dead          = knockedOut();
        dead.view.leader.ko = true;
        dead.Think();
        dead.ThinkAt(kNow + 25000U);
        CHECK(dead.ThinkAt(kNow + 50000U).kind == IntentKind::None);
    }

    SECTION("a KO trust forgets its target")
    {
        Scene scene                  = knockedOut();
        scene.memory.engagedTargetId = kMobA;
        scene.Think();
        CHECK(scene.memory.engagedTargetId == 0U);
    }
}

TEST_CASE("The brain only probes actions on the trust's bar", "[map][trust][trust-brain]")
{
    const std::uint8_t classes[] = { kGla, kMrd, kPgl, kArc, kThm, kCnj };
    for (const std::uint8_t classId : classes)
    {
        Scene scene = Fight(classId, kSelfId, 6.0);
        scene.AddMember(kThirdId, kGla, { 1.0, 0.0, 0.0 });
        scene.Give(Spell(kCure, ActionTarget::Friendly, 2U));
        scene.Give(Spell(kStone, ActionTarget::Hostile));
        scene.Give(Skill(5000U));
        scene.Give(Ability(kFlash, ActionTarget::Hostile));
        scene.Give(Ability(27142U));
        scene.view.leader.hp = 300U;

        scene.Think();

        INFO("class " << static_cast<int>(classId));
        for (const std::uint32_t id : scene.probed)
        {
            const bool onBar = std::any_of(scene.view.actions.begin(), scene.view.actions.end(), [id](const ActionInfo& a)
                                           {
                                               return a.id == id;
                                           });
            CHECK(onBar);
        }
    }

    Scene empty = Fight(kCnj);
    CHECK(empty.Think().kind == IntentKind::None);
    CHECK(empty.probed.empty());
}

TEST_CASE("A casting or busy trust starts nothing new", "[map][trust][trust-brain]")
{
    for (const bool casting : { true, false })
    {
        Scene scene = Fight(kPgl);
        scene.Give(Skill(5000U));
        scene.view.casting = casting;
        scene.view.busy    = !casting;
        CHECK(scene.Think().kind == IntentKind::None);
        CHECK(scene.memory.goal.has_value());
    }
}

TEST_CASE("An attack order engages a mob nobody is fighting and ends when it is gone", "[map][trust][trust-brain][trust-order]")
{
    Scene idle(kPgl);
    idle.AddMob(kMobA, 0.0, 8.0, 0U).hatesParty = false;
    CHECK(idle.Think().kind == IntentKind::None);

    Scene ordered(kPgl);
    ordered.AddMob(kMobA, 0.0, 8.0, 0U).hatesParty = false;
    ordered.memory.order                           = Order{ OrderKind::Attack, kMobA, false, {} };
    const Intent engage                            = ordered.Think();
    CHECK(engage.kind == IntentKind::Engage);
    CHECK(engage.targetActorId == kMobA);

    ordered.view.mobs.clear();
    ordered.ThinkAt(kNow + 600U);
    CHECK(ordered.memory.order.kind == OrderKind::None);
}

TEST_CASE("An attack order outranks the leader's target", "[map][trust][trust-brain][trust-order]")
{
    Scene scene                                  = Fight(kPgl);
    scene.AddMob(kMobB, 6.0, 0.0, 0U).hatesParty = false;
    scene.memory.order                           = Order{ OrderKind::Attack, kMobB, false, {} };
    const Intent intent                          = scene.Think();
    CHECK(intent.kind == IntentKind::Engage);
    CHECK(intent.targetActorId == kMobB);
}

TEST_CASE("A heel order drops the fight and ends beside the leader", "[map][trust][trust-brain][trust-order]")
{
    Scene scene              = Fight(kPgl);
    scene.view.self.position = { 0.0, 0.0, -10.0 };
    scene.memory.order       = Order{ OrderKind::Heel, 0U, false, {} };

    CHECK(scene.Think().kind == IntentKind::Disengage);
    CHECK(scene.memory.order.kind == OrderKind::Heel);

    // Sheathed and still far: the mob attacking the leader is ignored and the trust runs to the leader.
    scene.view.self.engaged       = false;
    scene.view.self.targetActorId = 0U;
    CHECK(scene.ThinkAt(kNow + 600U).kind == IntentKind::None);
    REQUIRE(scene.memory.goal.has_value());

    scene.view.self.position = { 0.0, 0.0, -2.0 };
    // The order ends on this think and the trust assists the leader again at once.
    CHECK(scene.ThinkAt(kNow + 1200U).kind == IntentKind::Engage);
    CHECK(scene.memory.order.kind == OrderKind::None);
}

TEST_CASE("A stay order holds its spot, refuses fights and never warps", "[map][trust][trust-brain][trust-order]")
{
    Scene scene(kPgl);
    scene.view.self.position = { 5.0, 0.0, 5.0 };
    scene.AddMob(kMobA, 6.0, 5.0, kLeaderId);
    scene.memory.order = Order{ OrderKind::Stay, 0U, false, {} };

    CHECK(scene.Think().kind == IntentKind::None);
    CHECK(scene.memory.order.hasPoint);
    CHECK(scene.memory.order.point.x == Approx(5.0));

    // Pushed off the spot and the leader far away: walks back, no warp.
    scene.view.self.position     = { 8.0, 0.0, 5.0 };
    scene.view.leader.position   = { 100.0, 0.0, 100.0 };
    scene.view.party[1].position = scene.view.leader.position;
    CHECK(scene.ThinkAt(kNow + 600U).kind == IntentKind::None);
    REQUIRE(scene.memory.goal.has_value());
    CHECK(scene.memory.goal->point.x == Approx(5.0));

    scene.view.self.engaged       = true;
    scene.view.self.targetActorId = kMobA;
    CHECK(scene.ThinkAt(kNow + 1200U).kind == IntentKind::Disengage);
    REQUIRE(scene.memory.goal.has_value());
    CHECK(scene.memory.goal->point.x == Approx(5.0));
}

TEST_CASE("A guard fights hostiles in its radius and returns to its post", "[map][trust][trust-brain][trust-guard]")
{
    Scene scene(kPgl);
    scene.view.leader.position                    = { 100.0, 0.0, 100.0 };
    scene.view.party[1].position                  = scene.view.leader.position;
    scene.memory.guard                            = Guard{ true, true, { 0.0, 0.0, -3.0 }, 10.0 };
    scene.AddMob(kMobA, 0.0, 20.0, 0U).hatesParty = false; // outside the radius
    CHECK(scene.Think().kind == IntentKind::None);

    scene.AddMob(kMobB, 6.0, -3.0, 0U).hatesParty = false;
    const Intent engage                           = scene.ThinkAt(kNow + 600U);
    CHECK(engage.kind == IntentKind::Engage);
    CHECK(engage.targetActorId == kMobB);

    // The mob dies: sheathe and walk back to the post when drifted past the slack.
    scene.view.mobs.clear();
    scene.view.self.engaged       = true;
    scene.view.self.targetActorId = kMobB;
    scene.view.self.position      = { 5.0, 0.0, -3.0 };
    CHECK(scene.ThinkAt(kNow + 1200U).kind == IntentKind::Disengage);
    REQUIRE(scene.memory.goal.has_value());
    CHECK(scene.memory.goal->point.x == Approx(0.0));
    CHECK(scene.memory.goal->point.z == Approx(-3.0));
}

TEST_CASE("A guard latches its post and ignores an attack order only while one is set", "[map][trust][trust-brain][trust-guard]")
{
    Scene scene(kPgl);
    scene.memory.guard = Guard{ true, false, {}, 500.0 };
    scene.Think();
    CHECK(scene.memory.guard.hasPoint);
    CHECK(scene.memory.guard.point.z == Approx(-3.0));
    CHECK(scene.memory.guard.radius == Approx(kGuardRadiusMax));

    scene.AddMob(kMobA, 0.0, 20.0, 0U).hatesParty = false;
    scene.memory.order                            = Order{ OrderKind::Attack, kMobA, false, {} };
    CHECK(scene.ThinkAt(kNow + 600U).kind == IntentKind::Engage);
}
