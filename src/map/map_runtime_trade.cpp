#include "map_runtime.h"

#include "actor/static_actors.h"
#include "actor/system_actor_spawn.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "data/enums/command.h"
#include "db/database.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0130_run_event_function.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x0147_inventory_set_end.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/support/lua_params.h"
#include "utils/charutils.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace bahamut::map
{

using protocol::game::support::AppendLuaActor;
using protocol::game::support::AppendLuaEnd;
using protocol::game::support::AppendLuaString;
using runtime_detail::AppendRuntimePacket;
using runtime_detail::AppendTradeFailureCleanup;
using runtime_detail::AppendTradeOfferAddOperations;
using runtime_detail::AppendTradeOfferingCache;
using runtime_detail::AppendTradeOfferingCacheToBothSides;
using runtime_detail::AppendTradeOfferRemovalOperations;
using runtime_detail::AppendTradeText;
using runtime_detail::kMaxTradeDistanceYalms;
using runtime_detail::kTradeCanceledByPlayerTextId;
using runtime_detail::kTradeCanceledTextId;
using runtime_detail::kTradeCannotReceiveTextId;
using runtime_detail::kTradeCompleteTextId;
using runtime_detail::kTradeDamagedItemTextId;
using runtime_detail::kTradeTargetTooFarTextId;
using runtime_detail::ToEventRuntimeError;
using runtime_detail::TradeCurrencyAdditionsFit;

namespace runtime_detail
{

[[nodiscard]] bool AppendRuntimePacket(
    EventRuntimeResult&                result,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return false;
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] std::vector<protocol::map::LinkedItemPacketData> BuildTradeLinkedItems(
    const MapTradeOfferingPackageState& offeringPackage)
{
    std::vector<protocol::map::LinkedItemPacketData> items;
    for (std::size_t index = 0; index < offeringPackage.slots.size(); ++index)
    {
        const std::optional<MapTradeOfferingSlot>& slot = offeringPackage.slots[index];
        if (!slot.has_value())
        {
            continue;
        }

        protocol::map::LinkedItemPacketData item;
        item.linkedSlot      = static_cast<std::uint16_t>(index);
        item.sourceSlot      = slot->sourceSlot;
        item.sourcePackageId = slot->sourcePackageId;
        items.push_back(item);
    }

    return items;
}

[[nodiscard]] protocol::map::InventoryItemPacketData BuildTradeInventoryItem(
    const MapTradeOfferingSlot& slot,
    std::uint16_t               tradeSlot)
{
    protocol::map::InventoryItemPacketData item =
        BuildInventoryItemPacketData(slot.item, tradeSlot);
    item.dealingValue     = 0;
    item.dealingMode      = 0;
    item.dealingAttached1 = 0;
    item.dealingAttached2 = 0;
    item.dealingAttached3 = slot.tradeQuantity;
    item.tags.fill(0);
    item.tagValues.fill(0);
    return item;
}

[[nodiscard]] std::vector<protocol::map::InventoryItemPacketData> BuildTradeInventoryItems(
    const MapTradeOfferingPackageState& offeringPackage)
{
    std::vector<protocol::map::InventoryItemPacketData> items;
    for (std::size_t index = 0; index < offeringPackage.slots.size(); ++index)
    {
        const std::optional<MapTradeOfferingSlot>& slot = offeringPackage.slots[index];
        if (!slot.has_value())
        {
            continue;
        }

        items.push_back(BuildTradeInventoryItem(*slot, static_cast<std::uint16_t>(index)));
    }

    return items;
}

[[nodiscard]] bool AppendTradeLinkedListPackets(
    EventRuntimeResult&                                  result,
    std::uint32_t                                        ownerActorId,
    std::span<const protocol::map::LinkedItemPacketData> items)
{
    if (items.empty())
    {
        return true;
    }

    if (items.size() == 1)
    {
        return AppendRuntimePacket(
            result,
            protocol::map::BuildLinkedItemListX01Packet(ownerActorId, items.front()));
    }

    return AppendRuntimePacket(
        result,
        protocol::map::BuildLinkedItemListX08Packet(ownerActorId, items));
}

[[nodiscard]] bool AppendTradeInventoryListPackets(
    EventRuntimeResult&                                     result,
    std::uint32_t                                           ownerActorId,
    std::span<const protocol::map::InventoryItemPacketData> items)
{
    if (items.empty())
    {
        return true;
    }

    if (items.size() == 1)
    {
        return AppendRuntimePacket(
            result,
            protocol::map::BuildInventoryListX01Packet(ownerActorId, items.front()));
    }

    return AppendRuntimePacket(
        result,
        protocol::map::BuildInventoryListX08Packet(ownerActorId, items));
}

[[nodiscard]] bool AppendTradeOfferingCache(
    EventRuntimeResult&                 result,
    std::uint32_t                       ownerActorId,
    const MapTradeOfferingPackageState& offeringPackage,
    bool                                asLinkedPackage)
{
    if (!AppendRuntimePacket(
            result,
            protocol::map::BuildInventoryBeginChangePacket(ownerActorId, true)))
    {
        return false;
    }

    if (!AppendRuntimePacket(
            result,
            protocol::map::BuildInventorySetBeginPacket(
                ownerActorId,
                offeringPackage.capacity,
                offeringPackage.packageId)))
    {
        return false;
    }

    if (asLinkedPackage)
    {
        const std::vector<protocol::map::LinkedItemPacketData> items =
            BuildTradeLinkedItems(offeringPackage);
        if (!AppendTradeLinkedListPackets(
                result,
                ownerActorId,
                std::span<const protocol::map::LinkedItemPacketData>(
                    items.data(),
                    items.size())))
        {
            return false;
        }
    }
    else
    {
        const std::vector<protocol::map::InventoryItemPacketData> items =
            BuildTradeInventoryItems(offeringPackage);
        if (!AppendTradeInventoryListPackets(
                result,
                ownerActorId,
                std::span<const protocol::map::InventoryItemPacketData>(
                    items.data(),
                    items.size())))
        {
            return false;
        }
    }

    if (!AppendRuntimePacket(
            result,
            protocol::map::BuildInventorySetEndPacket(ownerActorId)))
    {
        return false;
    }

    return AppendRuntimePacket(
        result,
        protocol::map::BuildInventoryEndChangePacket(ownerActorId));
}

static void SetTradeSourceQuantities(CharacterCore& owner, const MapTradeOfferingPackageState& offering)
{
    for (auto& package : owner.itemPackages)
    {
        package.tradeQuantities.clear();
    }
    for (const auto& slot : offering.slots)
    {
        if (slot)
        {
            if (auto* package = FindCharacterItemPackage(owner, slot->sourcePackageId))
            {
                package->tradeQuantities.push_back({ slot->sourceSlot, slot->item.serverItemId, slot->tradeQuantity });
            }
        }
    }
}

[[nodiscard]] static bool AppendTradeSourceRows(
    EventRuntimeResult&                 result,
    const CharacterCore&                owner,
    const MapTradeOfferingPackageState& previous,
    const MapTradeOfferingPackageState& current)
{
    bool sent = false;
    for (const auto& package : owner.itemPackages)
    {
        std::vector<std::uint16_t> slots;
        for (const auto* offering : { &previous, &current })
        {
            for (const auto& slot : offering->slots)
            {
                if (slot && slot->sourcePackageId == package.packageId && slot->sourceSlot < package.items.size() &&
                    package.items[slot->sourceSlot].serverItemId == slot->item.serverItemId)
                {
                    slots.push_back(slot->sourceSlot);
                }
            }
        }
        if (slots.empty())
        {
            continue;
        }

        std::sort(slots.begin(), slots.end());
        slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
        std::vector<protocol::map::InventoryItemPacketData> rows;
        rows.reserve(slots.size());
        for (const auto slot : slots)
        {
            rows.push_back(BuildInventoryItemPacketData(package, slot));
        }

        if (!sent && !AppendRuntimePacket(result, protocol::map::BuildInventoryBeginChangePacket(owner.id)))
        {
            return false;
        }
        const auto capacity = GetCharacterItemPackageRules(package.packageId).capacity;
        if (!AppendRuntimePacket(result, protocol::map::BuildInventorySetBeginPacket(owner.id, capacity, package.packageId)) ||
            !AppendTradeInventoryListPackets(result, owner.id, rows) ||
            !AppendRuntimePacket(result, protocol::map::BuildInventorySetEndPacket(owner.id)))
        {
            return false;
        }
        sent = true;
    }
    return !sent || AppendRuntimePacket(result, protocol::map::BuildInventoryEndChangePacket(owner.id));
}

[[nodiscard]] static bool AppendOwnTradeOfferingCache(
    EventRuntimeResult&                 result,
    MapSession&                         owner,
    const MapTradeOfferingPackageState& previous,
    const MapTradeOfferingPackageState& current)
{
    // The trade link reads quantity from the resolved source item.
    // xivl-decomp:docs/net/player-trade-item-publication.md#offered-quantity
    if (owner.character)
    {
        SetTradeSourceQuantities(*owner.character, current);
        if (AirshipInventoryReady(owner) && !AppendTradeSourceRows(result, *owner.character, previous, current))
        {
            return false;
        }
    }
    return AppendTradeOfferingCache(result, owner.character ? owner.character->id : owner.sessionId, current, true);
}

[[nodiscard]] bool AppendTradeOfferingCacheToBothSides(
    EventRuntimeResult&                 result,
    MapSessionContainer&                sessions,
    const MapTradeTransactionState&     trade,
    MapSession&                         owner,
    const MapTradeOfferingPackageState& previous,
    EventRuntimeResult&                 otherResult)
{
    if (!AppendOwnTradeOfferingCache(result, owner, previous, trade.offeringPackage))
    {
        return false;
    }

    MapSession* otherSession = sessions.GetSession(trade.otherTraderActorId);
    if (otherSession != nullptr && otherSession->character.has_value())
    {
        if (!AppendTradeOfferingCache(
                otherResult,
                owner.ActorId(),
                trade.offeringPackage,
                false))
        {
            result.error = otherResult.error;
            return false;
        }
    }

    return true;
}

[[nodiscard]] bool AppendTradeText(EventRuntimeResult& result, std::uint16_t textId)
{
    return AppendRuntimePacket(
        result,
        protocol::map::BuildGameMessageWithoutActorPacket(
            kWorldMasterActorId,
            kWorldMasterActorId,
            textId,
            protocol::map::kMessageTypeSystem));
}

[[nodiscard]] bool AppendTradeFailureCleanup(
    EventRuntimeResult& result,
    MapSession&         session,
    std::uint16_t       textId)
{
    if (!AppendOwnTradeOfferingCache(result, session, session.activeTradeTransaction->offeringPackage, {}))
    {
        return false;
    }

    if (session.currentEventOwner != 0 && !session.currentEventName.empty())
    {
        std::optional<protocol::SubPacket> closeTray =
            protocol::map::BuildRunEventFunctionPacket(
                session.sessionId,
                session.currentEventOwner,
                session.currentEventName,
                session.currentEventType,
                "processTradeCommandCloseTray");
        if (!closeTray.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return false;
        }
        closeTray->header.targetId = session.sessionId;
        result.clientSends.push_back(std::move(*closeTray));
    }

    return textId == 0 || session.activeTradeTransaction->cancelTextSent || AppendTradeText(result, textId);
}

[[nodiscard]] bool AppendTradeOfferRemovalOperations(
    CharacterCore&                   character,
    const MapTradeTransactionState&  trade,
    std::vector<InventoryOperation>& operations,
    EventRuntimeResult&              result)
{
    for (const std::optional<MapTradeOfferingSlot>& offering : trade.offeringPackage.slots)
    {
        if (!offering.has_value())
        {
            continue;
        }

        if ((offering->sourcePackageId != kCharacterItemPackageNormal &&
             offering->sourcePackageId != kCharacterItemPackageCurrencyCrystals) ||
            offering->tradeQuantity == 0)
        {
            result.error = EventRuntimeError::InvalidArgument;
            return false;
        }

        CharacterItemPackage* itemPackage =
            FindCharacterItemPackage(character, offering->sourcePackageId);
        if (itemPackage == nullptr)
        {
            result.error = EventRuntimeError::MissingItemPackage;
            return false;
        }
        if (offering->sourceSlot >= itemPackage->items.size())
        {
            result.error = EventRuntimeError::MissingTradeItem;
            return false;
        }

        const CharacterInventoryItem& currentItem = itemPackage->items[offering->sourceSlot];
        if (currentItem.serverItemId != offering->item.serverItemId ||
            currentItem.itemId != offering->item.itemId ||
            currentItem.quality != offering->item.quality ||
            offering->tradeQuantity > currentItem.quantity || currentItem.dealing.has_value())
        {
            result.error = EventRuntimeError::MissingTradeItem;
            return false;
        }

        const bool equipped = std::any_of(
            character.activeEquipment.entries.begin(),
            character.activeEquipment.entries.end(),
            [&currentItem](const CharacterEquipmentEntry& entry)
            {
                return entry.serverItemId == currentItem.serverItemId;
            });
        if (equipped)
        {
            result.error = EventRuntimeError::InvalidArgument;
            return false;
        }

        const auto existing = std::find_if(
            operations.begin(),
            operations.end(),
            [offering](const InventoryOperation& operation)
            {
                return operation.packageId == offering->sourcePackageId &&
                       operation.slot == offering->sourceSlot;
            });
        if (existing == operations.end())
        {
            InventoryOperation operation;
            operation.kind      = InventoryOperationKind::RemoveItemAtSlot;
            operation.packageId = offering->sourcePackageId;
            operation.slot      = offering->sourceSlot;
            operation.quantity  = offering->tradeQuantity;
            operations.push_back(operation);
        }
        else
        {
            result.error = EventRuntimeError::InvalidArgument;
            return false;
        }
    }

    std::sort(
        operations.begin(),
        operations.end(),
        [](const InventoryOperation& left, const InventoryOperation& right)
        {
            if (left.packageId != right.packageId)
            {
                return left.packageId < right.packageId;
            }
            return left.slot > right.slot;
        });
    return true;
}

void AppendTradeOfferAddOperations(
    const CharacterCore&             giver,
    const MapTradeTransactionState&  trade,
    std::vector<InventoryOperation>& additions)
{
    for (const std::optional<MapTradeOfferingSlot>& offering : trade.offeringPackage.slots)
    {
        if (!offering.has_value())
        {
            continue;
        }

        // The offer is a snapshot. The giver's live modifiers can change while the
        // trade is open, and removal already matched the item by identity.
        std::optional<CharacterItemModifiers> modifiers = offering->item.modifiers;
        const CharacterItemPackage*           itemPackage =
            FindCharacterItemPackage(giver, offering->sourcePackageId);
        if (itemPackage != nullptr && offering->sourceSlot < itemPackage->items.size())
        {
            modifiers = itemPackage->items[offering->sourceSlot].modifiers;
        }
        // A traded item reaches the recipient with no spiritbond.
        if (modifiers.has_value())
        {
            modifiers->spiritbind = 0;
        }

        InventoryOperation operation;
        operation.kind      = InventoryOperationKind::AddItem;
        operation.packageId = offering->sourcePackageId;
        operation.itemId    = offering->item.itemId;
        operation.quantity  = offering->tradeQuantity;
        operation.quality   = offering->item.quality;
        operation.modifiers = modifiers;
        if (offering->sourcePackageId == kCharacterItemPackageNormal &&
            offering->tradeQuantity == offering->item.quantity)
        {
            CharacterInventoryItem movedItem = offering->item;
            movedItem.quantity               = offering->tradeQuantity;
            movedItem.modifiers              = modifiers;
            operation.exactItem              = std::move(movedItem);
        }
        additions.push_back(operation);
    }
}

[[nodiscard]] bool TradeCurrencyAdditionsFit(
    const CharacterCore&                character,
    const MapTradeTransactionState&     trade,
    std::span<const InventoryOperation> additions)
{
    using CurrencyKey = std::pair<std::uint32_t, std::uint16_t>;
    std::map<CurrencyKey, std::uint64_t> quantities;
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId != kCharacterItemPackageCurrencyCrystals)
        {
            continue;
        }
        for (const CharacterInventoryItem& item : itemPackage.items)
        {
            quantities[{ item.itemId, item.quality }] += item.quantity;
        }
        break;
    }

    for (const std::optional<MapTradeOfferingSlot>& offering : trade.offeringPackage.slots)
    {
        if (!offering.has_value() ||
            offering->sourcePackageId != kCharacterItemPackageCurrencyCrystals)
        {
            continue;
        }

        std::uint64_t& quantity = quantities[{ offering->item.itemId, offering->item.quality }];
        assert(quantity >= offering->tradeQuantity);
        quantity -= offering->tradeQuantity;
    }

    for (const InventoryOperation& addition : additions)
    {
        if (addition.packageId != kCharacterItemPackageCurrencyCrystals)
        {
            continue;
        }

        const std::uint64_t maxQuantity = addition.maxStack == 0
                                              ? std::numeric_limits<std::uint32_t>::max()
                                              : addition.maxStack;
        std::uint64_t&      quantity    = quantities[{ addition.itemId, addition.quality }];
        if (addition.quantity > maxQuantity || quantity > maxQuantity - addition.quantity)
        {
            return false;
        }
        quantity += addition.quantity;
    }
    return true;
}

} // namespace runtime_detail

