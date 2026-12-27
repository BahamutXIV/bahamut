#pragma once

#include <string_view>

namespace bahamut::map
{

// Lua binding names that two or more translation units use. A name with one
// user stays beside that user.

inline constexpr std::string_view kStartDirectorFunction        = "startDirector";
inline constexpr std::string_view kAddMemberFunction            = "addMember";
inline constexpr std::string_view kStartContentGroupFunction    = "startContentGroup";
inline constexpr std::string_view kQuestNextPhaseFunction       = "nextPhase";
inline constexpr std::string_view kQuestSetQuestFlagFunction    = "setQuestFlag";
inline constexpr std::string_view kQuestIncCounterFunction      = "incrementCounter";
inline constexpr std::string_view kQuestSetCounterFunction      = "setCounter";
inline constexpr std::string_view kQuestTransitionFunction      = "transition";
inline constexpr std::string_view kQuestSettleFunction          = "settle";
inline constexpr std::string_view kQuestClearQuestDataFunction  = "clearQuestData";
inline constexpr std::string_view kQuestClearQuestFlagsFunction = "clearQuestFlags";
inline constexpr std::string_view kQuestNewNpcLsMsgFunction     = "newNpcLsMsg";
inline constexpr std::string_view kQuestReadNpcLsMsgFunction    = "readNpcLsMsg";
inline constexpr std::string_view kQuestEndNpcLsMsgsFunction    = "endOfNpcLsMsgs";
inline constexpr std::string_view kChangeWeatherFunction        = "setWeather";
inline constexpr std::string_view kSetDalamudFunction           = "setDalamud";
inline constexpr std::string_view kCreateDirectorFunction       = "createDirector";
inline constexpr std::string_view kCreateGuildleveDirectorFunction =
    "createGuildleveDirector";
inline constexpr std::string_view kCreateContentAreaFunction   = "createContentArea";
inline constexpr std::string_view kSpawnActorFunction          = "spawnActor";
inline constexpr std::string_view kChangeStateFunction         = "changeState";
inline constexpr std::string_view kContentFinishedFunction     = "contentFinished";
inline constexpr std::string_view kContentFailedFunction       = "contentFailed";
inline constexpr std::string_view kGetWorldManagerFunction     = "getWorldManager";
inline constexpr std::string_view kDoZoneChangeFunction        = "changeZone";
inline constexpr std::string_view kDoZoneChangeContentFunction = "changeZoneContent";
inline constexpr std::string_view kWarpToPublicAreaFunction    = "warpToPublicArea";
inline constexpr std::string_view kWarpToPrivateAreaFunction   = "warpToPrivateArea";
inline constexpr std::string_view kWarpToAetheryteFunction     = "warpToAetheryte";
inline constexpr std::string_view kWarpToPositionFunction      = "warpToPosition";
inline constexpr std::string_view kDoPlayerMoveInZoneFunction  = "movePlayerInZone";
inline constexpr std::string_view kJailPlayerFunction          = "jailPlayer";
inline constexpr std::string_view kPardonPlayerFunction        = "pardonPlayer";
inline constexpr std::string_view kSetPlayerLevelFunction      = "setPlayerLevel";
inline constexpr std::string_view kToggleImmortalFunction      = "toggleImmortal";
inline constexpr std::string_view kToggleGmBadgeFunction       = "toggleGmBadge";
inline constexpr std::string_view kSpawnBattleNpcByIdFunction  = "spawnBattleNpcById";
inline constexpr std::string_view kReleasePlayerFunction       = "releasePlayer";
inline constexpr std::string_view kWarpToActorFunction         = "warpToActor";
inline constexpr std::string_view kMovePlayerToActorFunction   = "movePlayerToActor";
inline constexpr std::string_view kGmBehestFunction            = "gmBehest";
inline constexpr std::string_view kGmAcceptGuildleveFunction   = "gmAcceptGuildleve";
inline constexpr std::string_view kGmRestoreAllowanceFunction  = "gmRestoreGuildleveAllowance";
inline constexpr std::string_view kSpawnAmbientMobFunction     = "spawnAmbientMob";
inline constexpr std::string_view kDespawnAmbientMobFunction   = "despawnAmbientMob";
inline constexpr std::string_view kDespawnActorFunction        = "despawnActor";
inline constexpr std::string_view kSetActorStateFunction       = "setActorState";
inline constexpr std::string_view kEngageContentBattleNpcFunction =
    "engageContentBattleNpc";
inline constexpr std::string_view kSetModFunction               = "setMod";
inline constexpr std::string_view kMoveToFunction               = "moveTo";
inline constexpr std::string_view kSetQuestGraphicFunction      = "setQuestGraphic";
inline constexpr std::string_view kGetLuaInstanceFunction       = "getLuaInstance";
inline constexpr std::string_view kOnSignalFunction             = "onSignal";
inline constexpr std::string_view kGetWorldMasterFunction       = "getWorldMaster";
inline constexpr std::string_view kGetStaticActorFunction       = "getStaticActor";
inline constexpr std::string_view kGetStaticActorByIdFunction   = "getStaticActorById";
inline constexpr std::string_view kSendMessageFunction          = "sendMessage";
inline constexpr std::string_view kSendGameMessageFunction      = "sendGameMessage";
inline constexpr std::string_view kSendKeyItemObtainedFunction  = "sendKeyItemObtained";
inline constexpr std::string_view kBroadcastGameMessageFunction = "broadcastGameMessage";
inline constexpr std::string_view kSendGameMessageCustomSenderFunction =
    "sendGameMessageCustomSender";
inline constexpr std::string_view kSendGameMessageLocalizedDisplayNameFunction =
    "sendGameMessageLocalizedDisplayName";
inline constexpr std::string_view kSendUserDataFunction                = "sendUserData";
inline constexpr std::string_view kItemPackageAddItemFunction          = "addItem";
inline constexpr std::string_view kItemPackageAddItemsFunction         = "addItems";
inline constexpr std::string_view kItemPackageRemoveItemFunction       = "removeItem";
inline constexpr std::string_view kItemPackageRemoveItemAtSlotFunction = "removeItemAtSlot";
inline constexpr std::string_view kItemPackageRepairItemFunction       = "repairItemAtSlot";
inline constexpr std::string_view kItemPackageRepairItemNpcFunction    = "repairItemAtSlotForGil";
// Takes one repairItemAtSlotForGil argument group per item.
inline constexpr std::string_view kItemPackageRepairItemsNpcFunction  = "repairItemsForGil";
inline constexpr std::string_view kEquipmentSetFunction               = "set";
inline constexpr std::string_view kAddStatusEffectFunction            = "addStatusEffect";
inline constexpr std::string_view kRemoveStatusEffectFunction         = "removeStatusEffect";
inline constexpr std::string_view kReplaceEffectFunction              = "replaceEffect";
inline constexpr std::string_view kSetHpFunction                      = "setHP";
inline constexpr std::string_view kSetMaxHpFunction                   = "setMaxHP";
inline constexpr std::string_view kSetMpFunction                      = "setMP";
inline constexpr std::string_view kSetMaxMpFunction                   = "setMaxMP";
inline constexpr std::string_view kSetTpFunction                      = "setTP";
inline constexpr std::string_view kSetClassJobFunction                = "setClassJob";
inline constexpr std::string_view kChangeJobFunction                  = "changeJob";
inline constexpr std::string_view kSetBonusPointAllocationFunction    = "setBonusPointAllocation";
inline constexpr std::string_view kResetBonusPointAllocationFunction  = "resetBonusPointAllocation";
inline constexpr std::string_view kRaiseFunction                      = "raise";
inline constexpr std::string_view kOfferRaiseFunction                 = "offerRaise";
inline constexpr std::string_view kResetRecastsFunction               = "resetRecasts";
inline constexpr std::string_view kResolveRaiseOfferFunction          = "resolveRaiseOffer";
inline constexpr std::string_view kResolvePartyTeleportOfferFunction  = "resolvePartyTeleportOffer";
inline constexpr std::string_view kPushActionResultFunction           = "pushActionResult";
inline constexpr std::string_view kPlayerAddExpFunction               = "addExp";
inline constexpr std::string_view kPlayerAddQuestFunction             = "addQuest";
inline constexpr std::string_view kPlayerCompleteQuestFunction        = "completeQuest";
inline constexpr std::string_view kPlayerAbandonQuestFunction         = "abandonQuest";
inline constexpr std::string_view kPlayerRemoveCompletedQuestFunction = "removeCompletedQuest";
inline constexpr std::string_view kPlayerSetVarFunction               = "setCharVar";
inline constexpr std::string_view kPlayerIncrementVarFunction         = "incrementCharVar";
inline constexpr std::string_view kPlayerSetVarExpirationFunction     = "setCharVarExpiration";
inline constexpr std::string_view kPlayerClearVarsWithPrefixFunction  = "clearVarsWithPrefix";
inline constexpr std::string_view kPlayerSetLocalVarFunction          = "setLocalVar";
inline constexpr std::string_view kSetHomePointFunction               = "setHomePoint";
inline constexpr std::string_view kSetHomePointInnFunction            = "setHomePointInn";
inline constexpr std::string_view kSetFavoredAetheryteFunction        = "setFavoredAetheryte";
inline constexpr std::string_view kSetGrandCompanyFunction            = "setGrandCompany";
inline constexpr std::string_view kInductGrandCompanyRecruitFunction  = "inductGrandCompanyRecruit";
inline constexpr std::string_view kUnlockAetheryteNodeFunction        = "unlockAetheryteNode";
inline constexpr std::string_view kGraphicChangeFunction              = "graphicChange";
inline constexpr std::string_view kSendAppearanceFunction             = "sendAppearance";
inline constexpr std::string_view kChangeMusicFunction                = "changeMusic";
inline constexpr std::string_view kBlockInformationRequestsFunction   = "blockInformationRequests";
inline constexpr std::string_view kResetMusicFunction                 = "resetMusic";
inline constexpr std::string_view kPlayAnimationFunction              = "playAnimation";
inline constexpr std::string_view kReloadGlobalFunction               = "reloadGlobal";
inline constexpr std::string_view kSetCalamityModeFunction            = "setCalamityMode";
inline constexpr std::string_view kReloadScriptFunction               = "reloadScript";
inline constexpr std::string_view kLogoutFunction                     = "logout";
inline constexpr std::string_view kQuitGameFunction                   = "quitGame";
inline constexpr std::string_view kDisengageFunction                  = "disengage";
inline constexpr std::string_view kSetAwayFunction                    = "setAway";
inline constexpr std::string_view kSetGearHiddenFunction              = "setGearHidden";
inline constexpr std::string_view kSetActionQueueEnabledFunction      = "setActionQueueEnabled";
inline constexpr std::string_view kEngageFunction                     = "engage";
inline constexpr std::string_view kSetMountStateFunction              = "setMountState";
inline constexpr std::string_view kChangeSpeedFunction                = "changeSpeed";
inline constexpr std::string_view kStartChocoboRentalFunction =
    "startChocoboRental";
inline constexpr std::string_view kSetChocoboAppearanceFunction =
    "setChocoboAppearance";
inline constexpr std::string_view kSetSNpcFunction           = "setSNpc";
inline constexpr std::string_view kSetSNpcNicknameFunction   = "setSNpcNickname";
inline constexpr std::string_view kGrantNpcLinkshellFunction = "grantNpcLinkshell";
inline constexpr std::string_view kLearnCommandFunction      = "learnCommand";
inline constexpr std::string_view kExaminePlayerFunction     = "examinePlayer";
inline constexpr std::string_view kChangeEquipmentFunction   = "changeEquipment";
inline constexpr std::string_view kEquipAbilityFunction      = "equipAbility";
inline constexpr std::string_view kSetEventStatusFunction    = "setEventStatus";
inline constexpr std::string_view kSpawnRetainerFunction     = "spawnRetainer";
inline constexpr std::string_view kDespawnRetainerFunction   = "despawnRetainer";
inline constexpr std::string_view kSpawnTrustFunction        = "spawnTrust";
inline constexpr std::string_view kDespawnTrustFunction      = "despawnTrust";
inline constexpr std::string_view kClearTrustsFunction       = "clearTrusts";
inline constexpr std::string_view kGetTrustsFunction         = "getTrusts";
inline constexpr std::string_view kSetTrustLoadoutFunction   = "setTrustLoadout";
inline constexpr std::string_view kOrderTrustFunction        = "orderTrust";
inline constexpr std::string_view kIsTrustFunction           = "isTrust";
inline constexpr std::string_view kDoEmoteFunction           = "doEmote";
inline constexpr std::string_view kSetPartySignFunction      = "setPartySign";
inline constexpr std::string_view kAcceptTradeFunction       = "acceptTrade";
inline constexpr std::string_view kAddTradeItemFunction      = "addTradeItem";
inline constexpr std::string_view kRemoveTradeItemFunction   = "removeTradeItem";
inline constexpr std::string_view kClearTradeItemsFunction   = "clearTradeItems";
inline constexpr std::string_view kCloseTradeTransactionFunction =
    "closeTradeTransaction";
inline constexpr std::string_view kRunEventFunctionFunction      = "runEventFunction";
inline constexpr std::string_view kKickEventFunction             = "kickEvent";
inline constexpr std::string_view kKickCommandEventFunction      = "kickCommandEvent";
inline constexpr std::string_view kEndEventFunction              = "endEvent";
inline constexpr std::string_view kSetNpcLinkshellStateFunction  = "setNpcLinkshellState";
inline constexpr std::string_view kSimulateBattleNpcKillFunction = "simulateBattleNpcKill";
inline constexpr std::string_view kSetBattleModeFunction         = "setBattleMode";
inline constexpr std::string_view kAddDirectorFunction           = "addDirector";
inline constexpr std::string_view kSetLoginDreamFunction         = "setLoginDream";
inline constexpr std::string_view kSetLoginDirectorFunction      = "setLoginDirector";

} // namespace bahamut::map
