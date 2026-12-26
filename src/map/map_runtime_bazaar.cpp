#include "map_runtime.h"

#include "actor/static_actors.h"
#include "battle/battle_entity.h"
#include "data/enums/command.h"
#include "hash/murmur2.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::BazaarSignFlags;

MapLuaBazaarPurchasePreparation PrepareBazaarPurchase(
    const CharacterCore& buyer, const CharacterCore& seller, const MapLuaBazaarPurchaseRequest& request, const MapLuaItemEntry& itemCatalog, const MapLuaItemEntry& gilCatalog, const std::uint8_t taxPercent, std::uint32_t buyerFee)
{
    MapLuaBazaarPurchasePreparation result;
    result.request    = request;
    const auto refuse = [&](std::string error)
    {
        result.error = std::move(error);
        return result;
    };
    if (buyer.id == 0 || seller.id == 0 || buyer.id == seller.id || request.sellerActorId != seller.id ||
        request.packageId != kCharacterItemPackageBazaar || request.quantity == 0 ||
        request.quotedTotal > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
    {
        return refuse("invalid_input");
    }
    const auto package = std::find_if(seller.itemPackages.begin(), seller.itemPackages.end(), [](const auto& value)
                                      {
                                          return value.packageId == kCharacterItemPackageBazaar;
                                      });
    if (package == seller.itemPackages.end() || request.slot >= package->items.size())
    {
        return refuse("invalid_listing");
    }
    result.listing   = package->items[request.slot];
    const auto& item = result.listing;
    if (!item.dealing || item.serverItemId == 0 || item.itemId != request.itemId || item.quantity == 0 || item.quality == 0 ||
        itemCatalog.itemId != item.itemId || itemCatalog.maxStack == 0 || item.quantity > itemCatalog.maxStack || itemCatalog.isExclusive ||
        gilCatalog.itemId != kGilItemId)
    {
        return refuse("ineligible");
    }
    // This first preparation stop has a bound normal inventory destination.
    // Currency and key-item listing classification remains a separate join.
    if (!itemCatalog.category.starts_with("Normal/"))
    {
        return refuse("held_item_package");
    }
    const auto& dealing = *item.dealing;
    if (dealing.bazaarMode != kBazaarModeSingle && dealing.bazaarMode != kBazaarModeStack && dealing.bazaarMode != kBazaarModeLot)
    {
        return refuse("held_mode");
    }
    // [CL] Mode 13 prices the whole offered count: the buyer takes all of it and
    // attached2 is the total, not a unit price.
    if (dealing.dealingTag != kBazaarDealingTag || dealing.dealingValue != 0 || dealing.dealingMode != kBazaarDealingMode ||
        dealing.dealingAttached1 != 0 || dealing.dealingAttached3 != 0 || request.quantity > item.quantity ||
        (dealing.bazaarMode == kBazaarModeSingle && (request.quantity != 1 || item.quantity != 1)) ||
        (dealing.bazaarMode == kBazaarModeLot && request.quantity != item.quantity))
    {
        return refuse("invalid_listing");
    }
    result.unitPrice          = dealing.dealingAttached2;
    const std::uint64_t total = dealing.bazaarMode == kBazaarModeLot ? std::uint64_t(result.unitPrice) : std::uint64_t(result.unitPrice) * request.quantity;
    if (total > std::numeric_limits<std::int32_t>::max() || total != request.quotedTotal)
    {
        return refuse("stale_quote");
    }
    const auto gil = [](const CharacterCore& character) -> std::optional<std::uint32_t>
    {
        std::uint64_t amount = 0;
        for (const auto& pack : character.itemPackages)
        {
            if (pack.packageId == kCharacterItemPackageCurrencyCrystals)
            {
                for (const auto& row : pack.items)
                {
                    if (row.itemId == kGilItemId)
                    {
                        if (row.quality != 1 || row.serverItemId == 0 || amount > std::numeric_limits<std::uint32_t>::max() - row.quantity)
                        {
                            return std::nullopt;
                        }
                        amount += row.quantity;
                    }
                }
            }
        }
        return static_cast<std::uint32_t>(amount);
    };
    const auto buyerGil  = gil(buyer);
    const auto sellerGil = gil(seller);
    if (!buyerGil || !sellerGil)
    {
        return refuse("invalid_balance");
    }
    // The buyer alone pays the fee on top of the price.
    const std::uint64_t debitTotal = total + buyerFee;
    if (*buyerGil < debitTotal)
    {
        return refuse("insufficient_gil");
    }
    const auto gilCap = gilCatalog.maxStack == 0 ? std::numeric_limits<std::uint32_t>::max() : gilCatalog.maxStack;
    // The buyer pays the listed total and the seller is paid it less the displayed tax.
    // The seller as payer rests on one 2012 player post: forum.square-enix.com/ffxiv/threads/51072.
    const std::uint64_t proceeds = total - total * taxPercent / 100U;
    if (proceeds > gilCap || *sellerGil > gilCap - proceeds)
    {
        return refuse("seller_balance_full");
    }
    const auto* destination   = FindCharacterItemPackage(buyer, kCharacterItemPackageNormal);
    const bool  modifiedMerge = destination && std::any_of(destination->items.begin(), destination->items.end(), [&](const auto& row)
                                                           {
                                                              return row.itemId == item.itemId && row.quality == item.quality && (row.modifiers || row.dealing);
                                                           });
    if (request.quantity != item.quantity && (item.modifiers || modifiedMerge))
    {
        return refuse("held_modified_partial");
    }
    result.buyerCopy                                 = buyer;
    result.sellerCopy                                = seller;
    const auto floor                                 = std::max(buyer.nextGeneratedServerItemIdFloor, seller.nextGeneratedServerItemIdFloor);
    result.buyerCopy.nextGeneratedServerItemIdFloor  = floor;
    result.sellerCopy.nextGeneratedServerItemIdFloor = floor;
    std::vector<InventoryOperation> buyerChanges;
    std::vector<InventoryOperation> sellerChanges;
    InventoryOperation              debit;
    debit.kind      = InventoryOperationKind::RemoveItem;
    debit.packageId = kCharacterItemPackageCurrencyCrystals;
    debit.itemId    = kGilItemId;
    debit.quantity  = static_cast<std::uint32_t>(debitTotal);
    debit.quality   = 1;
    if (debitTotal != 0)
    {
        buyerChanges.push_back(debit);
    }
    if (total != 0)
    {
        auto credit     = debit;
        credit.kind     = InventoryOperationKind::AddItem;
        credit.quantity = static_cast<std::uint32_t>(proceeds);
        credit.maxStack = gilCatalog.maxStack;
        sellerChanges.push_back(credit);
    }
    InventoryOperation removal;
    removal.kind         = InventoryOperationKind::RemoveItemAtSlot;
    removal.packageId    = kCharacterItemPackageBazaar;
    removal.itemId       = item.itemId;
    removal.slot         = request.slot;
    removal.serverItemId = item.serverItemId;
    removal.quantity     = request.quantity;
    removal.quality      = item.quality;
    sellerChanges.insert(sellerChanges.begin(), removal);
    InventoryOperation delivery;
    delivery.packageId   = kCharacterItemPackageNormal;
    delivery.itemId      = item.itemId;
    delivery.quantity    = request.quantity;
    delivery.quality     = item.quality;
    delivery.maxStack    = itemCatalog.maxStack;
    delivery.isRare      = itemCatalog.isRare;
    delivery.isExclusive = itemCatalog.isExclusive;
    delivery.modifiers   = item.modifiers;
    // A bought item reaches the buyer with no spiritbond.
    if (delivery.modifiers)
    {
        delivery.modifiers->spiritbind = 0;
    }
    if (request.quantity == item.quantity)
    {
        delivery.exactItem            = item;
        delivery.exactItem->modifiers = delivery.modifiers;
        delivery.exactItem->dealing.reset();
    }
    buyerChanges.push_back(delivery);
    // A rare item on sale in the buyer's own Bazaar is still held.
    const auto* ownListings = FindCharacterItemPackage(buyer, kCharacterItemPackageBazaar);
    if (itemCatalog.isRare && ownListings && std::any_of(ownListings->items.begin(), ownListings->items.end(), [&](const auto& row)
                                                         {
                                                             return row.itemId == item.itemId;
                                                         }))
    {
        return refuse("buyer_inventory_full");
    }
    // Preview only. The existing inventory owner validates capacity and stack
    // rules on copies; no packets or generated IDs escape as an issued sale.
    auto buyerPlan = ApplyInventoryOperations(result.buyerCopy, buyer.id, buyerChanges);
    if (!buyerPlan.Succeeded())
    {
        return refuse("buyer_inventory_full");
    }
    result.sellerCopy.nextGeneratedServerItemIdFloor = std::max(result.sellerCopy.nextGeneratedServerItemIdFloor, result.buyerCopy.nextGeneratedServerItemIdFloor);
    auto sellerPlan                                  = ApplyInventoryOperations(result.sellerCopy, seller.id, sellerChanges);
    if (!sellerPlan.Succeeded() || !RefreshBazaarRepairLinks(result.sellerCopy, seller))
    {
        return refuse("seller_inventory_full");
    }
    result.buyerChanges.insert(result.buyerChanges.end(), buyerPlan.stateChanges.begin(), buyerPlan.stateChanges.end());
    result.sellerChanges.insert(result.sellerChanges.end(), sellerPlan.stateChanges.begin(), sellerPlan.stateChanges.end());
    if (item.modifiers && item.modifiers->spiritbind != 0)
    {
        for (const auto& change : buyerPlan.stateChanges)
        {
            if (change.kind == ItemChangeKind::AttachItem)
            {
                result.buyerChanges.push_back(MakeAttachedBondReset(change));
            }
        }
    }
    result.pending = true;
    result.error.clear();
    return result;
}

namespace runtime_detail
{

// Retail and repair dealer signs use separate client work flags.
std::uint8_t BazaarSignFlags(const CharacterCore& character)
{
    const auto*  package = FindCharacterItemPackage(character, kCharacterItemPackageBazaar);
    std::uint8_t flags   = 0;
    if (package)
    {
        for (const auto& item : package->items)
        {
            if (!item.dealing)
            {
                continue;
            }
            const auto mode = item.dealing->bazaarMode;
            if (mode == kBazaarModeSingle || mode == kBazaarModeStack || mode == kBazaarModeLot || mode == 20)
            {
                flags |= 1;
            }
            if (mode == kBazaarModeRepair)
            {
                flags |= 2;
            }
        }
    }
    return flags;
}

} // namespace runtime_detail

[[nodiscard]] bool SameBazaarListing(const CharacterInventoryItem& left, const CharacterInventoryItem& right)
{
    if (std::tie(left.serverItemId, left.itemId, left.quantity, left.quality) !=
            std::tie(right.serverItemId, right.itemId, right.quantity, right.quality) ||
        left.modifiers.has_value() != right.modifiers.has_value() || left.dealing.has_value() != right.dealing.has_value())
    {
        return false;
    }
    if (left.modifiers)
    {
        const auto& a = *left.modifiers;
        const auto& b = *right.modifiers;
        if (std::tie(a.durability, a.mainQuality, a.subQuality, a.param1, a.param2, a.param3, a.spiritbind, a.materia) !=
            std::tie(b.durability, b.mainQuality, b.subQuality, b.param1, b.param2, b.param3, b.spiritbind, b.materia))
        {
            return false;
        }
    }
    if (left.dealing)
    {
        const auto& a = *left.dealing;
        const auto& b = *right.dealing;
        if (std::tie(a.dealingValue, a.dealingMode, a.dealingAttached1, a.dealingAttached2, a.dealingAttached3, a.dealingTag, a.bazaarMode) !=
            std::tie(b.dealingValue, b.dealingMode, b.dealingAttached1, b.dealingAttached2, b.dealingAttached3, b.dealingTag, b.bazaarMode))
        {
            return false;
        }
    }
    return true;
}

MapLuaBazaarPurchaseHandler MapRuntimeInventory::MakeBazaarPurchaseHandlerForSession(MapSession& source, std::uint32_t owner)
{
    const auto sessionId        = source.sessionId;
    const auto mapGeneration    = source.registrationGeneration;
    const auto worldGeneration  = source.worldRegistrationGeneration;
    const auto eventName        = source.currentEventName;
    const auto eventType        = source.currentEventType;
    const auto params           = source.currentEventLuaParams;
    const auto buyerCharacterId = source.character ? source.character->id : 0U;
    const auto zoneId           = source.zoneId;
    auto       frozen           = std::make_shared<std::optional<MapLuaBazaarPurchasePreparation>>();
    auto       preparing        = std::make_shared<bool>(false);
    auto       completion       = std::make_shared<std::optional<MapLuaBazaarPurchasePreparation>>();
    auto       befores          = std::make_shared<std::optional<std::pair<CharacterCore, CharacterCore>>>();
    auto       sellerIdentity   = std::make_shared<std::array<std::uint64_t, 3>>();
    // Deal and Undeal are separate commands and share this handler slot.
    auto listing = MakeBazaarListingHandlerForSession(source, owner);
    auto repair  = MakePlayerRepairHandlerForSession(source, owner);
    return [this, sessionId, mapGeneration, worldGeneration, owner, eventName, eventType, params, buyerCharacterId, zoneId, frozen, preparing, completion, befores, sellerIdentity, listing, repair](const MapLuaBazaarPurchaseRequest& request)
    {
        if (request.operation == MapLuaBazaarPurchaseRequest::Operation::RepairOrder ||
            request.operation == MapLuaBazaarPurchaseRequest::Operation::RepairDeal ||
            request.operation == MapLuaBazaarPurchaseRequest::Operation::RepairUndeal ||
            request.operation == MapLuaBazaarPurchaseRequest::Operation::Repair ||
            request.operation == MapLuaBazaarPurchaseRequest::Operation::RepairEquipped)
        {
            return repair(request);
        }
        if (request.operation != MapLuaBazaarPurchaseRequest::Operation::Purchase)
        {
            return listing(request);
        }
        MapLuaBazaarPurchasePreparation refused;
        const auto                      sameEvent = [&](const MapSession* session)
        {
            return session && session->character && session->character->id == buyerCharacterId && session->zoneId == zoneId && owner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::BazaarTrade)) &&
                   session->registrationGeneration == mapGeneration && session->worldRegistrationGeneration == worldGeneration &&
                   session->currentEventOwner == owner && session->currentEventName == eventName && session->currentEventType == eventType &&
                   session->currentEventLuaParams == params;
        };
        auto* buyer = runtime_.sessions_.GetSession(sessionId);
        if (!sameEvent(buyer) || runtime_.outerGenericVars_ || !runtime_.luaRuntime_ || *preparing)
        {
            return refused;
        }
        const auto input  = DecodeLuaParams(params);
        const auto number = [&](std::size_t index, std::uint32_t value)
        {
            return index < input.arguments.size() && input.arguments[index].type == MapLuaRuntimeActionArgumentType::Number &&
                   input.arguments[index].numberValue == static_cast<double>(value);
        };
        if (!input.Succeeded() || input.arguments.size() < 7 || input.arguments[0].type != MapLuaRuntimeActionArgumentType::ItemRef ||
            input.arguments[0].actorId != request.sellerActorId || input.arguments[0].itemRefUnknown != request.itemRefUnknown ||
            input.arguments[0].itemRefPackageId != request.packageId || input.arguments[0].itemRefSlot != request.slot ||
            !number(1, request.quotedTotal) || !number(4, request.sellerActorId) || !number(5, request.quantity) || !number(6, request.itemId))
        {
            refused.error = "invalid_input";
            return refused;
        }
        auto identity   = request;
        identity.settle = false;
        if (*frozen)
        {
            if ((*frozen)->request != identity)
            {
                refused.error = "invalid_input";
                return refused;
            }
            if (*completion)
            {
                return **completion;
            }
            if (!request.settle || !(*frozen)->pending)
            {
                return **frozen;
            }
            if (!AirshipInventoryReady(*buyer))
            {
                return refused;
            }
            auto* seller = runtime_.sessions_.FindSessionByCharacterId(request.sellerActorId);
            if (!seller || !seller->character || seller->zoneId != zoneId || !AirshipInventoryReady(*seller) || !*befores ||
                seller->sessionId != (*sellerIdentity)[0] || seller->registrationGeneration != (*sellerIdentity)[1] || seller->worldRegistrationGeneration != (*sellerIdentity)[2] ||
                seller->character->currentPrivateArea || seller->character->currentPrivateAreaType != 0 ||
                buyer->character->currentPrivateArea || buyer->character->currentPrivateAreaType != 0 ||
                seller->activeTradeTransaction || buyer->activeTradeTransaction)
            {
                return refused;
            }
            BazaarPurchaseTransaction transaction;
            transaction.buyerBefore  = *buyer->character;
            transaction.sellerBefore = *seller->character;
            transaction.buyerAfter   = (*frozen)->buyerCopy;
            transaction.sellerAfter  = (*frozen)->sellerCopy;
            // A fresh preparation on current live state must reproduce the
            // frozen inventory images; database raw reads own the final fence.
            const auto sameInventory = [](const CharacterCore& a, const CharacterCore& b)
            {
                if (a.itemPackages.size() != b.itemPackages.size())
                {
                    return false;
                }
                for (std::size_t i = 0; i < a.itemPackages.size(); ++i)
                {
                    const auto& x = a.itemPackages[i];
                    const auto& y = b.itemPackages[i];
                    if (x.packageId != y.packageId || x.items.size() != y.items.size())
                    {
                        return false;
                    }
                    for (std::size_t j = 0; j < x.items.size(); ++j)
                    {
                        if (!SameBazaarListing(x.items[j], y.items[j]))
                        {
                            return false;
                        }
                    }
                }
                return true;
            };
            if (!sameInventory(*buyer->character, (**befores).first) || !sameInventory(*seller->character, (**befores).second))
            {
                refused.error = "stale_listing";
                return refused;
            }
            transaction.buyerChanges                          = (*frozen)->buyerChanges;
            transaction.sellerChanges                         = (*frozen)->sellerChanges;
            transaction.listingInstanceId                     = (*frozen)->listing.serverItemId;
            transaction.quantity                              = request.quantity;
            transaction.total                                 = request.quotedTotal;
            const auto reserved                               = std::max(transaction.buyerAfter.nextGeneratedServerItemIdFloor, transaction.sellerAfter.nextGeneratedServerItemIdFloor);
            buyer->character->nextGeneratedServerItemIdFloor  = std::max(buyer->character->nextGeneratedServerItemIdFloor, reserved);
            seller->character->nextGeneratedServerItemIdFloor = std::max(seller->character->nextGeneratedServerItemIdFloor, reserved);
            *completion                                       = SettleBazaar(transaction,
                                                                             { sessionId, mapGeneration, worldGeneration },
                                                                             { seller->sessionId, seller->registrationGeneration, seller->worldRegistrationGeneration },
                                                                             **frozen);
            return **completion;
        }
        if (request.settle || !AirshipInventoryReady(*buyer))
        {
            return refused;
        }
        auto* seller = runtime_.sessions_.FindSessionByCharacterId(request.sellerActorId);
        if (!seller || !seller->character || seller == buyer || seller->zoneId != buyer->zoneId ||
            buyer->character->currentPrivateArea || seller->character->currentPrivateArea ||
            buyer->character->currentPrivateAreaType != 0 || seller->character->currentPrivateAreaType != 0 || !AirshipInventoryReady(*seller))
        {
            return refused;
        }
        const auto observedPackage = std::find_if(seller->character->itemPackages.begin(), seller->character->itemPackages.end(), [](const auto& value)
                                                  {
                                                      return value.packageId == kCharacterItemPackageBazaar;
                                                  });
        if (observedPackage == seller->character->itemPackages.end() || request.slot >= observedPackage->items.size())
        {
            return refused;
        }
        const auto observedListing       = observedPackage->items[request.slot];
        const auto sellerSessionId       = seller->sessionId;
        const auto sellerMapGeneration   = seller->registrationGeneration;
        const auto sellerWorldGeneration = seller->worldRegistrationGeneration;
        *preparing                       = true;
        GenericVarScopeExit preparationScope{ [preparing]
                                              {
                                                  *preparing = false;
                                              } };
        const auto item = runtime_.luaRuntime_->FindItemData(request.itemId);
        const auto gil  = runtime_.luaRuntime_->FindItemData(kGilItemId);
        buyer           = runtime_.sessions_.GetSession(sessionId);
        seller          = runtime_.sessions_.GetSession(sellerSessionId);
        if (!sameEvent(buyer) || !seller || !seller->character || seller->character->id != request.sellerActorId ||
            seller->registrationGeneration != sellerMapGeneration || seller->worldRegistrationGeneration != sellerWorldGeneration ||
            seller->zoneId != buyer->zoneId || buyer->character->currentPrivateArea || seller->character->currentPrivateArea ||
            buyer->character->currentPrivateAreaType != 0 || seller->character->currentPrivateAreaType != 0 ||
            !AirshipInventoryReady(*seller) || !item || !gil)
        {
            return refused;
        }
        const auto currentPackage = std::find_if(seller->character->itemPackages.begin(), seller->character->itemPackages.end(), [](const auto& value)
                                                 {
                                                     return value.packageId == kCharacterItemPackageBazaar;
                                                 });
        if (currentPackage == seller->character->itemPackages.end() || request.slot >= currentPackage->items.size() ||
            !SameBazaarListing(observedListing, currentPackage->items[request.slot]))
        {
            refused.error = "stale_listing";
            return refused;
        }
        const auto* zone    = runtime_.zoneRegistry_.GetZone(seller->zoneId);
        auto        pending = PrepareBazaarPurchase(*buyer->character, *seller->character, identity, *item, *gil, BazaarTaxPercent(zone && (zone->isInn || zone->isWard)));
        *befores            = std::pair{ *buyer->character, *seller->character };
        *sellerIdentity     = { seller->sessionId, seller->registrationGeneration, seller->worldRegistrationGeneration };
        if (pending.pending && ((buyer->synthesisTransaction && !buyer->synthesisTransaction->transaction.PreservesClaims(pending.buyerCopy)) ||
                                (seller->synthesisTransaction && !seller->synthesisTransaction->transaction.PreservesClaims(pending.sellerCopy))))
        {
            pending.pending = false;
            pending.error   = "unavailable";
        }
        // One outcome belongs to this synchronous command dispatch. These wire
        // bytes provide no discriminator for a later, otherwise identical event.
        *frozen = pending;
        return pending;
    };
}