namespace
{

// A moved item whose bond was reset also rewrites its shared modifier row in the
// trade's transaction.
void AppendTradeBondResets(
    const CharacterCore&     giver,
    std::vector<ItemChange>& recipientChanges)
{
    const std::size_t attachCount = recipientChanges.size();
    for (std::size_t index = 0; index < attachCount; ++index)
    {
        const ItemChange attach = recipientChanges[index];
        if (attach.kind != ItemChangeKind::AttachItem || !attach.item.modifiers.has_value())
        {
            continue;
        }
        bool bonded = false;
        for (const CharacterItemPackage& itemPackage : giver.itemPackages)
        {
            for (const CharacterInventoryItem& item : itemPackage.items)
            {
                bonded = bonded || (item.serverItemId == attach.item.serverItemId &&
                                    item.modifiers.has_value() && item.modifiers->spiritbind != 0);
            }
        }
        if (!bonded)
        {
            continue;
        }

        recipientChanges.push_back(MakeAttachedBondReset(attach));
    }
}

} // namespace

EventRuntimeResult MapRuntimeInventory::StartTradeTransaction(
    std::uint64_t relationGroupId,
    std::uint32_t hostActorId,
    std::uint32_t otherActorId)
{
    EventRuntimeResult result;
    if (hostActorId == otherActorId)
    {
        result.error = EventRuntimeError::SelfTrade;
        return result;
    }

    if (relationGroupId == 0)
    {
        result.error = EventRuntimeError::StaleTradeRelation;
        return result;
    }

    MapSession* hostSession = runtime_.sessions_.GetSession(hostActorId);
    if (hostSession == nullptr)
    {
        result.error = EventRuntimeError::MissingSession;
        return result;
    }

    MapSession* otherSession = runtime_.sessions_.GetSession(otherActorId);
    if (otherSession == nullptr)
    {
        result.error = EventRuntimeError::MissingTradePartner;
        return result;
    }

    if (!hostSession->character.has_value() || !otherSession->character.has_value())
    {
        result.error = EventRuntimeError::MissingCharacter;
        return result;
    }

    if (!AirshipInventoryReady(*hostSession) || !AirshipInventoryReady(*otherSession))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }
    if (hostSession->activeTradeTransaction.has_value() || otherSession->activeTradeTransaction.has_value())
    {
        result.error = EventRuntimeError::DuplicateTradeTransaction;
        return result;
    }

    MapTradeTransactionState hostTrade;
    hostTrade.relationGroupId    = relationGroupId;
    hostTrade.hostActorId        = hostActorId;
    hostTrade.otherActorId       = otherActorId;
    hostTrade.otherTraderActorId = otherActorId;

    MapTradeTransactionState otherTrade;
    otherTrade.relationGroupId    = relationGroupId;
    otherTrade.hostActorId        = hostActorId;
    otherTrade.otherActorId       = otherActorId;
    otherTrade.otherTraderActorId = hostActorId;

    hostSession->activeTradeTransaction  = hostTrade;
    otherSession->activeTradeTransaction = otherTrade;
    return result;
}

