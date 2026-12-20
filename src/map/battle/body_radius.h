#pragma once

#include "actor/character_state.h"
#include "data/combat_parameters.h"

#include <cstdint>
#include <limits>
#include <optional>

namespace bahamut::map
{

struct MapSession;
struct MobState;

} // namespace bahamut::map

namespace bahamut::map::battle
{

// Body radius is the client's spacing and targeting size from the model's cibb
// record: radius = base x 0.1 x scale, scale = table[SIZE slot] / 1000. The
// client spaces melee surface to surface (its attack approach works on
// dist - r_self - r_target), so every battle range is measured edge to edge.

// Player models without a record.
inline constexpr double kPlayerBodyRadius = 0.30;
// Other models without a record: the collision capsule's radius.
inline constexpr double kDefaultBodyRadius = 0.5;

// Melee reach for players and default weapons, surface to surface: the same 5y
// the client's command data gives melee weaponskills.
inline constexpr double kMeleeReach = kAutoAttackDefaultReach;

// Melee reach for mobs, surface to surface. Model body radii already carry a
// large monster's size, so its swing reaches only just past both bodies.
inline constexpr double kMobMeleeReach = 2.0;

// Surface gap a chasing melee stops at.
inline constexpr double kMeleeStopGap = 0.5;
// A chaser stops at least this far inside its reach, so its swing is legal
// from where it stands.
inline constexpr double kMeleeReachMargin = 0.5;

// Half of a command's range_height: the most an AoE or a target may sit above
// or below. A zero range_height leaves height unchecked.
[[nodiscard]] constexpr double HeightBand(const std::uint32_t rangeHeight) noexcept
{
    return rangeHeight == 0U ? std::numeric_limits<double>::infinity()
                             : static_cast<double>(rangeHeight) / 2.0;
}

// Appearance model id -> record key. The client reads ids 0x100-9999 as
// mon/m(id - 0x100), the same models as 10000 + (id - 0x100).
[[nodiscard]] std::uint32_t NormalizeModelId(std::uint32_t modelId) noexcept;

// Empty when the model has no record.
[[nodiscard]] std::optional<double> ModelBodyRadius(
    std::uint32_t modelId, std::uint32_t sizeSlot) noexcept;

[[nodiscard]] double BodyRadius(
    const CharacterAppearance& appearance, bool isPlayer) noexcept;
[[nodiscard]] double BodyRadius(const MapSession& session) noexcept;
[[nodiscard]] double BodyRadius(const MobState& mob) noexcept;

// XZ distance between the two bodies' surfaces; negative when they overlap.
[[nodiscard]] double SurfaceGap(
    const CharacterPosition& source,
    double                   sourceRadius,
    const CharacterPosition& target,
    double                   targetRadius) noexcept;

// Centre distance a melee chaser stops at: both radii plus kMeleeStopGap,
// capped so the gap stays within reach - kMeleeReachMargin.
[[nodiscard]] double MeleeStopDistance(
    double selfRadius, double targetRadius, double reach) noexcept;

} // namespace bahamut::map::battle
