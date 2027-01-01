#include "guildleve_items.h"

#include "guildleve_journal.h"
#include "item_persistence.h"
#include "parameter_data.h"
#include "session_lifecycle.h"

#include "db/database.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

// Experience persistence writes every class and the rested pool, so a copy behind the rows must not save.
// Rested EXP accrues live and is saved later, so only a larger saved pool marks the copy stale.
bool savedExperienceMoved(const CharacterCore& current, const CharacterCore& before)
{
    if (current.restBonus > before.restBonus || current.restBonusCheckpoint > before.restBonusCheckpoint)
    {
        return true;
    }
    for (unsigned int classId = 0; classId <= 255; ++classId)
    {
        const auto id = ClassIdFromValue(classId);
        if (current.classExperience.GetExperienceForClassId(id) != before.classExperience.GetExperienceForClassId(id) ||
            current.classLevels.GetLevelForClassId(id) != before.classLevels.GetLevelForClassId(id))
        {
            return true;
        }
    }
    return false;
}

} // namespace

CharacterTransactionResult SaveRegionalGuildleveCompletion(
    std::uint32_t                      characterId,
    CharacterRegionalGuildleve&        journal,
    const CharacterCore*               before,
    const CharacterExperienceProgress* experience,
    bool&                              stale,
    bool&                              replayed)
{
    using State     = CharacterRegionalGuildleve::AttemptState;
    stale           = false;
    replayed        = false;
    const bool pays = before != nullptr && experience != nullptr;
    return RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                   {
                                       auto found = db::PreparedStmt(std::string(kFindCharacterRegionalGuildleveForUpdateSql), characterId, journal.slot, journal.guildleveId);
                                       if (!found)
                                       {
                                           return MakeQueryFailure("find regional guildleve failed");
                                       }
                                       if (found->Next())
                                       {
                                           // An earlier commit whose reply was lost owns the reward and the EXP flag.
                                           if (const auto saved = DecodeRegionalGuildleve(*found); saved && saved->state == State::Completed && journal.state == State::Completed &&
                                                                                                   saved->attemptCount == journal.attemptCount && saved->completionTime == journal.completionTime)
                                           {
                                               journal  = *saved;
                                               replayed = true;
                                               return {};
                                           }
                                       }
                                       journal.expPaid = pays;
                                       auto completed  = SaveRegionalGuildleveInCurrentTransaction(characterId, journal);
                                       if (!completed.Succeeded() || !pays)
                                       {
                                           return completed;
                                       }
                                       const auto loaded = LoadCharacterCore(characterId);
                                       if (!loaded.Succeeded() || savedExperienceMoved(*loaded.character, *before))
                                       {
                                           stale = true;
                                           return { CharacterRepositoryError::TransactionFailed, {}, 0 };
                                       }
                                       auto applied       = *experience;
                                       applied.checkpoint = std::max(applied.checkpoint, before->restBonusCheckpoint);
                                       const auto written = SaveExperienceProgressInCurrentTransaction(std::span{ &applied, std::size_t{ 1 } });
                                       return written.Succeeded() ? completed : written;
                                   });
}

CharacterSaveResult SaveLocalGuildleveTerminal(std::uint32_t                              characterId,
                                               const LocalGuildleveTerminalReceipt&       expected,
                                               std::span<const MapLuaLocalGuildleveEntry> definitions,
                                               std::span<const ItemChange>                changes,
                                               InventorySaveResult&                       resultCode,
                                               bool&                                      replayed)
{
    replayed      = false;
    const auto tx = RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                            {
                                                const auto terminal = SaveLocalGuildleveTerminalInCurrentTransaction(characterId, expected, definitions, replayed);
                                                if (!terminal.Succeeded())
                                                {
                                                    return terminal;
                                                }
                                                std::uint64_t           granted = 0;
                                                std::set<std::uint64_t> instances;
                                                if (!replayed)
                                                {
                                                    for (const auto& operation : changes)
                                                    {
                                                        const auto package = expected.rewardItemId >= 1000000 && expected.rewardItemId <= 1999999 ? kCharacterItemPackageCurrencyCrystals : expected.rewardItemId >= 2000001 && expected.rewardItemId <= 2002048 ? kCharacterItemPackageKeyItems
                                                                                                                                                                                                                                                                 : kCharacterItemPackageNormal;
                                                        if (operation.packageId != package || operation.item.itemId != expected.rewardItemId || operation.item.quality != 1 ||
                                                            !operation.item.serverItemId || !instances.insert(operation.item.serverItemId).second ||
                                                            operation.unlinkEquipmentReferences || operation.expectedDurability)
                                                        {
                                                            throw TransactionAbort{};
                                                        }
                                                        if (operation.kind == ItemChangeKind::AddItem)
                                                        {
                                                            granted += operation.item.quantity;
                                                        }
                                                        else if (operation.kind == ItemChangeKind::UpdateItemQuantity && operation.expectedQuantity &&
                                                                 operation.item.quantity > *operation.expectedQuantity)
                                                        {
                                                            auto row = db::PreparedStmt("SELECT item.item_id,item.quality FROM item_instances item INNER JOIN chara_inventory inventory ON inventory.item_instance_id=item.id WHERE inventory.character_id=? AND inventory.item_package=? AND inventory.slot=? AND item.id=? AND item.quantity=? FOR UPDATE",
                                                                                        characterId,
                                                                                        operation.packageId,
                                                                                        operation.slot,
                                                                                        operation.item.serverItemId,
                                                                                        *operation.expectedQuantity);
                                                            if (!row || !row->Next() || row->IsNull("item_id") || row->IsNull("quality") ||
                                                                row->Get<std::uint32_t>("item_id") != expected.rewardItemId || row->Get<std::uint16_t>("quality") != 1 || row->Next())
                                                            {
                                                                throw TransactionAbort{};
                                                            }
                                                            granted += operation.item.quantity - *operation.expectedQuantity;
                                                        }
                                                        else
                                                        {
                                                            throw TransactionAbort{};
                                                        }
                                                    }
                                                }
                                                if (!replayed && granted != expected.rewardQuantity)
                                                {
                                                    throw TransactionAbort{};
                                                }
                                                if (replayed)
                                                {
                                                    return terminal;
                                                }
                                                return WriteItemChangesInCurrentTransaction(characterId, changes);
                                            });
    resultCode    = tx.outcome;
    return tx.save;
}

