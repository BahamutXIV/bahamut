#pragma once

#include "ai/helpers/cone_area.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

// Decision core for trusts. Pure: it reads a snapshot the map runtime builds each think tick
// and returns intents the runtime applies. It never touches sessions, mobs or packets.
namespace bahamut::map::trust
{

enum class Role : std::uint8_t
{
    Tank,
    Melee,
    Ranged,
    Caster,
    Healer,
};

// GLA, MRD -> Tank; ARC -> Ranged; THM -> Caster; CNJ -> Healer; anything else -> Melee.
[[nodiscard]] Role RoleOfClass(std::uint8_t classId) noexcept;

struct Vec3
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

enum class ActionKind : std::uint8_t
{
    WeaponSkill,
    Ability,
    Spell,
    Other,
};

enum class ActionTarget : std::uint8_t
{
    Self,
    Friendly,
    Hostile,
};

// One action of the trust's kit, from the battle command registry and the typed action rows.
struct ActionInfo
{
    std::uint32_t id        = 0U;
    ActionKind    kind      = ActionKind::Other;
    ActionTarget  target    = ActionTarget::Self;
    std::uint8_t  level     = 0U;
    float         range     = 0.0F; // yalms, surface to surface
    float         aoeRadius = 0.0F; // 0 for single target
    ConeArea      cone{};           // set when the area is a cone
    bool          aoeFriendly = false;
    bool          aoeOnCaster = false; // the area centers on the user, not the target
    std::uint32_t castMillis  = 0U;
    std::uint16_t mpCost      = 0U;
    std::uint16_t tpCost      = 0U; // weaponskills: 1000 when the row has none
    std::uint32_t statusId    = 0U; // full status id the action applies, 0 when none
    std::uint8_t  comboStep   = 0U; // 0: not part of a combo
    std::uint32_t comboNext1  = 0U; // follow-ups this action opens
    std::uint32_t comboNext2  = 0U;
    std::uint8_t  sideMask    = 0U; // positional bonus sides: front 1, right 2, rear 4, left 8
    bool          procOnly    = false;
};

// Hit side of an attacker relative to a target's facing, matching the runtime's hit direction.
enum class Side : std::uint8_t
{
    Front = 1,
    Right = 2,
    Rear  = 4,
    Left  = 8,
};

[[nodiscard]] Side SideOf(const Vec3& attacker, const Vec3& target, double targetRotation) noexcept;
// Rotation that faces from -> to (radians, 0 faces +Z, pi/2 faces +X).
[[nodiscard]] double FacingTowards(const Vec3& from, const Vec3& to) noexcept;
[[nodiscard]] double HorizontalDistance(const Vec3& a, const Vec3& b) noexcept;

struct MemberView
{
    std::uint32_t              actorId   = 0U;
    bool                       isTrust   = false;
    Role                       role      = Role::Melee; // trusts: from class; humans: from class too
    bool                       ko        = false;
    bool                       available = true; // same area, not loading, not link-dead
    std::uint16_t              hp        = 0U;
    std::uint16_t              hpMax     = 0U;
    std::uint16_t              mp        = 0U;
    std::uint16_t              mpMax     = 0U;
    std::uint16_t              tp        = 0U;
    Vec3                       position;
    double                     rotation      = 0.0;
    bool                       engaged       = false; // weapon drawn with an attack target
    std::uint8_t               moveState     = 0U;    // 0 still, 1 walk, 2 run, 3 active
    std::uint32_t              targetActorId = 0U;    // current hostile target, 0 when none
    std::vector<std::uint32_t> statuses;              // full status ids
    // A trust's reserved melee slot: the angle around meleeTargetId it holds.
    bool                 hasMeleeSlot  = false;
    std::uint32_t        meleeTargetId = 0U;
    double               meleeAngle    = 0.0;
    [[nodiscard]] double HpPercent() const noexcept;
    [[nodiscard]] double MpPercent() const noexcept;
    [[nodiscard]] bool   HasStatus(std::uint32_t statusId) const noexcept;
};

struct MobView
{
    std::uint32_t              actorId = 0U;
    Vec3                       position;
    double                     rotation      = 0.0;
    float                      bodyRadius    = 0.5F;
    double                     hpPercent     = 100.0;
    std::uint32_t              targetActorId = 0U;    // top of its enmity list, 0 when none
    std::uint32_t              trustEnmity   = 0U;    // the thinking trust's cumulative enmity
    std::uint32_t              topEnmity     = 0U;    // enmity of targetActorId
    bool                       hatesParty    = false; // targets or holds enmity for a party member
    std::vector<std::uint32_t> statuses;
    [[nodiscard]] bool         HasStatus(std::uint32_t statusId) const noexcept;
};

// Where the runtime walker should take the trust until the next think.
struct MoveGoal
{
    Vec3          point;
    double        stopRing    = 0.3; // arrive when within this horizontal distance
    std::uint8_t  moveState   = 2U;  // 1 walk, 2 run, 3 active
    std::uint32_t faceActorId = 0U;  // turn toward this actor once arrived, 0 keeps rotation
    // Turn to this rotation once arrived (no faceActorId): the formation's idle facing.
    bool   hasFaceRotation = false;
    double faceRotation    = 0.0;
    // Leaving a telegraph: the walker breaks a cast in progress instead of holding still for it.
    bool interruptsCast = false;
};

// A telegraphed area the trust should not stand in: from a duty script hint or a mob cast in progress.
enum class HazardShape : std::uint8_t
{
    Circle, // centre a, radius; innerRadius > 0 makes it a ring
    Line,   // segment a-b, radius is the half width
    Cone,   // apex a, facing (radians, 0 = +Z), halfAngle, radius is the reach
};

struct Hazard
{
    HazardShape   shape = HazardShape::Circle;
    Vec3          a;
    Vec3          b;
    double        radius        = 0.0;
    double        innerRadius   = 0.0;
    double        facing        = 0.0;
    double        halfAngle     = 0.0;
    double        heightBand    = 0.0; // full vertical extent centred on a.y; 0 reaches every height
    std::uint64_t endsAtMillis  = 0U;  // when it resolves or expires
    std::uint32_t sourceActorId = 0U;  // casting mob, 0 for a script hint
};

// Duty encounter state for the trust's content area. active is false outside an encounter
// whose script set a trust arena; hazards apply everywhere.
struct EncounterView
{
    bool                       active = false;
    Vec3                       arenaCenter;
    double                     arenaRadius = 0.0;
    double                     bossRing    = 0.0;   // 0: none
    std::uint32_t              bossActorId = 0U;    // the encounter enemy with the most max HP
    bool                       fightOn     = false; // some encounter enemy is engaged
    std::vector<std::uint32_t> priorityTargets;
    std::vector<std::uint32_t> avoidedCommands;
    double                     retreatRadius      = 0.0; // 0: none
    bool                       gathering          = false;
    bool                       gatherRecovery     = false;
    std::uint64_t              gatherEndsAtMillis = 0U; // when the gather window closes, 0 when unknown
};

struct View
{
    std::uint64_t           nowMillis = 0U;
    MemberView              self; // the thinking trust
    MemberView              leader;
    std::vector<MemberView> party;                  // every member on this Map, self and leader included
    std::vector<MobView>    mobs;                   // living hostile mobs within 30 yalms of the leader or the trust
    std::vector<ActionInfo> actions;                // the trust's kit at its level, hotbar order
    std::uint32_t           comboFromActionId = 0U; // last combo action while the combo window is open
    bool                    casting           = false;
    bool                    busy              = false; // executing, result floor or animation lock
    bool                    moving            = false;
    bool                    leaderMoving      = false; // leader position changed within 0.8 s
    bool                    raiseOffered      = false; // a raise offer is waiting for the trust
    std::uint32_t           summonRank        = 0U;    // order among the leader's trusts
    // This trust's formation goal (follow slot, idle arc or a spacing step). An empty goal leaves
    // following to the brain's own fallback.
    std::optional<MoveGoal> formationGoal;
    std::vector<Hazard>     hazards; // active now
    EncounterView           encounter;
};

// An owner order. Attack names a mob and ends when it leaves the view. Heel drops the fight and
// ends once the trust is back beside the leader. Stay holds the spot the trust stood on at the
// first think after the order and ends only when replaced.
enum class OrderKind : std::uint8_t
{
    None,
    Attack,
    Heel,
    Stay,
};

struct Order
{
    OrderKind     kind          = OrderKind::None;
    std::uint32_t targetActorId = 0U; // Attack
    bool          hasPoint      = false;
    Vec3          point; // Stay, latched by the brain
};

// A post to hold: the trust stays at the point and fights hostile mobs within radius of it.
// An unset point latches to where the trust stands at its next think.
struct Guard
{
    bool   active   = false;
    bool   hasPoint = false;
    Vec3   point;
    double radius = 12.0;
};

// Per-trust state the runtime keeps between ticks. The brain owns every field except order and
// guard, which the runtime sets from owner commands.
struct Memory
{
    Order                                            order;
    Guard                                            guard;
    std::uint64_t                                    nextThinkMillis = 0U;
    std::uint32_t                                    engagedTargetId = 0U;
    std::unordered_map<std::uint32_t, std::uint64_t> failedUntilMillis; // engage blacklist (3 s)
    std::uint64_t                                    lastScanMillis   = 0U;
    std::uint64_t                                    koSinceMillis    = 0U;
    std::uint64_t                                    raiseSeenMillis  = 0U;
    std::uint64_t                                    protectWaitSince = 0U;
    std::uint64_t                                    lastKiteMillis   = 0U;
    std::optional<MoveGoal>                          goal;
    // Melee slot reservation, copied into other trusts' views by the runtime.
    bool          hasMeleeSlot  = false;
    std::uint32_t meleeTargetId = 0U;
    double        meleeAngle    = 0.0;
    bool          meleeSettled  = false; // reached the slot; holds while in range
    // Encounter state.
    std::uint32_t openedBossId        = 0U; // boss the damage dealers may attack
    std::uint32_t gateBossId          = 0U;
    std::uint64_t gateHeldSinceMillis = 0U; // a tank has held the boss on the ring since
    std::uint64_t gateStartMillis     = 0U; // fight start, for the fallback opening
    // Hazard dodge destination, kept between ticks so the trust does not dither; and the tank's lure
    // hysteresis (boss off the ring: stand past it so the boss walks on).
    std::optional<Vec3> dodgeDest;
    bool                luring = false;
    // Dodge progress: the closest the trust has been to dodgeDest and when it last got closer.
    double        dodgeBestDistance   = 0.0;
    std::uint64_t dodgeProgressMillis = 0U;
    std::uint64_t gatherSinceMillis   = 0U; // first think of the current gather
};

enum class IntentKind : std::uint8_t
{
    None,
    UseAction,   // actionId on targetActorId (self id for self actions)
    Engage,      // draw and auto-attack targetActorId
    Disengage,   // sheathe and stop fighting
    AcceptRaise, // accept the pending raise offer
    AutoRaise,   // stand up in place with 25% HP, no weakness (the leader is safe)
    Warp,        // leader too far or the trust is stuck: place the trust near the leader
};

struct Intent
{
    IntentKind    kind          = IntentKind::None;
    std::uint32_t actionId      = 0U;
    std::uint32_t targetActorId = 0U;
};

// Runtime dry run of command admission: true when the trust could use actionId on targetActorId now.
using CanUse = std::function<bool(std::uint32_t actionId, std::uint32_t targetActorId)>;

// Terrain queries on the trust's navmesh. An empty function means open ground: every point is
// standable and nothing blocks a straight line.
struct Terrain
{
    // Snapped ground point when a trust can stand at point (navmesh within reach, |dy| < 3).
    std::function<std::optional<Vec3>(const Vec3& point)> standable;
    // Walkable straight-line distance from `from` toward `to`, capped at their distance.
    std::function<double(const Vec3& from, const Vec3& to)> clearanceTowards;
};

// Think cadence and source constants.
inline constexpr std::uint64_t kThinkIntervalMillis = 500U;
inline constexpr std::uint64_t kEngageRetryMillis   = 3000U;
inline constexpr std::uint64_t kTargetScanMillis    = 1000U;
inline constexpr std::uint64_t kAutoRaiseMillis     = 20000U;
inline constexpr std::uint64_t kRaiseAcceptMillis   = 2000U;
inline constexpr double        kWarpDistance        = 40.0;
inline constexpr double        kAssistRange         = 30.0;
inline constexpr double        kCombatLeash         = 15.0;
inline constexpr double        kGuardRadiusMax      = kAssistRange; // the view's mob scan reaches this far
inline constexpr double        kGuardRadiusDefault  = 12.0;
inline constexpr double        kGuardSlack          = 2.0; // drift from the post before walking back
inline constexpr double        kHeelRelease         = 3.0; // a heeling trust this close to its leader is done
inline constexpr double        kStayHold            = 1.5; // drift from a stay point before walking back

// One think step. Returns the intent to apply now (at most one action per think) and updates
// memory, including memory.goal for the walker. Call only when nowMillis >= memory.nextThinkMillis;
// the function sets the next think time.
[[nodiscard]] Intent Think(const View& view, Memory& memory, const CanUse& canUse, const Terrain& terrain = {});

} // namespace bahamut::map::trust
