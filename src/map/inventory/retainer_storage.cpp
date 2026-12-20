#include "retainer_storage.h"

#include "equipment.h"
#include "item_operations.h"
#include "item_package.h"
#include "item_persistence.h"

#include "db/database.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/inventory_remove.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

[[nodiscard]] std::optional<CharacterInventoryItem> readInventoryItem(const db::ResultSet& rset)
{
    if (rset.IsNull("item_instance_id") || rset.IsNull("item_id") || rset.IsNull("quantity") || rset.IsNull("quality"))
    {
        return std::nullopt;
    }

    const std::optional<std::optional<CharacterItemModifiers>> modifiers = ReadItemModifiers(rset);
    const std::optional<std::optional<CharacterItemDealing>>   dealing   = ReadItemDealing(rset);
    if (!modifiers.has_value() || !dealing.has_value())
    {
        return std::nullopt;
    }

    CharacterInventoryItem item;
    item.serverItemId = rset.Get<std::uint64_t>("item_instance_id");
    item.itemId       = rset.Get<std::uint32_t>("item_id");
    item.quantity     = rset.Get<std::uint32_t>("quantity");
    item.quality      = rset.Get<std::uint8_t>("quality");
    item.modifiers    = *modifiers;
    item.dealing      = *dealing;
    return item;
}

[[nodiscard]] CharacterSaveResult retainerStatementFailure(std::string_view message)
{
    return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, std::string(message) }, 0 };
}

// A write that must change exactly one row; any other count means the stored
// row is not the one the plan read.
[[nodiscard]] CharacterSaveResult expectOneRow(CharacterSaveResult result, std::string_view staleMessage)
{
    if (result.Succeeded() && result.rowsAffected != 1)
    {
        return { CharacterRepositoryError::QueryFailed,
                 { db::DbError::QueryFailed, std::string(staleMessage) },
                 result.rowsAffected };
    }
    return result;
}

[[nodiscard]] CharacterSaveResult executeRetainerChangeStatements(
    std::uint32_t     retainerId,
    const ItemChange& operation)
{
    switch (operation.kind)
    {
        case ItemChangeKind::AddItem:
        {
            std::unique_ptr<db::ResultSet> itemResult = db::PreparedStmt(
                std::string(kInsertServerItemSql),
                operation.item.serverItemId,
                operation.item.itemId,
                operation.item.quantity,
                operation.item.quality);
            if (itemResult == nullptr)
            {
                return retainerStatementFailure("retainer add item write failed");
            }

            std::uint64_t rowsAffected = itemResult->RowsAffected();
            if (operation.item.modifiers.has_value())
            {
                const CharacterItemModifiers&  modifiers      = *operation.item.modifiers;
                std::unique_ptr<db::ResultSet> modifierResult = db::PreparedStmt(
                    std::string(kInsertItemModifiersSql),
                    operation.item.serverItemId,
                    modifiers.durability,
                    modifiers.mainQuality,
                    modifiers.subQuality[0],
                    modifiers.subQuality[1],
                    modifiers.subQuality[2],
                    modifiers.param1,
                    modifiers.param2,
                    modifiers.param3,
                    modifiers.spiritbind,
                    modifiers.materia[0],
                    modifiers.materia[1],
                    modifiers.materia[2],
                    modifiers.materia[3],
                    modifiers.materia[4]);
                if (modifierResult == nullptr)
                {
                    return retainerStatementFailure("retainer modifier write failed");
                }
                rowsAffected += modifierResult->RowsAffected();
            }

            std::unique_ptr<db::ResultSet> linkResult = db::PreparedStmt(
                std::string(kInsertRetainerInventoryItemSql),
                retainerId,
                operation.packageId,
                operation.item.serverItemId,
                operation.slot);
            if (linkResult == nullptr)
            {
                return retainerStatementFailure("retainer add link write failed");
            }

            CharacterSaveResult result;
            result.rowsAffected = rowsAffected + linkResult->RowsAffected();
            return result;
        }
        case ItemChangeKind::AttachItem:
            return MakeSaveResult(
                db::PreparedStmt(
                    std::string(kInsertRetainerInventoryItemSql),
                    retainerId,
                    operation.packageId,
                    operation.item.serverItemId,
                    operation.slot),
                "retainer attach item link failed");
        case ItemChangeKind::RemoveItem:
            if (!operation.expectedQuantity.has_value())
            {
                return retainerStatementFailure("retainer remove operation is incomplete");
            }
            return expectOneRow(
                MakeSaveResult(
                    db::PreparedStmt(
                        std::string(kDeleteRetainerInventoryItemSql),
                        retainerId,
                        operation.item.serverItemId,
                        *operation.expectedQuantity,
                        operation.item.itemId,
                        operation.item.quality,
                        operation.packageId),
                    "retainer remove item failed"),
                "retainer remove item was stale");
        case ItemChangeKind::UpdateItemQuantity:
            if (!operation.expectedQuantity.has_value())
            {
                return retainerStatementFailure("retainer quantity operation is incomplete");
            }
            return expectOneRow(
                MakeSaveResult(
                    db::PreparedStmt(
                        std::string(kUpdateRetainerItemQuantitySql),
                        operation.item.quantity,
                        operation.item.serverItemId,
                        *operation.expectedQuantity,
                        operation.item.itemId,
                        operation.item.quality,
                        retainerId,
                        operation.packageId),
                    "retainer update quantity failed"),
                "retainer quantity update was stale");
        case ItemChangeKind::UpdateItemSlot:
            return expectOneRow(
                MakeSaveResult(
                    db::PreparedStmt(
                        std::string(kUpdateRetainerInventorySlotSql),
                        operation.slot,
                        retainerId,
                        operation.packageId,
                        operation.item.serverItemId),
                    "retainer update slot failed"),
                "retainer slot update was stale");
        case ItemChangeKind::UpdateItemDurability:
        case ItemChangeKind::EquipItem:
            break;
    }

    return retainerStatementFailure("retainer operation kind is unsupported");
}

