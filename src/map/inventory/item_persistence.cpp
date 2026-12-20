#include "item_persistence.h"
#include "actor/character_session_owner.h"
#include "actor/status_effect_container.h"
#include "parameter_data.h"

#include "db/database.h"
#include "log/log.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

bool RunTransaction(const std::function<void()>& work, InventoryTransactionDetail* detail)
{
    if (!db::TransactionStart())
    {
        if (detail)
        {
            detail->errorNumber = db::LastErrorNumber();
        }
        return false;
    }
    if (detail)
    {
        detail->started = true;
    }

    try
    {
        work();
    }
    catch (const TransactionAbort&)
    {
        const auto error      = db::LastErrorNumber();
        const bool rolledBack = db::TransactionRollback();
        if (detail)
        {
            detail->errorNumber          = error;
            detail->rollbackAcknowledged = rolledBack;
        }
        return false;
    }
    catch (...)
    {
        const auto error      = db::LastErrorNumber();
        const bool rolledBack = db::TransactionRollback();
        if (detail)
        {
            detail->errorNumber          = error;
            detail->rollbackAcknowledged = rolledBack;
            return false;
        }
        throw;
    }

    if (detail)
    {
        detail->commitAttempted = true;
    }
    bool commitAcknowledged = false;
    if (detail)
    {
        try
        {
            commitAcknowledged = db::TransactionCommit();
        }
        catch (...)
        {
            commitAcknowledged = false;
        }
    }
    else
    {
        commitAcknowledged = db::TransactionCommit();
    }
    if (!commitAcknowledged)
    {
        const auto error      = db::LastErrorNumber();
        const bool rolledBack = db::TransactionRollback();
        if (detail)
        {
            detail->errorNumber          = error;
            detail->rollbackAcknowledged = rolledBack;
        }
        return false;
    }
    if (detail)
    {
        detail->committed = true;
    }

    return true;
}

InventorySaveResult InventoryResultCode(const InventoryTransactionDetail& detail)
{
    if (detail.committed)
    {
        return InventorySaveResult::Saved;
    }
    if (!detail.started || (!detail.commitAttempted && detail.rollbackAcknowledged &&
                            detail.errorNumber != db::kServerGoneErrorNumber && detail.errorNumber != db::kServerLostErrorNumber))
    {
        return InventorySaveResult::NotSaved;
    }
    return InventorySaveResult::Unknown;
}

CharacterRepositoryError LockCharacterRow(std::uint32_t id)
{
    auto rows = db::PreparedStmt(std::string(kLockCharacterRowSql), id);
    if (!rows)
    {
        return CharacterRepositoryError::QueryFailed;
    }
    if (!rows->Next())
    {
        return CharacterRepositoryError::NotFound;
    }
    if (rows->Get<std::uint32_t>("id") != id)
    {
        return CharacterRepositoryError::InvalidRow;
    }
    switch (LockCharacterSessionOwnership(id))
    {
        case CharacterSessionOwnership::Owned:
            return CharacterRepositoryError::None;
        case CharacterSessionOwnership::Superseded:
            ShowWarningFmt("character session: rejected superseded writer characterId={}", id);
            return CharacterRepositoryError::TransactionFailed;
        case CharacterSessionOwnership::Unavailable:
            break;
    }
    return CharacterRepositoryError::QueryFailed;
}

