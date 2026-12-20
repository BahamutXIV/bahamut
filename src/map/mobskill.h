#pragma once

#include "battle/battle_command_registry.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

struct MobSkill
{
    std::uint32_t     id      = 0;
    std::uint8_t      classId = 0;
    std::uint16_t     level   = 0;
    BattleCommandSpec battle;
    // The actions.name text; static storage from the generated table.
    std::string_view name;
};

[[nodiscard]] std::span<const MobSkill> GetMobSkills();
[[nodiscard]] const MobSkill*           FindMobSkill(std::uint32_t id);
[[nodiscard]] std::vector<MobSkill>     LoadMobSkillsList();

} // namespace bahamut::map
