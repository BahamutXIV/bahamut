#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] std::vector<lua::LuaCallbackTableFunction> MakeDirectorFunctions(
    std::uint32_t directorActorId,
    bool          includeGuildleveFunctions = false);

[[nodiscard]] std::vector<lua::LuaCallbackActorLookupEntry> MakeDirectorLookupEntries(
    const MapSession& session);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeGuildleveRuntimeAction(
    const lua::LuaCallbackTableRecordedCall& call);

// Decoders for the recorded Director calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeAddDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeSetLoginDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDirectorStartDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDirectorAddMemberAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDirectorStartContentGroupAction(
    const lua::LuaCallbackTableRecordedCall& call);

} // namespace bahamut::map
