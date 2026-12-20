#include "repair.h"

#include "equipment.h"
#include "item_package.h"
#include "item_persistence.h"
#include "session_lifecycle.h"

#include "db/database.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

InventoryOperationResult applyInventoryRepairTransactionImpl(
    CharacterCore&                character,
    std::uint32_t                 actorId,
    const InventoryRepairRequest& request,
    CharacterCore*                resourceOwner   = nullptr,
    InventoryOperationResult*     resourceChanges = nullptr)
{
    InventoryOperationResult rejected;
    if (request.targetPackageId != kCharacterItemPackageNormal ||
        request.targetServerItemId == 0 ||
        request.resourceQuantity == 0 ||
        (request.targetPackageId == request.resourcePackageId &&
         request.targetItemId == request.resourceItemId) ||
        request.targetDurability <= request.expectedDurability)
    {
        rejected.error = InventoryOperationError::InvalidRepairTarget;
        return rejected;
    }

    const CharacterItemPackage* targetPackage =
        FindCharacterItemPackage(character, request.targetPackageId);
    if (targetPackage == nullptr)
    {
        rejected.error = InventoryOperationError::MissingItemPackage;
        return rejected;
    }
    if (request.targetSlot >= targetPackage->items.size())
    {
        rejected.error = InventoryOperationError::StaleRepairTarget;
        return rejected;
    }
    const CharacterInventoryItem& target = targetPackage->items[request.targetSlot];
    if (target.serverItemId != request.targetServerItemId ||
        target.itemId != request.targetItemId ||
        !target.modifiers.has_value() ||
        target.modifiers->durability != request.expectedDurability)
    {
        rejected.error = InventoryOperationError::StaleRepairTarget;
        return rejected;
    }

    const CharacterItemPackage* resourcePackage =
        FindCharacterItemPackage(resourceOwner ? *resourceOwner : character, request.resourcePackageId);
    if (resourcePackage == nullptr)
    {
        rejected.error = InventoryOperationError::MissingItemPackage;
        return rejected;
    }
    std::uint64_t availableResource = 0;
    for (const CharacterInventoryItem& item : resourcePackage->items)
    {
        if (item.itemId == request.resourceItemId &&
            item.quality == request.resourceQuality)
        {
            availableResource += item.quantity;
        }
    }
    if (availableResource < request.resourceQuantity)
    {
        rejected.error = InventoryOperationError::InsufficientResource;
        return rejected;
    }

    std::array<InventoryOperation, 2> operations{};
    operations[0].kind               = InventoryOperationKind::UpdateItemDurability;
    operations[0].packageId          = request.targetPackageId;
    operations[0].slot               = request.targetSlot;
    operations[0].serverItemId       = request.targetServerItemId;
    operations[0].itemId             = request.targetItemId;
    operations[0].expectedDurability = request.expectedDurability;
    operations[0].targetDurability   = request.targetDurability;
    operations[1].kind               = InventoryOperationKind::RemoveItem;
    operations[1].packageId          = request.resourcePackageId;
    operations[1].itemId             = request.resourceItemId;
    operations[1].quality            = request.resourceQuality;
    operations[1].quantity           = request.resourceQuantity;
    if (resourceOwner && resourceChanges)
    {
        CharacterCore targetCopy     = character;
        CharacterCore resourceCopy   = *resourceOwner;
        auto          targetResult   = ApplyInventoryOperations(targetCopy, actorId, std::span(operations).first(1));
        auto          resourceResult = ApplyInventoryOperations(resourceCopy, resourceOwner->id, std::span(operations).last(1));
        if (!targetResult.Succeeded() || !resourceResult.Succeeded())
        {
            rejected.error = targetResult.Succeeded() ? resourceResult.error : targetResult.error;
            return rejected;
        }
        character        = std::move(targetCopy);
        *resourceOwner   = std::move(resourceCopy);
        *resourceChanges = std::move(resourceResult);
        return targetResult;
    }
    return ApplyInventoryOperations(character, actorId, operations);
}

void appendRepairChanges(std::vector<ItemChange>& changes, const InventoryOperationResult& transaction)
{
    changes.insert(changes.end(), transaction.stateChanges.begin(), transaction.stateChanges.end());
}

InventoryOperation repairRemoval(std::uint16_t package, std::uint16_t slot, const CharacterInventoryItem& item, std::uint32_t quantity)
{
    InventoryOperation operation;
    operation.kind         = InventoryOperationKind::RemoveItemAtSlot;
    operation.packageId    = package;
    operation.slot         = slot;
    operation.serverItemId = item.serverItemId;
    operation.itemId       = item.itemId;
    operation.quality      = item.quality;
    operation.quantity     = quantity;
    return operation;
}