namespace
{

CharacterSaveResult guildleveItemRemovalsInCurrentTransaction(
    const CharacterCore& character, const std::uint16_t guildleveId, const std::uint16_t attemptCount, std::vector<InventoryOperation>& removals)
{
    std::vector<GuildleveAttemptItemReceipt> receipts;
    const auto                               read = ReadGuildleveAttemptItemsInCurrentTransaction(character.id, guildleveId, attemptCount, receipts);
    if (!read.Succeeded())
    {
        return read;
    }
    std::vector<GuildleveInteractionItemReceipt> stages;
    const auto                                   stageRead = ReadGuildleveInteractionItemsInCurrentTransaction(character.id, guildleveId, attemptCount, stages);
    if (!stageRead.Succeeded())
    {
        return stageRead;
    }
    std::vector<GuildleveGatherAction> gathers;
    const auto                         gatherRead = ReadGuildleveGatherActionsInCurrentTransaction(character.id, guildleveId, attemptCount, gathers);
    if (!gatherRead.Succeeded())
    {
        return gatherRead;
    }
    std::vector<GuildleveInteractionItemReceipt> outputs;
    for (const auto& receipt : receipts)
    {
        outputs.push_back({ receipt.itemId, receipt.itemInstanceId, receipt.quantity, receipt.consumed });
    }
    for (const auto& stage : stages)
    {
        if (std::any_of(receipts.begin(), receipts.end(), [&](const auto& receipt)
                        {
                            return receipt.itemInstanceId == stage.itemInstanceId;
                        }))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        outputs.push_back(stage);
    }
    for (const auto& gather : gathers)
    {
        if (!gather.itemAcquisition)
        {
            continue;
        }
        if (std::any_of(outputs.begin(), outputs.end(), [&](const auto& old)
                        {
                            return old.itemInstanceId == gather.itemInstanceId;
                        }))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        outputs.push_back({ gather.itemId, gather.itemInstanceId, gather.quantity, gather.consumed });
    }
    const auto* normal = FindNormalItemPackage(character);
    if (!normal)
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    for (const auto& receipt : outputs)
    {
        if (receipt.consumed || receipt.itemInstanceId == 0 || receipt.quantity == 0)
        {
            continue;
        }
        const auto found = std::find_if(normal->items.begin(), normal->items.end(), [&](const auto& item)
                                        {
                                            return item.serverItemId == receipt.itemInstanceId;
                                        });
        if (found == normal->items.end())
        {
            continue;
        }
        const bool gathered = std::any_of(gathers.begin(), gathers.end(), [&](const auto& action)
                                          {
                                              return action.itemAcquisition && action.itemInstanceId == receipt.itemInstanceId;
                                          });
        if (found->itemId != receipt.itemId || found->quantity < receipt.quantity || found->quality != (gathered ? 1 : 0))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        InventoryOperation removal;
        removal.kind         = InventoryOperationKind::RemoveItemAtSlot;
        removal.packageId    = kCharacterItemPackageNormal;
        removal.slot         = static_cast<std::uint16_t>(std::distance(normal->items.begin(), found));
        removal.serverItemId = receipt.itemInstanceId;
        removal.itemId       = receipt.itemId;
        removal.quantity     = receipt.quantity;
        removal.quality      = found->quality;
        removals.push_back(removal);
    }
    // Removing higher slots first preserves each lower exact slot in this batch.
    std::sort(removals.begin(), removals.end(), [](const auto& a, const auto& b)
              {
                  return a.slot > b.slot;
              });
    return {};
}

} // namespace

CharacterSaveResult BuildGuildleveAttemptItemRemovals(
    const CharacterCore& character, const std::uint16_t guildleveId, const std::uint16_t attemptCount, std::vector<InventoryOperation>& removals)
{
    CharacterSaveResult result;
    const bool          committed = RunTransaction([&]()
                                                   {
                                              result.error = LockCharacterRow(character.id);
                                              if (result.error != CharacterRepositoryError::None)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              result = guildleveItemRemovalsInCurrentTransaction(character, guildleveId, attemptCount, removals);
                                              if (!result.Succeeded())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                                   });
    if (!committed && result.Succeeded())
    {
        return MakeTransactionFailure({ db::DbError::TransactionFailed, "read guildleve outputs failed" });
    }
    return result;
}

namespace
{

// Checks the one gathered output row, binds its instance id to the action and
// records the action in the caller's transaction.
CharacterSaveResult recordGuildleveGatherOutputInCurrentTransaction(
    const std::uint32_t               characterId,
    const std::span<const ItemChange> changes,
    GuildleveGatherActionUpdate&      update)
{
    if (update.action.itemAcquisition)
    {
        const auto output = std::ranges::find_if(changes, [&](const auto& change)
                                                 {
                                                     return change.kind == ItemChangeKind::AddItem && change.packageId == kCharacterItemPackageNormal && change.item.itemId == update.action.itemId;
                                                 });
        const auto adds   = std::ranges::count_if(changes, [&](const auto& change)
                                                  {
                                                    return change.kind == ItemChangeKind::AddItem && change.item.itemId == update.action.itemId;
                                                  });
        if (output == changes.end() || output->item.quantity != 1 || output->item.quality != 1 || !output->item.serverItemId || adds != 1)
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        update.action.itemInstanceId = output->item.serverItemId;
    }
    return RecordGuildleveGatherActionInCurrentTransaction(characterId, update);
}

} // namespace