[[nodiscard]] bool isAttachPhase(const ItemChange& operation)
{
    return operation.kind == ItemChangeKind::AttachItem ||
           operation.kind == ItemChangeKind::AddItem;
}

// Locks the retainer row. Callers lock a character row first.
[[nodiscard]] CharacterRepositoryError lockRetainerRow(std::uint32_t retainerId)
{
    auto rows = db::PreparedStmt(std::string(kLockRetainerRowSql), retainerId);
    if (!rows)
    {
        return CharacterRepositoryError::QueryFailed;
    }
    if (!rows->Next())
    {
        return CharacterRepositoryError::NotFound;
    }
    return rows->Get<std::uint32_t>("id") == retainerId ? CharacterRepositoryError::None : CharacterRepositoryError::InvalidRow;
}

// One stored row with the raw modifier and dealing rows, absent when the item
// has none.
struct StoredItem
{
    std::uint16_t                         slot         = 0;
    std::uint64_t                         serverItemId = 0;
    std::uint32_t                         itemId       = 0;
    std::uint32_t                         quantity     = 0;
    std::uint8_t                          quality      = 0;
    std::optional<CharacterItemModifiers> modifiers;
    std::optional<CharacterItemDealing>   dealing;
};

[[nodiscard]] bool sameModifiers(const CharacterItemModifiers& left, const CharacterItemModifiers& right)
{
    return left.durability == right.durability && left.mainQuality == right.mainQuality &&
           left.subQuality == right.subQuality && left.param1 == right.param1 && left.param2 == right.param2 &&
           left.param3 == right.param3 && left.spiritbind == right.spiritbind && left.materia == right.materia;
}

[[nodiscard]] bool sameDealing(const CharacterItemDealing& left, const CharacterItemDealing& right)
{
    return left.dealingValue == right.dealingValue && left.dealingMode == right.dealingMode &&
           left.dealingAttached1 == right.dealingAttached1 && left.dealingAttached2 == right.dealingAttached2 &&
           left.dealingAttached3 == right.dealingAttached3 && left.dealingTag == right.dealingTag &&
           left.bazaarMode == right.bazaarMode;
}