InventoryOperation repairAddition(std::uint16_t package, CharacterInventoryItem item, const BazaarListingCatalog& catalog)
{
    InventoryOperation operation;
    operation.packageId = package;
    operation.itemId    = item.itemId;
    operation.quality   = item.quality;
    operation.quantity  = item.quantity;
    operation.maxStack  = catalog.maxStack;
    operation.isRare    = catalog.isRare;
    if (item.itemId != kGilItemId || package == kCharacterItemPackageBazaar)
    {
        operation.exactItem = std::move(item);
    }
    return operation;
}

// xivl-client-structs:docs/bazaar-native-wire-contract.md, dealing mode 1.
const CharacterInventoryItem* repairAttachedItem(const CharacterCore& character, std::uint16_t rewardSlot)
{
    const auto* bazaar = FindCharacterItemPackage(character, kCharacterItemPackageBazaar);
    if (!bazaar || rewardSlot >= bazaar->items.size())
    {
        return nullptr;
    }
    const auto& reward = bazaar->items[rewardSlot];
    if (!reward.dealing || reward.dealing->bazaarMode != kBazaarModeRepair || reward.dealing->dealingTag != kBazaarDealingTag ||
        reward.dealing->dealingMode != 1 || reward.dealing->dealingValue != 0 ||
        reward.dealing->dealingAttached2 != 0 || reward.dealing->dealingAttached3 != 0 ||
        (reward.dealing->dealingAttached1 >> 16) != kCharacterItemPackageBazaar)
    {
        return nullptr;
    }
    const auto slot = reward.dealing->dealingAttached1 & 0xffff;
    if (slot >= bazaar->items.size() || slot == rewardSlot)
    {
        return nullptr;
    }
    const auto& target = bazaar->items[slot];
    if (!target.dealing || target.dealing->dealingTag != kBazaarAttachedTag || target.dealing->dealingMode != 0 ||
        target.dealing->bazaarMode != 0 || target.quantity != 1)
    {
        return nullptr;
    }
    return &target;
}

bool damagedPlayerRepairItem(const CharacterInventoryItem& item, const PlayerRepairCatalog& catalog)
{
    // Player repair uses damaged single equipment and its catalog material.
    return item.serverItemId != 0 && item.itemId == catalog.item.itemId && item.quantity == 1 &&
           item.quality != 0 && item.modifiers && catalog.isRepairable && catalog.durability != 0 &&
           catalog.item.normalCategory && catalog.item.maxStack == 1 &&
           item.modifiers->durability < catalog.durability && catalog.materialItemId != 0 && catalog.materialQuantity != 0 &&
           catalog.repairSkill >= ClassId::Crp && catalog.repairSkill <= ClassId::Cul;
}

} // namespace

bool CanPlayerRepair(const CharacterCore& repairer, const PlayerRepairCatalog& catalog)
{
    // Require the active craft class and its catalog repair level.
    return catalog.repairSkill >= ClassId::Crp && catalog.repairSkill <= ClassId::Cul &&
           repairer.parameters.mainSkill == catalog.repairSkill &&
           repairer.classLevels.GetLevelForClassId(catalog.repairSkill).value_or(0) >= catalog.repairLevel;
}

std::uint32_t PlayerRepairCommission(const PlayerRepairCatalog& catalog)
{
    // Direct request UI bands are 100/200/300/400/500 gil.
    const auto level = std::max<std::int32_t>(catalog.equipmentLevel, catalog.repairLevel);
    return 100U * static_cast<std::uint32_t>(std::clamp((std::max(level, 1) - 1) / 10 + 1, 1, 5));
}