EventRuntimeResult MapRuntimeInventory::AcceptTrade(std::uint32_t sessionId, bool accepted)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::MissingSession;
        return result;
    }

    if (!session->activeTradeTransaction.has_value())
    {
        return result;
    }

    session->activeTradeTransaction->isAccepted = accepted;
    MapSession* otherSession =
        runtime_.sessions_.GetSession(session->activeTradeTransaction->otherTraderActorId);
    if (otherSession != nullptr && otherSession->activeTradeTransaction.has_value() &&
        otherSession->activeTradeTransaction->relationGroupId == session->activeTradeTransaction->relationGroupId &&
        otherSession->activeTradeTransaction->otherTraderActorId == session->ActorId())
    {
        otherSession->activeTradeTransaction->otherTraderAccepted = accepted;
    }

    return result;
}

EventRuntimeError CheckTradeItem(
    const MapSession&                                                   session,
    std::uint16_t                                                       tradeSlot,
    std::uint16_t                                                       sourcePackageId,
    std::uint16_t                                                       sourceSlot,
    std::uint32_t                                                       tradeQuantity,
    const std::function<std::optional<MapLuaItemEntry>(std::uint32_t)>& findItem)
{
    if (!AirshipInventoryReady(session))
    {
        return EventRuntimeError::CharacterRepositoryFailed;
    }
    if (!session.activeTradeTransaction.has_value())
    {
        return EventRuntimeError::MissingTradeTransaction;
    }
    if (!session.character.has_value())
    {
        return EventRuntimeError::MissingCharacter;
    }
    if (tradeSlot >= kTradeOfferingPackageCapacity)
    {
        return EventRuntimeError::InvalidTradeSlot;
    }
    if (sourcePackageId != kCharacterItemPackageNormal &&
        sourcePackageId != kCharacterItemPackageCurrencyCrystals)
    {
        return EventRuntimeError::InvalidArgument;
    }

    const CharacterItemPackage* itemPackage = FindCharacterItemPackage(*session.character, sourcePackageId);
    if (itemPackage == nullptr)
    {
        return EventRuntimeError::MissingItemPackage;
    }
    if (sourceSlot >= itemPackage->items.size())
    {
        return EventRuntimeError::MissingTradeItem;
    }

    const CharacterInventoryItem& sourceItem = itemPackage->items[sourceSlot];
    if (tradeQuantity == 0 || tradeQuantity > sourceItem.quantity || sourceItem.dealing.has_value() ||
        (session.synthesisTransaction && session.synthesisTransaction->transaction.ClaimsItem(sourceItem.serverItemId)))
    {
        return EventRuntimeError::InvalidArgument;
    }

    const auto& equipment = session.character->activeEquipment.entries;
    const bool  equipped  = std::any_of(
        equipment.begin(),
        equipment.end(),
        [&sourceItem](const CharacterEquipmentEntry& entry)
        {
            return entry.serverItemId == sourceItem.serverItemId;
        });
    const std::optional<MapLuaItemEntry> catalog = findItem(sourceItem.itemId);
    if (equipped || (catalog.has_value() && catalog->isExclusive))
    {
        return EventRuntimeError::InvalidArgument;
    }

    const auto& offered = session.activeTradeTransaction->offeringPackage.slots;
    for (std::uint16_t slot = 0; slot < kTradeOfferingPackageCapacity; ++slot)
    {
        if (slot != tradeSlot && offered[slot].has_value() &&
            offered[slot]->sourcePackageId == sourcePackageId && offered[slot]->sourceSlot == sourceSlot)
        {
            return EventRuntimeError::InvalidArgument;
        }
    }
    if (catalog.has_value() && IsDamagedGear(sourceItem, catalog->durability))
    {
        return EventRuntimeError::DamagedItem;
    }
    return EventRuntimeError::None;
}

