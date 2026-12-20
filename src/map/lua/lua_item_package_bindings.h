#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <optional>
#include <vector>

namespace bahamut::map
{

struct MapSession;

// Item-package lookup entries of the session's character, with the loaded
// packages first.
[[nodiscard]] std::vector<lua::LuaCallbackItemPackageLookupEntry> MakeItemPackageLookupEntries(const MapSession& session);

// Decoders for the recorded item-package calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageAddItemAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageAddItemsAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageRemoveItemAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackagePurchaseItemAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageRemoveItemAtSlotAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageRepairItemAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MapLuaRuntimeActionKind            kind = MapLuaRuntimeActionKind::ItemPackageRepairItem);

} // namespace bahamut::map
