#pragma once

#include "actor/character_state.h"
#include "db/database.h"
#include "guildleve_journal.h"
#include "inventory/item_persistence.h"

#include <cstdint>
#include <span>
#include <utility>

namespace bahamut::test
{

// Test-only saves that write pending item changes in one plain transaction,
// without the character row lock the production saves take.

// Writes item changes and EXP in one transaction.
[[nodiscard]] inline map::CharacterSaveResult SaveItemChangesWithExperience(
    std::uint32_t                           characterId,
    std::span<const map::ItemChange>        changes,
    const map::CharacterExperienceProgress& experience)
{
    map::CharacterSaveResult workResult;
    const bool               saved = map::RunTransaction(
        [&]()
        {
            workResult = map::WriteItemChangesWithExperienceInCurrentTransaction(characterId, changes, experience);
            if (!workResult.Succeeded())
            {
                throw map::TransactionAbort{};
            }
        });
    if (workResult.error != map::CharacterRepositoryError::None)
    {
        return workResult;
    }
    return saved ? workResult : map::MakeTransactionFailure({ db::DbError::TransactionFailed, "save item changes and experience failed" }, workResult.rowsAffected);
}

// Writes item changes in one plain transaction.
[[nodiscard]] inline map::CharacterSaveResult SaveItemChanges(
    std::uint32_t                    characterId,
    std::span<const map::ItemChange> changes)
{
    map::CharacterSaveResult workResult;
    const bool               committed = map::RunTransaction(
        [&]()
        {
            workResult = map::WriteItemChangesInCurrentTransaction(characterId, changes);
            if (!workResult.Succeeded())
            {
                throw map::TransactionAbort{};
            }
        });

    if (workResult.error != map::CharacterRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return map::MakeTransactionFailure(
            { db::DbError::TransactionFailed, "save item changes transaction failed" }, workResult.rowsAffected);
    }
    return workResult;
}

// Writes one item change in its own plain transaction.
[[nodiscard]] inline map::CharacterSaveResult SaveItemChange(
    std::uint32_t          characterId,
    const map::ItemChange& change)
{
    map::CharacterSaveResult workResult;
    const bool               committed = map::RunTransaction(
        [&]()
        {
            workResult = map::ExecuteItemChangeStatements(characterId, change);
            if (!workResult.Succeeded())
            {
                throw map::TransactionAbort{};
            }
        });

    if (workResult.error != map::CharacterRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return map::MakeTransactionFailure(
            { db::DbError::TransactionFailed, "save item change transaction failed" }, workResult.rowsAffected);
    }
    return workResult;
}

// Writes a craft result and its item changes in one locked transaction, result first.
[[nodiscard]] inline map::CharacterTransactionResult SaveLocalCraftResult(
    std::uint32_t                               characterId,
    const map::LocalGuildleveCraftResultUpdate& update,
    std::span<const map::ItemChange>            changes = {})
{
    return map::RunCharacterTransaction(
        characterId,
        [&]() -> map::CharacterSaveResult
        {
            map::CharacterSaveResult saved = map::SaveLocalGuildleveCraftResultInCurrentTransaction(characterId, update);
            if (!saved.Succeeded())
            {
                return saved;
            }
            return map::WriteItemChangesInCurrentTransaction(characterId, changes);
        });
}

// Writes one equipment change in its own plain transaction.
[[nodiscard]] inline map::CharacterSaveResult SaveEquipmentChangeInTransaction(const map::CharacterEquipmentChange& change)
{
    map::CharacterSaveResult workResult;
    const bool               committed = map::RunTransaction(
        [&]()
        {
            workResult = map::SaveEquipmentChangeInCurrentTransaction(change);
            if (!workResult.Succeeded())
            {
                throw map::TransactionAbort{};
            }
        });

    if (workResult.error != map::CharacterRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return map::MakeTransactionFailure(
            { db::DbError::TransactionFailed, "save equipment change transaction failed" }, workResult.rowsAffected);
    }
    return workResult;
}

} // namespace bahamut::test
