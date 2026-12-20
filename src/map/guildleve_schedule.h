#pragma once

#include <cstdint>
#include <optional>

namespace bahamut::map
{

inline constexpr std::uint16_t kGuildleveInitialAllowance = 8;
inline constexpr std::uint16_t kGuildleveAllowanceCap     = 99;
inline constexpr std::uint16_t kGuildleveBoundaryGrant    = 4;
inline constexpr std::int64_t  kGuildleveBoundarySeconds  = 43200;

struct GuildleveBoundaryProgress
{
    std::int64_t  lastBoundaryUtc   = 0;
    std::int64_t  nextBoundaryUtc   = 0;
    std::uint64_t elapsedBoundaries = 0;
};

// Boundaries fall every twelve hours from UTC midnight plus the configured
// offset; the client counts down to the same server-time boundary
// (xivl-client-structs:manifests/guildleve_lifecycle.json). Persisted UTC
// facts survive phase changes: processing can never occur sooner than one
// full interval.
[[nodiscard]] std::optional<GuildleveBoundaryProgress> AdvanceGuildleveBoundary(
    std::int64_t nowUtc, std::int64_t lastBoundaryUtc, std::int32_t offsetSeconds);
[[nodiscard]] std::uint16_t AccrueGuildleveAllowance(
    std::uint16_t allowance, std::uint64_t elapsedBoundaries);

} // namespace bahamut::map
