#include "ai/trust/trust_encounter.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace bahamut::map::trust
{

namespace
{

constexpr double kPi            = std::numbers::pi;
constexpr double kSafePointTrim = 0.35; // weight of the distance from the preferred spot
constexpr double kReachSlack    = 0.05; // straight-line clearance may fall this short of the distance
constexpr double kRingPhase     = 0.2;  // each search ring is rotated so the candidates do not line up

[[nodiscard]] double SegmentDistance(double px, double pz, double ax, double az, double bx, double bz) noexcept
{
    const double dx   = bx - ax;
    const double dz   = bz - az;
    const double len2 = dx * dx + dz * dz;
    double       t    = len2 <= 0.0 ? 0.0 : ((px - ax) * dx + (pz - az) * dz) / len2;
    t                 = std::clamp(t, 0.0, 1.0);
    return std::hypot(px - (ax + t * dx), pz - (az + t * dz));
}

[[nodiscard]] double CircleClearance(const Hazard& hazard, double x, double z) noexcept
{
    const double d = std::hypot(x - hazard.a.x, z - hazard.a.z);
    if (hazard.innerRadius > 0.0 && hazard.innerRadius < hazard.radius)
    {
        if (d > hazard.radius)
        {
            return d - hazard.radius;
        }
        if (d < hazard.innerRadius)
        {
            return hazard.innerRadius - d;
        }
        return -std::min(hazard.radius - d, d - hazard.innerRadius);
    }
    return d - hazard.radius;
}

[[nodiscard]] double ConeClearance(const Hazard& hazard, double x, double z) noexcept
{
    if (hazard.halfAngle >= kPi)
    {
        return CircleClearance(hazard, x, z);
    }
    const double dx   = x - hazard.a.x;
    const double dz   = z - hazard.a.z;
    const double d    = std::hypot(dx, dz);
    const double diff = d < 1e-9 ? 0.0 : std::abs(std::remainder(std::atan2(dx, dz) - hazard.facing, 2.0 * kPi));

    if (diff <= hazard.halfAngle)
    {
        if (d > hazard.radius)
        {
            return d - hazard.radius;
        }
        const double toSide = hazard.halfAngle - diff < kPi / 2.0 ? d * std::sin(hazard.halfAngle - diff) : d;
        return -std::min(hazard.radius - d, toSide);
    }

    double best = std::numeric_limits<double>::max();
    for (const double edge : { hazard.facing - hazard.halfAngle, hazard.facing + hazard.halfAngle })
    {
        const double ex = hazard.a.x + std::sin(edge) * hazard.radius;
        const double ez = hazard.a.z + std::cos(edge) * hazard.radius;
        best            = std::min(best, SegmentDistance(x, z, hazard.a.x, hazard.a.z, ex, ez));
    }
    return best;
}

[[nodiscard]] Vec3 Offset(const Vec3& origin, double angle, double radius, double y) noexcept
{
    return Vec3{ origin.x + std::sin(angle) * radius, y, origin.z + std::cos(angle) * radius };
}

} // namespace

double HazardClearance(const Hazard& hazard, double x, double z) noexcept
{
    switch (hazard.shape)
    {
        case HazardShape::Line:
            return SegmentDistance(x, z, hazard.a.x, hazard.a.z, hazard.b.x, hazard.b.z) - hazard.radius;
        case HazardShape::Cone:
            return ConeClearance(hazard, x, z);
        case HazardShape::Circle:
        default:
            return CircleClearance(hazard, x, z);
    }
}

std::vector<Hazard> ActiveHazards(const std::vector<Hazard>& hazards, std::uint64_t nowMillis)
{
    std::vector<Hazard> active;
    for (const Hazard& hazard : hazards)
    {
        if (nowMillis <= hazard.endsAtMillis + kHazardGraceMillis)
        {
            active.push_back(hazard);
        }
    }
    return active;
}

double HazardsClearance(const std::vector<Hazard>& hazards, const Vec3& position) noexcept
{
    double best = std::numeric_limits<double>::max();
    for (const Hazard& hazard : hazards)
    {
        if (hazard.heightBand > 0.0 && std::abs(position.y - hazard.a.y) > hazard.heightBand / 2.0)
        {
            continue;
        }
        best = std::min(best, HazardClearance(hazard, position.x, position.z));
    }
    return best;
}

bool InsideHazard(const std::vector<Hazard>& hazards, const Vec3& position) noexcept
{
    return HazardsClearance(hazards, position) < kInsideHazardClearance;
}

std::optional<Vec3> FindSafePoint(const Vec3& position, const Vec3& preferred, const std::vector<Hazard>& hazards, const Arena& arena, const Terrain& terrain)
{
    std::optional<Vec3> best;
    double              bestScore = std::numeric_limits<double>::max();

    const auto consider = [&](const Vec3& candidate)
    {
        if (arena.bounded && HorizontalDistance(candidate, arena.center) > arena.radius - kArenaEdgeMargin)
        {
            return;
        }
        if (HazardsClearance(hazards, candidate) < kHazardMargin)
        {
            return;
        }
        const double score = HorizontalDistance(position, candidate) + kSafePointTrim * HorizontalDistance(candidate, preferred);
        if (score >= bestScore)
        {
            return;
        }
        Vec3 point = candidate;
        if (terrain.standable)
        {
            const std::optional<Vec3> snapped = terrain.standable(candidate);
            if (!snapped.has_value() || HorizontalDistance(*snapped, candidate) > kSafePointSnapSlack ||
                HazardsClearance(hazards, *snapped) < kHazardMargin)
            {
                return;
            }
            point = *snapped;
        }
        // A point across a gap or on another mesh island is no escape.
        if (terrain.clearanceTowards && terrain.clearanceTowards(position, point) < HorizontalDistance(position, point) - kReachSlack)
        {
            return;
        }
        best      = point;
        bestScore = score;
    };

    consider(preferred);
    for (int ring = 1; ring <= kHazardSearchRings; ++ring)
    {
        for (int i = 0; i < kHazardSearchAngles; ++i)
        {
            const double angle = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(kHazardSearchAngles) + static_cast<double>(ring) * kRingPhase;
            consider(Offset(position, angle, static_cast<double>(ring) * kHazardSearchStep, position.y));
        }
    }
    return best;
}

Vec3 AvoidHazards(const Vec3& spot, const Vec3& position, const std::vector<Hazard>& hazards, const Arena& arena, const Terrain& terrain)
{
    if (hazards.empty() || HazardsClearance(hazards, spot) >= kHazardMargin)
    {
        return spot;
    }
    return FindSafePoint(position, spot, hazards, arena, terrain).value_or(spot);
}

bool CastWouldBeCaught(const std::vector<Hazard>& hazards, const Vec3& position, std::uint64_t nowMillis, std::uint32_t castMillis) noexcept
{
    if (castMillis == 0U)
    {
        return false;
    }
    const std::uint64_t done = nowMillis + castMillis + kCastCaughtMarginMillis;
    return std::any_of(hazards.begin(), hazards.end(), [&](const Hazard& hazard)
                       {
                           return hazard.endsAtMillis <= done &&
                                  !(hazard.heightBand > 0.0 && std::abs(position.y - hazard.a.y) > hazard.heightBand / 2.0) &&
                                  HazardClearance(hazard, position.x, position.z) < kHazardMargin;
                       });
}

Vec3 OutwardDirection(const Vec3& center, const Vec3* boss, const Vec3& self) noexcept
{
    double dx = 1.0;
    double dz = 0.0;
    if (boss != nullptr && HorizontalDistance(*boss, center) > 1.0)
    {
        dx = boss->x - center.x;
        dz = boss->z - center.z;
    }
    else if (HorizontalDistance(self, center) > 1.0)
    {
        dx = self.x - center.x;
        dz = self.z - center.z;
    }
    const double len = std::hypot(dx, dz);
    return Vec3{ dx / len, 0.0, dz / len };
}

Vec3 StackSpot(const Vec3& center, const Vec3* boss, std::uint32_t slot, double y) noexcept
{
    double sx = center.x;
    double sz = center.z;
    if (boss != nullptr && HorizontalDistance(*boss, center) > 2.0)
    {
        const Vec3 u = OutwardDirection(center, boss, center);
        sx -= u.x * kStackOffset;
        sz -= u.z * kStackOffset;
    }
    const double angle  = static_cast<double>(slot) * kGoldenAngle;
    const double radius = kStackMinRadius + static_cast<double>(slot % 3U) * (kStackSpread - kStackMinRadius) / 2.0;
    return Offset(Vec3{ sx, y, sz }, angle, radius, y);
}

Vec3 RetreatSpot(const Vec3& center, const Vec3& self, double radius, std::uint32_t slot) noexcept
{
    const double angle = HorizontalDistance(self, center) > 1.5 ? std::atan2(self.x - center.x, self.z - center.z) : static_cast<double>(slot) * kGoldenAngle;
    return Offset(center, angle, radius, self.y);
}

std::optional<Vec3> MeleeSongSpot(const std::vector<Vec3>& melee, double y) noexcept
{
    if (melee.empty())
    {
        return std::nullopt;
    }
    double sx = 0.0;
    double sz = 0.0;
    for (const Vec3& point : melee)
    {
        sx += point.x;
        sz += point.z;
    }
    const double count = static_cast<double>(melee.size());
    return Vec3{ sx / count, y, sz / count };
}

Vec3 GatherSpot(const Vec3& healer, std::uint32_t slot, double y) noexcept
{
    return Offset(healer, static_cast<double>(slot) * kGoldenAngle, kGatherSpread, y);
}

TankSpotResult TankSpot(const TankSpotInput& input) noexcept
{
    const Vec3   u      = OutwardDirection(input.center, &input.boss, input.self);
    const double bossR  = HorizontalDistance(input.boss, input.center);
    const double y      = input.self.y;
    bool         luring = input.luring;

    if (input.main && !input.holding)
    {
        if (HorizontalDistance(input.self, input.boss) <= kPullRange)
        {
            return { input.self, false }; // in reach: Flash or Provoke from here
        }
        const double r = std::max(0.5, bossR - kPullRange + 1.0);
        return { Vec3{ input.center.x + u.x * r, y, input.center.z + u.z * r }, false };
    }

    if (input.holding && input.ring > 0.0)
    {
        const double off = bossR - input.ring;
        if (std::abs(off) > kRingTolerance)
        {
            luring = true;
        }
        else if (std::abs(off) < 1.0)
        {
            luring = false;
        }
        if (luring)
        {
            const double r = off < 0.0 ? input.ring + kBossApproach + 0.5 : std::max(0.5, input.ring - kBossApproach - 0.5);
            return { Vec3{ input.center.x + u.x * r, y, input.center.z + u.z * r }, true };
        }
    }
    else
    {
        luring = false;
    }

    const double side  = input.holding ? 0.0 : (input.slot % 2U == 0U ? kOffTankAngle : -kOffTankAngle);
    const double angle = std::atan2(u.x, u.z) + side;
    return { Offset(input.boss, angle, kTankGap, y), luring };
}

bool BossPlaced(const Vec3& center, double ring, const Vec3& boss) noexcept
{
    return ring <= 0.0 || std::abs(HorizontalDistance(boss, center) - ring) <= kRingTolerance + 1.0;
}

bool UpdateBossGate(Memory& memory, std::uint64_t nowMillis, std::uint32_t bossId, bool tankHoldsPlacedBoss, bool fightOn) noexcept
{
    if (bossId == 0U)
    {
        return true;
    }
    if (!fightOn)
    {
        memory.gateBossId          = 0U;
        memory.gateStartMillis     = 0U;
        memory.gateHeldSinceMillis = 0U;
        memory.openedBossId        = 0U;
        return false;
    }
    if (memory.openedBossId == bossId)
    {
        return true;
    }
    if (memory.gateBossId != bossId)
    {
        memory.gateBossId          = bossId;
        memory.gateStartMillis     = nowMillis;
        memory.gateHeldSinceMillis = 0U;
    }
    if (!tankHoldsPlacedBoss)
    {
        memory.gateHeldSinceMillis = 0U;
    }
    else if (memory.gateHeldSinceMillis == 0U)
    {
        memory.gateHeldSinceMillis = nowMillis;
    }
    // A clock that moved backwards must not underflow the elapsed times.
    const auto elapsed = [nowMillis](std::uint64_t since)
    {
        return nowMillis > since ? nowMillis - since : 0U;
    };
    const bool held     = tankHoldsPlacedBoss && elapsed(memory.gateHeldSinceMillis) >= kDpsOpenMillis;
    const bool fallback = elapsed(memory.gateStartMillis) >= kDpsOpenFallbackMillis;
    if (held || fallback)
    {
        memory.openedBossId = bossId;
        return true;
    }
    return false;
}

} // namespace bahamut::map::trust