[[nodiscard]] std::vector<StoredItem> readStoredPackage(
    bool          retainerSide,
    std::uint32_t ownerId,
    std::uint16_t packageId)
{
    auto rows = db::PreparedStmt(
        std::string(retainerSide ? kGetRetainerPackageImageSql : kGetCharacterPackageImageSql),
        ownerId,
        packageId);
    if (!rows || rows->Type() != db::ResultSetType::Select)
    {
        throw TransactionAbort{};
    }

    std::vector<StoredItem> stored;
    while (rows->Next())
    {
        StoredItem item;
        item.slot         = rows->Get<std::uint16_t>("slot");
        item.serverItemId = rows->Get<std::uint64_t>("server_id");
        item.itemId       = rows->Get<std::uint32_t>("item_id");
        item.quantity     = rows->Get<std::uint32_t>("quantity");
        item.quality      = rows->Get<std::uint8_t>("quality");
        // The stored view mirrors the loader: the raw row when it exists, else a
        // durability-only default from the catalog when that is positive.
        if (rows->IsNull("modifierId"))
        {
            if (!rows->IsNull("catalog_durability") && rows->Get<std::uint32_t>("catalog_durability") > 0)
            {
                item.modifiers             = CharacterItemModifiers{};
                item.modifiers->durability = rows->Get<std::uint32_t>("catalog_durability");
            }
        }
        else
        {
            item.modifiers = CharacterItemModifiers{
                rows->Get<std::uint32_t>("durability"),
                rows->Get<std::uint8_t>("main_quality"),
                { rows->Get<std::uint8_t>("sub_quality1"), rows->Get<std::uint8_t>("sub_quality2"), rows->Get<std::uint8_t>("sub_quality3") },
                rows->Get<std::uint32_t>("param1"),
                rows->Get<std::uint32_t>("param2"),
                rows->Get<std::uint32_t>("param3"),
                rows->Get<std::uint16_t>("spiritbind"),
                { rows->Get<std::uint16_t>("materia1"), rows->Get<std::uint16_t>("materia2"), rows->Get<std::uint16_t>("materia3"), rows->Get<std::uint16_t>("materia4"), rows->Get<std::uint16_t>("materia5") }
            };
        }
        if (!rows->IsNull("bazaar_mode"))
        {
            item.dealing = CharacterItemDealing{
                rows->Get<std::uint8_t>("dealing_value"),
                rows->Get<std::uint8_t>("dealing_mode"),
                rows->Get<std::uint32_t>("dealing_attached1"),
                rows->Get<std::uint32_t>("dealing_attached2"),
                rows->Get<std::uint32_t>("dealing_attached3"),
                rows->Get<std::uint8_t>("dealing_tag"),
                rows->Get<std::uint8_t>("bazaar_mode")
            };
        }
        stored.push_back(item);
    }
    return stored;
}

[[nodiscard]] bool storedMatches(const std::vector<StoredItem>& stored, const CharacterItemPackage& package)
{
    if (stored.size() != package.items.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < stored.size(); ++index)
    {
        const StoredItem&             row  = stored[index];
        const CharacterInventoryItem& item = package.items[index];
        if (row.slot != index || row.serverItemId != item.serverItemId || row.itemId != item.itemId ||
            row.quantity != item.quantity || row.quality != item.quality)
        {
            return false;
        }
        const bool modifiersMatch = row.modifiers.has_value()
                                        ? item.modifiers.has_value() && sameModifiers(*row.modifiers, *item.modifiers)
                                        : !item.modifiers.has_value();
        const bool dealingMatch   = row.dealing.has_value()
                                        ? item.dealing.has_value() && sameDealing(*row.dealing, *item.dealing)
                                        : !item.dealing.has_value();
        if (!modifiersMatch || !dealingMatch)
        {
            return false;
        }
    }
    return true;
}

// Deletes a removed instance's modifier and item rows once no owner row links
// it. The item row must change exactly once, or the plan was stale.
[[nodiscard]] CharacterSaveResult deleteOrphanedInstance(const CharacterInventoryItem& item)
{
    std::uint64_t rowsAffected = 0;
    if (item.modifiers.has_value())
    {
        const CharacterSaveResult modifiers = MakeSaveResult(
            db::PreparedStmt(std::string(kDeleteOrphanedItemModifiersSql), item.serverItemId, item.serverItemId, item.serverItemId),
            "retainer removed modifier delete failed");
        if (!modifiers.Succeeded())
        {
            return modifiers;
        }
        rowsAffected += modifiers.rowsAffected;
    }

    CharacterSaveResult instance = expectOneRow(
        MakeSaveResult(
            db::PreparedStmt(
                std::string(kDeleteOrphanedItemInstanceSql),
                item.serverItemId,
                item.quantity,
                item.itemId,
                item.quality,
                item.serverItemId,
                item.serverItemId,
                item.serverItemId),
            "retainer removed instance delete failed"),
        "retainer removed instance delete was stale");
    instance.rowsAffected += rowsAffected;
    return instance;
}

[[nodiscard]] ItemChange makeTransferOperation(
    ItemChangeKind                kind,
    std::uint16_t                 packageId,
    std::uint16_t                 slot,
    const CharacterInventoryItem& item,
    std::optional<std::uint32_t>  expectedQuantity = std::nullopt)
{
    ItemChange operation;
    operation.kind              = kind;
    operation.packageId         = packageId;
    operation.slot              = slot;
    operation.item              = item;
    operation.expectedQuantity  = expectedQuantity;
    operation.guardItemIdentity = expectedQuantity.has_value();
    return operation;
}

} // namespace

