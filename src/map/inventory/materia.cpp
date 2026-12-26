#include "materia.h"

#include "battle/spiritbond.h"
#include "item_persistence.h"
#include "session_lifecycle.h"

#include "db/database.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace bahamut::map
{

namespace
{

CharacterSaveResult materiaConversionRowsChanged()
{
    return { CharacterRepositoryError::InvalidRow, { db::DbError::QueryFailed, "materia conversion rows changed" }, 0 };
}

bool validMateriaConversionTransaction(const MateriaConversionTransaction& materiaTransaction)
{
    return materiaTransaction.characterId != 0 && materiaTransaction.before.id == materiaTransaction.characterId &&
           materiaTransaction.sourceServerItemId != 0 && materiaTransaction.resultItemId != 0 &&
           materiaTransaction.resultQuality >= 1 && materiaTransaction.resultQuality <= 4 && !materiaTransaction.changes.empty();
}

bool materiaConversionAdmissionMatches(const MateriaConversionTransaction& materiaTransaction, const CharacterCore& current)
{
    bool assimilator = false;
    bool source      = false;
    for (const auto& package : current.itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (package.packageId == kCharacterItemPackageKeyItems && item.itemId == kMateriaAssimilatorItemId && item.quantity != 0)
            {
                assimilator = true;
            }
            if (package.packageId == kCharacterItemPackageNormal && item.serverItemId == materiaTransaction.sourceServerItemId &&
                item.quantity == 1 && item.modifiers && item.modifiers->spiritbind == kSpiritbondMax &&
                (!item.dealing || (item.dealing->dealingValue == 0 && item.dealing->dealingMode == 0 &&
                                   item.dealing->bazaarMode == 0)))
            {
                source = true;
            }
        }
    }
    return assimilator && source && std::none_of(current.activeEquipment.entries.begin(), current.activeEquipment.entries.end(), [&](const auto& item)
                                                 {
                                                     return item.serverItemId == materiaTransaction.sourceServerItemId;
                                                 });
}

// The source is one exact instance, so its absence plus the exact output rows
// identify this conversion; a quantity match alone would not.
bool materiaConversionResultMatches(const MateriaConversionTransaction& materiaTransaction, const CharacterCore& current)
{
    const auto find = [&](std::uint64_t serverItemId) -> std::pair<const CharacterItemPackage*, const CharacterInventoryItem*>
    {
        for (const auto& package : current.itemPackages)
        {
            for (const auto& item : package.items)
            {
                if (item.serverItemId == serverItemId)
                {
                    return { &package, &item };
                }
            }
        }
        return { nullptr, nullptr };
    };
    return find(materiaTransaction.sourceServerItemId).second == nullptr &&
           std::all_of(materiaTransaction.changes.begin(), materiaTransaction.changes.end(), [&](const auto& change)
                       {
                           if (change.kind != ItemChangeKind::AddItem &&
                               change.kind != ItemChangeKind::UpdateItemQuantity)
                           {
                               return true;
                           }
                           const auto [package, row] = find(change.item.serverItemId);
                           return row != nullptr && package->packageId == change.packageId && row->itemId == change.item.itemId &&
                                  row->quality == change.item.quality && row->quantity == change.item.quantity;
                       });
}

void setMateriaConversionResultCode(MateriaConversionTransaction& materiaTransaction, MateriaConversionRepositoryResult& result, bool conflict)
{
    if (result.resultCode == InventorySaveResult::Saved && result.error == CharacterRepositoryError::None)
    {
        materiaTransaction.status = MateriaConversionStatus::Saved;
    }
    else if (result.resultCode == InventorySaveResult::Unknown)
    {
        materiaTransaction.status = MateriaConversionStatus::Unknown;
    }
    else
    {
        materiaTransaction.status = conflict ? MateriaConversionStatus::Conflict : MateriaConversionStatus::Unissued;
    }
    if (!result.Succeeded())
    {
        result.character.reset();
    }
}

} // namespace

