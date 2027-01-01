#pragma once

#include "../approach_doors.h"

#include "crafting/synthesis_actions.h"
#include "gathering/gathering_actions.h"

#include "actor/status_effect.h"
#include "battle/battle_command_request.h"
#include "data/enums/status_effect.h"
#include "gm_command_parser.h"
#include "inventory/armoire.h"
#include "inventory/item_persistence.h"
#include "inventory/repair.h"
#include "lua/lua_host.h"
#include "lua/lua_status_effect.h"
#include "lua/map_lua_guildleve_data.h"
#include "lua/map_lua_item_data.h"
#include "lua/map_lua_recipe.h"
#include "lua/map_lua_static_actor.h"
#include "mob/mob_state.h"
#include "protocol/game/support/lua_params.h"
#include "session/event_state.h"
#include "utils/charutils.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

class QuestEnpcRegistry;
class GatheringCatalog;
class FishingCatalog;
class AirshipCatalog;
class FerryCatalog;
class MobBehaviorCatalog;
class PlayerRegistry;
class MapSessionContainer;
class StatusEffectCatalog;
struct MapSession;

struct AllSaintsWakeClockSample
{
    std::uint64_t unixMillis = 0;
    int           localMonth = 1;
    int           localDay   = 1;
};

using AllSaintsWakeClock = std::function<AllSaintsWakeClockSample()>;

struct AllSaintsWakeState
{
    bool active = false;
    bool night  = false;
    // Changes only when activation or nighttime population changes.
    std::uint64_t generation = 0;
};

struct AllSaintsWakeHome
{
    CharacterPosition imp;
    CharacterPosition basket;
};

struct AllSaintsWakeCity
{
    std::array<std::uint32_t, 2>   zones{};
    std::array<std::uint32_t, 2>   layouts{};
    std::uint32_t                  runnerClassId = 0;
    std::string                    runnerName;
    std::uint32_t                  runnerZoneId = 0;
    std::uint32_t                  impZoneId    = 0;
    std::array<std::uint32_t, 3>   disguiseClasses{};
    std::uint32_t                  impSlots = 0;
    CharacterPosition              runnerHome;
    std::vector<AllSaintsWakeHome> homes;
};

struct AllSaintsWakePrize
{
    std::uint32_t itemId     = 0;
    std::uint32_t cookieCost = 0;
    std::int32_t  menuReturn = 0;
};

struct AllSaintsWakeRiddle
{
    std::uint32_t                question = 0;
    std::array<std::uint32_t, 5> candidates{};
};

struct AllSaintsWakeDefinition
{
    std::uint16_t                     weatherId                   = 0;
    std::uint16_t                     musicId                     = 0;
    std::uint32_t                     questId                     = 0;
    std::uint32_t                     basketClassId               = 0;
    std::uint32_t                     cookieItemId                = 0;
    std::uint32_t                     correctCookies              = 0;
    std::uint32_t                     wrongCookies                = 0;
    std::uint32_t                     basketCookies               = 0;
    std::uint32_t                     basketLifetimeEorzeaMinutes = 0;
    std::uint64_t                     impLeaseMillis              = 0;
    std::uint64_t                     impFinalizeDelayMillis      = 0;
    std::uint64_t                     impRespawnMillis            = 0;
    double                            minimumImpDistance          = 0.0;
    double                            minimumBasketDistance       = 0.0;
    std::vector<AllSaintsWakeCity>    cities;
    std::array<AllSaintsWakePrize, 4> prizes{};
    std::vector<AllSaintsWakeRiddle>  riddles;
};

enum class AllSaintsWakeOperation
{
    Inspect,
    ClaimImp,
    AnswerImp,
    ReleaseImp,
    SearchBasket,
    ExchangePrize
};

// Resolver stamps identify the dispatch, never a class reused by a later spawn.
struct AllSaintsWakeRequest
{
    AllSaintsWakeOperation operation             = AllSaintsWakeOperation::Inspect;
    std::uint32_t          sessionId             = 0;
    std::uint64_t          sessionGeneration     = 0;
    std::uint32_t          characterId           = 0;
    std::uint32_t          zoneId                = 0;
    std::uint64_t          instanceGeneration    = 0;
    std::uint32_t          actorId               = 0;
    std::uint64_t          actorGeneration       = 0;
    std::uint64_t          eventGeneration       = 0;
    std::uint64_t          interactionGeneration = 0;
    std::uint64_t          claimId               = 0;
    std::int32_t           choice                = 0;
    // Opaque quest run and completion stamp; text preserves every hash bit in Lua.
    std::string questIdentity;
};

struct AllSaintsWakeResult
{
    bool                         applied  = false;
    std::string                  refusal  = "unavailable";
    std::uint64_t                claimId  = 0;
    std::uint32_t                question = 0;
    std::array<std::uint32_t, 3> choices{};
    std::uint32_t                expectedChoice = 0;
    std::uint32_t                quantity       = 0;
    InventorySaveResult          resultCode     = InventorySaveResult::NotSaved;
    std::string                  questIdentity;
};

using MapLuaAllSaintsWakeHandler     = std::function<AllSaintsWakeResult(const AllSaintsWakeRequest&)>;
using MapLuaAllSaintsWakeStateSource = std::function<AllSaintsWakeState()>;

struct MapLuaGatheringPointActorBinding
{
    std::uint32_t actorId       = 0;
    std::uint32_t pointId       = 0;
    std::uint32_t zoneId        = 0;
    bool          hidden        = false;
    bool          requiresTruth = false;
};

enum class MapLuaHookKind
{
    OnBeginLogin,
    OnLogin,
    OnZoneIn,
    Quest,
    Actor,
    Director,
    Content,
    Event,
    Effect,
    BattleCommand,
    GatheringAction,
    Update,
    GmCommand,
    OnZoneInComplete,
    OnClassLevelChanged
};

enum class MapLuaRuntimeError
{
    None,
    HookFailed,
    ActionFailed
};

enum class MapLuaCraftInventoryOperationKind
{
    AddItem,
    RemoveItem,
    RemoveItemAtSlot
};

struct MapLuaCraftInventorySourceItem
{
    std::uint16_t packageId    = 0;
    std::uint32_t itemId       = 0;
    std::uint16_t slot         = 0;
    std::uint64_t serverItemId = 0;
};

struct MapLuaCraftInventoryOperation
{
    MapLuaCraftInventoryOperationKind             kind         = MapLuaCraftInventoryOperationKind::AddItem;
    std::uint16_t                                 packageId    = 0;
    std::uint32_t                                 itemId       = 0;
    std::uint32_t                                 quantity     = 0;
    std::uint16_t                                 quality      = 1;
    bool                                          hasQuality   = false;
    std::uint16_t                                 slot         = 0;
    std::uint64_t                                 serverItemId = 0;
    std::optional<MapLuaCraftInventorySourceItem> sourceItem;
};

using MapLuaCraftInventoryBatchHandler = std::function<std::string(
    std::span<const MapLuaCraftInventoryOperation>)>;

// One request per command dispatch; the native handler freezes its outcome so a
// repeated call in the same dispatch never issues a second change.
struct MapLuaBazaarPurchaseRequest
{
    std::uint32_t sellerActorId  = 0;
    std::uint8_t  itemRefUnknown = 0;
    std::uint16_t packageId      = 0;
    std::uint16_t slot           = 0;
    std::uint32_t quantity       = 0;
    std::uint32_t quotedTotal    = 0;
    std::uint32_t itemId         = 0;

    bool settle = false;

    // Deal and Undeal act on the caller's own Bazaar and ride the same
    // per-dispatch handler. They reuse sellerActorId (the item reference actor),
    // itemRefUnknown, packageId, slot and quantity; settle and quotedTotal do
    // not apply to them. unitPrice is the Deal price for one item.
    enum class Operation : std::uint8_t
    {
        Purchase,
        Deal,
        Undeal,
        RepairOrder,
        RepairDeal,
        RepairUndeal,
        Repair,
        RepairEquipped
    };

    Operation     operation = Operation::Purchase;
    std::uint32_t mode      = 0;
    std::uint32_t unitPrice = 0;

    bool operator==(const MapLuaBazaarPurchaseRequest&) const = default;
};

