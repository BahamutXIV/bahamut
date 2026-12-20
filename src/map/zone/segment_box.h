#pragma once

#include <optional>

namespace bahamut::map
{

// Corners in either order; `z` is the world z coordinate.
struct SegmentBox
{
    double x1 = 0.000;
    double z1 = 0.000;
    double x2 = 0.000;
    double z2 = 0.000;
};

// True when `value` lies strictly between the two bounds, given in either order.
[[nodiscard]] bool InStrictRange(double value, double first, double second);

// Entry fraction in [0, 1) at which the segment first enters the open box
// interior, or nullopt when it never does.
[[nodiscard]] std::optional<double> SegmentCrossesBoxInterior(
    double            previousX,
    double            previousZ,
    double            x,
    double            z,
    const SegmentBox& box);

} // namespace bahamut::map
