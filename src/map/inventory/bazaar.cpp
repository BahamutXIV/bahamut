#include "bazaar.h"

#include "item_operations.h"
#include "item_package.h"
#include "item_persistence.h"
#include "retainer_storage.h"

#include "db/database.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/inventory_remove.h"
#include "retainer_meeting.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

bool RefreshBazaarRepairLinks(CharacterCore& copy, const CharacterCore& previous)
{
    auto*       after  = FindCharacterItemPackage(copy, kCharacterItemPackageBazaar);
    const auto* before = FindCharacterItemPackage(previous, kCharacterItemPackageBazaar);
    if (!after || !before)
    {
        return false;
    }
    for (auto& reward : after->items)
    {
        if (!reward.dealing || reward.dealing->bazaarMode != kBazaarModeRepair || reward.dealing->dealingMode != 1)
        {
            continue;
        }
        const auto old = std::find_if(before->items.begin(), before->items.end(), [&](const auto& item)
                                      {
                                          return item.serverItemId == reward.serverItemId;
                                      });
        if (old == before->items.end())
        {
            continue;
        }
        const auto slot = old->dealing->dealingAttached1 & 0xffff;
        if (slot >= before->items.size())
        {
            return false;
        }
        const auto target = std::find_if(after->items.begin(), after->items.end(), [&](const auto& item)
                                         {
                                             return item.serverItemId == before->items[slot].serverItemId;
                                         });
        if (target == after->items.end())
        {
            return false;
        }
        reward.dealing->dealingAttached1 = (std::uint32_t(kCharacterItemPackageBazaar) << 16) | static_cast<std::uint32_t>(target - after->items.begin());
    }
    return true;
}

namespace
{

bool writeRepairLinkChanges(const CharacterCore& copy, const CharacterCore& previous)
{
    const auto* after  = FindCharacterItemPackage(copy, kCharacterItemPackageBazaar);
    const auto* before = FindCharacterItemPackage(previous, kCharacterItemPackageBazaar);
    if (!after || !before)
    {
        return false;
    }
    for (const auto& item : after->items)
    {
        if (!item.dealing || item.dealing->bazaarMode != kBazaarModeRepair || item.dealing->dealingMode != 1)
        {
            continue;
        }
        const auto old = std::find_if(before->items.begin(), before->items.end(), [&](const auto& value)
                                      {
                                          return value.serverItemId == item.serverItemId;
                                      });
        if (old != before->items.end() && old->dealing && old->dealing->dealingAttached1 != item.dealing->dealingAttached1)
        {
            auto updated = db::PreparedStmt("UPDATE item_instance_dealing SET dealing_attached1=? WHERE item_instance_id=? AND dealing_attached1=?",
                                            item.dealing->dealingAttached1,
                                            item.serverItemId,
                                            old->dealing->dealingAttached1);
            if (!updated || updated->RowsAffected() != 1)
            {
                return false;
            }
        }
    }
    return true;
}

const std::string kBazaarOwnedItemsSql =
    "SELECT inventory.item_package,inventory.slot," + std::string(kRawItemProjection) +
    " FROM chara_inventory AS inventory INNER JOIN item_instances AS item ON item.id=inventory.item_instance_id" +
    std::string(kRawItemJoins) +
    "WHERE inventory.character_id=? AND inventory.item_package IN (0,7,99) ORDER BY item.id FOR UPDATE";

constexpr std::string_view kBazaarInsertDealingSql =
    "INSERT INTO item_instance_dealing (item_instance_id,dealing_value,dealing_mode,dealing_attached1,"
    "dealing_attached2,dealing_attached3,dealing_tag,bazaar_mode) VALUES (?,?,?,?,?,?,?,?)";
constexpr std::string_view kBazaarDeleteDealingSql = "DELETE FROM item_instance_dealing WHERE item_instance_id=?";

bool bazaarPackage(std::uint16_t package)
{
    return package == kCharacterItemPackageNormal || package == kCharacterItemPackageBazaar || package == kCharacterItemPackageCurrencyCrystals;
}

std::vector<BazaarPurchaseRawItem> readBazaarOwnedItems(std::uint32_t id)
{
    auto rows = db::PreparedStmt(kBazaarOwnedItemsSql, id);
    if (!rows || rows->Type() != db::ResultSetType::Select)
    {
        throw TransactionAbort{};
    }
    std::vector<BazaarPurchaseRawItem> result;
    while (rows->Next())
    {
        auto raw = ReadRawItem(*rows);
        result.push_back({ id, rows->Get<std::uint16_t>("item_package"), rows->Get<std::uint16_t>("slot"), raw.item, raw.catalogDurability, raw.maxStack, raw.isExclusive });
    }
    return result;
}

bool bazaarCoreMatches(const CharacterCore& core, const std::vector<BazaarPurchaseRawItem>& image)
{
    std::size_t count = 0;
    for (const auto& package : core.itemPackages)
    {
        if (!bazaarPackage(package.packageId))
        {
            continue;
        }
        for (std::size_t slot = 0; slot < package.items.size(); ++slot)
        {
            ++count;
            const auto found = std::find_if(image.begin(), image.end(), [&](const auto& raw)
                                            {
                                                return raw.ownerId == core.id && raw.packageId == package.packageId && raw.slot == slot;
                                            });
            if (found == image.end())
            {
                return false;
            }
            auto effective = found->item;
            if (!effective.modifiers && found->catalogDurability != 0)
            {
                CharacterItemModifiers modifiers;
                modifiers.durability = found->catalogDurability;
                effective.modifiers  = modifiers;
            }
            const auto& expected = package.items[slot];
            if (expected.serverItemId != effective.serverItemId || expected.quantity != effective.quantity || !SameItemMetadata(expected, effective))
            {
                return false;
            }
        }
    }
    return count == static_cast<std::size_t>(std::count_if(image.begin(), image.end(), [&](const auto& raw)
                                                           {
                                                               return raw.ownerId == core.id;
                                                           }));
}

// chara_inventory has no global instance key, so a second owner of a read row
// would not show in either participant's rows.
bool instancesHaveOneOwner(const std::vector<BazaarPurchaseRawItem>& owned)
{
    for (const auto& raw : owned)
    {
        auto rows = db::PreparedStmt(kItemInstanceSql, raw.item.serverItemId);
        if (!rows || rows->Type() != db::ResultSetType::Select)
        {
            throw TransactionAbort{};
        }
        if (!rows->Next() || rows->IsNull("owner_id") || rows->Get<std::uint32_t>("owner_id") != raw.ownerId || rows->Next())
        {
            return false;
        }
    }
    return true;
}

} // namespace

