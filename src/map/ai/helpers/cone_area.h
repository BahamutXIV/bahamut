#pragma once

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <numbers>

namespace bahamut::map
{

// A horizontal circular sector: angle is the full width, centred on the facing
// turned by rotate, both in radians. minRange cuts out the inner radius.
struct ConeArea
{
    double range    = 0.0;
    double angle    = 0.0;
    double rotate   = 0.0;
    double minRange = 0.0;
};

// XZ distance from a point, given as its offset from the apex, to the sector.
// Zero inside; a body is hit when this is within its radius.
[[nodiscard]] inline double ConeAreaGap(const ConeArea& cone, const double facing, const double dx, const double dz) noexcept
{
    const double distance = std::hypot(dx, dz);
    const double axis     = facing + cone.rotate;
    const double half     = cone.angle / 2.0;
    const double offAxis  = distance > 0.0 ? std::abs(std::remainder(std::atan2(dx, dz) - axis, 2.0 * std::numbers::pi)) : 0.0;
    if (offAxis <= half)
    {
        return std::max({ 0.0, distance - cone.range, cone.minRange - distance });
    }
    // Outside the arc the nearest point lies on a straight edge.
    double gap = std::numeric_limits<double>::infinity();
    for (const double edge : { axis - half, axis + half })
    {
        const double x     = std::sin(edge);
        const double z     = std::cos(edge);
        const double along = std::clamp(dx * x + dz * z, cone.minRange, cone.range);
        gap                = std::min(gap, std::hypot(dx - along * x, dz - along * z));
    }
    return gap;
}

} // namespace bahamut::map
