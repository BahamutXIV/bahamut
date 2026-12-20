#pragma once

#include "data/enums/status_effect.h"
#include "mob/mob_state.h"

#include <cstdint>

namespace bahamut::map
{

// The retained Heavy effect scales movement by its kSpeedRules scale. Derive it
// from one live status instead of mutating native base speed on repeated
// gain/loss events.
[[nodiscard]] inline double HeavyMobMovementMultiplier(const MobState& mob, std::uint64_t nowMillis)
{
    constexpr auto heavy = static_cast<std::uint32_t>(bahamut::StatusEffect::Heavy);
    if (!mob.statusEffects.HasActiveStatus(heavy, nowMillis))
    {
        return 1.0;
    }
    for (const bahamut::StatusSpeedRule& rule : bahamut::kSpeedRules)
    {
        if (rule.id == heavy)
        {
            return rule.scale;
        }
    }
    return 1.0;
}

} // namespace bahamut::map
