#pragma once

#include <cstdint>

namespace bahamut::map
{

// Derived from subsystem definitions; never authored per-command metadata.
enum class ActionOwner
{
    Unknown,
    Ability,
    Spell,
    WeaponSkill,
    MobSkill,
    GatheringAction,
    SynthesisAction,
    ParleyAction,
    MobTransition
};
[[nodiscard]] ActionOwner FindActionOwner(std::uint32_t id);
[[nodiscard]] bool        IsBattleActionOwner(ActionOwner owner) noexcept;
[[nodiscard]] bool        IsPlayerBattleAction(std::uint32_t id);
[[nodiscard]] bool        IsMobBattleAction(std::uint32_t id, bool hostile);

} // namespace bahamut::map
