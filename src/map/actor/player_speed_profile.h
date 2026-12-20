#pragma once

#include "actor/character_state.h"
#include "data/enums/status_effect.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"

#include <algorithm>
#include <optional>

namespace bahamut::map
{

struct PlayerSpeedProfile
{
    float                stop          = protocol::map::kSetActorSpeedDefaultStop;
    float                walk          = protocol::map::kSetActorSpeedDefaultWalk;
    float                run           = protocol::map::kSetActorSpeedDefaultRun;
    float                active        = protocol::map::kSetActorSpeedDefaultActive;
    std::optional<float> absoluteSpeed = std::nullopt;
};

inline constexpr PlayerSpeedProfile kDefaultPlayerSpeedProfile{};
// Bands are retail-wire-observed (1.23b captures); 3.6 is not a typo.
inline constexpr PlayerSpeedProfile kMountedPlayerSpeedProfile{
    0.0F,
    3.6F,
    9.0F,
    9.0F
};

// The configured scalar is converted once; all stored bands use wire units.
[[nodiscard]] constexpr PlayerSpeedProfile ConfiguredPlayerSpeedProfile(double scalar)
{
    const double run = scalar / 10.0;
    return { 0.0F, static_cast<float>(run * 0.4), static_cast<float>(run), static_cast<float>(run) };
}

// Movement-speed statuses scale the projected speed without changing the raw
// profile or multiplier; the factors live in the generated kSpeedRules.
// Character rows are removed before expiry resync.
[[nodiscard]] inline float StatusPlayerSpeedFactor(const CharacterStatusEffect& row) noexcept
{
    for (const bahamut::StatusSpeedRule& rule : bahamut::kSpeedRules)
    {
        if (rule.id == row.statusId)
        {
            return static_cast<float>(row.tier == 2U ? rule.tier2Scale : rule.scale);
        }
    }
    return 1.0F;
}

[[nodiscard]] inline bool ChangesPlayerSpeed(const std::uint32_t statusId) noexcept
{
    return StatusPlayerSpeedFactor({ statusId, 0U, 0U, 0U, 2U, 0U }) != 1.0F;
}

[[nodiscard]] inline float StatusPlayerSpeedMultiplier(const CharacterCore& character, float base) noexcept
{
    for (const auto& row : character.statusEffects)
    {
        base *= StatusPlayerSpeedFactor(row);
    }
    return base;
}

[[nodiscard]] constexpr PlayerSpeedProfile ScalePlayerSpeedProfile(
    const PlayerSpeedProfile& profile,
    float                     multiplier)
{
    if (profile.absoluteSpeed.has_value())
    {
        return { 0.0F, *profile.absoluteSpeed, *profile.absoluteSpeed, *profile.absoluteSpeed };
    }
    return {
        profile.stop * multiplier,
        profile.walk * multiplier,
        profile.run * multiplier,
        profile.active * multiplier
    };
}

// Player policy caps run/active while retaining explicit band proportions.
// Content actors keep the raw scaler above and their authored travel budgets.
[[nodiscard]] constexpr PlayerSpeedProfile ProjectPlayerSpeedProfile(
    const PlayerSpeedProfile& profile,
    float                     multiplier)
{
    constexpr double cap = 25.5;
    if (profile.absoluteSpeed.has_value())
    {
        const float speed = static_cast<float>(std::min(static_cast<double>(*profile.absoluteSpeed), cap));
        return { 0.0F, speed, speed, speed };
    }
    const double fastest = std::max(static_cast<double>(profile.run), static_cast<double>(profile.active));
    const double factor  = fastest > 0.0 ? std::min(static_cast<double>(multiplier), cap / fastest) : multiplier;
    return {
        static_cast<float>(static_cast<double>(profile.stop) * factor),
        static_cast<float>(static_cast<double>(profile.walk) * factor),
        static_cast<float>(static_cast<double>(profile.run) * factor),
        static_cast<float>(static_cast<double>(profile.active) * factor)
    };
}

} // namespace bahamut::map
