#pragma once

#include "mob/mob_state.h"

#include <cstdint>

namespace bahamut::map
{

[[nodiscard]] std::uint64_t MobRoamStepIndex(std::uint64_t nowMillis) noexcept;

// The idle wait between two roams. Retail idle mobs wait 10-39 s (median
// 25 s) after a walk before the next one, each on its own schedule.
[[nodiscard]] std::uint64_t MobRoamWaitMs(std::uint32_t actorId, std::uint64_t nowMillis) noexcept;
// A mob's first wait after spawning, spread over a whole idle wait so mobs
// loaded together do not set off together.
[[nodiscard]] std::uint64_t MobFirstRoamWaitMs(std::uint32_t actorId, std::uint64_t nowMillis) noexcept;

class MobStateMachine
{
public:
    bool Update(MobState& state, std::uint64_t nowMillis) const;
};

} // namespace bahamut::map
