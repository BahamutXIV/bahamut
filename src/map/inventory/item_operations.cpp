#include "item_operations.h"

#include "equipment.h"
#include "item_package.h"
#include "item_persistence.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/inventory_remove.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

void recordShiftedSlots(
    InventoryOperationResult&   result,
    std::uint16_t               packageId,
    const CharacterItemPackage& itemPackage,
    std::size_t                 firstShiftedSlot)
{
    for (std::size_t index = firstShiftedSlot; index < itemPackage.items.size(); ++index)
    {
        AddStateChange(
            result,
            ItemChangeKind::UpdateItemSlot,
            packageId,
            static_cast<std::uint16_t>(index),
            itemPackage.items[index]);
    }
}

void normalizeRemovedSlots(InventoryPackageUpdate& update)
{
    std::sort(update.removedSlots.begin(), update.removedSlots.end());
    update.removedSlots.erase(
        std::unique(update.removedSlots.begin(), update.removedSlots.end()),
        update.removedSlots.end());
}

[[nodiscard]] bool appendPacket(
    InventoryOperationResult&          result,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        result.error = InventoryOperationError::PacketBuildFailed;
        return false;
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] bool appendInventoryRemoveSlotPackets(
    InventoryOperationResult&      result,
    std::uint32_t                  actorId,
    std::span<const std::uint16_t> slots)
{
    std::size_t offset = 0;
    while (offset < slots.size())
    {
        std::optional<protocol::SubPacket> packet;
        const std::size_t                  remaining = slots.size() - offset;
        if (remaining >= protocol::map::kInventoryRemoveX64Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX64Packet(actorId, slots, offset);
            offset += protocol::map::kInventoryRemoveX64Capacity;
        }
        else if (remaining >= protocol::map::kInventoryRemoveX32Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX32Packet(actorId, slots, offset);
            offset += protocol::map::kInventoryRemoveX32Capacity;
        }
        else if (remaining >= protocol::map::kInventoryRemoveX16Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX16Packet(actorId, slots, offset);
            offset += protocol::map::kInventoryRemoveX16Capacity;
        }
        else if (remaining > 1)
        {
            packet = protocol::map::BuildInventoryRemoveX08Packet(actorId, slots, offset);
            offset += std::min(remaining, protocol::map::kInventoryRemoveX08Capacity);
        }
        else
        {
            packet = protocol::map::BuildInventoryRemoveX01Packet(actorId, slots[offset]);
            ++offset;
        }

        if (!appendPacket(result, std::move(packet)))
        {
            return false;
        }
    }

    return true;
}

[[nodiscard]] bool eraseItemAtSlot(
    InventoryOperationResult& result,
    CharacterItemPackage&     itemPackage,
    std::uint16_t             slot)
{
    if (slot >= itemPackage.items.size())
    {
        return false;
    }

    InventoryPackageUpdate& update =
        GetPackageUpdate(result, itemPackage.packageId);
    const std::uint16_t removedTailSlot =
        static_cast<std::uint16_t>(itemPackage.items.size() - 1);
    CharacterInventoryItem removedItem = itemPackage.items[slot];
    AddStateChange(
        result,
        ItemChangeKind::RemoveItem,
        itemPackage.packageId,
        slot,
        removedItem,
        removedItem.quantity);
    itemPackage.items.erase(itemPackage.items.begin() + slot);
    update.removedSlots.push_back(removedTailSlot);
    recordShiftedSlots(result, itemPackage.packageId, itemPackage, slot);
    return true;
}