CharacterSaveResult ExecuteItemChangeStatements(
    std::uint32_t     characterId,
    const ItemChange& change)
{
    switch (change.kind)
    {
        case ItemChangeKind::AddItem:
        {
            std::unique_ptr<db::ResultSet> itemResult = db::PreparedStmt(
                std::string(kInsertServerItemSql),
                change.item.serverItemId,
                change.item.itemId,
                change.item.quantity,
                change.item.quality);
            if (itemResult == nullptr)
            {
                return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "inventory add item write failed" }, 0 };
            }

            std::uint64_t rowsAffected = itemResult->RowsAffected();
            if (change.item.modifiers.has_value())
            {
                const CharacterItemModifiers&  modifiers      = *change.item.modifiers;
                std::unique_ptr<db::ResultSet> modifierResult = db::PreparedStmt(
                    std::string(kInsertItemModifiersSql),
                    change.item.serverItemId,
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
                    return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "inventory modifier write failed" }, 0 };
                }
                rowsAffected += modifierResult->RowsAffected();
            }

            std::unique_ptr<db::ResultSet> inventoryResult = db::PreparedStmt(
                std::string(kInsertCharacterInventoryItemSql),
                characterId,
                change.packageId,
                change.item.serverItemId,
                change.slot);
            if (inventoryResult == nullptr)
            {
                return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "inventory add link write failed" }, 0 };
            }

            CharacterSaveResult result;
            result.rowsAffected = rowsAffected + inventoryResult->RowsAffected();
            return result;
        }
        case ItemChangeKind::AttachItem:
        {
            return MakeSaveResult(
                db::PreparedStmt(
                    std::string(kInsertCharacterInventoryItemSql),
                    characterId,
                    change.packageId,
                    change.item.serverItemId,
                    change.slot),
                "inventory attach item link failed");
        }
        case ItemChangeKind::RemoveItem:
        {
            if (!change.expectedQuantity.has_value())
            {
                return { CharacterRepositoryError::QueryFailed,
                         { db::DbError::QueryFailed, "inventory remove operation is incomplete" },
                         0 };
            }
            CharacterSaveResult result = MakeSaveResult(
                change.guardItemIdentity
                    ? db::PreparedStmt(
                          std::string(kDeleteGuardedCharacterInventoryItemSql),
                          characterId,
                          change.item.serverItemId,
                          *change.expectedQuantity,
                          change.item.itemId,
                          change.item.quality,
                          change.packageId)
                    : db::PreparedStmt(
                          std::string(kDeleteCharacterInventoryItemSql),
                          characterId,
                          change.item.serverItemId,
                          *change.expectedQuantity),
                "inventory remove item failed");
            if (result.Succeeded() && result.rowsAffected != 1)
            {
                return { CharacterRepositoryError::QueryFailed,
                         { db::DbError::QueryFailed, "inventory remove item was stale" },
                         result.rowsAffected };
            }
            if (result.Succeeded() && change.unlinkEquipmentReferences)
            {
                const CharacterSaveResult unlinked = MakeSaveResult(
                    db::PreparedStmt(std::string(kUnlinkCharacterInventoryEquipmentSql),
                                     characterId,
                                     change.item.serverItemId),
                    "inventory equipment unlink failed");
                if (!unlinked.Succeeded())
                {
                    return unlinked;
                }
                result.rowsAffected += unlinked.rowsAffected;
            }
            return result;
        }
        case ItemChangeKind::UpdateItemQuantity:
        {
            if (!change.expectedQuantity.has_value())
            {
                return { CharacterRepositoryError::QueryFailed,
                         { db::DbError::QueryFailed, "inventory quantity operation is incomplete" },
                         0 };
            }
            CharacterSaveResult result = MakeSaveResult(
                change.guardItemIdentity
                    ? db::PreparedStmt(
                          std::string(kUpdateGuardedServerItemQuantitySql),
                          change.item.quantity,
                          change.item.serverItemId,
                          *change.expectedQuantity,
                          change.item.itemId,
                          change.item.quality,
                          characterId,
                          change.packageId)
                    : db::PreparedStmt(
                          std::string(kUpdateServerItemQuantitySql),
                          change.item.quantity,
                          change.item.serverItemId,
                          *change.expectedQuantity,
                          characterId,
                          change.packageId),
                "inventory update quantity failed");
            if (result.Succeeded() && result.rowsAffected != 1)
            {
                return { CharacterRepositoryError::QueryFailed,
                         { db::DbError::QueryFailed, "inventory quantity update was stale" },
                         result.rowsAffected };
            }
            return result;
        }
        case ItemChangeKind::UpdateItemSlot:
            return MakeSaveResult(
                db::PreparedStmt(std::string(kUpdateCharacterInventorySlotSql), change.slot, change.item.serverItemId),
                "inventory update slot failed");
        case ItemChangeKind::UpdateItemDurability:
        {
            if (!change.item.modifiers.has_value() ||
                !change.expectedDurability.has_value())
            {
                return { CharacterRepositoryError::QueryFailed,
                         { db::DbError::QueryFailed, "inventory durability operation is incomplete" },
                         0 };
            }
            std::unique_ptr<db::ResultSet> update = db::PreparedStmt(
                std::string(kUpdateItemDurabilitySql),
                change.item.modifiers->durability,
                change.item.modifiers->spiritbind,
                change.item.serverItemId,
                *change.expectedDurability);
            CharacterSaveResult result = MakeSaveResult(
                std::move(update),
                "inventory durability update failed");
            if (result.Succeeded() && result.rowsAffected == 0)
            {
                // Missing rows load catalog durability; existing rows must retain the stale guard.
                result = MakeSaveResult(
                    db::PreparedStmt(
                        std::string(kInsertMissingItemDurabilitySql),
                        change.item.modifiers->durability,
                        change.item.modifiers->spiritbind,
                        change.item.serverItemId,
                        *change.expectedDurability),
                    "inventory durability modifier insert failed");
            }
            if (result.Succeeded() && result.rowsAffected != 1)
            {
                return { CharacterRepositoryError::QueryFailed,
                         { db::DbError::QueryFailed, "inventory durability update was stale" },
                         result.rowsAffected };
            }
            return result;
        }
        case ItemChangeKind::EquipItem:
            return MakeSaveResult(
                db::PreparedStmt(
                    std::string(kEquipCharacterInventoryItemSql),
                    characterId,
                    change.packageId,
                    change.slot,
                    change.item.serverItemId,
                    change.item.serverItemId),
                "inventory equip item failed");
    }

    return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "unknown operation" }, 0 };
}

