#pragma once

#include "gathering/gathering_point.h"
#include "gathering/node_selection.h"

#include <string_view>
#include <vector>

namespace bahamut::map::data::gathering_catalog
{

struct Records
{
    gathering::NodeSelectionPolicy                 policy;
    std::vector<gathering::GatheringPoint>         points;
    std::vector<gathering::LandGatheringPool>      pools;
    std::vector<gathering::LandGatheringPoolEntry> entries;
};

struct Dataset
{
    // Reads data/gathering.yaml; every record passes the shared native row rules.
    static Records Decode(std::string_view text);
};

} // namespace bahamut::map::data::gathering_catalog