CharacterTransactionResult SaveGuildleveGatherAward(
    const std::uint32_t                characterId,
    const std::span<const ItemChange>  changes,
    const CharacterExperienceProgress& experience,
    GuildleveGatherActionUpdate&       update)
{
    return RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                   {
                                       CharacterSaveResult recorded = recordGuildleveGatherOutputInCurrentTransaction(characterId, changes, update);
                                       if (!recorded.Succeeded() || update.replayed)
                                       {
                                           return recorded;
                                       }
                                       return WriteItemChangesWithExperienceInCurrentTransaction(characterId, changes, experience);
                                   });
}

GuildleveGatherResolveResult ResolveGuildleveGatherAction(std::uint32_t characterId, const GuildleveGatherActionUpdate& captured)
{
    GuildleveGatherResolveResult output;
    const bool                   committed = RunTransaction([&]()
                                                            {
                                              output.save.error = LockCharacterRow(characterId);
                                              if (!output.save.Succeeded())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              std::vector<GuildleveGatherAction> actions;
                                              output.save = ReadGuildleveGatherActionsInCurrentTransaction(characterId, captured.journal.guildleveId, captured.journal.attemptCount, actions);
                                              if (!output.save.Succeeded())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto& expected = captured.action;
                                              const auto  found    = std::find_if(actions.begin(), actions.end(), [&](const auto& action)
                                                                                  {
                                                                                  return action.dolSessionId == expected.dolSessionId && action.stepSequence == expected.stepSequence;
                                                                                  });
                                              if (found == actions.end())
                                              {
                                                  return;
                                              }
                                              if (found->sourceActorId != expected.sourceActorId || found->gatheringPointId != expected.gatheringPointId || found->aimSlot != expected.aimSlot || found->itemAcquisition != expected.itemAcquisition || found->itemId != expected.itemId || found->quantity != expected.quantity || found->quality != expected.quality || found->acquiredAt != expected.acquiredAt || found->consumed)
                                              {
                                                  output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                  throw TransactionAbort{};
                                              }
                                              const auto loaded = LoadCharacterCore(characterId);
                                              if (!loaded.Succeeded())
                                              {
                                                  output.save.error = loaded.error;
                                                  throw TransactionAbort{};
                                              }
                                              const auto                  journal = std::find_if(loaded.character->regionalGuildleves.begin(), loaded.character->regionalGuildleves.end(), [&](const auto& row)
                                                                                                 {
                                                                                    return row.guildleveId == captured.journal.guildleveId && row.attemptCount == captured.journal.attemptCount;
                                                                                                 });
                                              std::array<std::uint8_t, 4> counts{};
                                              const auto*                 normal = FindNormalItemPackage(*loaded.character);
                                              for (const auto& action : actions)
                                              {
                                                  if (action.consumed || action.acquiredAt < captured.journal.startTime || action.acquiredAt >= captured.deadlineUtc || counts[action.aimSlot] >= captured.journal.aimTargets[action.aimSlot])
                                                  {
                                                      output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                      throw TransactionAbort{};
                                                  }
                                                  ++counts[action.aimSlot];
                                                  output.finalProgressTimeUtc = std::max(output.finalProgressTimeUtc, action.acquiredAt);
                                                  if (action.itemAcquisition && (!normal || std::none_of(normal->items.begin(), normal->items.end(), [&](const auto& item)
                                                                                                         {
                                                                                                             return item.serverItemId == action.itemInstanceId && item.itemId == action.itemId && item.quantity == 1 && item.quality == 1;
                                                                                                         })))
                                                  {
                                                      output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                      throw TransactionAbort{};
                                                  }
                                              }
                                              auto expectedProgress = captured.journal.aimCurrent;
                                              if (expected.aimSlot >= expectedProgress.size() || expectedProgress[expected.aimSlot] >= captured.journal.aimTargets[expected.aimSlot])
                                              {
                                                  output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                  throw TransactionAbort{};
                                              }
                                              // The receipt saves one increment from its captured shared baseline.
                                              ++expectedProgress[expected.aimSlot];
                                              for (std::size_t slot = 0; slot < counts.size(); ++slot)
                                              {
                                                  if (counts[slot] > expectedProgress[slot])
                                                  {
                                                      output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                      throw TransactionAbort{};
                                                  }
                                              }
                                              if (journal == loaded.character->regionalGuildleves.end() || journal->state != CharacterRegionalGuildleve::AttemptState::Active || journal->startTime != captured.journal.startTime || journal->difficulty != captured.journal.difficulty || journal->aimTargets != captured.journal.aimTargets || journal->aimCurrent != expectedProgress || journal->rewardGil != captured.journal.rewardGil || journal->rewardExp != captured.journal.rewardExp || journal->rewardClaimed)
                                              {
                                                  output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                  throw TransactionAbort{};
                                              }
                                              output.found     = true;
                                              output.character = *loaded.character;
                                                            });
    if (!committed)
    {
        output.found = false;
        output.character.reset();
        if (output.save.Succeeded())
        {
            output.save = MakeTransactionFailure({ db::DbError::TransactionFailed, "resolve Guildleve gathering result failed" });
        }
    }
    return output;
}

