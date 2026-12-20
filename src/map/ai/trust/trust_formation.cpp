#include "ai/trust/trust_formation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace bahamut::map::trust
{

namespace
{

constexpr double kPi = std::numbers::pi;

// Leader motion and trail.
constexpr double        kTrailSpacing       = 0.4;
constexpr double        kTrailReseedJump    = 8.0;
constexpr std::size_t   kTrailKeep          = 80U; // 80 * kTrailSpacing = 32 yalms
constexpr std::uint64_t kLeaderMovingMillis = 800U;
constexpr double        kLeaderWalkSpeed    = 3.5;
constexpr double        kLeaderMinWalkSpeed = 0.3;
constexpr double        kMinStepMoved       = 0.05;
constexpr double        kSpeedMinDt         = 0.3;
constexpr double        kSpeedMaxDt         = 0.7;
constexpr double        kSpeedKeep          = 0.6;
constexpr std::uint64_t kSpeedResetMillis   = 1500U; // stood this long: the next sample starts the average
constexpr std::uint64_t kRestartTrimMillis  = 1500U; // stood this long: the next walk starts a fresh column
constexpr std::uint64_t kRerankMillis       = 1000U;
constexpr double        kFirstUpdateSeconds = 0.333;
constexpr double        kMaxUpdateSeconds   = 1.0;

// Moving layout (yalms).
constexpr double kFormationLead       = 2.3;  // the first rank trails this far behind the leader
constexpr double kFileSpacing         = 1.2;  // single file: gap between ranks
constexpr double kPairRowSpacing      = 1.5;  // two abreast: gap between rows
constexpr double kPairHalfWidth       = 0.9;  // two abreast: each side of the trail
constexpr double kSpreadLateralJitter = 0.35; // fixed per-rank sideways offset, up to this each way
constexpr double kSpreadBackJitter    = 0.3;  // and fore/aft, so ranks run staggered, not in neat lines
constexpr double kWallMargin          = 0.5;  // a place is kept this far off walls and mesh edges
constexpr double kSqueezeBackoffLeft  = 0.4;  // a place pulled in from the side drops back by this much
constexpr double kSqueezeBackoffRight = 0.9;  // per yalm pulled in (unequal, so a pair does not merge)
constexpr double kSideRoomEpsilon     = 0.1;
constexpr double kSideRoomMin         = 0.05; // lateral offsets below this stay on the trail

constexpr std::array<double, 7> kFanBack{ 2.0, 2.0, 3.4, 3.6, 3.6, 5.0, 5.0 };
constexpr std::array<double, 7> kFanLateral{ -1.4, 1.4, 0.0, -2.6, 2.6, -1.3, 1.3 };

// Width measurement (whole walkable width across the trail).
constexpr std::uint64_t         kWidthSampleMillis = 500U;
constexpr double                kWidthRay          = 4.0; // each side
constexpr double                kWidthAhead        = 2.5; // moving: also measured this far ahead of the leader
constexpr std::array<double, 2> kWidthBehind{ 3.0, 6.0 }; // and this far back along the trail
constexpr double                kAheadMinExtra    = 0.5;  // clear ahead beyond the margin before the lookahead counts
constexpr double                kSingleEnter      = 2.0;  // narrower than this: single file
constexpr double                kPairEnter        = 2.6;  // single file widens to pairs from this
constexpr double                kFanEnter         = 4.6;  // pairs fan out from this
constexpr double                kFanExit          = 3.6;  // a fan collapses to pairs below this
constexpr double                kSpreadNarrowRate = 1.5;  // layout blend per second when squeezing in
constexpr double                kSpreadWidenRate  = 0.9;  // and when fanning out
constexpr double                kExtendProbe      = 12.0;
constexpr int                   kWidenVotesNeeded = 2;

constexpr double kArriveDistance       = 0.3;
constexpr double kCatchUpStart         = 3.0; // further behind its place than this: run even if the leader walks
constexpr double kCatchUpStop          = 1.0;
constexpr double kLeaderTooClose       = 1.5;  // the leader walked back into the trust: stop instead of circling it
constexpr double kStartStaggerSeconds  = 0.12; // per rank, after the leader sets off
constexpr double kSettleStaggerSeconds = 0.15; // per rank, after the leader stops
constexpr double kSettleDelaySeconds   = 0.6;
constexpr double kStartJitterMax       = 0.1;
constexpr double kSettleJitterMax      = 0.2;

// Idle arcs, by idle slot: angle from the leader's facing, radius. 0-1 flank, 2-6 behind.
constexpr std::array<double, 7> kIdleAngles{ 1.83, -1.83, 2.53, -2.53, kPi, 2.79, -2.79 };
constexpr std::array<double, 7> kIdleRadii{ 2.3, 2.3, 2.7, 2.7, 3.1, 4.4, 4.4 };
constexpr double                kIdleAngleJitter     = 0.14;
constexpr double                kIdleRadiusJitter    = 0.25;
constexpr double                kIdleFaceJitter      = 0.3;
constexpr double                kIdleFaceOutward     = 0.25;
constexpr double                kIdleFaceSideMin     = 1.0;
constexpr double                kIdleSpreadMin       = 0.75; // the arcs need open ground
constexpr double                kIdleSnapSlack       = 0.5;
constexpr double                kIdleMaxDy           = 2.5;
constexpr double                kFormationReanchor   = 0.75;
constexpr double                kReanchorTurn        = 1.0;
constexpr double                kFormationTolerance  = 0.75;
constexpr double                kIdleRunDistance     = 6.0;
constexpr int                   kFlankIdleSlots      = 2;
constexpr double                kIdleArriveTolerance = 0.25;
constexpr double                kIdleStopRing        = 0.1;

// Spacing check cadence and the time after which an unreachable step is dropped.
constexpr std::uint64_t kSeparateCheckMillis = 500U;
constexpr std::uint64_t kAdjustGiveUpMillis  = 2500U; // without kAdjustProgress yalms of progress
constexpr double        kAdjustProgress      = 0.5;
constexpr double        kStandRing           = 0.5;
constexpr double        kNoNavmeshWidth      = 2.0 * kWidthRay;

constexpr std::uint8_t kMoveWalk = 1U;
constexpr std::uint8_t kMoveRun  = 2U;

[[nodiscard]] double Xz(const Vec3& a, const Vec3& b) noexcept
{
    return std::hypot(b.x - a.x, b.z - a.z);
}

[[nodiscard]] double Dist3(const Vec3& a, const Vec3& b) noexcept
{
    return std::hypot(std::hypot(b.x - a.x, b.y - a.y), b.z - a.z);
}

[[nodiscard]] double SecondsBetween(std::uint64_t earlier, std::uint64_t later) noexcept
{
    return later > earlier ? static_cast<double>(later - earlier) / 1000.0 : 0.0;
}

// A fixed per-member delay in [0, max) seconds.
[[nodiscard]] double Jitter(std::uint32_t actorId, double max) noexcept
{
    const std::uint32_t mixed = actorId * 37U + 11U;
    return max * static_cast<double>(mixed % 10U) / 10.0;
}

// A deterministic draw in [0, 1) per member, idle anchor and draw index.
[[nodiscard]] double UnitRandom(std::uint32_t actorId, std::uint32_t anchorSerial, std::uint32_t index) noexcept
{
    const std::uint32_t seed = (actorId * 2654435761U) ^ (anchorSerial * 7919U);
    std::uint64_t       x    = static_cast<std::uint64_t>(seed) + 0x9E3779B97F4A7C15ULL * (static_cast<std::uint64_t>(index) + 1U);
    x                        = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    x                        = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
    x                        = x ^ (x >> 31U);
    return static_cast<double>(x >> 11U) / 9007199254740992.0;
}

// Walkable distance from origin along a unit direction, capped at maxDist; open ground without terrain.
[[nodiscard]] double Clear(const Terrain& terrain, const Vec3& origin, double dirX, double dirZ, double maxDist)
{
    if (!terrain.clearanceTowards || maxDist <= 0.0)
    {
        return maxDist;
    }
    const Vec3 to{ origin.x + dirX * maxDist, origin.y, origin.z + dirZ * maxDist };
    return std::clamp(terrain.clearanceTowards(origin, to), 0.0, maxDist);
}

[[nodiscard]] Vec3 Ground(const Terrain& terrain, const Vec3& point)
{
    if (terrain.standable)
    {
        if (const auto snapped = terrain.standable(point); snapped.has_value())
        {
            return *snapped;
        }
    }
    return point;
}

// True once the trust has gone kAdjustGiveUpMillis without moving kAdjustProgress yalms.
[[nodiscard]] bool Stalled(Vec3& anchor, std::uint64_t& since, const Vec3& position, std::uint64_t nowMillis) noexcept
{
    if (Xz(anchor, position) >= kAdjustProgress)
    {
        anchor = position;
        since  = nowMillis;
        return false;
    }
    return nowMillis > since + kAdjustGiveUpMillis;
}

[[nodiscard]] double SignOf(double value) noexcept
{
    return value < 0.0 ? -1.0 : (value > 0.0 ? 1.0 : 0.0);
}

} // namespace

void Formation::Update(
    const std::uint64_t             nowMillis,
    const LeaderSample&             leader,
    const std::vector<RosterTrust>& roster,
    const bool                      hasNavmesh,
    const Terrain&                  terrain)
{
    if (hasUpdated_ && nowMillis == lastUpdateMillis_)
    {
        return;
    }
    const double dt   = !hasUpdated_ ? kFirstUpdateSeconds : std::min(kMaxUpdateSeconds, SecondsBetween(lastUpdateMillis_, nowMillis));
    hasUpdated_       = true;
    lastUpdateMillis_ = nowMillis;
    leader_           = leader;

    const auto sameRoster = [&]
    {
        return roster.size() == roster_.size() &&
               std::equal(roster.begin(), roster.end(), roster_.begin(), [](const RosterTrust& a, const RosterTrust& b)
                          {
                              return a.actorId == b.actorId && a.role == b.role;
                          });
    };
    if (!sameRoster())
    {
        roster_          = roster;
        nextRanksMillis_ = 0U;
    }

    Track(nowMillis, leader.position);
    const bool moving = LeaderMoving(nowMillis);
    if (moving && !wasMoving_)
    {
        startedMovingMillis_ = nowMillis;
        // After a real stop the column starts fresh from where the leader stood: the old trail may
        // lead the other way.
        if (hasStopped_ && nowMillis - stoppedSinceMillis_ >= kRestartTrimMillis && trail_.size() > 1U)
        {
            trail_.erase(trail_.begin(), trail_.end() - 1);
        }
    }
    else if (!moving && wasMoving_)
    {
        hasStopped_         = true;
        stoppedSinceMillis_ = nowMillis;
    }
    wasMoving_ = moving;

    AddTrail(leader.position);

    if (nowMillis >= nextRanksMillis_)
    {
        Rerank(nowMillis);
    }
    if (nowMillis >= nextSampleMillis_)
    {
        SampleWidth(nowMillis, moving, hasNavmesh, terrain);
    }

    const double target = static_cast<double>(static_cast<int>(mode_)) * 0.5;
    if (spread_ > target)
    {
        spread_ = std::max(target, spread_ - kSpreadNarrowRate * dt);
    }
    else if (spread_ < target)
    {
        spread_ = std::min(target, spread_ + kSpreadWidenRate * dt);
    }
}

void Formation::Track(const std::uint64_t nowMillis, const Vec3& position)
{
    if (!hasLastPosition_ || Dist3(lastPosition_, position) > kTrailReseedJump)
    {
        hasLastPosition_    = true;
        lastPosition_       = position;
        lastPositionMillis_ = nowMillis;
        speed_              = 0.0;
        return;
    }
    const double moved = Xz(lastPosition_, position);
    if (moved < kMinStepMoved)
    {
        return;
    }
    // Clamped: after standing still the gap since the last change is long, which is not walking speed.
    const double dt    = std::clamp(SecondsBetween(lastPositionMillis_, nowMillis), kSpeedMinDt, kSpeedMaxDt);
    const double speed = moved / dt;
    // Smoothed: the bursty position updates make single samples noisy.
    const bool fresh    = speed_ <= 0.0 || !hasMoved_ || nowMillis - lastMovedMillis_ > kSpeedResetMillis;
    speed_              = fresh ? speed : speed_ * kSpeedKeep + speed * (1.0 - kSpeedKeep);
    lastPosition_       = position;
    lastPositionMillis_ = nowMillis;
    lastMovedMillis_    = nowMillis;
    hasMoved_           = true;
}

void Formation::AddTrail(const Vec3& position)
{
    if (trail_.empty() || Dist3(trail_.back(), position) > kTrailReseedJump)
    {
        // First sight or a teleport: a fresh column.
        trail_.clear();
        trail_.push_back(position);
        return;
    }
    if (Dist3(trail_.back(), position) >= kTrailSpacing)
    {
        trail_.push_back(position);
    }
    if (trail_.size() > kTrailKeep)
    {
        trail_.erase(trail_.begin(), trail_.begin() + static_cast<std::ptrdiff_t>(trail_.size() - kTrailKeep));
    }
}

// Role order (tank, melee, ranged, caster, healer; then summon order) gives each trust its rank in
// the moving layout; the front-line roles take the two flank idle slots.
void Formation::Rerank(const std::uint64_t nowMillis)
{
    nextRanksMillis_ = nowMillis + kRerankMillis;
    std::vector<std::size_t> order(roster_.size());
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        order[i] = i;
    }
    std::stable_sort(order.begin(), order.end(), [this](std::size_t a, std::size_t b)
                     {
                         return static_cast<int>(roster_[a].role) < static_cast<int>(roster_[b].role);
                     });

    ranks_.clear();
    idleSlots_.clear();
    int front = 0;
    int back  = kFlankIdleSlots;
    for (std::size_t rank = 0; rank < order.size(); ++rank)
    {
        const RosterTrust& trust  = roster_[order[rank]];
        ranks_[trust.actorId]     = static_cast<std::uint32_t>(rank);
        const bool frontLine      = trust.role == Role::Tank || trust.role == Role::Melee;
        const int  slot           = frontLine && front < kFlankIdleSlots ? front++ : back++;
        idleSlots_[trust.actorId] = slot < static_cast<int>(kIdleAngles.size()) ? slot : -1;
    }
    count_ = static_cast<std::uint32_t>(order.size());
}

