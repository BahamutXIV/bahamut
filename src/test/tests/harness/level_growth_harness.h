#pragma once

#include "battle/experience_curve.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace bahamut::tests::harness
{

inline bahamut::map::LevelGrowth MakeTestLevelGrowth()
{
    constexpr std::array<std::int32_t, 50> thresholds = {
        570, 700, 880, 1100, 1500, 1800, 2300, 3200, 4300, 5000, 5900, 6800, 7700, 8700, 9700, 11000, 12000, 13000, 15000, 16000, 20000, 22000, 23000, 25000, 27000, 29000, 31000, 33000, 35000, 38000, 45000, 47000, 50000, 53000, 56000, 59000, 62000, 65000, 68000, 71000, 74000, 78000, 81000, 85000, 89000, 92000, 96000, 100000, 100000, 110000
    };

    bahamut::map::LevelGrowth growth;
    for (std::size_t index = 0; index < thresholds.size(); ++index)
    {
        const std::int32_t level        = static_cast<std::int32_t>(index + 1);
        growth.entries[index].level     = static_cast<std::int16_t>(level);
        growth.entries[index].expToNext = thresholds[index];
        if (level >= 10)
        {
            growth.entries[index].bonus = level - 5;
            growth.entries[index].cap   = (level / 2) - 2;
        }
    }
    return growth;
}

} // namespace bahamut::tests::harness
