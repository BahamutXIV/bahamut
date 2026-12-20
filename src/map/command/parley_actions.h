#pragma once

#include <string>

#include <cstdint>
#include <span>
#include <vector>

namespace bahamut::map
{

struct ParleyAction
{
    std::uint32_t id            = 0;
    std::uint8_t  classId       = 0;
    std::uint16_t level         = 0;
    std::uint32_t recastSeconds = 0;
};

[[nodiscard]] std::span<const ParleyAction> GetParleyActions();
[[nodiscard]] const ParleyAction*           FindParleyAction(std::uint32_t id);
[[nodiscard]] std::vector<ParleyAction>     LoadParleyActionsList();

} // namespace bahamut::map
