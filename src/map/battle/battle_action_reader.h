#pragma once

#include "battle_command_registry.h"
#include "command/action_owner.h"
#include "db/database.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace bahamut::map
{

struct BattleActionRow
{
    std::uint32_t     id      = 0;
    std::uint8_t      classId = 0;
    std::uint16_t     level   = 0;
    BattleCommandSpec battle;
};

// Shared SQL decoding for the four battle definition owners.
[[nodiscard]] std::vector<BattleActionRow> ReadBattleActionRows(
    std::string_view family, ActionOwner owner, BattleCommandType type);

} // namespace bahamut::map