// Walkable width across the leader's way: the narrowest of the width at the leader, a little ahead
// of it (while moving: squeeze before the doorway, not in it) and along the trail behind (where the
// trusts are: the fan only opens once they are through). Then the mode with hysteresis; widening
// needs two samples in a row.
void Formation::SampleWidth(
    const std::uint64_t nowMillis, const bool moving, const bool hasNavmesh, const Terrain& terrain)
{
    nextSampleMillis_ = nowMillis + kWidthSampleMillis;
    if (!hasNavmesh)
    {
        width_ = kNoNavmeshWidth;
        mode_  = FormationMode::Fan;
        return;
    }

    const Vec3& pos = leader_.position;
    double      hx  = 0.0;
    double      hz  = 0.0;
    Heading(0.0, hx, hz);
    // Right of heading is (hz, -hx).
    const double right = Clear(terrain, pos, hz, -hx, kWidthRay);
    const double left  = Clear(terrain, pos, -hz, hx, kWidthRay);
    const double ahead = Clear(terrain, pos, hx, hz, kWidthAhead + kWallMargin);
    double       width = right + left;
    if (moving && ahead > kWallMargin + kAheadMinExtra)
    {
        const double reach = ahead - kWallMargin;
        width              = std::min(width, CrossWidth(terrain, Vec3{ pos.x + hx * reach, pos.y, pos.z + hz * reach }, hx, hz));
    }
    const double trailLength = TrailLength();
    for (const double behind : kWidthBehind)
    {
        if (trailLength < behind)
        {
            break;
        }
        double     bx = 0.0;
        double     bz = 0.0;
        const Vec3 p  = At(behind, bx, bz);
        width         = std::min(width, CrossWidth(terrain, p, bx, bz));
    }
    // How far the column may extend straight back past the oldest breadcrumb.
    if (!trail_.empty())
    {
        double ex = 0.0;
        double ez = 0.0;
        BackDirection(ex, ez);
        extendClear_ = std::max(0.0, Clear(terrain, trail_.front(), ex, ez, kExtendProbe) - kWallMargin);
    }
    width_ = width;

    FormationMode want = mode_;
    switch (mode_)
    {
        case FormationMode::Fan:
            want = width < kSingleEnter ? FormationMode::SingleFile : (width < kFanExit ? FormationMode::TwoWide : FormationMode::Fan);
            break;
        case FormationMode::TwoWide:
            want = width >= kFanEnter ? FormationMode::Fan : (width < kSingleEnter ? FormationMode::SingleFile : FormationMode::TwoWide);
            break;
        case FormationMode::SingleFile:
            want = width >= kFanEnter ? FormationMode::Fan : (width >= kPairEnter ? FormationMode::TwoWide : FormationMode::SingleFile);
            break;
    }
    if (static_cast<int>(want) > static_cast<int>(mode_) && ++widenVotes_ < kWidenVotesNeeded)
    {
        return;
    }
    widenVotes_ = 0;
    mode_       = want;
}

