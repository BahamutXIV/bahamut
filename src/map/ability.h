#pragma once

#include "battle/battle_command_registry.h"

#include <cstdint>
#include <span>
#include <vector>

namespace bahamut::map
{

struct Ability
{
    std::uint32_t     id      = 0;
    std::uint8_t      classId = 0;
    std::uint16_t     level   = 0;
    BattleCommandSpec battle;
};

[[nodiscard]] std::span<const Ability> GetAbilities();
[[nodiscard]] const Ability*           FindAbility(std::uint32_t id);
[[nodiscard]] std::vector<Ability>     LoadAbilitiesList();

} // namespace bahamut::map
