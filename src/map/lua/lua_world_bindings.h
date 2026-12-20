#pragma once

#include "lua/lua_host.h"

#include "lua_host_runtime.h"
#include "lua_runtime.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] lua::LuaCallbackTableFunction MakeWorldManagerFunction(
    std::vector<lua::LuaCallbackActorLookupEntry> worldActorLookupEntries,
    std::vector<lua::LuaCallbackActorLookupEntry> playerLookupEntries,
    std::span<const MapLuaZoneEntry>              zones,
    std::span<const std::int32_t>                 zoneEntranceDefaults,
    std::span<const MapContentBattleSpawnPoint>   mobSpawnPoints,
    std::uint32_t                                 nextDirectorId);

// Decoders for the recorded world-manager and party calls of the ordered
// decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerMoveInZoneAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerZoneChangeAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerPlayerAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaRuntimeActionKind                  kind);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerSetPlayerLevelAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToPrivateAreaAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerReleasePlayerAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToActorAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerAmbientMobAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaRuntimeActionKind                  kind);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerSpawnActorAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerActorAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaRuntimeActionKind                  kind);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerSetActorStateAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerMovePlayerToActorAction(
    const lua::LuaCallbackTableRecordedCall& call);

// The verb travels in the action message; the apply replies in the behest voice.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerGmBehestAction(
    const lua::LuaCallbackTableRecordedCall& call);

// Both GM Guildleve calls carry one regional id.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerGmGuildleveAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MapLuaRuntimeActionKind            kind);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToPublicAreaAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToAetheryteAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToPositionAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerZoneChangeContentAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellCreateAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellChangeActiveAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellInviteAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellCancelInviteAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellLeaveAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellKickAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellRankChangeAction(
    const lua::LuaCallbackTableRecordedCall& call);

// Dispatches on the target argument's Lua type: a string is the name form,
// a number or actor id is the actor-id form. Any other type is malformed.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePartyRequestAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaPartyRequest                       nameRequest,
    MapLuaPartyRequest                       actorIdRequest);

[[nodiscard]] bool IsWorldServiceRequestFunction(std::string_view name);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldServiceRequestAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] lua::LuaCallbackTableFunction MakeWorldMasterFunction();

[[nodiscard]] lua::LuaCallbackTableFunction MakeLuaInstanceFunction();

} // namespace bahamut::map
