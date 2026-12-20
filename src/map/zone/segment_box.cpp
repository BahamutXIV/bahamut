#include "zone/segment_box.h"

#include <algorithm>
#include <utility>

namespace bahamut::map
{

bool InStrictRange(double value, double first, double second)
{
    return (first < value && value < second) || (first > value && value > second);
}

std::optional<double> SegmentCrossesBoxInterior(
    double            previousX,
    double            previousZ,
    double            x,
    double            z,
    const SegmentBox& box)
{
    const double xMin = std::min(box.x1, box.x2);
    const double xMax = std::max(box.x1, box.x2);
    const double zMin = std::min(box.z1, box.z2);
    const double zMax = std::max(box.z1, box.z2);

    double tEnter = 0.0;
    double tExit  = 1.0;

    const double dx = x - previousX;
    if (dx == 0.0)
    {
        if (!(xMin < previousX && previousX < xMax))
        {
            return std::nullopt;
        }
    }
    else
    {
        double t1 = (xMin - previousX) / dx;
        double t2 = (xMax - previousX) / dx;
        if (t1 > t2)
        {
            std::swap(t1, t2);
        }
        tEnter = std::max(tEnter, t1);
        tExit  = std::min(tExit, t2);
    }

    const double dz = z - previousZ;
    if (dz == 0.0)
    {
        if (!(zMin < previousZ && previousZ < zMax))
        {
            return std::nullopt;
        }
    }
    else
    {
        double t1 = (zMin - previousZ) / dz;
        double t2 = (zMax - previousZ) / dz;
        if (t1 > t2)
        {
            std::swap(t1, t2);
        }
        tEnter = std::max(tEnter, t1);
        tExit  = std::min(tExit, t2);
    }

    if (tEnter >= tExit)
    {
        return std::nullopt;
    }

    return tEnter;
}

} // namespace bahamut::map