EventRuntimeResult MapRuntimeInventory::AddTradeItem(
    std::uint32_t sessionId,
    std::uint16_t tradeSlot,
    std::uint16_t sourcePackageId,
    std::uint16_t sourceSlot,
    std::uint32_t tradeQuantity)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::MissingSession;
        return result;
    }

    const EventRuntimeError refusal = CheckTradeItem(
        *session,
        tradeSlot,
        sourcePackageId,
        sourceSlot,
        tradeQuantity,
        [this](std::uint32_t itemId)
        {
            return runtime_.luaRuntime_ != nullptr ? runtime_.luaRuntime_->FindItemData(itemId) : std::nullopt;
        });
    if (refusal == EventRuntimeError::MissingTradeTransaction)
    {
        return result;
    }
    if (refusal == EventRuntimeError::DamagedItem)
    {
        // Only the offerer is told. That the server sends this row is INFERRED.
        static_cast<void>(AppendTradeText(result, kTradeDamagedItemTextId));
        return result;
    }
    if (refusal != EventRuntimeError::None)
    {
        result.error = refusal;
        if (refusal == EventRuntimeError::CharacterRepositoryFailed)
        {
            result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        }
        return result;
    }

    const auto           previousOffering = session->activeTradeTransaction->offeringPackage;
    MapTradeOfferingSlot offeringSlot;
    offeringSlot.sourcePackageId                                      = sourcePackageId;
    offeringSlot.sourceSlot                                           = sourceSlot;
    offeringSlot.tradeQuantity                                        = tradeQuantity;
    offeringSlot.item                                                 = FindCharacterItemPackage(*session->character, sourcePackageId)->items[sourceSlot];
    session->activeTradeTransaction->offeringPackage.slots[tradeSlot] = offeringSlot;
    session->activeTradeTransaction->isAccepted                       = false;
    session->activeTradeTransaction->otherTraderAccepted              = false;
    MapSession* otherSession                                          = runtime_.sessions_.GetSession(session->activeTradeTransaction->otherTraderActorId);
    if (otherSession != nullptr && otherSession->activeTradeTransaction.has_value())
    {
        otherSession->activeTradeTransaction->isAccepted          = false;
        otherSession->activeTradeTransaction->otherTraderAccepted = false;
    }

    EventRuntimeResult otherResult;
    if (!AppendTradeOfferingCacheToBothSides(
            result,
            runtime_.sessions_,
            *session->activeTradeTransaction,
            *session,
            previousOffering,
            otherResult))
    {
        return result;
    }
    if (otherSession != nullptr)
    {
        runtime_.AppendPendingSessionSends(otherSession->sessionId, std::move(otherResult.clientSends));
    }

    return result;
}

EventRuntimeResult MapRuntimeInventory::RemoveTradeItem(
    std::uint32_t sessionId,
    std::uint16_t tradeSlot)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::MissingSession;
        return result;
    }

    if (!session->activeTradeTransaction.has_value())
    {
        return result;
    }

    if (!session->character.has_value())
    {
        result.error = EventRuntimeError::MissingCharacter;
        return result;
    }

    if (tradeSlot >= kTradeOfferingPackageCapacity)
    {
        result.error = EventRuntimeError::InvalidTradeSlot;
        return result;
    }

    const auto previousOffering = session->activeTradeTransaction->offeringPackage;
    session->activeTradeTransaction->offeringPackage.slots[tradeSlot].reset();
    session->activeTradeTransaction->isAccepted          = false;
    session->activeTradeTransaction->otherTraderAccepted = false;
    MapSession* otherSession                             = runtime_.sessions_.GetSession(session->activeTradeTransaction->otherTraderActorId);
    if (otherSession != nullptr && otherSession->activeTradeTransaction.has_value())
    {
        otherSession->activeTradeTransaction->isAccepted          = false;
        otherSession->activeTradeTransaction->otherTraderAccepted = false;
    }

    EventRuntimeResult otherResult;
    if (!AppendTradeOfferingCacheToBothSides(
            result,
            runtime_.sessions_,
            *session->activeTradeTransaction,
            *session,
            previousOffering,
            otherResult))
    {
        return result;
    }
    if (otherSession != nullptr)
    {
        runtime_.AppendPendingSessionSends(otherSession->sessionId, std::move(otherResult.clientSends));
    }

    return result;
}