// [CL] The seller sign is charaWork.eventTemp.bazaarRetail. A live change uses
// the work target of the client's `bazaar` sync tag so the nameplate rejudges;
// "/_init" is for the spawn snapshot only. The change goes to the seller and to
// the players who can see the seller.
void MapRuntimeInventory::PublishBazaarSign(MapSession& session, std::uint8_t wasOn)
{
    if (!session.character || BazaarSignFlags(*session.character) == wasOn)
    {
        return;
    }
    const auto flags = BazaarSignFlags(*session.character);
    for (unsigned index = 0; index != 2; ++index)
    {
        const auto mask = 1U << index;
        if ((flags & mask) == (wasOn & mask))
        {
            continue;
        }
        // repair-dealer work uses the existing generic property route.
        const std::array values = { protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2(index == 0 ? "charaWork.eventTemp.bazaarRetail" : "charaWork.eventTemp.bazaarRepair"),
            (flags & mask) != 0 ? 1 : 0) };
        auto             packet = protocol::map::BuildSetActorPropertyValuesPacket(session.ActorId(), "charaWork/bazaar", values);
        if (packet)
        {
            runtime_.AppendPendingSessionSends(session.sessionId, { *packet });
            runtime_.BroadcastToZone(session.character->EffectiveZoneId(), { *packet }, session.sessionId, session.character->position, runtime_.SessionBroadcastScope(session));
        }
    }
}

