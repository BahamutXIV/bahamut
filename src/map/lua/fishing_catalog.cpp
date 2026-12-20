#include "fishing_catalog.h"

#include <algorithm>
#include <cstdint>
#include <tuple>
#include <utility>

namespace bahamut::map
{

FishingCatalog::FishingCatalog(
    std::vector<fishing::FishingPool>      pools,
    std::vector<fishing::FishingPoolEntry> entries,
    std::vector<fishing::FishingArea>      areas,
    std::vector<fishing::FishingBaitRule>  baitRules)
: pools_(std::move(pools))
, entries_(std::move(entries))
, areas_(std::move(areas))
, baitRules_(std::move(baitRules))
{
    std::sort(pools_.begin(), pools_.end(), [](const auto& left, const auto& right)
              {
                  return left.id < right.id;
              });
    std::sort(entries_.begin(), entries_.end(), [](const auto& left, const auto& right)
              {
                  return left.poolId == right.poolId ? left.itemId < right.itemId : left.poolId < right.poolId;
              });
    std::sort(areas_.begin(), areas_.end(), [](const auto& left, const auto& right)
              {
                  return left.id < right.id;
              });
    std::sort(baitRules_.begin(), baitRules_.end(), [](const auto& left, const auto& right)
              {
                  return std::tie(left.itemId, left.waterType, left.poolId) <
                         std::tie(right.itemId, right.waterType, right.poolId);
              });
}

const std::vector<fishing::FishingPool>& FishingCatalog::Pools() const
{
    return pools_;
}

const std::vector<fishing::FishingPoolEntry>& FishingCatalog::Entries() const
{
    return entries_;
}

const std::vector<fishing::FishingArea>& FishingCatalog::Areas() const
{
    return areas_;
}

const std::vector<fishing::FishingBaitRule>& FishingCatalog::BaitRules() const
{
    return baitRules_;
}

const fishing::FishingPool* FishingCatalog::PoolById(std::uint32_t id) const
{
    const auto found = std::lower_bound(pools_.begin(), pools_.end(), id, [](const auto& pool, std::uint32_t value)
                                        {
                                            return pool.id < value;
                                        });
    return found != pools_.end() && found->id == id ? &*found : nullptr;
}

const fishing::FishingArea* FishingCatalog::AreaById(std::uint32_t id) const
{
    const auto found = std::lower_bound(areas_.begin(), areas_.end(), id, [](const auto& area, std::uint32_t value)
                                        {
                                            return area.id < value;
                                        });
    return found != areas_.end() && found->id == id ? &*found : nullptr;
}

std::span<const fishing::FishingPoolEntry> FishingCatalog::EntriesForPool(std::uint32_t poolId) const
{
    const auto begin = std::lower_bound(entries_.begin(), entries_.end(), poolId, [](const auto& entry, std::uint32_t id)
                                        {
                                            return entry.poolId < id;
                                        });
    const auto end   = std::upper_bound(begin, entries_.end(), poolId, [](std::uint32_t id, const auto& entry)
                                        {
                                          return id < entry.poolId;
                                        });
    return std::span<const fishing::FishingPoolEntry>(begin, end);
}

const fishing::FishingBaitRule* FishingCatalog::BaitRuleFor(
    std::uint32_t itemId, std::string_view waterType, std::uint32_t poolId) const
{
    const fishing::FishingBaitRule* best            = nullptr;
    int                             bestSpecificity = -1;
    for (const auto& rule : baitRules_)
    {
        if (!rule.Matches(itemId, waterType, poolId))
        {
            continue;
        }
        const int specificity = (rule.waterType == waterType ? 2 : 0) + (rule.poolId == poolId ? 1 : 0);
        if (specificity > bestSpecificity)
        {
            best            = &rule;
            bestSpecificity = specificity;
        }
    }
    return best;
}

bool FishingCatalog::IsAreaUsable(const fishing::FishingArea& area, fishing::FishingMode mode) const
{
    const std::uint32_t poolId = area.PoolIdForMode(mode);
    const auto*         pool   = PoolById(poolId);
    if (pool == nullptr || pool->placeId != area.placeId ||
        pool->waterType != area.waterType)
    {
        return false;
    }
    const std::string_view expected = mode == fishing::FishingMode::Spearfishing ? "spearfishing" : "fishing";
    const auto             entries  = EntriesForPool(poolId);
    return pool->gatheringType == expected &&
           std::any_of(entries.begin(), entries.end(), [](const auto& entry)
                       {
                           return entry.weight > 0;
                       });
}

} // namespace bahamut::map
