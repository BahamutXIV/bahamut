#pragma once

#include "ai/trust/trust_brain.h"

#include <cstdint>
#include <optional>
#include <vector>

// Encounter geometry and decisions for trusts: hazard tests, safe points, the
// cast-would-be-caught check and the tank, stack, gather and song spots. Pure.
namespace bahamut::map::trust
{

// Encounter constants.
inline constexpr double        kHazardMargin           = 1.2; // stand this far clear of a telegraph's edge
inline constexpr double        kHazardSearchStep       = 1.5; // escape points: rings this far apart
inline constexpr int           kHazardSearchRings      = 12;
inline constexpr int           kHazardSearchAngles     = 16;
inline constexpr double        kArenaEdgeMargin        = 1.5; // keep this far inside the arena circle
inline constexpr double        kStackOffset            = 4.0; // stack point: this far off the centre, away from the boss
inline constexpr double        kStackSpread            = 5.5; // members spread within this of the stack point
inline constexpr double        kStackMinRadius         = 2.0;
inline constexpr double        kStackTolerance         = 1.0;
inline constexpr double        kBossApproach           = 6.0; // the boss stops this far from its target
inline constexpr double        kRingTolerance          = 2.5; // boss this close to the ring: held
inline constexpr double        kTankGap                = 2.0; // tank stands this far out from the boss
inline constexpr double        kOffTankAngle           = 0.45;
inline constexpr double        kPullRange              = 13.0; // the main tank closes to this before it has the boss
inline constexpr std::uint64_t kDpsOpenMillis          = 6000U;
inline constexpr std::uint64_t kDpsOpenFallbackMillis  = 25000U;
inline constexpr double        kGatherSpread           = 2.0;
inline constexpr double        kGatherReach            = 6.5;
inline constexpr double        kGoldenAngle            = 2.39996;             // even scatter by slot
inline constexpr double        kInsideHazardClearance  = kHazardMargin * 0.5; // closer than this: inside a telegraph
inline constexpr double        kKeepDodgeClearance     = kHazardMargin * 0.9; // a destination closer than this is dropped
inline constexpr double        kSafePointSnapSlack     = 0.5;                 // navmesh snap may move a candidate this far
inline constexpr double        kTankSpotTolerance      = 0.75;
inline constexpr std::uint64_t kHazardGraceMillis      = 750U;  // a hazard counts this long after it resolves
inline constexpr std::uint64_t kDodgeStallMillis       = 2000U; // no progress towards the escape point for this long: drop it
inline constexpr double        kDodgeProgressStep      = 0.1;
inline constexpr std::uint64_t kGatherLastMillis       = 3000U; // the healer shields without waiting this close to the window's end
inline constexpr std::uint64_t kGatherWaitMillis       = 4000U; // longest wait for the stack when the window's end is unknown
inline constexpr std::uint64_t kCastCaughtMarginMillis = 1000U;

// The arena circle trusts stay inside while dodging. Unbounded outside an encounter.
struct Arena
{
    bool   bounded = false;
    Vec3   center;
    double radius = 0.0;
};

// Signed distance from (x, z) to the hazard's area: negative inside, positive outside.
[[nodiscard]] double HazardClearance(const Hazard& hazard, double x, double z) noexcept;
// Smallest clearance over the hazards at a position, a huge value when there are none. A hazard
// with a height band is ignored above or below its band.
[[nodiscard]] double HazardsClearance(const std::vector<Hazard>& hazards, const Vec3& position) noexcept;
// The hazards that have not resolved yet (a short grace after endsAtMillis covers the hit landing).
[[nodiscard]] std::vector<Hazard> ActiveHazards(const std::vector<Hazard>& hazards, std::uint64_t nowMillis);
// Standing inside a telegraph: clearance below half the safety margin.
[[nodiscard]] bool InsideHazard(const std::vector<Hazard>& hazards, const Vec3& position) noexcept;

// The standable point clear of every hazard and inside the arena that scores lowest on the walk from
// `position` plus 0.35 times the distance from `preferred`. Nullopt when none exists.
[[nodiscard]] std::optional<Vec3> FindSafePoint(const Vec3&                position,
                                                const Vec3&                preferred,
                                                const std::vector<Hazard>& hazards,
                                                const Arena&               arena,
                                                const Terrain&             terrain);
// The spot itself, or the nearest safe point when a telegraph covers it.
[[nodiscard]] Vec3 AvoidHazards(const Vec3&                spot,
                                const Vec3&                position,
                                const std::vector<Hazard>& hazards,
                                const Arena&               arena,
                                const Terrain&             terrain);

// A cast started now would still be running when a telegraph over `position` resolves (+1 s).
[[nodiscard]] bool CastWouldBeCaught(const std::vector<Hazard>& hazards, const Vec3& position, std::uint64_t nowMillis, std::uint32_t castMillis) noexcept;

// Unit direction (y = 0) from the arena centre towards the boss, else towards the trust, else +X.
[[nodiscard]] Vec3 OutwardDirection(const Vec3& center, const Vec3* boss, const Vec3& self) noexcept;

// Ranged, casters and the healer: around a point kStackOffset off the centre away from the boss, each
// at its own golden-angle direction and distance by slot. A null or central boss leaves the stack on the centre.
[[nodiscard]] Vec3 StackSpot(const Vec3& center, const Vec3* boss, std::uint32_t slot, double y) noexcept;
// Out to `radius` in the trust's own direction from the centre (by slot when it stands on the centre).
[[nodiscard]] Vec3 RetreatSpot(const Vec3& center, const Vec3& self, double radius, std::uint32_t slot) noexcept;
// Where a bard sings to melee: their centre. Nullopt without melee.
[[nodiscard]] std::optional<Vec3> MeleeSongSpot(const std::vector<Vec3>& melee, double y) noexcept;
// A member's place on the healer's gather ring.
[[nodiscard]] Vec3 GatherSpot(const Vec3& healer, std::uint32_t slot, double y) noexcept;

struct TankSpotInput
{
    Vec3          self;
    Vec3          center;
    Vec3          boss;
    double        ring    = 0.0;   // 0: no boss ring
    bool          holding = false; // the boss is attacking this tank
    bool          main    = false; // this tank pulls and holds the boss
    std::uint32_t slot    = 0U;
    bool          luring  = false; // state from the previous call
};

struct TankSpotResult
{
    Vec3 spot;
    bool luring = false;
};

// The tank's spot: the main tank without the boss closes to the pull range; holding it,
// the tank stands one approach past the ring so the boss walks onto it; on the ring it stands a gap
// outside the boss. The other tank stands beside, offset by an angle.
[[nodiscard]] TankSpotResult TankSpot(const TankSpotInput& input) noexcept;

// The boss is placed: on the ring within tolerance (any position without a ring).
[[nodiscard]] bool BossPlaced(const Vec3& center, double ring, const Vec3& boss) noexcept;
// The damage gate: false until a tank has held the placed boss kDpsOpenMillis, or the fight has run
// kDpsOpenFallbackMillis since the fight started. Both clocks, and the opening, reset while no fight is on
// (the gate stays shut then). Once open it stays open for that boss. A zero boss id is open.
[[nodiscard]] bool UpdateBossGate(Memory& memory, std::uint64_t nowMillis, std::uint32_t bossId, bool tankHoldsPlacedBoss, bool fightOn) noexcept;

} // namespace bahamut::map::trust
