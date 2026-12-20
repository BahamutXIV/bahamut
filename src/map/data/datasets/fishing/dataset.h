#pragma once

#include "fishing/fishing_data.h"

#include <string_view>
#include <vector>

namespace bahamut::map::data::fishing_catalog
{

struct Records
{
    std::vector<fishing::FishingPool>      pools;
    std::vector<fishing::FishingPoolEntry> entries;
    std::vector<fishing::FishingArea>      areas;
    std::vector<fishing::FishingBaitRule>  baitRules;
};

struct Dataset
{
    // Reads data/fishing.yaml; every record passes the shared native row rules.
    static Records Decode(std::string_view text);
};

} // namespace bahamut::map::data::fishing_catalog