struct MapLuaBazaarPurchasePreparation
{
    bool                        pending = false;
    std::string                 error   = "unavailable";
    MapLuaBazaarPurchaseRequest request;
    CharacterInventoryItem      listing;
    std::uint32_t               unitPrice = 0;
    CharacterCore               buyerCopy;
    CharacterCore               sellerCopy;
    bool                        applied = false;
    std::vector<ItemChange>     buyerChanges;
    std::vector<ItemChange>     sellerChanges;
};

using MapLuaBazaarPurchaseHandler = std::function<MapLuaBazaarPurchasePreparation(const MapLuaBazaarPurchaseRequest&)>;

enum class MapLuaMedicineUseKind : std::uint8_t
{
    Resource,
    Protect,
    Attribute,
    Tonic,
    Harmful,
    Cleanse
};

struct MapLuaResourceMedicineRequest
{
    std::uint32_t         actorId   = 0;
    std::uint16_t         packageId = 0;
    std::uint16_t         slot      = 0;
    MapLuaMedicineUseKind kind      = MapLuaMedicineUseKind::Resource;
};

struct MapLuaAttributeMedicineAmount
{
    std::uint32_t modifierId = 0U;
    std::uint32_t percent    = 0U;
    std::uint32_t cap        = 0U;
};

struct MapLuaAttributeMedicineDefinition
{
    std::uint32_t                                statusId       = 0U;
    std::uint32_t                                duration       = 0U;
    std::uint32_t                                recast         = 0U;
    std::size_t                                  attributeCount = 0U;
    std::array<MapLuaAttributeMedicineAmount, 2> attributes{};
};

struct MapLuaTonicMedicineDefinition
{
    std::uint32_t recast = 0U;
};

struct MapLuaCleanseMedicineDefinition
{
    std::uint32_t                recast      = 0U;
    std::size_t                  statusCount = 0U;
    std::array<std::uint32_t, 2> statusIds{};
};

struct MapLuaHarmfulMedicineDefinition
{
    std::uint32_t duration           = 0U;
    std::uint32_t recast             = 0U;
    std::uint32_t statusId           = 0U;
    std::uint32_t secondaryStatusId  = 0U;
    std::uint32_t magnitude          = 0U;
    std::uint32_t secondaryMagnitude = 0U;
};

struct MapLuaProtectMedicineDefinition
{
    std::uint32_t duration = 0;
    std::uint32_t recast   = 0;
    std::uint32_t statusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect);
};

struct MapLuaResourceMedicineDefinition
{
    std::uint32_t hpPercent = 0;
    std::uint32_t hpCap     = 0;
    std::uint32_t mpPercent = 0;
    std::uint32_t mpCap     = 0;
    std::uint32_t recast    = 0;
};

using MapLuaResourceMedicineHandler = std::function<bool(const MapLuaResourceMedicineRequest&)>;

struct MapLuaMateriaConversionRequest
{
    std::uint32_t actorId   = 0;
    std::uint16_t packageId = 0;
    std::uint16_t slot      = 0;
};

struct MapLuaMateriaConversionResult
{
    bool          applied  = false;
    bool          replayed = false;
    std::uint32_t itemId   = 0;
    std::uint8_t  quality  = 0;
    std::string   error;
};

using MapLuaMateriaConversionHandler = std::function<MapLuaMateriaConversionResult(const MapLuaMateriaConversionRequest&)>;

struct MapLuaMateriaMeldRequest
{
    std::uint32_t actorId            = 0;
    std::uint16_t equipmentPackageId = 0;
    std::uint16_t equipmentSlot      = 0;
    std::uint16_t materiaPackageId   = 0;
    std::uint16_t materiaSlot        = 0;
    bool          commit             = false;
};

struct MapLuaMateriaMeldResult
{
    bool          ok              = false;
    std::uint32_t equipmentItemId = 0;
    std::uint32_t materiaItemId   = 0;
    bool          polishMax       = false;
    std::string   error;
};

using MapLuaMateriaMeldHandler = std::function<MapLuaMateriaMeldResult(const MapLuaMateriaMeldRequest&)>;

enum class MapLuaArmoireOperation
{
    Open,
    Store,
    Retrieve
};

struct MapLuaArmoireRequest
{
    MapLuaArmoireOperation operation = MapLuaArmoireOperation::Open;
    std::uint32_t          actorId   = 0;
    std::uint32_t          catalogId = 0;
};

using MapLuaArmoireResult  = ArmoireOperationResult;
using MapLuaArmoireHandler = std::function<MapLuaArmoireResult(const MapLuaArmoireRequest&)>;

// Personal chocobo issuance: one native outcome that consumes the lender's
// issuance, grants the whistle and records ownership.
struct MapLuaChocoboIssuanceRequest
{
    std::uint32_t actorId        = 0;
    std::uint32_t issuanceItemId = 0;
    std::uint8_t  appearanceId   = 0;
    std::string   name;
};

struct MapLuaChocoboIssuanceResult
{
    bool        applied = false;
    std::string error;
};

using MapLuaChocoboIssuanceHandler = std::function<MapLuaChocoboIssuanceResult(const MapLuaChocoboIssuanceRequest&)>;

struct MapLuaAirshipRequest
{
    std::uint32_t characterId = 0;
    std::string   operation;
    std::uint32_t attendantClassId = 0;
    std::uint8_t  choice           = 0;
};

struct MapLuaAirshipResult
{
    std::string         status = "refused";
    std::uint32_t       fare   = 0;
    std::optional<bool> ticketState;
    // Ferry commands share this handler. The departure is unix seconds, or 0 when none.
    std::int64_t departure = 0;
};

using MapLuaAirshipHandler = std::function<MapLuaAirshipResult(const MapLuaAirshipRequest&)>;

struct MapLuaGrandCompanyPromotionResult
{
    bool          applied = false;
    std::string   refusal = "unavailable";
    std::uint32_t rank    = 0;
    std::uint64_t balance = 0;
};

using MapLuaGrandCompanyPromotionHandler  = std::function<MapLuaGrandCompanyPromotionResult(std::uint32_t, std::uint32_t, std::uint32_t)>;
using MapLuaGrandCompanyEnlistmentHandler = std::function<MapLuaGrandCompanyPromotionResult(std::uint32_t, std::uint32_t)>;

// The nine arguments of player:deliverGrandCompanySupply, in Lua order.
using MapLuaGrandCompanySupplyArguments = std::array<std::uint32_t, 9>;

struct MapLuaGrandCompanySupplyResult
{
    bool          applied   = false;
    std::string   refusal   = "unavailable";
    std::uint32_t quantity  = 0;
    std::uint32_t delivered = 0;
    std::uint32_t seals     = 0;
};

using MapLuaGrandCompanySupplyHandler = std::function<MapLuaGrandCompanySupplyResult(std::uint32_t, const MapLuaGrandCompanySupplyArguments&)>;

enum class MapLuaSynthesisOperation
{
    Begin,
    Complete,
    Cancel
};

struct MapLuaSynthesisRequest
{
    MapLuaSynthesisOperation                       operation;
    const MapLuaRecipeEntry*                       recipe = nullptr;
    std::span<const MapLuaCraftInventoryOperation> operations;
    std::string_view                               token;
    std::uint16_t                                  toolSlot         = 0;
    std::uint32_t                                  experience       = 0;
    bool                                           local            = false;
    std::uint32_t                                  localGuildleveId = 0;
    std::uint8_t                                   localVariant     = 0;
    std::uint64_t                                  localGeneration  = 0;
    std::span<const MapLuaLocalGuildleveEntry>     localDefinitions;
    std::optional<double>                          finalQuality;
    std::uint32_t                                  qualityBonusPercent = 0;
};

struct MapLuaSynthesisResult
{
    std::string   token;
    std::string   error;
    std::uint32_t paidExperience{};
};

using MapLuaSynthesisSessionHandler = std::function<MapLuaSynthesisResult(const MapLuaSynthesisRequest&)>;

using MapLuaDolMethodHandler = std::function<std::optional<lua::LuaHandleValue>(
    std::uint32_t                        actorId,
    std::string_view                     method,
    std::span<const lua::LuaHandleValue> arguments)>;

