#include "zone/seamless_boundary.h"

#include "zone/segment_box.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace bahamut::map
{
namespace
{

constexpr double kSeamlessMaxSweepDistance = 100.0;

enum class SeamlessBoxKind
{
    Zone1,
    Zone2,
    Merge
};

[[nodiscard]] std::optional<SeamlessBoundaryAction> resolveSeamlessBoxHit(
    const SeamlessBoundary& boundary,
    SeamlessBoxKind         kind,
    std::uint32_t           currentZoneId)
{
    if (kind == SeamlessBoxKind::Zone1)
    {
        if (currentZoneId == boundary.zoneId1)
        {
            return std::nullopt;
        }

        return SeamlessBoundaryAction{
            SeamlessBoundaryActionKind::ZoneChange,
            boundary.zoneId1,
            boundary.id
        };
    }

    if (kind == SeamlessBoxKind::Zone2)
    {
        if (currentZoneId == boundary.zoneId2)
        {
            return std::nullopt;
        }

        return SeamlessBoundaryAction{
            SeamlessBoundaryActionKind::ZoneChange,
            boundary.zoneId2,
            boundary.id
        };
    }

    return std::nullopt;
}

} // namespace

std::span<const SeamlessBoundary> SeamlessBoundaryRegistry::Boundaries() const
{
    return boundaries_;
}

std::size_t SeamlessBoundaryRegistry::BoundaryCount() const
{
    return boundaries_.size();
}

SeamlessBoundaryAction SeamlessBoundaryRegistry::Evaluate(
    std::uint32_t regionId,
    std::uint32_t currentZoneId,
    double        x,
    double        z,
    double        height,
    bool          hasPreviousSample,
    double        previousX,
    double        previousZ) const
{
    auto found = regionToBoundaryIndexes_.find(regionId);
    if (found == regionToBoundaryIndexes_.end())
    {
        return {};
    }

    // A row only speaks for the two zones it names, so stacked boxes of other
    // pairs in the same region never flip this session.
    const auto rowCoversZone = [currentZoneId](const SeamlessBoundary& boundary)
    {
        return currentZoneId == boundary.zoneId1 || currentZoneId == boundary.zoneId2;
    };

    bool pointSettled = false;
    for (std::size_t boundaryIndex : found->second)
    {
        const SeamlessBoundary& boundary = boundaries_[boundaryIndex];
        if (!rowCoversZone(boundary))
        {
            continue;
        }

        constexpr std::array<SeamlessBoxKind, 3> kBoxPriority = {
            SeamlessBoxKind::Zone1,
            SeamlessBoxKind::Zone2,
            SeamlessBoxKind::Merge
        };
        for (const SeamlessBoxKind kind : kBoxPriority)
        {
            const SeamlessBoundaryBox& box = kind == SeamlessBoxKind::Zone1 ? boundary.zone1Box
                                             : kind == SeamlessBoxKind::Zone2
                                                 ? boundary.zone2Box
                                                 : boundary.mergeBox;
            if (!IsPointInSeamlessBounds(x, z, box) || !IsHeightInSeamlessBand(height, box))
            {
                continue;
            }

            const std::optional<SeamlessBoundaryAction> hit =
                resolveSeamlessBoxHit(boundary, kind, currentZoneId);
            if (hit.has_value())
            {
                return *hit;
            }

            // An own-zone or merge box settles the point but another row's box
            // on the same ground may still flip it, so the scan goes on.
            pointSettled = true;
            break;
        }
    }

    if (pointSettled)
    {
        return {};
    }

    const double dx             = x - previousX;
    const double dz             = z - previousZ;
    const double maxSweepDistSq = kSeamlessMaxSweepDistance * kSeamlessMaxSweepDistance;
    if (!hasPreviousSample || (dx * dx + dz * dz) > maxSweepDistSq)
    {
        return {};
    }

    const SeamlessBoundary* bestBoundary = nullptr;
    SeamlessBoxKind         bestKind     = SeamlessBoxKind::Zone1;
    double                  bestEnter    = -1.0;
    for (std::size_t boundaryIndex : found->second)
    {
        const SeamlessBoundary& boundary = boundaries_[boundaryIndex];
        if (!rowCoversZone(boundary))
        {
            continue;
        }

        const std::array<std::pair<SeamlessBoxKind, const SeamlessBoundaryBox*>, 3> boxes = {
            std::pair{ SeamlessBoxKind::Zone1, &boundary.zone1Box },
            std::pair{ SeamlessBoxKind::Zone2, &boundary.zone2Box },
            std::pair{ SeamlessBoxKind::Merge, &boundary.mergeBox }
        };
        for (const auto& [kind, box] : boxes)
        {
            // The band is tested on the current sample, not along the segment.
            if (!IsHeightInSeamlessBand(height, *box))
            {
                continue;
            }

            const std::optional<double> tEnter =
                SegmentCrossesBoxInterior(
                    previousX,
                    previousZ,
                    x,
                    z,
                    SegmentBox{ box->x1, box->z1, box->x2, box->z2 });
            if (tEnter.has_value() && *tEnter > bestEnter)
            {
                bestBoundary = &boundary;
                bestKind     = kind;
                bestEnter    = *tEnter;
            }
        }
    }

    if (bestBoundary == nullptr)
    {
        return {};
    }

    return resolveSeamlessBoxHit(*bestBoundary, bestKind, currentZoneId)
        .value_or(SeamlessBoundaryAction{});
}

std::optional<std::uint32_t> SeamlessBoundaryRegistry::ResolveOwningZone(
    std::uint32_t regionId,
    std::uint32_t currentZoneId,
    double        x,
    double        z,
    double        height) const
{
    const auto found = regionToBoundaryIndexes_.find(regionId);
    if (found == regionToBoundaryIndexes_.end())
    {
        return std::nullopt;
    }

    const auto distanceSquaredToCenter = [x, z](const SeamlessBoundaryBox& box)
    {
        const double dx = x - (box.x1 + box.x2) / 2.0;
        const double dz = z - (box.z1 + box.z2) / 2.0;
        return dx * dx + dz * dz;
    };

    std::optional<std::uint32_t> mergeOwner;
    for (const std::size_t boundaryIndex : found->second)
    {
        const SeamlessBoundary& boundary = boundaries_[boundaryIndex];
        if (currentZoneId != boundary.zoneId1 && currentZoneId != boundary.zoneId2)
        {
            continue;
        }

        const bool inZone1 = IsPointInSeamlessBounds(x, z, boundary.zone1Box) && IsHeightInSeamlessBand(height, boundary.zone1Box);
        const bool inZone2 = IsPointInSeamlessBounds(x, z, boundary.zone2Box) && IsHeightInSeamlessBand(height, boundary.zone2Box);
        if (inZone1 != inZone2)
        {
            const std::uint32_t owner = inZone1 ? boundary.zoneId1 : boundary.zoneId2;
            return owner == currentZoneId ? std::nullopt : std::optional<std::uint32_t>{ owner };
        }

        if (!inZone1 && !mergeOwner.has_value() && IsPointInSeamlessBounds(x, z, boundary.mergeBox) &&
            IsHeightInSeamlessBand(height, boundary.mergeBox))
        {
            mergeOwner = distanceSquaredToCenter(boundary.zone1Box) <= distanceSquaredToCenter(boundary.zone2Box)
                             ? boundary.zoneId1
                             : boundary.zoneId2;
        }
    }

    if (mergeOwner.has_value() && *mergeOwner != currentZoneId)
    {
        return mergeOwner;
    }
    return std::nullopt;
}

void SeamlessBoundaryRegistry::AddBoundary(SeamlessBoundary boundary)
{
    const std::uint32_t regionId = boundary.regionId;
    const std::size_t   index    = boundaries_.size();
    boundaries_.push_back(std::move(boundary));
    regionToBoundaryIndexes_[regionId].push_back(index);
}

bool SeamlessBoundaryRegistryBuildResult::Succeeded() const
{
    return registry.has_value();
}

bool IsPointInSeamlessBounds(
    double                     x,
    double                     z,
    const SeamlessBoundaryBox& box)
{
    return InStrictRange(x, box.x1, box.x2) && InStrictRange(z, box.z1, box.z2);
}

bool IsHeightInSeamlessBand(double height, const SeamlessBoundaryBox& box)
{
    if (!box.heightMin.has_value() || !box.heightMax.has_value())
    {
        return true;
    }

    const double low  = std::min(*box.heightMin, *box.heightMax);
    const double high = std::max(*box.heightMin, *box.heightMax);
    return low <= height && height <= high;
}

SeamlessBoundaryRegistryBuildResult BuildSeamlessBoundaryRegistry(
    std::span<const SeamlessBoundary> boundaries)
{
    SeamlessBoundaryRegistry registry;
    for (const SeamlessBoundary& boundary : boundaries)
    {
        registry.AddBoundary(boundary);
    }

    return { std::move(registry) };
}

} // namespace bahamut::map
