#pragma once

#include <string>

#include <cstdint>
#include <span>
#include <vector>

namespace bahamut::map
{

struct SynthesisAction
{
    std::uint32_t id            = 0;
    std::uint8_t  classId       = 0;
    std::uint16_t level         = 0;
    std::uint32_t recastSeconds = 0;
};

[[nodiscard]] std::span<const SynthesisAction> GetSynthesisActions();
[[nodiscard]] const SynthesisAction*           FindSynthesisAction(std::uint32_t id);
[[nodiscard]] std::vector<SynthesisAction>     LoadSynthesisActionsList();

} // namespace bahamut::map
