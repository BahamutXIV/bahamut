#include "gathering_catalog.h"

#include "fishing_catalog.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace bahamut::map
{

GatheringCatalog::GatheringCatalog(
    std::vector<gathering::GatheringPoint>         points,
    std::vector<gathering::LandGatheringPool>      pools,
    std::vector<gathering::LandGatheringPoolEntry> entries,
    std::optional<gathering::NodeSelectionPolicy>  policy)
: policy_(std::move(policy))
, points_(std::move(points))
, pools_(std::move(pools))
, entries_(std::move(entries))
{
    std::sort(points_.begin(), points_.end(), [](const auto& left, const auto& right)
              {
                  return left.id < right.id;
              });
    std::sort(pools_.begin(), pools_.end(), [](const auto& left, const auto& right)
              {
                  return left.id < right.id;
              });
    std::sort(entries_.begin(), entries_.end(), [](const auto& left, const auto& right)
              {
                  return left.poolId == right.poolId ? left.itemId < right.itemId : left.poolId < right.poolId;
              });
}

const std::optional<gathering::NodeSelectionPolicy>& GatheringCatalog::Policy() const
{
    return policy_;
}

const std::vector<gathering::GatheringPoint>& GatheringCatalog::Points() const
{
    return points_;
}

const std::vector<gathering::LandGatheringPool>& GatheringCatalog::Pools() const
{
    return pools_;
}

const std::vector<gathering::LandGatheringPoolEntry>& GatheringCatalog::Entries() const
{
    return entries_;
}

const gathering::GatheringPoint* GatheringCatalog::PointById(std::uint32_t id) const
{
    const auto found = std::lower_bound(points_.begin(), points_.end(), id, [](const auto& point, std::uint32_t value)
                                        {
                                            return point.id < value;
                                        });
    return found != points_.end() && found->id == id ? &*found : nullptr;
}

const gathering::LandGatheringPool* GatheringCatalog::PoolById(std::uint32_t id) const
{
    const auto found = std::lower_bound(pools_.begin(), pools_.end(), id, [](const auto& pool, std::uint32_t value)
                                        {
                                            return pool.id < value;
                                        });
    return found != pools_.end() && found->id == id ? &*found : nullptr;
}

std::span<const gathering::LandGatheringPoolEntry> GatheringCatalog::EntriesForPool(std::uint32_t poolId) const
{
    const auto begin = std::lower_bound(entries_.begin(), entries_.end(), poolId, [](const auto& entry, std::uint32_t id)
                                        {
                                            return entry.poolId < id;
                                        });
    const auto end   = std::upper_bound(begin, entries_.end(), poolId, [](std::uint32_t id, const auto& entry)
                                        {
                                          return id < entry.poolId;
                                        });
    return std::span<const gathering::LandGatheringPoolEntry>(begin, end);
}

bool GatheringCatalog::IsPointUsable(const gathering::GatheringPoint& point) const
{
    const std::string type = gathering::NormalizeGatheringType(point.gatheringType);
    if (type.empty() || type == "fishing" || type == "spearfishing" ||
        point.classId != gathering::GatheringClassForType(type) ||
        !gathering::CommandMatchesType(point.commandId, type))
    {
        return false;
    }

    const auto* pool = PoolById(point.itemPoolId);
    if (pool == nullptr || pool->placeId != point.placeId ||
        pool->actionCommand != point.commandId ||
        gathering::NormalizeGatheringType(pool->gatheringType) != type)
    {
        return false;
    }
    const auto entries = EntriesForPool(point.itemPoolId);
    return std::any_of(entries.begin(), entries.end(), [](const auto& entry)
                       {
                           return entry.weight > 0;
                       });
}

bool GatheringCatalog::IsPointUsable(
    const gathering::GatheringPoint& point, const FishingCatalog& fishingCatalog) const
{
    const std::string type = gathering::NormalizeGatheringType(point.gatheringType);
    if (type != "fishing" && type != "spearfishing")
    {
        return IsPointUsable(point);
    }
    if (point.classId != gathering::GatheringClassForType(type) ||
        !gathering::CommandMatchesType(point.commandId, type))
    {
        return false;
    }

    const auto* pool = fishingCatalog.PoolById(point.itemPoolId);
    if (pool == nullptr || pool->placeId != point.placeId ||
        pool->gatheringType != type)
    {
        return false;
    }
    const auto entries = fishingCatalog.EntriesForPool(point.itemPoolId);
    if (!std::any_of(entries.begin(), entries.end(), [](const auto& entry)
                     {
                         return entry.weight > 0;
                     }))
    {
        return false;
    }

    const fishing::FishingMode mode = type == "spearfishing"
                                          ? fishing::FishingMode::Spearfishing
                                          : fishing::FishingMode::Rod;
    return std::any_of(
        fishingCatalog.Areas().begin(), fishingCatalog.Areas().end(), [&fishingCatalog, &point, mode](const auto& area)
        {
            return area.zoneId == point.zoneId && area.placeId == point.placeId &&
                   area.PoolIdForMode(mode) == point.itemPoolId &&
                   fishingCatalog.IsAreaUsable(area, mode);
        });
}

std::vector<const gathering::GatheringPoint*> GatheringCatalog::UsablePoints() const
{
    std::vector<const gathering::GatheringPoint*> result;
    result.reserve(points_.size());
    for (const auto& point : points_)
    {
        if (!point.guildlevePrivateOnly && IsPointUsable(point))
        {
            result.push_back(&point);
        }
    }
    return result;
}

std::vector<const gathering::GatheringPoint*> GatheringCatalog::UsablePoints(
    const FishingCatalog& fishingCatalog) const
{
    std::vector<const gathering::GatheringPoint*> result;
    result.reserve(points_.size());
    for (const auto& point : points_)
    {
        if (!point.guildlevePrivateOnly && IsPointUsable(point, fishingCatalog))
        {
            result.push_back(&point);
        }
    }
    return result;
}

std::size_t GatheringCatalog::RejectedPointCount() const
{
    return points_.size() - UsablePoints().size();
}

std::size_t GatheringCatalog::RejectedPointCount(const FishingCatalog& fishingCatalog) const
{
    return points_.size() - UsablePoints(fishingCatalog).size();
}

} // namespace bahamut::map