GuildleveItemRepositoryResult AcquireGuildleveRosterItem(
    const std::uint32_t characterId, const GuildleveRosterItemRequest& request)
{
    GuildleveItemRepositoryResult result;
    using State          = CharacterRegionalGuildleve::AttemptState;
    const auto& expected = request.journal;
    if (characterId == 0 || expected.state != State::Active || expected.attemptCount == 0 || request.battleNpcId == 0 ||
        request.aimSlot >= 4 || request.deadlineUtc < expected.startTime || request.output.itemId == 0 ||
        request.output.quantity == 0 || request.output.quantity > 50 || request.output.quality != 0 || request.output.isRare || request.output.packageId != kCharacterItemPackageNormal)
    {
        result.error = CharacterRepositoryError::InvalidRow;
        return result;
    }
    const auto tx     = RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                                {
                                                auto reject = [&](CharacterRepositoryError error = CharacterRepositoryError::InvalidRow)
                                                {
                                                    result.error = error;
                                                    throw TransactionAbort{};
                                                };
                                                auto regional = db::PreparedStmt(std::string(kFindCharacterRegionalGuildleveForUpdateSql), characterId, expected.slot, expected.guildleveId);
                                                if (!regional || !regional->Next())
                                                {
                                                    reject(CharacterRepositoryError::QueryFailed);
                                                }
                                                const auto savedJournal = DecodeRegionalGuildleve(*regional);
                                                if (!savedJournal || regional->Next() || savedJournal->state != State::Active || savedJournal->attemptCount != expected.attemptCount ||
                                                    savedJournal->startTime != expected.startTime || savedJournal->difficulty != expected.difficulty || savedJournal->aimTargets != expected.aimTargets ||
                                                    savedJournal->rewardGil != expected.rewardGil || savedJournal->rewardExp != expected.rewardExp)
                                                {
                                                    reject();
                                                }
                                                const auto loaded = LoadCharacterInventoryCore(characterId);
                                                if (!loaded.Succeeded())
                                                {
                                                    reject(loaded.error);
                                                }
                                                CharacterCore                            copy = *loaded.character;
                                                std::vector<GuildleveAttemptItemReceipt> receipts;
                                                const auto                               read = ReadGuildleveAttemptItemsInCurrentTransaction(characterId, expected.guildleveId, expected.attemptCount, receipts);
                                                if (!read.Succeeded())
                                                {
                                                    reject(read.error);
                                                }
                                                const auto previous = std::find_if(receipts.begin(), receipts.end(), [&](const auto& receipt)
                                                                                   {
                                                                                       return receipt.battleNpcId == request.battleNpcId;
                                                                                   });
                                                if (previous != receipts.end())
                                                {
                                                    if (previous->consumed || previous->aimSlot != request.aimSlot || previous->itemId != request.output.itemId ||
                                                        previous->quantity != request.output.quantity || previous->itemInstanceId == 0 ||
                                                        previous->acquiredAt < savedJournal->startTime || previous->acquiredAt > request.deadlineUtc)
                                                    {
                                                        reject();
                                                    }
                                                    for (const auto& receipt : receipts)
                                                    {
                                                        if (!receipt.consumed)
                                                        {
                                                            result.savedProgressTimeUtc = std::max(result.savedProgressTimeUtc, receipt.acquiredAt);
                                                        }
                                                    }
                                                    result.character = std::move(copy);
                                                    return {};
                                                }
                                                InventoryOperation output = request.output;
                                                output.isolateInstance    = true;
                                                auto operation            = ApplyInventoryOperations(copy, characterId, std::span{ &output, std::size_t{ 1 } });
                                                if (!operation.Succeeded())
                                                {
                                                    reject();
                                                }
                                                if (operation.stateChanges.size() != 1 || operation.stateChanges.front().kind != ItemChangeKind::AddItem)
                                                {
                                                    reject();
                                                }
                                                const auto saved = ExecuteItemChangeStatements(characterId, operation.stateChanges.front());
                                                if (!saved.Succeeded())
                                                {
                                                    reject(saved.error);
                                                }
                                                const GuildleveAttemptItemReceipt receipt{ request.battleNpcId, request.aimSlot, output.itemId, operation.stateChanges.front().item.serverItemId, output.quantity, 0, false };
                                                const auto                        recorded = RecordGuildleveRosterItemInCurrentTransaction(characterId, *savedJournal, receipt, request.deadlineUtc);
                                                if (!recorded.Succeeded())
                                                {
                                                    reject(recorded.error);
                                                }
                                                auto journal = std::find_if(copy.regionalGuildleves.begin(), copy.regionalGuildleves.end(), [&](const auto& entry)
                                                                            {
                                                                                return entry.guildleveId == expected.guildleveId && entry.attemptCount == expected.attemptCount;
                                                                            });
                                                if (journal == copy.regionalGuildleves.end())
                                                {
                                                    reject();
                                                }
                                                if (journal->aimCurrent[request.aimSlot] + output.quantity > journal->aimTargets[request.aimSlot])
                                                {
                                                    reject();
                                                }
                                                journal->aimCurrent[request.aimSlot] = static_cast<std::uint8_t>(journal->aimCurrent[request.aimSlot] + output.quantity);
                                                const auto savedReceipts             = ReadGuildleveAttemptItemsInCurrentTransaction(characterId, expected.guildleveId, expected.attemptCount, receipts);
                                                if (!savedReceipts.Succeeded())
                                                {
                                                    reject(savedReceipts.error);
                                                }
                                                for (const auto& outputReceipt : receipts)
                                                {
                                                    if (!outputReceipt.consumed)
                                                    {
                                                        result.savedProgressTimeUtc = std::max(result.savedProgressTimeUtc, outputReceipt.acquiredAt);
                                                    }
                                                }
                                                if (result.savedProgressTimeUtc < savedJournal->startTime || result.savedProgressTimeUtc > request.deadlineUtc)
                                                {
                                                    reject();
                                                }
                                                result.character   = std::move(copy);
                                                result.clientSends = std::move(operation.clientSends);
                                                return {};
                                                });
    result.resultCode = tx.outcome;
    if (result.resultCode != InventorySaveResult::Saved)
    {
        result.savedProgressTimeUtc = 0;
        result.character.reset();
        result.clientSends.clear();
        if (result.error == CharacterRepositoryError::None)
        {
            result.error = tx.save.error;
        }
    }
    return result;
}