double Formation::CrossWidth(const Terrain& terrain, const Vec3& point, const double headingX, const double headingZ) const
{
    return Clear(terrain, point, headingZ, -headingX, kWidthRay) + Clear(terrain, point, -headingZ, headingX, kWidthRay);
}

double Formation::TrailLength() const
{
    Vec3   prev   = leader_.position;
    double length = 0.0;
    for (auto it = trail_.rbegin(); it != trail_.rend(); ++it)
    {
        length += Xz(prev, *it);
        prev = *it;
    }
    return length;
}

Vec3 Formation::At(const double arc, double& headingX, double& headingZ) const
{
    Heading(arc, headingX, headingZ);
    return PointAt(arc);
}

// Past the oldest breadcrumb the column continues straight back, as far as the ground allows.
Vec3 Formation::PointAt(const double arc) const
{
    Vec3   prev = leader_.position;
    double left = std::max(0.0, arc);
    for (auto it = trail_.rbegin(); it != trail_.rend(); ++it)
    {
        const double d = Xz(prev, *it);
        if (d >= left && d > 0.001)
        {
            const double t = left / d;
            return Vec3{ prev.x + t * (it->x - prev.x), prev.y + t * (it->y - prev.y), prev.z + t * (it->z - prev.z) };
        }
        left -= d;
        prev = *it;
    }
    left      = std::min(left, extendClear_);
    double bx = 0.0;
    double bz = 0.0;
    BackDirection(bx, bz);
    return Vec3{ prev.x + bx * left, prev.y, prev.z + bz * left };
}