[[nodiscard]] bool applyAddItem(
    InventoryOperationResult& result,
    CharacterCore&            character,
    const InventoryOperation& operation)
{
    CharacterItemPackage* itemPackage =
        FindCharacterItemPackage(character, operation.packageId);
    if (itemPackage == nullptr)
    {
        result.error = InventoryOperationError::MissingItemPackage;
        return false;
    }

    std::optional<std::uint16_t> capacity =
        GetCharacterItemPackageCapacity(operation.packageId);
    if (!capacity.has_value())
    {
        result.error = InventoryOperationError::UnknownPackage;
        return false;
    }

    if (operation.quantity == 0)
    {
        return true;
    }

    if (operation.isolateInstance)
    {
        if ((operation.packageId != kCharacterItemPackageNormal && operation.packageId != kCharacterItemPackageLoot) || operation.exactItem || operation.quality > 255 ||
            operation.quantity == 0 || (operation.maxStack != 0 && operation.quantity > operation.maxStack))
        {
            result.error = InventoryOperationError::InvalidOperation;
            return false;
        }
        if (itemPackage->items.size() >= *capacity)
        {
            result.error = InventoryOperationError::Full;
            return false;
        }
        CharacterInventoryItem item;
        item.serverItemId = NextRuntimeServerItemId(character);
        if (item.serverItemId == std::numeric_limits<std::uint64_t>::max())
        {
            result.error = InventoryOperationError::Full;
            return false;
        }
        item.itemId                              = operation.itemId;
        item.quantity                            = operation.quantity;
        item.quality                             = static_cast<std::uint8_t>(operation.quality);
        item.modifiers                           = operation.modifiers;
        item.exclusive                           = operation.isExclusive;
        character.nextGeneratedServerItemIdFloor = item.serverItemId + 1;
        const auto slot                          = static_cast<std::uint16_t>(itemPackage->items.size());
        itemPackage->items.push_back(item);
        static_cast<void>(GetPackageUpdate(result, operation.packageId));
        AddStateChange(result, ItemChangeKind::AddItem, operation.packageId, slot, item);
        return true;
    }

    if (operation.exactItem.has_value())
    {
        const CharacterInventoryItem& exactItem = *operation.exactItem;
        if (exactItem.serverItemId == 0 || exactItem.itemId != operation.itemId ||
            exactItem.quantity != operation.quantity || exactItem.quality != operation.quality ||
            itemPackage->items.size() >= *capacity)
        {
            result.error = itemPackage->items.size() >= *capacity
                               ? InventoryOperationError::Full
                               : InventoryOperationError::InvalidQuality;
            return false;
        }

        if (operation.isRare)
        {
            const bool alreadyHasItemId = std::any_of(
                itemPackage->items.begin(),
                itemPackage->items.end(),
                [&operation](const CharacterInventoryItem& existing)
                {
                    return existing.itemId == operation.itemId;
                });
            if (alreadyHasItemId)
            {
                result.error = InventoryOperationError::AlreadyHasUnique;
                return false;
            }
        }

        const bool alreadyPresent = std::any_of(
            itemPackage->items.begin(),
            itemPackage->items.end(),
            [&exactItem](const CharacterInventoryItem& existing)
            {
                return existing.serverItemId == exactItem.serverItemId;
            });
        if (alreadyPresent)
        {
            result.error = InventoryOperationError::AlreadyHasUnique;
            return false;
        }

        CharacterInventoryItem item = exactItem;
        item.exclusive              = item.exclusive || operation.isExclusive;
        const std::uint16_t slot    = static_cast<std::uint16_t>(itemPackage->items.size());
        itemPackage->items.push_back(item);
        static_cast<void>(GetPackageUpdate(result, operation.packageId));
        AddStateChange(
            result,
            ItemChangeKind::AttachItem,
            operation.packageId,
            slot,
            item);
        return true;
    }

    if (operation.quality > std::numeric_limits<std::uint8_t>::max())
    {
        result.error = InventoryOperationError::InvalidQuality;
        return false;
    }

    const CharacterItemPackageRules packageRules =
        GetCharacterItemPackageRules(operation.packageId);
    const bool isKeyItems = packageRules.idempotentByItemId;
    const bool isCurrency = packageRules.accumulatesByKey;

    // Key items are idempotent by item id, regardless of quality and capacity.
    if (isKeyItems)
    {
        const bool present = std::any_of(
            itemPackage->items.begin(),
            itemPackage->items.end(),
            [&operation](const CharacterInventoryItem& existing)
            {
                return existing.itemId == operation.itemId;
            });
        if (present)
        {
            return true;
        }
        if (itemPackage->items.size() >= *capacity)
        {
            result.error = InventoryOperationError::Full;
            return false;
        }

        CharacterInventoryItem item;
        item.serverItemId = NextRuntimeServerItemId(character);
        item.itemId       = operation.itemId;
        item.quantity     = 1;
        item.quality      = static_cast<std::uint8_t>(operation.quality);
        item.modifiers    = operation.modifiers;
        item.exclusive    = operation.isExclusive;
        if (item.serverItemId != std::numeric_limits<std::uint64_t>::max())
        {
            character.nextGeneratedServerItemIdFloor = item.serverItemId + 1;
        }

        const std::uint16_t slot = static_cast<std::uint16_t>(itemPackage->items.size());
        itemPackage->items.push_back(item);
        static_cast<void>(GetPackageUpdate(result, operation.packageId));
        AddStateChange(result, ItemChangeKind::AddItem, operation.packageId, slot, item);
        return true;
    }

    if (isCurrency)
    {
        constexpr std::uint64_t maxQuantity = std::numeric_limits<std::uint32_t>::max();
        for (std::size_t index = 0; index < itemPackage->items.size(); ++index)
        {
            CharacterInventoryItem& existing = itemPackage->items[index];
            if (existing.itemId != operation.itemId || existing.quality != static_cast<std::uint8_t>(operation.quality))
            {
                continue;
            }

            const std::uint32_t expectedQuantity = existing.quantity;
            const std::uint64_t totalQuantity =
                static_cast<std::uint64_t>(existing.quantity) + operation.quantity;
            existing.quantity = static_cast<std::uint32_t>(
                std::min(totalQuantity, maxQuantity));
            if (existing.quantity == expectedQuantity)
            {
                return true;
            }
            static_cast<void>(GetPackageUpdate(result, operation.packageId));
            AddStateChange(
                result,
                ItemChangeKind::UpdateItemQuantity,
                operation.packageId,
                static_cast<std::uint16_t>(index),
                existing,
                expectedQuantity);
            return true;
        }

        if (itemPackage->items.size() >= *capacity)
        {
            result.error = InventoryOperationError::Full;
            return false;
        }

        CharacterInventoryItem item;
        item.serverItemId = NextRuntimeServerItemId(character);
        item.itemId       = operation.itemId;
        item.quantity     = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(operation.quantity, maxQuantity));
        item.quality   = static_cast<std::uint8_t>(operation.quality);
        item.modifiers = operation.modifiers;
        item.exclusive = operation.isExclusive;
        if (item.serverItemId != std::numeric_limits<std::uint64_t>::max())
        {
            character.nextGeneratedServerItemIdFloor = item.serverItemId + 1;
        }

        const std::uint16_t slot = static_cast<std::uint16_t>(itemPackage->items.size());
        itemPackage->items.push_back(item);
        static_cast<void>(GetPackageUpdate(result, operation.packageId));
        AddStateChange(result, ItemChangeKind::AddItem, operation.packageId, slot, item);
        return true;
    }

    // Rare catalog items cannot duplicate an item id, even at a different
    // quality. Exclusivity alone does not make an item unique.
    if (operation.isRare)
    {
        const bool present = std::any_of(
            itemPackage->items.begin(),
            itemPackage->items.end(),
            [&operation](const CharacterInventoryItem& existing)
            {
                return existing.itemId == operation.itemId;
            });
        if (present)
        {
            result.error = InventoryOperationError::AlreadyHasUnique;
            return false;
        }
    }

    const std::uint64_t maxStack  = operation.maxStack == 0
                                        ? std::numeric_limits<std::uint32_t>::max()
                                        : operation.maxStack;
    std::uint64_t       remaining = operation.quantity;
    const std::uint8_t  quality   = static_cast<std::uint8_t>(operation.quality);
    for (std::size_t index = 0; index < itemPackage->items.size() && remaining > 0; ++index)
    {
        CharacterInventoryItem& existing = itemPackage->items[index];
        if (existing.itemId != operation.itemId || existing.quality != quality || existing.quantity >= maxStack)
        {
            continue;
        }

        const std::uint64_t room             = maxStack - existing.quantity;
        const std::uint64_t added            = std::min(room, remaining);
        const std::uint32_t expectedQuantity = existing.quantity;
        existing.quantity                    = static_cast<std::uint32_t>(existing.quantity + added);
        remaining -= added;
        static_cast<void>(GetPackageUpdate(result, operation.packageId));
        AddStateChange(
            result,
            ItemChangeKind::UpdateItemQuantity,
            operation.packageId,
            static_cast<std::uint16_t>(index),
            existing,
            expectedQuantity);
    }

    const std::uint64_t rowsNeeded = remaining == 0
                                         ? 0
                                         : (remaining + maxStack - 1) / maxStack;
    if (itemPackage->items.size() + rowsNeeded > static_cast<std::size_t>(*capacity))
    {
        result.error = InventoryOperationError::Full;
        return false;
    }

    while (remaining > 0)
    {
        const std::uint32_t    rowQuantity = static_cast<std::uint32_t>(std::min(maxStack, remaining));
        CharacterInventoryItem item;
        item.serverItemId = NextRuntimeServerItemId(character);
        item.itemId       = operation.itemId;
        item.quantity     = rowQuantity;
        item.quality      = quality;
        item.modifiers    = operation.modifiers;
        item.exclusive    = operation.isExclusive;
        if (item.serverItemId != std::numeric_limits<std::uint64_t>::max())
        {
            character.nextGeneratedServerItemIdFloor = item.serverItemId + 1;
        }

        const std::uint16_t slot = static_cast<std::uint16_t>(itemPackage->items.size());
        itemPackage->items.push_back(item);
        static_cast<void>(GetPackageUpdate(result, operation.packageId));
        AddStateChange(result, ItemChangeKind::AddItem, operation.packageId, slot, item);
        remaining -= rowQuantity;
    }

    return true;
}

