#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <cstdint>
#include <optional>

namespace bahamut::map
{

// Decoders for the recorded status-effect calls. characterId is the dispatching
// player; a call aimed at another actor carries that actor's id first.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeStatusEffectAddAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeStatusEffectRemoveAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeStatusEffectReplaceAction(
    const lua::LuaCallbackTableRecordedCall& call);

} // namespace bahamut::map
