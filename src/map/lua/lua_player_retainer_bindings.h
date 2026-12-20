#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <memory>
#include <optional>

namespace bahamut::map
{

class MapLuaHandleResolver;
struct MapSession;

// Decoders for the recorded retainer calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeSpawnRetainerAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDespawnRetainerAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeRefreshRetainerRosterAction(
    const lua::LuaCallbackTableRecordedCall& call);

// Applies the retainer transfers a script saved this dispatch into the live
// session; see the definition for the reconciliation rules.
void ApplySavedRetainerTransfers(MapSession& session, const std::shared_ptr<MapLuaHandleResolver>& resolver);

} // namespace bahamut::map
