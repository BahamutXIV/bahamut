#include "zone/zone_line.h"

#include "zone/segment_box.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace bahamut::map
{
namespace
{

constexpr double kZoneLineMaxSweepDistance = 100.0;

[[nodiscard]] ZoneLineAction makeZoneChangeAction(const ZoneLine& line)
{
    return ZoneLineAction{
        ZoneLineActionKind::ZoneChange,
        line.id,
        line.destinationZoneId,
        line.spawnType,
        line.destinationX,
        line.destinationY,
        line.destinationZ,
        line.destinationRotation,
        line.lateralSpread
    };
}

} // namespace

std::span<const ZoneLine> ZoneLineRegistry::Lines() const
{
    return lines_;
}

std::size_t ZoneLineRegistry::LineCount() const
{
    return lines_.size();
}

ZoneLineAction ZoneLineRegistry::Evaluate(
    std::uint32_t sourceZoneId,
    double        x,
    double        z,
    double        y,
    bool          hasPreviousSample,
    double        previousX,
    double        previousZ) const
{
    auto found = sourceZoneToLineIndexes_.find(sourceZoneId);
    if (found == sourceZoneToLineIndexes_.end())
    {
        return {};
    }

    for (std::size_t lineIndex : found->second)
    {
        const ZoneLine& line = lines_[lineIndex];
        if (IsPointInZoneLineBounds(x, z, line.sourceBox) && IsHeightInZoneLineBand(y, line))
        {
            return makeZoneChangeAction(line);
        }
    }

    const double dx             = x - previousX;
    const double dz             = z - previousZ;
    const double maxSweepDistSq = kZoneLineMaxSweepDistance * kZoneLineMaxSweepDistance;
    if (!hasPreviousSample || (dx * dx + dz * dz) > maxSweepDistSq)
    {
        return {};
    }

    const ZoneLine* bestLine  = nullptr;
    double          bestEnter = -1.0;
    for (std::size_t lineIndex : found->second)
    {
        const ZoneLine& line = lines_[lineIndex];
        // The band is tested on the current sample, not along the segment, so a
        // band miss rejects the candidate outright.
        if (!IsHeightInZoneLineBand(y, line))
        {
            continue;
        }

        const std::optional<double> tEnter =
            SegmentCrossesBoxInterior(
                previousX,
                previousZ,
                x,
                z,
                SegmentBox{ line.sourceBox.x1, line.sourceBox.z1, line.sourceBox.x2, line.sourceBox.z2 });
        if (tEnter.has_value() && *tEnter > bestEnter)
        {
            bestLine  = &line;
            bestEnter = *tEnter;
        }
    }

    if (bestLine == nullptr)
    {
        return {};
    }

    return makeZoneChangeAction(*bestLine);
}

void ZoneLineRegistry::AddLine(ZoneLine line)
{
    const std::uint32_t sourceZoneId = line.sourceZoneId;
    const std::size_t   index        = lines_.size();
    lines_.push_back(std::move(line));
    sourceZoneToLineIndexes_[sourceZoneId].push_back(index);
}

bool ZoneLineRegistryBuildResult::Succeeded() const
{
    return registry.has_value();
}

bool IsPointInZoneLineBounds(double x, double z, const ZoneLineBox& box)
{
    return InStrictRange(x, box.x1, box.x2) && InStrictRange(z, box.z1, box.z2);
}

bool IsHeightInZoneLineBand(double y, const ZoneLine& line)
{
    if (!line.heightMin.has_value() || !line.heightMax.has_value())
    {
        return true;
    }

    const double low  = std::min(*line.heightMin, *line.heightMax);
    const double high = std::max(*line.heightMin, *line.heightMax);
    return low <= y && y <= high;
}

CharacterPosition ZoneLineLanding(const ZoneLine& line, double lateralSample)
{
    const double offset = lateralSample * line.lateralSpread;

    CharacterPosition landing;
    landing.x        = line.destinationX + std::cos(line.destinationRotation) * offset;
    landing.y        = line.destinationY;
    landing.z        = line.destinationZ - std::sin(line.destinationRotation) * offset;
    landing.rotation = line.destinationRotation;
    return landing;
}

ZoneLineRegistryBuildResult BuildZoneLineRegistry(std::span<const ZoneLine> lines)
{
    ZoneLineRegistry registry;
    for (const ZoneLine& line : lines)
    {
        registry.AddLine(line);
    }

    return { std::move(registry) };
}

} // namespace bahamut::map