// Direction of travel at `arc` behind the leader, smoothed over two yalms of trail so sideways
// places do not swing on every step.
void Formation::Heading(const double arc, double& headingX, double& headingZ) const
{
    const Vec3   front = PointAt(std::max(0.0, arc - 1.0));
    const Vec3   rear  = PointAt(arc + 1.0);
    const double dx    = front.x - rear.x;
    const double dz    = front.z - rear.z;
    const double len   = std::hypot(dx, dz);
    if (len < 0.3)
    {
        headingX = std::sin(leader_.rotation);
        headingZ = std::cos(leader_.rotation);
        return;
    }
    headingX = dx / len;
    headingZ = dz / len;
}

// Pointing backwards from the oldest breadcrumb: away from the next one, or behind the leader's
// facing when there is no trail yet.
void Formation::BackDirection(double& backX, double& backZ) const
{
    const Vec3* oldest = trail_.empty() ? &leader_.position : &trail_.front();
    const Vec3* next   = trail_.size() > 1U ? &trail_[1] : (trail_.empty() ? nullptr : &leader_.position);
    if (next != nullptr)
    {
        const double dx  = oldest->x - next->x;
        const double dz  = oldest->z - next->z;
        const double len = std::hypot(dx, dz);
        if (len > 0.1)
        {
            backX = dx / len;
            backZ = dz / len;
            return;
        }
    }
    backX = -std::sin(leader_.rotation);
    backZ = -std::cos(leader_.rotation);
}