CharacterItemPackage* FindRetainerItemPackage(RetainerStorage& storage, std::uint16_t packageId)
{
    for (CharacterItemPackage& itemPackage : storage.itemPackages)
    {
        if (itemPackage.packageId == packageId)
        {
            return &itemPackage;
        }
    }
    return nullptr;
}

const CharacterItemPackage* FindRetainerItemPackage(const RetainerStorage& storage, std::uint16_t packageId)
{
    for (const CharacterItemPackage& itemPackage : storage.itemPackages)
    {
        if (itemPackage.packageId == packageId)
        {
            return &itemPackage;
        }
    }
    return nullptr;
}

RetainerStorageLoadResult LoadRetainerStorage(std::uint32_t retainerId)
{
    std::unique_ptr<db::ResultSet> retainerRset = db::PreparedStmt(std::string(kSelectRetainerRowSql), retainerId);
    if (retainerRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "retainer row query failed" }, std::nullopt };
    }
    if (!retainerRset->Next())
    {
        return { CharacterRepositoryError::NotFound, {}, std::nullopt };
    }

    RetainerStorage storage;
    storage.retainerId = retainerId;
    for (const std::uint16_t packageId : kRetainerLoadedItemPackages)
    {
        std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetRetainerItemPackageSql), retainerId, packageId);
        if (rset == nullptr)
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "retainer item package query failed" }, std::nullopt };
        }

        const std::uint16_t  capacity = GetRetainerItemPackageCapacity(packageId).value_or(0);
        CharacterItemPackage itemPackage;
        itemPackage.packageId = packageId;
        while (rset->Next())
        {
            std::optional<CharacterInventoryItem> item = readInventoryItem(*rset);
            if (!item.has_value() || rset->IsNull("slot") || rset->Get<std::uint16_t>("slot") != itemPackage.items.size() ||
                itemPackage.items.size() >= capacity)
            {
                return { CharacterRepositoryError::InvalidRow, { db::DbError::QueryFailed, "retainer item package query returned an invalid row" }, std::nullopt };
            }
            itemPackage.items.push_back(*item);
        }
        storage.itemPackages.push_back(std::move(itemPackage));
    }

    return { CharacterRepositoryError::None, {}, std::move(storage) };
}

CharacterSaveResult SaveRetainerItemChanges(
    std::uint32_t               retainerId,
    std::span<const ItemChange> changes,
    InventorySaveResult*        resultCode)
{
    InventoryTransactionDetail detail;
    CharacterSaveResult        workResult;
    const bool                 committed = RunTransaction(
        [&]()
        {
            workResult.error = lockRetainerRow(retainerId);
            if (workResult.error != CharacterRepositoryError::None)
            {
                workResult.dbStatus = { db::DbError::QueryFailed, "retainer lock failed" };
                throw TransactionAbort{};
            }

            std::uint64_t rowsAffected = 0;
            for (int phase = 0; phase < 2; ++phase)
            {
                for (const ItemChange& operation : changes)
                {
                    if ((phase == 1) != isAttachPhase(operation))
                    {
                        continue;
                    }

                    const CharacterSaveResult written = executeRetainerChangeStatements(retainerId, operation);
                    if (!written.Succeeded())
                    {
                        workResult = written;
                        throw TransactionAbort{};
                    }
                    rowsAffected += written.rowsAffected;
                }
            }
            workResult.rowsAffected = rowsAffected;
        },
        &detail);
    if (resultCode)
    {
        *resultCode = InventoryResultCode(detail);
    }

    if (workResult.error != CharacterRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return MakeTransactionFailure(
            { db::DbError::TransactionFailed, "save retainer inventory operations transaction failed" }, workResult.rowsAffected);
    }
    return workResult;
}