BazaarListingPlan PlanBazaarRepairDeal(
    const CharacterCore& requester, std::uint16_t targetSlot, std::uint16_t rewardPackage, std::uint16_t rewardSlot, std::uint32_t rewardQuantity, const PlayerRepairCatalog& targetCatalog, const BazaarListingCatalog& rewardCatalog)
{
    BazaarListingPlan plan;
    plan.error          = "invalid_input";
    const auto* normal  = FindCharacterItemPackage(requester, kCharacterItemPackageNormal);
    const auto* rewards = FindCharacterItemPackage(requester, rewardPackage);
    const auto* bazaar  = FindCharacterItemPackage(requester, kCharacterItemPackageBazaar);
    if (!normal || !rewards || !bazaar || targetSlot >= normal->items.size() || rewardSlot >= rewards->items.size() ||
        (rewardPackage != kCharacterItemPackageNormal && rewardPackage != kCharacterItemPackageCurrencyCrystals))
    {
        return plan;
    }
    const auto target = normal->items[targetSlot];
    const auto reward = rewards->items[rewardSlot];
    if (!damagedPlayerRepairItem(target, targetCatalog) || target.dealing || reward.dealing ||
        target.serverItemId == reward.serverItemId || reward.serverItemId == 0 || reward.quantity < rewardQuantity || rewardQuantity == 0 ||
        rewardCatalog.itemId != reward.itemId || rewardCatalog.maxStack == 0 || rewardQuantity > rewardCatalog.maxStack ||
        targetCatalog.item.isExclusive || rewardCatalog.isExclusive ||
        (rewardPackage == kCharacterItemPackageCurrencyCrystals && (reward.itemId != kGilItemId || reward.quality != 1)) ||
        (rewardPackage == kCharacterItemPackageNormal && !rewardCatalog.normalCategory) ||
        (rewardQuantity != reward.quantity && reward.modifiers) ||
        std::any_of(requester.activeEquipment.entries.begin(), requester.activeEquipment.entries.end(), [&](const auto& entry)
                    {
                        return entry.serverItemId == target.serverItemId || entry.serverItemId == reward.serverItemId;
                    }))
    {
        plan.error = reward.quantity < rewardQuantity ? "insufficient_gil" : "ineligible";
        return plan;
    }
    if (bazaar->items.size() + 2 > GetCharacterItemPackageCapacity(kCharacterItemPackageBazaar).value_or(0))
    {
        plan.error = "bazaar_full";
        return plan;
    }
    plan.copy   = requester;
    plan.before = requester;
    // Reserve a fresh split identity without relying on currency stack merging.
    auto offered = reward;
    if (rewardQuantity != reward.quantity)
    {
        offered.serverItemId = NextRuntimeServerItemId(plan.copy);
        if (offered.serverItemId == std::numeric_limits<std::uint64_t>::max())
        {
            return plan;
        }
        plan.copy.nextGeneratedServerItemIdFloor = offered.serverItemId + 1;
    }
    offered.quantity            = rewardQuantity;
    const auto rewardBazaarSlot = static_cast<std::uint16_t>(bazaar->items.size());
    const auto targetBazaarSlot = static_cast<std::uint16_t>(rewardBazaarSlot + 1);
    offered.dealing             = CharacterItemDealing{ 0, 1, (std::uint32_t(kCharacterItemPackageBazaar) << 16) | targetBazaarSlot, 0, 0, kBazaarDealingTag, kBazaarModeRepair };
    auto attached               = target;
    attached.dealing            = CharacterItemDealing{ 0, 0, 0, 0, 0, kBazaarAttachedTag, 0 };
    // Remove higher Normal slots first so each exact source still resolves.
    std::array removals = { repairRemoval(kCharacterItemPackageNormal, targetSlot, target, 1),
                            repairRemoval(rewardPackage, rewardSlot, reward, rewardQuantity) };
    if (removals[0].packageId == removals[1].packageId && removals[0].slot < removals[1].slot)
    {
        std::swap(removals[0], removals[1]);
    }
    auto removed = ApplyInventoryOperations(plan.copy, requester.id, removals);
    if (!removed.Succeeded())
    {
        return plan;
    }
    appendRepairChanges(plan.changes, removed);
    const std::array additions = { repairAddition(kCharacterItemPackageBazaar, offered, rewardCatalog),
                                   repairAddition(kCharacterItemPackageBazaar, attached, targetCatalog.item) };
    auto             added     = ApplyInventoryOperations(plan.copy, requester.id, additions);
    const auto*      posted    = FindCharacterItemPackage(plan.copy, kCharacterItemPackageBazaar);
    if (!added.Succeeded() || !posted || posted->items.size() != targetBazaarSlot + 1U ||
        posted->items[rewardBazaarSlot].serverItemId != offered.serverItemId || posted->items[targetBazaarSlot].serverItemId != target.serverItemId)
    {
        return plan;
    }
    for (const auto& change : added.stateChanges)
    {
        auto operation = change;
        if (operation.item.serverItemId == offered.serverItemId && offered.serverItemId != reward.serverItemId)
        {
            operation.kind = ItemChangeKind::AddItem;
        }
        plan.changes.push_back(std::move(operation));
    }
    plan.insertDealing   = std::pair{ offered.serverItemId, *offered.dealing };
    plan.attachedDealing = std::pair{ attached.serverItemId, *attached.dealing };
    plan.error.clear();
    return plan;
}