[[nodiscard]] bool applyRemoveItemAtSlot(
    InventoryOperationResult& result,
    CharacterCore&            character,
    const InventoryOperation& operation)
{
    CharacterItemPackage* itemPackage =
        FindCharacterItemPackage(character, operation.packageId);
    if (itemPackage == nullptr)
    {
        result.error = InventoryOperationError::MissingItemPackage;
        return false;
    }

    if (operation.serverItemId != 0)
    {
        if (operation.quantity == 0 || operation.slot >= itemPackage->items.size())
        {
            result.error = InventoryOperationError::InvalidOperation;
            return false;
        }
        const auto& selected = itemPackage->items[operation.slot];
        // Fishing bait and manual ammunition carry an exact instance. A
        // compacted slot or another copy of the same item cannot replace it.
        if (selected.serverItemId != operation.serverItemId || selected.itemId != operation.itemId ||
            selected.quality != operation.quality || selected.quantity < operation.quantity)
        {
            result.error = InventoryOperationError::InsufficientResource;
            return false;
        }
    }
    if (operation.quantity == 0 || operation.slot >= itemPackage->items.size())
    {
        return true;
    }

    CharacterInventoryItem& item = itemPackage->items[operation.slot];
    if (operation.quantity >= item.quantity)
    {
        return eraseItemAtSlot(result, *itemPackage, operation.slot);
    }

    const std::uint32_t expectedQuantity = item.quantity;
    item.quantity -= operation.quantity;
    static_cast<void>(GetPackageUpdate(result, operation.packageId));
    AddStateChange(
        result,
        ItemChangeKind::UpdateItemQuantity,
        operation.packageId,
        operation.slot,
        item,
        expectedQuantity);
    return true;
}

