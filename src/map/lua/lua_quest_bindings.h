#pragma once

#include "lua/lua_host.h"

#include "lua_command.h"
#include "lua_runtime.h"
#include "map_lua_static_actor.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] std::vector<lua::LuaCallbackQuestLookupEntry> MakeQuestLookupEntries(
    const MapSession&                          session,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

[[nodiscard]] std::vector<lua::LuaCallbackQuestLookupEntry> MakeQuestTemplateLookupEntries(
    const std::vector<MapLuaStaticActorEntry>& staticActors);

void TranslateQuestLuaCommandsFromRecordedCalls(
    LuaCommandQueue&                                      queue,
    const std::vector<lua::LuaCallbackTableRecordedCall>& recordedCalls,
    std::uint32_t                                         playerId,
    bool                                                  includeStateMirrors = true);

// Name of the static actor with the given id, or an empty string.
[[nodiscard]] std::string FindStaticActorName(
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    std::uint32_t                              actorId);

// Only /Quest/ entries identify quests within the shared static-id band.
[[nodiscard]] bool IsQuestStaticActorId(
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    std::uint32_t                              actorId);

// Decoders for the recorded quest calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeSetQuestGraphicAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestTransitionAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestOutcomeAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestNextPhaseAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestIncCounterAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

// ClearQuestData resets flags, counters, and NPC linkshell scratch.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestClearDataAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

// ClearQuestFlags preserves counters and NPC linkshell scratch.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestClearFlagsAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

// Lua linkshell ids are one-based; the client glow index is zero-based.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestNewNpcLsMsgAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

// NPC linkshell pack position is held in server-side scratch.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestNpcLsStepAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    MapLuaRuntimeActionKind                    kind);

// Decoders for the recorded quest flag, counter and completed-quest calls of the
// ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestSetFlagAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    bool                                       targeted = false);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestSetCounterAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    bool                                       targeted = false);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerRemoveCompletedQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

[[nodiscard]] const MapLuaStaticActorEntry* FindStaticActorByName(
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    std::string_view                           actorName);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerAddQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerCompleteQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerAbandonQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors);

} // namespace bahamut::map
