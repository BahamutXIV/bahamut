#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] std::vector<lua::LuaCallbackTableFunction> MakeZoneObjectFunctions(
    std::uint32_t effectiveZoneId,
    std::uint32_t nextDirectorId,
    std::uint32_t nextContentAreaId,
    double        activeContentAreaId);

// Decoders for the recorded zone calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateGuildleveContentAreaAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateGuildleveDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateContentAreaAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreatePartyContentAreaAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneChangeWeatherAction(
    const lua::LuaCallbackTableRecordedCall& call);

// The whole byte range is meaningful.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneSetDalamudAction(
    const lua::LuaCallbackTableRecordedCall& call);

} // namespace bahamut::map
