#include "navigation/navmesh_provider.h"

#include <algorithm>
#include <cmath>

namespace bahamut::map
{

double NavmeshProvider::ClearanceTowards(const CharacterPosition& a, const CharacterPosition& b) const
{
    const double dx       = b.x - a.x;
    const double dz       = b.z - a.z;
    const double distance = std::hypot(dx, dz);
    if (distance <= 1e-9)
    {
        return 0.0;
    }
    return std::min(distance, Clearance(a, dx / distance, dz / distance, distance));
}

std::optional<CharacterPosition> StraightLineNavmesh::ClampStraightBattleMovement(
    const CharacterPosition& start, const CharacterPosition& end) const
{
    if (!std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(start.z) ||
        !std::isfinite(end.x) || !std::isfinite(end.y) || !std::isfinite(end.z))
    {
        return std::nullopt;
    }
    const double distance = std::hypot(end.x - start.x, end.z - start.z);
    const double height   = std::abs(end.y - start.y);
    if (height > 0.75 && (distance <= 0.001 || height / distance > 2.0))
    {
        return std::nullopt;
    }
    return end;
}

std::vector<CharacterPosition> StraightLineNavmesh::GetPath(
    const CharacterPosition& start,
    const CharacterPosition& end,
    double                   stepSize,
    std::size_t              maxPoints) const
{
    if (maxPoints == 0U)
    {
        return {};
    }

    double dx    = end.x - start.x;
    double dy    = end.y - start.y;
    double dz    = end.z - start.z;
    double total = std::max(std::sqrt(dx * dx + dz * dz), 1e-6);

    const double boundedStep = std::isfinite(stepSize) && stepSize > 0.0 ? stepSize : total;
    const double rawSteps    = std::ceil(total / boundedStep);
    std::size_t  steps       = 0;
    if (!(rawSteps >= 1.0))
    {
        steps = 1;
    }
    else if (rawSteps >= static_cast<double>(maxPoints))
    {
        steps = maxPoints;
    }
    else
    {
        steps = static_cast<std::size_t>(rawSteps);
    }
    steps = std::min(std::max<std::size_t>(steps, 1), maxPoints);

    std::vector<CharacterPosition> path;
    path.reserve(steps);
    for (std::size_t i = 1; i <= steps; ++i)
    {
        double            t = static_cast<double>(i) / static_cast<double>(steps);
        CharacterPosition point;
        point.x        = start.x + dx * t;
        point.y        = start.y + dy * t;
        point.z        = start.z + dz * t;
        point.rotation = start.rotation;
        path.push_back(point);
    }

    return path;
}

std::optional<CharacterPosition> StraightLineNavmesh::SnapToGround(
    const CharacterPosition& position) const
{
    static_cast<void>(position);
    return std::nullopt;
}

} // namespace bahamut::map