namespace
{

CharacterTransactionResult runLockedTransaction(
    std::span<const std::uint32_t>              lockOrder,
    const std::function<CharacterSaveResult()>& work)
{
    CharacterTransactionResult result;
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction(
        [&]()
        {
            for (const std::uint32_t id : lockOrder)
            {
                result.save.error = LockCharacterRow(id);
                if (result.save.error != CharacterRepositoryError::None)
                {
                    result.save.dbStatus = { db::DbError::QueryFailed, "character lock failed" };
                    throw TransactionAbort{};
                }
            }
            result.save = work();
            if (!result.save.Succeeded())
            {
                throw TransactionAbort{};
            }
        },
        &detail);
    result.outcome = InventoryResultCode(detail);
    if (!committed && result.save.Succeeded())
    {
        result.save = { CharacterRepositoryError::TransactionFailed,
                        { db::DbError::TransactionFailed, "character transaction failed" },
                        result.save.rowsAffected };
    }
    return result;
}

// Detaches run before attaches so one instance can leave a stack and join another.
CharacterSaveResult writeItemChangePhase(
    std::uint32_t               characterId,
    std::span<const ItemChange> changes,
    bool                        attachPhase,
    std::uint64_t&              rowsAffected)
{
    for (const ItemChange& change : changes)
    {
        if (attachPhase != (change.kind == ItemChangeKind::AttachItem))
        {
            continue;
        }
        CharacterSaveResult written = ExecuteItemChangeStatements(characterId, change);
        if (!written.Succeeded())
        {
            written.rowsAffected += rowsAffected;
            return written;
        }
        rowsAffected += written.rowsAffected;
    }
    return {};
}

} // namespace

CharacterTransactionResult RunCharacterTransaction(
    std::uint32_t                               characterId,
    const std::function<CharacterSaveResult()>& work)
{
    return runLockedTransaction(std::span<const std::uint32_t>(&characterId, 1), work);
}

CharacterTransactionResult RunTwoCharacterTransaction(
    std::uint32_t                               first,
    std::uint32_t                               second,
    const std::function<CharacterSaveResult()>& work)
{
    const std::uint32_t lockOrder[2] = { std::min(first, second), std::max(first, second) };
    return runLockedTransaction(lockOrder, work);
}

CharacterSaveResult WriteItemChangesInCurrentTransaction(
    std::uint32_t               characterId,
    std::span<const ItemChange> changes)
{
    CharacterSaveResult result;
    for (const bool attachPhase : { false, true })
    {
        CharacterSaveResult written = writeItemChangePhase(characterId, changes, attachPhase, result.rowsAffected);
        if (!written.Succeeded())
        {
            return written;
        }
    }
    return result;
}

