#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

struct CharacterCore;

[[nodiscard]] lua::LuaCallbackArgument BuildMapLuaPlayerDescriptor(
    const MapSession&                          session,
    std::uint32_t                              zoneId,
    std::uint16_t                              zoneDayMusic,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    const MapLuaCurrentTargetEntry*            currentTarget = nullptr);

// Decoders for the recorded player and trade calls of the ordered decoder
// chain, the home point and aetheryte unlock appliers, and the position
// field applier of a coroutine result.
[[nodiscard]] MapLuaRuntimeAction MakeOwnedFoodAction(const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetHpAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetResourceAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    MapLuaRuntimeActionKind                  kind);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetClassJobAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetGrandCompanyAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerInductGrandCompanyRecruitAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeJobAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetBonusPointAllocationAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerTargetOnlyAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    MapLuaRuntimeActionKind                  kind);

[[nodiscard]] MapLuaRuntimeAction MakePlayerRaiseAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerOfferRaiseAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerAddExpAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeRosterPlayerAddExpAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetNpcLinkshellStateAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerGrantNpcLinkshellAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSimulateBattleNpcKillAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeOfferAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeCancelAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeAcceptRequestAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetPartySignAction(
    const lua::LuaCallbackTableRecordedCall& call);

// An absent or nil amount is zero; any other invalid amount rejects the call.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePushActionResultAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetModAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetFavoredAetheryteAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetVarAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerIncrementVarAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetVarExpirationAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerGraphicChangeAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    bool                                     allowActorPrefix);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSendAppearanceAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    bool                                     allowActorPrefix);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerClearVarsWithPrefixAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetLocalVarAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeStateAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetBattleModeAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] MapLuaRuntimeAction                MakePlayerDisengageAction();
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetAwayAction(
    const lua::LuaCallbackTableRecordedCall& call);
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetGearHiddenAction(
    const lua::LuaCallbackTableRecordedCall& call);
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetActionQueueEnabledAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] MapLuaRuntimeAction MakePlayerEngageAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerDoEmoteAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeMusicAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerBlockInformationRequestsAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerPlayAnimationAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] MapLuaRuntimeAction MakePlayerLogoutAction();

[[nodiscard]] MapLuaRuntimeAction MakePlayerQuitGameAction();

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetLoginDreamAction(
    const lua::LuaCallbackTableRecordedCall& call);
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetMountStateAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeSpeedAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetSNpcAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetSNpcNicknameAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSpawnTrustAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerDespawnTrustAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetTrustLoadoutAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerOrderTrustAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerLearnCommandAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerStartChocoboRentalAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetChocoboAppearanceAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerExamineAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            requesterActorId);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeAcceptAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeAddItemAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeRemoveItemAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeClearItemsAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeCloseAction(
    const lua::LuaCallbackTableRecordedCall& call);

void ApplyUnlockAetheryteNode(
    const lua::LuaCallbackTableRecordedCall& call,
    CharacterCore*                           character);

void ApplySetHomePoint(
    const lua::LuaCallbackTableRecordedCall& call,
    CharacterCore*                           character);

void ApplySetHomePointInn(
    const lua::LuaCallbackTableRecordedCall& call,
    CharacterCore*                           character);

void ApplyPlayerPositionFields(
    MapLuaRuntimeStatus&                                 status,
    const std::vector<lua::LuaCallbackTableNumberField>& numberFields);

// Decoders for the recorded equipment calls of the ordered decoder chain.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeEquipmentSetAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerEquipAbilityAction(
    const lua::LuaCallbackTableRecordedCall& call);

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeEquipmentAction(
    const lua::LuaCallbackTableRecordedCall& call);

} // namespace bahamut::map