[[nodiscard]] bool applyRemoveItem(
    InventoryOperationResult& result,
    CharacterCore&            character,
    const InventoryOperation& operation)
{
    CharacterItemPackage* itemPackage =
        FindCharacterItemPackage(character, operation.packageId);
    if (itemPackage == nullptr)
    {
        result.error = InventoryOperationError::MissingItemPackage;
        return false;
    }

    if (operation.quantity == 0)
    {
        return true;
    }

    std::uint64_t availableQuantity = 0;
    for (const CharacterInventoryItem& item : itemPackage->items)
    {
        if (item.itemId == operation.itemId && item.quality == operation.quality)
        {
            availableQuantity += item.quantity;
        }
    }

    if (availableQuantity < operation.quantity)
    {
        return true;
    }

    std::uint32_t remainingQuantity = operation.quantity;
    for (std::size_t index = itemPackage->items.size();
         index > 0 && remainingQuantity > 0;
         --index)
    {
        CharacterInventoryItem& item = itemPackage->items[index - 1];
        if (item.itemId != operation.itemId || item.quality != operation.quality)
        {
            continue;
        }

        if (remainingQuantity >= item.quantity)
        {
            remainingQuantity -= item.quantity;
            if (!eraseItemAtSlot(
                    result,
                    *itemPackage,
                    static_cast<std::uint16_t>(index - 1)))
            {
                result.error = InventoryOperationError::PacketBuildFailed;
                return false;
            }
        }
        else
        {
            const std::uint32_t expectedQuantity = item.quantity;
            item.quantity -= remainingQuantity;
            remainingQuantity = 0;
            static_cast<void>(GetPackageUpdate(result, operation.packageId));
            AddStateChange(
                result,
                ItemChangeKind::UpdateItemQuantity,
                operation.packageId,
                static_cast<std::uint16_t>(index - 1),
                item,
                expectedQuantity);
        }
    }

    return true;
}

[[nodiscard]] bool applyUpdateItemDurability(
    InventoryOperationResult& result,
    CharacterCore&            character,
    const InventoryOperation& operation)
{
    CharacterItemPackage* itemPackage =
        FindCharacterItemPackage(character, operation.packageId);
    if (itemPackage == nullptr)
    {
        result.error = InventoryOperationError::MissingItemPackage;
        return false;
    }
    if (operation.packageId != kCharacterItemPackageNormal ||
        operation.slot >= itemPackage->items.size() ||
        operation.serverItemId == 0 ||
        operation.targetDurability <= operation.expectedDurability)
    {
        result.error = InventoryOperationError::InvalidRepairTarget;
        return false;
    }

    CharacterInventoryItem& item = itemPackage->items[operation.slot];
    if (item.serverItemId != operation.serverItemId ||
        item.itemId != operation.itemId ||
        !item.modifiers.has_value() ||
        item.modifiers->durability != operation.expectedDurability)
    {
        result.error = InventoryOperationError::StaleRepairTarget;
        return false;
    }

    item.modifiers->durability = operation.targetDurability;
    static_cast<void>(GetPackageUpdate(result, operation.packageId));
    AddStateChange(
        result,
        ItemChangeKind::UpdateItemDurability,
        operation.packageId,
        operation.slot,
        item,
        std::nullopt,
        operation.expectedDurability);
    return true;
}

