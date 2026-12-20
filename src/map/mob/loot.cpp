#include "loot.h"

#include "inventory/item_persistence.h"
#include "session_lifecycle.h"

#include "db/database.h"

#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::map
{

namespace
{

[[noreturn]] void normalLootAbort(NormalLootRepositoryResult& result, CharacterRepositoryError error)
{
    result.error = error;
    throw TransactionAbort{};
}

std::optional<CharacterVar> readNormalLootReceipt(std::uint32_t id, const std::string& name, NormalLootRepositoryResult& result)
{
    auto rows = db::PreparedStmt(std::string(kLockGenericCharacterVarSql), id, name);
    if (!rows || rows->Type() != db::ResultSetType::Select)
    {
        normalLootAbort(result, CharacterRepositoryError::QueryFailed);
    }
    if (!rows->Next())
    {
        return std::nullopt;
    }
    if (rows->IsNull("stored_name") || rows->IsNull("value") || rows->IsNull("expiry"))
    {
        normalLootAbort(result, CharacterRepositoryError::InvalidRow);
    }
    CharacterVar marker{ rows->GetBlobBytes("stored_name"), rows->Get<std::int32_t>("value"), rows->Get<std::uint32_t>("expiry") };
    if (marker.name.empty() || rows->Next())
    {
        normalLootAbort(result, CharacterRepositoryError::InvalidRow);
    }
    return marker;
}

void lockNormalLootCharacter(std::uint32_t id, NormalLootRepositoryResult& result)
{
    GenericVarTransactionContext context{ true, false };
    const auto                   locked = LockGenericCharacterVarOwner(id, context);
    if (!locked.Pending())
    {
        normalLootAbort(result, locked.error);
    }
}

bool normalLootBeforeMatches(NormalLootTransaction& transaction, NormalLootRepositoryResult& result)
{
    return InventoryRawBeforeMatches(transaction.characterId, transaction.before, transaction.rawBefore, transaction.rawBeforePrepared, transaction.allocatedItemIds, result.error);
}

void loadCurrentNormalLootInventory(NormalLootRepositoryResult& result, std::uint32_t id)
{
    const auto loaded = LoadCharacterCore(id);
    if (!loaded.Succeeded())
    {
        normalLootAbort(result, loaded.error);
    }
    result.character = loaded.character;
}

bool validNormalLootTransaction(const NormalLootTransaction& transaction)
{
    return transaction.sharedStatus && transaction.characterId != 0 && transaction.before.id == transaction.characterId &&
           transaction.markerName.size() == 61 && IsNormalLootReceiptName(transaction.markerName) &&
           !transaction.changes.empty();
}

NormalLootResultCode normalLootTransactionResultCode(const InventoryTransactionDetail& detail)
{
    if (detail.committed)
    {
        return NormalLootResultCode::Saved;
    }
    if (!detail.started || (!detail.commitAttempted && detail.rollbackAcknowledged && detail.errorNumber != db::kServerGoneErrorNumber && detail.errorNumber != db::kServerLostErrorNumber))
    {
        return NormalLootResultCode::NotSaved;
    }
    return NormalLootResultCode::Unknown;
}

void setNormalLootResultCode(NormalLootTransaction& transaction, NormalLootRepositoryResult& result)
{
    auto& sharedStatus = *transaction.sharedStatus;
    if (result.resultCode == NormalLootResultCode::Saved)
    {
        sharedStatus.status = NormalLootStatus::Saved;
        sharedStatus.saved  = true;
    }
    else if (result.resultCode == NormalLootResultCode::NotSaved)
    {
        sharedStatus.status        = NormalLootStatus::Unissued;
        sharedStatus.mayHaveIssued = false;
    }
    else if (result.resultCode == NormalLootResultCode::Conflict)
    {
        sharedStatus.status = NormalLootStatus::Conflict;
    }
    else
    {
        sharedStatus.status = NormalLootStatus::Unknown;
    }
    if (!result.Succeeded())
    {
        result.character.reset();
    }
}

} // namespace

NormalLootRepositoryResult SaveNormalLootInventory(NormalLootTransaction& transaction)
{
    NormalLootRepositoryResult result;
    if (!validNormalLootTransaction(transaction) || transaction.sharedStatus->status != NormalLootStatus::Unissued || transaction.sharedStatus->mayHaveIssued)
    {
        return result;
    }
    transaction.sharedStatus->status = NormalLootStatus::Saving;
    InventoryTransactionDetail detail;
    const bool                 committed  = RunTransaction([&]
                                                           {
                                              lockNormalLootCharacter(transaction.characterId, result);
                                              if (readNormalLootReceipt(transaction.characterId, transaction.markerName, result))
                                              {
                                                  result.resultCode = NormalLootResultCode::Conflict;
                                                  normalLootAbort(result, CharacterRepositoryError::InvalidRow);
                                              }
                                              if (!normalLootBeforeMatches(transaction, result))
                                              {
                                                  result.resultCode = NormalLootResultCode::Conflict;
                                                  normalLootAbort(result, CharacterRepositoryError::InvalidRow);
                                              }
                                              // Set before the first inventory statement, while Saving still blocks
                                              // reentrant admission/tick/retry from starting a nested transaction.
                                              transaction.sharedStatus->mayHaveIssued = true;
                                              for (const auto& change : transaction.changes)
                                              {
                                                  const auto saved = ExecuteItemChangeStatements(transaction.characterId, change);
                                                  if (!saved.Succeeded() || saved.rowsAffected == 0)
                                                  {
                                                      normalLootAbort(result, saved.Succeeded() ? CharacterRepositoryError::InvalidRow : saved.error);
                                                  }
                                              }
                                              const auto marker = SetCharacterVar(transaction.characterId, transaction.markerName, 1, 0);
                                              if (!marker.Succeeded())
                                              {
                                                  normalLootAbort(result, marker.error);
                                              }
                                              const auto receipt = readNormalLootReceipt(transaction.characterId, transaction.markerName, result);
                                              if (!receipt || receipt->name != transaction.markerName || receipt->value != 1 || receipt->expiry != 0)
                                              {
                                                  normalLootAbort(result, CharacterRepositoryError::InvalidRow);
                                              }
                                              loadCurrentNormalLootInventory(result, transaction.characterId);
                                                           },
                                                           &detail);
    const auto                 resultCode = normalLootTransactionResultCode(detail);
    if (result.resultCode != NormalLootResultCode::Conflict || resultCode == NormalLootResultCode::Unknown)
    {
        result.resultCode = resultCode;
    }
    if (!committed && result.error == CharacterRepositoryError::None)
    {
        result.error = CharacterRepositoryError::TransactionFailed;
    }
    setNormalLootResultCode(transaction, result);
    return result;
}

NormalLootRepositoryResult ReadNormalLootOutcomeFenced(NormalLootTransaction& transaction)
{
    NormalLootRepositoryResult result;
    if (!validNormalLootTransaction(transaction) || transaction.sharedStatus->status == NormalLootStatus::Saving ||
        transaction.sharedStatus->status == NormalLootStatus::Terminal || transaction.sharedStatus->status == NormalLootStatus::Conflict ||
        (!transaction.sharedStatus->mayHaveIssued && transaction.sharedStatus->status != NormalLootStatus::Unknown))
    {
        return result;
    }
    transaction.sharedStatus->status = NormalLootStatus::Saving;
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction([&]
                                                          {
                                              lockNormalLootCharacter(transaction.characterId, result);
                                              const auto marker = readNormalLootReceipt(transaction.characterId, transaction.markerName, result);
                                              if (marker)
                                              {
                                                  if (!transaction.sharedStatus->mayHaveIssued || marker->name != transaction.markerName || marker->value != 1 || marker->expiry != 0)
                                                  {
                                                      // A failed pre-issue owner may prove absence, never take another
                                                      // transaction's collated completion as its own authority.
                                                      result.resultCode = NormalLootResultCode::Conflict;
                                                      normalLootAbort(result, CharacterRepositoryError::InvalidRow);
                                                  }
                                                  result.resultCode = NormalLootResultCode::Saved;
                                                  loadCurrentNormalLootInventory(result, transaction.characterId);
                                              }
                                              else if (normalLootBeforeMatches(transaction, result))
                                              {
                                                  result.resultCode = NormalLootResultCode::NotSaved;
                                              }
                                              else
                                              {
                                                  result.resultCode = NormalLootResultCode::Conflict;
                                                  normalLootAbort(result, CharacterRepositoryError::InvalidRow);
                                              }
                                                          },
                                                          &detail);
    if (!committed)
    {
        if (result.resultCode != NormalLootResultCode::Conflict ||
            normalLootTransactionResultCode(detail) == NormalLootResultCode::Unknown)
        {
            result.resultCode = NormalLootResultCode::Unknown;
        }
        if (result.error == CharacterRepositoryError::None)
        {
            result.error = CharacterRepositoryError::TransactionFailed;
        }
    }
    setNormalLootResultCode(transaction, result);
    return result;
}

bool CleanupNormalLootReceipt(NormalLootTransaction& transaction)
{
    if (!transaction.sharedStatus || transaction.sharedStatus->status != NormalLootStatus::Terminal ||
        !transaction.sharedStatus->saved || transaction.sharedStatus->cleanupInProgress)
    {
        return false;
    }
    transaction.sharedStatus->cleanupInProgress = true;
    NormalLootRepositoryResult result;
    InventoryTransactionDetail detail;
    const bool                 cleaned          = RunTransaction([&]
                                                                 {
                                            lockNormalLootCharacter(transaction.characterId, result);
                                            const auto marker = readNormalLootReceipt(transaction.characterId, transaction.markerName, result);
                                            if (!marker)
                                            {
                                                return;
                                            }
                                            if (marker->name != transaction.markerName || marker->value != 1 || marker->expiry != 0)
                                            {
                                                normalLootAbort(result, CharacterRepositoryError::InvalidRow);
                                            }
                                            auto removed = db::PreparedStmt(std::string(kDeleteNormalLootReceiptSql), transaction.characterId, transaction.markerName);
                                            if (!removed || removed->Type() != db::ResultSetType::Update || removed->RowsAffected() != 1)
                                            {
                                                normalLootAbort(result, CharacterRepositoryError::QueryFailed);
                                            }
                                                                 },
                                                                 &detail);
    transaction.sharedStatus->cleanupInProgress = false;
    return cleaned;
}

} // namespace bahamut::map
