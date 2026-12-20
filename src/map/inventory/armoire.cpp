#include "armoire.h"

#include <algorithm>
#include <array>
#include <utility>

namespace bahamut::map
{
namespace
{

ArmoirePlan refuse(ArmoirePlan plan, ArmoireReason reason)
{
    plan.reason = reason;
    return plan;
}

ArmoirePlan applyPlan(ArmoirePlan plan, const InventoryOperation& operation)
{
    const InventoryOperationResult changes = ApplyInventoryOperations(
        plan.after, plan.after.id, std::array{ operation });
    plan.inventoryError = changes.error;
    if (!changes.Succeeded() || !changes.Changed())
    {
        const ArmoireReason reason = changes.error == InventoryOperationError::Full
                                         ? ArmoireReason::Full
                                     : changes.error == InventoryOperationError::AlreadyHasUnique
                                         ? ArmoireReason::AlreadyHasUnique
                                         : ArmoireReason::Unavailable;
        return refuse(std::move(plan), reason);
    }
    for (const ItemChange& change : changes.stateChanges)
    {
        ItemChange pending = change;
        if (pending.kind == ItemChangeKind::RemoveItem)
        {
            pending.guardItemIdentity         = true;
            pending.unlinkEquipmentReferences = true;
        }
        if (pending.kind == ItemChangeKind::AddItem)
        {
            plan.generatedServerItemId = pending.item.serverItemId;
        }
        plan.changes.push_back(std::move(pending));
    }
    plan.nextItemIdFloor = plan.after.nextGeneratedServerItemIdFloor;
    plan.reason          = ArmoireReason::None;
    plan.planned         = true;
    return plan;
}

} // namespace

std::array<std::uint8_t, 32> BuildArmoireStorageBits(const ArmoireState& saved)
{
    std::array<std::uint8_t, 32> bits{};
    for (const ArmoireEntry& entry : kArmoireCatalog)
    {
        if (saved.storedIds.contains(entry.catalogId))
        {
            bits[entry.storageBit / 8] |= static_cast<std::uint8_t>(1U << (entry.storageBit % 8));
        }
    }
    return bits;
}

ArmoirePlan PlanArmoireStore(
    const CharacterCore& character, const ArmoireState& stored, std::uint32_t catalogId, const ArmoireCatalogItem& catalog)
{
    ArmoirePlan plan;
    plan.after       = character;
    plan.storedAfter = stored;
    if (FindArmoireEntry(catalogId) == nullptr)
    {
        return refuse(std::move(plan), ArmoireReason::InvalidInput);
    }
    if (stored.storedIds.contains(catalogId))
    {
        return refuse(std::move(plan), ArmoireReason::AlreadyStored);
    }
    const CharacterInventoryItem* selected = nullptr;
    std::uint16_t                 slot     = 0;
    for (const CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId != kCharacterItemPackageNormal)
        {
            continue;
        }
        for (std::size_t index = 0; index < package.items.size(); ++index)
        {
            if (package.items[index].itemId != catalogId)
            {
                continue;
            }
            if (selected != nullptr)
            {
                return refuse(std::move(plan), ArmoireReason::AmbiguousInstance);
            }
            selected = &package.items[index];
            slot     = static_cast<std::uint16_t>(index);
        }
    }
    if (selected == nullptr)
    {
        return refuse(std::move(plan), ArmoireReason::NotOwned);
    }
    if (selected->serverItemId == 0 || selected->quantity != 1)
    {
        return refuse(std::move(plan), ArmoireReason::InvalidInput);
    }
    if (std::any_of(character.activeEquipment.entries.begin(), character.activeEquipment.entries.end(), [selected](const CharacterEquipmentEntry& entry)
                    {
                        return entry.serverItemId == selected->serverItemId;
                    }))
    {
        return refuse(std::move(plan), ArmoireReason::Equipped);
    }
    if (selected->dealing.has_value())
    {
        return refuse(std::move(plan), ArmoireReason::Busy);
    }
    const std::uint32_t durability = selected->modifiers.has_value()
                                         ? selected->modifiers->durability
                                         : catalog.durability;
    if (catalog.durability > 0 && durability != catalog.durability)
    {
        return refuse(std::move(plan), ArmoireReason::Condition);
    }
    InventoryOperation operation;
    operation.kind         = InventoryOperationKind::RemoveItemAtSlot;
    operation.packageId    = kCharacterItemPackageNormal;
    operation.slot         = slot;
    operation.serverItemId = selected->serverItemId;
    operation.itemId       = catalogId;
    operation.quantity     = 1;
    operation.quality      = selected->quality;
    plan                   = applyPlan(std::move(plan), operation);
    if (plan.planned)
    {
        // Keep the allocator above the consumed instance for a same-session reclaim.
        plan.nextItemIdFloor                      = std::max(plan.nextItemIdFloor, NextRuntimeServerItemId(character));
        plan.after.nextGeneratedServerItemIdFloor = plan.nextItemIdFloor;
        plan.storedAfter.storedIds.insert(catalogId);
    }
    return plan;
}

ArmoirePlan PlanArmoireRetrieve(
    const CharacterCore& character, const ArmoireState& stored, std::uint32_t catalogId, const ArmoireCatalogItem& catalog)
{
    ArmoirePlan plan;
    plan.after       = character;
    plan.storedAfter = stored;
    if (FindArmoireEntry(catalogId) == nullptr)
    {
        return refuse(std::move(plan), ArmoireReason::InvalidInput);
    }
    if (!stored.storedIds.contains(catalogId))
    {
        return refuse(std::move(plan), ArmoireReason::NotStored);
    }
    InventoryOperation operation;
    operation.kind                  = InventoryOperationKind::AddItem;
    operation.packageId             = kCharacterItemPackageNormal;
    operation.itemId                = catalogId;
    operation.quantity              = 1;
    operation.quality               = 1;
    operation.maxStack              = catalog.maxStack;
    operation.isRare                = catalog.isRare;
    operation.isExclusive           = catalog.isExclusive;
    operation.modifiers             = CharacterItemModifiers{};
    operation.modifiers->durability = catalog.durability;
    plan                            = applyPlan(std::move(plan), operation);
    if (plan.planned)
    {
        plan.storedAfter.storedIds.erase(catalogId);
    }
    return plan;
}

} // namespace bahamut::map