CharacterSaveResult WriteItemChangesWithExperienceInCurrentTransaction(
    std::uint32_t                      characterId,
    std::span<const ItemChange>        changes,
    const CharacterExperienceProgress& progress)
{
    CharacterSaveResult written = WriteItemChangesInCurrentTransaction(characterId, changes);
    if (!written.Succeeded())
    {
        return written;
    }
    CharacterSaveResult experience = SaveExperienceProgressInCurrentTransaction(std::span{ &progress, std::size_t{ 1 } });
    experience.rowsAffected += written.rowsAffected;
    return experience;
}

CharacterTransactionResult SaveItemChangesWithLoadout(
    std::uint32_t               characterId,
    std::span<const ItemChange> changes,
    const CharacterAppearance&  appearance,
    const CharacterVar*         marker)
{
    return RunCharacterTransaction(
        characterId,
        [&]() -> CharacterSaveResult
        {
            CharacterSaveResult step = WriteItemChangesInCurrentTransaction(characterId, changes);
            if (step.Succeeded())
            {
                step = SaveCharacterEquipmentAppearance(characterId, appearance);
            }
            if (step.Succeeded() && marker != nullptr)
            {
                step = SetCharacterVar(characterId, marker->name, marker->value, marker->expiry);
            }
            return step;
        });
}

CharacterSaveResult WriteItemTransferInCurrentTransaction(
    const CharacterItemChanges& first,
    const CharacterItemChanges& second)
{
    CharacterSaveResult result;
    for (const bool attachPhase : { false, true })
    {
        for (const CharacterItemChanges* owner : { &first, &second })
        {
            CharacterSaveResult written = writeItemChangePhase(owner->characterId, owner->changes, attachPhase, result.rowsAffected);
            if (!written.Succeeded())
            {
                return written;
            }
        }
    }
    return result;
}

CharacterSaveResult SaveStatusRowInCurrentTransaction(std::uint32_t characterId, const CharacterStatusEffect& row)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSavePlayerStatusEffectSql),
                         characterId,
                         row.statusId,
                         row.magnitude,
                         row.duration,
                         row.tick,
                         row.tier,
                         row.extra),
        "inventory status replacement failed");
}

namespace
{

const std::string kOwnedRawItemsSql =
    "SELECT inventory.item_package,inventory.slot," + std::string(kRawItemProjection) +
    " FROM chara_inventory AS inventory INNER JOIN item_instances AS item ON item.id=inventory.item_instance_id" +
    std::string(kRawItemJoins) +
    "WHERE inventory.character_id=? AND inventory.item_package IN (0,99) ORDER BY inventory.item_package,inventory.slot FOR UPDATE";

} // namespace

bool SameItemMetadata(const CharacterInventoryItem& left, const CharacterInventoryItem& right)
{
    const auto sameModifiers = [](const CharacterItemModifiers& a, const CharacterItemModifiers& b)
    {
        return a.durability == b.durability && a.mainQuality == b.mainQuality && a.subQuality == b.subQuality &&
               a.param1 == b.param1 && a.param2 == b.param2 && a.param3 == b.param3 &&
               a.spiritbind == b.spiritbind && a.materia == b.materia;
    };
    const auto sameDealing = [](const CharacterItemDealing& a, const CharacterItemDealing& b)
    {
        return a.dealingValue == b.dealingValue && a.dealingMode == b.dealingMode &&
               a.dealingAttached1 == b.dealingAttached1 && a.dealingAttached2 == b.dealingAttached2 &&
               a.dealingAttached3 == b.dealingAttached3 && a.dealingTag == b.dealingTag && a.bazaarMode == b.bazaarMode;
    };
    return left.itemId == right.itemId && left.quality == right.quality &&
           left.modifiers.has_value() == right.modifiers.has_value() &&
           (!left.modifiers || sameModifiers(*left.modifiers, *right.modifiers)) &&
           left.dealing.has_value() == right.dealing.has_value() &&
           (!left.dealing || sameDealing(*left.dealing, *right.dealing));
}

