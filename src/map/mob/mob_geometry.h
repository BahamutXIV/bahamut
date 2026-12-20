#pragma once

#include "mob/mob_state.h"

#include <cmath>
#include <numbers>

namespace bahamut::map
{

// A cone of half-angle pi/8 around the source's facing, radial rather than the
// generic triangle, inside radius and height.
[[nodiscard]] inline bool InRadialCone(
    const CharacterPosition& source, const CharacterPosition& target, double radius, double height)
{
    const double dx       = target.x - source.x;
    const double dz       = target.z - source.z;
    const double distance = std::hypot(dx, dz);
    if (!std::isfinite(distance) || !std::isfinite(source.rotation) ||
        !std::isfinite(target.y) || !std::isfinite(source.y) ||
        distance > radius || std::abs(target.y - source.y) > height)
    {
        return false;
    }
    const double dot = std::sin(source.rotation) * dx + std::cos(source.rotation) * dz;
    return distance <= 0.0001 || dot >= distance * std::cos(std::numbers::pi * 0.25 * 0.5);
}

// True when the target looks toward the source (or stands on it).
[[nodiscard]] inline bool FacesSource(const CharacterPosition& target, const CharacterPosition& source)
{
    const double dx = source.x - target.x;
    const double dz = source.z - target.z;
    return std::isfinite(dx) && std::isfinite(dz) && std::isfinite(target.rotation) &&
           (dx * dx + dz * dz <= 0.0001 || std::sin(target.rotation) * dx + std::cos(target.rotation) * dz > 0.0);
}

// True when the mob left the position its spell began from.
[[nodiscard]] inline bool MovedSinceSpellStart(const MobState& mob)
{
    return mob.position.x != mob.spellCasterPosition.x ||
           mob.position.y != mob.spellCasterPosition.y ||
           mob.position.z != mob.spellCasterPosition.z;
}

} // namespace bahamut::map