BazaarListingPlan PlanBazaarRepairUndeal(
    const CharacterCore& requester, std::uint16_t rewardSlot, const BazaarListingCatalog& targetCatalog, const BazaarListingCatalog& rewardCatalog)
{
    BazaarListingPlan plan;
    plan.error           = "invalid_listing";
    const auto* selected = repairAttachedItem(requester, rewardSlot);
    if (!selected)
    {
        return plan;
    }
    const auto* bazaar = FindCharacterItemPackage(requester, kCharacterItemPackageBazaar);
    auto        reward = bazaar->items[rewardSlot];
    auto        target = *selected;
    if (target.serverItemId == 0 || target.itemId != targetCatalog.itemId || reward.itemId != rewardCatalog.itemId)
    {
        return plan;
    }
    const auto targetSlot = static_cast<std::uint16_t>(reward.dealing->dealingAttached1 & 0xffff);
    reward.dealing.reset();
    target.dealing.reset();
    plan.copy           = requester;
    plan.before         = requester;
    std::array removals = { repairRemoval(kCharacterItemPackageBazaar, rewardSlot, reward, reward.quantity),
                            repairRemoval(kCharacterItemPackageBazaar, targetSlot, target, 1) };
    if (removals[0].slot < removals[1].slot)
    {
        std::swap(removals[0], removals[1]);
    }
    const auto       removed   = ApplyInventoryOperations(plan.copy, requester.id, removals);
    const std::array additions = { repairAddition(reward.itemId == kGilItemId ? kCharacterItemPackageCurrencyCrystals : kCharacterItemPackageNormal, reward, rewardCatalog),
                                   repairAddition(kCharacterItemPackageNormal, target, targetCatalog) };
    const auto       added     = ApplyInventoryOperations(plan.copy, requester.id, additions);
    if (!removed.Succeeded() || !added.Succeeded() || !RefreshBazaarRepairLinks(plan.copy, requester))
    {
        plan.error = "normal_full";
        return plan;
    }
    const auto* restored = FindCharacterItemPackage(plan.copy, kCharacterItemPackageNormal);
    if (!restored || std::none_of(restored->items.begin(), restored->items.end(), [&](const auto& item)
                                  {
                                      return item.serverItemId == target.serverItemId && item.itemId == target.itemId;
                                  }))
    {
        return plan;
    }
    appendRepairChanges(plan.changes, removed);
    appendRepairChanges(plan.changes, added);
    plan.deleteDealingFor         = reward.serverItemId;
    plan.deleteAttachedDealingFor = target.serverItemId;
    plan.error.clear();
    return plan;
}

PlayerRepairPlan PlanBazaarRepairPurchase(
    const CharacterCore& requester, const CharacterCore& repairer, std::uint16_t rewardSlot, const PlayerRepairCatalog& targetCatalog, const BazaarListingCatalog& rewardCatalog)
{
    PlayerRepairPlan plan;
    plan.error         = "ineligible";
    const auto* target = repairAttachedItem(requester, rewardSlot);
    if (requester.id == repairer.id || !target || !damagedPlayerRepairItem(*target, targetCatalog) || !CanPlayerRepair(repairer, targetCatalog))
    {
        return plan;
    }
    const auto  targetId = target->serverItemId;
    const auto* bazaar   = FindCharacterItemPackage(requester, kCharacterItemPackageBazaar);
    auto        reward   = bazaar->items[rewardSlot];
    if (reward.itemId != rewardCatalog.itemId || rewardCatalog.maxStack == 0 || rewardCatalog.isExclusive)
    {
        return plan;
    }
    const auto targetSlot     = static_cast<std::uint16_t>(reward.dealing->dealingAttached1 & 0xffff);
    auto       restoredTarget = *target;
    restoredTarget.dealing.reset();
    auto& bazaarTransaction        = plan.transaction;
    bazaarTransaction.buyerBefore  = repairer;
    bazaarTransaction.sellerBefore = requester;
    bazaarTransaction.buyerAfter   = repairer;
    bazaarTransaction.sellerAfter  = requester;
    auto&      seller              = bazaarTransaction.sellerAfter;
    std::array removals            = { repairRemoval(kCharacterItemPackageBazaar, rewardSlot, reward, reward.quantity),
                                       repairRemoval(kCharacterItemPackageBazaar, targetSlot, *target, 1) };
    if (removals[0].slot < removals[1].slot)
    {
        std::swap(removals[0], removals[1]);
    }
    const auto removed  = ApplyInventoryOperations(seller, requester.id, removals);
    const auto attached = ApplyInventoryOperations(seller, requester.id, std::array{ repairAddition(kCharacterItemPackageNormal, restoredTarget, targetCatalog.item) });
    if (!removed.Succeeded() || !attached.Succeeded() || !RefreshBazaarRepairLinks(seller, requester))
    {
        plan.error = "normal_full";
        return plan;
    }
    appendRepairChanges(bazaarTransaction.sellerChanges, removed);
    appendRepairChanges(bazaarTransaction.sellerChanges, attached);
    const auto             rewardPackage = reward.itemId == kGilItemId ? kCharacterItemPackageCurrencyCrystals : kCharacterItemPackageNormal;
    const auto*            normal        = FindCharacterItemPackage(seller, kCharacterItemPackageNormal);
    const auto             targetFound   = std::find_if(normal->items.begin(), normal->items.end(), [&](const auto& item)
                                                        {
                                              return item.serverItemId == targetId;
                                                        });
    InventoryRepairRequest repair;
    repair.targetPackageId    = kCharacterItemPackageNormal;
    repair.targetSlot         = static_cast<std::uint16_t>(targetFound - normal->items.begin());
    repair.targetServerItemId = targetId;
    repair.targetItemId       = target->itemId;
    repair.expectedDurability = target->modifiers->durability;
    // Successful player repair restores the catalog maximum.
    repair.targetDurability  = targetCatalog.durability;
    repair.resourcePackageId = kCharacterItemPackageNormal;
    repair.resourceItemId    = targetCatalog.materialItemId;
    repair.resourceQuality   = 1;
    repair.resourceQuantity  = targetCatalog.materialQuantity;
    InventoryOperationResult resourceChanges;
    const auto               repaired = ApplyInventoryRepairTransaction(seller, requester.id, repair, bazaarTransaction.buyerAfter, resourceChanges);
    if (!repaired.Succeeded())
    {
        plan.error = "insufficient_material";
        return plan;
    }
    appendRepairChanges(bazaarTransaction.buyerChanges, resourceChanges);
    reward.dealing.reset();
    // The reward reaches the repairer with no spiritbond.
    const bool bonded = reward.modifiers && reward.modifiers->spiritbind != 0;
    if (bonded)
    {
        reward.modifiers->spiritbind = 0;
    }
    const std::array buyerChanges = { repairAddition(rewardPackage, reward, rewardCatalog) };
    const auto       paid         = ApplyInventoryOperations(bazaarTransaction.buyerAfter, repairer.id, buyerChanges);
    if (!paid.Succeeded())
    {
        plan.error = "reward_full";
        return plan;
    }
    appendRepairChanges(bazaarTransaction.buyerChanges, paid);
    if (bonded)
    {
        for (const auto& change : paid.stateChanges)
        {
            if (change.kind == ItemChangeKind::AttachItem)
            {
                bazaarTransaction.buyerChanges.push_back(MakeAttachedBondReset(change));
            }
        }
    }
    appendRepairChanges(bazaarTransaction.sellerChanges, repaired);
    bazaarTransaction.listingInstanceId      = reward.serverItemId;
    bazaarTransaction.quantity               = reward.quantity;
    bazaarTransaction.repairTargetInstanceId = targetId;
    bazaarTransaction.repairSkill            = targetCatalog.repairSkill;
    bazaarTransaction.repairLevel            = targetCatalog.repairLevel;
    plan.error.clear();
    return plan;
}

