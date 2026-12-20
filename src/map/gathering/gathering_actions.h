#pragma once

#include <string>

#include <cstdint>
#include <span>
#include <vector>

namespace bahamut::map
{

struct GatheringAction
{
    std::uint32_t id             = 0;
    std::uint8_t  classId        = 0;
    std::uint16_t level          = 0;
    std::uint32_t recastSeconds  = 0;
    std::uint32_t statusId       = 0;
    std::uint32_t statusDuration = 0;
    float         statusChance   = 0.0F;
    std::string   scriptName;
};

[[nodiscard]] std::span<const GatheringAction> GetGatheringActions();
[[nodiscard]] const GatheringAction*           FindGatheringAction(std::uint32_t id);
[[nodiscard]] std::vector<GatheringAction>     LoadGatheringActionsList();

} // namespace bahamut::map
