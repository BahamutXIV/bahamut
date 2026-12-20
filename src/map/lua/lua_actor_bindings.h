#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <optional>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] std::vector<lua::LuaCallbackActorLookupEntry> MakeActorLookupEntries(
    const std::vector<MapLuaStaticActorEntry>& entries);

[[nodiscard]] lua::LuaCallbackTableFunction MakeStaticActorFunction(
    std::vector<lua::LuaCallbackActorLookupEntry> lookupEntries);

[[nodiscard]] lua::LuaCallbackTableFunction MakeStaticActorByIdFunction(
    std::vector<lua::LuaCallbackActorLookupEntry> lookupEntries);

// Decoders for the recorded actor calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayBgAnimationAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeActorChangeStateAction(
    const lua::LuaCallbackTableRecordedCall& call);

} // namespace bahamut::map