EquippedRepairPlan PlanEquippedRepair(
    const CharacterCore& requester, const CharacterCore& repairer, std::span<const EquippedRepairTarget> targets)
{
    EquippedRepairPlan plan;
    plan.error = "invalid_input";
    if (requester.id == 0 || repairer.id == 0 || requester.id == repairer.id || targets.empty())
    {
        return plan;
    }
    const auto gilBalance = [](const CharacterCore& character) -> std::optional<std::uint32_t>
    {
        const auto* currency = FindCharacterItemPackage(character, kCharacterItemPackageCurrencyCrystals);
        if (!currency)
        {
            return std::nullopt;
        }
        std::uint64_t amount = 0;
        for (const auto& row : currency->items)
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
        return static_cast<std::uint32_t>(amount);
    };
    plan.requesterBefore                               = requester;
    plan.repairerBefore                                = repairer;
    plan.requesterAfter                                = requester;
    plan.repairerAfter                                 = repairer;
    const auto reserved                                = std::max(requester.nextGeneratedServerItemIdFloor, repairer.nextGeneratedServerItemIdFloor);
    plan.requesterAfter.nextGeneratedServerItemIdFloor = reserved;
    plan.repairerAfter.nextGeneratedServerItemIdFloor  = reserved;
    std::string firstRefusal;
    const auto  refuse = [&](std::string_view error)
    {
        if (firstRefusal.empty())
        {
            firstRefusal = error;
        }
    };
    for (const auto& target : targets)
    {
        const auto& equipped = plan.requesterAfter.activeEquipment.entries;
        const auto  entry    = std::find_if(equipped.begin(), equipped.end(), [&](const CharacterEquipmentEntry& candidate)
                                            {
                                            return candidate.equipSlot == target.equipSlot && candidate.serverItemId != 0;
                                            });
        const auto* normal   = FindCharacterItemPackage(plan.requesterAfter, kCharacterItemPackageNormal);
        if (entry == equipped.end() || !normal)
        {
            refuse("not_equipped");
            continue;
        }
        const auto item = std::find_if(normal->items.begin(), normal->items.end(), [&](const CharacterInventoryItem& candidate)
                                       {
                                           return candidate.serverItemId == entry->serverItemId;
                                       });
        if (item == normal->items.end() || item->itemId != entry->itemId)
        {
            refuse("not_equipped");
            continue;
        }
        if (item->modifiers && target.catalog.durability != 0 && item->modifiers->durability >= target.catalog.durability)
        {
            refuse("full_condition");
            continue;
        }
        if (!damagedPlayerRepairItem(*item, target.catalog))
        {
            refuse("not_repairable");
            continue;
        }
        if (!CanPlayerRepair(repairer, target.catalog))
        {
            refuse("cannot_repair");
            continue;
        }
        const auto fee          = PlayerRepairCommission(target.catalog);
        const auto requesterGil = gilBalance(plan.requesterAfter);
        const auto repairerGil  = gilBalance(plan.repairerAfter);
        if (!requesterGil || *requesterGil < fee)
        {
            refuse("insufficient_gil");
            continue;
        }
        if (!repairerGil || *repairerGil > std::numeric_limits<std::uint32_t>::max() - fee)
        {
            refuse("fee_full");
            continue;
        }
        auto                   requesterCopy = plan.requesterAfter;
        auto                   repairerCopy  = plan.repairerAfter;
        InventoryRepairRequest repair;
        repair.targetPackageId    = kCharacterItemPackageNormal;
        repair.targetSlot         = static_cast<std::uint16_t>(item - normal->items.begin());
        repair.targetServerItemId = item->serverItemId;
        repair.targetItemId       = item->itemId;
        repair.expectedDurability = item->modifiers->durability;
        // A requested repair restores the catalog maximum, like the bazaar repair.
        repair.targetDurability  = target.catalog.durability;
        repair.resourcePackageId = kCharacterItemPackageNormal;
        repair.resourceItemId    = target.catalog.materialItemId;
        repair.resourceQuality   = 1;
        repair.resourceQuantity  = target.catalog.materialQuantity;
        const auto repairedId    = item->serverItemId;
        const auto repaired      = ApplyInventoryRepairTransaction(requesterCopy, requester.id, repair);
        if (!repaired.Succeeded())
        {
            refuse(repaired.error == InventoryOperationError::InsufficientResource ? "insufficient_material" : "not_repairable");
            continue;
        }
        InventoryOperation debit;
        debit.kind                                  = InventoryOperationKind::RemoveItem;
        debit.packageId                             = kCharacterItemPackageCurrencyCrystals;
        debit.itemId                                = kGilItemId;
        debit.quality                               = 1;
        debit.quantity                              = fee;
        const auto paid                             = ApplyInventoryOperations(requesterCopy, requester.id, std::array{ debit });
        debit.kind                                  = InventoryOperationKind::AddItem;
        debit.maxStack                              = std::numeric_limits<std::uint32_t>::max();
        repairerCopy.nextGeneratedServerItemIdFloor = std::max(repairerCopy.nextGeneratedServerItemIdFloor, requesterCopy.nextGeneratedServerItemIdFloor);
        const auto received                         = ApplyInventoryOperations(repairerCopy, repairer.id, std::array{ debit });
        if (!paid.Succeeded() || !received.Succeeded())
        {
            refuse(paid.Succeeded() ? "fee_full" : "insufficient_gil");
            continue;
        }
        requesterCopy.nextGeneratedServerItemIdFloor = std::max(requesterCopy.nextGeneratedServerItemIdFloor, repairerCopy.nextGeneratedServerItemIdFloor);
        plan.requesterAfter                          = std::move(requesterCopy);
        plan.repairerAfter                           = std::move(repairerCopy);
        appendRepairChanges(plan.requesterChanges, repaired);
        appendRepairChanges(plan.requesterChanges, paid);
        appendRepairChanges(plan.repairerChanges, received);
        plan.repairedInstanceIds.push_back(repairedId);
        plan.repairedEquipSlots.push_back(target.equipSlot);
        plan.repairLevels.push_back(target.catalog.repairLevel);
        plan.repairSkill = target.catalog.repairSkill;
        plan.repairLevel = std::max(plan.repairLevel, target.catalog.repairLevel);
    }
    if (plan.repairedInstanceIds.empty())
    {
        plan.error = firstRefusal.empty() ? "nothing_to_repair" : firstRefusal;
        return plan;
    }
    RefreshEquipmentItemReferences(plan.requesterAfter);
    plan.error.clear();
    return plan;
}