MateriaConversionRepositoryResult SaveMateriaConversionInventory(MateriaConversionTransaction& materiaTransaction)
{
    MateriaConversionRepositoryResult result;
    if (!validMateriaConversionTransaction(materiaTransaction) || materiaTransaction.status != MateriaConversionStatus::Unissued)
    {
        return result;
    }
    materiaTransaction.status            = MateriaConversionStatus::Saving;
    bool                     conflict    = false;
    CharacterRepositoryError rawError    = CharacterRepositoryError::None;
    const auto               transaction = RunCharacterTransaction(materiaTransaction.characterId, [&]() -> CharacterSaveResult
                                                                   {
                                                         // The raw before state under the lock fixes the slots and instances the changes target.
                                                         if (!InventoryRawBeforeMatches(materiaTransaction.characterId, materiaTransaction.before, materiaTransaction.rawBefore, materiaTransaction.rawBeforePrepared, materiaTransaction.allocatedItemIds, rawError))
                                                         {
                                                             conflict = true;
                                                             return materiaConversionRowsChanged();
                                                         }
                                                         const auto current = LoadCharacterCore(materiaTransaction.characterId);
                                                         if (!current.Succeeded())
                                                         {
                                                             return { current.error, current.dbStatus, 0 };
                                                         }
                                                         if (!materiaConversionAdmissionMatches(materiaTransaction, *current.character))
                                                         {
                                                             conflict = true;
                                                             return materiaConversionRowsChanged();
                                                         }
                                                         const auto written = WriteItemChangesInCurrentTransaction(materiaTransaction.characterId, materiaTransaction.changes);
                                                         if (!written.Succeeded())
                                                         {
                                                             return written;
                                                         }
                                                         auto after = LoadCharacterCore(materiaTransaction.characterId);
                                                         if (!after.Succeeded())
                                                         {
                                                             return { after.error, after.dbStatus, written.rowsAffected };
                                                         }
                                                         result.character = std::move(after.character);
                                                         return written;
                                                                   });
    // A conflict is found before any write, so a lost rollback reply leaves nothing to resolve.
    result.resultCode = conflict ? InventorySaveResult::NotSaved : transaction.outcome;
    result.error      = rawError != CharacterRepositoryError::None ? rawError : transaction.save.error;
    setMateriaConversionResultCode(materiaTransaction, result, conflict);
    return result;
}

MateriaConversionRepositoryResult ReadMateriaConversionOutcomeFenced(MateriaConversionTransaction& materiaTransaction)
{
    MateriaConversionRepositoryResult result;
    if (!validMateriaConversionTransaction(materiaTransaction) ||
        (materiaTransaction.status != MateriaConversionStatus::Unknown && materiaTransaction.status != MateriaConversionStatus::Saved))
    {
        return result;
    }
    materiaTransaction.status         = MateriaConversionStatus::Saving;
    bool                     conflict = false;
    CharacterRepositoryError rawError = CharacterRepositoryError::None;
    const auto               read     = RunCharacterTransaction(materiaTransaction.characterId, [&]() -> CharacterSaveResult
                                                                {
                                                  if (InventoryRawBeforeMatches(materiaTransaction.characterId, materiaTransaction.before, materiaTransaction.rawBefore, materiaTransaction.rawBeforePrepared, materiaTransaction.allocatedItemIds, rawError))
                                                  {
                                                      result.resultCode = InventorySaveResult::NotSaved;
                                                      return {};
                                                  }
                                                  auto current = LoadCharacterCore(materiaTransaction.characterId);
                                                  if (!current.Succeeded())
                                                  {
                                                      return { current.error, current.dbStatus, 0 };
                                                  }
                                                  if (!materiaConversionResultMatches(materiaTransaction, *current.character))
                                                  {
                                                      conflict = true;
                                                      return materiaConversionRowsChanged();
                                                  }
                                                  result.resultCode = InventorySaveResult::Saved;
                                                  result.character  = std::move(current.character);
                                                  return {};
                                                                });
    result.error                      = rawError != CharacterRepositoryError::None ? rawError : read.save.error;
    if (read.outcome != InventorySaveResult::Saved || !read.save.Succeeded())
    {
        // Only a proven conflict is definite; a read that failed proves nothing.
        result.resultCode = conflict && read.outcome != InventorySaveResult::Unknown ? InventorySaveResult::NotSaved : InventorySaveResult::Unknown;
    }
    setMateriaConversionResultCode(materiaTransaction, result, conflict);
    return result;
}

CharacterTransactionResult SaveMateriaMeldInventory(
    std::uint32_t                 characterId,
    std::uint64_t                 equipmentServerItemId,
    const CharacterItemModifiers& melded,
    std::span<const ItemChange>   changes)
{
    return RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                   {
                                       const auto updated = db::PreparedStmt(std::string(kUpdateItemFirstMateriaSql), melded.materia[0], equipmentServerItemId);
                                       if (updated == nullptr)
                                       {
                                           return materiaConversionRowsChanged();
                                       }
                                       if (updated->RowsAffected() == 0)
                                       {
                                           // A row that already holds materia fails this insert on its primary key.
                                           const auto inserted = db::PreparedStmt(
                                               std::string(kInsertItemModifiersSql),
                                               equipmentServerItemId,
                                               melded.durability,
                                               melded.mainQuality,
                                               melded.subQuality[0],
                                               melded.subQuality[1],
                                               melded.subQuality[2],
                                               melded.param1,
                                               melded.param2,
                                               melded.param3,
                                               melded.spiritbind,
                                               melded.materia[0],
                                               melded.materia[1],
                                               melded.materia[2],
                                               melded.materia[3],
                                               melded.materia[4]);
                                           if (inserted == nullptr || inserted->RowsAffected() != 1)
                                           {
                                               return materiaConversionRowsChanged();
                                           }
                                       }
                                       return WriteItemChangesInCurrentTransaction(characterId, changes);
                                   });
}

} // namespace bahamut::map