InventorySaveResult SaveBazaarPurchase(BazaarPurchaseTransaction& bazaarTransaction)
{
    const auto buyerId  = bazaarTransaction.buyerBefore.id;
    const auto sellerId = bazaarTransaction.sellerBefore.id;
    if (buyerId == 0 || sellerId == 0 || buyerId == sellerId || bazaarTransaction.buyerAfter.id != buyerId ||
        bazaarTransaction.sellerAfter.id != sellerId || bazaarTransaction.quantity == 0)
    {
        return InventorySaveResult::NotSaved;
    }
    const auto readBoth = [&]
    {
        auto       rows = readBazaarOwnedItems(std::min(buyerId, sellerId));
        const auto more = readBazaarOwnedItems(std::max(buyerId, sellerId));
        rows.insert(rows.end(), more.begin(), more.end());
        return rows;
    };
    const auto work = [&]() -> CharacterSaveResult
    {
        const auto owned = readBoth();
        if (!bazaarCoreMatches(bazaarTransaction.buyerBefore, owned) || !bazaarCoreMatches(bazaarTransaction.sellerBefore, owned))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        const auto listing = std::find_if(owned.begin(), owned.end(), [&](const auto& raw)
                                          {
                                              return raw.ownerId == sellerId && raw.packageId == kCharacterItemPackageBazaar && raw.item.serverItemId == bazaarTransaction.listingInstanceId;
                                          });
        if (listing == owned.end() || !listing->item.dealing || listing->maxStack == 0 || listing->isExclusive || listing->item.quantity > listing->maxStack || bazaarTransaction.quantity > listing->item.quantity)
        {
            throw TransactionAbort{};
        }
        const auto&         deal        = *listing->item.dealing;
        const std::uint64_t listedTotal = deal.bazaarMode == kBazaarModeLot ? std::uint64_t(deal.dealingAttached2) : std::uint64_t(deal.dealingAttached2) * bazaarTransaction.quantity;
        if (bazaarTransaction.repairTargetInstanceId == 0 && ((deal.bazaarMode != kBazaarModeSingle && deal.bazaarMode != kBazaarModeStack && deal.bazaarMode != kBazaarModeLot) ||
                                                              deal.dealingTag != kBazaarDealingTag || deal.dealingMode != kBazaarDealingMode ||
                                                              deal.dealingValue != 0 || deal.dealingAttached1 != 0 || deal.dealingAttached3 != 0 ||
                                                              (deal.bazaarMode == kBazaarModeSingle && (bazaarTransaction.quantity != 1 || listing->item.quantity != 1)) ||
                                                              (deal.bazaarMode == kBazaarModeLot && bazaarTransaction.quantity != listing->item.quantity) ||
                                                              listedTotal != bazaarTransaction.total || bazaarTransaction.total > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())))
        {
            throw TransactionAbort{};
        }
        if (bazaarTransaction.repairTargetInstanceId != 0)
        {
            // Fence the active crafting class and level under the same locks
            // as condition, material and reward.
            auto loaded = LoadCharacterCore(buyerId);
            if (!loaded.Succeeded() || loaded.character->parameters.mainSkill != bazaarTransaction.repairSkill ||
                bazaarTransaction.repairSkill < ClassId::Crp || bazaarTransaction.repairSkill > ClassId::Cul ||
                loaded.character->classLevels.GetLevelForClassId(bazaarTransaction.repairSkill).value_or(0) < bazaarTransaction.repairLevel)
            {
                throw TransactionAbort{};
            }
        }
        if (!instancesHaveOneOwner(owned))
        {
            throw TransactionAbort{};
        }
        // The guarded removal refuses a stack that still has a dealing row.
        std::vector<std::uint64_t> dealing;
        if (bazaarTransaction.repairTargetInstanceId != 0)
        {
            dealing = { bazaarTransaction.listingInstanceId, bazaarTransaction.repairTargetInstanceId };
        }
        else
        {
            for (const auto* operations : { &bazaarTransaction.buyerChanges, &bazaarTransaction.sellerChanges })
            {
                for (const auto& operation : *operations)
                {
                    if (operation.kind == ItemChangeKind::AttachItem)
                    {
                        dealing.push_back(operation.item.serverItemId);
                    }
                }
            }
        }
        for (const auto instance : dealing)
        {
            auto cleared = db::PreparedStmt(std::string(kBazaarDeleteDealingSql), instance);
            if (!cleared || cleared->RowsAffected() != 1)
            {
                throw TransactionAbort{};
            }
        }
        const auto written = WriteItemTransferInCurrentTransaction({ buyerId, bazaarTransaction.buyerChanges }, { sellerId, bazaarTransaction.sellerChanges });
        if (!written.Succeeded())
        {
            return written;
        }
        if (!writeRepairLinkChanges(bazaarTransaction.sellerAfter, bazaarTransaction.sellerBefore))
        {
            throw TransactionAbort{};
        }
        if (bazaarTransaction.repairExperience != nullptr)
        {
            const auto experience = SaveExperienceProgressInCurrentTransaction(std::span{ bazaarTransaction.repairExperience, std::size_t{ 1 } });
            if (!experience.Succeeded())
            {
                return experience;
            }
        }
        const auto after = readBoth();
        if (!bazaarCoreMatches(bazaarTransaction.buyerAfter, after) || !bazaarCoreMatches(bazaarTransaction.sellerAfter, after))
        {
            throw TransactionAbort{};
        }
        return {};
    };
    return RunTwoCharacterTransaction(buyerId, sellerId, work).outcome;
}

