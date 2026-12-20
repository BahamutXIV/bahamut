#pragma once

#include "lua/lua_host.h"

#include "director/mob_spawn_points.h"
#include "lua_runtime.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::map
{

// Decoders for the recorded content area and content actor calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaSpawnActorAction(
    const lua::LuaCallbackTableRecordedCall& call);

// The trust hint call a content area method name stands for; nullopt for any other name.
[[nodiscard]] std::optional<ContentTrustHintKind> ContentTrustHintKindOf(std::string_view methodName);

// Decodes a recorded hint call: (contentAreaId, areaGeneration, arguments...). A call with a
// missing or non-finite argument yields nothing.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaTrustHintAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaEngageBattleNpcAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MobSpawnPoints&                    mobSpawnPoints);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetHpAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorMoveToAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorWarpAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetTargetableAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorRefreshMapMarkerAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorAddBaseEnmityAction(
    const lua::LuaCallbackTableRecordedCall& call);

// A cut of 1 through maxAmount points; a larger or non-negative delta yields nothing.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorEnmityCutAction(
    const lua::LuaCallbackTableRecordedCall& call, std::uint16_t maxAmount);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetModAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorUseSkillAtAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorPlayActionAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorEngageAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorClearEnmityAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetAttackableAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetSubStatModeAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetSubStatGuardAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetChantAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorAddAutoAttackAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorPlayAnimationAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorClearAutoAttacksAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorRemoveEnmityAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaContentFinishedAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaContentFailedAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaSpawnBattleNpcAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MobSpawnPoints&                    mobSpawnPoints);

} // namespace bahamut::map