RetainerTransferTransaction PlanRetainerTransfer(
    const CharacterCore&           player,
    const RetainerStorage&         retainer,
    const RetainerTransferRequest& request)
{
    RetainerTransferTransaction transaction;
    transaction.request               = request;
    transaction.characterId           = player.id;
    transaction.retainerId            = retainer.retainerId;
    transaction.playerNextItemIdFloor = player.nextGeneratedServerItemIdFloor;

    const auto refuse = [&](RetainerTransferError error)
    {
        transaction.error         = error;
        transaction.playerAfter   = {};
        transaction.retainerAfter = {};
        transaction.playerChanges.clear();
        transaction.retainerChanges.clear();
        transaction.removedItems.clear();
        return transaction;
    };

    if (player.id == 0 || retainer.retainerId == 0 || request.quantity == 0 || request.serverItemId == 0)
    {
        return refuse(RetainerTransferError::InvalidRequest);
    }
    const bool discard = request.direction == RetainerTransferDirection::Discard;
    // The client offers its discard button on the Normal package only.
    if (request.packageId != kCharacterItemPackageNormal &&
        (discard || request.packageId != kCharacterItemPackageCurrencyCrystals))
    {
        return refuse(RetainerTransferError::PackageNotTransferable);
    }
    const CharacterItemPackage* playerPackage   = FindCharacterItemPackage(player, request.packageId);
    const CharacterItemPackage* retainerPackage = FindRetainerItemPackage(retainer, request.packageId);
    if (playerPackage == nullptr || retainerPackage == nullptr)
    {
        return refuse(RetainerTransferError::MissingPackage);
    }

    transaction.playerBefore   = *playerPackage;
    transaction.retainerBefore = *retainerPackage;
    transaction.playerAfter    = *playerPackage;
    transaction.retainerAfter  = *retainerPackage;

    const bool            entrust       = request.direction == RetainerTransferDirection::Entrust;
    CharacterItemPackage& source        = entrust ? transaction.playerAfter : transaction.retainerAfter;
    CharacterItemPackage& dest          = entrust ? transaction.retainerAfter : transaction.playerAfter;
    auto&                 sourceChanges = entrust ? transaction.playerChanges : transaction.retainerChanges;
    auto&                 destChanges   = entrust ? transaction.retainerChanges : transaction.playerChanges;

    if (request.slot >= source.items.size() || source.items[request.slot].serverItemId != request.serverItemId)
    {
        return refuse(RetainerTransferError::StaleSource);
    }
    const CharacterInventoryItem item = source.items[request.slot];
    if (item.itemId != request.catalog.itemId)
    {
        return refuse(RetainerTransferError::InvalidRequest);
    }
    if (item.quantity < request.quantity)
    {
        return refuse(RetainerTransferError::InsufficientQuantity);
    }
    if (entrust && request.catalog.isExclusive)
    {
        return refuse(RetainerTransferError::Exclusive);
    }
    if (item.dealing.has_value())
    {
        return refuse(RetainerTransferError::Listed);
    }
    if (entrust && std::any_of(player.activeEquipment.entries.begin(), player.activeEquipment.entries.end(), [&](const CharacterEquipmentEntry& entry)
                               {
                                   return entry.serverItemId == item.serverItemId;
                               }))
    {
        return refuse(RetainerTransferError::Equipped);
    }
    const bool whole = request.quantity == item.quantity;
    // A discard takes the whole stack the client counted.
    if (discard && !whole)
    {
        return refuse(RetainerTransferError::StaleSource);
    }
    if (!whole && item.modifiers.has_value())
    {
        return refuse(RetainerTransferError::ModifiedPartial);
    }

    const std::optional<std::uint16_t> capacity =
        entrust ? GetRetainerItemPackageCapacity(request.packageId) : GetCharacterItemPackageCapacity(request.packageId);
    if (!capacity.has_value())
    {
        return refuse(RetainerTransferError::PackageNotTransferable);
    }

    bool                keepsInstance = false;
    const bool          accumulates   = request.packageId == kCharacterItemPackageCurrencyCrystals;
    const std::uint64_t stackLimit    = request.catalog.maxStack == 0 ? std::numeric_limits<std::uint32_t>::max() : request.catalog.maxStack;
    std::uint64_t       remaining     = request.quantity;

    if (discard)
    {
        remaining = 0;
    }
    else if (accumulates)
    {
        for (std::size_t index = 0; index < dest.items.size(); ++index)
        {
            CharacterInventoryItem& row = dest.items[index];
            if (row.itemId != item.itemId || row.quality != item.quality)
            {
                continue;
            }
            if (row.quantity + remaining > stackLimit)
            {
                return refuse(RetainerTransferError::StackLimit);
            }
            const std::uint32_t expected = row.quantity;
            row.quantity += static_cast<std::uint32_t>(remaining);
            remaining = 0;
            destChanges.push_back(makeTransferOperation(
                ItemChangeKind::UpdateItemQuantity, request.packageId, static_cast<std::uint16_t>(index), row, expected));
            break;
        }
    }
    else
    {
        if (request.catalog.isRare && std::any_of(dest.items.begin(), dest.items.end(), [&](const CharacterInventoryItem& row)
                                                  {
                                                      return row.itemId == item.itemId;
                                                  }))
        {
            return refuse(RetainerTransferError::AlreadyHasUnique);
        }
        for (std::size_t index = 0; index < dest.items.size() && remaining > 0 && !item.modifiers.has_value(); ++index)
        {
            CharacterInventoryItem& row = dest.items[index];
            if (row.itemId != item.itemId || row.quality != item.quality || row.modifiers.has_value() ||
                row.dealing.has_value() || row.quantity >= stackLimit)
            {
                continue;
            }
            const std::uint64_t added    = std::min<std::uint64_t>(stackLimit - row.quantity, remaining);
            const std::uint32_t expected = row.quantity;
            row.quantity += static_cast<std::uint32_t>(added);
            remaining -= added;
            destChanges.push_back(makeTransferOperation(
                ItemChangeKind::UpdateItemQuantity, request.packageId, static_cast<std::uint16_t>(index), row, expected));
        }
    }

    if (remaining > 0)
    {
        // A new row holds the rest, so it obeys the same stack limit as a merge.
        if (remaining > stackLimit)
        {
            return refuse(RetainerTransferError::StackLimit);
        }
        if (dest.items.size() >= *capacity)
        {
            return refuse(RetainerTransferError::Full);
        }
        const std::uint16_t newSlot = static_cast<std::uint16_t>(dest.items.size());
        if (remaining == item.quantity)
        {
            keepsInstance = true;
            dest.items.push_back(item);
            destChanges.push_back(makeTransferOperation(ItemChangeKind::AttachItem, request.packageId, newSlot, item));
        }
        else
        {
            CharacterInventoryItem created;
            created.serverItemId = NextRuntimeServerItemId(player);
            if (created.serverItemId == std::numeric_limits<std::uint64_t>::max())
            {
                return refuse(RetainerTransferError::Full);
            }
            created.itemId                    = item.itemId;
            created.quantity                  = static_cast<std::uint32_t>(remaining);
            created.quality                   = item.quality;
            transaction.playerNextItemIdFloor = std::max(transaction.playerNextItemIdFloor, created.serverItemId + 1);
            dest.items.push_back(created);
            destChanges.push_back(makeTransferOperation(ItemChangeKind::AddItem, request.packageId, newSlot, created));
        }
    }

    if (whole)
    {
        if (!keepsInstance)
        {
            transaction.removedItems.push_back(item);
        }
        ItemChange removal = makeTransferOperation(
            ItemChangeKind::RemoveItem, request.packageId, request.slot, item, item.quantity);
        removal.unlinkEquipmentReferences = entrust && request.packageId == kCharacterItemPackageNormal;
        sourceChanges.push_back(std::move(removal));
        source.items.erase(source.items.begin() + request.slot);
        for (std::size_t index = request.slot; index < source.items.size(); ++index)
        {
            sourceChanges.push_back(makeTransferOperation(
                ItemChangeKind::UpdateItemSlot, request.packageId, static_cast<std::uint16_t>(index), source.items[index]));
        }
    }
    else
    {
        source.items[request.slot].quantity -= request.quantity;
        sourceChanges.push_back(makeTransferOperation(
            ItemChangeKind::UpdateItemQuantity, request.packageId, request.slot, source.items[request.slot], item.quantity));
    }

    transaction.planned = true;
    return transaction;
}