BazaarListingPlan PlanBazaarDeal(
    const CharacterCore&        seller,
    std::uint16_t               normalSlot,
    std::uint32_t               mode,
    std::uint32_t               quantity,
    std::uint32_t               unitPrice,
    const BazaarListingCatalog& catalog)
{
    BazaarListingPlan plan;
    const auto        refuse = [&](const char* error)
    {
        plan.error = error;
        plan.changes.clear();
        plan.insertDealing.reset();
        plan.deleteDealingFor.reset();
        return plan;
    };
    constexpr std::uint64_t kMaxTotal = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
    // Modes 11 and 12 carry a unit price; mode 13 carries the price of the whole count.
    const std::uint64_t total = mode == kBazaarModeLot ? std::uint64_t(unitPrice) : std::uint64_t(unitPrice) * quantity;
    if ((mode != kBazaarModeSingle && mode != kBazaarModeStack && mode != kBazaarModeLot) || quantity == 0 ||
        (mode == kBazaarModeSingle && quantity != 1) || unitPrice > kMaxTotal || total > kMaxTotal)
    {
        return refuse("invalid_input");
    }
    const auto* normal = FindCharacterItemPackage(seller, kCharacterItemPackageNormal);
    const auto* bazaar = FindCharacterItemPackage(seller, kCharacterItemPackageBazaar);
    if (normal == nullptr || bazaar == nullptr || normalSlot >= normal->items.size())
    {
        return refuse("invalid_item");
    }
    const CharacterInventoryItem item = normal->items[normalSlot];
    if (item.serverItemId == 0 || item.dealing || item.quality == 0 || catalog.itemId != item.itemId || catalog.maxStack == 0 ||
        item.quantity > catalog.maxStack || catalog.isExclusive || !catalog.normalCategory)
    {
        return refuse("ineligible");
    }
    if (quantity > item.quantity)
    {
        return refuse("invalid_quantity");
    }
    const bool equipped = std::any_of(seller.activeEquipment.entries.begin(), seller.activeEquipment.entries.end(), [&](const auto& entry)
                                      {
                                          return entry.serverItemId == item.serverItemId;
                                      });
    if (equipped)
    {
        return refuse("equipped");
    }
    // Repair requests do not list through this planner and stay open to worn gear.
    if (IsDamagedGear(item, catalog.durability))
    {
        return refuse("damaged");
    }
    const bool whole = quantity == item.quantity;
    // A split copy would have to clone the modifier row; stackable items carry none.
    if (!whole && item.modifiers)
    {
        return refuse("held_modified_partial");
    }
    if (bazaar->items.size() >= GetCharacterItemPackageCapacity(kCharacterItemPackageBazaar).value_or(0))
    {
        return refuse("bazaar_full");
    }

    CharacterInventoryItem listed = item;
    listed.dealing                = CharacterItemDealing{ 0, kBazaarDealingMode, 0, unitPrice, 0, kBazaarDealingTag, static_cast<std::uint8_t>(mode) };
    plan.copy                     = seller;
    std::vector<InventoryOperation> operations;
    InventoryOperation              removal;
    removal.kind         = InventoryOperationKind::RemoveItemAtSlot;
    removal.packageId    = kCharacterItemPackageNormal;
    removal.slot         = normalSlot;
    removal.serverItemId = item.serverItemId;
    removal.itemId       = item.itemId;
    removal.quality      = item.quality;
    removal.quantity     = quantity;
    operations.push_back(removal);
    if (whole)
    {
        InventoryOperation attach;
        attach.kind      = InventoryOperationKind::AddItem;
        attach.packageId = kCharacterItemPackageBazaar;
        attach.itemId    = item.itemId;
        attach.quality   = item.quality;
        attach.quantity  = item.quantity;
        attach.maxStack  = catalog.maxStack;
        attach.exactItem = listed;
        operations.push_back(attach);
    }
    auto transaction = ApplyInventoryOperations(plan.copy, seller.id, operations);
    if (!transaction.Succeeded())
    {
        return refuse(transaction.error == InventoryOperationError::Full ? "bazaar_full" : "ineligible");
    }
    if (!whole)
    {
        listed.serverItemId = NextRuntimeServerItemId(plan.copy);
        if (listed.serverItemId == std::numeric_limits<std::uint64_t>::max())
        {
            return refuse("unavailable");
        }
        listed.quantity = quantity;
        listed.modifiers.reset();
        plan.copy.nextGeneratedServerItemIdFloor = listed.serverItemId + 1;
        auto*      package                       = FindCharacterItemPackage(plan.copy, kCharacterItemPackageBazaar);
        const auto slot                          = static_cast<std::uint16_t>(package->items.size());
        package->items.push_back(listed);
        AddStateChange(transaction, ItemChangeKind::AddItem, kCharacterItemPackageBazaar, slot, listed);
    }
    for (const auto& change : transaction.stateChanges)
    {
        auto operation = change;
        // The source stack must still be the unlisted instance the plan read.
        operation.guardItemIdentity = change.packageId == kCharacterItemPackageNormal &&
                                      (change.kind == ItemChangeKind::RemoveItem || change.kind == ItemChangeKind::UpdateItemQuantity);
        plan.changes.push_back(std::move(operation));
    }
    plan.insertDealing = std::pair{ listed.serverItemId, *listed.dealing };
    return plan;
}