EventRuntimeResult MapRuntimeInventory::ClearTradeItems(std::uint32_t sessionId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::MissingSession;
        return result;
    }

    if (!session->activeTradeTransaction.has_value())
    {
        return result;
    }

    if (!session->character.has_value())
    {
        result.error = EventRuntimeError::MissingCharacter;
        return result;
    }

    const auto previousOffering = session->activeTradeTransaction->offeringPackage;
    for (std::optional<MapTradeOfferingSlot>& slot :
         session->activeTradeTransaction->offeringPackage.slots)
    {
        slot.reset();
    }
    session->activeTradeTransaction->isAccepted          = false;
    session->activeTradeTransaction->otherTraderAccepted = false;
    MapSession* otherSession                             = runtime_.sessions_.GetSession(session->activeTradeTransaction->otherTraderActorId);
    if (otherSession != nullptr && otherSession->activeTradeTransaction.has_value())
    {
        otherSession->activeTradeTransaction->isAccepted          = false;
        otherSession->activeTradeTransaction->otherTraderAccepted = false;
    }

    EventRuntimeResult otherResult;
    if (!AppendTradeOfferingCacheToBothSides(
            result,
            runtime_.sessions_,
            *session->activeTradeTransaction,
            *session,
            previousOffering,
            otherResult))
    {
        return result;
    }
    if (otherSession != nullptr)
    {
        runtime_.AppendPendingSessionSends(otherSession->sessionId, std::move(otherResult.clientSends));
    }

    return result;
}

void MapRuntimeInventory::AppendTradeCancelTexts(
    std::vector<protocol::SubPacket>& callerSends,
    MapSession&                       session,
    std::uint16_t                     callerTextId)
{
    if (!session.activeTradeTransaction || session.activeTradeTransaction->cancelTextSent)
    {
        return;
    }
    MapTradeTransactionState& trade = *session.activeTradeTransaction;
    trade.cancelTextSent            = true;

    EventRuntimeResult own;
    static_cast<void>(AppendTradeText(own, callerTextId));
    std::move(own.clientSends.begin(), own.clientSends.end(), std::back_inserter(callerSends));

    MapSession* peer = runtime_.sessions_.GetSession(trade.otherTraderActorId);
    if (peer == nullptr || !peer->activeTradeTransaction ||
        peer->activeTradeTransaction->relationGroupId != trade.relationGroupId ||
        peer->activeTradeTransaction->otherTraderActorId != session.ActorId())
    {
        return;
    }
    peer->activeTradeTransaction->cancelTextSent = true;
    EventRuntimeResult other;
    static_cast<void>(AppendTradeText(other, kTradeCanceledTextId));
    runtime_.AppendPendingSessionSends(peer->sessionId, std::move(other.clientSends));
}

EventRuntimeResult MapRuntimeInventory::CloseTradeTransaction(std::uint32_t sessionId)
{
    return CloseTrade(sessionId, kTradeCanceledByPlayerTextId);
}