[[nodiscard]] bool applyUpdateItemWear(
    InventoryOperationResult& result,
    CharacterCore&            character,
    const InventoryOperation& operation)
{
    CharacterItemPackage* itemPackage =
        FindCharacterItemPackage(character, operation.packageId);
    if (itemPackage == nullptr)
    {
        result.error = InventoryOperationError::MissingItemPackage;
        return false;
    }
    if (operation.packageId != kCharacterItemPackageNormal ||
        operation.slot >= itemPackage->items.size() || operation.serverItemId == 0 ||
        operation.targetDurability > operation.expectedDurability ||
        operation.targetSpiritbond < operation.expectedSpiritbond)
    {
        result.error = InventoryOperationError::InvalidRepairTarget;
        return false;
    }

    CharacterInventoryItem& item = itemPackage->items[operation.slot];
    if (item.serverItemId != operation.serverItemId ||
        item.itemId != operation.itemId || !item.modifiers.has_value() ||
        item.modifiers->durability != operation.expectedDurability ||
        item.modifiers->spiritbind != operation.expectedSpiritbond)
    {
        result.error = InventoryOperationError::StaleRepairTarget;
        return false;
    }

    item.modifiers->durability = operation.targetDurability;
    item.modifiers->spiritbind = operation.targetSpiritbond;
    static_cast<void>(GetPackageUpdate(result, operation.packageId));
    AddStateChange(
        result,
        ItemChangeKind::UpdateItemDurability,
        operation.packageId,
        operation.slot,
        item,
        std::nullopt,
        operation.expectedDurability);
    return true;
}

[[nodiscard]] bool applyOperation(
    InventoryOperationResult& result,
    CharacterCore&            character,
    const InventoryOperation& operation)
{
    switch (operation.kind)
    {
        case InventoryOperationKind::AddItem:
            return applyAddItem(result, character, operation);
        case InventoryOperationKind::RemoveItem:
            return applyRemoveItem(result, character, operation);
        case InventoryOperationKind::RemoveItemAtSlot:
            return applyRemoveItemAtSlot(result, character, operation);
        case InventoryOperationKind::UpdateItemDurability:
            return applyUpdateItemDurability(result, character, operation);
        case InventoryOperationKind::UpdateItemWear:
            return applyUpdateItemWear(result, character, operation);
    }

    return true;
}

} // namespace

[[nodiscard]] std::uint64_t NextRuntimeServerItemId(const CharacterCore& character)
{
    std::uint64_t maxServerItemId =
        character.nextGeneratedServerItemIdFloor == 0
            ? 0
            : character.nextGeneratedServerItemIdFloor - 1;
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        for (const CharacterInventoryItem& item : itemPackage.items)
        {
            maxServerItemId = std::max(maxServerItemId, item.serverItemId);
        }
    }

    if (maxServerItemId == std::numeric_limits<std::uint64_t>::max())
    {
        return maxServerItemId;
    }

    return maxServerItemId + 1;
}

[[nodiscard]] InventoryPackageUpdate& GetPackageUpdate(
    InventoryOperationResult& result,
    std::uint16_t             packageId)
{
    const auto found = std::find_if(
        result.packageUpdates.begin(),
        result.packageUpdates.end(),
        [packageId](const InventoryPackageUpdate& update)
        {
            return update.packageId == packageId;
        });
    if (found != result.packageUpdates.end())
    {
        return *found;
    }

    result.packageUpdates.push_back({ packageId, {} });
    return result.packageUpdates.back();
}

void AddStateChange(
    InventoryOperationResult&     result,
    ItemChangeKind                kind,
    std::uint16_t                 packageId,
    std::uint16_t                 slot,
    const CharacterInventoryItem& item,
    std::optional<std::uint32_t>  expectedQuantity,
    std::optional<std::uint32_t>  expectedDurability)
{
    ItemChange change;
    change.kind               = kind;
    change.packageId          = packageId;
    change.slot               = slot;
    change.item               = item;
    change.expectedQuantity   = expectedQuantity;
    change.expectedDurability = expectedDurability;
    result.stateChanges.push_back(std::move(change));
}

[[nodiscard]] bool AppendPackageUpdatePackets(
    InventoryOperationResult& result,
    CharacterCore&            character,
    std::uint32_t             actorId)
{
    if (result.packageUpdates.empty())
    {
        return true;
    }

    if (!appendPacket(result, protocol::map::BuildInventoryBeginChangePacket(actorId)))
    {
        return false;
    }

    for (InventoryPackageUpdate& update : result.packageUpdates)
    {
        CharacterItemPackage* itemPackage =
            FindCharacterItemPackage(character, update.packageId);
        if (itemPackage == nullptr)
        {
            result.error = InventoryOperationError::MissingItemPackage;
            return false;
        }

        normalizeRemovedSlots(update);
        ItemPackagePlan plan = BuildFullItemPackagePlan(actorId, *itemPackage);
        if (!plan.Succeeded())
        {
            result.error = plan.error == ItemPackageError::UnknownPackage
                               ? InventoryOperationError::UnknownPackage
                               : InventoryOperationError::PacketBuildFailed;
            return false;
        }

        for (ItemPackageEntry& entry : plan.entries)
        {
            if (entry.kind == ItemPackageEntryKind::InventorySetEndPacket && !appendInventoryRemoveSlotPackets(result, actorId, update.removedSlots))
            {
                return false;
            }

            if (entry.HasPacket())
            {
                result.clientSends.push_back(std::move(*entry.packet));
            }
        }
    }

    return appendPacket(result, protocol::map::BuildInventoryEndChangePacket(actorId));
}

bool InventoryOperationResult::Succeeded() const
{
    return error == InventoryOperationError::None;
}