BazaarListingPlan PlanBazaarUndeal(
    const CharacterCore&        seller,
    std::uint16_t               bazaarSlot,
    const BazaarListingCatalog& catalog)
{
    BazaarListingPlan plan;
    const auto        refuse = [&](const char* error)
    {
        plan.error = error;
        plan.changes.clear();
        plan.insertDealing.reset();
        plan.deleteDealingFor.reset();
        return plan;
    };
    const auto* bazaar = FindCharacterItemPackage(seller, kCharacterItemPackageBazaar);
    if (bazaar == nullptr || FindCharacterItemPackage(seller, kCharacterItemPackageNormal) == nullptr || bazaarSlot >= bazaar->items.size())
    {
        return refuse("invalid_item");
    }
    const CharacterInventoryItem item = bazaar->items[bazaarSlot];
    if (item.serverItemId == 0 || !item.dealing || item.quantity == 0 || item.dealing->bazaarMode == kBazaarModeRepair || item.dealing->dealingTag == kBazaarAttachedTag)
    {
        return refuse("invalid_listing");
    }
    if (catalog.itemId != item.itemId)
    {
        return refuse("ineligible");
    }
    CharacterInventoryItem restored = item;
    restored.dealing.reset();
    plan.copy = seller;
    InventoryOperation removal;
    removal.kind         = InventoryOperationKind::RemoveItemAtSlot;
    removal.packageId    = kCharacterItemPackageBazaar;
    removal.slot         = bazaarSlot;
    removal.serverItemId = item.serverItemId;
    removal.itemId       = item.itemId;
    removal.quality      = item.quality;
    removal.quantity     = item.quantity;
    InventoryOperation attach;
    attach.kind      = InventoryOperationKind::AddItem;
    attach.packageId = kCharacterItemPackageNormal;
    attach.itemId    = item.itemId;
    attach.quality   = item.quality;
    attach.quantity  = item.quantity;
    attach.maxStack  = catalog.maxStack;
    attach.isRare    = catalog.isRare;
    attach.exactItem = restored;
    const std::array<InventoryOperation, 2> operations{ removal, attach };
    const auto                              transaction = ApplyInventoryOperations(plan.copy, seller.id, operations);
    if (!transaction.Succeeded())
    {
        return refuse(transaction.error == InventoryOperationError::Full               ? "normal_full"
                      : transaction.error == InventoryOperationError::AlreadyHasUnique ? "unique"
                                                                                       : "ineligible");
    }
    plan.changes.insert(plan.changes.end(), transaction.stateChanges.begin(), transaction.stateChanges.end());
    plan.deleteDealingFor = item.serverItemId;
    if (std::any_of(bazaar->items.begin(), bazaar->items.end(), [](const auto& row)
                    {
                        return row.dealing && row.dealing->bazaarMode == kBazaarModeRepair;
                    }))
    {
        plan.before = seller;
    }
    if (!RefreshBazaarRepairLinks(plan.copy, seller))
    {
        return refuse("invalid_listing");
    }
    return plan;
}