EventRuntimeResult MapRuntimeInventory::CloseTrade(std::uint32_t sessionId, std::uint16_t cancelTextId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::MissingSession;
        return result;
    }

    if (!session->activeTradeTransaction.has_value())
    {
        return result;
    }

    MapSession* tradePartner = runtime_.sessions_.GetSession(session->activeTradeTransaction->otherTraderActorId);
    if (!AirshipInventoryReady(*session) || (tradePartner && !AirshipInventoryReady(*tradePartner)))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        const auto relation             = session->activeTradeTransaction->relationGroupId;
        static_cast<void>(AppendTradeFailureCleanup(result, *session, kTradeCanceledTextId));
        session->activeTradeTransaction.reset();
        if (tradePartner && tradePartner->activeTradeTransaction &&
            tradePartner->activeTradeTransaction->relationGroupId == relation &&
            tradePartner->activeTradeTransaction->otherTraderActorId == session->ActorId())
        {
            EventRuntimeResult peerCleanup;
            static_cast<void>(AppendTradeFailureCleanup(peerCleanup, *tradePartner, kTradeCanceledTextId));
            runtime_.AppendPendingSessionSends(tradePartner->sessionId, std::move(peerCleanup.clientSends));
            tradePartner->activeTradeTransaction.reset();
        }
        return result;
    }
    const MapTradeTransactionState trade                = *session->activeTradeTransaction;
    MapSession*                    otherSession         = runtime_.sessions_.GetSession(trade.otherTraderActorId);
    const bool                     otherRelationMatches = otherSession != nullptr &&
                                                          otherSession->activeTradeTransaction.has_value() &&
                                                          otherSession->activeTradeTransaction->relationGroupId == trade.relationGroupId &&
                                                          otherSession->activeTradeTransaction->otherTraderActorId == session->ActorId();

    // The trader who cannot receive reads why. The partner reads only that the
    // trade was canceled. Text 0 closes the trays without a row.
    const auto failCompletion = [&](bool ownCannotReceive = false, bool otherCannotReceive = false, std::uint16_t otherwise = kTradeCanceledTextId) -> EventRuntimeResult
    {
        const EventRuntimeError        failureError                    = result.error;
        const CharacterRepositoryError failureCharacterRepositoryError = result.characterRepositoryError;

        static_cast<void>(AppendTradeFailureCleanup(result, *session, ownCannotReceive ? kTradeCannotReceiveTextId : otherwise));
        if (otherRelationMatches)
        {
            EventRuntimeResult otherCleanup;
            static_cast<void>(AppendTradeFailureCleanup(otherCleanup, *otherSession, otherCannotReceive ? kTradeCannotReceiveTextId : otherwise));
            runtime_.AppendPendingSessionSends(
                otherSession->sessionId,
                std::move(otherCleanup.clientSends));
        }

        session->activeTradeTransaction.reset();
        if (otherRelationMatches)
        {
            otherSession->activeTradeTransaction.reset();
        }

        result.error                    = failureError;
        result.characterRepositoryError = failureCharacterRepositoryError;
        return result;
    };

    const auto finishWithoutCompletion = [&]() -> EventRuntimeResult
    {
        if (!session->character.has_value())
        {
            result.error = EventRuntimeError::MissingCharacter;
            return failCompletion();
        }

        if (!runtime_detail::AppendOwnTradeOfferingCache(result, *session, trade.offeringPackage, {}))
        {
            return result;
        }

        // The second trader to close finds the partner gone and was already told.
        if (trade.otherTraderIsTrading)
        {
            AppendTradeCancelTexts(result.clientSends, *session, cancelTextId);
        }
        session->activeTradeTransaction.reset();
        if (otherRelationMatches)
        {
            otherSession->activeTradeTransaction->isAccepted           = false;
            otherSession->activeTradeTransaction->otherTraderIsTrading = false;
            otherSession->activeTradeTransaction->otherTraderAccepted  = false;
        }
        return result;
    };

    if (trade.cancelTextSent || !trade.isAccepted || !trade.otherTraderAccepted || !trade.otherTraderIsTrading ||
        otherSession == nullptr || !otherSession->activeTradeTransaction.has_value() ||
        !otherSession->activeTradeTransaction->otherTraderIsTrading)
    {
        return finishWithoutCompletion();
    }

    if (!session->character.has_value() || !otherSession->character.has_value())
    {
        result.error = EventRuntimeError::MissingCharacter;
        return failCompletion();
    }

    const MapTradeTransactionState otherTrade = *otherSession->activeTradeTransaction;
    if (otherTrade.relationGroupId != trade.relationGroupId ||
        otherTrade.otherTraderActorId != session->character->id ||
        !otherTrade.isAccepted || !otherTrade.otherTraderAccepted)
    {
        result.error = EventRuntimeError::StaleTradeRelation;
        return failCompletion();
    }

    const auto validateTradeCatalog = [this, &result](const MapTradeTransactionState& candidate, const CharacterCore& giver)
    {
        if (runtime_.luaRuntime_ == nullptr)
        {
            return true;
        }
        for (const std::optional<MapTradeOfferingSlot>& offering : candidate.offeringPackage.slots)
        {
            if (!offering.has_value())
            {
                continue;
            }
            const std::optional<MapLuaItemEntry> catalog =
                runtime_.luaRuntime_->FindItemData(offering->item.itemId);
            if (catalog.has_value() && catalog->isExclusive)
            {
                result.error = EventRuntimeError::InvalidArgument;
                return false;
            }
            // Condition is read from the live item, which can wear after the offer.
            const CharacterItemPackage* source = FindCharacterItemPackage(giver, offering->sourcePackageId);
            if (catalog.has_value() && source != nullptr && offering->sourceSlot < source->items.size() &&
                IsDamagedGear(source->items[offering->sourceSlot], catalog->durability))
            {
                result.error = EventRuntimeError::DamagedItem;
                return false;
            }
        }
        return true;
    };
    if (!validateTradeCatalog(trade, *session->character) || !validateTradeCatalog(otherTrade, *otherSession->character))
    {
        return failCompletion();
    }

    std::vector<InventoryOperation> ownRemovals;
    std::vector<InventoryOperation> otherRemovals;
    if (!AppendTradeOfferRemovalOperations(
            *session->character,
            trade,
            ownRemovals,
            result) ||
        !AppendTradeOfferRemovalOperations(
            *otherSession->character,
            otherTrade,
            otherRemovals,
            result))
    {
        return failCompletion();
    }

    std::vector<InventoryOperation> ownAdditions;
    std::vector<InventoryOperation> otherAdditions;
    AppendTradeOfferAddOperations(*otherSession->character, otherTrade, ownAdditions);
    AppendTradeOfferAddOperations(*session->character, trade, otherAdditions);

    const auto attachCatalogMetadata = [this](std::vector<InventoryOperation>& additions)
    {
        if (runtime_.luaRuntime_ == nullptr)
        {
            for (InventoryOperation& operation : additions)
            {
                operation.exactItem.reset();
            }
            return;
        }
        for (InventoryOperation& operation : additions)
        {
            const std::optional<MapLuaItemEntry> item =
                runtime_.luaRuntime_->FindItemData(operation.itemId);
            if (!item.has_value())
            {
                operation.exactItem.reset();
                continue;
            }
            operation.maxStack    = item->maxStack;
            operation.isRare      = item->isRare;
            operation.isExclusive = item->isExclusive;
            if (operation.maxStack != 1)
            {
                operation.exactItem.reset();
            }
        }
    };
    attachCatalogMetadata(ownAdditions);
    attachCatalogMetadata(otherAdditions);

    const bool ownCurrencyFits = TradeCurrencyAdditionsFit(
        *session->character,
        trade,
        std::span<const InventoryOperation>(ownAdditions.data(), ownAdditions.size()));
    const bool otherCurrencyFits = TradeCurrencyAdditionsFit(
        *otherSession->character,
        otherTrade,
        std::span<const InventoryOperation>(otherAdditions.data(), otherAdditions.size()));
    if (!ownCurrencyFits || !otherCurrencyFits)
    {
        result.error = EventRuntimeError::InventoryFull;
        return failCompletion(!ownCurrencyFits, !otherCurrencyFits);
    }
    const auto cannotReceive = [](InventoryOperationError error)
    {
        return error == InventoryOperationError::Full || error == InventoryOperationError::AlreadyHasUnique;
    };

    CharacterCore ownCharacter   = *session->character;
    CharacterCore otherCharacter = *otherSession->character;
    runtime_detail::SetTradeSourceQuantities(ownCharacter, {});
    runtime_detail::SetTradeSourceQuantities(otherCharacter, {});

    std::vector<InventoryOperation> ownChanges = ownRemovals;
    ownChanges.insert(ownChanges.end(), ownAdditions.begin(), ownAdditions.end());
    std::vector<InventoryOperation> otherChanges = otherRemovals;
    otherChanges.insert(otherChanges.end(), otherAdditions.begin(), otherAdditions.end());

    InventoryOperationResult ownTransaction =
        ApplyInventoryOperations(
            ownCharacter,
            ownCharacter.id,
            std::span<const InventoryOperation>(ownChanges.data(), ownChanges.size()));
    InventoryOperationResult otherTransaction =
        ApplyInventoryOperations(
            otherCharacter,
            otherCharacter.id,
            std::span<const InventoryOperation>(otherChanges.data(), otherChanges.size()));
    if (!ownTransaction.Succeeded() || !otherTransaction.Succeeded())
    {
        result.error = ToEventRuntimeError(ownTransaction.Succeeded() ? otherTransaction.error : ownTransaction.error);
        return failCompletion(cannotReceive(ownTransaction.error), cannotReceive(otherTransaction.error));
    }

    if ((session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(ownCharacter)) ||
        (otherSession->synthesisTransaction && !otherSession->synthesisTransaction->transaction.PreservesClaims(otherCharacter)))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return failCompletion();
    }
    AppendTradeBondResets(*otherSession->character, ownTransaction.stateChanges);
    AppendTradeBondResets(*session->character, otherTransaction.stateChanges);

    // Each trader sees the inventory moves, the completion text, then the empty
    // offer package.
    EventRuntimeResult ownPackets;
    ownPackets.clientSends = std::move(ownTransaction.clientSends);
    MapTradeOfferingPackageState emptyOffering;
    if (!AppendTradeText(ownPackets, kTradeCompleteTextId) ||
        !AppendTradeOfferingCache(
            ownPackets,
            ownCharacter.id,
            emptyOffering,
            true))
    {
        result.error = ownPackets.error;
        return failCompletion();
    }

    EventRuntimeResult otherPackets;
    otherPackets.clientSends = std::move(otherTransaction.clientSends);
    if (!AppendTradeText(otherPackets, kTradeCompleteTextId) ||
        !AppendTradeOfferingCache(
            otherPackets,
            otherCharacter.id,
            emptyOffering,
            true))
    {
        result.error = otherPackets.error;
        return failCompletion();
    }

    // Item ids are allocated per character, so each trader also reserves the
    // other's new split instance.
    const std::uint64_t reservedFloor             = std::max(ownCharacter.nextGeneratedServerItemIdFloor, otherCharacter.nextGeneratedServerItemIdFloor);
    ownCharacter.nextGeneratedServerItemIdFloor   = reservedFloor;
    otherCharacter.nextGeneratedServerItemIdFloor = reservedFloor;

    const CharacterTransactionResult saved = RunTwoCharacterTransaction(
        ownCharacter.id,
        otherCharacter.id,
        [&]()
        {
            return WriteItemTransferInCurrentTransaction(
                { ownCharacter.id, ownTransaction.stateChanges },
                { otherCharacter.id, otherTransaction.stateChanges });
        });
    if (saved.outcome != InventorySaveResult::Saved)
    {
        // A lost save reply is not a rollback. Neither copy is applied;
        // TickInventoryReload reloads both inventories from the saved rows,
        // and a split stack's new instance id stays reserved until then.
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            RequireInventoryReload(*session, ownCharacter);
            RequireInventoryReload(*otherSession, otherCharacter);
        }
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saved.save.error == CharacterRepositoryError::None
                                              ? CharacterRepositoryError::TransactionFailed
                                              : saved.save.error;
        return failCompletion(false, false, saved.outcome == InventorySaveResult::Unknown ? std::uint16_t{ 0 } : kTradeCanceledTextId);
    }

    *session->character      = std::move(ownCharacter);
    *otherSession->character = std::move(otherCharacter);
    result.clientSends       = std::move(ownPackets.clientSends);
    runtime_.AppendPendingSessionSends(
        otherSession->sessionId,
        std::move(otherPackets.clientSends));
    session->activeTradeTransaction.reset();
    otherSession->activeTradeTransaction.reset();
    return result;
}