using MapLuaBehestHandler = std::function<std::optional<lua::LuaHandleValue>(
    std::uint32_t sessionId, std::uint64_t generation, std::string_view method, std::span<const lua::LuaHandleValue> arguments)>;

using MapLuaGuildleveRewardHandler      = MapLuaDolMethodHandler;
using MapLuaGuildleveInteractionHandler = MapLuaDolMethodHandler;

// Identifies the engine dispatch that is allowed to apply a quest Prog
// transition. This is server-owned provenance; Lua cannot select it.
enum class MapLuaDispatchProvenance
{
    None,
    EventStart,
    EventFinish,
    CoroutineComplete,
    CoroutineParked,
};

struct MapLuaFoodAttribute
{
    std::uint32_t               modifierId = 0;
    std::optional<std::int32_t> flat;
    std::optional<std::int32_t> percent;
    std::optional<std::int32_t> cap;
};

struct MapLuaFoodDefinition
{
    std::uint32_t                    itemId            = 0;
    std::uint32_t                    duration          = 0;
    std::uint32_t                    recast            = 0;
    std::uint32_t                    experiencePercent = 0;
    std::vector<MapLuaFoodAttribute> attributes;
};

struct MapLuaOwnedFoodRequest
{
    std::uint16_t packageId     = 0;
    std::uint16_t slot          = 0;
    std::uint64_t serverItemId  = 0;
    std::uint32_t itemId        = 0;
    std::uint32_t quantity      = 0;
    std::uint8_t  quality       = 0;
    std::uint32_t targetActorId = 0;
    std::uint32_t eventOwner    = 0;
    std::uint8_t  eventType     = 0;
    std::string   eventName;
};

// One call of the content area's trust hint API (setTrustArena through avoidTrustCommand).
enum class ContentTrustHintKind : std::uint8_t
{
    SetArena,
    SetBossRing,
    AddHazard,
    AddHazardLine,
    ClearHazard,
    SetPriorityTarget,
    SetRetreat,
    ClearRetreat,
    SetGather,
    SetRecover,
    ClearGather,
    AvoidCommand,
};

enum class MapLuaRuntimeActionKind
{
    SendSignal,
    SendGameMessage,
    BroadcastGameMessage,
    SendGameMessageCustomSender,
    SendGameMessageDisplayIdSender,
    SendMessage,
    ItemPackageAddItem,
    ItemPackageAddItems,
    ItemPackageRemoveItem,
    ItemPackageRemoveItemAtSlot,
    ItemPackageRepairItem,
    ItemPackageRepairItemNpc,
    // Pays purchasePrice of purchaseCurrencyItemId for the item fields.
    ItemPackagePurchaseItem,
    PlayerUseFood,
    PlayerOpenWorldCoffer,
    EquipmentSet,
    StatusEffectAdd,
    StatusEffectRemove,
    StatusEffectReplace,
    StatusEffectUpdate,
    PlayerSetHp,
    PlayerSetMaxHp,
    PlayerSetMp,
    PlayerSetMaxMp,
    PlayerSetTp,
    PlayerSetClassJob,
    PlayerSetGrandCompany,
    PlayerInductGrandCompanyRecruit,
    PlayerChangeJob,
    PlayerSetBonusPointAllocation,
    PlayerResetBonusPointAllocation,
    PlayerRaise,
    PlayerOfferRaise,
    PlayerResetRecasts,
    PlayerResolveRaiseOffer,
    PlayerResolvePartyTeleportOffer,
    PlayerReturnHome,
    WorldManagerDoZoneChange,
    WorldManagerDoZoneChangeContent,
    WorldManagerJailPlayer,
    WorldManagerPardonPlayer,
    WorldManagerSetPlayerLevel,
    WorldManagerToggleImmortal,
    WorldManagerToggleGmBadge,
    WorldManagerGmBehest,
    WorldManagerGmAcceptGuildleve,
    WorldManagerGmRestoreGuildleveAllowance,
    WorldManagerWarpToPublicArea,
    WorldManagerWarpToPrivateArea,
    WorldManagerWarpToAetheryte,
    WorldManagerReleasePlayer,
    WorldManagerWarpToActor,
    WorldManagerMovePlayerToActor,
    WorldManagerSpawnActor,
    WorldManagerDespawnActor,
    WorldManagerSetActorState,
    WorldManagerSpawnAmbientMob,
    WorldManagerDespawnAmbientMob,
    WorldManagerDoPlayerMoveInZone,
    WorldManagerRequestLinkshellCreate,
    WorldManagerRequestLinkshellModify,
    WorldManagerRequestLinkshellDisband,
    WorldManagerRequestLinkshellChangeActive,
    WorldManagerRequestLinkshellInviteMember,
    WorldManagerRequestLinkshellCancelInvite,
    WorldManagerRequestLinkshellLeave,
    WorldManagerRequestLinkshellKick,
    WorldManagerRequestLinkshellRankChange,
    WorldManagerRequestPartyChange,
    WorldManagerRequestGroupInviteResult,
    WorldManagerRequestTradeOffer,
    WorldManagerRequestTradeCancel,
    WorldManagerRequestTradeAccept,
    PlayerSetPartySign,
    PlayerSetAway,
    SetActorQuestGraphic,
    ActorPlayBgAnimation,
    SetEventStatus,
    SpawnRetainer,
    DespawnRetainer,
    RefreshRetainerRoster,
    SendUserData,
    RunEventFunction,
    KickEvent,
    KickCommandEvent,
    EndEvent,
    PlayerDisengage,
    PlayerChangeState,
    PlayerSetBattleMode,
    PlayerDoEmote,
    PlayerChangeMusic,
    PlayerBlockInformationRequests,
    PlayerPlayAnimation,
    PlayerSetNpcLinkshellState,
    PlayerSimulateBattleNpcKill,
    ReloadScriptFile,
    PlayerSetCalamityMode,
    PlayerLogout,
    PlayerQuitGame,
    PlayerSetMountState,
    PlayerSetLoginDream,
    PlayerChangeSpeed,
    PlayerSetMovementSpeed,
    PlayerStartChocoboRental,
    PlayerSetChocoboAppearance,
    PlayerSetSNpc,
    PlayerSetSNpcNickname,
    PlayerLearnCommand,
    PlayerExamine,
    PlayerChangeEquipment,
    PlayerEquipAbility,
    ZoneChangeWeather,
    ZoneSetDalamud,
    TradeAccept,
    TradeAddItem,
    TradeRemoveItem,
    TradeClearItems,
    TradeCloseTransaction,
    ZoneCreateDirector,
    ZoneCreateContentArea,
    ContentAreaSpawnActor,
    ContentAreaSpawnBattleNpc,
    ContentAreaEngageBattleNpc,
    ContentActorSetHp,
    ContentActorMoveTo,
    ContentActorAddBaseEnmity,
    ContentActorSetMod,
    ContentActorSetMobMod,
    ContentActorUseSkillAt,
    ContentActorEngage,
    ContentActorClearEnmity,
    ContentActorSetAttackable,
    ContentActorSetSubStatMode,
    ContentActorSetSubStatGuard,
    ContentActorSetChant,
    ContentActorAddAutoAttack,
    ContentActorClearAutoAttacks,
    ContentActorPlayAnimation,
    ContentActorSetTargetable,
    ContentActorRefreshMapMarker,
    ContentActorRemoveEnmity,
    ContentAreaBattleBoundary,
    ContentAreaTrustHint,
    ContentActorPlayAction,
    ContentAreaContentFinished,
    ContentAreaContentFailed,
    ActorChangeState,
    CurrentPartyAddMember,
    PlayerSetMod,
    QuestTransition,
    QuestOutcome,
    QuestNextPhase,
    QuestSetFlag,
    QuestIncCounter,
    QuestSetCounter,
    QuestClearData,
    QuestClearFlags,
    QuestNewNpcLsMsg,
    QuestReadNpcLsMsg,
    QuestEndNpcLsMsgs,
    PlayerAddQuest,
    SavedGuildlevePresentation,
    ClearedGuildlevePresentation,
    SavedLocalGuildlevePresentation,
    PlayerCompleteQuest,
    PlayerAbandonQuest,
    PlayerRemoveCompletedQuest,
    PlayerAddExp,
    SynthesisExperiencePresentation,
    PlayerSetVar,
    PlayerIncrementVar,
    PlayerSetVarExpiration,
    PlayerClearVarsWithPrefix,
    PlayerSetLocalVar,
    PlayerGraphicChange,
    PlayerSendAppearance,
    PlayerSetGearHidden,
    PlayerSetActionQueueEnabled,
    AddDirector,
    SetLoginDirector,
    DirectorStartDirector,
    DirectorAddMember,
    DirectorStartContentGroup,
    ZoneCreateGuildleveDirector,
    ZoneCreateGuildleveContentArea,
    DirectorStartGuildleve,
    DirectorSyncGuildleve,
    DirectorUpdateCaravan,
    DirectorCompleteCaravan,
    DirectorSetCaravanStep,
    DirectorFailCaravan,
    PlayerClaimCaravanReward,
    PlayerReleaseCofferLoot,
    PlayerSendGuildleveLine,
    PlayerSendGuildleveAttention,
    DirectorUpdateGuildleveAim,
    DirectorUpdateGuildleveMarkers,
    DirectorUpdateGuildleveWork,
    DirectorEndGuildleve,
    DirectorAbandonGuildleve,
    DirectorLowerGuildleveDifficulty,
    DirectorEnd,
    InvalidGuildleveCall,
    PushActionResult,
    BattleCommandSetRecast,
    CraftingFacilityPurchase,
    CraftingStepResult,
    CraftingCompletion,
    CraftingOrb,
    ContentActorEnmityCut,
    PlayerSpawnTrust,
    PlayerDespawnTrust,
    PlayerSetTrustLoadout,
    PlayerOrderTrust
};