GuildleveItemRepositoryResult AdvanceGuildleveRosterClear(
    const std::uint32_t characterId, const GuildleveRosterClearRequest& request)
{
    GuildleveItemRepositoryResult result;
    using State          = CharacterRegionalGuildleve::AttemptState;
    const auto& expected = request.journal;
    // The admitted mixed case is one item death plus clear deaths filling the rest of aim0. The
    // in-memory journal still holds the pre-save count, so a retry after a lost reply can tell
    // an applied clear (saved == from + 1) from a pending one (saved == from).
    const std::uint8_t from = expected.aimCurrent[0];
    if (characterId == 0 || expected.state != State::Active || expected.attemptCount == 0 || request.aimSlot != 0 ||
        expected.aimTargets[0] < 2 || expected.aimTargets[1] != 0 || expected.aimTargets[2] != 0 || expected.aimTargets[3] != 0 ||
        from < 1 || from >= expected.aimTargets[0] || expected.aimCurrent[1] != 0 || expected.aimCurrent[2] != 0 ||
        expected.aimCurrent[3] != 0 || request.battleNpcId == 0 ||
        request.requiredItemBattleNpcId == 0 || request.battleNpcId == request.requiredItemBattleNpcId ||
        request.requiredItemId == 0 || request.observedTimeUtc == 0 || request.deadlineUtc < expected.startTime ||
        request.observedTimeUtc < expected.startTime || request.observedTimeUtc > request.deadlineUtc)
    {
        result.error = CharacterRepositoryError::InvalidRow;
        return result;
    }
    const auto tx     = RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                                {
                                                auto reject = [&](CharacterRepositoryError error = CharacterRepositoryError::InvalidRow)
                                                {
                                                    result.error = error;
                                                    throw TransactionAbort{};
                                                };
                                                auto regional = db::PreparedStmt(std::string(kFindCharacterRegionalGuildleveForUpdateSql), characterId, expected.slot, expected.guildleveId);
                                                if (!regional || !regional->Next())
                                                {
                                                    reject(CharacterRepositoryError::QueryFailed);
                                                }
                                                const auto saved = DecodeRegionalGuildleve(*regional);
                                                if (!saved || regional->Next() || saved->state != State::Active || saved->attemptCount != expected.attemptCount ||
                                                    saved->startTime != expected.startTime || saved->difficulty != expected.difficulty || saved->aimTargets != expected.aimTargets ||
                                                    saved->rewardGil != expected.rewardGil || saved->rewardExp != expected.rewardExp ||
                                                    saved->aimCurrent[0] < from || saved->aimCurrent[0] > from + 1 || saved->aimCurrent[1] != 0 ||
                                                    saved->aimCurrent[2] != 0 || saved->aimCurrent[3] != 0)
                                                {
                                                    reject();
                                                }
                                                const auto loaded = LoadCharacterCore(characterId);
                                                if (!loaded.Succeeded())
                                                {
                                                    reject(loaded.error);
                                                }
                                                CharacterCore                            copy = *loaded.character;
                                                std::vector<GuildleveAttemptItemReceipt> receipts;
                                                const auto                               read = ReadGuildleveAttemptItemsInCurrentTransaction(characterId, expected.guildleveId, expected.attemptCount, receipts);
                                                if (!read.Succeeded())
                                                {
                                                    reject(read.error);
                                                }
                                                if (receipts.size() != 1)
                                                {
                                                    reject();
                                                }
                                                const auto& receipt = receipts.front();
                                                if (receipt.consumed || receipt.battleNpcId != request.requiredItemBattleNpcId || receipt.aimSlot != request.aimSlot ||
                                                    receipt.itemId != request.requiredItemId || receipt.quantity != 1 || receipt.itemInstanceId == 0 ||
                                                    receipt.acquiredAt < saved->startTime || receipt.acquiredAt > request.deadlineUtc)
                                                {
                                                    reject();
                                                }
                                                const auto* normal = FindNormalItemPackage(copy);
                                                if (!normal)
                                                {
                                                    reject();
                                                }
                                                const auto output = std::find_if(normal->items.begin(), normal->items.end(), [&](const auto& item)
                                                                                 {
                                                                                     return item.serverItemId == receipt.itemInstanceId;
                                                                                 });
                                                if (output == normal->items.end() || output->itemId != receipt.itemId || output->quality != 0 || output->quantity < receipt.quantity)
                                                {
                                                    reject();
                                                }
                                                if (saved->aimCurrent[0] == from + 1)
                                                {
                                                    result.savedProgressTimeUtc = std::max(request.observedTimeUtc, receipt.acquiredAt);
                                                    result.character            = std::move(copy);
                                                    return {};
                                                }
                                                const auto advanced = db::PreparedStmt(std::string(kAdvanceGuildleveMixedClearSql), static_cast<std::uint8_t>(from + 1), characterId, expected.slot, expected.guildleveId, expected.attemptCount, from, request.observedTimeUtc, expected.startTime, request.observedTimeUtc, request.deadlineUtc);
                                                if (!advanced || advanced->RowsAffected() != 1)
                                                {
                                                    reject(CharacterRepositoryError::QueryFailed);
                                                }
                                                auto journal = std::find_if(copy.regionalGuildleves.begin(), copy.regionalGuildleves.end(), [&](const auto& row)
                                                                            {
                                                                                return row.guildleveId == expected.guildleveId && row.attemptCount == expected.attemptCount;
                                                                            });
                                                if (journal == copy.regionalGuildleves.end())
                                                {
                                                    reject();
                                                }
                                                journal->aimCurrent[0]      = static_cast<std::uint8_t>(from + 1);
                                                result.savedProgressTimeUtc = std::max(request.observedTimeUtc, receipt.acquiredAt);
                                                result.character            = std::move(copy);
                                                return {};
                                                });
    result.resultCode = tx.outcome;
    if (result.resultCode != InventorySaveResult::Saved)
    {
        result.savedProgressTimeUtc = 0;
        result.character.reset();
        if (result.error == CharacterRepositoryError::None)
        {
            result.error = tx.save.error;
        }
    }
    return result;
}