InventorySaveResult SaveEquippedRepair(const EquippedRepairPlan& plan, const CharacterExperienceProgress* experience)
{
    const auto requesterId = plan.requesterBefore.id;
    const auto repairerId  = plan.repairerBefore.id;
    if (!plan.Succeeded() || requesterId == 0 || repairerId == 0 || requesterId == repairerId ||
        plan.repairedInstanceIds.empty() || plan.repairedEquipSlots.size() != plan.repairedInstanceIds.size() ||
        plan.repairSkill < ClassId::Crp || plan.repairSkill > ClassId::Cul)
    {
        return InventorySaveResult::NotSaved;
    }
    const auto work = [&]() -> CharacterSaveResult
    {
        // Fence the active craft class and level and the worn items under the
        // same locks as condition, material and fee.
        auto repairer  = LoadCharacterCore(repairerId);
        auto requester = LoadCharacterCore(requesterId);
        if (!repairer.Succeeded() || !requester.Succeeded() || repairer.character->parameters.mainSkill != plan.repairSkill ||
            repairer.character->classLevels.GetLevelForClassId(plan.repairSkill).value_or(0) < plan.repairLevel)
        {
            throw TransactionAbort{};
        }
        const auto& worn = requester.character->activeEquipment.entries;
        // The item must still be worn in the slot it was planned for.
        for (std::size_t i = 0; i < plan.repairedInstanceIds.size(); ++i)
        {
            if (std::none_of(worn.begin(), worn.end(), [&](const CharacterEquipmentEntry& entry)
                             {
                                 return entry.serverItemId == plan.repairedInstanceIds[i] && entry.equipSlot == plan.repairedEquipSlots[i];
                             }))
            {
                throw TransactionAbort{};
            }
        }
        const auto written = WriteItemTransferInCurrentTransaction({ requesterId, plan.requesterChanges }, { repairerId, plan.repairerChanges });
        if (!written.Succeeded() || experience == nullptr)
        {
            return written;
        }
        return SaveExperienceProgressInCurrentTransaction(std::span{ experience, std::size_t{ 1 } });
    };
    return RunTwoCharacterTransaction(requesterId, repairerId, work).outcome;
}

