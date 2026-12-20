#pragma once

#include "gathering/gathering_point.h"
#include "gathering/node_selection.h"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

class FishingCatalog;

class GatheringCatalog
{
public:
    GatheringCatalog(
        std::vector<gathering::GatheringPoint>         points,
        std::vector<gathering::LandGatheringPool>      pools,
        std::vector<gathering::LandGatheringPoolEntry> entries,
        std::optional<gathering::NodeSelectionPolicy>  policy = std::nullopt);

    [[nodiscard]] const std::optional<gathering::NodeSelectionPolicy>&  Policy() const;
    [[nodiscard]] const std::vector<gathering::GatheringPoint>&         Points() const;
    [[nodiscard]] const std::vector<gathering::LandGatheringPool>&      Pools() const;
    [[nodiscard]] const std::vector<gathering::LandGatheringPoolEntry>& Entries() const;
    [[nodiscard]] const gathering::GatheringPoint*                      PointById(std::uint32_t id) const;
    [[nodiscard]] const gathering::LandGatheringPool*                   PoolById(std::uint32_t id) const;
    [[nodiscard]] std::span<const gathering::LandGatheringPoolEntry>    EntriesForPool(
        std::uint32_t poolId) const;
    // The one-argument form is for land-only operations. Fish and spear point
    // IDs live in the separate fishing-pool namespace and must be resolved
    // with the fishing snapshot.
    [[nodiscard]] bool IsPointUsable(const gathering::GatheringPoint& point) const;
    [[nodiscard]] bool IsPointUsable(
        const gathering::GatheringPoint& point, const FishingCatalog& fishingCatalog) const;
    [[nodiscard]] std::vector<const gathering::GatheringPoint*> UsablePoints() const;
    [[nodiscard]] std::vector<const gathering::GatheringPoint*> UsablePoints(
        const FishingCatalog& fishingCatalog) const;
    [[nodiscard]] std::size_t RejectedPointCount() const;
    [[nodiscard]] std::size_t RejectedPointCount(const FishingCatalog& fishingCatalog) const;

private:
    std::optional<gathering::NodeSelectionPolicy>  policy_;
    std::vector<gathering::GatheringPoint>         points_;
    std::vector<gathering::LandGatheringPool>      pools_;
    std::vector<gathering::LandGatheringPoolEntry> entries_;
};

} // namespace bahamut::map
