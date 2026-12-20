#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace bahamut::map::battle
{

// Where the mobs fighting one standing target stop, so they don't stack.
// Retail [RCAP 1.23b]: two mobs on one player never share a 0x00CF target; at
// rest they stand about 2.7 apart (closest 1.2); a mob chasing alone stops on
// its approach line, one arriving beside others stops 13-23 degrees to the
// side, neighbours going opposite ways. Each mob keeps its approach bearing,
// bearings that are too close are pushed apart by at most kMeleeSpreadMaxShift,
// and a mob that still can't fit stands one rank further out.
// Pure: angles in radians on the XZ plane, bearing 0 along +X.

// Neighbours only spread far enough that their bodies don't overlap, plus this
// gap. Retail rests about 2.7 apart [RCAP], but holding that around a small
// target swings mobs round behind it; spacing by body is chosen instead [DESIGN].
inline constexpr double kMeleeSpreadBodyGap = 0.2;
// Largest turn off a mob's approach line [RCAP: 13-23 degrees seen; DESIGN margin].
inline constexpr double kMeleeSpreadMaxShift = 25.0 * 3.14159265358979323846 / 180.0;
// The second rank stands this much further out [RCAP: rest radius 2.3-5.9].
inline constexpr double kMeleeSpreadRankStep = 1.5;
// A mob already standing in range gives way this much relative to an arriving
// one (retail moved one standing mob 22 degrees, so not 0).
inline constexpr double kMeleeSpreadStandingWeight = 0.5;

struct MeleeSpreadMember
{
    std::uint32_t id = 0;
    // Where the mob is.
    double x = 0.0;
    double z = 0.0;
    // Its stop distance from the target (centre to centre) and the furthest it
    // may stand and still reach the target.
    double radius    = 0.0;
    double maxRadius = 0.0;
    double body      = 0.0;
    bool   standing  = false;
};

struct MeleeSpreadStop
{
    std::uint32_t id = 0;
    double        x  = 0.0;
    double        z  = 0.0;
    // Approach bearing, the bearing chosen, and the distance from the target.
    double theta0     = 0.0;
    double theta      = 0.0;
    double radius     = 0.0;
    bool   secondRank = false;
};

[[nodiscard]] double MeleeSpreadBearing(double tx, double tz, double x, double z) noexcept;

// Wraps an angle to (-pi, pi].
[[nodiscard]] double MeleeSpreadWrap(double angle) noexcept;

// Stop points for the members around a target at (tx, tz), in the members' order.
[[nodiscard]] std::vector<MeleeSpreadStop> SolveMeleeSpread(
    double tx, double tz, std::span<const MeleeSpreadMember> members);

} // namespace bahamut::map::battle