GuildleveCollectionStageResult AcquireGuildleveCollectionStage(
    const std::uint32_t characterId, const GuildleveCollectionStageRequest& request)
{
    GuildleveCollectionStageResult result;
    if (request.stageOutputs.empty() || request.stageOutputs.size() != request.stageAimSlots.size() ||
        (request.stageIndex && *request.stageIndex >= request.stageOutputs.size()))
    {
        result.items.error   = CharacterRepositoryError::InvalidRow;
        result.progress.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return result;
    }
    std::vector<GuildleveInteractionOutput> outputs;
    for (const auto& output : request.stageOutputs)
    {
        if (output.itemId == 0 || output.quantity != 1 || output.quality != 0 || output.isRare ||
            output.packageId != kCharacterItemPackageNormal)
        {
            result.items.error   = CharacterRepositoryError::InvalidRow;
            result.progress.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
            return result;
        }
        outputs.push_back({ output.itemId, output.quantity });
    }
    const auto tx           = RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                                      {
                                                auto reject = [&](CharacterRepositoryError error)
                                                {
                                                    result.items.error   = error;
                                                    result.progress.save = { error, {}, 0 };
                                                    throw TransactionAbort{};
                                                };
                                                result.progress = ChangeGuildleveInteractionProgressInCurrentTransaction(
                                                    characterId, request.journal, request.stageAimSlots, std::nullopt, request.deadlineUtc, outputs);
                                                if (!result.progress.save.Succeeded())
                                                {
                                                    reject(result.progress.save.error);
                                                }
                                                if (request.stageIndex && *request.stageIndex > result.progress.stageCount)
                                                {
                                                    reject(CharacterRepositoryError::InvalidRow);
                                                }
                                                const auto loaded = LoadCharacterCore(characterId);
                                                if (!loaded.Succeeded())
                                                {
                                                    reject(loaded.error);
                                                }
                                                CharacterCore copy = *loaded.character;
                                                if (request.stageIndex && *request.stageIndex == result.progress.stageCount)
                                                {
                                                    auto output            = request.stageOutputs[*request.stageIndex];
                                                    output.isolateInstance = true;
                                                    auto operation         = ApplyInventoryOperations(copy, characterId, std::span{ &output, std::size_t{ 1 } });
                                                    if (!operation.Succeeded() || operation.stateChanges.size() != 1 ||
                                                        operation.stateChanges.front().kind != ItemChangeKind::AddItem)
                                                    {
                                                        reject(CharacterRepositoryError::InvalidRow);
                                                    }
                                                    const auto saved = ExecuteItemChangeStatements(characterId, operation.stateChanges.front());
                                                    if (!saved.Succeeded())
                                                    {
                                                        reject(saved.error);
                                                    }
                                                    result.progress = ChangeGuildleveInteractionProgressInCurrentTransaction(
                                                        characterId, request.journal, request.stageAimSlots, request.stageIndex, request.deadlineUtc, outputs, operation.stateChanges.front().item.serverItemId);
                                                    if (!result.progress.save.Succeeded())
                                                    {
                                                        reject(result.progress.save.error);
                                                    }
                                                }
                                                auto journal = std::find_if(copy.regionalGuildleves.begin(), copy.regionalGuildleves.end(), [&](const auto& row)
                                                                            {
                                                                                return row.guildleveId == request.journal.guildleveId && row.attemptCount == request.journal.attemptCount;
                                                                            });
                                                if (journal == copy.regionalGuildleves.end())
                                                {
                                                    reject(CharacterRepositoryError::InvalidRow);
                                                }
                                                *journal               = result.progress.journal;
                                                result.items.character = std::move(copy);
                                                return {};
                                                      });
    result.items.resultCode = tx.outcome;
    if (result.items.resultCode != InventorySaveResult::Saved)
    {
        result.items.character.reset();
        if (result.items.error == CharacterRepositoryError::None)
        {
            result.items.error = tx.save.error;
        }
        result.progress.save = { result.items.error, {}, 0 };
    }
    return result;
}

GuildleveItemRepositoryResult CleanupGuildleveAttemptItems(
    const std::uint32_t characterId, const std::uint16_t guildleveId, const std::uint16_t attemptCount)
{
    GuildleveItemRepositoryResult result;
    const auto                    tx = RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                                               {
                                                auto reject = [&](CharacterRepositoryError error = CharacterRepositoryError::InvalidRow)
                                                {
                                                    result.error = error;
                                                    throw TransactionAbort{};
                                                };
                                                const auto loaded = LoadCharacterCore(characterId);
                                                if (!loaded.Succeeded())
                                                {
                                                    reject(loaded.error);
                                                }
                                                CharacterCore copy    = *loaded.character;
                                                const auto    journal = std::find_if(copy.regionalGuildleves.begin(), copy.regionalGuildleves.end(), [&](const auto& row)
                                                                                     {
                                                                                      return row.guildleveId == guildleveId && row.attemptCount == attemptCount;
                                                                                     });
                                                if (journal == copy.regionalGuildleves.end() || journal->state != CharacterRegionalGuildleve::AttemptState::Failed)
                                                {
                                                    reject();
                                                }
                                                std::vector<InventoryOperation> removals;
                                                const auto                      read = guildleveItemRemovalsInCurrentTransaction(copy, guildleveId, attemptCount, removals);
                                                if (!read.Succeeded())
                                                {
                                                    reject(read.error);
                                                }
                                                auto operation = ApplyInventoryOperations(copy, characterId, removals);
                                                if (!operation.Succeeded())
                                                {
                                                    reject();
                                                }
                                                for (const auto& change : operation.stateChanges)
                                                {
                                                    const auto saved = ExecuteItemChangeStatements(characterId, change);
                                                    if (!saved.Succeeded())
                                                    {
                                                        reject(saved.error);
                                                    }
                                                }
                                                const auto consumed = ConsumeGuildleveAttemptItemsInCurrentTransaction(characterId, guildleveId, attemptCount);
                                                if (!consumed.Succeeded())
                                                {
                                                    reject(consumed.error);
                                                }
                                                result.character   = std::move(copy);
                                                result.clientSends = std::move(operation.clientSends);
                                                return {};
                                                               });
    result.resultCode                = tx.outcome;
    if (result.resultCode != InventorySaveResult::Saved)
    {
        result.savedProgressTimeUtc = 0;
        result.character.reset();
        result.clientSends.clear();
        if (result.error == CharacterRepositoryError::None)
        {
            result.error = tx.save.error;
        }
    }
    return result;
}