MapLuaBazaarPurchaseHandler MapRuntimeInventory::MakeBazaarListingHandlerForSession(MapSession& source, std::uint32_t owner)
{
    using Operation = MapLuaBazaarPurchaseRequest::Operation;

    const auto sessionId       = source.sessionId;
    const auto mapGeneration   = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto eventName       = source.currentEventName;
    const auto eventType       = source.currentEventType;
    const auto params          = source.currentEventLuaParams;
    const auto characterId     = source.character ? source.character->id : 0U;
    const auto zoneId          = source.zoneId;
    if (source.currentSpawnedRetainer && RetainerEventOwnerAdmitted(*source.currentSpawnedRetainer, owner))
    {
        const auto retainerId    = source.currentSpawnedRetainer->retainerId;
        const auto retainerActor = source.currentSpawnedRetainer->actorId;
        const auto selection     = source.lastEventUpdateLuaParams;
        auto       retained      = std::make_shared<std::optional<MapLuaBazaarPurchasePreparation>>();
        auto       running       = std::make_shared<bool>(false);
        return [this, sessionId, mapGeneration, worldGeneration, owner, retainerActor, eventName, eventType, params, characterId, zoneId, retainerId, selection, retained, running](const MapLuaBazaarPurchaseRequest& request)
        {
            MapLuaBazaarPurchasePreparation refused;
            refused.request      = request;
            const auto sameEvent = [&](const MapSession* session)
            {
                return session && session->character && session->character->id == characterId && session->zoneId == zoneId &&
                       session->registrationGeneration == mapGeneration && session->worldRegistrationGeneration == worldGeneration &&
                       session->currentEventOwner == owner && session->currentEventName == eventName && session->currentEventType == eventType &&
                       session->currentEventLuaParams == params && session->lastEventUpdateLuaParams == selection && session->sentRetainerSpawn &&
                       session->currentSpawnedRetainer && session->currentSpawnedRetainer->actorId == retainerActor &&
                       RetainerEventOwnerAdmitted(*session->currentSpawnedRetainer, owner) &&
                       session->currentSpawnedRetainer->retainerId == retainerId && session->currentSpawnedRetainer->ownerCharacterId == characterId;
            };
            auto*      session = runtime_.sessions_.GetSession(sessionId);
            const bool deal    = request.operation == Operation::Deal;
            if (!sameEvent(session) || (!deal && request.operation != Operation::Undeal) || request.sellerActorId != retainerActor ||
                runtime_.outerGenericVars_ || !runtime_.luaRuntime_ || *running)
            {
                return refused;
            }
            if (*retained)
            {
                return (*retained)->request == request ? **retained : refused;
            }
            const auto remember = [&](bool applied, std::string error)
            {
                auto outcome    = refused;
                outcome.pending = applied;
                outcome.applied = applied;
                outcome.error   = std::move(error);
                *retained       = outcome;
                return outcome;
            };
            // xivl-client-scripts:docs/bazaar-retainer-client-contracts.md,
            // normal list return: (21,item,mode,gil,package,rewardPackage,count,price,...).
            // Same record, "Retainer withdrawal event result":
            // (22,item,mode,0,package,0,count,price,catalog,...name); the price is the third
            // _getDealingAttached result.
            // xivl-client-scripts:docs/retainer-widget-results.md, "Code 22 issuer":
            // operateBazaarAbort selects 22.
            const auto input  = DecodeLuaParams(selection);
            const auto number = [&](std::size_t index, std::uint32_t value)
            {
                return index < input.arguments.size() && input.arguments[index].type == MapLuaRuntimeActionArgumentType::Number &&
                       input.arguments[index].numberValue == static_cast<double>(value);
            };
            if (!input.Succeeded() || input.arguments.size() < 9 || !number(0, deal ? 21 : 22) ||
                (deal && (!number(2, request.mode) || !number(3, kGilItemId) || !number(6, request.quantity) || !number(7, request.unitPrice))) ||
                (!deal && (!number(3, 0) || !number(4, kCharacterItemPackageBazaar + 1) || !number(5, 0) ||
                           input.arguments.back().type != MapLuaRuntimeActionArgumentType::Type9 || input.arguments.back().type9Item1 == 0)) ||
                input.arguments[1].type != MapLuaRuntimeActionArgumentType::ItemRef ||
                input.arguments[1].actorId != retainerActor || input.arguments[1].itemRefUnknown != request.itemRefUnknown ||
                input.arguments[1].itemRefPackageId != request.packageId || input.arguments[1].itemRefSlot != request.slot ||
                request.packageId != (deal ? kCharacterItemPackageNormal : kCharacterItemPackageBazaar))
            {
                return remember(false, "invalid_input");
            }
            if (!AirshipInventoryReady(*session) || session->pendingRetainerTransfer || session->activeTradeTransaction || !CharacterOwnsRetainer(characterId, retainerId))
            {
                return remember(false, "unavailable");
            }
            const auto loaded = LoadRetainerStorage(retainerId);
            if (!loaded.Succeeded())
            {
                return remember(false, "unavailable");
            }
            CharacterCore seller;
            seller.id                             = retainerId;
            seller.itemPackages                   = loaded.storage->itemPackages;
            seller.nextGeneratedServerItemIdFloor = session->character->nextGeneratedServerItemIdFloor;
            const auto* package                   = FindCharacterItemPackage(seller, request.packageId);
            if (!package || request.slot >= package->items.size())
            {
                return remember(false, "invalid_item");
            }
            const auto& item = package->items[request.slot];
            if (!deal)
            {
                if (item.serverItemId != input.arguments.back().type9Item1)
                {
                    return remember(false, "invalid_item");
                }
                if (!item.dealing || item.dealing->dealingTag != kBazaarDealingTag || item.dealing->dealingMode != kBazaarDealingMode ||
                    (item.dealing->bazaarMode != kBazaarModeSingle && item.dealing->bazaarMode != kBazaarModeStack && item.dealing->bazaarMode != kBazaarModeLot) ||
                    !number(2, item.dealing->bazaarMode) || !number(6, item.quantity) || !number(7, item.dealing->dealingAttached2) || !number(8, item.itemId))
                {
                    return remember(false, "invalid_listing");
                }
                const auto* normal   = FindCharacterItemPackage(seller, kCharacterItemPackageNormal);
                const auto  capacity = GetRetainerItemPackageCapacity(kCharacterItemPackageNormal);
                if (!normal || !capacity || normal->items.size() >= *capacity)
                {
                    return remember(false, "normal_full");
                }
            }
            *running = true;
            GenericVarScopeExit scope{ [running]
                                       {
                                           *running = false;
                                       } };
            const auto entry = runtime_.luaRuntime_->FindItemData(item.itemId);
            session          = runtime_.sessions_.GetSession(sessionId);
            if (!entry || !sameEvent(session) || !AirshipInventoryReady(*session) || session->pendingRetainerTransfer || session->activeTradeTransaction)
            {
                return remember(false, "unavailable");
            }
            const BazaarListingCatalog catalog{ entry->itemId, entry->maxStack, entry->isRare, entry->isExclusive, entry->category.starts_with("Normal/"), entry->durability };
            auto                       plan = deal ? PlanBazaarDeal(seller, request.slot, request.mode, request.quantity, request.unitPrice, catalog)
                                                   : PlanBazaarUndeal(seller, request.slot, catalog);
            if (!plan.Succeeded())
            {
                return remember(false, plan.error);
            }
            plan.before                                        = seller;
            session->character->nextGeneratedServerItemIdFloor = std::max(session->character->nextGeneratedServerItemIdFloor, plan.copy.nextGeneratedServerItemIdFloor);
            InventorySaveResult resultCode                     = InventorySaveResult::NotSaved;
            const auto          saved                          = SaveRetainerBazaarListing(characterId, plan, resultCode);
            session                                            = runtime_.sessions_.GetSession(sessionId);
            // A listing or delisting changes the star, also when the save reply was lost.
            if (session && resultCode != InventorySaveResult::NotSaved)
            {
                if (auto star = runtime_.RetainerSearchStar(*session))
                {
                    runtime_.AppendPendingSessionSends(sessionId, { std::move(*star) });
                }
                session = runtime_.sessions_.GetSession(sessionId);
            }
            if (resultCode != InventorySaveResult::Saved || !saved.Succeeded())
            {
                // No retainer inventory is cached in the session. A subsequent
                // package request reads saved storage, including a lost save reply.
                return remember(false, resultCode == InventorySaveResult::Unknown ? "purchase_unknown" : "not_saved");
            }
            if (!sameEvent(session))
            {
                return remember(false, "purchase_unknown");
            }
            std::vector<protocol::SubPacket> sends;
            if (BuildBazaarInventoryPublication(retainerActor, plan.copy, seller, sends, true))
            {
                runtime_.AppendPendingSessionSends(sessionId, std::move(sends));
            }
            return remember(true, {});
        };
    }
    auto retained = std::make_shared<std::optional<std::pair<MapLuaBazaarPurchaseRequest, MapLuaBazaarPurchasePreparation>>>();
    auto running  = std::make_shared<bool>(false);
    return [this, sessionId, mapGeneration, worldGeneration, owner, eventName, eventType, params, characterId, zoneId, retained, running](const MapLuaBazaarPurchaseRequest& request)
    {
        MapLuaBazaarPurchasePreparation refused;
        refused.request = request;
        const bool deal = request.operation == Operation::Deal;
        // [CL] Deal is command 24214 and Undeal is command 24216. Only the live
        // event of the calling player may reach this handler.
        const auto sameEvent = [&](const MapSession* session)
        {
            return session && session->character && session->character->id == characterId && session->zoneId == zoneId &&
                   session->registrationGeneration == mapGeneration && session->worldRegistrationGeneration == worldGeneration &&
                   owner == (kStaticActorIdBase | (deal ? static_cast<std::uint32_t>(bahamut::Command::BazaarDeal) : static_cast<std::uint32_t>(bahamut::Command::BazaarUndeal))) && session->currentEventOwner == owner &&
                   session->currentEventName == eventName && session->currentEventType == eventType && session->currentEventLuaParams == params;
        };
        auto* session = runtime_.sessions_.GetSession(sessionId);
        if (request.operation == Operation::Purchase || !sameEvent(session) || runtime_.outerGenericVars_ || !runtime_.luaRuntime_ || *running)
        {
            return refused;
        }
        // One outcome belongs to this synchronous command dispatch. A repeated
        // call returns it; it never writes again.
        if (*retained)
        {
            if ((*retained)->first != request)
            {
                refused.error = "invalid_input";
                return refused;
            }
            return (*retained)->second;
        }
        const auto remember = [&](bool applied, std::string error)
        {
            MapLuaBazaarPurchasePreparation outcome;
            outcome.request = request;
            outcome.pending = applied;
            outcome.applied = applied;
            outcome.error   = applied ? std::string() : std::move(error);
            *retained       = std::pair{ request, outcome };
            return outcome;
        };
        // Deal: (item in the bag, gil, mode, nil, Bazaar actor, quantity, price).
        // Undeal: (listed item, nil, mode, nil, Bazaar actor, ...). The Bazaar actor
        // must be the player itself; a retainer's Bazaar is a separate contract.
        // [CL] The client appends tag 09 with the first eight bytes of each
        // referenced item record, which the server writes as serverItemId. The
        // command acts on that instance only, so a slot that has since been
        // compacted over by another item is refused instead of listed or withdrawn.
        const auto input  = DecodeLuaParams(params);
        const auto number = [&](std::size_t index, std::uint32_t value)
        {
            return index < input.arguments.size() && input.arguments[index].type == MapLuaRuntimeActionArgumentType::Number &&
                   input.arguments[index].numberValue == static_cast<double>(value);
        };
        if (!input.Succeeded() || input.arguments.size() < 7 || input.arguments[0].type != MapLuaRuntimeActionArgumentType::ItemRef ||
            input.arguments[0].actorId != characterId || request.sellerActorId != characterId ||
            input.arguments[0].itemRefUnknown != request.itemRefUnknown || input.arguments[0].itemRefPackageId != request.packageId ||
            input.arguments[0].itemRefSlot != request.slot || !number(4, characterId) ||
            request.packageId != (deal ? kCharacterItemPackageNormal : kCharacterItemPackageBazaar) ||
            (deal && (!number(1, kGilItemId) || !number(2, request.mode) || !number(5, request.quantity) || !number(6, request.unitPrice))) ||
            input.arguments.back().type != MapLuaRuntimeActionArgumentType::Type9 || input.arguments.back().type9Item1 == 0)
        {
            return remember(false, "invalid_input");
        }
        if (!AirshipInventoryReady(*session) || session->activeTradeTransaction)
        {
            return remember(false, "unavailable");
        }
        const auto* sourcePackage = FindCharacterItemPackage(*session->character, request.packageId);
        if (sourcePackage == nullptr || request.slot >= sourcePackage->items.size())
        {
            return remember(false, "invalid_item");
        }
        if (sourcePackage->items[request.slot].serverItemId != input.arguments.back().type9Item1)
        {
            return remember(false, "invalid_item");
        }
        const auto itemId = sourcePackage->items[request.slot].itemId;
        *running          = true;
        const auto entry  = runtime_.luaRuntime_->FindItemData(itemId);
        *running          = false;
        session           = runtime_.sessions_.GetSession(sessionId);
        if (!entry || !sameEvent(session) || !AirshipInventoryReady(*session))
        {
            return remember(false, "unavailable");
        }
        BazaarListingCatalog catalog;
        catalog.itemId         = entry->itemId;
        catalog.maxStack       = entry->maxStack;
        catalog.isRare         = entry->isRare;
        catalog.isExclusive    = entry->isExclusive;
        catalog.normalCategory = entry->category.starts_with("Normal/");
        catalog.durability     = entry->durability;
        const auto plan        = deal ? PlanBazaarDeal(*session->character, request.slot, request.mode, request.quantity, request.unitPrice, catalog)
                                      : PlanBazaarUndeal(*session->character, request.slot, catalog);
        if (!plan.Succeeded())
        {
            return remember(false, plan.error);
        }
        if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(plan.copy))
        {
            return remember(false, "unavailable");
        }
        InventorySaveResult resultCode = InventorySaveResult::NotSaved;
        *running                       = true;
        const auto saved               = SaveBazaarListing(plan, resultCode);
        *running                       = false;
        session                        = runtime_.sessions_.GetSession(sessionId);
        if (!session || !session->character || session->registrationGeneration != mapGeneration || session->worldRegistrationGeneration != worldGeneration)
        {
            return remember(false, resultCode == InventorySaveResult::Saved ? "purchase_unknown" : "not_saved");
        }
        if (resultCode == InventorySaveResult::Unknown)
        {
            // TickInventoryReload applies whichever rows were saved and
            // republishes them with the vacated slots and the seller sign.
            RequireInventoryReload(*session, plan.copy);
            session->bazaarListingResync = true;
            return remember(false, "purchase_unknown");
        }
        if (resultCode != InventorySaveResult::Saved || !saved.Succeeded())
        {
            return remember(false, "not_saved");
        }
        // Publish only after the save: changed packages as full records between
        // the inventory begin/end packets.
        std::vector<protocol::SubPacket> sends;
        const bool                       built     = BuildBazaarInventoryPublication(session->ActorId(), plan.copy, *session->character, sends);
        auto&                            live      = *session->character;
        const auto                       signWasOn = BazaarSignFlags(live);
        ApplyAirshipInventory(live, plan.copy, 0);
        RefreshEquipmentItemReferences(live);
        if (built)
        {
            runtime_.AppendPendingSessionSends(sessionId, std::move(sends));
        }
        else
        {
            session->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
        }
        PublishBazaarSign(*session, signWasOn);
        return remember(true, {});
    };
}

