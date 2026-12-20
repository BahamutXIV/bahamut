#pragma once

#include "lua/lua_host.h"

#include "battle/battle_command_request.h"

#include <string>

namespace bahamut::map
{

struct BattleCommandSpec;

// Reads immutable targeting metadata from the cached action script at catalog load.
void LoadBattleCommandAoeOverride(bahamut::lua::LuaHost& host, BattleCommandSpec& spec);

[[nodiscard]] bahamut::lua::LuaCallbackArgument MakeBattleCommandTargetArgument(
    std::uint32_t                     targetActorId,
    const BattleCommandDispatchStats& stats);

[[nodiscard]] bahamut::lua::LuaCallbackArgument MakeBattleCommandArgument(
    const BattleCommandRequest&       request,
    const BattleCommandDispatchStats& stats);

[[nodiscard]] std::string BuildBattleCommandScriptPath(BattleCommandType type);
[[nodiscard]] std::string BuildBattleCommandScriptPath(const BattleCommandRequest& request);

} // namespace bahamut::map