bool InventoryOperationResult::Changed() const
{
    return !stateChanges.empty();
}

InventoryOperationResult ApplyInventoryOperations(
    CharacterCore&                      character,
    std::uint32_t                       actorId,
    std::span<const InventoryOperation> operations)
{
    std::vector<CharacterItemPackage> itemPackagesSnapshot           = character.itemPackages;
    const CharacterEquipment          activeEquipmentSnapshot        = character.activeEquipment;
    const std::uint64_t               nextGeneratedServerItemIdFloor = character.nextGeneratedServerItemIdFloor;

    InventoryOperationResult result;
    for (const InventoryOperation& operation : operations)
    {
        if (!applyOperation(result, character, operation))
        {
            character.itemPackages                   = std::move(itemPackagesSnapshot);
            character.activeEquipment                = activeEquipmentSnapshot;
            character.nextGeneratedServerItemIdFloor = nextGeneratedServerItemIdFloor;
            result.packageUpdates.clear();
            result.stateChanges.clear();
            result.clientSends.clear();
            return result;
        }
    }

    std::vector<CharacterEquipmentEntry> equipmentChanges;
    bool                                 normalPackageCompacted = false;
    for (ItemChange& change : result.stateChanges)
    {
        if (change.kind != ItemChangeKind::RemoveItem ||
            change.packageId != kCharacterItemPackageNormal)
        {
            continue;
        }
        normalPackageCompacted = true;

        const auto pack = std::find_if(character.activeEquipment.entries.begin(),
                                       character.activeEquipment.entries.end(),
                                       [&change](const CharacterEquipmentEntry& entry)
                                       {
                                           return entry.equipSlot == 5 && entry.serverItemId == change.item.serverItemId;
                                       });
        if (pack != character.activeEquipment.entries.end())
        {
            change.unlinkEquipmentReferences = true;
            CharacterEquipmentEntry removed;
            removed.equipSlot = 5;
            equipmentChanges.push_back(removed);
            character.activeEquipment.entries.erase(pack);
        }
    }
    RefreshEquipmentItemReferences(character);

    if (normalPackageCompacted)
    {
        equipmentChanges.insert(
            equipmentChanges.end(),
            character.activeEquipment.entries.begin(),
            character.activeEquipment.entries.end());
    }

    const EquipmentUpdatePlan equipmentPlan =
        BuildEquipmentChangeUpdatePlan(actorId, equipmentChanges);
    if (!equipmentPlan.Succeeded())
    {
        result.error = InventoryOperationError::PacketBuildFailed;
    }
    if (!result.Succeeded() || !AppendPackageUpdatePackets(result, character, actorId))
    {
        character.itemPackages                   = std::move(itemPackagesSnapshot);
        character.activeEquipment                = activeEquipmentSnapshot;
        character.nextGeneratedServerItemIdFloor = nextGeneratedServerItemIdFloor;
        result.packageUpdates.clear();
        result.stateChanges.clear();
        result.clientSends.clear();
    }

    if (result.Succeeded() && !equipmentChanges.empty())
    {
        auto destination = result.clientSends.end() - 1;
        for (const EquipmentUpdateEntry& entry : equipmentPlan.entries)
        {
            if (entry.packet.has_value())
            {
                destination = result.clientSends.insert(destination, *entry.packet) + 1;
            }
        }
    }

    return result;
}

InventoryOperationResult ApplyShopPurchaseTransaction(
    CharacterCore&            character,
    std::uint32_t             actorId,
    const InventoryOperation& item,
    std::uint32_t             currencyItemId,
    std::uint32_t             price)
{
    InventoryOperationResult rejected;
    if (item.kind != InventoryOperationKind::AddItem || currencyItemId == 0)
    {
        rejected.error = InventoryOperationError::InvalidOperation;
        return rejected;
    }
    const CharacterItemPackage* currency =
        FindCharacterItemPackage(character, kCharacterItemPackageCurrencyCrystals);
    if (currency == nullptr)
    {
        rejected.error = InventoryOperationError::MissingItemPackage;
        return rejected;
    }
    std::uint64_t balance = 0;
    for (const CharacterInventoryItem& held : currency->items)
    {
        if (held.itemId == currencyItemId && held.quality == 1)
        {
            balance += held.quantity;
        }
    }
    if (balance < price)
    {
        rejected.error = InventoryOperationError::InsufficientResource;
        return rejected;
    }
    // Adding a held key item succeeds without adding, so refuse before the debit.
    if (GetCharacterItemPackageRules(item.packageId).idempotentByItemId)
    {
        const CharacterItemPackage* destination = FindCharacterItemPackage(character, item.packageId);
        if (destination != nullptr &&
            std::any_of(destination->items.begin(), destination->items.end(), [&](const CharacterInventoryItem& held)
                        {
                            return held.itemId == item.itemId;
                        }))
        {
            rejected.error = InventoryOperationError::AlreadyHasUnique;
            return rejected;
        }
    }

    InventoryOperation debit;
    debit.kind      = InventoryOperationKind::RemoveItem;
    debit.packageId = kCharacterItemPackageCurrencyCrystals;
    debit.itemId    = currencyItemId;
    debit.quantity  = price;
    debit.quality   = 1;
    const std::array<InventoryOperation, 2> operations{ debit, item };
    return ApplyInventoryOperations(character, actorId, operations);
}