CharacterSaveResult SaveRetainerTransfer(RetainerTransferTransaction& transaction)
{
    if (!transaction.planned)
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    if (transaction.resultCode == InventorySaveResult::Saved)
    {
        return transaction.save;
    }

    const bool                 reconcile = transaction.resultCode == InventorySaveResult::Unknown;
    const std::uint16_t        package   = transaction.request.packageId;
    InventorySaveResult        observed  = InventorySaveResult::Unknown;
    bool                       issued    = false;
    bool                       stale     = false;
    bool                       equipped  = false;
    CharacterSaveResult        result;
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction(
        [&]()
        {
            const CharacterRepositoryError characterLock = LockCharacterRow(transaction.characterId);
            if (characterLock != CharacterRepositoryError::None)
            {
                result = { characterLock, { db::DbError::QueryFailed, "retainer transfer character lock failed" }, 0 };
                throw TransactionAbort{};
            }
            const CharacterRepositoryError retainerLock = lockRetainerRow(transaction.retainerId);
            if (retainerLock != CharacterRepositoryError::None)
            {
                result = { retainerLock, { db::DbError::QueryFailed, "retainer transfer retainer lock failed" }, 0 };
                throw TransactionAbort{};
            }

            // The plan's equipment view can predate an equip, so the rows decide
            // under the character lock. Reconciliation only reads and skips this.
            if (!reconcile && transaction.request.direction == RetainerTransferDirection::Entrust &&
                package == kCharacterItemPackageNormal)
            {
                auto equipment = db::PreparedStmt(
                    std::string(kLockEquippedItemSql), transaction.characterId, transaction.request.serverItemId);
                if (equipment == nullptr || equipment->Type() != db::ResultSetType::Select)
                {
                    throw TransactionAbort{};
                }
                if (equipment->Next())
                {
                    equipped = true;
                    throw TransactionAbort{};
                }
            }

            const std::vector<StoredItem> playerStored   = readStoredPackage(false, transaction.characterId, package);
            const std::vector<StoredItem> retainerStored = readStoredPackage(true, transaction.retainerId, package);
            const bool                    before         = storedMatches(playerStored, transaction.playerBefore) && storedMatches(retainerStored, transaction.retainerBefore);
            if (reconcile)
            {
                if (storedMatches(playerStored, transaction.playerAfter) && storedMatches(retainerStored, transaction.retainerAfter))
                {
                    observed = InventorySaveResult::Saved;
                }
                else if (before)
                {
                    observed = InventorySaveResult::NotSaved;
                }
                return;
            }
            if (!before)
            {
                stale = true;
                throw TransactionAbort{};
            }

            issued = true;
            for (int phase = 0; phase < 2; ++phase)
            {
                for (const ItemChange& operation : transaction.playerChanges)
                {
                    if ((phase == 1) != isAttachPhase(operation))
                    {
                        continue;
                    }
                    const CharacterSaveResult written = ExecuteItemChangeStatements(transaction.characterId, operation);
                    if (!written.Succeeded())
                    {
                        result = written;
                        throw TransactionAbort{};
                    }
                    result.rowsAffected += written.rowsAffected;
                }
                for (const ItemChange& operation : transaction.retainerChanges)
                {
                    if ((phase == 1) != isAttachPhase(operation))
                    {
                        continue;
                    }
                    const CharacterSaveResult written = executeRetainerChangeStatements(transaction.retainerId, operation);
                    if (!written.Succeeded())
                    {
                        result = written;
                        throw TransactionAbort{};
                    }
                    result.rowsAffected += written.rowsAffected;
                }
            }

            for (const CharacterInventoryItem& removed : transaction.removedItems)
            {
                const CharacterSaveResult deleted = deleteOrphanedInstance(removed);
                if (!deleted.Succeeded())
                {
                    result = deleted;
                    throw TransactionAbort{};
                }
                result.rowsAffected += deleted.rowsAffected;
            }

            if (!storedMatches(readStoredPackage(false, transaction.characterId, package), transaction.playerAfter) ||
                !storedMatches(readStoredPackage(true, transaction.retainerId, package), transaction.retainerAfter))
            {
                throw TransactionAbort{};
            }
            observed = InventorySaveResult::Saved;
        },
        &detail);

    if (committed)
    {
        transaction.resultCode = observed;
        if (observed == InventorySaveResult::Saved)
        {
            transaction.error = RetainerTransferError::None;
            transaction.save  = result;
            return result;
        }
        transaction.error = RetainerTransferError::RepositoryFailed;
        transaction.save  = { CharacterRepositoryError::InvalidRow, {}, result.rowsAffected };
        return transaction.save;
    }

    if (issued)
    {
        transaction.resultCode = InventoryResultCode(detail);
    }
    else
    {
        transaction.resultCode = reconcile ? InventorySaveResult::Unknown : InventorySaveResult::NotSaved;
    }
    transaction.error = equipped ? RetainerTransferError::Equipped
                        : stale  ? RetainerTransferError::StaleState
                                 : RetainerTransferError::RepositoryFailed;
    if (result.Succeeded())
    {
        result = (stale || equipped) ? CharacterSaveResult{ CharacterRepositoryError::InvalidRow, {}, 0 }
                                     : MakeTransactionFailure({ db::DbError::TransactionFailed, "retainer transfer transaction failed" }, result.rowsAffected);
    }
    transaction.save = result;
    return result;
}

