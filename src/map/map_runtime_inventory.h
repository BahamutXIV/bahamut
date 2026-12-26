#pragma once

#include "actor/character_state.h"
#include "actor/status_effect.h"
#include "ai/helpers/target_find.h"
#include "crafting/synthesis_actions.h"
#include "gathering/gathering_actions.h"
#include "inventory/armoire.h"
#include "inventory/bazaar.h"
#include "inventory/item_use.h"
#include "inventory/materia.h"
#include "inventory/repair.h"
#include "lua/lua_runtime.h"
#include "map_runtime_inventory_types.h"
#include "map_runtime_results.h"
#include "protocol/sub_packet.h"
#include "session/medicine_types.h"
#include "session/trade_state.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map
{

class MapRuntime;
class MapRuntimeMovement;
struct MapRuntimeInventoryTestAccess;
struct MapPacketProcessorEvent;
struct MapSession;

[[nodiscard]] MapLuaBazaarPurchasePreparation PrepareBazaarPurchase(
    const CharacterCore& buyer, const CharacterCore& seller, const MapLuaBazaarPurchaseRequest& request, const MapLuaItemEntry& itemCatalog, const MapLuaItemEntry& gilCatalog, std::uint8_t taxPercent, std::uint32_t buyerFee = 0);

// None when the caller's open trade can offer the item. The Lua binding and
// AddTradeItem share it so a reply matches what the runtime applies.
// DamagedItem means only the item's condition refuses it.
[[nodiscard]] EventRuntimeError CheckTradeItem(
    const MapSession&                                                   session,
    std::uint16_t                                                       tradeSlot,
    std::uint16_t                                                       sourcePackageId,
    std::uint16_t                                                       sourceSlot,
    std::uint32_t                                                       tradeQuantity,
    const std::function<std::optional<MapLuaItemEntry>(std::uint32_t)>& findItem);

// Trade, bazaar, armoire, repair, crafting, gathering, materia and item-use
// state. It reaches the session store and the shared send helpers through the
// owning MapRuntime.
class MapRuntimeInventory final
{
public:
    explicit MapRuntimeInventory(MapRuntime& runtime)
    : runtime_(runtime)
    {
    }

    MapRuntimeInventory(const MapRuntimeInventory&)            = delete;
    MapRuntimeInventory& operator=(const MapRuntimeInventory&) = delete;

    [[nodiscard]] EventRuntimeResult StartTradeTransaction(
        std::uint64_t relationGroupId,
        std::uint32_t hostActorId,
        std::uint32_t otherActorId);
    [[nodiscard]] EventRuntimeResult AcceptTrade(
        std::uint32_t sessionId,
        bool          accepted);
    [[nodiscard]] EventRuntimeResult AddTradeItem(
        std::uint32_t sessionId,
        std::uint16_t tradeSlot,
        std::uint16_t sourcePackageId,
        std::uint16_t sourceSlot,
        std::uint32_t tradeQuantity);
    [[nodiscard]] EventRuntimeResult RemoveTradeItem(
        std::uint32_t sessionId,
        std::uint16_t tradeSlot);
    [[nodiscard]] EventRuntimeResult                      ClearTradeItems(std::uint32_t sessionId);
    [[nodiscard]] EventRuntimeResult                      CancelTradeTransaction(std::uint32_t sessionId);
    [[nodiscard]] EventRuntimeResult                      CloseTradeTransaction(std::uint32_t sessionId);
    [[nodiscard]] bool                                    IsTrading(std::uint32_t sessionId) const;
    [[nodiscard]] bool                                    IsTradeAccepted(std::uint32_t sessionId) const;
    [[nodiscard]] std::optional<std::uint32_t>            GetTradePartner(std::uint32_t sessionId) const;
    [[nodiscard]] std::optional<MapTradeTransactionState> GetTradeTransaction(
        std::uint32_t sessionId) const;

    // The event handler owns inn authorization and appends these sends before event closure.
    [[nodiscard]] ArmoireOperationResult OpenArmoire(
        std::uint32_t sessionId, std::vector<protocol::SubPacket>& sends);
    [[nodiscard]] ArmoireOperationResult SettleArmoireOperation(
        std::uint32_t sessionId, bool retrieve, std::uint32_t catalogId, const ArmoireCatalogItem& catalog, std::vector<protocol::SubPacket>& sends);
    [[nodiscard]] MapLuaArmoireHandler MakeArmoireHandlerForSession(
        MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner);

    [[nodiscard]] EventRuntimeResult InventoryBeginChange(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          clearItemPackage = false);
    [[nodiscard]] EventRuntimeResult InventoryEndChange(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult ItemPackageRemoveItemAtSlot(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t packageId,
        std::uint16_t slot,
        std::uint32_t quantity);
    [[nodiscard]] EventRuntimeResult ItemPackageRepairItem(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t packageId,
        std::uint16_t slot);
    [[nodiscard]] EventRuntimeResult ItemPackageRemoveItem(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t packageId,
        std::uint32_t itemId,
        std::uint32_t quantity,
        std::uint16_t quality);
    [[nodiscard]] EventRuntimeResult ItemPackageAddItem(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t packageId,
        std::uint32_t itemId,
        std::uint32_t quantity,
        std::uint16_t quality);
    // Pays and grants in one character transaction. A lost save reply holds
    // inventory writes until TickInventoryReload applies the saved rows.
    [[nodiscard]] EventRuntimeResult ItemPackagePurchaseItem(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint16_t packageId,
        std::uint32_t itemId,
        std::uint32_t quantity,
        std::uint16_t quality,
        std::uint32_t currencyItemId,
        std::uint32_t price);
    [[nodiscard]] EventRuntimeResult EquipmentSet(
        std::uint32_t                  sessionId,
        std::uint32_t                  actorId,
        std::span<const std::uint16_t> equipmentSlots,
        std::span<const std::uint16_t> sourceSlots,
        std::uint16_t                  sourcePackageId);

    [[nodiscard]] EventRuntimeResult SetCraftingOrb(
        std::uint32_t sessionId,
        std::uint8_t  chantId);

    void SetGatheringDraw(std::function<double()> draw);
    // Rolls 0 to 1 for the hidden logging target.
    void SetLoggingTargetDraw(std::function<double()> draw);
    void SetMateriaConversionDraw(std::function<std::uint32_t(std::uint32_t)> draw);

    void SetGatheringActions(std::vector<GatheringAction> definitions)
    {
        gatheringActions_ = std::move(definitions);
    }

    void SetSynthesisActions(std::vector<SynthesisAction> definitions);

private:
    friend class MapRuntime;
    friend class MapRuntimeMovement;
    friend struct MapRuntimeInventoryTestAccess;

    [[nodiscard]] EventRuntimeResult CloseTrade(std::uint32_t sessionId, std::uint16_t cancelTextId);
    // Tells both traders once per relation. The peer always reads the plain cancel line.
    void AppendTradeCancelTexts(std::vector<protocol::SubPacket>& callerSends, MapSession& session, std::uint16_t callerTextId);
    void CancelSeparatedTrade(MapRuntimeResult& result, MapSession& session);

    [[nodiscard]] bool ApplyGatheringAction(MapRuntimeResult& result, std::uint32_t sessionId);

    [[nodiscard]] bool               MatchesNpcRepairEvent(std::uint32_t sessionId, const NpcRepairEventContext& context) const;
    [[nodiscard]] EventRuntimeResult ItemPackageRepairItemNpc(
        std::uint32_t sessionId, std::uint32_t actorId, std::span<const NpcRepairQuote> quotes, NpcRepairEventContext* context);

    [[nodiscard]] bool ApplyLuaStarterLoadoutActions(
        MapRuntimeResult&                    result,
        const MapLuaRuntimeStatus&           status,
        std::span<const MapLuaRuntimeAction> actions);

    [[nodiscard]] bool ApplyLuaInventoryOperationActions(
        MapRuntimeResult&                    result,
        const MapLuaRuntimeStatus&           status,
        std::span<const MapLuaRuntimeAction> actions);

    [[nodiscard]] bool ApplyLuaPlayerChangeEquipment(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaPlayerExamine(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Grants or drops the tracking-owned Quick2 from the stance, the nearest
    // matching node's distance and the player's state. Sends are appended.
    void RefreshGatheringTrackingSpeed(MapSession& session, std::vector<protocol::SubPacket>& sends);

    [[nodiscard]] bool ReloadFoodUse(MapRuntimeResult& result, std::uint32_t sessionId);
    [[nodiscard]] bool ApplyLuaPlayerUseFood(MapRuntimeResult&          result,
                                             const MapLuaRuntimeStatus& status,
                                             const MapLuaRuntimeAction& action);

    [[nodiscard]] MapLuaCraftInventoryBatchHandler MakeCraftInventoryBatchHandlerForSession(
        MapSession&   session,
        std::uint64_t eventOwner);
    [[nodiscard]] MapLuaSynthesisSessionHandler MakeSynthesisSessionHandlerForSession(
        MapSession& session, std::uint32_t eventOwner);

    [[nodiscard]] bool                   RevealTruthGatheringPoint(MapSession& session, std::string_view searchType, int maxGrade, bool exactGrade);
    [[nodiscard]] bool                   CompleteGatheringNode(MapSession& session, std::uint64_t dolSessionId, bool publish);
    void                                 ReconcileGatheringNodeCompletions(MapSession& session, bool publish);
    [[nodiscard]] MapLuaDolMethodHandler MakeDolMethodHandlerForSession(
        MapSession&   session,
        std::uint32_t eventOwner);

    std::function<double()> gatheringDraw_;
    std::function<double()> loggingTargetDraw_;

    struct BazaarParticipant
    {
        std::uint32_t sessionId       = 0;
        std::uint64_t mapGeneration   = 0;
        std::uint64_t worldGeneration = 0;
    };

    // Saves one purchase synchronously, then publishes or holds each live participant.
    [[nodiscard]] MapLuaBazaarPurchasePreparation SettleBazaar(
        BazaarPurchaseTransaction& transaction, const BazaarParticipant& buyer, const BazaarParticipant& seller, MapLuaBazaarPurchasePreparation result);

    // Repairs the requester's equipped gear for the executing repairer and
    // saves both players in one transaction. Returns an empty string on success.
    [[nodiscard]] std::string RepairRequestedEquipment(MapSession& repairer, std::uint32_t requesterCharacterId, std::uint32_t selector);

    struct TonicMedicineLiveOutcome
    {
        std::uint32_t                         recipientSessionId       = 0U;
        std::uint64_t                         recipientGeneration      = 0U;
        std::uint64_t                         recipientWorldGeneration = 0U;
        ActorHandle                           sourceHandle;
        ActorHandle                           recipientHandle;
        std::uint32_t                         zoneId            = 0U;
        std::uint64_t                         contentGroupId    = 0U;
        std::uint64_t                         contentInstanceId = 0U;
        std::optional<std::string>            privateArea;
        std::uint32_t                         privateAreaType = 0U;
        InPlaceRaisePreparation               pending;
        std::optional<CharacterStatusEffect>  sourceMedicatedBefore;
        std::uint64_t                         sourceMedicatedGeneration        = 0U;
        std::uint64_t                         appliedSourceMedicatedGeneration = 0U;
        std::optional<TonicRaisePresentation> presentation;
        std::vector<protocol::SubPacket>      sourceSends;
        std::uint64_t                         appliedWeaknessGeneration = 0U;
        std::uint64_t                         appliedBrinkGeneration    = 0U;
    };

    struct FriendlyStatusEffectLiveOutcome
    {
        std::uint32_t                        recipientSessionId       = 0U;
        std::uint64_t                        recipientGeneration      = 0U;
        std::uint64_t                        recipientWorldGeneration = 0U;
        ActorHandle                          sourceHandle;
        ActorHandle                          recipientHandle;
        std::uint32_t                        zoneId                  = 0U;
        std::uint64_t                        sourceContentGroupId    = 0U;
        std::uint64_t                        recipientContentGroupId = 0U;
        std::uint64_t                        contentInstanceId       = 0U;
        std::optional<std::string>           privateArea;
        std::uint32_t                        privateAreaType = 0U;
        std::optional<CharacterStatusEffect> sourceMedicatedBefore;
        std::optional<CharacterStatusEffect> recipientProtectBefore;
        std::uint64_t                        sourceMedicatedGeneration           = 0U;
        std::uint64_t                        recipientProtectGeneration          = 0U;
        std::int64_t                         recipientProtectContribution        = 0;
        std::int64_t                         appliedRecipientProtectContribution = 0;
        std::uint64_t                        appliedSourceMedicatedGeneration    = 0U;
        std::uint64_t                        appliedRecipientProtectGeneration   = 0U;
    };

    struct CleanseMedicineSlot
    {
        CharacterStatusEffect before;
        std::uint64_t         instanceGeneration = 0U;
    };

    struct CleanseMedicineLiveOutcome
    {
        std::uint32_t                    recipientSessionId       = 0U;
        std::uint64_t                    recipientGeneration      = 0U;
        std::uint64_t                    recipientWorldGeneration = 0U;
        ActorHandle                      sourceHandle;
        ActorHandle                      recipientHandle;
        std::uint32_t                    zoneId                  = 0U;
        std::uint64_t                    sourceContentGroupId    = 0U;
        std::uint64_t                    recipientContentGroupId = 0U;
        std::uint64_t                    contentInstanceId       = 0U;
        std::optional<std::string>       privateArea;
        std::uint32_t                    privateAreaType = 0U;
        std::vector<CleanseMedicineSlot> selected;
    };

    struct HarmfulMedicineSlot
    {
        StatusEffect                effect;
        std::optional<StatusEffect> before;
    };

    struct HarmfulMedicineLiveOutcome
    {
        ActorHandle                      source;
        ActorHandle                      target;
        std::uint32_t                    zoneId            = 0U;
        std::uint64_t                    contentGroupId    = 0U;
        std::uint64_t                    contentInstanceId = 0U;
        std::optional<std::string>       privateArea;
        std::uint32_t                    privateAreaType = 0U;
        std::vector<HarmfulMedicineSlot> slots;
    };

    struct ResourceMedicineRecord
    {
        std::uint32_t                                  sessionId                   = 0;
        std::uint64_t                                  generation                  = 0;
        std::uint64_t                                  worldGeneration             = 0;
        std::uint64_t                                  event                       = 0;
        std::uint64_t                                  appliedAt                   = 0;
        std::uint64_t                                  recastUntil                 = 0;
        std::uint32_t                                  hpIncrement                 = 0;
        std::uint32_t                                  mpIncrement                 = 0;
        std::uint64_t                                  protectInstanceGeneration   = 0;
        std::int64_t                                   protectContribution         = 0;
        std::uint64_t                                  attributeInstanceGeneration = 0;
        std::optional<CharacterStatusEffect>           attributeBefore;
        bool                                           actionEnded      = false;
        bool                                           sourceSettled    = false;
        bool                                           recipientSettled = false;
        bool                                           applied          = false;
        bool                                           published        = false;
        std::optional<TonicMedicineLiveOutcome>        tonic;
        std::optional<FriendlyStatusEffectLiveOutcome> friendlyStatusEffect;
        std::optional<HarmfulMedicineLiveOutcome>      harmful;
        std::optional<CleanseMedicineLiveOutcome>      cleanse;
        ResourceMedicineTransaction                    transaction;
        std::optional<CharacterCore>                   savedCharacter;
    };

    [[nodiscard]] MapLuaResourceMedicineHandler                          MakeResourceMedicineHandlerForSession(MapSession& session, std::uint32_t owner);
    [[nodiscard]] ResourceMedicineRepositoryResult                       SaveResourceMedicine(ResourceMedicineRecord& record);
    [[nodiscard]] bool                                                   RetryResourceMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] bool                                                   StartFriendlyProtectRecord(MapSession& source, MapSession& recipient, const MapLuaResourceMedicineRequest& request, const CharacterInventoryItem& item, const MapLuaProtectMedicineDefinition& definition, ActorHandle sourceHandle, ActorHandle recipientHandle, std::uint64_t now);
    [[nodiscard]] bool                                                   RetryFriendlyProtectRecord(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] bool                                                   ReconcileEndedFriendlyProtect(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] bool                                                   FriendlyProtectParticipantsMatch(const ResourceMedicineRecord& record,
                                                                                                          MapSession*&                  source,
                                                                                                          MapSession*&                  recipient,
                                                                                                          bool                          applied);
    [[nodiscard]] static bool                                            FriendlyProtectSourceMatches(const MapSession&             source,
                                                                                                      const ResourceMedicineRecord& record,
                                                                                                      bool                          applied);
    [[nodiscard]] static bool                                            FriendlyProtectRecipientMatches(const MapSession&             recipient,
                                                                                                         const ResourceMedicineRecord& record,
                                                                                                         bool                          applied);
    [[nodiscard]] static std::optional<std::vector<protocol::SubPacket>> PrepareFriendlyProtectRecipientSends(
        const MapSession& recipient, const CharacterStatusEffect& protect, std::uint64_t appliedAt);
    void                                                          ReleaseFriendlyProtectHolds(const ResourceMedicineRecord& record);
    [[nodiscard]] bool                                            StartCleanseMedicineRecord(MapSession& source, MapSession& recipient, const MapLuaResourceMedicineRequest& request, const CharacterInventoryItem& item, const MapLuaCleanseMedicineDefinition& definition, ActorHandle sourceHandle, ActorHandle recipientHandle, std::uint64_t now);
    [[nodiscard]] bool                                            RetryCleanseMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] bool                                            ReconcileEndedCleanseMedicine(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] bool                                            CleanseMedicineParticipantsMatch(const ResourceMedicineRecord& record,
                                                                                                   MapSession*&                  source,
                                                                                                   MapSession*&                  recipient,
                                                                                                   bool                          applied);
    [[nodiscard]] static bool                                     CleanseMedicineRecipientMatches(const MapSession&             recipient,
                                                                                                  const ResourceMedicineRecord& record,
                                                                                                  bool                          applied);
    [[nodiscard]] std::optional<std::vector<protocol::SubPacket>> PrepareCleanseMedicineRecipientSends(
        const MapSession& recipient, const ResourceMedicineRecord& record, bool survivingRowsOnly);
    void ApplyCleanseMedicineRecipient(MapSession&                       recipient,
                                       const ResourceMedicineRecord&     record,
                                       bool                              survivingRowsOnly,
                                       std::vector<protocol::SubPacket>& sends);
    void ReleaseCleanseMedicineHolds(const ResourceMedicineRecord& record);

    [[nodiscard]] bool                                            StartHarmfulMedicineRecord(MapSession&                            source,
                                                                                             const MapLuaResourceMedicineRequest&   request,
                                                                                             const CharacterInventoryItem&          item,
                                                                                             const MapLuaHarmfulMedicineDefinition& definition,
                                                                                             std::uint64_t                          now);
    [[nodiscard]] bool                                            RetryHarmfulMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] bool                                            HarmfulTargetMatches(const ResourceMedicineRecord& record);
    [[nodiscard]] std::optional<protocol::SubPacket>              PrepareHarmfulSnapshot(const ResourceMedicineRecord& record);
    void                                                          ClearPendingHarmfulStatus(std::uint32_t actorId, std::uint32_t statusId);
    [[nodiscard]] bool                                            StartTonicMedicineRecord(MapSession&                          source,
                                                                                           const MapLuaResourceMedicineRequest& request,
                                                                                           const CharacterInventoryItem&        item,
                                                                                           const MapLuaTonicMedicineDefinition& definition,
                                                                                           std::uint64_t                        now);
    [[nodiscard]] bool                                            RetryTonicMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] bool                                            TonicMedicineParticipantsMatch(const ResourceMedicineRecord& record,
                                                                                                 MapSession*&                  source,
                                                                                                 MapSession*&                  recipient,
                                                                                                 bool                          applied);
    [[nodiscard]] static bool                                     TonicMedicineSourceMatches(const MapSession&             source,
                                                                                             const ResourceMedicineRecord& record,
                                                                                             bool                          applied);
    void                                                          ReleaseTonicMedicineHolds(const ResourceMedicineRecord& record);
    [[nodiscard]] bool                                            ReconcileEndedTonicMedicine(const std::shared_ptr<ResourceMedicineRecord>& record);
    [[nodiscard]] std::optional<std::vector<protocol::SubPacket>> PrepareTonicRecipientDataResync(
        const MapSession& recipient, const InPlaceRaisePreparation& pending, bool alreadySettled, std::uint64_t now);
    [[nodiscard]] bool                                                         HasUnsettledTonicParticipant(std::uint32_t characterId) const;
    [[nodiscard]] std::vector<TonicStatusSnapshotRecord>                       TonicSnapshotRecords(std::uint32_t characterId) const;
    [[nodiscard]] bool                                                         PrepareTonicStatusValidationSnapshot(std::uint32_t                                 sessionId,
                                                                                                                    std::optional<TonicStatusValidationSnapshot>& validationSnapshot);
    [[nodiscard]] bool                                                         ValidateTonicStatusValidationSnapshot(const MapPacketProcessorEvent& event) const;
    [[nodiscard]] bool                                                         SettleResourceMedicineForAdmission(std::uint32_t characterId);
    void                                                                       RetryResourceMedicines(std::uint64_t now);
    std::unordered_map<std::uint32_t, std::shared_ptr<ResourceMedicineRecord>> resourceMedicines_;

    struct MateriaConversionRecord
    {
        std::uint32_t                 sessionId          = 0;
        std::uint32_t                 characterId        = 0;
        std::uint64_t                 mapGeneration      = 0;
        std::uint64_t                 worldGeneration    = 0;
        std::uint64_t                 eventGeneration    = 0;
        std::uint16_t                 slot               = 0;
        bool                          planning           = false;
        bool                          presentationIssued = false;
        MateriaConversionTransaction  transaction;
        MapLuaMateriaConversionResult result;
    };

    [[nodiscard]] MapLuaBazaarPurchaseHandler    MakeBazaarPurchaseHandlerForSession(MapSession& session, std::uint32_t owner);
    [[nodiscard]] MapLuaBazaarPurchaseHandler    MakeBazaarListingHandlerForSession(MapSession& session, std::uint32_t owner);
    [[nodiscard]] MapLuaBazaarPurchaseHandler    MakePlayerRepairHandlerForSession(MapSession& session, std::uint32_t owner);
    void                                         PublishBazaarSign(MapSession& session, std::uint8_t wasOn);
    [[nodiscard]] MapLuaMateriaConversionHandler MakeMateriaConversionHandlerForSession(MapSession& session, std::uint32_t owner);
    [[nodiscard]] bool                           RetryMateriaConversionRecord(const std::shared_ptr<MateriaConversionRecord>& record);
    [[nodiscard]] bool                           SettleMateriaConversionForAdmission(std::uint32_t characterId);
    void                                         RefreshMateriaConversionHold(std::uint32_t characterId);
    void                                         RetryMateriaConversions();
    [[nodiscard]] MapLuaMateriaMeldHandler       MakeMateriaMeldHandlerForSession(MapSession& session, std::uint32_t owner);

    // The pair the client was asked to confirm. A commit consumes it.
    struct MateriaMeldOffer
    {
        std::uint64_t equipmentServerItemId = 0;
        std::uint64_t materiaServerItemId   = 0;
    };

    std::unordered_map<std::uint32_t, MateriaMeldOffer>                         materiaMeldOffers_;
    std::mt19937_64                                                             materiaConversionRandom_{ std::random_device{}() };
    std::function<std::uint32_t(std::uint32_t)>                                 materiaConversionDraw_;
    std::unordered_map<std::uint32_t, std::shared_ptr<MateriaConversionRecord>> materiaConversions_;

    struct SynthesisReload
    {
        bool          saving     = true;
        std::uint64_t generation = 0;
        std::uint64_t eventOwner = 0;
        std::uint8_t  eventType  = 0;
        std::string   eventName;
        std::uint64_t reservedItemIdFloor = 0;
        std::uint32_t serverCodes         = 0;
        std::uint32_t eventUnknown        = 0;
        std::uint64_t coroutineId         = 0;
        bool          localCraft          = false;
    };

    void                                               MarkSynthesisReload(const MapSession& session, bool localCraft);
    void                                               RequireInventoryReloadForCraftEvent(const MapSession& session, const CharacterCore& pending);
    void                                               RequireInventoryReloadForLiveEvent(const MapSession& session);
    [[nodiscard]] bool                                 CloseLocalGuildleveSynthesis(MapSession& session);
    [[nodiscard]] bool                                 CloseLocalGuildleveSynthesisForTransfer(MapSession& session, std::string_view reason);
    [[nodiscard]] bool                                 RecoverSynthesis(std::uint32_t characterId);
    std::unordered_map<std::uint32_t, SynthesisReload> synthesisReloads_;

    std::vector<GatheringAction> gatheringActions_{ GetGatheringActions().begin(), GetGatheringActions().end() };

    MapRuntime& runtime_;
};

} // namespace bahamut::map