InventoryOperationResult ApplyChocoboIssuanceTransaction(
    CharacterCore&            character,
    std::uint32_t             actorId,
    std::uint32_t             issuanceItemId,
    const InventoryOperation& whistle)
{
    InventoryOperationResult rejected;
    if (!IsChocoboIssuanceItemId(issuanceItemId) || whistle.kind != InventoryOperationKind::AddItem ||
        whistle.packageId != kCharacterItemPackageKeyItems || whistle.itemId != kChocoboWhistleItemId)
    {
        rejected.error = InventoryOperationError::InvalidOperation;
        return rejected;
    }
    const CharacterItemPackage* keyItems =
        FindCharacterItemPackage(character, kCharacterItemPackageKeyItems);
    if (keyItems == nullptr)
    {
        rejected.error = InventoryOperationError::MissingItemPackage;
        return rejected;
    }
    // Key items are idempotent by item id, so the held row's quality is
    // whatever it was issued with.
    const auto held = std::find_if(
        keyItems->items.begin(),
        keyItems->items.end(),
        [issuanceItemId](const CharacterInventoryItem& item)
        {
            return item.itemId == issuanceItemId && item.quantity > 0;
        });
    if (held == keyItems->items.end())
    {
        rejected.error = InventoryOperationError::InsufficientResource;
        return rejected;
    }

    InventoryOperation consume;
    consume.kind      = InventoryOperationKind::RemoveItem;
    consume.packageId = kCharacterItemPackageKeyItems;
    consume.itemId    = issuanceItemId;
    consume.quantity  = 1;
    consume.quality   = held->quality;
    const std::array<InventoryOperation, 2> operations{ consume, whistle };
    return ApplyInventoryOperations(character, actorId, operations);
}