CharacterSaveResult SaveBazaarListing(const BazaarListingPlan& plan, InventorySaveResult& resultCode)
{
    resultCode = InventorySaveResult::NotSaved;
    if (!plan.Succeeded() || plan.copy.id == 0 || plan.changes.empty() || plan.insertDealing.has_value() == plan.deleteDealingFor.has_value())
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    const auto saved = RunCharacterTransaction(plan.copy.id, [&]() -> CharacterSaveResult
                                               {
                                                   CharacterSaveResult result;
                                                   if (plan.before && !bazaarCoreMatches(*plan.before, readBazaarOwnedItems(plan.copy.id)))
                                                   {
                                                       return { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                   }
                                                   if (plan.deleteDealingFor)
                                                   {
                                                       // The listing must still carry its dealing row.
                                                       auto cleared = db::PreparedStmt(std::string(kBazaarDeleteDealingSql), *plan.deleteDealingFor);
                                                       if (!cleared || cleared->RowsAffected() != 1)
                                                       {
                                                           return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "bazaar listing was stale" }, 0 };
                                                       }
                                                       result.rowsAffected += 1;
                                                   }
                                                   if (plan.deleteAttachedDealingFor)
                                                   {
                                                       auto cleared = db::PreparedStmt(std::string(kBazaarDeleteDealingSql), *plan.deleteAttachedDealingFor);
                                                       if (!cleared || cleared->RowsAffected() != 1)
                                                       {
                                                           return { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                       }
                                                       result.rowsAffected += 1;
                                                   }
                                                   const auto written = WriteItemChangesInCurrentTransaction(plan.copy.id, plan.changes);
                                                   if (!written.Succeeded())
                                                   {
                                                       return written;
                                                   }
                                                   result.rowsAffected += written.rowsAffected;
                                                   if (plan.insertDealing)
                                                   {
                                                       const auto& deal     = plan.insertDealing->second;
                                                       auto        inserted = db::PreparedStmt(std::string(kBazaarInsertDealingSql), plan.insertDealing->first, deal.dealingValue, deal.dealingMode, deal.dealingAttached1, deal.dealingAttached2, deal.dealingAttached3, deal.dealingTag, deal.bazaarMode);
                                                       if (!inserted || inserted->RowsAffected() != 1)
                                                       {
                                                           return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "bazaar dealing write failed" }, 0 };
                                                       }
                                                       result.rowsAffected += 1;
                                                   }
                                                   if (plan.attachedDealing)
                                                   {
                                                       const auto& deal     = plan.attachedDealing->second;
                                                       auto        inserted = db::PreparedStmt(std::string(kBazaarInsertDealingSql), plan.attachedDealing->first, deal.dealingValue, deal.dealingMode, deal.dealingAttached1, deal.dealingAttached2, deal.dealingAttached3, deal.dealingTag, deal.bazaarMode);
                                                       if (!inserted || inserted->RowsAffected() != 1)
                                                       {
                                                           return { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                       }
                                                       result.rowsAffected += 1;
                                                   }
                                                   if (plan.before && !writeRepairLinkChanges(plan.copy, *plan.before))
                                                   {
                                                       return { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                   }
                                                   return result;
                                               });
    resultCode       = saved.outcome;
    return saved.save;
}