EventRuntimeResult MapRuntimeInventory::CancelTradeTransaction(std::uint32_t sessionId)
{
    MapSession* session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        EventRuntimeResult result;
        result.error = EventRuntimeError::MissingSession;
        return result;
    }

    if (session->activeTradeTransaction.has_value())
    {
        session->activeTradeTransaction->isAccepted = false;
    }
    return CloseTrade(sessionId, kTradeCanceledTextId);
}

void MapRuntimeInventory::CancelSeparatedTrade(MapRuntimeResult& result, MapSession& session)
{
    if (result.scope.kind == bahamut::ipc::MessageScope::Invalid)
    {
        result.scope = session.ipcScope;
    }
    if (!session.activeTradeTransaction || !session.character)
    {
        return;
    }

    const std::uint64_t relationGroupId    = session.activeTradeTransaction->relationGroupId;
    const std::uint32_t otherTraderActorId = session.activeTradeTransaction->otherTraderActorId;
    MapSession*         peer               = runtime_.sessions_.GetSession(otherTraderActorId);
    if (peer == nullptr || !peer->character || !peer->activeTradeTransaction ||
        peer->activeTradeTransaction->relationGroupId != relationGroupId ||
        peer->activeTradeTransaction->otherTraderActorId != session.ActorId())
    {
        return;
    }

    const CharacterCore& ownCharacter  = *session.character;
    const CharacterCore& peerCharacter = *peer->character;
    const double         dx            = ownCharacter.position.x - peerCharacter.position.x;
    const double         dz            = ownCharacter.position.z - peerCharacter.position.z;
    // This server cancels open trades when either trader is KO or dead.
    const auto isAlive = [](const MapSession& trader)
    {
        return trader.character->parameters.hp > 0U &&
               trader.playerState != PlayerLifeState::KO &&
               trader.character->actorState != protocol::map::kSetActorStateDead &&
               trader.character->actorState != protocol::map::kSetActorStateDead2;
    };
    if (isAlive(session) && isAlive(*peer) &&
        ownCharacter.EffectiveZoneId() == peerCharacter.EffectiveZoneId() &&
        ownCharacter.currentPrivateArea == peerCharacter.currentPrivateArea &&
        ownCharacter.currentPrivateAreaType == peerCharacter.currentPrivateAreaType &&
        ownCharacter.currentContentInstanceId == peerCharacter.currentContentInstanceId &&
        dx * dx + dz * dz <= kMaxTradeDistanceYalms * kMaxTradeDistanceYalms)
    {
        return;
    }

    const bool textSent = session.activeTradeTransaction->cancelTextSent;
    // Map dispatch and synchronous settlement share one thread. Release both
    // offers before any later confirmation can reach settlement.
    const auto ownOffering  = std::move(session.activeTradeTransaction->offeringPackage);
    const auto peerOffering = std::move(peer->activeTradeTransaction->offeringPackage);
    session.activeTradeTransaction.reset();
    peer->activeTradeTransaction.reset();
    const bahamut::ipc::TradeCancel cancel{ session.sessionId, relationGroupId };
    AppendMapBackendSend(result, session.ipcScope, cancel);
    result.scopedTerminalTradeCancels.push_back({ session.ipcScope, cancel });
    result.terminalTradeCancels.push_back(cancel);

    // Released trade state must not make movement depend on presentation cleanup.
    constexpr std::uint32_t tradeCommand = kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::TradeExecute);
    for (const auto& [trader, offering] : { std::pair{ &session, &ownOffering }, std::pair{ peer, &peerOffering } })
    {
        EventRuntimeResult cleanup;
        static_cast<void>(runtime_detail::AppendOwnTradeOfferingCache(cleanup, *trader, *offering, {}));
        if (trader->currentEventOwner == tradeCommand && !trader->currentEventName.empty())
        {
            std::vector<std::uint8_t> closeParams;
            AppendLuaActor(closeParams, tradeCommand);
            AppendLuaString(closeParams, "processTradeCommandCloseTray");
            AppendLuaEnd(closeParams);
            const auto appendEventResult = [&](EventRuntimeResult eventResult)
            {
                cleanup.clientSends.insert(cleanup.clientSends.end(),
                                           std::make_move_iterator(eventResult.clientSends.begin()),
                                           std::make_move_iterator(eventResult.clientSends.end()));
            };
            appendEventResult(runtime_.RunCurrentEventFunction(trader->sessionId, "delegateCommand", closeParams));
            appendEventResult(runtime_.EndCurrentEvent(trader->sessionId));
        }
        if (!textSent)
        {
            static_cast<void>(AppendTradeText(cleanup, kTradeCanceledTextId));
        }
        if (trader == &session)
        {
            result.clientSends.insert(result.clientSends.end(),
                                      std::make_move_iterator(cleanup.clientSends.begin()),
                                      std::make_move_iterator(cleanup.clientSends.end()));
        }
        else
        {
            runtime_.AppendPendingSessionSends(trader->sessionId, std::move(cleanup.clientSends), trader->ipcScope);
        }
    }
}

bool MapRuntimeInventory::IsTrading(std::uint32_t sessionId) const
{
    const MapSession* session = runtime_.sessions_.GetSession(sessionId);
    return session != nullptr && session->activeTradeTransaction.has_value();
}

bool MapRuntimeInventory::IsTradeAccepted(std::uint32_t sessionId) const
{
    const MapSession* session = runtime_.sessions_.GetSession(sessionId);
    return session != nullptr && session->activeTradeTransaction.has_value() && session->activeTradeTransaction->isAccepted;
}

std::optional<std::uint32_t> MapRuntimeInventory::GetTradePartner(std::uint32_t sessionId) const
{
    const MapSession* session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr || !session->activeTradeTransaction.has_value())
    {
        return std::nullopt;
    }

    return session->activeTradeTransaction->otherTraderActorId;
}

std::optional<MapTradeTransactionState> MapRuntimeInventory::GetTradeTransaction(
    std::uint32_t sessionId) const
{
    const MapSession* session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        return std::nullopt;
    }

    return session->activeTradeTransaction;
}