// An owner order for one trust. Release clears any order and the guard post.
enum class TrustOrderKind : std::uint8_t
{
    Release,
    Attack,
    Heel,
    Stay,
    Guard,
};

// Party operations the map session forwards to the world service, which owns
// membership. The identity form is part of the request because the world
// resolves a name and an actor id through different entry points.
enum class MapLuaPartyRequest
{
    None,
    InviteByName,
    InviteByActorId,
    JoinRecruitmentByName,
    PromoteByName,
    PromoteByActorId,
    OustByName,
    OustByActorId,
    Leave,
    Disband
};

enum class MapLuaStatusUpdateField
{
    Duration,
    Magnitude,
    Tier,
    Extra,
    RefreshTime,
};

enum class MapLuaRuntimeActionArgumentType
{
    Nil,
    Boolean,
    Number,
    String,
    ActorId,
    ItemRef,
    ItemOffer,
    Type9,
    KeyItem // numberValue is the item id, sent by value
};

struct MapLuaRuntimeActionArgument
{
    MapLuaRuntimeActionArgumentType                        type             = MapLuaRuntimeActionArgumentType::Nil;
    bool                                                   boolValue        = false;
    double                                                 numberValue      = 0.0;
    std::uint32_t                                          actorId          = 0;
    std::uint8_t                                           itemRefUnknown   = 0;
    std::uint8_t                                           itemRefSlot      = 0;
    std::uint8_t                                           itemRefPackageId = 0;
    std::uint16_t                                          offerSlot        = 0;
    std::uint8_t                                           offerPackageId   = 0;
    std::uint8_t                                           offerUnknown1    = 0;
    std::uint16_t                                          seekSlot         = 0;
    std::uint8_t                                           seekPackageId    = 0;
    std::uint8_t                                           seekUnknown2     = 0;
    std::vector<protocol::game::support::LuaItemReference> offerReferences;
    std::uint64_t                                          type9Item1 = 0;
    std::uint64_t                                          type9Item2 = 0;
    std::string                                            stringValue;
};

enum class MapLuaRuntimeParamDecodeError
{
    None,
    MissingTerminator,
    Incomplete,
    UnsupportedType
};

struct MapLuaRuntimeParamDecodeResult
{
    MapLuaRuntimeParamDecodeError            error     = MapLuaRuntimeParamDecodeError::None;
    std::size_t                              bytesRead = 0;
    std::vector<MapLuaRuntimeActionArgument> arguments;

    [[nodiscard]] bool Succeeded() const;
};

// One rewards.consume entry of a QuestOutcome.
struct MapLuaQuestConsumedItem
{
    std::uint32_t itemId    = 0;
    std::uint32_t quantity  = 0;
    std::uint16_t packageId = 0;
};

