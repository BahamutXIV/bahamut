#pragma once

#include <algorithm>
#include <cstdint>

namespace bahamut::map
{

// Retail sends some bosses' charaWork.parameterSave hp[0] and hpMax[0] in
// tenths of a percent with hpMax 1000, while their real HP stays on the server.
inline constexpr std::uint16_t kHpPerMilleMax = 1000U;

// Rounds up so a living actor never shows 0. Retail rounding is not captured.
[[nodiscard]] constexpr std::uint16_t HpPerMille(std::uint32_t hp, std::uint32_t hpMax) noexcept
{
    if (hp == 0U || hpMax == 0U)
    {
        return 0U;
    }
    const std::uint64_t scaled =
        (static_cast<std::uint64_t>(hp) * kHpPerMilleMax + hpMax - 1U) / hpMax;
    return static_cast<std::uint16_t>(std::min<std::uint64_t>(scaled, kHpPerMilleMax));
}

} // namespace bahamut::map