InventoryOperationResult ApplyInventoryRepairTransaction(
    CharacterCore&                character,
    std::uint32_t                 actorId,
    const InventoryRepairRequest& request)
{
    return applyInventoryRepairTransactionImpl(character, actorId, request);
}

InventoryOperationResult ApplyInventoryRepairTransaction(
    CharacterCore& targetOwner, std::uint32_t actorId, const InventoryRepairRequest& request, CharacterCore& resourceOwner, InventoryOperationResult& resourceChanges)
{
    resourceChanges = {};
    if (&targetOwner == &resourceOwner || targetOwner.id == resourceOwner.id)
    {
        InventoryOperationResult refused;
        refused.error = InventoryOperationError::InvalidRepairTarget;
        return refused;
    }
    return applyInventoryRepairTransactionImpl(targetOwner, actorId, request, &resourceOwner, &resourceChanges);
}

bool MatchesNpcRepairQuote(const CharacterCore& character, const NpcRepairQuote& quote)
{
    if (quote.packageId != kCharacterItemPackageNormal || quote.serverItemId == 0 ||
        quote.quantity == 0 || quote.classId == kNoClassId ||
        character.parameters.mainSkill != quote.classId || character.activeEquipment.classId != quote.classId)
    {
        return false;
    }
    const auto* package = FindCharacterItemPackage(character, quote.packageId);
    if (package == nullptr || quote.slot >= package->items.size())
    {
        return false;
    }
    const auto& item = package->items[quote.slot];
    return item.serverItemId == quote.serverItemId && item.itemId == quote.itemId &&
           item.quantity == quote.quantity && item.quality == quote.quality && item.modifiers &&
           item.modifiers->durability == quote.expectedDurability &&
           std::any_of(character.activeEquipment.entries.begin(), character.activeEquipment.entries.end(), [&](const CharacterEquipmentEntry& entry)
                       {
                           return entry.equipSlot == quote.equipSlot && entry.serverItemId == quote.serverItemId &&
                                  entry.itemId == quote.itemId;
                       });
}

InventoryOperationResult ApplyNpcRepairTransaction(
    CharacterCore& character, std::uint32_t actorId, std::span<const NpcRepairQuote> quotes)
{
    InventoryOperationResult        rejected;
    std::vector<InventoryOperation> operations;
    std::uint64_t                   gil = 0;
    for (const NpcRepairQuote& quote : quotes)
    {
        InventoryOperation update;
        update.kind               = InventoryOperationKind::UpdateItemDurability;
        update.packageId          = quote.packageId;
        update.slot               = quote.slot;
        update.serverItemId       = quote.serverItemId;
        update.itemId             = quote.itemId;
        update.expectedDurability = quote.expectedDurability;
        update.targetDurability   = quote.targetDurability;
        operations.push_back(std::move(update));
        gil += quote.gil;
    }
    if (operations.empty() || gil == 0 || gil > std::numeric_limits<std::uint32_t>::max())
    {
        rejected.error = InventoryOperationError::InvalidRepairTarget;
        return rejected;
    }

    // RemoveItem ignores a short stack, so the funds check comes first.
    const auto*   currency  = FindCharacterItemPackage(character, kCharacterItemPackageCurrencyCrystals);
    std::uint64_t available = 0;
    if (currency != nullptr)
    {
        for (const CharacterInventoryItem& item : currency->items)
        {
            if (item.itemId == kGilItemId && item.quality == 1)
            {
                available += item.quantity;
            }
        }
    }
    if (available < gil)
    {
        rejected.error = InventoryOperationError::InsufficientResource;
        return rejected;
    }

    InventoryOperation debit;
    debit.kind      = InventoryOperationKind::RemoveItem;
    debit.packageId = kCharacterItemPackageCurrencyCrystals;
    debit.itemId    = kGilItemId;
    debit.quality   = 1;
    debit.quantity  = static_cast<std::uint32_t>(gil);
    operations.push_back(std::move(debit));
    return ApplyInventoryOperations(character, actorId, operations);
}