struct MapLuaRuntimeAction
{
    MapLuaRuntimeActionKind kind                  = MapLuaRuntimeActionKind::SendGameMessage;
    std::uint32_t           actorId               = 0;
    std::uint32_t           battleCommandRecastMs = 0;
    // PlayerRaise from an item; below 1 the use can fail.
    double raiseSuccessChance = 1.0;
    // Signal name used to resume a waiting coroutine.
    std::string                           signalName;
    std::uint32_t                         memberActorId    = 0;
    std::uint32_t                         textOwnerActorId = 0;
    std::uint16_t                         textId           = 0;
    std::uint8_t                          log              = 0;
    std::string                           customSender;
    std::uint32_t                         senderDisplayNameId = 0;
    std::uint32_t                         messageType         = 0;
    std::string                           messageSender;
    std::string                           message;
    std::uint16_t                         itemPackageId          = 0;
    std::uint32_t                         itemId                 = 0;
    std::uint32_t                         quantity               = 0;
    std::uint16_t                         quality                = 0;
    std::uint16_t                         inventorySlot          = 0;
    std::uint32_t                         purchaseCurrencyItemId = 0;
    std::uint32_t                         purchasePrice          = 0;
    std::vector<NpcRepairQuote>           npcRepairQuotes;
    std::optional<MapLuaOwnedFoodRequest> foodRequest;
    std::uint16_t                         tradeSlot           = 0;
    std::uint16_t                         sourceItemPackageId = 0;
    std::uint16_t                         sourceItemSlot      = 0;
    bool                                  hasSourceItem       = false;
    std::vector<std::uint16_t>            equipmentSlots;
    std::vector<std::uint16_t>            equipmentSourceSlots;
    // Parallel item arrays form one atomic AddItems batch.
    std::vector<std::uint32_t> batchItemIds;
    std::vector<std::uint32_t> batchQuantities;
    std::vector<std::uint16_t> batchQualities;
    bool                       tradeAccepted             = false;
    std::uint32_t              statusEffectId            = 0;
    std::uint32_t              replacementStatusEffectId = 0;
    std::uint8_t               statusTier                = 0;
    std::uint64_t              statusMagnitude           = 0;
    std::uint32_t              statusDuration            = 0;
    std::uint32_t              statusTick                = 0;
    MapLuaStatusUpdateField    statusUpdateField         = MapLuaStatusUpdateField::Duration;
    std::uint64_t              statusUpdateValue         = 0;
    std::uint32_t              hpValue                   = 0;
    std::uint32_t              mpValue                   = 0;
    std::uint32_t              tpValue                   = 0;
    std::uint8_t               playerClassId             = 0;
    std::uint32_t              grandCompanyId            = 0;
    std::uint32_t              grandCompanyRank          = 0;
    std::uint8_t               playerJobId               = 0;
    std::uint8_t               playerJobMode             = 0;
    std::uint8_t               bonusPointClassId         = 0;
    std::uint32_t              bonusPointStrength        = 0;
    std::uint32_t              bonusPointVitality        = 0;
    std::uint32_t              bonusPointDexterity       = 0;
    std::uint32_t              bonusPointIntelligence    = 0;
    std::uint32_t              bonusPointMind            = 0;
    std::uint32_t              bonusPointPiety           = 0;
    std::uint16_t              actionAmount              = 0;
    bool                       actionWasCrit             = false;
    std::uint8_t               actionDefense             = 0; // 2 blocked, 3 parried, 4 evaded.
    std::uint16_t              actionAmountMitigated     = 0;
    bool                       actionHpAbsorb            = false;
    bool                       actionHasResultFields     = false;
    bool                       actionNoDamage            = false;
    bool                       actionLanded              = false;
    // The generic line a script adds for a status it removed; a player target's own wear-off line replaces it.
    bool                         actionRemovalRow     = false;
    double                       actionEnmityModifier = 1.0;
    std::uint32_t                actionEffectId       = 0;
    std::uint16_t                actionTextId         = 0;
    std::uint8_t                 actionParam          = 0;
    std::uint8_t                 actionHitNum         = 1;
    std::uint32_t                destinationZoneId    = 0;
    std::uint32_t                aetheryteId          = 0;
    std::uint32_t                sourceAetheryteId    = 0;
    bool                         returnRequest        = false;
    bool                         innReturn            = false;
    std::optional<std::string>   destinationPrivateArea;
    std::int32_t                 destinationPrivateAreaType = 0;
    std::optional<std::uint32_t> zoneEntranceId;
    CharacterPosition            destinationPosition;
    bool                         hasDestinationPosition = false;
    std::uint16_t                spawnType              = 0;
    std::int32_t                 questGraphic           = 0;
    std::uint16_t                npcLinkshellId         = 0;
    std::string                  linkshellName;
    std::string                  linkshellMemberName;
    std::uint8_t                 linkshellRank    = 0;
    std::uint16_t                linkshellCrestId = 0;
    MapLuaPartyRequest           partyRequest     = MapLuaPartyRequest::None;
    std::string                  partyTargetName;
    std::string                  tradeTargetName;
    std::uint32_t                tradeTargetActorId = 0;
    std::uint32_t                groupType          = 0;
    std::uint32_t                groupInviteResult  = 0;
    std::uint32_t                partySignId        = 0;
    // Set for a target mark, absent for the player's own sign.
    std::optional<std::uint32_t> partySignTargetActorId;
    bool                         away              = false;
    std::uint16_t                gearSlot          = 0;
    bool                         gearHidden        = false;
    bool                         actionQueueOn     = false;
    std::uint32_t                caravanCargo      = 0;
    std::uint32_t                caravanCompany    = 0;
    std::uint32_t                caravanNameOffset = 0;
    std::uint32_t                caravanFinishTime = 0;
    std::uint8_t                 caravanProgress   = 0;
    std::uint8_t                 caravanStatus     = 0;
    std::uint8_t                 caravanHpStatus   = 0;
    std::uint8_t                 caravanStep       = 0;
    std::uint32_t                caravanSeals      = 0;
    std::uint32_t                caravanGreens     = 0;
    bool                         caravanGreensOnly = false;
    std::string                  eventConditionName;
    std::string                  eventFunctionName;
    std::string                  eventName;
    std::uint32_t                retainerIndex = 0;
    std::string                  directorPath;
    std::string                  contentAreaClassPath;
    std::string                  contentAreaContentScript;
    std::string                  contentAreaName;
    std::uint32_t                contentAreaId                = 0;
    std::uint64_t                battleBoundaryAreaGeneration = 0;
    BattleMovementBoundary       battleBoundary;
    // ContentAreaTrustHint: which call, its area generation and arguments.
    ContentTrustHintKind trustHintKind           = ContentTrustHintKind::SetArena;
    std::uint64_t        trustHintAreaGeneration = 0;
    std::string          trustHintKey;
    double               trustHintX1      = 0.0;
    double               trustHintZ1      = 0.0;
    double               trustHintX2      = 0.0;
    double               trustHintZ2      = 0.0;
    double               trustHintRadius  = 0.0;
    double               trustHintSeconds = 0.0;
    std::uint32_t        trustHintId      = 0; // priority actor id or avoided command id
    bool                 trustHintEnabled = false;
    bool                 hasContentAreaId = false;
    std::uint32_t        battleNpcId      = 0;
    // A party create names the members the leader brings; zero size keeps a solo create.
    std::vector<std::uint32_t> contentParticipantActorIds;
    std::uint8_t               contentMaxPartySize = 0;
    bool                       contentInPlace      = false;
    // Engage target as a roster battle NPC id; zero means the content owner.
    std::uint32_t     targetBattleNpcId   = 0;
    std::uint32_t     battleNpcPoolId     = 0;
    std::uint32_t     contentActorClassId = 0;
    std::string       contentActorUniqueId;
    CharacterPosition contentActorPosition;
    // Idle motion pack for the spawned content actor; zero keeps the actor class default.
    std::uint32_t contentActorAnimationId = 0;
    // Display name for the spawned content actor; empty keeps the actor class name.
    std::string contentActorDisplayName;
    // Actor class replacing the pool's on a battle NPC spawn; zero keeps the pool's.
    std::uint32_t contentActorClassOverride = 0;
    // Level replacing the spawn row's on a battle NPC spawn; zero keeps the row's.
    std::uint16_t contentActorLevelOverride = 0;
    // useSkillAt's weapon skill and windup. The ground point rides contentActorPosition.
    std::uint32_t skillCommandId    = 0;
    std::uint32_t skillWindupMillis = 0;
    // warp sends the move as a SetActorPosition (0x00CE) instead of a walk.
    bool warpPosition = false;
    // setAttackable(false, true) takes a mob out of play but keeps its enmity.
    bool keepEnmity = false;
    // useSkillAt's optional facing for a cone or a line; unset uses the mob's.
    std::optional<double> skillFacing;
    // addAutoAttack's potency percent and pick weight. Command and animation ride
    // actionCommandId and animationId.
    std::uint32_t autoAttackPotency = 0;
    std::uint32_t autoAttackWeight  = 0;
    // playAction shares actionEffectId; its animation and text ride animationId and textId.
    std::uint16_t actionCommandId = 0;
    std::uint32_t actorState      = 0;
    std::uint32_t actorSubState   = 0;
    // SetActorSubStat mode byte from setSubStatMode, guard from setSubStatGuard
    // and chant from setChant.
    std::uint8_t  subStatMode       = 0;
    std::uint8_t  subStatGuard      = 0;
    std::uint8_t  chantId           = 0;
    std::uint32_t npcLinkshellState = 0;
    // 21001 Active Mode or 21002 Passive Mode, from setBattleMode.
    std::uint16_t modeCommandId = 0;

    std::uint32_t modifierId    = 0;
    std::int32_t  modifierValue = 0;
    // Character variable name or prefix, signed value, and absolute expiry.
    std::string   varName;
    std::int32_t  varValue  = 0;
    std::uint32_t varExpiry = 0;
    // Local variables use the full unsigned 32-bit range.
    std::uint32_t localVarValue = 0;
    // Character a variable or quest write lands on; zero is the dispatching character.
    std::uint32_t targetCharacterId = 0;
    // Appearance slot and wire-packed model value.
    std::uint8_t         appearanceSlot  = 0;
    std::uint32_t        appearanceValue = 0;
    std::uint32_t        targetActorId   = 0;
    std::uint32_t        animationId     = 0;
    std::uint32_t        descriptionId   = 0;
    std::uint16_t        musicId         = 0;
    std::uint16_t        musicTrackMode  = 1;
    bool                 resetMusic      = false;
    std::string          reloadScriptPath;
    bool                 calamityMode   = false;
    std::uint8_t         mountState     = 0;
    std::uint8_t         loginDreamCode = 0;
    std::optional<float> movementSpeed;
    float                stopSpeed             = 0.0F;
    float                walkSpeed             = 0.0F;
    float                runSpeed              = 0.0F;
    float                activeSpeed           = 0.0F;
    std::uint8_t         chocoboAppearance     = 0;
    std::uint8_t         rentalMinutes         = 0;
    std::uint32_t        companionActorClassId = 0;
    std::string          companionNickname;
    // PlayerSpawnTrust, PlayerDespawnTrust and PlayerSetTrustLoadout;
    // actorId is the leader. The template names a character by account username
    // and character name; the gear ids are equipped by each item's own slot.
    std::string                trustTemplateAccount;
    std::string                trustTemplateName;
    std::uint32_t              trustActorId = 0;
    std::uint8_t               trustClassId = 0;
    std::uint8_t               trustJobId   = 0;
    std::uint8_t               trustLevel   = 0;
    std::vector<std::uint32_t> trustGearItemIds;
    // PlayerOrderTrust: trustActorId is the trust. trustOrderTargetActorId is the Attack
    // target and trustOrderRadius the Guard radius in yalms, 0 for the default.
    TrustOrderKind trustOrderKind          = TrustOrderKind::Release;
    std::uint32_t  trustOrderTargetActorId = 0;
    float          trustOrderRadius        = 0.0F;
    std::uint32_t  learnedCommandId        = 0;
    std::uint32_t  abilityCommandId        = 0;
    // Zero requests the first open slot; one through thirty are the visible
    // widget slots.
    std::uint16_t abilityWidgetSlot = 0;
    // Seconds added to the server clock for playerWork.requestBurstBlocker.
    std::uint32_t informationBlockSeconds = 0;