InventoryOperationResult ApplyCraftInventoryOperations(
    CharacterCore&                      character,
    std::uint32_t                       actorId,
    std::span<const InventoryOperation> operations,
    bool                                supplied)
{
    InventoryOperationResult rejected;
    if (operations.empty() || operations.size() > 32)
    {
        rejected.error = InventoryOperationError::InvalidOperation;
        return rejected;
    }

    std::vector<const InventoryOperation*> slotRemovals;
    std::vector<const InventoryOperation*> itemRemovals;
    std::vector<InventoryOperation>        additions;
    slotRemovals.reserve(operations.size());
    itemRemovals.reserve(operations.size());
    additions.reserve(operations.size());

    for (const InventoryOperation& operation : operations)
    {
        if (operation.itemId == 0 || operation.quantity == 0 ||
            (operation.quality == 0 && operation.kind != InventoryOperationKind::RemoveItemAtSlot) ||
            operation.quality > std::numeric_limits<std::uint8_t>::max())
        {
            rejected.error = operation.quality > std::numeric_limits<std::uint8_t>::max()
                                 ? InventoryOperationError::InvalidQuality
                                 : InventoryOperationError::InvalidOperation;
            return rejected;
        }
        if (FindCharacterItemPackage(character, operation.packageId) == nullptr)
        {
            rejected.error = InventoryOperationError::MissingItemPackage;
            return rejected;
        }
        if (!GetCharacterItemPackageCapacity(operation.packageId).has_value())
        {
            rejected.error = InventoryOperationError::UnknownPackage;
            return rejected;
        }

        switch (operation.kind)
        {
            case InventoryOperationKind::RemoveItemAtSlot:
                if (operation.serverItemId == 0)
                {
                    rejected.error = InventoryOperationError::InvalidOperation;
                    return rejected;
                }
                slotRemovals.push_back(&operation);
                break;
            case InventoryOperationKind::RemoveItem:
                itemRemovals.push_back(&operation);
                break;
            case InventoryOperationKind::AddItem:
                additions.push_back(operation);
                break;
            case InventoryOperationKind::UpdateItemDurability:
            case InventoryOperationKind::UpdateItemWear:
                rejected.error = InventoryOperationError::InvalidOperation;
                return rejected;
        }
    }

    if (!supplied && slotRemovals.empty() && itemRemovals.empty())
    {
        rejected.error = InventoryOperationError::InvalidOperation;
        return rejected;
    }
    if (additions.empty() && !supplied)
    {
        rejected.error = InventoryOperationError::InvalidOperation;
        return rejected;
    }

    std::sort(
        slotRemovals.begin(), slotRemovals.end(), [](const InventoryOperation* left, const InventoryOperation* right)
        {
            if (left->packageId != right->packageId)
            {
                return left->packageId < right->packageId;
            }
            return left->slot > right->slot;
        });

    std::vector<CharacterItemPackage> projectedPackages = character.itemPackages;
    std::vector<std::uint64_t>        removedServerItemIds;
    removedServerItemIds.reserve(slotRemovals.size());
    for (const InventoryOperation* operation : slotRemovals)
    {
        const CharacterItemPackage* originalPackage =
            FindCharacterItemPackage(character, operation->packageId);
        const CharacterItemPackage* projectedPackage = nullptr;
        for (const CharacterItemPackage& package : projectedPackages)
        {
            if (package.packageId == operation->packageId)
            {
                projectedPackage = &package;
                break;
            }
        }
        if (originalPackage == nullptr || projectedPackage == nullptr ||
            operation->slot >= originalPackage->items.size() ||
            operation->slot >= projectedPackage->items.size())
        {
            rejected.error = InventoryOperationError::InvalidOperation;
            return rejected;
        }

        const CharacterInventoryItem& original = originalPackage->items[operation->slot];
        if (original.serverItemId != operation->serverItemId ||
            original.itemId != operation->itemId ||
            original.quality != operation->quality ||
            original.quantity < operation->quantity ||
            projectedPackage->items[operation->slot].serverItemId != operation->serverItemId ||
            std::find(removedServerItemIds.begin(), removedServerItemIds.end(), operation->serverItemId) != removedServerItemIds.end())
        {
            rejected.error = InventoryOperationError::InvalidOperation;
            return rejected;
        }
        removedServerItemIds.push_back(operation->serverItemId);

        auto package = std::find_if(
            projectedPackages.begin(), projectedPackages.end(), [operation](const CharacterItemPackage& candidate)
            {
                return candidate.packageId == operation->packageId;
            });
        CharacterInventoryItem& projectedItem = package->items[operation->slot];
        if (operation->quantity == projectedItem.quantity)
        {
            package->items.erase(package->items.begin() + operation->slot);
        }
        else
        {
            projectedItem.quantity -= operation->quantity;
        }
    }

    for (const InventoryOperation* operation : itemRemovals)
    {
        auto package = std::find_if(
            projectedPackages.begin(), projectedPackages.end(), [operation](const CharacterItemPackage& candidate)
            {
                return candidate.packageId == operation->packageId;
            });
        std::uint64_t available = 0;
        for (const CharacterInventoryItem& item : package->items)
        {
            if (item.itemId == operation->itemId && item.quality == operation->quality)
            {
                available += item.quantity;
            }
        }
        if (available < operation->quantity)
        {
            rejected.error = InventoryOperationError::InsufficientResource;
            return rejected;
        }

        std::uint32_t remaining = operation->quantity;
        for (std::size_t index = package->items.size(); index > 0 && remaining > 0; --index)
        {
            CharacterInventoryItem& item = package->items[index - 1];
            if (item.itemId != operation->itemId || item.quality != operation->quality)
            {
                continue;
            }
            const std::uint32_t removed = std::min(remaining, item.quantity);
            item.quantity -= removed;
            remaining -= removed;
            if (item.quantity == 0)
            {
                package->items.erase(package->items.begin() + (index - 1));
            }
        }
    }

    std::vector<InventoryOperation> ordered;
    ordered.reserve(operations.size());
    for (const InventoryOperation* operation : slotRemovals)
    {
        ordered.push_back(*operation);
    }
    for (const InventoryOperation* operation : itemRemovals)
    {
        ordered.push_back(*operation);
    }
    ordered.insert(ordered.end(), additions.begin(), additions.end());
    return ApplyInventoryOperations(character, actorId, ordered);
}

ItemChange MakeAttachedBondReset(const ItemChange& attach)
{
    assert(attach.kind == ItemChangeKind::AttachItem && attach.item.modifiers.has_value());
    ItemChange reset;
    reset.kind               = ItemChangeKind::UpdateItemDurability;
    reset.packageId          = attach.packageId;
    reset.slot               = attach.slot;
    reset.expectedDurability = attach.item.modifiers->durability;
    reset.item               = attach.item;
    return reset;
}

void RefreshEquipmentItemReferences(CharacterCore& character)
{
    const CharacterItemPackage* normalItems = FindNormalItemPackage(character);
    for (CharacterEquipmentEntry& entry : character.activeEquipment.entries)
    {
        entry.normalItemIndex.reset();
        if (normalItems == nullptr || entry.serverItemId == 0)
        {
            entry.itemId = 0;
            continue;
        }

        const auto found = std::find_if(
            normalItems->items.begin(),
            normalItems->items.end(),
            [&entry](const CharacterInventoryItem& item)
            {
                return item.serverItemId == entry.serverItemId;
            });
        if (found == normalItems->items.end())
        {
            entry.itemId = 0;
            continue;
        }

        entry.itemId          = found->itemId;
        entry.normalItemIndex = static_cast<std::size_t>(
            std::distance(normalItems->items.begin(), found));
    }
}

} // namespace bahamut::map