CharacterSaveResult SaveRetainerBazaarListing(std::uint32_t characterId, const BazaarListingPlan& plan, InventorySaveResult& resultCode)
{
    resultCode = InventorySaveResult::NotSaved;
    if (!plan.Succeeded() || !plan.before || plan.before->id != plan.copy.id || plan.copy.id == 0 ||
        plan.changes.empty() || plan.insertDealing.has_value() == plan.deleteDealingFor.has_value() || plan.attachedDealing || plan.deleteAttachedDealingFor)
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    for (const auto& package : plan.copy.itemPackages)
    {
        const auto capacity = GetRetainerItemPackageCapacity(package.packageId);
        if (!capacity || package.items.size() > *capacity)
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
    }
    const auto retainerId   = plan.copy.id;
    const auto writeListing = [&]() -> CharacterSaveResult
    {
        auto locked = db::PreparedStmt(std::string(kLockRetainerRowSql), retainerId);
        auto owned  = db::PreparedStmt(std::string(kCharacterOwnsRetainerSql) + " FOR UPDATE", characterId, retainerId);
        if (!locked || !locked->Next() || !owned || !owned->Next())
        {
            return { CharacterRepositoryError::NotFound, {}, 0 };
        }
        const std::string query =
            "SELECT inventory.item_package,inventory.slot," + std::string(kRawItemProjection) +
            " FROM retainer_inventory AS inventory INNER JOIN item_instances AS item ON item.id=inventory.item_instance_id" +
            std::string(kRawItemJoins) + "WHERE inventory.retainer_id=? AND inventory.item_package IN (0,7,99) ORDER BY item.id FOR UPDATE";
        auto rows = db::PreparedStmt(query, retainerId);
        if (!rows)
        {
            return { CharacterRepositoryError::QueryFailed, {}, 0 };
        }
        std::vector<BazaarPurchaseRawItem> image;
        while (rows->Next())
        {
            const auto raw = ReadRawItem(*rows);
            image.push_back({ retainerId, rows->Get<std::uint16_t>("item_package"), rows->Get<std::uint16_t>("slot"), raw.item, raw.catalogDurability });
        }
        if (!bazaarCoreMatches(*plan.before, image))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        // Use the storage owner's guarded statements. New split instances have
        // no modifiers; whole instances retain their existing modifier rows.
        CharacterSaveResult result;
        const auto          write = [&](auto row)
        {
            if (!row || row->RowsAffected() != 1)
            {
                throw TransactionAbort{};
            }
            ++result.rowsAffected;
        };
        if (plan.deleteDealingFor)
        {
            // Clear the listing inside the move's transaction before the
            // storage owner's guarded removal checks for a dealing row.
            write(db::PreparedStmt(std::string(kBazaarDeleteDealingSql), *plan.deleteDealingFor));
        }
        for (int phase = 0; phase != 2; ++phase)
        {
            for (const auto& operation : plan.changes)
            {
                const bool attach = operation.kind == ItemChangeKind::AttachItem || operation.kind == ItemChangeKind::AddItem;
                if (attach != (phase == 1))
                {
                    continue;
                }
                switch (operation.kind)
                {
                    case ItemChangeKind::RemoveItem:
                        if (!operation.expectedQuantity)
                        {
                            throw TransactionAbort{};
                        }
                        write(db::PreparedStmt(std::string(kDeleteRetainerInventoryItemSql), retainerId, operation.item.serverItemId, *operation.expectedQuantity, operation.item.itemId, operation.item.quality, operation.packageId));
                        break;
                    case ItemChangeKind::UpdateItemQuantity:
                        if (!operation.expectedQuantity)
                        {
                            throw TransactionAbort{};
                        }
                        write(db::PreparedStmt(std::string(kUpdateRetainerItemQuantitySql), operation.item.quantity, operation.item.serverItemId, *operation.expectedQuantity, operation.item.itemId, operation.item.quality, retainerId, operation.packageId));
                        break;
                    case ItemChangeKind::UpdateItemSlot:
                        write(db::PreparedStmt(std::string(kUpdateRetainerInventorySlotSql), operation.slot, retainerId, operation.packageId, operation.item.serverItemId));
                        break;
                    case ItemChangeKind::AddItem:
                        if (operation.item.modifiers)
                        {
                            throw TransactionAbort{};
                        }
                        write(db::PreparedStmt(std::string(kInsertServerItemSql), operation.item.serverItemId, operation.item.itemId, operation.item.quantity, operation.item.quality));
                        [[fallthrough]];
                    case ItemChangeKind::AttachItem:
                        write(db::PreparedStmt(std::string(kInsertRetainerInventoryItemSql), retainerId, operation.packageId, operation.item.serverItemId, operation.slot));
                        break;
                    default:
                        throw TransactionAbort{};
                }
            }
        }
        if (plan.insertDealing)
        {
            const auto& deal = plan.insertDealing->second;
            write(db::PreparedStmt(std::string(kBazaarInsertDealingSql), plan.insertDealing->first, deal.dealingValue, deal.dealingMode, deal.dealingAttached1, deal.dealingAttached2, deal.dealingAttached3, deal.dealingTag, deal.bazaarMode));
        }
        return result;
    };
    const auto saved = RunCharacterTransaction(characterId, writeListing);
    resultCode       = saved.outcome;
    return saved.save;
}