void Formation::Layout(const std::uint32_t rank, double& back, double& lateral) const
{
    const auto r = static_cast<int>(rank);
    const auto n = static_cast<int>(count_);
    // Single file.
    const double b0 = kFormationLead + static_cast<double>(r) * kFileSpacing;
    const double l0 = 0.0;
    // Two abreast; an odd one out at the end walks in the middle.
    double b1 = kFormationLead + static_cast<double>(r / 2) * kPairRowSpacing;
    double l1 = (r == n - 1 && n % 2 == 1) ? 0.0 : (r % 2 == 0 ? -kPairHalfWidth : kPairHalfWidth);
    // Wedge.
    double b2 = kFormationLead;
    double l2 = 0.0;
    if (n > 1)
    {
        const auto i = static_cast<std::size_t>(std::min(r, static_cast<int>(kFanBack.size()) - 1));
        b2           = kFanBack[i];
        l2           = kFanLateral[i];
    }

    // A fixed per-rank stagger on pairs and wedge (none in single file), faded in with the blend so
    // a column stays a clean column.
    const double jl = kSpreadLateralJitter * static_cast<double>(((r * 7 + 3) % 5) - 2) / 2.0;
    const double jb = kSpreadBackJitter * static_cast<double>(((r * 3 + 1) % 5) - 2) / 2.0;
    b1 += jb;
    l1 += jl;
    b2 += jb;
    l2 += jl;

    if (spread_ <= 0.5)
    {
        const double t = spread_ / 0.5;
        back           = b0 + (b1 - b0) * t;
        lateral        = l0 + (l1 - l0) * t;
    }
    else
    {
        const double t = (spread_ - 0.5) / 0.5;
        back           = b1 + (b2 - b1) * t;
        lateral        = l1 + (l2 - l1) * t;
    }
}

// How far (up to |lateral|) one can stand to the side of the trail point, keeping kWallMargin off
// walls. Right of heading (hx, hz) is (hz, -hx) for a positive lateral.
double Formation::SideRoom(
    const Terrain& terrain, const Vec3& point, const double headingX, const double headingZ, const double lateral) const
{
    const double s    = SignOf(lateral);
    const double want = std::abs(lateral);
    const double dist = Clear(terrain, point, headingZ * s, -headingX * s, want + kWallMargin);
    return std::max(0.0, std::min(want, dist - kWallMargin));
}

