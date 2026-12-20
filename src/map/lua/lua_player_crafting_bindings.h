#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <optional>

namespace bahamut::map
{

// Decoders for the recorded crafting presentation calls of the ordered
// decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeCraftingOrbAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeCraftingStepResultAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeCraftingCompletionAction(
    const lua::LuaCallbackTableRecordedCall& call);

} // namespace bahamut::map