    std::uint16_t weatherId             = 0;
    std::uint16_t weatherTransitionTime = 0;
    bool          weatherZoneWide       = false;
    // The 0x0010 scene selector uses 0-7 as exclusive states and 8-255 as
    // clear-all. The visual mapped to each state remains unknown.
    std::uint8_t  dalamudLevel   = 0;
    std::uint32_t questPhase     = 0;
    std::uint32_t questFlagIndex = 0;
    bool          questFlagValue = false;
    std::uint8_t  counterIndex   = 0;
    std::int32_t  counterAmount  = 0;
    std::uint16_t counterValue   = 0;
    std::uint32_t expAmount      = 0;
    bool          expReward      = false;
    // Set for synthesis and gathering awards only.
    RestedActivity restedActivity;
    std::string    synthesisToken;
    std::uint16_t  playerLevel = 0;
    std::uint32_t  questId     = 0;
    std::string    questActorName;
    // Coupled quest transition payload. Optional journal fields are tracked by
    // explicit presence bits so a patch can leave unrelated projection data
    // untouched.
    std::string                  transitionMilestone;
    std::string                  transitionCause;
    std::int32_t                 transitionProgFrom     = 0;
    std::int32_t                 transitionProgTo       = 0;
    bool                         transitionHasProg      = false;
    std::uint32_t                transitionJournalPhase = 0;
    std::array<std::uint16_t, 4> transitionJournalCounters{};
    bool                         transitionHasJournalPhase           = false;
    std::uint8_t                 transitionJournalCounterMask        = 0;
    std::uint64_t                transitionExpectedQuestIdentity     = 0;
    std::uint64_t                transitionExpectedSessionGeneration = 0;
    bool                         transitionHasIdentity               = false;
    bool                         questSilent                         = false;
    // QuestOutcome reuses the transition milestone, cause, progress and identity
    // fields. A nonzero questRecruitCompany makes PlayerAddQuest a coupled acceptance.
    std::uint32_t                        questRewardExp         = 0;
    std::uint32_t                        questRewardGil         = 0;
    std::uint32_t                        questRewardSealCompany = 0;
    std::uint32_t                        questRewardSealAmount  = 0;
    std::vector<MapLuaQuestConsumedItem> questRewardConsume;
    std::uint32_t                        questRecruitCompany     = 0;
    bool                                 eventEnabled            = false;
    bool                                 directorHasContentGroup = false;
    bool                                 directorSpawnImmediate  = false;
    std::uint16_t                        guildleveId             = 0;
    std::uint32_t                        guildleveDifficulty     = 0;
    std::uint8_t                         guildleveIndex          = 0;
    std::uint8_t                         guildleveAimValue       = 0;
    CharacterPosition                    guildleveMarkerPosition;
    bool                                 guildleveSucceeded = false;
    // updateWork values: the command variation and sub, the detect count, the defense seconds and stop
    // flag, the round points passed and total, or the escorted ally's HP percent.
    std::array<std::uint32_t, 2>              guildleveWork{};
    std::optional<CharacterRegionalGuildleve> savedGuildleve;
    std::vector<std::uint8_t>                 clearedGuildleveSlots;
    std::optional<CharacterLocalGuildleve>    savedLocalGuildleve;
    std::uint8_t                              eventType = 0;
    std::vector<MapLuaRuntimeActionArgument>  luaParams;
    std::uint64_t                             statusExpectedInstanceGeneration = 0;
    std::uint64_t                             statusExpectedSessionGeneration  = 0;
    bool                                      statusUpdateHasIdentity          = false;
    std::uint32_t                             maxStack                         = 0;
    bool                                      isRare                           = false;
    bool                                      isExclusive                      = false;
    std::int32_t                              actionEnmityDelta                = 0;
    std::uint32_t                             confirmationVariation            = 0U;
    std::uint32_t                             confirmationAnswer               = 0U;
    // PlayerOfferRaise: the accepted revival skips the Weakness aftermath.
    bool suppressRaisePenalty = false;
    // ActorPlayBgAnimation: seconds into the clip a late viewer joins. Absent sends only the plain
    // animation; present sends the client scheduler call, after the plain animation if requested.
    std::optional<std::uint32_t> bgAnimationOffsetSeconds;
    bool                         bgAnimationPlainFirst = false;
};

struct MapLuaResolverRuntimeIntent
{
    std::uint64_t                     sequence                   = 0;
    bool                              statusUpdate               = false;
    std::uint32_t                     actorId                    = 0;
    std::uint32_t                     statusEffectId             = 0;
    MapLuaStatusUpdateField           statusUpdateField          = MapLuaStatusUpdateField::Duration;
    std::uint64_t                     statusUpdateValue          = 0;
    std::uint64_t                     expectedInstanceGeneration = 0;
    std::uint64_t                     expectedSessionGeneration  = 0;
    std::uint64_t                     expectedEntityIdentity     = 0;
    bool                              hasIdentity                = false;
    lua::LuaCallbackTableRecordedCall recordedCall;
};

// One connected player projected into the script-facing world manager.
struct MapLuaPlayerInWorldEntry
{
    std::string                name;
    std::uint32_t              actorId      = 0;
    std::uint32_t              actorClassId = 0;
    std::uint32_t              zoneId       = 0;
    CharacterPosition          position;
    std::optional<std::string> privateAreaName;
    std::uint32_t              privateAreaType = 0;
    std::uint32_t              hp              = 0;
    std::uint32_t              hpMax           = 0;
    std::uint32_t              mp              = 0;
    std::uint32_t              mpMax           = 0;
    std::uint32_t              tp              = 0;
    bool                       isAlive         = true;
    // Map-owned source identity; never exposed to Lua.
    std::uint64_t                               sourceIdentity = 0;
    std::vector<std::pair<std::string, double>> characterVars;
    std::vector<std::pair<std::string, double>> localVars;
};

// Snapshot of the session's current target for synchronous GM diagnostics.
struct MapLuaCurrentTargetEntry
{
    std::uint32_t                               actorId      = 0;
    std::uint32_t                               actorClassId = 0;
    std::uint32_t                               zoneId       = 0;
    std::string                                 actorName;
    std::string                                 className;
    CharacterPosition                           position;
    std::uint32_t                               hp      = 0;
    std::uint32_t                               hpMax   = 0;
    std::uint32_t                               mp      = 0;
    std::uint32_t                               mpMax   = 0;
    std::uint32_t                               tp      = 0;
    bool                                        isAlive = true;
    std::vector<std::pair<std::string, double>> characterVars;
    std::vector<std::pair<std::string, double>> localVars;
    // Live statuses of a mob target; the player's own come from the session.
    // Kept after localVars so positional initializers of the leading fields hold.
    std::vector<StatusEffect> statusEffects;
    // Map-owned source identity; never exposed to Lua. Zero means the
    // resolver must fall back to the descriptive actor projection.
    std::uint64_t sourceIdentity = 0;
};