Vec3 Formation::MovingSlot(const std::uint32_t rank, const Terrain& terrain, double& radius) const
{
    double back    = 0.0;
    double lateral = 0.0;
    Layout(rank, back, lateral);
    radius = std::hypot(back, lateral);

    double hx = 0.0;
    double hz = 0.0;
    Vec3   p  = At(back, hx, hz);
    if (std::abs(lateral) > kSideRoomMin)
    {
        const double side = std::abs(lateral);
        double       got  = SideRoom(terrain, p, hx, hz, lateral);
        if (got < side - kSideRoomEpsilon)
        {
            // Squeezed by a wall: tuck in behind instead of beside.
            back += (side - got) * (lateral < 0.0 ? kSqueezeBackoffLeft : kSqueezeBackoffRight);
            p   = At(back, hx, hz);
            got = SideRoom(terrain, p, hx, hz, lateral);
        }
        const double s = SignOf(lateral) * got;
        p              = Vec3{ p.x + hz * s, p.y, p.z - hx * s };
    }
    return Ground(terrain, p);
}

Vec3 Formation::IdlePoint(
    const std::uint32_t actorId, const TrustState& state, const Vec3& columnSlot, const Terrain& terrain) const
{
    const auto slotIt = idleSlots_.find(actorId);
    const int  slot   = slotIt == idleSlots_.end() ? -1 : slotIt->second;
    if (spread_ >= kIdleSpreadMin && slot >= 0)
    {
        const auto   s      = static_cast<std::size_t>(slot);
        const double jitA   = UnitRandom(actorId, state.anchorSerial, 0U) * 2.0 - 1.0;
        const double jitR   = UnitRandom(actorId, state.anchorSerial, 1U) * 2.0 - 1.0;
        const double angle  = leader_.rotation + kIdleAngles[s] + jitA * kIdleAngleJitter;
        const double radius = kIdleRadii[s] + jitR * kIdleRadiusJitter;
        const double dx     = std::sin(angle);
        const double dz     = std::cos(angle);
        const Vec3&  from   = leader_.position;
        if (Clear(terrain, from, dx, dz, radius + kWallMargin) >= radius + kWallMargin - 0.05)
        {
            const Vec3 want{ from.x + dx * radius, from.y, from.z + dz * radius };
            Vec3       point = want;
            bool       ok    = true;
            if (terrain.standable)
            {
                const auto snapped = terrain.standable(want);
                ok                 = snapped.has_value() && Xz(*snapped, want) <= kIdleSnapSlack &&
                                     std::abs(snapped->y - from.y) < kIdleMaxDy;
                if (snapped.has_value())
                {
                    point = *snapped;
                }
            }
            if (ok)
            {
                return point;
            }
        }
    }
    return columnSlot;
}

// Turn to about the leader's facing; flank slots a little outward.
double Formation::FaceYaw(const std::uint32_t actorId, const TrustState& state, const Vec3& at) const
{
    double turn = (UnitRandom(actorId, state.anchorSerial, 0U) * 2.0 - 1.0) * kIdleFaceJitter;
    // Which side of the leader the trust stands on: right of facing (cos r, -sin r) is positive.
    const double dx   = at.x - leader_.position.x;
    const double dz   = at.z - leader_.position.z;
    const double side = dx * std::cos(leader_.rotation) - dz * std::sin(leader_.rotation);
    if (std::abs(side) > kIdleFaceSideMin)
    {
        turn += SignOf(side) * kIdleFaceOutward;
    }
    return std::remainder(leader_.rotation + turn, 2.0 * kPi);
}

MoveGoal Formation::StandGoal(const FollowTrust& trust, const TrustState& state, const bool leaderMoving)
{
    MoveGoal goal{ trust.position, kStandRing, kMoveWalk, 0U };
    if (state.hasFace && !leaderMoving)
    {
        goal.hasFaceRotation = true;
        goal.faceRotation    = state.faceYaw;
    }
    return goal;
}