void ApplyRetainerTransfer(
    CharacterCore&                     player,
    RetainerStorage&                   retainer,
    const RetainerTransferTransaction& transaction)
{
    if (!transaction.Saved() || player.id != transaction.characterId || retainer.retainerId != transaction.retainerId)
    {
        return;
    }

    CharacterItemPackage* playerPackage   = FindCharacterItemPackage(player, transaction.request.packageId);
    CharacterItemPackage* retainerPackage = FindRetainerItemPackage(retainer, transaction.request.packageId);
    if (playerPackage == nullptr || retainerPackage == nullptr)
    {
        return;
    }

    *playerPackage                        = transaction.playerAfter;
    *retainerPackage                      = transaction.retainerAfter;
    player.nextGeneratedServerItemIdFloor = std::max(player.nextGeneratedServerItemIdFloor, transaction.playerNextItemIdFloor);
    RefreshEquipmentItemReferences(player);
}

namespace
{

// Appends a package's full list. In a delta bracket (update mode 0) a remove
// packet follows for each slot a shrunk package no longer fills, which the list
// alone would leave on the client. A replacing bracket (mode 2) drops every
// unmentioned item, so it sends no removals.
// xivl-decomp:docs/net/retainer-item-storage.md, "Refresh and packet ordering".
[[nodiscard]] bool appendPackageView(
    std::vector<protocol::SubPacket>& sends,
    const ItemPackagePlan&            view,
    std::uint32_t                     actorId,
    std::size_t                       sizeBefore,
    std::size_t                       sizeAfter,
    bool                              replacing)
{
    if (!view.Succeeded())
    {
        return false;
    }
    for (const ItemPackageEntry& entry : view.entries)
    {
        if (!entry.HasPacket())
        {
            return false;
        }
        if (!replacing && entry.kind == ItemPackageEntryKind::InventorySetEndPacket)
        {
            for (std::size_t slot = sizeAfter; slot < sizeBefore; ++slot)
            {
                std::optional<protocol::SubPacket> removal = protocol::map::BuildInventoryRemoveX01Packet(actorId, static_cast<std::uint16_t>(slot));
                if (!removal.has_value())
                {
                    return false;
                }
                sends.push_back(std::move(*removal));
            }
        }
        sends.push_back(*entry.packet);
    }
    return true;
}

} // namespace