struct MapLuaRuntimeStatus
{
    MapLuaRuntimeError                       error             = MapLuaRuntimeError::None;
    MapLuaHookKind                           hook              = MapLuaHookKind::OnBeginLogin;
    std::uint32_t                            sessionId         = 0;
    std::uint64_t                            sessionGeneration = 0;
    std::uint32_t                            characterId       = 0;
    std::uint32_t                            zoneId            = 0;
    bool                                     executed          = true;
    std::string                              zoneName;
    std::string                              scriptPath;
    std::string                              functionName;
    std::string                              message;
    std::optional<CharacterPosition>         playerPosition;
    MapLuaDispatchProvenance                 dispatchProvenance    = MapLuaDispatchProvenance::None;
    std::uint64_t                            eventCoroutineId      = 0;
    std::uint32_t                            eventCoroutineActorId = 0;
    std::optional<MapCoroutineWaitKind>      eventCoroutineWaitKind;
    std::string                              eventCoroutineSignalName;
    std::string                              eventCoroutineAlternateSignalName;
    double                                   eventCoroutineWaitSeconds = 0.0;
    std::vector<MapLuaRuntimeActionArgument> returnValues;
    std::vector<MapLuaRuntimeAction>         runtimeActions;
    // Resolver-originated calls retain their local order, including typed
    // status writes interleaved with remove/replace calls. Calls remain in
    // LuaCoroutineResult::recordedCalls for quest mirror translation.
    std::vector<MapLuaResolverRuntimeIntent> resolverIntents;
    std::size_t                              resolverRecordedCallStart = 0;
    bool                                     resolverIntentsMerged     = false;
    std::uint32_t                            sourceBattleCommandId     = 0U;
    // The dispatched command's declared enmity limits; see BattleCommandSpec.
    std::uint16_t battleCommandEnmityCutMax = 0U;
    bool          battleCommandPartyEnmity  = false;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] MapLuaRuntimeParamDecodeResult DecodeLuaParams(
    std::span<const std::uint8_t> encodedLuaParams);

// xivl-client-scripts:docs/item-use-command-flow.md and
// docs/action-menu-shortcut-action-route.md - the script passes the decided item
// or sub-target actor as the fifth command value. A request without one keeps
// the selected target.
[[nodiscard]] std::uint32_t CommandTargetId(const MapSession& session);

// Content traits a Lua module declares for an area name in
// bahamut.content.declared. Native reads them when it creates the area.
struct MapLuaContentDeclaration
{
    // Script path as given, ahead of the explicit and area-name routes. Empty when undeclared.
    std::string script;
    // Refuses a second area while the player already holds content.
    bool exclusive = false;
    // Runs onUpdate before the owner arrives and after the owner leaves.
    bool tickBeforeArrival = false;
    // Dismisses the owner's trusts when the area opens and refuses new ones while it lasts.
    bool noTrusts = false;
};

class IMapLuaRuntime
{
public:
    virtual ~IMapLuaRuntime() = default;

    // An area name with no declaration, and a runtime without Lua, take the defaults.
    [[nodiscard]] virtual MapLuaContentDeclaration ContentDeclaration(std::string_view /*areaName*/) const
    {
        return {};
    }

    // Fixture runtimes without the named event policy leave it disabled.
    [[nodiscard]] virtual std::optional<AllSaintsWakeDefinition> AllSaintsWakePolicy()
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual AllSaintsWakeState EvaluateAllSaintsWake(
        std::string_view /*mode*/, const AllSaintsWakeClockSample& /*clock*/)
    {
        return {};
    }

    virtual void SetAllSaintsWakeHandler(MapLuaAllSaintsWakeHandler /*handler*/,
                                         MapLuaAllSaintsWakeStateSource /*stateSource*/)
    {
    }

    virtual void PublishAllSaintsWakeState(const AllSaintsWakeState& /*state*/)
    {
    }

    virtual void SetAllSaintsWakeActors(std::vector<MapLuaStaticActorEntry> /*actors*/)
    {
    }

    // The standing Behest completion points, which talk through their object template.
    virtual void SetBehestWarpPoints(std::vector<MapLuaStaticActorEntry> /*points*/)
    {
    }

    [[nodiscard]] virtual MapLuaRuntimeStatus CallPlayerHook(
        MapLuaHookKind   hook,
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName) = 0;

    [[nodiscard]] virtual MapLuaRuntimeStatus CallEventStartedHook(
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName);

    // Dispatches an unparked client event update to the current event owner.
    // The decoded update values are passed after the player and owner handles.
    [[nodiscard]] virtual MapLuaRuntimeStatus CallEventUpdateHook(
        MapSession&                                  session,
        std::uint32_t                                zoneId,
        std::string_view                             zoneName,
        std::span<const MapLuaRuntimeActionArgument> arguments);

    // Replaces the getPCInWorld snapshot on session begin and end.
    virtual void SetPlayersInWorld(std::vector<MapLuaPlayerInWorldEntry> players);

    // The map runtime owns these sources and releases only its own pair on teardown.
    // A shared Lua runtime can have its sources replaced by another map runtime.
    virtual void SetPlayerReadinessSources(const MapSessionContainer* sessions, const PlayerRegistry* players)
    {
        (void)sessions;
        (void)players;
    }

    virtual void ReleasePlayerReadinessSources(const MapSessionContainer* sessions, const PlayerRegistry* players)
    {
        (void)sessions;
        (void)players;
    }

    // The catalog the flagged-status queries read for player targets. Released
    // with the readiness sources.
    virtual void SetStatusEffectCatalogSource(const StatusEffectCatalog* catalog)
    {
        (void)catalog;
    }

    // Temporarily installed by the map runtime around an event dispatch so
    // CraftCommand can learn whether its complete inventory batch saved.
    virtual void SetCraftInventoryBatchHandler(MapLuaCraftInventoryBatchHandler handler);
    virtual void SetSynthesisSessionHandler(MapLuaSynthesisSessionHandler handler);
    virtual void SetResourceMedicineHandler(MapLuaResourceMedicineHandler handler);
    virtual void SetMateriaConversionHandler(MapLuaMateriaConversionHandler handler);
    virtual void SetMateriaMeldHandler(MapLuaMateriaMeldHandler handler);
    virtual void SetArmoireHandler(MapLuaArmoireHandler handler);
    virtual void SetBazaarPurchaseHandler(MapLuaBazaarPurchaseHandler handler);
    virtual void SetAirshipHandler(MapLuaAirshipHandler handler);

    virtual void SetChocoboIssuanceHandler(MapLuaChocoboIssuanceHandler /*handler*/)
    {
    }

    virtual void SetGrandCompanyPromotionHandler(MapLuaGrandCompanyPromotionHandler /*handler*/)
    {
    }

    virtual void SetGrandCompanySupplyHandler(MapLuaGrandCompanySupplyHandler /*handler*/)
    {
    }

    virtual void SetGrandCompanyEnlistmentHandler(MapLuaGrandCompanyEnlistmentHandler /*handler*/)
    {
    }

    // Temporarily installed while a map-owned Lua event runs. DOL session
    // methods mutate only the live session selected by the event dispatcher.
    virtual void SetDolMethodHandler(MapLuaDolMethodHandler handler);
    virtual void SetGuildleveRewardHandler(MapLuaGuildleveRewardHandler handler);
    virtual void SetGuildleveInteractionHandler(MapLuaGuildleveInteractionHandler handler);
    virtual void SetBehestHandler(MapLuaBehestHandler handler);

    // Immutable startup catalogs and the server-owned actor-to-point map used
    // by gathering/fishing dispatch. Non-production test runtimes may omit it.
    [[nodiscard]] virtual std::shared_ptr<const GatheringCatalog> GetGatheringCatalog() const;
    [[nodiscard]] virtual std::shared_ptr<const FishingCatalog>   GetFishingCatalog() const;
    // Airship authoring is projected once at startup; fixture runtimes may omit it.
    [[nodiscard]] virtual std::shared_ptr<const AirshipCatalog> GetAirshipCatalog() const;
    // Ferry authoring is projected once at startup. Fixture runtimes may omit it.
    [[nodiscard]] virtual std::shared_ptr<const FerryCatalog> GetFerryCatalog() const;
    // The approach door table is projected once at startup. Fixture runtimes may omit it.
    [[nodiscard]] virtual std::shared_ptr<const ApproachDoorCatalog> GetApproachDoorCatalog() const;
    // Mob behavior declarations are projected once at startup; a runtime without them answers the explicit empty catalog.
    [[nodiscard]] virtual std::shared_ptr<const MobBehaviorCatalog> GetMobBehaviorCatalog() const;

    [[nodiscard]] virtual std::uint32_t AirshipSceneDirectorActorId() const
    {
        return 0;
    }

    [[nodiscard]] virtual std::span<const MapLuaGatheringPointActorBinding>
    GatheringPointActorBindings() const;

