#pragma once

#include "fishing/fishing_data.h"

#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

class FishingCatalog
{
public:
    FishingCatalog(
        std::vector<fishing::FishingPool>      pools,
        std::vector<fishing::FishingPoolEntry> entries,
        std::vector<fishing::FishingArea>      areas,
        std::vector<fishing::FishingBaitRule>  baitRules);

    [[nodiscard]] const std::vector<fishing::FishingPool>&      Pools() const;
    [[nodiscard]] const std::vector<fishing::FishingPoolEntry>& Entries() const;
    [[nodiscard]] const std::vector<fishing::FishingArea>&      Areas() const;
    [[nodiscard]] const std::vector<fishing::FishingBaitRule>&  BaitRules() const;
    [[nodiscard]] const fishing::FishingPool*                   PoolById(std::uint32_t id) const;
    [[nodiscard]] const fishing::FishingArea*                   AreaById(std::uint32_t id) const;
    [[nodiscard]] std::span<const fishing::FishingPoolEntry>    EntriesForPool(std::uint32_t poolId) const;
    [[nodiscard]] const fishing::FishingBaitRule*               BaitRuleFor(
        std::uint32_t itemId, std::string_view waterType, std::uint32_t poolId) const;
    [[nodiscard]] bool IsAreaUsable(const fishing::FishingArea& area, fishing::FishingMode mode) const;

private:
    std::vector<fishing::FishingPool>      pools_;
    std::vector<fishing::FishingPoolEntry> entries_;
    std::vector<fishing::FishingArea>      areas_;
    std::vector<fishing::FishingBaitRule>  baitRules_;
};

} // namespace bahamut::map