MapLuaBazaarPurchasePreparation MapRuntimeInventory::SettleBazaar(
    BazaarPurchaseTransaction& transaction, const BazaarParticipant& buyerIdentity, const BazaarParticipant& sellerIdentity, MapLuaBazaarPurchasePreparation result)
{
    const MapRuntime::OperationScope operation(runtime_);
    const auto                       owned = [&](const BazaarParticipant& who, std::uint32_t characterId) -> MapSession*
    {
        auto* live = runtime_.sessions_.GetSession(who.sessionId);
        return live && live->character && live->character->id == characterId && live->registrationGeneration == who.mapGeneration &&
                       live->worldRegistrationGeneration == who.worldGeneration
                   ? live
                   : nullptr;
    };
    const auto buyerId  = transaction.buyerBefore.id;
    const auto sellerId = transaction.sellerBefore.id;
    for (auto* live : { owned(buyerIdentity, buyerId), owned(sellerIdentity, sellerId) })
    {
        if (live)
        {
            live->bazaarPurchaseSaving = true;
        }
    }
    InventorySaveResult outcome = InventorySaveResult::NotSaved;
    {
        GenericVarScopeExit scope{ [&]
                                   {
                                       for (auto* live : { owned(buyerIdentity, buyerId), owned(sellerIdentity, sellerId) })
                                       {
                                           if (live)
                                           {
                                               live->bazaarPurchaseSaving = false;
                                           }
                                       }
                                   } };
        outcome = SaveBazaarPurchase(transaction);
    }
    auto* buyer  = owned(buyerIdentity, buyerId);
    auto* seller = owned(sellerIdentity, sellerId);
    if (outcome == InventorySaveResult::Unknown)
    {
        // A lost save reply is not a rollback. TickInventoryReload applies the
        // saved rows and republishes them; a participant who left reads them at login.
        result.error = "purchase_unknown";
        if (buyer)
        {
            RequireInventoryReload(*buyer, transaction.buyerAfter);
            buyer->bazaarListingResync = true;
        }
        if (seller)
        {
            RequireInventoryReload(*seller, transaction.sellerAfter);
            seller->bazaarListingResync = true;
        }
        return result;
    }
    if (outcome != InventorySaveResult::Saved)
    {
        result.error = "purchase_not_saved";
        return result;
    }
    const auto apply = [](CharacterCore& live, const CharacterCore& saved)
    {
        for (auto& package : live.itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal || package.packageId == kCharacterItemPackageBazaar || package.packageId == kCharacterItemPackageCurrencyCrystals)
            {
                const auto source = std::find_if(saved.itemPackages.begin(), saved.itemPackages.end(), [&](const auto& row)
                                                 {
                                                     return row.packageId == package.packageId;
                                                 });
                if (source != saved.itemPackages.end())
                {
                    package = *source;
                }
            }
        }
        live.nextGeneratedServerItemIdFloor = std::max(live.nextGeneratedServerItemIdFloor, saved.nextGeneratedServerItemIdFloor);
        RefreshEquipmentItemReferences(live);
    };
    // A side whose packages cannot be built keeps its old inventory and
    // republishes from the rows at reload.
    const auto publish = [&](MapSession* live, const CharacterCore& after)
    {
        if (!live)
        {
            return;
        }
        std::vector<protocol::SubPacket> sends;
        if (!BuildBazaarInventoryPublication(live->ActorId(), after, *live->character, sends))
        {
            RequireInventoryReload(*live, after);
            live->bazaarListingResync = true;
            return;
        }
        const auto signWasOn = BazaarSignFlags(*live->character);
        apply(*live->character, after);
        runtime_.AppendPendingSessionSends(live->sessionId, std::move(sends));
        PublishBazaarSign(*live, signWasOn);
    };
    publish(buyer, transaction.buyerAfter);
    publish(seller, transaction.sellerAfter);
    result.applied = true;
    result.error.clear();
    return result;
}

} // namespace bahamut::map