RawItem ReadRawItem(db::ResultSet& rows)
{
    RawItem result;
    auto&   item      = result.item;
    item.serverItemId = rows.Get<std::uint64_t>("server_id");
    item.itemId       = rows.Get<std::uint32_t>("item_id");
    item.quantity     = rows.Get<std::uint32_t>("quantity");
    item.quality      = rows.Get<std::uint8_t>("quality");
    if (!rows.IsNull("modifier_id"))
    {
        CharacterItemModifiers m;
        m.durability  = rows.Get<std::uint32_t>("durability");
        m.mainQuality = rows.Get<std::uint8_t>("main_quality");
        for (std::size_t i = 0; i < 3; ++i)
        {
            m.subQuality[i] = rows.Get<std::uint8_t>("sub_quality" + std::to_string(i + 1));
        }
        m.param1     = rows.Get<std::uint32_t>("param1");
        m.param2     = rows.Get<std::uint32_t>("param2");
        m.param3     = rows.Get<std::uint32_t>("param3");
        m.spiritbind = rows.Get<std::uint16_t>("spiritbind");
        for (std::size_t i = 0; i < 5; ++i)
        {
            m.materia[i] = rows.Get<std::uint16_t>("materia" + std::to_string(i + 1));
        }
        item.modifiers = m;
    }
    if (!rows.IsNull("dealing_id"))
    {
        item.dealing = CharacterItemDealing{
            rows.Get<std::uint8_t>("dealing_value"), rows.Get<std::uint8_t>("dealing_mode"), rows.Get<std::uint32_t>("dealing_attached1"), rows.Get<std::uint32_t>("dealing_attached2"), rows.Get<std::uint32_t>("dealing_attached3"), rows.Get<std::uint8_t>("dealing_tag"), rows.Get<std::uint8_t>("bazaar_mode")
        };
    }
    result.maxStack          = rows.Get<std::uint32_t>("max_stack");
    result.isRare            = rows.Get<bool>("is_rare");
    result.isExclusive       = rows.Get<bool>("is_exclusive");
    result.catalogDurability = rows.Get<std::uint32_t>("catalog_durability");
    return result;
}

std::optional<std::optional<CharacterItemModifiers>> ReadItemModifiers(const db::ResultSet& rset)
{
    // Outer empty means malformed; inner empty means the LEFT JOIN found no modifier row.
    if (rset.IsNull("modifierId"))
    {
        if (!rset.IsNull("catalog_durability"))
        {
            const std::uint32_t durability = rset.Get<std::uint32_t>("catalog_durability");
            if (durability > 0)
            {
                CharacterItemModifiers modifiers;
                modifiers.durability = durability;
                return std::optional<CharacterItemModifiers>{ modifiers };
            }
        }
        return std::optional<CharacterItemModifiers>{};
    }

    if (rset.IsNull("durability") || rset.IsNull("main_quality") || rset.IsNull("sub_quality1") || rset.IsNull("sub_quality2") || rset.IsNull("sub_quality3") || rset.IsNull("param1") || rset.IsNull("param2") || rset.IsNull("param3") || rset.IsNull("spiritbind") || rset.IsNull("materia1") || rset.IsNull("materia2") || rset.IsNull("materia3") || rset.IsNull("materia4") || rset.IsNull("materia5"))
    {
        return std::nullopt;
    }

    return std::optional<CharacterItemModifiers>{ CharacterItemModifiers{
        rset.Get<std::uint32_t>("durability"),
        rset.Get<std::uint8_t>("main_quality"),
        { rset.Get<std::uint8_t>("sub_quality1"), rset.Get<std::uint8_t>("sub_quality2"), rset.Get<std::uint8_t>("sub_quality3") },
        rset.Get<std::uint32_t>("param1"),
        rset.Get<std::uint32_t>("param2"),
        rset.Get<std::uint32_t>("param3"),
        rset.Get<std::uint16_t>("spiritbind"),
        { rset.Get<std::uint16_t>("materia1"), rset.Get<std::uint16_t>("materia2"), rset.Get<std::uint16_t>("materia3"), rset.Get<std::uint16_t>("materia4"), rset.Get<std::uint16_t>("materia5") } } };
}

std::optional<std::optional<CharacterItemDealing>> ReadItemDealing(const db::ResultSet& rset)
{
    if (rset.IsNull("bazaar_mode"))
    {
        return std::optional<CharacterItemDealing>{};
    }

    if (rset.IsNull("dealing_value") || rset.IsNull("dealing_mode") || rset.IsNull("dealing_attached1") || rset.IsNull("dealing_attached2") || rset.IsNull("dealing_attached3") || rset.IsNull("dealing_tag"))
    {
        return std::nullopt;
    }

    return std::optional<CharacterItemDealing>{ CharacterItemDealing{
        rset.Get<std::uint8_t>("dealing_value"),
        rset.Get<std::uint8_t>("dealing_mode"),
        rset.Get<std::uint32_t>("dealing_attached1"),
        rset.Get<std::uint32_t>("dealing_attached2"),
        rset.Get<std::uint32_t>("dealing_attached3"),
        rset.Get<std::uint8_t>("dealing_tag"),
        rset.Get<std::uint8_t>("bazaar_mode") } };
}