CharacterSaveResult SaveItemChangesWithGuildleveReward(
    const CharacterCore&                beforeCharacter,
    const CharacterRegionalGuildleve&   quote,
    const std::span<const ItemChange>   changes,
    const CharacterExperienceProgress&  experience,
    InventorySaveResult&                resultCode,
    const GuildleveFactionAward&        award,
    std::span<const InventoryOperation> itemGrants)
{
    using State = CharacterRegionalGuildleve::AttemptState;
    resultCode  = InventorySaveResult::NotSaved;
    if (beforeCharacter.id == 0 || experience.characterId != beforeCharacter.id || quote.guildleveId == 0 ||
        quote.slot >= 8 || quote.attemptCount == 0 || quote.state != State::Completed ||
        quote.rewardClaimed || (quote.rewardGil == 0 && quote.rewardExp == 0))
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    CharacterSaveResult rejected;
    const auto          tx = RunCharacterTransaction(beforeCharacter.id, [&]() -> CharacterSaveResult
                                                     {
                                                CharacterSaveResult work;
                                                auto                reject = [&]()
                                                {
                                                    rejected = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                    throw TransactionAbort{};
                                                };
                                                auto regional = db::PreparedStmt(std::string(kFindCharacterRegionalGuildleveForUpdateSql),
                                                                                 beforeCharacter.id,
                                                                                 quote.slot,
                                                                                 quote.guildleveId);
                                                if (!regional || !regional->Next())
                                                {
                                                    reject();
                                                }
                                                const auto savedResult = DecodeRegionalGuildleve(*regional);
                                                if (!savedResult || regional->Next() || savedResult->state != State::Completed || savedResult->rewardClaimed ||
                                                    savedResult->attemptCount != quote.attemptCount || savedResult->rewardGil != quote.rewardGil ||
                                                    savedResult->rewardExp != quote.rewardExp || savedResult->difficulty != quote.difficulty ||
                                                    savedResult->completionTime != quote.completionTime || savedResult->aimTargets != quote.aimTargets ||
                                                    savedResult->aimCurrent != quote.aimCurrent || savedResult->expPaid != quote.expPaid)
                                                {
                                                    reject();
                                                }
                                                auto history = db::PreparedStmt(std::string(kReadPublisherTerminalSql),
                                                                                beforeCharacter.id,
                                                                                quote.guildleveId,
                                                                                quote.attemptCount);
                                                if (!history || !history->Next())
                                                {
                                                    reject();
                                                }
                                                for (const auto field : { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" })
                                                {
                                                    if (history->IsNull(field))
                                                    {
                                                        reject();
                                                    }
                                                }
                                                if (history->Get<std::uint8_t>("difficulty") != quote.difficulty ||
                                                    history->Get<std::uint8_t>("outcome") != static_cast<std::uint8_t>(State::Completed) ||
                                                    history->Get<std::uint32_t>("reward_gil") != quote.rewardGil ||
                                                    history->Get<std::uint32_t>("reward_exp") != quote.rewardExp ||
                                                    history->Get<bool>("claimed") || history->Next())
                                                {
                                                    reject();
                                                }

                                                const auto loaded = LoadCharacterCore(beforeCharacter.id);
                                                if (!loaded.Succeeded())
                                                {
                                                    return { loaded.error, {}, 0 };
                                                }
                                                const auto& current = *loaded.character;
                                                if (current.parameters.mainSkill != beforeCharacter.parameters.mainSkill || savedExperienceMoved(current, beforeCharacter))
                                                {
                                                    reject();
                                                }
                                                // Login and normal ticks advance this live clock without changing rested EXP.
                                                // The same claim transaction persists the forward checkpoint; a stale one cannot overwrite it.
                                                const auto* before = FindCharacterItemPackage(beforeCharacter, kCharacterItemPackageCurrencyCrystals);
                                                const auto* now    = FindCharacterItemPackage(current, kCharacterItemPackageCurrencyCrystals);
                                                if (!before || !now || before->items.size() != now->items.size())
                                                {
                                                    reject();
                                                }
                                                for (std::size_t slot = 0; slot < before->items.size(); ++slot)
                                                {
                                                    const auto& a = before->items[slot];
                                                    const auto& b = now->items[slot];
                                                    if (a.serverItemId != b.serverItemId || a.itemId != b.itemId || a.quantity != b.quantity || a.quality != b.quality)
                                                    {
                                                        reject();
                                                    }
                                                }
                                                const auto* normalBefore = FindNormalItemPackage(beforeCharacter);
                                                const auto* normalNow    = FindNormalItemPackage(current);
                                                if (!normalBefore || !normalNow || normalBefore->items.size() != normalNow->items.size())
                                                {
                                                    reject();
                                                }
                                                for (std::size_t slot = 0; slot < normalBefore->items.size(); ++slot)
                                                {
                                                    const auto& a = normalBefore->items[slot];
                                                    const auto& b = normalNow->items[slot];
                                                    if (a.serverItemId != b.serverItemId || a.itemId != b.itemId || a.quantity != b.quantity || a.quality != b.quality)
                                                    {
                                                        reject();
                                                    }
                                                }
                                                std::vector<InventoryOperation> removals;
                                                const auto                      receiptRead = guildleveItemRemovalsInCurrentTransaction(current, quote.guildleveId, quote.attemptCount, removals);
                                                if (!receiptRead.Succeeded())
                                                {
                                                    return receiptRead;
                                                }
                                                // The claim removes the attempt's items, then adds the gil and the offer items, in that order.
                                                std::vector<InventoryOperation> expectedOperations = removals;
                                                if (quote.rewardGil)
                                                {
                                                    InventoryOperation gil;
                                                    gil.packageId = kCharacterItemPackageCurrencyCrystals;
                                                    gil.itemId    = kGilItemId;
                                                    gil.quality   = 1;
                                                    gil.quantity  = quote.rewardGil;
                                                    expectedOperations.push_back(gil);
                                                }
                                                expectedOperations.insert(expectedOperations.end(), itemGrants.begin(), itemGrants.end());
                                                auto       outputBefore = current;
                                                const auto expected     = ApplyInventoryOperations(outputBefore, current.id, expectedOperations);
                                                if (!expected.Succeeded() || expected.stateChanges.size() != changes.size())
                                                {
                                                    reject();
                                                }
                                                std::uint64_t grantedGil = 0;
                                                for (std::size_t index = 0; index < changes.size(); ++index)
                                                {
                                                    const auto& operation = changes[index];
                                                    const auto& wanted    = expected.stateChanges[index];
                                                    // A new row's server id comes from the live allocator, so only its contents must match.
                                                    if (operation.kind != wanted.kind || operation.packageId != wanted.packageId || operation.slot != wanted.slot ||
                                                        (operation.kind != ItemChangeKind::AddItem && operation.item.serverItemId != wanted.item.serverItemId) ||
                                                        operation.item.itemId != wanted.item.itemId || operation.item.quantity != wanted.item.quantity ||
                                                        operation.item.quality != wanted.item.quality || operation.expectedQuantity != wanted.expectedQuantity ||
                                                        operation.unlinkEquipmentReferences != wanted.unlinkEquipmentReferences)
                                                    {
                                                        reject();
                                                    }
                                                    if (operation.packageId != kCharacterItemPackageCurrencyCrystals || operation.item.itemId != kGilItemId)
                                                    {
                                                        continue;
                                                    }
                                                    if (operation.kind == ItemChangeKind::AddItem)
                                                    {
                                                        grantedGil += operation.item.quantity;
                                                    }
                                                    else if (operation.kind == ItemChangeKind::UpdateItemQuantity && operation.expectedQuantity &&
                                                             operation.item.quantity >= *operation.expectedQuantity)
                                                    {
                                                        grantedGil += operation.item.quantity - *operation.expectedQuantity;
                                                    }
                                                    else
                                                    {
                                                        reject();
                                                    }
                                                }
                                                if (grantedGil != quote.rewardGil)
                                                {
                                                    reject();
                                                }
                                                for (const auto& operation : changes)
                                                {
                                                    const auto saved = ExecuteItemChangeStatements(beforeCharacter.id, operation);
                                                    if (!saved.Succeeded())
                                                    {
                                                        return saved;
                                                    }
                                                    work.rowsAffected += saved.rowsAffected;
                                                }
                                                const auto consumedOutputs = ConsumeGuildleveAttemptItemsInCurrentTransaction(beforeCharacter.id, quote.guildleveId, quote.attemptCount);
                                                if (!consumedOutputs.Succeeded())
                                                {
                                                    return consumedOutputs;
                                                }
                                                work.rowsAffected += consumedOutputs.rowsAffected;
                                                auto appliedExperience       = experience;
                                                appliedExperience.checkpoint = std::max(experience.checkpoint, beforeCharacter.restBonusCheckpoint);
                                                const auto savedExperience   = SaveExperienceProgressInCurrentTransaction(std::span{ &appliedExperience, std::size_t{ 1 } });
                                                if (!savedExperience.Succeeded())
                                                {
                                                    return savedExperience;
                                                }
                                                auto claimed = db::PreparedStmt(std::string(kClaimGuildleveRegionalSql), beforeCharacter.id, quote.slot, quote.guildleveId, quote.attemptCount, quote.rewardGil, quote.rewardExp);
                                                auto receipt = db::PreparedStmt(std::string(kClaimGuildleveHistorySql), beforeCharacter.id, quote.guildleveId, quote.attemptCount, quote.rewardGil, quote.rewardExp);
                                                if (!claimed || !receipt || claimed->RowsAffected() != 1 || receipt->RowsAffected() != 1)
                                                {
                                                    reject();
                                                }
                                                if (award.faction != 0 && award.credits != 0)
                                                {
                                                    // The claim bit above fences repeats; a retried leve pays credits only once.
                                                    const auto first = IsFirstClaimedCompletion(beforeCharacter.id, quote.guildleveId, quote.attemptCount);
                                                    if (!first || (*first && !AwardFactionCredits(beforeCharacter.id, award.faction, award.credits)))
                                                    {
                                                        reject();
                                                    }
                                                }
                                                work.rowsAffected += savedExperience.rowsAffected + 2;
                                                return work;
                                                     });
    resultCode             = tx.outcome;
    return rejected.error != CharacterRepositoryError::None ? rejected : tx.save;
}

} // namespace bahamut::map