NpcRepairRepositoryResult SaveNpcRepairForGil(
    std::uint32_t characterId, std::uint32_t actorId, std::span<const NpcRepairQuote> quotes, std::span<const NpcRepairCatalog> catalogs)
{
    NpcRepairRepositoryResult result;
    bool                      valid = !quotes.empty() && quotes.size() == catalogs.size();
    for (std::size_t index = 0; valid && index < quotes.size(); ++index)
    {
        const NpcRepairQuote&   quote   = quotes[index];
        const NpcRepairCatalog& catalog = catalogs[index];
        valid                           = catalog.itemId == quote.itemId && catalog.isRepairable && catalog.equipmentLevel >= 0 &&
                                          catalog.durability != 0 && quote.targetDurability == catalog.durability &&
                                          quote.expectedDurability < catalog.durability && quote.gil == NpcRepairPrice(catalog.equipmentLevel);
    }
    if (!valid)
    {
        result.error = InventoryOperationError::InvalidRepairTarget;
        return result;
    }
    // The body records the refusal in `result`; the save result only aborts the transaction.
    const CharacterSaveResult        refused{ CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "npc repair refused" }, 0 };
    const CharacterTransactionResult saved = RunCharacterTransaction(
        characterId,
        [&]() -> CharacterSaveResult
        {
            auto loaded = LoadCharacterCore(characterId);
            if (!loaded.Succeeded())
            {
                result.repositoryError = loaded.error;
                return refused;
            }
            CharacterCore copy = std::move(*loaded.character);
            if (!std::ranges::all_of(quotes, [&](const NpcRepairQuote& quote)
                                     {
                                         return MatchesNpcRepairQuote(copy, quote);
                                     }))
            {
                result.error = InventoryOperationError::StaleRepairTarget;
                return refused;
            }
            auto plan = ApplyNpcRepairTransaction(copy, actorId, quotes);
            if (!plan.Succeeded())
            {
                result.error = plan.error;
                return refused;
            }
            const auto equipment = BuildEquipmentChangeUpdatePlan(actorId, copy.activeEquipment.entries);
            if (!equipment.Succeeded() || plan.clientSends.empty())
            {
                result.error = InventoryOperationError::PacketBuildFailed;
                return refused;
            }
            auto destination = plan.clientSends.end() - 1;
            for (const auto& entry : equipment.entries)
            {
                if (entry.packet)
                {
                    destination = plan.clientSends.insert(destination, *entry.packet) + 1;
                }
            }
            for (const NpcRepairQuote& quote : quotes)
            {
                auto row = db::PreparedStmt(std::string(kUpdateNpcRepairDurabilitySql),
                                            quote.targetDurability,
                                            characterId,
                                            quote.packageId,
                                            quote.slot,
                                            quote.serverItemId,
                                            quote.itemId,
                                            quote.quantity,
                                            quote.quality,
                                            quote.equipSlot,
                                            ClassIdValue<std::uint16_t>(quote.classId),
                                            ClassIdValue<std::uint8_t>(quote.classId),
                                            quote.expectedDurability);
                if (!row || row->RowsAffected() != 1)
                {
                    result.repositoryError = CharacterRepositoryError::TransactionFailed;
                    return refused;
                }
            }
            for (const auto& change : plan.stateChanges)
            {
                if (change.kind != ItemChangeKind::UpdateItemDurability &&
                    !ExecuteItemChangeStatements(characterId, change).Succeeded())
                {
                    result.repositoryError = CharacterRepositoryError::TransactionFailed;
                    return refused;
                }
            }
            result.character   = std::move(copy);
            result.clientSends = std::move(plan.clientSends);
            return {};
        });
    result.resultCode = saved.outcome;
    if (saved.outcome != InventorySaveResult::Saved)
    {
        result.character.reset();
        result.clientSends.clear();
        if (result.error == InventoryOperationError::None && result.repositoryError == CharacterRepositoryError::None)
        {
            result.repositoryError = saved.save.error == CharacterRepositoryError::None ? CharacterRepositoryError::TransactionFailed : saved.save.error;
        }
    }
    return result;
}

} // namespace bahamut::map