std::optional<std::vector<protocol::SubPacket>> BuildRetainerTransferPackets(
    const CharacterCore&               player,
    std::uint32_t                      retainerActorId,
    const RetainerTransferTransaction& transaction)
{
    if (!transaction.Saved() || player.id != transaction.characterId)
    {
        return std::nullopt;
    }

    std::vector<protocol::SubPacket> sends;
    const auto                       push = [&sends](std::optional<protocol::SubPacket> packet)
    {
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
        return true;
    };

    // The player's package, then the equipment links when a Normal removal
    // compacted it, as every other inventory change sends them. A discard
    // leaves it unchanged.
    if (transaction.request.direction != RetainerTransferDirection::Discard)
    {
        if (!push(protocol::map::BuildInventoryBeginChangePacket(player.id)) ||
            !appendPackageView(sends, BuildFullItemPackagePlan(player.id, transaction.playerAfter), player.id, transaction.playerBefore.items.size(), transaction.playerAfter.items.size(), false))
        {
            return std::nullopt;
        }
        const bool compacted = transaction.request.packageId == kCharacterItemPackageNormal &&
                               transaction.playerAfter.items.size() < transaction.playerBefore.items.size();
        if (compacted && !player.activeEquipment.entries.empty())
        {
            const EquipmentUpdatePlan equipment = BuildEquipmentChangeUpdatePlan(player.id, player.activeEquipment.entries);
            if (!equipment.Succeeded())
            {
                return std::nullopt;
            }
            for (const EquipmentUpdateEntry& entry : equipment.entries)
            {
                if (entry.packet.has_value())
                {
                    sends.push_back(*entry.packet);
                }
            }
        }
        if (!push(protocol::map::BuildInventoryEndChangePacket(player.id)))
        {
            return std::nullopt;
        }
    }

    // The retainer's package as a mode 2 replacement at its real capacity, the
    // bracket the package fetch answers with. Without a retainer actor to
    // address, only the player's side is published.
    if (retainerActorId == 0)
    {
        return sends;
    }
    if (!push(protocol::map::BuildInventoryBeginChangePacket(retainerActorId, true)) ||
        !appendPackageView(sends, BuildFullRetainerItemPackagePlan(retainerActorId, transaction.retainerAfter), retainerActorId, transaction.retainerBefore.items.size(), transaction.retainerAfter.items.size(), true) ||
        !push(protocol::map::BuildInventoryEndChangePacket(retainerActorId)))
    {
        return std::nullopt;
    }
    return sends;
}

} // namespace bahamut::map