namespace
{

// Initial trade admission: both traders share the same area and stand within
// the existing trade range in the XZ plane.
[[nodiscard]] bool tradersShareAreaAndRange(const MapSession& first, const MapSession& second)
{
    if (!first.character.has_value() || !second.character.has_value())
    {
        return false;
    }
    const CharacterCore& a  = *first.character;
    const CharacterCore& b  = *second.character;
    const double         dx = a.position.x - b.position.x;
    const double         dz = a.position.z - b.position.z;
    return a.EffectiveZoneId() == b.EffectiveZoneId() &&
           a.currentPrivateArea == b.currentPrivateArea &&
           a.currentPrivateAreaType == b.currentPrivateAreaType &&
           a.currentContentInstanceId == b.currentContentInstanceId &&
           dx * dx + dz * dz <= kMaxTradeDistanceYalms * kMaxTradeDistanceYalms;
}

} // namespace

bool MapRuntime::ApplyLuaWorldManagerRequestLinkshellOperation(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapLuaRuntimeAction&    action,
    const bahamut::ipc::IpcScope& actionScope)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || session->pendingLinkshellOperation.has_value())
    {
        return false;
    }
    const MapLinkshellOperation operation{
        nextLinkshellOperationId_++,
        session->registrationGeneration,
        session->currentEventOwner,
        session->currentEventType,
        session->currentEventName,
        status.eventCoroutineId
    };
    session->pendingLinkshellOperation = operation;
    if (action.kind == MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCreate)
    {
        AppendMapBackendSend(result, actionScope, bahamut::ipc::CreateLinkshell{ status.sessionId, action.linkshellName, action.linkshellCrestId, status.sessionId, operation.operationId, operation.sessionGeneration });
    }
    else if (action.kind == MapLuaRuntimeActionKind::WorldManagerRequestLinkshellDisband)
    {
        AppendMapBackendSend(result, actionScope, bahamut::ipc::DeleteLinkshell{ status.sessionId, action.linkshellName, operation.operationId, operation.sessionGeneration });
    }
    else
    {
        AppendMapBackendSend(result, actionScope, bahamut::ipc::ModifyLinkshell{ status.sessionId, action.linkshellName, 1, "", action.linkshellCrestId, 0, operation.operationId, operation.sessionGeneration });
    }
    return true;
}

bool MapRuntime::ApplyLuaWorldManagerRequestTradeOffer(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapLuaRuntimeAction&    action,
    const bahamut::ipc::IpcScope& actionScope)
{
    // World resolves the target and owns the relation but has no
    // positions, so refuse an out-of-area or out-of-range target here.
    // A target this map does not hold is left for World to refuse.
    const MapSession* host   = sessions_.GetSession(status.sessionId);
    const MapSession* target = nullptr;
    if (action.tradeTargetActorId != 0U)
    {
        target = sessions_.GetSession(action.tradeTargetActorId);
    }
    else
    {
        for (const std::uint32_t id : sessions_.SessionIds())
        {
            const MapSession* candidate = sessions_.GetSession(id);
            if (candidate != nullptr && candidate->character.has_value() &&
                candidate->character->name == action.tradeTargetName)
            {
                target = candidate;
                break;
            }
        }
    }
    if (host != nullptr && target != nullptr && !tradersShareAreaAndRange(*host, *target))
    {
        EventRuntimeResult refused;
        static_cast<void>(AppendTradeText(refused, kTradeTargetTooFarTextId));
        std::move(refused.clientSends.begin(), refused.clientSends.end(), std::back_inserter(result.clientSends));
        return true;
    }
    AppendMapBackendSend(result, actionScope, bahamut::ipc::TradeOffer{ status.sessionId, action.tradeTargetName, action.tradeTargetActorId });
    return true;
}

bool MapRuntime::ApplyLuaWorldManagerRequestTradeCancel(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const bahamut::ipc::IpcScope& actionScope)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session != nullptr && session->activeTradeTransaction.has_value())
    {
        Inventory().AppendTradeCancelTexts(result.clientSends, *session, kTradeCanceledByPlayerTextId);
        AppendMapBackendSend(result, actionScope, bahamut::ipc::TradeCancel{ status.sessionId, session->activeTradeTransaction->relationGroupId });
    }
    return true;
}

bool MapRuntime::ApplyLuaWorldManagerRequestTradeAccept(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapLuaRuntimeAction&    action,
    const bahamut::ipc::IpcScope& actionScope)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->activeTradeTransaction.has_value() ||
        session->activeTradeTransaction->otherTraderActorId != action.tradeTargetActorId)
    {
        return true;
    }
    // Revalidate eligibility; a pair that drifted apart since the
    // offer releases the pending relation instead of opening the trade.
    const MapSession* peer = sessions_.GetSession(action.tradeTargetActorId);
    if (peer != nullptr && !tradersShareAreaAndRange(*session, *peer))
    {
        Inventory().AppendTradeCancelTexts(result.clientSends, *session, kTradeCanceledTextId);
        AppendMapBackendSend(result, actionScope, bahamut::ipc::TradeCancel{ status.sessionId, session->activeTradeTransaction->relationGroupId });
        return true;
    }
    AppendMapBackendSend(result, actionScope, bahamut::ipc::TradeAccept{ status.sessionId, session->activeTradeTransaction->relationGroupId });
    return true;
}

bool MapRuntime::ApplyLuaTradeAddItem(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    // The slot is resolved on the caller's own inventory, so a
    // reference that names another actor must not select it.
    const MapSession* tradeSession = sessions_.GetSession(status.sessionId);
    if (tradeSession != nullptr && action.actorId != tradeSession->ActorId())
    {
        EventRuntimeResult refused;
        refused.error = EventRuntimeError::InvalidArgument;
        return AppendLuaActionResult(result, status, std::move(refused), "TradeAddItem");
    }
    return AppendLuaActionResult(
        result,
        status,
        Inventory().AddTradeItem(
            status.sessionId,
            action.tradeSlot,
            action.sourceItemPackageId,
            action.sourceItemSlot,
            action.quantity),
        "TradeAddItem");
}

bool MapRuntime::ApplyLuaTradeCloseTransaction(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const bahamut::ipc::IpcScope& actionScope)
{
    const MapSession*   session  = sessions_.GetSession(status.sessionId);
    const std::uint64_t relation = session != nullptr && session->activeTradeTransaction.has_value()
                                       ? session->activeTradeTransaction->relationGroupId
                                       : 0;
    EventRuntimeResult  closed   = Inventory().CloseTradeTransaction(status.sessionId);
    session                      = sessions_.GetSession(status.sessionId);
    if (relation != 0 && (session == nullptr || !session->activeTradeTransaction.has_value()))
    {
        const bahamut::ipc::TradeCancel cancel{ status.sessionId, relation };
        AppendMapBackendSend(result, actionScope, cancel);
        result.scopedTerminalTradeCancels.push_back({ actionScope, cancel });
        result.terminalTradeCancels.push_back(cancel);
    }
    return AppendLuaActionResult(result, status, std::move(closed), "TradeCloseTransaction");
}

} // namespace bahamut::map
