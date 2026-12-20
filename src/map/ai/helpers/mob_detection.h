#pragma once

#include "ai/helpers/target_find.h"
#include "mob/mob_state.h"

#include <cstdint>
#include <optional>

namespace bahamut::map
{

class NavmeshProvider;

inline constexpr double kPassiveMobAggroEnmity = 1.0;

// Returns the nearest hostile player detected by any configured passive sense.
// Sight is directional and requires an unblocked ray when a navmesh is loaded.
// Scent is omnidirectional, and Sound requires movement.
// LowHp requires strictly less than 75 percent HP; Magic requires an active cast.
// All senses reject a vertical separation above eight yalms and a player more
// than ten levels above the mob, and a Stealthed player when the mob's level
// is at or under the Stealth rank's cap.
[[nodiscard]] std::optional<ActorHandle> FindPassiveDetectionTarget(
    const MapSessionContainer& sessions,
    const MobRegistry&         mobs,
    const MobState&            mob,
    const NavmeshProvider*     navmesh = nullptr);

} // namespace bahamut::map
