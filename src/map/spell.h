#pragma once

#include "battle/battle_command_registry.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

struct Spell
{
    std::uint32_t     id      = 0;
    std::uint8_t      classId = 0;
    std::uint16_t     level   = 0;
    BattleCommandSpec battle;
    bool              mobUsable       = false;
    bool              alliedMobUsable = false;
};

[[nodiscard]] std::uint32_t          CalculateSpellCost(std::uint16_t level, std::uint16_t rawCost) noexcept;
[[nodiscard]] std::span<const Spell> GetSpells();
[[nodiscard]] const Spell*           FindSpell(std::uint32_t id);
[[nodiscard]] std::vector<Spell>     LoadSpellList();
// The leaf a hostile mob's cast takes, aimed at its foe, or empty when none.
// Players and allied mobs keep the shared spec.
[[nodiscard]] std::string_view FindHostileMobSpellScript(std::uint32_t id);

} // namespace bahamut::map