namespace
{

bool publishedItemsMatch(const CharacterInventoryItem& a, const CharacterInventoryItem& b)
{
    if (a.serverItemId != b.serverItemId || a.itemId != b.itemId || a.quantity != b.quantity || a.quality != b.quality ||
        a.dealing.has_value() != b.dealing.has_value() || a.modifiers.has_value() != b.modifiers.has_value())
    {
        return false;
    }
    if (a.dealing)
    {
        const auto& x = *a.dealing;
        const auto& y = *b.dealing;
        if (x.dealingValue != y.dealingValue || x.dealingMode != y.dealingMode || x.dealingAttached1 != y.dealingAttached1 ||
            x.dealingAttached2 != y.dealingAttached2 || x.dealingAttached3 != y.dealingAttached3 || x.dealingTag != y.dealingTag ||
            x.bazaarMode != y.bazaarMode)
        {
            return false;
        }
    }
    if (a.modifiers)
    {
        const auto& x = *a.modifiers;
        const auto& y = *b.modifiers;
        return x.durability == y.durability && x.mainQuality == y.mainQuality && x.subQuality == y.subQuality && x.param1 == y.param1 &&
               x.param2 == y.param2 && x.param3 == y.param3 && x.spiritbind == y.spiritbind && x.materia == y.materia;
    }
    return true;
}

} // namespace

