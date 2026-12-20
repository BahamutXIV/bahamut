#pragma once

#include "lua/lua_host.h"

#include "battle/battle_command_request.h"
#include "mob/mob_behavior.h"
#include "mob/mob_state.h"

#include <string>
#include <vector>

namespace bahamut::map
{

// The behavior catalog decides which scripts the mob's argument exposes.
[[nodiscard]] bahamut::lua::LuaCallbackArgument MakeMobArgument(
    const MobState&           mob,
    const MobBehaviorCatalog& behaviors,
    std::vector<std::int32_t> traitIds = {});

[[nodiscard]] std::string BuildMobBattleCommandScriptPath(BattleCommandType type);
[[nodiscard]] std::string BuildMobBattleCommandScriptPath(const BattleCommandRequest& request);

} // namespace bahamut::map
