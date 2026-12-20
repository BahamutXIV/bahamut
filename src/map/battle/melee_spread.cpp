#include "melee_spread.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace bahamut::map::battle
{

namespace
{

constexpr double kPi     = 3.14159265358979323846;
constexpr int    kPasses = 4;

[[nodiscard]] double spacing(double bodyA, double bodyB) noexcept
{
    return bodyA + bodyB + kMeleeSpreadBodyGap;
}

// Angle between two points at radii ra and rb that puts them s apart (equal-radius chord).
[[nodiscard]] double angleFor(double s, double ra, double rb) noexcept
{
    const double r = std::max(0.01, (ra + rb) * 0.5);
    return 2.0 * std::asin(std::min(1.0, s / (2.0 * r)));
}

[[nodiscard]] double clampShift(double theta, double theta0) noexcept
{
    const double shift = MeleeSpreadWrap(theta - theta0);
    return theta0 + std::clamp(shift, -kMeleeSpreadMaxShift, kMeleeSpreadMaxShift);
}

[[nodiscard]] MeleeSpreadStop At(
    double tx, double tz, std::uint32_t id, double theta0, double theta, double radius, bool rank) noexcept
{
    MeleeSpreadStop stop;
    stop.id         = id;
    stop.theta0     = theta0;
    stop.theta      = theta;
    stop.radius     = radius;
    stop.secondRank = rank;
    stop.x          = tx + radius * std::cos(theta);
    stop.z          = tz + radius * std::sin(theta);
    return stop;
}

} // namespace

double MeleeSpreadBearing(double tx, double tz, double x, double z) noexcept
{
    return std::atan2(z - tz, x - tx);
}

double MeleeSpreadWrap(double angle) noexcept
{
    const double wrapped = std::remainder(angle, 2.0 * kPi);
    return wrapped <= -kPi ? wrapped + 2.0 * kPi : wrapped;
}

std::vector<MeleeSpreadStop> SolveMeleeSpread(
    double tx, double tz, std::span<const MeleeSpreadMember> members)
{
    const std::size_t   n = members.size();
    std::vector<double> theta0(n);
    std::vector<double> theta(n);
    std::vector<double> radius(n);
    std::vector<double> weight(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        theta0[i] = theta[i] = MeleeSpreadBearing(tx, tz, members[i].x, members[i].z);
        radius[i]            = members[i].radius;
        weight[i]            = members[i].standing ? kMeleeSpreadStandingWeight : 1.0;
    }

    std::vector<std::size_t> order(n);
    for (int pass = 0; pass < kPasses && n > 1; ++pass)
    {
        std::iota(order.begin(), order.end(), 0U);
        // Around the circle; equal bearings by id, so the lower id goes the negative way.
        std::sort(
            order.begin(),
            order.end(),
            [&](std::size_t a, std::size_t b)
            {
                const double wa = MeleeSpreadWrap(theta[a]);
                const double wb = MeleeSpreadWrap(theta[b]);
                return wa != wb ? wa < wb : members[a].id < members[b].id;
            });
        const std::size_t pairs = n == 2 ? 1 : n;
        for (std::size_t k = 0; k < pairs; ++k)
        {
            const std::size_t i   = order[k];
            const std::size_t j   = order[(k + 1) % n];
            double            gap = MeleeSpreadWrap(theta[j] - theta[i]);
            if (gap < 0.0)
            {
                gap += 2.0 * kPi;
            }
            const double need = angleFor(spacing(members[i].body, members[j].body), radius[i], radius[j]);
            if (gap >= need)
            {
                continue;
            }
            const double push = need - gap;
            const double sum  = weight[i] + weight[j];
            theta[i]          = clampShift(theta[i] - push * weight[i] / sum, theta0[i]);
            theta[j]          = clampShift(theta[j] + push * weight[j] / sum, theta0[j]);
        }
    }

    std::vector<MeleeSpreadStop> stops(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        stops[i] = At(tx, tz, members[i].id, theta0[i], theta[i], radius[i], false);
    }

    // Bodies still overlapping: the one arriving (then the higher id) stands a rank out on its own line.
    for (std::size_t i = 0; i < n; ++i)
    {
        for (std::size_t j = 0; j < n; ++j)
        {
            if (i == j || stops[i].secondRank)
            {
                continue;
            }
            const double dx      = stops[i].x - stops[j].x;
            const double dz      = stops[i].z - stops[j].z;
            const double overlap = members[i].body + members[j].body;
            if (dx * dx + dz * dz >= overlap * overlap)
            {
                continue;
            }
            const bool iYields = members[i].standing != members[j].standing
                                     ? !members[i].standing
                                     : members[i].id > members[j].id;
            if (!iYields)
            {
                continue;
            }
            const double r = std::min(radius[i] + kMeleeSpreadRankStep, std::max(radius[i], members[i].maxRadius));
            stops[i]       = At(tx, tz, members[i].id, theta0[i], theta0[i], r, true);
        }
    }
    return stops;
}

} // namespace bahamut::map::battle