bool AppendRemovalPackets(std::uint32_t actorId, std::span<const std::uint16_t> slots, std::vector<protocol::SubPacket>& sends)
{
    std::size_t offset = 0;
    while (offset < slots.size())
    {
        std::optional<protocol::SubPacket> packet;
        const std::size_t                  remaining = slots.size() - offset;
        std::size_t                        used      = 1;
        if (remaining >= protocol::map::kInventoryRemoveX64Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX64Packet(actorId, slots, offset);
            used   = protocol::map::kInventoryRemoveX64Capacity;
        }
        else if (remaining >= protocol::map::kInventoryRemoveX32Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX32Packet(actorId, slots, offset);
            used   = protocol::map::kInventoryRemoveX32Capacity;
        }
        else if (remaining >= protocol::map::kInventoryRemoveX16Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX16Packet(actorId, slots, offset);
            used   = protocol::map::kInventoryRemoveX16Capacity;
        }
        else if (remaining > 1)
        {
            packet = protocol::map::BuildInventoryRemoveX08Packet(actorId, slots, offset);
            used   = std::min(remaining, protocol::map::kInventoryRemoveX08Capacity);
        }
        else
        {
            packet = protocol::map::BuildInventoryRemoveX01Packet(actorId, slots[offset]);
        }
        if (!packet)
        {
            return false;
        }
        sends.push_back(std::move(*packet));
        offset += used;
    }
    return true;
}

bool BuildBazaarInventoryPublication(std::uint32_t actorId, const CharacterCore& current, const CharacterCore& previous, std::vector<protocol::SubPacket>& sends, bool retainer)
{
    auto begin = protocol::map::BuildInventoryBeginChangePacket(actorId);
    auto end   = protocol::map::BuildInventoryEndChangePacket(actorId);
    if (!begin || !end)
    {
        return false;
    }
    std::vector<protocol::SubPacket> built;
    built.push_back(std::move(*begin));
    for (const auto packageId : { kCharacterItemPackageNormal, kCharacterItemPackageBazaar, kCharacterItemPackageCurrencyCrystals })
    {
        const auto* now    = FindCharacterItemPackage(current, packageId);
        const auto* before = FindCharacterItemPackage(previous, packageId);
        if (now == nullptr && before == nullptr)
        {
            continue;
        }
        if (now == nullptr || before == nullptr)
        {
            return false;
        }
        if (now->items.size() == before->items.size() && std::equal(now->items.begin(), now->items.end(), before->items.begin(), publishedItemsMatch))
        {
            continue;
        }
        const auto capacity = retainer ? GetRetainerItemPackageCapacity(packageId) : GetCharacterItemPackageCapacity(packageId);
        auto       plan     = retainer ? BuildFullRetainerItemPackagePlan(actorId, *now) : BuildFullItemPackagePlan(actorId, *now);
        if (!capacity || !plan.Succeeded() || plan.entries.size() < 2 || now->items.size() > *capacity)
        {
            return false;
        }
        // The last entry is the package end; removals go before it.
        std::vector<std::uint16_t> vacated;
        for (std::size_t slot = now->items.size(); slot < before->items.size() && slot < *capacity; ++slot)
        {
            vacated.push_back(static_cast<std::uint16_t>(slot));
        }
        for (std::size_t i = 0; i + 1 < plan.entries.size(); ++i)
        {
            if (!plan.entries[i].packet)
            {
                return false;
            }
            built.push_back(std::move(*plan.entries[i].packet));
        }
        if (!AppendRemovalPackets(actorId, vacated, built) || !plan.entries.back().packet)
        {
            return false;
        }
        built.push_back(std::move(*plan.entries.back().packet));
    }
    built.push_back(std::move(*end));
    sends.insert(sends.end(), std::make_move_iterator(built.begin()), std::make_move_iterator(built.end()));
    return true;
}

} // namespace bahamut::map