std::vector<RawItem> ReadOwnedRawItems(std::uint32_t id, CharacterRepositoryError& error)
{
    auto rows = db::PreparedStmt(kOwnedRawItemsSql, id);
    if (!rows || rows->Type() != db::ResultSetType::Select)
    {
        error = CharacterRepositoryError::QueryFailed;
        throw TransactionAbort{};
    }
    std::vector<RawItem> items;
    while (rows->Next())
    {
        auto item      = ReadRawItem(*rows);
        item.packageId = rows->Get<std::uint16_t>("item_package");
        item.slot      = rows->Get<std::uint16_t>("slot");
        if (item.item.serverItemId == 0 || item.item.quantity == 0 || rows->IsNull("max_stack"))
        {
            error = CharacterRepositoryError::InvalidRow;
            throw TransactionAbort{};
        }
        items.push_back(std::move(item));
    }
    return items;
}

bool InventoryRawBeforeMatches(
    std::uint32_t                        characterId,
    const CharacterCore&                 before,
    std::vector<InventoryRawBeforeItem>& rawBefore,
    bool&                                rawBeforePrepared,
    const std::vector<std::uint64_t>&    allocatedItemIds,
    CharacterRepositoryError&            error)
{
    const auto  owned = ReadOwnedRawItems(characterId, error);
    std::size_t count = 0;
    for (const auto& package : before.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageNormal || package.packageId == kCharacterItemPackageCurrencyCrystals)
        {
            count += package.items.size();
        }
    }
    if (owned.size() != count || (rawBeforePrepared && owned.size() != rawBefore.size()))
    {
        return false;
    }
    for (const auto& raw : owned)
    {
        if (rawBeforePrepared)
        {
            const auto expected = std::find_if(rawBefore.begin(), rawBefore.end(), [&](const auto& entry)
                                               {
                                                   return entry.packageId == raw.packageId && entry.slot == raw.slot;
                                               });
            if (expected == rawBefore.end() || expected->item.serverItemId != raw.item.serverItemId ||
                expected->item.quantity != raw.item.quantity || expected->catalogDurability != raw.catalogDurability ||
                !SameItemMetadata(expected->item, raw.item))
            {
                return false;
            }
            continue;
        }
        const auto pack = std::find_if(before.itemPackages.begin(), before.itemPackages.end(), [&](const auto& entry)
                                       {
                                           return entry.packageId == raw.packageId;
                                       });
        if (pack == before.itemPackages.end() || raw.slot >= pack->items.size())
        {
            return false;
        }
        const auto& item      = pack->items[raw.slot];
        auto        effective = raw.item;
        if (!effective.modifiers && raw.catalogDurability != 0)
        {
            CharacterItemModifiers modifiers;
            modifiers.durability = raw.catalogDurability;
            effective.modifiers  = modifiers;
        }
        if (item.serverItemId != effective.serverItemId || item.quantity != effective.quantity ||
            !SameItemMetadata(item, effective))
        {
            return false;
        }
    }
    if (!rawBeforePrepared)
    {
        for (const auto& raw : owned)
        {
            rawBefore.push_back({ raw.packageId, raw.slot, raw.item, raw.catalogDurability });
        }
        rawBeforePrepared = true;
    }
    for (const auto id : allocatedItemIds)
    {
        auto rows = db::PreparedStmt(std::string(kNormalLootAllocatedItemSql), id);
        if (!rows || rows->Type() != db::ResultSetType::Select)
        {
            error = CharacterRepositoryError::QueryFailed;
            throw TransactionAbort{};
        }
        if (rows->Next())
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] CharacterItemPackage* FindCharacterItemPackage(
    CharacterCore& character,
    std::uint16_t  packageId)
{
    for (CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == packageId)
        {
            return &itemPackage;
        }
    }

    return nullptr;
}