void Formation::Follow(
    const std::uint64_t               nowMillis,
    const FollowTrust&                trust,
    const std::vector<FormationPeer>& peers,
    const Terrain&                    terrain)
{
    TrustState& state = trusts_[trust.actorId];
    state.goal.reset();
    const double leaderDistance = Xz(trust.position, leader_.position);
    if (leaderDistance > kWarpDistance)
    {
        return;
    }

    const std::uint32_t rank   = RankOf(trust.actorId);
    const bool          moving = LeaderMoving(nowMillis);
    double              radius = 0.0;
    const Vec3          slot   = MovingSlot(rank, terrain, radius);

    if (trust.engaged)
    {
        // Heading back from a fight: straight to its place, run, no start delays.
        state.following = false;
        state.adjustDest.reset();
        state.faceOnArrive = false;
        state.hasFace      = false;
        if (moving)
        {
            state.goal = MoveGoal{ slot, kArriveDistance, kMoveRun, 0U };
        }
        else
        {
            const Vec3 idle = IdlePoint(trust.actorId, state, slot, terrain);
            state.goal      = MoveGoal{ idle, kArriveDistance, Xz(trust.position, idle) > kIdleRunDistance ? kMoveRun : kMoveWalk, 0U };
        }
        return;
    }

    if (!state.following)
    {
        // Set off once the leader is moving away past this trust's place (back ranks wait their
        // turn), a beat after the rank ahead.
        const bool start = moving && leaderDistance > radius + 0.5 &&
                           SecondsBetween(startedMovingMillis_, nowMillis) >=
                               kStartStaggerSeconds * static_cast<double>(rank) + Jitter(trust.actorId, kStartJitterMax);
        if (!start)
        {
            if (moving)
            {
                state.adjustDest.reset();
                state.faceOnArrive = false;
                state.hasFace      = false;
            }
            else if (Settle(nowMillis, trust, state, rank, slot, peers, terrain))
            {
                return;
            }
            state.goal = StandGoal(trust, state, moving);
            return;
        }
        state.following = true;
        state.adjustDest.reset();
        state.faceOnArrive = false;
        state.hasFace      = false;
        state.hasAnchor    = false;
        state.catchingUp   = false;
    }

    if (leaderDistance < kLeaderTooClose)
    {
        state.following = false;
        state.goal      = StandGoal(trust, state, moving);
        return;
    }

    const double error = Xz(trust.position, slot);
    if (error <= kArriveDistance)
    {
        if (!moving)
        {
            state.following = false;
        }
        // Caught up between two bursts of leader updates: hold and keep following.
        state.goal = StandGoal(trust, state, moving);
        return;
    }

    // Match the leader's pace; run to catch up when well behind, until nearly back in place.
    if (error > kCatchUpStart)
    {
        state.catchingUp = true;
    }
    else if (error < kCatchUpStop)
    {
        state.catchingUp = false;
    }
    const bool walk = LeaderWalking(nowMillis) && !state.catchingUp;
    state.goal      = MoveGoal{ slot, kArriveDistance, walk ? kMoveWalk : kMoveRun, 0U };
}

// Idle with the leader standing still: walk once (staggered by rank) to this trust's idle slot, face
// about where the leader faces, then keep clear of the other members. True while a goal is set.
bool Formation::Settle(
    const std::uint64_t               nowMillis,
    const FollowTrust&                trust,
    TrustState&                       state,
    const std::uint32_t               rank,
    const Vec3&                       columnSlot,
    const std::vector<FormationPeer>& peers,
    const Terrain&                    terrain) const
{
    const double stoodFor = hasMoved_ ? SecondsBetween(lastMovedMillis_, nowMillis) : 1.0e9;
    if (stoodFor < kSettleDelaySeconds + kSettleStaggerSeconds * static_cast<double>(rank) + Jitter(trust.actorId, kSettleJitterMax))
    {
        return false;
    }

    const Vec3& leaderPos = leader_.position;
    if (!state.hasAnchor || Xz(state.anchor, leaderPos) > kFormationReanchor ||
        std::abs(std::remainder(leader_.rotation - state.anchorRotation, 2.0 * kPi)) > kReanchorTurn)
    {
        state.hasAnchor      = true;
        state.anchor         = leaderPos;
        state.anchorRotation = leader_.rotation;
        state.pending        = true;
        ++state.anchorSerial;
    }
    if (state.pending && (!state.adjustDest.has_value() || state.faceOnArrive))
    {
        state.pending   = false;
        const Vec3 idle = IdlePoint(trust.actorId, state, columnSlot, terrain);
        if (Xz(trust.position, idle) > kFormationTolerance)
        {
            state.adjustDest           = idle;
            state.adjustSinceMillis    = nowMillis;
            state.adjustProgressAnchor = trust.position;
            state.faceOnArrive         = true;
            state.faceYaw              = FaceYaw(trust.actorId, state, idle);
            state.hasFace              = true;
        }
        else
        {
            state.adjustDest.reset();
            state.faceOnArrive = false;
            state.faceYaw      = FaceYaw(trust.actorId, state, trust.position);
            state.hasFace      = true;
        }
    }

    if (state.faceOnArrive && state.adjustDest.has_value())
    {
        const bool arrived = Xz(trust.position, *state.adjustDest) <= kIdleArriveTolerance;
        const bool gaveUp  = Stalled(state.adjustProgressAnchor, state.adjustSinceMillis, trust.position, nowMillis);
        if (!arrived && !gaveUp)
        {
            const double away = Xz(trust.position, *state.adjustDest);
            MoveGoal     goal{ *state.adjustDest, kIdleStopRing, away > kIdleRunDistance ? kMoveRun : kMoveWalk, 0U };
            goal.hasFaceRotation = true;
            goal.faceRotation    = state.faceYaw;
            state.goal           = goal;
            return true;
        }
        state.adjustDest.reset();
        state.faceOnArrive = false;
        state.faceYaw      = FaceYaw(trust.actorId, state, trust.position);
        state.hasFace      = true;
        return false;
    }
    return Separate(nowMillis, trust, state, rank, peers, terrain);
}

