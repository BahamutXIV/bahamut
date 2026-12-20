#include "armoire_persistence.h"

#include "retainer_storage.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

std::optional<ArmoireState> readStoredState(std::uint32_t characterId, CharacterRepositoryError& error)
{
    auto rows = db::PreparedStmt(std::string(kSelectArmoireStateSql), characterId);
    if (!rows || rows->Type() != db::ResultSetType::Select)
    {
        error = CharacterRepositoryError::QueryFailed;
        return std::nullopt;
    }
    ArmoireState state;
    while (rows->Next())
    {
        const auto id = rows->Get<std::uint32_t>("item_id");
        if (FindArmoireEntry(id) == nullptr || !state.storedIds.insert(id).second)
        {
            error = CharacterRepositoryError::InvalidRow;
            return std::nullopt;
        }
    }
    return state;
}

} // namespace

CharacterSaveResult LoadArmoireStateFenced(std::uint32_t characterId, ArmoireState& state)
{
    std::optional<ArmoireState> loaded;
    const auto                  transaction = RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                                                      {
                                                         CharacterRepositoryError error = CharacterRepositoryError::None;
                                                         loaded                         = readStoredState(characterId, error);
                                                         return loaded ? CharacterSaveResult{}
                                                                       : CharacterSaveResult{ error, { db::DbError::QueryFailed, "Armoire load failed" }, 0 };
                                                                      });
    if (transaction.outcome != InventorySaveResult::Saved || !transaction.save.Succeeded() || !loaded)
    {
        return transaction.save.Succeeded()
                   ? MakeTransactionFailure({ db::DbError::TransactionFailed, "Armoire fenced load failed" })
                   : transaction.save;
    }
    state = std::move(*loaded);
    return {};
}

ArmoireSettlementResult SaveArmoireOperation(
    const CharacterCore& before, const ArmoireState& storedBefore, std::uint32_t catalogId, const ArmoireCatalogItem& catalog, const ArmoirePlan& plan)
{
    ArmoireSettlementResult result;
    const auto              fail = [&](ArmoireReason reason, CharacterRepositoryError error = CharacterRepositoryError::InvalidRow)
    {
        result.reason = reason;
        return CharacterSaveResult{ error, { db::DbError::QueryFailed, "Armoire settlement failed" }, 0 };
    };
    if (!plan.planned || before.id == 0 || plan.after.id != before.id || FindArmoireEntry(catalogId) == nullptr)
    {
        result.reason = ArmoireReason::InvalidInput;
        return result;
    }
    const bool store  = !storedBefore.storedIds.contains(catalogId);
    const auto settle = [&]() -> CharacterSaveResult
    {
        std::vector<InventoryRawBeforeItem> rawBefore;
        bool                                rawBeforePrepared = false;
        CharacterRepositoryError            error             = CharacterRepositoryError::None;
        auto                                stored            = readStoredState(before.id, error);
        if (!stored)
        {
            return fail(ArmoireReason::RepositoryFailed, error);
        }
        if (stored->storedIds.contains(catalogId) != !store)
        {
            return fail(store ? ArmoireReason::AlreadyStored : ArmoireReason::NotStored);
        }
        if (stored->storedIds != storedBefore.storedIds)
        {
            return fail(ArmoireReason::StaleState);
        }
        if (store)
        {
            stored->storedIds.insert(catalogId);
        }
        else
        {
            stored->storedIds.erase(catalogId);
        }
        if (stored->storedIds != plan.storedAfter.storedIds)
        {
            return fail(ArmoireReason::InvalidInput);
        }
        auto metadata = db::PreparedStmt(
            "SELECT max_stack,is_rare,is_exclusive,durability FROM item WHERE item_id = ?", catalogId);
        if (!metadata || metadata->Type() != db::ResultSetType::Select)
        {
            return fail(ArmoireReason::RepositoryFailed, CharacterRepositoryError::QueryFailed);
        }
        if (!metadata->Next() || metadata->Get<std::uint32_t>("max_stack") != catalog.maxStack ||
            metadata->Get<bool>("is_rare") != catalog.isRare || metadata->Get<bool>("is_exclusive") != catalog.isExclusive ||
            metadata->Get<std::uint32_t>("durability") != catalog.durability)
        {
            return fail(ArmoireReason::StaleState);
        }
        try
        {
            const std::vector<std::uint64_t> allocated = store ? std::vector<std::uint64_t>{}
                                                               : std::vector{ plan.generatedServerItemId };
            if (!InventoryRawBeforeMatches(before.id, before, rawBefore, rawBeforePrepared, allocated, error))
            {
                return fail(ArmoireReason::StaleState);
            }
        }
        catch (const TransactionAbort&)
        {
            return fail(ArmoireReason::RepositoryFailed, error);
        }
        const auto removed = std::find_if(plan.changes.begin(), plan.changes.end(), [](const auto& change)
                                          {
                                              return change.kind == ItemChangeKind::RemoveItem;
                                          });
        if (store)
        {
            if (removed == plan.changes.end() || !removed->guardItemIdentity || !removed->unlinkEquipmentReferences)
            {
                return fail(ArmoireReason::InvalidInput);
            }
            auto equipment = db::PreparedStmt(std::string(kLockEquippedItemSql), before.id, removed->item.serverItemId);
            if (!equipment || equipment->Type() != db::ResultSetType::Select)
            {
                return fail(ArmoireReason::RepositoryFailed, CharacterRepositoryError::QueryFailed);
            }
            if (equipment->Next())
            {
                return fail(ArmoireReason::Equipped);
            }
        }
        CharacterSaveResult written = WriteItemChangesInCurrentTransaction(before.id, plan.changes);
        if (!written.Succeeded())
        {
            return written;
        }
        const CharacterSaveResult membership = MakeSaveResult(db::PreparedStmt(
                                                                  std::string(store ? kInsertArmoireItemSql : kDeleteArmoireItemSql), before.id, catalogId),
                                                              "Armoire membership write failed");
        if (!membership.Succeeded() || membership.rowsAffected != 1)
        {
            return fail(ArmoireReason::RepositoryFailed, CharacterRepositoryError::QueryFailed);
        }
        written.rowsAffected += membership.rowsAffected;
        result.reason = ArmoireReason::None;
        return written;
    };
    const CharacterTransactionResult transaction = RunCharacterTransaction(before.id, settle);
    result.resultCode                            = transaction.outcome;
    if (result.resultCode == InventorySaveResult::Unknown)
    {
        result.reason = ArmoireReason::RepositoryUncertain;
    }
    else if (!transaction.save.Succeeded() && result.reason == ArmoireReason::None)
    {
        result.reason = ArmoireReason::RepositoryFailed;
    }
    return result;
}

} // namespace bahamut::map