    // Rebuilds active quest ENpc state for seamless zone flips.
    [[nodiscard]] virtual MapLuaRuntimeStatus RefreshQuestEnpcs(
        MapSession& session);

    // Runs the actor scripts' onSpawn hooks for the given actors. This is the
    // only producer of the quest offer/section overhead marker, so callers run
    // it after the actors' spawn and ENpc overlay packets are appended.
    [[nodiscard]] virtual MapLuaRuntimeStatus CallActorSpawnHooks(
        MapSession&                    session,
        std::uint32_t                  zoneId,
        std::string_view               zoneName,
        std::span<const std::uint32_t> actorIds);

    // Runs the session's deferred Lua commands once its recorded action batch
    // has settled. A rejected batch discards them: the batch applied its
    // actions only partially, so re-deriving now would broadcast markers that
    // do not match the journal. Discard is the conservative choice - the client
    // re-syncs ENpc state on its next update - not a rollback consequence.
    virtual void SettleDeferredCommands(MapSession& session, bool actionsApplied);

    // Optional quest ENpc catalog used for spawn overlays.
    [[nodiscard]] virtual const QuestEnpcRegistry* QuestEnpcs() const;

    // Fingerprint of the host actor source that handles an event owner when it
    // is the CompanyShop base template, bound to the session registration; zero
    // for any other source and for runtimes that run no such template.
    [[nodiscard]] virtual std::uint64_t CompanyShopActorSource(
        const MapSession& session,
        std::uint32_t     eventOwner) const;

    // Resolves a scoped script actor id; zero means unknown.
    [[nodiscard]] virtual std::uint32_t FindWorldScriptActorId(
        std::uint32_t    zoneId,
        std::string_view uniqueId,
        std::string_view privateAreaName = {},
        std::uint32_t    privateAreaType = 0) const;

    // Resolves scoped script actor ids among a caller-supplied streamed set
    // (e.g. MapSession::streamedActorIds), for callers where the client has an
    // actor spawned from a zone other than the session's current zone.
    // Membership in streamedActorIds is the authority in place of a zone
    // predicate: it is strictly narrower than "exists in some zone".
    [[nodiscard]] virtual std::vector<std::uint32_t> FindStreamedScriptActorIds(
        std::span<const std::uint32_t> streamedActorIds,
        std::string_view               uniqueId,
        std::string_view               privateAreaName = {},
        std::uint32_t                  privateAreaType = 0) const;

    [[nodiscard]] virtual std::optional<PlayerEquipmentBonuses> CalculateEquipmentBonuses(
        const CharacterCore& /*character*/)
    {
        return PlayerEquipmentBonuses{};
    }

    [[nodiscard]] virtual std::optional<MapLuaResourceMedicineDefinition> FindResourceMedicineData(std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<MapLuaTonicMedicineDefinition> FindTonicMedicineData(std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<MapLuaHarmfulMedicineDefinition> FindHarmfulMedicineData(std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<MapLuaCleanseMedicineDefinition> FindCleanseMedicineData(std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<MapLuaProtectMedicineDefinition> FindProtectMedicineData(std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<MapLuaAttributeMedicineDefinition> FindAttributeMedicineData(std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::optional<MapLuaFoodDefinition> FindFoodData(
        std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    // Catalog metadata used to make Lua inventory preflight match operation.
    [[nodiscard]] virtual std::optional<MapLuaItemEntry> FindItemData(
        std::uint32_t /*itemId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual std::vector<MapLuaLocalGuildleveEntry> LocalGuildleveDefinitions() const
    {
        return {};
    }

    [[nodiscard]] virtual std::optional<MapLuaGuildleveDefinition> FindGuildleveDefinition(
        std::uint16_t /*guildleveId*/) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual MapLuaRuntimeStatus CallContentHook(
        const MapSession& session,
        std::uint32_t     zoneId,
        std::string_view  zoneName,
        std::uint32_t     contentAreaId,
        std::string_view  functionName);

    [[nodiscard]] virtual MapLuaRuntimeStatus CallDirectorHook(
        const MapSession& session,
        std::uint32_t     zoneId,
        std::string_view  zoneName,
        std::uint32_t     directorActorId,
        std::string_view  functionName = "main",
        bool              optional     = true);

    [[nodiscard]] virtual MapLuaRuntimeStatus CallQuestHookById(
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName,
        std::uint32_t    questId,
        std::string_view functionName,
        bool             optional = true,
        bool             settled  = false);

    [[nodiscard]] virtual MapLuaRuntimeStatus CallQuestKillHookById(
        MapSession&      session,
        std::uint32_t    zoneId,
        std::string_view zoneName,
        std::uint32_t    questId,
        std::uint32_t    bnpcClassId);

    [[nodiscard]] virtual MapLuaRuntimeStatus ResumeEventCoroutine(
        MapSession&                                  session,
        std::uint32_t                                zoneId,
        std::string_view                             zoneName,
        std::uint64_t                                coroutineId,
        std::span<const MapLuaRuntimeActionArgument> arguments);

    virtual void ReleaseCoroutine(std::uint64_t coroutineId);

    [[nodiscard]] virtual MapLuaRuntimeStatus ReloadScriptFile(
        std::string_view scriptPath);

    [[nodiscard]] virtual MapLuaRuntimeStatus FireEffectTick(
        const MapSession&   session,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect);

    [[nodiscard]] virtual MapLuaRuntimeStatus FireEffectTick(
        const MobState&     mob,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect);

    [[nodiscard]] virtual MapLuaRuntimeStatus FireEffectLose(
        const MapSession&   session,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect);

    // Runs a player effect script's named hook, such as onGain or onLose.
    [[nodiscard]] virtual MapLuaRuntimeStatus FireEffectHook(
        const MapSession&   session,
        std::uint32_t       zoneId,
        std::string_view    zoneName,
        const StatusEffect& effect,
        std::string_view    hookName);

    // Runs the onDamageTaken hook of the leaf for a full status id. The
    // default has no scripts, so every reaction is absent.
    [[nodiscard]] virtual DamageTakenOutcome RunDamageTakenHook(
        std::uint32_t, const StatusEffect&, const DamageTakenHit&)
    {
        return {};
    }

    // Runs the onGain (or onLose) hook of the leaf for a mob holder. The
    // default has no scripts, so a mob gets no status modifier.
    [[nodiscard]] virtual MobModifierOutcome RunMobModifierHook(
        std::uint32_t, const MobState&, const StatusEffect&, bool)
    {
        return {};
    }

    virtual void SetSynthesisActions(std::vector<SynthesisAction> definitions)
    {
        (void)definitions;
    }

    [[nodiscard]] virtual MapLuaRuntimeStatus FireGatheringAction(
        const MapSession& session, std::uint32_t zoneId, std::string_view zoneName, const GatheringAction& action);

    [[nodiscard]] virtual MapLuaRuntimeStatus FireBattleCommand(
        const MapSession&                 session,
        std::uint32_t                     zoneId,
        std::string_view                  zoneName,
        const BattleCommandRequest&       request,
        const BattleCommandDispatchStats& dispatchStats);

    [[nodiscard]] virtual MapLuaRuntimeStatus FireMobBattleCommand(
        const MobState&                   mob,
        std::uint32_t                     zoneId,
        std::string_view                  zoneName,
        const BattleCommandRequest&       request,
        const BattleCommandDispatchStats& dispatchStats);

    // Runs onUpdate and reads position changes and recorded actions from self.
    [[nodiscard]] virtual MapLuaRuntimeStatus FireUpdate(
        std::uint32_t            actorId,
        std::uint32_t            classId,
        std::uint32_t            zoneId,
        std::string_view         zoneName,
        std::string_view         scriptPath,
        const CharacterPosition& position,
        double                   elapsedSeconds);

    // Calls a GM command module's onTrigger(player, arg1, ...).
    [[nodiscard]] virtual MapLuaRuntimeStatus CallGmCommand(
        MapSession&                                    session,
        std::uint32_t                                  zoneId,
        std::string_view                               zoneName,
        std::string_view                               scriptPath,
        std::span<const GmCommandArg>                  args,
        const std::optional<MapLuaCurrentTargetEntry>& currentTarget);
};

} // namespace bahamut::map