[[nodiscard]] const CharacterItemPackage* FindCharacterItemPackage(
    const CharacterCore& character,
    std::uint16_t        packageId)
{
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == packageId)
        {
            return &itemPackage;
        }
    }
    return nullptr;
}

[[nodiscard]] const CharacterItemPackage* FindNormalItemPackage(
    const CharacterCore& character)
{
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == kCharacterItemPackageNormal)
        {
            return &itemPackage;
        }
    }

    return nullptr;
}

CharacterSaveResult SaveEquipmentChangeInCurrentTransaction(const CharacterEquipmentChange& change)
{
    CharacterSaveResult total;
    // Adds a finished step's rows; a failed step becomes the whole result.
    const auto run = [&total](CharacterSaveResult step)
    {
        if (!step.Succeeded())
        {
            total = std::move(step);
            return false;
        }
        total.rowsAffected += step.rowsAffected;
        return true;
    };
    const auto unequip = [&change](std::uint16_t classId, std::uint16_t equipSlot)
    {
        return MakeSaveResult(
            db::PreparedStmt(std::string(kUnequipCharacterInventoryItemSql), change.characterId, classId, equipSlot),
            "equipment item removal failed");
    };

    if (change.changesClass &&
        !run(MakeSaveResult(
            db::PreparedStmt(std::string(kSavePlayerClassJobSql), change.classId, ClassIdValue<std::uint8_t>(change.jobId), change.characterId),
            "equipment class change failed")))
    {
        return total;
    }
    if (change.initializedLevels.has_value() && !run(SaveClassLevels(change.characterId, *change.initializedLevels)))
    {
        return total;
    }

    CharacterSaveResult equipmentResult =
        change.serverItemId.has_value()
            ? MakeSaveResult(
                  db::PreparedStmt(
                      std::string(kEquipCharacterInventoryItemSql),
                      change.characterId,
                      change.classId,
                      change.equipSlot,
                      *change.serverItemId,
                      *change.serverItemId),
                  "equipment item write failed")
            : unequip(change.classId, change.equipSlot);
    if (!run(std::move(equipmentResult)))
    {
        return total;
    }
    if (change.clearedEquipSlot.has_value() && !run(unequip(change.clearedClassId, *change.clearedEquipSlot)))
    {
        return total;
    }
    for (const CharacterEquipmentClearedSlot& shed : change.shedSlots)
    {
        if (!run(unequip(shed.classId, shed.equipSlot)))
        {
            return total;
        }
    }
    if (!run(SaveCharacterEquipmentAppearance(change.characterId, change.appearance)))
    {
        return total;
    }
    for (const CharacterHotbarChange& operation : change.hotbarChanges)
    {
        if (!run(operation.commandId == 0U
                     ? UnequipCommand(change.characterId, operation.classId, operation.hotbarSlot)
                     : EquipCommand(change.characterId, operation.classId, operation.hotbarSlot, operation.commandId, operation.recastTime)))
        {
            return total;
        }
    }
    return total;
}

CharacterSaveResult SaveCharacterEquipmentAppearance(
    std::uint32_t              characterId,
    const CharacterAppearance& appearance)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterEquipmentAppearanceSql),
            appearance.GetId(CharacterAppearanceSlot::MainHand),
            appearance.GetId(CharacterAppearanceSlot::OffHand),
            appearance.GetId(CharacterAppearanceSlot::HeadGear),
            appearance.GetId(CharacterAppearanceSlot::BodyGear),
            appearance.GetId(CharacterAppearanceSlot::HandsGear),
            appearance.GetId(CharacterAppearanceSlot::LegsGear),
            appearance.GetId(CharacterAppearanceSlot::FeetGear),
            appearance.GetId(CharacterAppearanceSlot::WaistGear),
            appearance.GetId(CharacterAppearanceSlot::NeckGear),
            appearance.GetId(CharacterAppearanceSlot::LeftWrist),
            appearance.GetId(CharacterAppearanceSlot::RightWrist),
            appearance.GetId(CharacterAppearanceSlot::LeftRingFinger),
            appearance.GetId(CharacterAppearanceSlot::RightRingFinger),
            appearance.GetId(CharacterAppearanceSlot::LeftEar),
            appearance.GetId(CharacterAppearanceSlot::RightEar),
            characterId),
        "equipment appearance write failed");
}

} // namespace bahamut::map
