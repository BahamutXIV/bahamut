#include "guildleve_schedule.h"

#include <algorithm>
#include <limits>

namespace bahamut::map
{
namespace
{

std::int64_t boundaryAtOrBefore(std::int64_t utc, std::int32_t offsetSeconds)
{
    const std::int64_t shifted   = utc + offsetSeconds;
    const std::int64_t remainder = (shifted % kGuildleveBoundarySeconds +
                                    kGuildleveBoundarySeconds) %
                                   kGuildleveBoundarySeconds;
    return utc - remainder;
}

} // namespace

std::optional<GuildleveBoundaryProgress> AdvanceGuildleveBoundary(
    std::int64_t nowUtc, std::int64_t lastBoundaryUtc, std::int32_t offsetSeconds)
{
    constexpr std::int64_t margin = 2 * kGuildleveBoundarySeconds + 50400;
    if (nowUtc < 0 || nowUtc > std::numeric_limits<std::int64_t>::max() - margin ||
        lastBoundaryUtc < -50400 ||
        lastBoundaryUtc > std::numeric_limits<std::int64_t>::max() - margin ||
        offsetSeconds < -43200 || offsetSeconds > 50400 || offsetSeconds % 60 != 0)
    {
        return std::nullopt;
    }
    if (lastBoundaryUtc == 0)
    {
        const std::int64_t current = boundaryAtOrBefore(nowUtc, offsetSeconds);
        return GuildleveBoundaryProgress{ current, current + kGuildleveBoundarySeconds, 0 };
    }
    const std::int64_t earliest = lastBoundaryUtc + kGuildleveBoundarySeconds;
    const std::int64_t before   = boundaryAtOrBefore(earliest, offsetSeconds);
    const std::int64_t first    = before == earliest ? before : before + kGuildleveBoundarySeconds;
    if (nowUtc < first)
    {
        return GuildleveBoundaryProgress{ lastBoundaryUtc, first, 0 };
    }
    const std::int64_t current = boundaryAtOrBefore(nowUtc, offsetSeconds);
    return GuildleveBoundaryProgress{
        current, current + kGuildleveBoundarySeconds, static_cast<std::uint64_t>((current - first) / kGuildleveBoundarySeconds) + 1
    };
}

std::uint16_t AccrueGuildleveAllowance(std::uint16_t allowance, std::uint64_t elapsedBoundaries)
{
    allowance                = std::min(allowance, kGuildleveAllowanceCap);
    const std::uint16_t room = kGuildleveAllowanceCap - allowance;
    if (elapsedBoundaries >= (room + kGuildleveBoundaryGrant - 1) / kGuildleveBoundaryGrant)
    {
        return kGuildleveAllowanceCap;
    }
    return allowance + static_cast<std::uint16_t>(elapsedBoundaries * kGuildleveBoundaryGrant);
}

} // namespace bahamut::map