// Continues a step away from a crowding member, or on a check tick starts one. True while stepping.
bool Formation::Separate(
    const std::uint64_t               nowMillis,
    const FollowTrust&                trust,
    TrustState&                       state,
    const std::uint32_t               rank,
    const std::vector<FormationPeer>& peers,
    const Terrain&                    terrain) const
{
    if (!state.adjustDest.has_value())
    {
        if (nowMillis < state.nextSeparateMillis)
        {
            return false;
        }
        state.nextSeparateMillis = nowMillis + kSeparateCheckMillis;

        // The closest other member within kSeparationMin that this trust makes room for: a trust with
        // a higher id makes room itself instead.
        const FormationPeer* neighbor     = nullptr;
        double               bestDistance = kSeparationMin;
        for (const FormationPeer& peer : peers)
        {
            if (peer.actorId == trust.actorId || (peer.isTrust && peer.actorId > trust.actorId))
            {
                continue;
            }
            const double d = Xz(trust.position, peer.position);
            if (d < bestDistance)
            {
                neighbor     = &peer;
                bestDistance = d;
            }
        }
        if (neighbor == nullptr)
        {
            return false;
        }

        double dx = trust.position.x - neighbor->position.x;
        double dz = trust.position.z - neighbor->position.z;
        double d  = std::hypot(dx, dz);
        if (d < 0.05)
        {
            // Right on top of each other: step sideways, left or right by rank.
            const double a = trust.rotation + (rank % 2U == 0U ? kPi / 2.0 : -kPi / 2.0);
            dx             = std::sin(a);
            dz             = std::cos(a);
            d              = 1.0;
        }
        const double push = (kSeparationWant - d) / d;
        const Vec3   want{ trust.position.x + dx * push, trust.position.y, trust.position.z + dz * push };
        if (terrain.standable)
        {
            const auto snapped = terrain.standable(want);
            if (!snapped.has_value())
            {
                return false;
            }
            state.adjustDest = *snapped;
        }
        else
        {
            state.adjustDest = want;
        }
        state.adjustSinceMillis    = nowMillis;
        state.adjustProgressAnchor = trust.position;
        state.faceOnArrive         = false;
    }

    const bool arrived = Xz(trust.position, *state.adjustDest) <= kIdleArriveTolerance;
    const bool gaveUp  = Stalled(state.adjustProgressAnchor, state.adjustSinceMillis, trust.position, nowMillis);
    if (arrived || gaveUp)
    {
        state.adjustDest.reset();
        return false;
    }
    MoveGoal goal{ *state.adjustDest, kIdleStopRing, kMoveWalk, 0U };
    if (state.hasFace)
    {
        goal.hasFaceRotation = true;
        goal.faceRotation    = state.faceYaw;
    }
    state.goal = goal;
    return true;
}

void Formation::Forget(const std::uint32_t actorId)
{
    trusts_.erase(actorId);
}

std::optional<MoveGoal> Formation::GoalOf(const std::uint32_t actorId) const
{
    const auto found = trusts_.find(actorId);
    return found == trusts_.end() ? std::nullopt : found->second.goal;
}

std::uint32_t Formation::RankOf(const std::uint32_t actorId) const
{
    const auto found = ranks_.find(actorId);
    return found == ranks_.end() ? count_ : found->second;
}

std::uint32_t Formation::Count() const noexcept
{
    return count_;
}

int Formation::IdleSlotOf(const std::uint32_t actorId) const
{
    const auto found = idleSlots_.find(actorId);
    return found == idleSlots_.end() ? -1 : found->second;
}

bool Formation::LeaderMoving(const std::uint64_t nowMillis) const noexcept
{
    return hasMoved_ && nowMillis >= lastMovedMillis_ && nowMillis - lastMovedMillis_ < kLeaderMovingMillis;
}

bool Formation::LeaderWalking(const std::uint64_t nowMillis) const noexcept
{
    return LeaderMoving(nowMillis) && speed_ > kLeaderMinWalkSpeed && speed_ < kLeaderWalkSpeed;
}

FormationMode Formation::Mode() const noexcept
{
    return mode_;
}

double Formation::Spread() const noexcept
{
    return spread_;
}

double Formation::Width() const noexcept
{
    return width_;
}

double Formation::LeaderSpeed() const noexcept
{
    return speed_;
}

std::size_t Formation::TrailSize() const noexcept
{
    return trail_.size();
}

} // namespace bahamut::map::trust
