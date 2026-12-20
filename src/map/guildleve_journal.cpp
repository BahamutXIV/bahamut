#include "guildleve_journal.h"
#include "crafting/recipe_support.h"
#include "guildleve_publisher_data.h"
#include "guildleve_schedule.h"
#include "quest_journal.h"
#include <charconv>
#include <cmath>

#include "hash/murmur2.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"

#include "db/database.h"

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

struct TransactionAbort
{
};

[[nodiscard]] bool RunTransaction(const std::function<void()>& work, bool* commitAttempted = nullptr)
{
    if (!db::TransactionStart())
    {
        return false;
    }

    try
    {
        work();
    }
    catch (const TransactionAbort&)
    {
        db::TransactionRollback();
        return false;
    }
    catch (...)
    {
        db::TransactionRollback();
        throw;
    }

    if (commitAttempted)
    {
        *commitAttempted = true;
    }
    if (!db::TransactionCommit())
    {
        db::TransactionRollback();
        return false;
    }

    return true;
}

} // namespace

std::optional<CharacterRegionalGuildleve> DecodeRegionalGuildleve(const db::ResultSet& row)
{
    for (const auto field : { "slot", "guildleve_id", "abandoned", "completed", "attempt_state", "attempt_count", "difficulty", "start_time", "completion_time", "aim_num1", "aim_num2", "aim_num3", "aim_num4", "aim_num_now1", "aim_num_now2", "aim_num_now3", "aim_num_now4", "reward_claimed", "reward_gil", "reward_exp", "history_bonus" })
    {
        if (row.IsNull(field))
        {
            return std::nullopt;
        }
    }
    using State      = CharacterRegionalGuildleve::AttemptState;
    const auto state = row.Get<std::uint32_t>("attempt_state");
    if (state > static_cast<std::uint8_t>(State::Failed))
    {
        return std::nullopt;
    }
    CharacterRegionalGuildleve value;
    value.slot        = row.Get<std::uint16_t>("slot");
    value.guildleveId = row.Get<std::uint16_t>("guildleve_id");
    value.SetAttemptState(static_cast<State>(state));
    value.attemptCount   = row.Get<std::uint16_t>("attempt_count");
    value.difficulty     = row.Get<std::uint8_t>("difficulty");
    value.startTime      = row.Get<std::uint32_t>("start_time");
    value.completionTime = row.Get<std::uint32_t>("completion_time");
    value.aimTargets     = { row.Get<std::uint8_t>("aim_num1"), row.Get<std::uint8_t>("aim_num2"), row.Get<std::uint8_t>("aim_num3"), row.Get<std::uint8_t>("aim_num4") };
    value.aimCurrent     = { row.Get<std::uint8_t>("aim_num_now1"), row.Get<std::uint8_t>("aim_num_now2"), row.Get<std::uint8_t>("aim_num_now3"), row.Get<std::uint8_t>("aim_num_now4") };
    value.rewardClaimed  = row.Get<bool>("reward_claimed");
    value.rewardGil      = row.Get<std::uint32_t>("reward_gil");
    value.rewardExp      = row.Get<std::uint32_t>("reward_exp");
    value.historyBonus   = row.Get<std::uint8_t>("history_bonus");
    if (value.slot >= 8 || value.guildleveId == 0 || value.attemptCount == 0 ||
        value.abandoned != row.Get<bool>("abandoned") || value.completed != row.Get<bool>("completed") ||
        (value.rewardClaimed && value.state != State::Completed))
    {
        return std::nullopt;
    }
    for (std::size_t index = 0; index < value.aimCurrent.size(); ++index)
    {
        if (value.aimCurrent[index] > value.aimTargets[index])
        {
            return std::nullopt;
        }
    }
    return value;
}

CharacterSaveResult SaveRegionalGuildleve(
    std::uint32_t                     characterId,
    const CharacterRegionalGuildleve& guildleve)
{
    using State = CharacterRegionalGuildleve::AttemptState;
    if (characterId == 0 || guildleve.guildleveId == 0 || guildleve.slot >= 8 || guildleve.attemptCount == 0)
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    CharacterSaveResult workResult;
    const bool          committed = RunTransaction([&]()
                                                   {
                                              auto found = db::PreparedStmt(std::string(kFindCharacterRegionalGuildleveForUpdateSql), characterId, guildleve.slot, guildleve.guildleveId);
                                              if (found == nullptr)
                                              {
                                                  workResult = MakeQueryFailure("find regional guildleve failed");
                                                  throw TransactionAbort{};
                                              }
                                              if (!found->Next())
                                              {
                                                  workResult = { CharacterRepositoryError::NotFound, {}, 0 };
                                                  throw TransactionAbort{};
                                              }
                                              const auto previous = DecodeRegionalGuildleve(*found);
                                              const auto rowId    = found->IsNull("id") ? 0 : found->Get<std::uint32_t>("id");
                                              // Completion replaces the accept quote with the final reward and keeps a lowered difficulty.
                                              const bool completes = previous && previous->state == State::Active && guildleve.state == State::Completed;
                                              const bool starts    = previous && previous->state == State::Accepted && guildleve.state == State::Active;
                                              // A start may fill a count the accept lacked, such as an item row that add rules credit.
                                              const bool targetsKept = previous && std::equal(previous->aimTargets.begin(), previous->aimTargets.end(), guildleve.aimTargets.begin(), [starts](const auto before, const auto after)
                                                                                              {
                                                                                                  return before == after || (starts && before == 0);
                                                                                              });
                                              if (!previous || rowId == 0 || found->Next() || previous->attemptCount != guildleve.attemptCount ||
                                                  !targetsKept || previous->historyBonus != guildleve.historyBonus ||
                                                  (!completes && (previous->rewardGil != guildleve.rewardGil || previous->rewardExp != guildleve.rewardExp)) ||
                                                  previous->rewardClaimed != guildleve.rewardClaimed)
                                              {
                                                  workResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                  throw TransactionAbort{};
                                              }
                                              const bool terminal  = guildleve.state == State::Completed || guildleve.state == State::Failed;
                                              const bool sameState = previous->state == guildleve.state;
                                              if ((!sameState && !starts && !(previous->state == State::Active && terminal)) ||
                                                  (starts && (guildleve.startTime == 0 || guildleve.completionTime != 0 || guildleve.difficulty > 4)) ||
                                                  (!starts && !completes && previous->difficulty != guildleve.difficulty) ||
                                                  (completes && guildleve.difficulty > previous->difficulty) ||
                                                  (!terminal && !starts && (previous->startTime != guildleve.startTime || previous->completionTime != guildleve.completionTime)) ||
                                                  (terminal && (guildleve.startTime != 0 || guildleve.completionTime == 0)) ||
                                                  (terminal && sameState && previous->completionTime != guildleve.completionTime) ||
                                                  (guildleve.state == State::Completed && guildleve.aimCurrent != guildleve.aimTargets))
                                              {
                                                  workResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                  throw TransactionAbort{};
                                              }
                                              for (std::size_t index = 0; index < guildleve.aimCurrent.size(); ++index)
                                              {
                                                  if (guildleve.aimCurrent[index] < previous->aimCurrent[index] || guildleve.aimCurrent[index] > guildleve.aimTargets[index] ||
                                                      ((terminal || previous->state != State::Active) && guildleve.aimCurrent[index] != previous->aimCurrent[index]))
                                                  {
                                                      workResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                      throw TransactionAbort{};
                                                  }
                                              }
                                              auto saved = db::PreparedStmt(std::string(kSaveCharacterRegionalGuildleveSql),
                                                                            terminal,
                                                                            guildleve.state == State::Active || guildleve.state == State::Completed,
                                                                            static_cast<std::uint8_t>(guildleve.state),
                                                                            guildleve.difficulty,
                                                                            guildleve.startTime,
                                                                            guildleve.completionTime,
                                                                            guildleve.aimTargets[0],
                                                                            guildleve.aimTargets[1],
                                                                            guildleve.aimTargets[2],
                                                                            guildleve.aimTargets[3],
                                                                            guildleve.aimCurrent[0],
                                                                            guildleve.aimCurrent[1],
                                                                            guildleve.aimCurrent[2],
                                                                            guildleve.aimCurrent[3],
                                                                            guildleve.rewardGil,
                                                                            guildleve.rewardExp,
                                                                            rowId,
                                                                            characterId,
                                                                            guildleve.attemptCount);
                                              if (saved == nullptr)
                                              {
                                                  workResult = MakeQueryFailure("save regional guildleve failed");
                                                  throw TransactionAbort{};
                                              }
                                              workResult.rowsAffected = saved->RowsAffected();
                                              if (!terminal)
                                              {
                                                  return;
                                              }
                                              auto history = db::PreparedStmt(std::string(kReadPublisherTerminalSql), characterId, guildleve.guildleveId, guildleve.attemptCount);
                                              if (history == nullptr)
                                              {
                                                  workResult = MakeQueryFailure("read regional guildleve terminal receipt failed");
                                                  throw TransactionAbort{};
                                              }
                                              if (history->Next())
                                              {
                                                  for (const auto field : { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" })
                                                  {
                                                      if (history->IsNull(field))
                                                      {
                                                          workResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                          throw TransactionAbort{};
                                                      }
                                                  }
                                                  if (history->Get<std::uint8_t>("difficulty") != guildleve.difficulty ||
                                                      history->Get<std::uint8_t>("outcome") != static_cast<std::uint8_t>(guildleve.state) ||
                                                      history->Get<std::uint32_t>("reward_gil") != guildleve.rewardGil || history->Get<std::uint32_t>("reward_exp") != guildleve.rewardExp ||
                                                      history->Get<bool>("claimed") != guildleve.rewardClaimed || history->Next())
                                                  {
                                                      workResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
                                                      throw TransactionAbort{};
                                                  }
                                              }
                                              else
                                              {
                                                  auto receipt = db::PreparedStmt(std::string(kSavePublisherTerminalSql), characterId, guildleve.guildleveId, guildleve.completionTime, guildleve.completionTime, guildleve.completionTime, guildleve.attemptCount, guildleve.difficulty, static_cast<std::uint8_t>(guildleve.state), guildleve.rewardGil, guildleve.rewardExp, guildleve.rewardClaimed);
                                                  if (receipt == nullptr || receipt->RowsAffected() != 1)
                                                  {
                                                      workResult = MakeQueryFailure("save regional guildleve terminal receipt failed");
                                                      throw TransactionAbort{};
                                                  }
                                                  workResult.rowsAffected += receipt->RowsAffected();
                                              }
                                              auto interactionRows = db::PreparedStmt(std::string(kDeleteGuildleveEvidenceSql), characterId, guildleve.guildleveId, guildleve.attemptCount);
                                              if (!interactionRows)
                                              {
                                                  workResult = MakeQueryFailure("clean regional guildleve interaction failed");
                                                  throw TransactionAbort{};
                                              }
                                                   });
    if (workResult.error != CharacterRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return MakeTransactionFailure({ db::DbError::TransactionFailed, "save regional guildleve transaction failed" }, workResult.rowsAffected);
    }
    return workResult;
}

GuildleveInteractionProgress ChangeGuildleveInteractionProgressInCurrentTransaction(
    std::uint32_t characterId, const CharacterRegionalGuildleve& quote, std::span<const std::uint8_t> slots, std::optional<std::uint16_t> proposed, std::uint32_t deadlineUtc, std::span<const GuildleveInteractionOutput> stageOutputs, std::uint64_t itemInstanceId)
{
    using State = CharacterRegionalGuildleve::AttemptState;
    GuildleveInteractionProgress output;
    auto                         invalid = [&]()
    {
        output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
        throw TransactionAbort{};
    };
    if (characterId == 0 || quote.guildleveId == 0 || quote.slot >= 8 || quote.attemptCount == 0 ||
        quote.state != State::Active || quote.startTime == 0 || deadlineUtc <= quote.startTime ||
        slots.empty() || slots.size() > std::numeric_limits<std::uint16_t>::max() ||
        (proposed && *proposed >= slots.size()) || (!stageOutputs.empty() && stageOutputs.size() != slots.size()))
    {
        output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return output;
    }
    std::array<std::uint8_t, 4> targets{};
    for (auto slot : slots)
    {
        if (slot == 255)
        {
            continue;
        }
        if (slot >= targets.size() || targets[slot] == 255)
        {
            output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
            return output;
        }
        ++targets[slot];
    }
    if (targets != quote.aimTargets)
    {
        output.save = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return output;
    }
    try
    {
        // Match the inventory/reward owner's character -> regional lock order.
        auto character = db::PreparedStmt("SELECT id FROM chara WHERE id=? FOR UPDATE", characterId);
        if (!character)
        {
            output.save = MakeQueryFailure("lock Guildleve interaction character failed");
            throw TransactionAbort{};
        }
        if (!character->Next() || character->IsNull("id") || character->Get<std::uint32_t>("id") != characterId || character->Next())
        {
            invalid();
        }
        auto row = db::PreparedStmt(std::string(kFindCharacterRegionalGuildleveForUpdateSql), characterId, quote.slot, quote.guildleveId);
        if (!row)
        {
            output.save = MakeQueryFailure("lock Guildleve interaction journal failed");
            throw TransactionAbort{};
        }
        if (!row->Next())
        {
            invalid();
        }
        const auto journal = DecodeRegionalGuildleve(*row);
        if (!journal || row->Next() || journal->state != State::Active || journal->attemptCount != quote.attemptCount ||
            journal->startTime != quote.startTime || journal->difficulty != quote.difficulty || journal->rewardClaimed ||
            journal->aimTargets != targets || journal->rewardGil != quote.rewardGil || journal->rewardExp != quote.rewardExp)
        {
            invalid();
        }
        output.journal = *journal;
        auto receipts  = db::PreparedStmt(std::string(kReadGuildleveEvidenceSql), characterId, quote.guildleveId, quote.attemptCount);
        if (!receipts)
        {
            output.save = MakeQueryFailure("read Guildleve interaction prefix failed");
            throw TransactionAbort{};
        }
        std::array<std::uint8_t, 4> current{};
        while (receipts->Next())
        {
            if (receipts->IsNull("stage_index") || receipts->IsNull("acquired_at_utc") ||
                receipts->Get<std::uint16_t>("stage_index") != output.stageCount || output.stageCount >= slots.size())
            {
                invalid();
            }
            const auto recordedAt = receipts->Get<std::uint32_t>("acquired_at_utc");
            if (recordedAt == 0 || recordedAt < quote.startTime || recordedAt >= deadlineUtc || recordedAt < output.lastRecordedAt)
            {
                invalid();
            }
            const auto expected = stageOutputs.empty() ? GuildleveInteractionOutput{} : stageOutputs[output.stageCount];
            if (receipts->IsNull("item_id") || receipts->IsNull("quantity") ||
                receipts->Get<std::uint32_t>("item_id") != expected.itemId || receipts->Get<std::uint32_t>("quantity") != expected.quantity ||
                !receipts->IsNull("consumed_at") ||
                (expected.itemId == 0 ? !receipts->IsNull("item_instance_id") : receipts->IsNull("item_instance_id") || receipts->Get<std::uint64_t>("item_instance_id") == 0))
            {
                invalid();
            }
            const auto slot = slots[output.stageCount];
            if (slot < current.size())
            {
                ++current[slot];
            }
            ++output.stageCount;
            output.lastRecordedAt = recordedAt;
        }
        if (current != journal->aimCurrent || (proposed && *proposed > output.stageCount))
        {
            invalid();
        }
        // A replay reads the saved prefix and does not repeat any effect,
        // even when its acknowledgement arrived after the deadline.
        if (!proposed || *proposed < output.stageCount)
        {
            return output;
        }
        auto now = db::PreparedStmt("SELECT UNIX_TIMESTAMP() AS now_utc");
        if (!now || !now->Next() || now->IsNull("now_utc"))
        {
            output.save = MakeQueryFailure("read Guildleve interaction clock failed");
            throw TransactionAbort{};
        }
        const auto recordedAt = now->Get<std::uint32_t>("now_utc");
        if (recordedAt == 0 || recordedAt < quote.startTime || recordedAt >= deadlineUtc || now->Next())
        {
            invalid();
        }
        const auto item = stageOutputs.empty() ? GuildleveInteractionOutput{} : stageOutputs[*proposed];
        if ((item.itemId == 0 && (item.quantity != 0 || itemInstanceId != 0)) ||
            (item.itemId != 0 && (item.quantity != 1 || itemInstanceId == 0)))
        {
            invalid();
        }
        auto inserted = db::PreparedStmt(std::string(kInsertGuildleveEvidenceSql), characterId, quote.guildleveId, quote.attemptCount, *proposed, recordedAt, item.itemId, itemInstanceId, item.quantity);
        if (!inserted || inserted->RowsAffected() != 1)
        {
            output.save = MakeQueryFailure("insert Guildleve interaction stage failed");
            throw TransactionAbort{};
        }
        const auto slot = slots[*proposed];
        if (slot < current.size())
        {
            ++current[slot];
        }
        auto saved = db::PreparedStmt(std::string(kSaveGuildleveEvidenceAimSql), current[0], current[1], current[2], current[3], characterId, quote.slot, quote.guildleveId, quote.attemptCount);
        if (!saved || (current != journal->aimCurrent && saved->RowsAffected() != 1))
        {
            output.save = MakeQueryFailure("save Guildleve interaction aims failed");
            throw TransactionAbort{};
        }
        output.journal.aimCurrent = current;
        ++output.stageCount;
        output.lastRecordedAt    = recordedAt;
        output.save.rowsAffected = 1 + saved->RowsAffected();
    }
    catch (const TransactionAbort&)
    {
    }
    return output;
}

namespace
{

GuildleveInteractionProgress changeGuildleveInteractionProgress(
    std::uint32_t characterId, const CharacterRegionalGuildleve& quote, std::span<const std::uint8_t> slots, std::optional<std::uint16_t> proposed, std::uint32_t deadlineUtc)
{
    GuildleveInteractionProgress output;
    const bool                   committed = RunTransaction([&]()
                                                            {
                                              output = ChangeGuildleveInteractionProgressInCurrentTransaction(characterId, quote, slots, proposed, deadlineUtc);
                                              if (!output.save.Succeeded())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                                            });
    if (!committed && output.save.error == CharacterRepositoryError::None)
    {
        output.save = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve interaction transaction failed" });
    }
    return output;
}

} // namespace

GuildleveInteractionProgress RecordGuildleveInteractionStage(
    std::uint32_t characterId, const CharacterRegionalGuildleve& quote, std::span<const std::uint8_t> slots, std::uint16_t stageIndex, std::uint32_t deadlineUtc)
{
    return changeGuildleveInteractionProgress(characterId, quote, slots, stageIndex, deadlineUtc);
}

GuildleveInteractionProgress ReadGuildleveInteractionProgress(
    std::uint32_t characterId, const CharacterRegionalGuildleve& quote, std::span<const std::uint8_t> slots, std::uint32_t deadlineUtc)
{
    return changeGuildleveInteractionProgress(characterId, quote, slots, std::nullopt, deadlineUtc);
}

CharacterSaveResult ReadGuildleveInteractionItemsInCurrentTransaction(
    const std::uint32_t characterId, const std::uint16_t guildleveId, const std::uint16_t attemptCount, std::vector<GuildleveInteractionItemReceipt>& receipts)
{
    receipts.clear();
    auto rows = db::PreparedStmt("SELECT item_id,item_instance_id,quantity,consumed_at FROM chara_quest_guildleve_evidence "
                                 "WHERE character_id=? AND guildleve_id=? AND attempt_count=? AND item_id<>0 ORDER BY stage_index FOR UPDATE",
                                 characterId,
                                 guildleveId,
                                 attemptCount);
    if (!rows)
    {
        return MakeQueryFailure("read Guildleve stage outputs failed");
    }
    while (rows->Next())
    {
        if (rows->IsNull("item_id") || rows->IsNull("item_instance_id") || rows->IsNull("quantity"))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        GuildleveInteractionItemReceipt item{ rows->Get<std::uint32_t>("item_id"), rows->Get<std::uint64_t>("item_instance_id"), rows->Get<std::uint32_t>("quantity"), !rows->IsNull("consumed_at") };
        if (item.itemId == 0 || item.itemInstanceId == 0 || item.quantity != 1 ||
            std::any_of(receipts.begin(), receipts.end(), [&](const auto& previous)
                        {
                            return previous.itemInstanceId == item.itemInstanceId;
                        }))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        receipts.push_back(item);
    }
    return {};
}

CharacterSaveResult ReadGuildleveGatherActionsInCurrentTransaction(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount, std::vector<GuildleveGatherAction>& actions)
{
    actions.clear();
    auto rows = db::PreparedStmt(std::string(kReadGuildleveGatherActionsSql), characterId, guildleveId, attemptCount);
    if (!rows)
    {
        return MakeQueryFailure("read Guildleve gathering receipts failed");
    }
    while (rows->Next())
    {
        for (auto field : { "dol_session_id", "step_sequence", "source_actor_id", "gathering_point_id", "aim_slot", "action_mode", "item_id", "quantity", "quality", "acquired_at_utc" })
        {
            if (rows->IsNull(field))
            {
                return { CharacterRepositoryError::InvalidRow, {}, 0 };
            }
        }
        GuildleveGatherAction action;
        action.dolSessionId     = rows->Get<std::uint64_t>("dol_session_id");
        action.stepSequence     = rows->Get<std::uint64_t>("step_sequence");
        action.sourceActorId    = rows->Get<std::uint32_t>("source_actor_id");
        action.gatheringPointId = rows->Get<std::uint32_t>("gathering_point_id");
        action.aimSlot          = rows->Get<std::uint8_t>("aim_slot");
        const auto mode         = rows->Get<std::uint8_t>("action_mode");
        action.itemAcquisition  = mode == 1;
        action.itemId           = rows->Get<std::uint32_t>("item_id");
        action.quantity         = rows->Get<std::uint32_t>("quantity");
        action.quality          = rows->Get<std::uint16_t>("quality");
        const auto time         = rows->Get<std::uint64_t>("acquired_at_utc");
        action.consumed         = !rows->IsNull("consumed_at");
        if (!rows->IsNull("item_instance_id"))
        {
            action.itemInstanceId = rows->Get<std::uint64_t>("item_instance_id");
        }
        if (!action.dolSessionId || !action.stepSequence || !action.sourceActorId || !action.gatheringPointId || action.aimSlot >= 4 || mode > 1 || !action.itemId || !action.quantity || action.quality > 4 || !time || time > UINT32_MAX ||
            (action.itemAcquisition ? action.quantity != 1 || action.quality != 1 || !action.itemInstanceId : action.itemInstanceId != 0 || action.consumed))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        action.acquiredAt = static_cast<std::uint32_t>(time);
        if (std::any_of(actions.begin(), actions.end(), [&](const auto& old)
                        {
                            return (old.dolSessionId == action.dolSessionId && old.stepSequence == action.stepSequence) || (action.itemInstanceId && old.itemInstanceId == action.itemInstanceId);
                        }))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        actions.push_back(action);
    }
    return {};
}

CharacterSaveResult RecordGuildleveGatherActionInCurrentTransaction(std::uint32_t characterId, GuildleveGatherActionUpdate& update)
{
    using State        = CharacterRegionalGuildleve::AttemptState;
    const auto& quote  = update.journal;
    auto&       action = update.action;
    update.replayed    = false;
    if (!characterId || !quote.guildleveId || quote.slot >= 8 || !quote.attemptCount || quote.state != State::Active || !quote.startTime || action.aimSlot >= 4 || !action.dolSessionId || !action.stepSequence || !action.sourceActorId || !action.gatheringPointId || !action.itemId || !action.quantity || action.quality > 4 || action.consumed || action.acquiredAt < quote.startTime || action.acquiredAt >= update.deadlineUtc ||
        (action.itemAcquisition ? action.quantity != 1 || action.quality != 1 || !action.itemInstanceId : action.itemInstanceId != 0))
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    auto row = db::PreparedStmt(std::string(kFindCharacterRegionalGuildleveForUpdateSql), characterId, quote.slot, quote.guildleveId);
    if (!row)
    {
        return MakeQueryFailure("lock Guildleve gathering journal failed");
    }
    if (!row->Next())
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    auto savedRow = DecodeRegionalGuildleve(*row);
    if (!savedRow || row->Next() || savedRow->state != State::Active || savedRow->attemptCount != quote.attemptCount || savedRow->startTime != quote.startTime || savedRow->difficulty != quote.difficulty || savedRow->aimTargets != quote.aimTargets || savedRow->rewardGil != quote.rewardGil || savedRow->rewardExp != quote.rewardExp || savedRow->rewardClaimed)
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    std::vector<GuildleveGatherAction> actions;
    auto                               read = ReadGuildleveGatherActionsInCurrentTransaction(characterId, quote.guildleveId, quote.attemptCount, actions);
    if (!read.Succeeded())
    {
        return read;
    }
    std::array<std::uint8_t, 4>  counts{};
    const GuildleveGatherAction* prior = nullptr;
    for (const auto& receipt : actions)
    {
        if (receipt.consumed || receipt.acquiredAt < quote.startTime || receipt.acquiredAt >= update.deadlineUtc || counts[receipt.aimSlot] >= quote.aimTargets[receipt.aimSlot])
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        ++counts[receipt.aimSlot];
        if (receipt.dolSessionId == action.dolSessionId && receipt.stepSequence == action.stepSequence)
        {
            prior = &receipt;
        }
    }
    // Personal receipts are a subset of the journal's shared party progress.
    for (std::size_t slot = 0; slot < counts.size(); ++slot)
    {
        if (counts[slot] > savedRow->aimCurrent[slot])
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
    }
    if (prior)
    {
        if (prior->sourceActorId != action.sourceActorId || prior->gatheringPointId != action.gatheringPointId || prior->aimSlot != action.aimSlot || prior->itemAcquisition != action.itemAcquisition || prior->itemId != action.itemId || prior->quantity != action.quantity || prior->quality != action.quality || prior->acquiredAt != action.acquiredAt)
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        action          = *prior;
        update.journal  = *savedRow;
        update.replayed = true;
        return {};
    }
    if (savedRow->aimCurrent != quote.aimCurrent || savedRow->aimCurrent[action.aimSlot] >= quote.aimTargets[action.aimSlot])
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    auto insert = db::PreparedStmt(std::string(kInsertGuildleveGatherActionSql), characterId, quote.guildleveId, quote.attemptCount, action.dolSessionId, action.stepSequence, action.sourceActorId, action.gatheringPointId, action.aimSlot, static_cast<std::uint8_t>(action.itemAcquisition), action.itemId, action.quantity, action.quality, action.itemInstanceId, action.acquiredAt);
    if (!insert || insert->RowsAffected() != 1)
    {
        return MakeQueryFailure("record Guildleve gathering action failed");
    }
    auto next = savedRow->aimCurrent;
    ++next[action.aimSlot];
    auto saved = db::PreparedStmt(std::string(kSaveGuildleveEvidenceAimSql), next[0], next[1], next[2], next[3], characterId, quote.slot, quote.guildleveId, quote.attemptCount);
    if (!saved || saved->RowsAffected() != 1)
    {
        return MakeQueryFailure("advance Guildleve gathering aim failed");
    }
    update.journal            = *savedRow;
    update.journal.aimCurrent = next;
    return { CharacterRepositoryError::None, {}, 2 };
}

CharacterSaveResult ReadGuildleveAttemptItemsInCurrentTransaction(
    const std::uint32_t characterId, const std::uint16_t guildleveId, const std::uint16_t attemptCount, std::vector<GuildleveAttemptItemReceipt>& receipts)
{
    receipts.clear();
    auto rows = db::PreparedStmt(
        "SELECT battle_npc_id,aim_slot,item_id,item_instance_id,quantity,UNIX_TIMESTAMP(acquired_at) AS acquired_at,consumed_at "
        "FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=? AND attempt_count=? ORDER BY battle_npc_id FOR UPDATE",
        characterId,
        guildleveId,
        attemptCount);
    if (!rows)
    {
        return MakeQueryFailure("read guildleve item receipts failed");
    }
    while (rows->Next())
    {
        GuildleveAttemptItemReceipt receipt;
        for (const auto field : { "battle_npc_id", "aim_slot", "item_id", "acquired_at" })
        {
            if (rows->IsNull(field))
            {
                return { CharacterRepositoryError::InvalidRow, {}, 0 };
            }
        }
        receipt.battleNpcId = rows->Get<std::uint32_t>("battle_npc_id");
        receipt.aimSlot     = rows->Get<std::uint8_t>("aim_slot");
        receipt.itemId      = rows->Get<std::uint32_t>("item_id");
        const auto acquired = rows->Get<std::uint64_t>("acquired_at");
        if (receipt.battleNpcId == 0 || receipt.aimSlot >= 4 || receipt.itemId == 0 || acquired == 0 || acquired > std::numeric_limits<std::uint32_t>::max())
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        receipt.acquiredAt = static_cast<std::uint32_t>(acquired);
        receipt.consumed   = !rows->IsNull("consumed_at");
        if (!rows->IsNull("item_instance_id"))
        {
            receipt.itemInstanceId = rows->Get<std::uint64_t>("item_instance_id");
        }
        if (!rows->IsNull("quantity"))
        {
            receipt.quantity = rows->Get<std::uint32_t>("quantity");
        }
        if (receipt.quantity != 0 && receipt.itemInstanceId == 0)
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        if (receipt.itemInstanceId != 0 && std::any_of(receipts.begin(), receipts.end(), [&](const auto& old)
                                                       {
                                                           return old.itemInstanceId == receipt.itemInstanceId;
                                                       }))
        {
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        }
        receipts.push_back(receipt);
    }
    return {};
}

CharacterSaveResult RecordGuildleveRosterItemInCurrentTransaction(
    const std::uint32_t characterId, const CharacterRegionalGuildleve& journal, const GuildleveAttemptItemReceipt& receipt, const std::uint32_t deadlineUtc)
{
    if (journal.state != CharacterRegionalGuildleve::AttemptState::Active || receipt.aimSlot >= 4 ||
        journal.aimCurrent[receipt.aimSlot] + receipt.quantity > journal.aimTargets[receipt.aimSlot] || receipt.itemInstanceId == 0 || receipt.quantity == 0)
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    auto inserted = db::PreparedStmt(
        std::string(kRecordGuildleveRosterItemSql),
        characterId,
        journal.guildleveId,
        journal.attemptCount,
        receipt.battleNpcId,
        receipt.aimSlot,
        receipt.itemId,
        receipt.itemInstanceId,
        receipt.quantity,
        journal.startTime,
        deadlineUtc);
    if (!inserted || inserted->RowsAffected() != 1)
    {
        return MakeQueryFailure("record guildleve item acquisition failed");
    }
    auto progress             = journal.aimCurrent;
    progress[receipt.aimSlot] = static_cast<std::uint8_t>(progress[receipt.aimSlot] + receipt.quantity);
    auto updated              = db::PreparedStmt(
        "UPDATE chara_quest_guildleve_regional SET aim_num_now1=?,aim_num_now2=?,aim_num_now3=?,aim_num_now4=? "
        "WHERE character_id=? AND slot=? AND guildleve_id=? AND attempt_count=? AND attempt_state=1 "
        "AND aim_num_now1=? AND aim_num_now2=? AND aim_num_now3=? AND aim_num_now4=?",
        progress[0],
        progress[1],
        progress[2],
        progress[3],
        characterId,
        journal.slot,
        journal.guildleveId,
        journal.attemptCount,
        journal.aimCurrent[0],
        journal.aimCurrent[1],
        journal.aimCurrent[2],
        journal.aimCurrent[3]);
    if (!updated || updated->RowsAffected() != 1)
    {
        return MakeQueryFailure("advance guildleve item aim failed");
    }
    return { CharacterRepositoryError::None, {}, 2 };
}

CharacterSaveResult ConsumeGuildleveAttemptItemsInCurrentTransaction(
    const std::uint32_t characterId, const std::uint16_t guildleveId, const std::uint16_t attemptCount)
{
    auto consumed = db::PreparedStmt(
        "UPDATE chara_quest_guildleve_item_acquisition SET consumed_at=GREATEST(CURRENT_TIMESTAMP,acquired_at) "
        "WHERE character_id=? AND guildleve_id=? AND attempt_count=? AND consumed_at IS NULL",
        characterId,
        guildleveId,
        attemptCount);
    if (!consumed)
    {
        return MakeQueryFailure("consume guildleve item receipts failed");
    }
    auto stages = db::PreparedStmt(
        "UPDATE chara_quest_guildleve_evidence SET consumed_at=GREATEST(CURRENT_TIMESTAMP,acquired_at) "
        "WHERE character_id=? AND guildleve_id=? AND attempt_count=? AND item_id<>0 AND consumed_at IS NULL",
        characterId,
        guildleveId,
        attemptCount);
    if (!stages)
    {
        return MakeQueryFailure("consume Guildleve stage outputs failed");
    }
    auto gathers = db::PreparedStmt(
        "UPDATE chara_quest_guildleve_gather_action SET consumed_at=GREATEST(CURRENT_TIMESTAMP,acquired_at) "
        "WHERE character_id=? AND guildleve_id=? AND attempt_count=? AND action_mode=1 AND consumed_at IS NULL",
        characterId,
        guildleveId,
        attemptCount);
    if (!gathers)
    {
        return MakeQueryFailure("consume Guildleve gathering outputs failed");
    }
    return { CharacterRepositoryError::None, {}, consumed->RowsAffected() + stages->RowsAffected() + gathers->RowsAffected() };
}

namespace
{

bool lockGuildleveCharacter(std::uint32_t characterId)
{
    auto row = db::PreparedStmt("SELECT id FROM chara WHERE id = ? FOR UPDATE", characterId);
    return row != nullptr && row->Next() && !row->IsNull("id") && row->Get<std::uint32_t>("id") == characterId && !row->Next();
}

std::optional<GuildlevePublisherVisit> readAndAccrueAllowance(
    std::uint32_t characterId, std::int64_t nowUtc, std::int32_t offsetSeconds)
{
    auto row = db::PreparedStmt("SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE", characterId);
    if (row == nullptr)
    {
        return std::nullopt;
    }
    const bool exists = row->Next();
    if (exists && (row->IsNull("allowance") || row->IsNull("last_boundary_utc")))
    {
        return std::nullopt;
    }
    const std::uint16_t allowance = exists ? row->Get<std::uint16_t>("allowance") : kGuildleveInitialAllowance;
    const std::int64_t  cursor    = exists ? row->Get<std::int64_t>("last_boundary_utc") : 0;
    if (allowance > kGuildleveAllowanceCap || row->Next())
    {
        return std::nullopt;
    }
    const auto progress = AdvanceGuildleveBoundary(nowUtc, cursor, offsetSeconds);
    if (!progress.has_value())
    {
        return std::nullopt;
    }
    const std::uint16_t balance = AccrueGuildleveAllowance(allowance, progress->elapsedBoundaries);
    auto                saved   = exists
                                      ? db::PreparedStmt("UPDATE chara_guildleve_allowance SET allowance = ?, last_boundary_utc = ? WHERE character_id = ?",
                                                         balance,
                                                         progress->lastBoundaryUtc,
                                                         characterId)
                                      : db::PreparedStmt("INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?)",
                                                         characterId,
                                                         balance,
                                                         progress->lastBoundaryUtc);
    if (saved == nullptr)
    {
        return std::nullopt;
    }
    return GuildlevePublisherVisit{ {}, balance, progress->nextBoundaryUtc };
}

} // namespace

namespace
{

struct PublisherRegionalRow
{
    std::uint16_t           slot;
    std::uint16_t           guildleveId;
    std::uint8_t            state;
    std::uint16_t           attempts;
    GuildlevePublisherQuote quote;
    std::uint8_t            difficulty;
    std::uint32_t           completedAt;
    bool                    claimed;
};

struct PublisherStoredOffer
{
    std::uint16_t packId;
    std::uint8_t  slot;
    std::uint32_t guildleveId;
    std::uint64_t generation;
};

const GuildlevePublisherDefinition* findPublisherDefinition(
    std::span<const GuildlevePublisherDefinition> definitions, std::uint16_t id)
{
    const auto found = std::find_if(definitions.begin(), definitions.end(), [=](const auto& definition)
                                    {
                                        return definition.guildleveId == id;
                                    });
    return found == definitions.end() ? nullptr : &*found;
}

// An accepted or active attempt keeps its frozen quote.
// A fresh accept or Retry freezes the leve's current quote.
GuildlevePublisherQuote publisherOfferQuote(const GuildlevePublisherDefinition& definition, const PublisherRegionalRow* existing)
{
    if (existing != nullptr && existing->state <= 1)
    {
        return existing->quote;
    }
    return definition.freshQuote.value_or(existing != nullptr ? existing->quote : GuildlevePublisherQuote{});
}

// Only a fresh accept of a faction leve takes credits, never a held attempt or a Retry.
std::uint16_t publisherOfferCost(const GuildlevePublisherDefinition& definition, const PublisherRegionalRow* existing)
{
    return definition.factionLeve && existing == nullptr ? definition.creditCost : std::uint16_t{ 0 };
}

std::optional<std::vector<PublisherRegionalRow>> readPublisherRegional(std::uint32_t characterId)
{
    auto result = db::PreparedStmt(std::string(kReadPublisherRegionalSql), characterId);
    if (result == nullptr)
    {
        return std::nullopt;
    }
    std::vector<PublisherRegionalRow> rows;
    while (result->Next())
    {
        for (const auto name : { "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed" })
        {
            if (result->IsNull(name))
            {
                return std::nullopt;
            }
        }
        PublisherRegionalRow row{ result->Get<std::uint16_t>("slot"), result->Get<std::uint16_t>("guildleve_id"), result->Get<std::uint8_t>("attempt_state"), result->Get<std::uint16_t>("attempt_count"), { result->Get<std::uint32_t>("reward_gil"), result->Get<std::uint32_t>("reward_exp") }, result->Get<std::uint8_t>("difficulty"), result->Get<std::uint32_t>("completion_time"), result->Get<bool>("reward_claimed") };
        if (row.slot >= 8 || row.guildleveId == 0 || row.state > 3 || row.attempts == 0 || (row.claimed && row.state != 2) ||
            std::any_of(rows.begin(), rows.end(), [&](const auto& existing)
                        {
                            return existing.slot == row.slot || existing.guildleveId == row.guildleveId;
                        }))
        {
            return std::nullopt;
        }
        rows.push_back(row);
    }
    return rows;
}

const PublisherRegionalRow* findPublisherRegional(
    std::span<const PublisherRegionalRow> rows, std::uint16_t id)
{
    const auto found = std::find_if(rows.begin(), rows.end(), [=](const auto& row)
                                    {
                                        return row.guildleveId == id;
                                    });
    return found == rows.end() ? nullptr : &*found;
}

std::optional<std::vector<PublisherStoredOffer>> readPublisherOffers(
    std::uint32_t characterId, std::uint32_t publisherId, bool local = false)
{
    auto result = db::PreparedStmt(std::string(local ? kReadLocalPublisherOffersSql : kReadPublisherOffersSql), characterId, publisherId);
    if (result == nullptr)
    {
        return std::nullopt;
    }
    std::vector<PublisherStoredOffer> rows;
    while (result->Next())
    {
        for (const auto name : { "pack_id", "slot", "guildleve_id", "generation" })
        {
            if (result->IsNull(name))
            {
                return std::nullopt;
            }
        }
        PublisherStoredOffer row{ result->Get<std::uint16_t>("pack_id"), result->Get<std::uint8_t>("slot"), result->Get<std::uint32_t>("guildleve_id"), result->Get<std::uint64_t>("generation") };
        if (row.slot >= 8 || row.guildleveId == 0 || row.generation == 0 ||
            std::any_of(rows.begin(), rows.end(), [&](const auto& existing)
                        {
                            return existing.packId == row.packId && (existing.slot == row.slot || (!local && row.packId != 0 && existing.guildleveId == row.guildleveId));
                        }))
        {
            return std::nullopt;
        }
        rows.push_back(row);
    }
    return rows;
}

} // namespace

GuildlevePublisherSnapshot OpenGuildlevePublisher(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint16_t playerLevel, std::span<const GuildlevePublisherDefinition> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds)
{
    GuildlevePublisherSnapshot snapshot;
    const bool                 knownPublisher = std::any_of(kGuildlevePublisherPacks.begin(), kGuildlevePublisherPacks.end(), [=](const auto& pack)
                                                            {
                                                return pack.publisherId == publisherId;
                                                            });
    const bool                 committed      = characterId != 0 && knownPublisher && RunTransaction([&]()
                                                                                                     {
                                                                                    if (!lockGuildleveCharacter(characterId))
                                                                                    {
                                                                                        throw TransactionAbort{};
                                                                                    }
                                                                                    const auto visit    = readAndAccrueAllowance(characterId, nowUtc, offsetSeconds);
                                                                                    const auto regional = readPublisherRegional(characterId);
                                                                                    const auto stored   = readPublisherOffers(characterId, publisherId);
                                                                                    auto       cycleRow = db::PreparedStmt(std::string(kReadPublisherCycleSql), characterId, publisherId);
                                                                                    if (!visit || !regional || !stored || cycleRow == nullptr)
                                                                                    {
                                                                                        throw TransactionAbort{};
                                                                                    }
                                                                                    const bool cycleExists = cycleRow->Next();
                                                                                    if (cycleExists && (cycleRow->IsNull("last_boundary_utc") || cycleRow->IsNull("last_generation")))
                                                                                    {
                                                                                        throw TransactionAbort{};
                                                                                    }
                                                                                    const auto    cursor     = cycleExists ? cycleRow->Get<std::int64_t>("last_boundary_utc") : 0;
                                                                                    std::uint64_t generation = cycleExists ? cycleRow->Get<std::uint64_t>("last_generation") : 0;
                                                                                    const auto    progress   = AdvanceGuildleveBoundary(nowUtc, cursor, offsetSeconds);
                                                                                    if (!progress || cycleRow->Next())
                                                                                    {
                                                                                        throw TransactionAbort{};
                                                                                    }
                                                                                    const bool              rotate = cycleExists && progress->elapsedBoundaries != 0;
                                                                                    std::set<std::uint32_t> history;
                                                                                    auto                    historyRows = db::PreparedStmt(std::string(kReadPublisherHistorySql), characterId);
                                                                                    if (historyRows == nullptr)
                                                                                    {
                                                                                        throw TransactionAbort{};
                                                                                    }
                                                                                    while (historyRows->Next())
                                                                                    {
                                                                                        if (historyRows->IsNull("guildleve_id"))
                                                                                        {
                                                                                            throw TransactionAbort{};
                                                                                        }
                                                                                        history.insert(historyRows->Get<std::uint32_t>("guildleve_id"));
                                                                                    }
                                                                                    for (const auto& row : *stored)
                                                                                    {
                                                                                        generation = std::max(generation, row.generation);
                                                                                    }
                                                                                    if (std::any_of(definitions.begin(), definitions.end(), [](const auto& definition)
                                                                                                    {
                                                                                                        return definition.factionLeve;
                                                                                                    }))
                                                                                    {
                                                                                        const auto balances = ReadFactionCredits(characterId);
                                                                                        if (!balances)
                                                                                        {
                                                                                            throw TransactionAbort{};
                                                                                        }
                                                                                        snapshot.credits = *balances;
                                                                                    }
                                                                                    for (const auto& pack : kGuildlevePublisherPacks)
                                                                                    {
                                                                                        if (pack.publisherId != publisherId)
                                                                                        {
                                                                                            continue;
                                                                                        }
                                                                                        std::vector<std::uint16_t> eligible;
                                                                                        for (std::size_t index = 0; index < pack.count; ++index)
                                                                                        {
                                                                                            const auto  id         = pack.guildleveIds[index];
                                                                                            const auto* definition = findPublisherDefinition(definitions, id);
                                                                                            const auto* existing   = findPublisherRegional(*regional, id);
                                                                                            if (definition != nullptr && FindGuildlevePublisherReward(id) != nullptr &&
                                                                                                (existing != nullptr || definition->freshQuote.has_value()) &&
                                                                                                definition->level <= static_cast<std::uint32_t>(std::max<std::uint16_t>(playerLevel, 1)) + 5)
                                                                                            {
                                                                                                eligible.push_back(id);
                                                                                            }
                                                                                        }
                                                                                        GuildlevePublisherPackSnapshot result;
                                                                                        result.packId = pack.packId;
                                                                                        std::array<bool, 8> occupied{};
                                                                                        for (const auto& old : *stored)
                                                                                        {
                                                                                            if (old.packId != pack.packId)
                                                                                            {
                                                                                                continue;
                                                                                            }
                                                                                            const auto* existing = old.guildleveId <= std::numeric_limits<std::uint16_t>::max()
                                                                                                                       ? findPublisherRegional(*regional, static_cast<std::uint16_t>(old.guildleveId))
                                                                                                                       : nullptr;
                                                                                            const bool  accepted = existing != nullptr && existing->state <= 1;
                                                                                            const bool  valid    = std::find(eligible.begin(), eligible.end(), old.guildleveId) != eligible.end() &&
                                                                                                                   (pack.count > 8 || pack.guildleveIds[old.slot] == old.guildleveId);
                                                                                            if (valid && (accepted || !rotate))
                                                                                            {
                                                                                                result.offers[old.slot] = { static_cast<std::uint16_t>(old.guildleveId), old.generation, existing != nullptr ? existing->state : std::uint8_t{ 0 }, (history.contains(old.guildleveId) || (existing != nullptr && existing->state == 2)), publisherOfferQuote(*findPublisherDefinition(definitions, static_cast<std::uint16_t>(old.guildleveId)), existing).gil, publisherOfferCost(*findPublisherDefinition(definitions, static_cast<std::uint16_t>(old.guildleveId)), existing) };
                                                                                                occupied[old.slot]      = true;
                                                                                            }
                                                                                            else if (!accepted)
                                                                                            {
                                                                                                if (db::PreparedStmt(std::string(kDeletePublisherOfferSql), characterId, publisherId, old.packId, old.slot) == nullptr)
                                                                                                {
                                                                                                    throw TransactionAbort{};
                                                                                                }
                                                                                            }
                                                                                            else
                                                                                            {
                                                                                                // Accepted attempts and their stored offers survive disabled/rank-ineligible reconciliation.
                                                                                                occupied[old.slot] = true;
                                                                                            }
                                                                                        }
                                                                                        std::vector<std::uint16_t> selected = eligible;
                                                                                        if (pack.count > 8 && selected.size() > 8)
                                                                                        {
                                                                                            std::vector<std::uint16_t> omittable;
                                                                                            for (const auto id : selected)
                                                                                            {
                                                                                                const auto* existing = findPublisherRegional(*regional, id);
                                                                                                if (existing == nullptr || existing->state >= 2)
                                                                                                {
                                                                                                    omittable.push_back(id);
                                                                                                }
                                                                                            }
                                                                                            // Coverage-complete calibration: advance the omitted candidate once per persisted current cycle.
                                                                                            const auto cycle   = static_cast<std::uint64_t>(std::max<std::int64_t>(progress->lastBoundaryUtc, 0) / kGuildleveBoundarySeconds);
                                                                                            const auto omitted = omittable[(cycle + characterId + publisherId + pack.packId) % omittable.size()];
                                                                                            selected.erase(std::find(selected.begin(), selected.end(), omitted));
                                                                                        }
                                                                                        for (const auto id : selected)
                                                                                        {
                                                                                            if (std::any_of(result.offers.begin(), result.offers.end(), [=](const auto& offer)
                                                                                                            {
                                                                                                                return offer.guildleveId == id;
                                                                                                            }))
                                                                                            {
                                                                                                continue;
                                                                                            }
                                                                                            std::size_t slot = 0;
                                                                                            if (pack.count <= 8)
                                                                                            {
                                                                                                slot = static_cast<std::size_t>(std::find(pack.guildleveIds.begin(), pack.guildleveIds.end(), id) - pack.guildleveIds.begin());
                                                                                            }
                                                                                            else
                                                                                            {
                                                                                                slot = static_cast<std::size_t>(std::find(occupied.begin(), occupied.end(), false) - occupied.begin());
                                                                                            }
                                                                                            if (slot >= 8 || occupied[slot])
                                                                                            {
                                                                                                continue;
                                                                                            }
                                                                                            if (generation == std::numeric_limits<std::uint64_t>::max())
                                                                                            {
                                                                                                throw TransactionAbort{};
                                                                                            }
                                                                                            ++generation;
                                                                                            if (db::PreparedStmt(std::string(kSavePublisherOfferSql), characterId, publisherId, pack.packId, static_cast<std::uint8_t>(slot), id, generation, id, generation) == nullptr)
                                                                                            {
                                                                                                throw TransactionAbort{};
                                                                                            }
                                                                                            const auto* existing = findPublisherRegional(*regional, id);
                                                                                            result.offers[slot]  = { id, generation, existing != nullptr ? existing->state : std::uint8_t{ 0 }, (history.contains(id) || (existing != nullptr && existing->state == 2)), publisherOfferQuote(*findPublisherDefinition(definitions, id), existing).gil, publisherOfferCost(*findPublisherDefinition(definitions, id), existing) };
                                                                                            occupied[slot]       = true;
                                                                                        }
                                                                                        snapshot.packs.push_back(result);
                                                                                    }
                                                                                    snapshot.visit  = *visit;
                                                                                    auto savedCycle = cycleExists
                                                                                                          ? db::PreparedStmt("UPDATE chara_guildleve_offer_cycle SET last_boundary_utc = ?, last_generation = ? WHERE character_id = ? AND publisher_id = ? AND category = 0", progress->lastBoundaryUtc, generation, characterId, publisherId)
                                                                                                          : db::PreparedStmt("INSERT INTO chara_guildleve_offer_cycle (character_id, publisher_id, category, last_boundary_utc, last_generation) VALUES (?, ?, 0, ?, ?)", characterId, publisherId, progress->lastBoundaryUtc, generation);
                                                                                    if (savedCycle == nullptr)
                                                                                    {
                                                                                        throw TransactionAbort{};
                                                                                    }
                                                                                                     });
    if (!committed)
    {
        snapshot                  = {};
        snapshot.visit.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve offer visit failed" });
    }
    return snapshot;
}

std::optional<CharacterLocalGuildleve> DecodeLocalGuildleve(const db::ResultSet& row)
{
    for (const auto name : { "slot", "quest_id", "abandoned", "completed" })
    {
        if (row.IsNull(name))
        {
            return std::nullopt;
        }
    }
    CharacterLocalGuildleve result{ row.Get<std::uint16_t>("slot"), row.Get<std::uint32_t>("quest_id"), row.Get<bool>("abandoned"), row.Get<bool>("completed") };
    unsigned int            missing = 0;
    for (const auto name : { "variant", "attempt_generation", "attempt_state", "attempts_remaining" })
    {
        missing += row.IsNull(name) ? 1U : 0U;
    }
    if (missing == 4)
    {
        return result;
    }
    if (missing != 0 || result.slot >= 8 || result.questId == 0 ||
        row.Get<std::uint8_t>("abandoned") > 1 || row.Get<std::uint8_t>("completed") > 1)
    {
        return std::nullopt;
    }
    const auto variant    = row.Get<std::uint8_t>("variant");
    const auto generation = row.Get<std::uint64_t>("attempt_generation");
    const auto state      = row.Get<std::uint8_t>("attempt_state");
    const auto remaining  = row.Get<std::uint32_t>("attempts_remaining");
    if (variant < 1 || variant > 4 || generation == 0 || state > 3 ||
        (state == 0 && (result.abandoned || result.completed || remaining == 0)))
    {
        return std::nullopt;
    }
    result.attempt = CharacterLocalGuildleveAttempt{ variant, generation, static_cast<CharacterLocalGuildleveAttempt::State>(state), remaining };
    return result;
}

namespace
{

bool validLocalCraftToken(std::string_view token)
{
    std::uint64_t value = 0;
    if (token.empty() || token.size() > 20 || token.front() == '0')
    {
        return false;
    }
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size() && value != 0;
}

bool readLocalCraftReceipts(std::uint32_t characterId, std::vector<LocalGuildleveCraftReceipt>& output)
{
    auto rows = db::PreparedStmt(std::string(kReadLocalGuildleveCraftsSql), characterId);
    if (!rows)
    {
        return false;
    }
    while (rows->Next())
    {
        for (const auto name : { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome" })
        {
            if (rows->IsNull(name))
            {
                return false;
            }
        }
        LocalGuildleveCraftReceipt receipt;
        receipt.guildleveId = rows->Get<std::uint32_t>("guildleve_id");
        receipt.variant     = rows->Get<std::uint8_t>("variant");
        receipt.generation  = rows->Get<std::uint64_t>("attempt_generation");
        receipt.sequence    = rows->Get<std::uint32_t>("craft_sequence");
        receipt.recipeId    = rows->Get<std::uint32_t>("recipe_id");
        receipt.token       = rows->Get<std::string>("token");
        const auto outcome  = rows->Get<std::uint8_t>("outcome");
        if (!receipt.guildleveId || receipt.variant < 1 || receipt.variant > 4 || !receipt.generation ||
            !receipt.sequence || !receipt.recipeId || !validLocalCraftToken(receipt.token) || outcome > 2)
        {
            return false;
        }
        receipt.outcome = static_cast<LocalGuildleveCraftReceipt::Outcome>(outcome);
        if (outcome == 1)
        {
            if (rows->IsNull("output_quantity") || rows->IsNull("final_quality"))
            {
                return false;
            }
            receipt.outputQuantity = rows->Get<std::uint32_t>("output_quantity");
            receipt.finalQuality   = rows->Get<double>("final_quality");
            if (*receipt.outputQuantity == 0 || !std::isfinite(*receipt.finalQuality) ||
                *receipt.finalQuality < 0 || *receipt.finalQuality > 1000)
            {
                return false;
            }
        }
        else if (!rows->IsNull("output_quantity") || !rows->IsNull("final_quality"))
        {
            return false;
        }
        output.push_back(std::move(receipt));
    }
    return true;
}

bool sameLocalCraft(const LocalGuildleveCraftReceipt& a, const LocalGuildleveCraftReceipt& b)
{
    return a.guildleveId == b.guildleveId && a.variant == b.variant && a.generation == b.generation &&
           a.sequence == b.sequence && a.recipeId == b.recipeId && a.token == b.token;
}

std::optional<CharacterLocalGuildleve> readOwnedLocalCraftJournal(
    std::uint32_t characterId, std::uint32_t guildleveId, std::span<const MapLuaLocalGuildleveEntry> definitions)
{
    auto rows = db::PreparedStmt(std::string(kReadLocalGuildleveAttemptsSql), characterId);
    if (!rows)
    {
        return std::nullopt;
    }
    std::optional<CharacterLocalGuildleve> selected;
    std::set<std::uint16_t>                slots;
    std::set<std::uint32_t>                identities;
    while (rows->Next())
    {
        const auto row = DecodeLocalGuildleve(*rows);
        if (!row || !row->attempt || !slots.insert(row->slot).second || !identities.insert(row->questId).second)
        {
            return std::nullopt;
        }
        const auto source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                         {
                                             return entry.guildleveId == row->questId;
                                         });
        if (source == definitions.end() || source->recommendedClass == 1 ||
            row->attempt->attemptsRemaining > source->variants[row->attempt->variant - 1].numberOfAttempts ||
            (row->attempt->state == CharacterLocalGuildleveAttempt::State::Accepted &&
             row->attempt->attemptsRemaining != source->variants[row->attempt->variant - 1].numberOfAttempts))
        {
            return std::nullopt;
        }
        if (row->questId == guildleveId)
        {
            selected = *row;
        }
    }
    return selected;
}

bool readLocalTerminalArchives(std::uint32_t characterId, std::span<const MapLuaLocalGuildleveEntry> definitions, std::vector<LocalGuildleveTerminalReceipt>& output)
{
    auto rows = db::PreparedStmt(std::string(kReadLocalGuildleveTerminalsSql), characterId);
    if (!rows)
    {
        return false;
    }
    std::map<std::uint32_t, std::uint64_t> ends;
    std::set<std::uint32_t>                commissions;
    while (rows->Next())
    {
        const auto journal = DecodeLocalGuildleve(*rows);
        for (const auto name : { "commission_id", "first_attempt_generation", "terminal_outcome", "reward_item_id", "reward_quantity" })
        {
            if (rows->IsNull(name))
            {
                return false;
            }
        }
        if (!journal || !journal->attempt)
        {
            return false;
        }
        LocalGuildleveTerminalReceipt receipt;
        receipt.commissionId    = rows->Get<std::uint32_t>("commission_id");
        receipt.journal         = *journal;
        receipt.firstGeneration = rows->Get<std::uint64_t>("first_attempt_generation");
        const auto outcome      = rows->Get<std::uint8_t>("terminal_outcome");
        receipt.rewardItemId    = rows->Get<std::uint32_t>("reward_item_id");
        receipt.rewardQuantity  = rows->Get<std::uint64_t>("reward_quantity");
        const auto source       = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                               {
                                             return row.guildleveId == journal->questId;
                                               });
        const auto prior        = ends[journal->questId];
        if (!receipt.commissionId || !commissions.insert(receipt.commissionId).second || (!definitions.empty() && (source == definitions.end() || source->recommendedClass == 1)) || outcome > 1 || !receipt.firstGeneration ||
            prior == std::numeric_limits<std::uint64_t>::max() || receipt.firstGeneration != prior + 1 ||
            receipt.firstGeneration > journal->attempt->generation ||
            (!definitions.empty() && (journal->attempt->attemptsRemaining > source->variants[journal->attempt->variant - 1].numberOfAttempts ||
                                      (journal->attempt->state == CharacterLocalGuildleveAttempt::State::Accepted && journal->attempt->attemptsRemaining != source->variants[journal->attempt->variant - 1].numberOfAttempts))))
        {
            return false;
        }
        receipt.outcome = static_cast<LocalGuildleveTerminalReceipt::Outcome>(outcome);
        if ((receipt.outcome == LocalGuildleveTerminalReceipt::Outcome::Delivered && journal->attempt->state != CharacterLocalGuildleveAttempt::State::Completed) ||
            (receipt.outcome == LocalGuildleveTerminalReceipt::Outcome::Abandoned && (receipt.rewardItemId || receipt.rewardQuantity)) ||
            ((receipt.rewardItemId == 0) != (receipt.rewardQuantity == 0)))
        {
            return false;
        }
        ends[journal->questId] = journal->attempt->generation;
        output.push_back(std::move(receipt));
    }
    return true;
}

bool bindLocalCraftArchive(std::uint32_t characterId, LocalGuildleveCraftSnapshot& snapshot, std::span<const MapLuaLocalGuildleveEntry> definitions)
{
    std::vector<LocalGuildleveTerminalReceipt> archives;
    if (!readLocalTerminalArchives(characterId, definitions, archives) || !snapshot.journal.attempt)
    {
        return false;
    }
    std::uint64_t end = 0;
    for (const auto& archive : archives)
    {
        if (archive.journal.questId == snapshot.journal.questId)
        {
            end = archive.journal.attempt->generation;
        }
    }
    if (end == std::numeric_limits<std::uint64_t>::max() || snapshot.journal.attempt->generation <= end)
    {
        return false;
    }
    snapshot.firstGeneration = end + 1;
    std::map<std::uint32_t, std::optional<CharacterLocalGuildleve>> parents;
    for (const auto& receipt : snapshot.receipts)
    {
        const auto source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                         {
                                             return row.guildleveId == receipt.guildleveId;
                                         });
        if (source == definitions.end() || receipt.sequence > source->variants[receipt.variant - 1].numberOfAttempts)
        {
            return false;
        }
        const auto archived = std::find_if(archives.begin(), archives.end(), [&](const auto& row)
                                           {
                                               return row.journal.questId == receipt.guildleveId && row.firstGeneration <= receipt.generation && receipt.generation <= row.journal.attempt->generation;
                                           });
        if (archived != archives.end())
        {
            if (archived->journal.attempt->variant != receipt.variant || receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved)
            {
                return false;
            }
            continue;
        }
        if (!parents.contains(receipt.guildleveId))
        {
            parents.emplace(receipt.guildleveId, readOwnedLocalCraftJournal(characterId, receipt.guildleveId, definitions));
        }
        const auto& parent = parents.at(receipt.guildleveId);
        if (!parent || !parent->attempt || parent->attempt->variant != receipt.variant || receipt.generation > parent->attempt->generation)
        {
            return false;
        }
        std::uint64_t prior = 0;
        for (const auto& row : archives)
        {
            if (row.journal.questId == receipt.guildleveId)
            {
                prior = row.journal.attempt->generation;
            }
        }
        if (receipt.generation <= prior || (receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved &&
                                            (receipt.generation != parent->attempt->generation || parent->attempt->state != CharacterLocalGuildleveAttempt::State::Active)))
        {
            return false;
        }
    }
    return true;
}

// The stable local row ID survives paid Retry and changes on independent acceptance.
bool readLocalCraftAppraisal(std::uint32_t characterId, LocalGuildleveCraftSnapshot& snapshot)
{
    if (!snapshot.journal.attempt)
    {
        return false;
    }
    const auto& attempt = *snapshot.journal.attempt;
    if (!snapshot.firstGeneration)
    {
        // Result writes already own their selected recipe/attempt. Reuse the
        // archive interval before reading appraisal; this is not admission.
        std::vector<LocalGuildleveTerminalReceipt> archives;
        if (!readLocalTerminalArchives(characterId, {}, archives))
        {
            return false;
        }
        std::uint64_t end = 0;
        for (const auto& archive : archives)
        {
            if (archive.journal.questId == snapshot.journal.questId)
            {
                end = archive.journal.attempt->generation;
            }
        }
        if (end == std::numeric_limits<std::uint64_t>::max() || end >= attempt.generation)
        {
            return false;
        }
        snapshot.firstGeneration = end + 1;
    }
    auto commission = db::PreparedStmt(std::string(kReadLocalGuildleveCommissionSql), characterId, snapshot.journal.slot, snapshot.journal.questId, attempt.variant, attempt.generation);
    if (!commission || !commission->Next() || commission->IsNull("id"))
    {
        return false;
    }
    snapshot.commissionId = commission->Get<std::uint32_t>("id");
    if (!snapshot.commissionId || commission->Next())
    {
        return false;
    }
    auto rows = db::PreparedStmt(std::string(kReadLocalGuildleveAppraisalsSql), characterId, snapshot.commissionId);
    if (!rows)
    {
        return false;
    }
    std::set<std::pair<std::uint64_t, std::uint32_t>> recorded;
    std::set<std::uint64_t>                           appraisedGenerations;
    std::uint64_t                                     generation = 0;
    std::uint64_t                                     rating     = 0;
    while (rows->Next())
    {
        for (const auto name : { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "appraisal_increment", "reward_item_id", "reward_quantity" })
        {
            if (rows->IsNull(name))
            {
                return false;
            }
        }
        const auto rowGeneration = rows->Get<std::uint64_t>("attempt_generation");
        const auto sequence      = rows->Get<std::uint32_t>("craft_sequence");
        const auto increment     = rows->Get<std::uint32_t>("appraisal_increment");
        const auto item          = rows->Get<std::uint32_t>("reward_item_id");
        const auto quantity      = rows->Get<std::uint32_t>("reward_quantity");
        if (rows->Get<std::uint32_t>("guildleve_id") != snapshot.journal.questId || rows->Get<std::uint8_t>("variant") != attempt.variant ||
            !rowGeneration || rowGeneration < snapshot.firstGeneration || rowGeneration > attempt.generation || !sequence || increment > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) ||
            ((item == 0) != (quantity == 0)) || !recorded.emplace(rowGeneration, sequence).second)
        {
            return false;
        }
        const auto receipt = std::find_if(snapshot.receipts.begin(), snapshot.receipts.end(), [&](const auto& row)
                                          {
                                              return row.guildleveId == snapshot.journal.questId && row.variant == attempt.variant &&
                                                     row.generation == rowGeneration && row.sequence == sequence && row.outcome == LocalGuildleveCraftReceipt::Outcome::Succeeded;
                                          });
        if (receipt == snapshot.receipts.end())
        {
            return false;
        }
        if (recorded.size() == 1)
        {
            snapshot.rewardFrozen   = true;
            snapshot.rewardItemId   = item;
            snapshot.rewardQuantity = quantity;
        }
        else if (item != snapshot.rewardItemId || quantity != snapshot.rewardQuantity)
        {
            return false;
        }
        if (rowGeneration != generation)
        {
            if (rowGeneration < generation)
            {
                return false;
            }
            generation = rowGeneration;
            rating     = 0;
        }
        appraisedGenerations.insert(generation);
        rating += increment;
        if (rating > std::numeric_limits<std::int32_t>::max())
        {
            return false;
        }
        if (!rows->IsNull("extra_reward_selected"))
        {
            const auto selected = rows->Get<std::uint8_t>("extra_reward_selected");
            if (selected > 1 || snapshot.extraRewardSelected || rating < 300 || (selected != 0 && item == 0))
            {
                return false;
            }
            snapshot.extraRewardSelected = selected != 0;
        }
        else if (rating >= 300 && !snapshot.extraRewardSelected)
        {
            return false;
        }
        if (generation == attempt.generation)
        {
            snapshot.appraisalRating = static_cast<std::uint32_t>(rating);
        }
    }
    for (const auto& receipt : snapshot.receipts)
    {
        if (receipt.guildleveId != snapshot.journal.questId || receipt.variant != attempt.variant ||
            receipt.generation < snapshot.firstGeneration || receipt.generation > attempt.generation || receipt.outcome != LocalGuildleveCraftReceipt::Outcome::Succeeded)
        {
            continue;
        }
        if (!recorded.contains({ receipt.generation, receipt.sequence }))
        {
            // Successes with no recorded multiplier have none to recover. Do not backfill.
            if (receipt.generation == attempt.generation)
            {
                snapshot.appraisalReady = false;
            }
            else if (appraisedGenerations.contains(receipt.generation))
            {
                return false;
            }
        }
    }
    if (snapshot.appraisalReady)
    {
        snapshot.plannedRewardQuantity = static_cast<std::uint64_t>(snapshot.rewardQuantity) *
                                         (1U + (snapshot.appraisalRating >= 100 ? 1U : 0U) +
                                          (snapshot.appraisalRating >= 300 && snapshot.extraRewardSelected.value_or(false) ? 1U : 0U));
    }
    return true;
}

bool readLocalCraftPrefix(std::uint32_t characterId, LocalGuildleveCraftSnapshot& snapshot, std::span<const MapLuaLocalGuildleveEntry> definitions)
{
    if (!readLocalCraftReceipts(characterId, snapshot.receipts) || !bindLocalCraftArchive(characterId, snapshot, definitions))
    {
        return false;
    }
    const auto source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                     {
                                         return entry.guildleveId == snapshot.journal.questId;
                                     });
    if (source == definitions.end() || !snapshot.journal.attempt)
    {
        return false;
    }
    const auto&   attempt  = *snapshot.journal.attempt;
    const auto    maximum  = source->variants[attempt.variant - 1].numberOfAttempts;
    std::uint32_t sequence = 0;
    for (const auto& receipt : snapshot.receipts)
    {
        if (receipt.guildleveId != snapshot.journal.questId || receipt.generation != attempt.generation)
        {
            continue;
        }
        if (receipt.variant != attempt.variant || receipt.sequence != ++sequence || receipt.sequence > maximum)
        {
            return false;
        }
    }
    return sequence == maximum - attempt.attemptsRemaining && readLocalCraftAppraisal(characterId, snapshot);
}

bool closeLocalCraftReceiptInCurrentTransaction(std::uint32_t characterId, const LocalGuildleveCraftReceipt& receipt)
{
    auto closed = db::PreparedStmt(std::string(kCloseLocalGuildleveCraftSql), characterId, receipt.guildleveId, receipt.variant, receipt.generation, receipt.sequence, receipt.recipeId, receipt.token);
    if (!closed || closed->RowsAffected() != 1)
    {
        return false;
    }
    // Closing an issued final attempt cannot refund it. Successful results have
    // their own receipt and are never classified here as an objective failure.
    auto failed = db::PreparedStmt("UPDATE chara_quest_guildleve_local SET attempt_state=3 WHERE character_id=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=1 AND attempts_remaining=0",
                                   characterId,
                                   receipt.guildleveId,
                                   receipt.variant,
                                   receipt.generation);
    return failed != nullptr;
}

} // namespace

bool ReadLocalGuildleveTerminalReceipt(std::uint32_t characterId, std::uint32_t commissionId, std::span<const MapLuaLocalGuildleveEntry> definitions, std::optional<LocalGuildleveTerminalReceipt>& receipt)
{
    receipt.reset();
    return !definitions.empty() && RunTransaction([&]()
                                                  {
                                                      std::vector<LocalGuildleveTerminalReceipt> archives;
                                                      if (!lockGuildleveCharacter(characterId) || !readLocalTerminalArchives(characterId, definitions, archives))
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                      for (const auto& row : archives)
                                                      {
                                                          if (row.commissionId == commissionId)
                                                          {
                                                              receipt = row;
                                                          }
                                                      }
                                                  });
}

CharacterSaveResult SaveLocalGuildleveTerminalInCurrentTransaction(std::uint32_t                              characterId,
                                                                   const LocalGuildleveTerminalReceipt&       expected,
                                                                   std::span<const MapLuaLocalGuildleveEntry> definitions,
                                                                   bool&                                      replayed)
{
    replayed           = false;
    const auto invalid = []()
    {
        return CharacterSaveResult{ CharacterRepositoryError::InvalidRow, {}, 0 };
    };
    if (!expected.commissionId || !expected.journal.attempt || definitions.empty())
    {
        return invalid();
    }
    std::vector<LocalGuildleveTerminalReceipt> archives;
    if (!readLocalTerminalArchives(characterId, definitions, archives))
    {
        return invalid();
    }
    const auto  archived = std::find_if(archives.begin(), archives.end(), [&](const auto& row)
                                        {
                                           return row.commissionId == expected.commissionId;
                                        });
    const auto& attempt  = *expected.journal.attempt;
    if (archived != archives.end())
    {
        const auto& stored = *archived->journal.attempt;
        if (archived->journal.questId != expected.journal.questId || archived->journal.slot != expected.journal.slot ||
            archived->journal.abandoned != expected.journal.abandoned || archived->journal.completed != expected.journal.completed ||
            stored.variant != attempt.variant || stored.generation != attempt.generation || stored.state != attempt.state ||
            stored.attemptsRemaining != attempt.attemptsRemaining || archived->firstGeneration != expected.firstGeneration ||
            archived->outcome != expected.outcome || archived->rewardItemId != expected.rewardItemId || archived->rewardQuantity != expected.rewardQuantity)
        {
            return invalid();
        }
        replayed = true;
        return {};
    }
    LocalGuildleveCraftSnapshot snapshot;
    const auto                  journal = readOwnedLocalCraftJournal(characterId, expected.journal.questId, definitions);
    if (!journal || !journal->attempt)
    {
        return invalid();
    }
    snapshot.journal = *journal;
    if (!readLocalCraftPrefix(characterId, snapshot, definitions) || snapshot.commissionId != expected.commissionId ||
        snapshot.firstGeneration != expected.firstGeneration || snapshot.journal.slot != expected.journal.slot ||
        snapshot.journal.abandoned != expected.journal.abandoned || snapshot.journal.completed != expected.journal.completed ||
        snapshot.journal.attempt->variant != attempt.variant || snapshot.journal.attempt->generation != attempt.generation ||
        snapshot.journal.attempt->state != attempt.state || snapshot.journal.attempt->attemptsRemaining != attempt.attemptsRemaining ||
        std::any_of(snapshot.receipts.begin(), snapshot.receipts.end(), [](const auto& row)
                    {
                        return row.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved;
                    }))
    {
        return invalid();
    }
    if (expected.outcome == LocalGuildleveTerminalReceipt::Outcome::Delivered)
    {
        const auto    source   = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                              {
                                             return row.guildleveId == expected.journal.questId;
                                              });
        std::uint64_t produced = 0;
        for (const auto& row : snapshot.receipts)
        {
            if (row.guildleveId == expected.journal.questId && row.variant == attempt.variant && row.generation == attempt.generation && row.outcome == LocalGuildleveCraftReceipt::Outcome::Succeeded)
            {
                produced += *row.outputQuantity;
            }
        }
        if (source == definitions.end() || attempt.state != CharacterLocalGuildleveAttempt::State::Completed ||
            produced < source->variants[attempt.variant - 1].objectiveQuantity || !snapshot.appraisalReady || !snapshot.rewardFrozen ||
            snapshot.rewardItemId != expected.rewardItemId || snapshot.plannedRewardQuantity != expected.rewardQuantity)
        {
            return invalid();
        }
    }
    else if (expected.outcome != LocalGuildleveTerminalReceipt::Outcome::Abandoned || expected.rewardItemId || expected.rewardQuantity)
    {
        return invalid();
    }
    auto inserted = db::PreparedStmt(std::string(kArchiveLocalGuildleveTerminalSql), expected.firstGeneration, static_cast<std::uint8_t>(expected.outcome), expected.rewardItemId, expected.rewardQuantity, expected.commissionId, characterId, expected.journal.slot, expected.journal.questId, attempt.variant, attempt.generation, static_cast<std::uint8_t>(attempt.state), attempt.attemptsRemaining, expected.journal.abandoned, expected.journal.completed);
    if (!inserted || inserted->RowsAffected() != 1)
    {
        return invalid();
    }
    if (expected.outcome == LocalGuildleveTerminalReceipt::Outcome::Delivered)
    {
        auto history = db::PreparedStmt("INSERT INTO chara_quest_guildleve_history (character_id,guildleve_id,time_completed) SELECT ?,?,CURRENT_TIMESTAMP WHERE NOT EXISTS (SELECT 1 FROM chara_quest_guildleve_history WHERE character_id=? AND guildleve_id=?)",
                                        characterId,
                                        expected.journal.questId,
                                        characterId,
                                        expected.journal.questId);
        if (!history)
        {
            return invalid();
        }
    }
    auto removed = db::PreparedStmt(std::string(kDeleteLocalGuildleveTerminalSql), expected.commissionId, characterId, expected.journal.slot, expected.journal.questId, attempt.variant, attempt.generation, static_cast<std::uint8_t>(attempt.state), attempt.attemptsRemaining, expected.journal.abandoned, expected.journal.completed);
    return removed && removed->RowsAffected() == 1 ? CharacterSaveResult{} : invalid();
}

LocalGuildleveCraftSnapshot ReadLocalGuildleveCraftSnapshot(
    std::uint32_t characterId, std::uint32_t guildleveId, std::span<const MapLuaLocalGuildleveEntry> definitions)
{
    LocalGuildleveCraftSnapshot result;
    if (definitions.empty())
    {
        return result;
    }
    const bool committed = RunTransaction([&]()
                                          {
                                              if (!lockGuildleveCharacter(characterId))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              auto journal = readOwnedLocalCraftJournal(characterId, guildleveId, definitions);
                                              if (!journal)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              result.journal = *journal;
                                              if (!readLocalCraftPrefix(characterId, result, definitions))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                          });
    result.applied       = committed;
    return result;
}

LocalGuildleveCraftSnapshot ReserveLocalGuildleveCraft(
    std::uint32_t characterId, std::uint32_t guildleveId, std::uint8_t variant, std::uint64_t generation, const MapLuaRecipeEntry& recipe, std::string_view token, std::span<const MapLuaLocalGuildleveEntry> definitions)
{
    LocalGuildleveCraftSnapshot result;
    const auto                  source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                                      {
                                         return entry.guildleveId == guildleveId;
                                                      });
    if (!characterId || source == definitions.end() || source->recommendedClass == 1 || variant < 1 || variant > 4 ||
        !generation || !validLocalCraftToken(token) || !recipe.id || !recipe.resultQuantity ||
        source->variants[variant - 1].variant != variant || recipe.resultItemId != source->variants[variant - 1].objectiveItemId)
    {
        return result;
    }
    const auto classes = crafting::RecipeCraftersForJob(recipe.job);
    if (std::find(classes.begin(), classes.end(), source->recommendedClass) == classes.end())
    {
        return result;
    }
    bool       commitAttempted = false;
    const bool committed       = RunTransaction([&]()
                                                {
                                              if (!lockGuildleveCharacter(characterId))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              auto journal = readOwnedLocalCraftJournal(characterId, guildleveId, definitions);
                                              if (!journal || journal->abandoned || journal->completed || journal->attempt->variant != variant ||
                                                  journal->attempt->generation != generation || !journal->attempt->attemptsRemaining ||
                                                  (journal->attempt->state != CharacterLocalGuildleveAttempt::State::Accepted &&
                                                   journal->attempt->state != CharacterLocalGuildleveAttempt::State::Active))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              result.journal = *journal;
                                              if (!readLocalCraftPrefix(characterId, result, definitions) || !result.appraisalReady ||
                                                  std::any_of(result.receipts.begin(), result.receipts.end(), [](const auto& receipt)
                                                              {
                                                                  return receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved;
                                                              }))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              auto&      attempt  = *result.journal.attempt;
                                              const auto sequence = source->variants[variant - 1].numberOfAttempts - attempt.attemptsRemaining + 1;
                                              auto       spent    = db::PreparedStmt(std::string(kSpendLocalGuildleveCraftSql), characterId, journal->slot, guildleveId, variant, generation, static_cast<std::uint8_t>(attempt.state), attempt.attemptsRemaining);
                                              auto       inserted = spent && spent->RowsAffected() == 1
                                                                        ? db::PreparedStmt(std::string(kInsertLocalGuildleveCraftSql), characterId, guildleveId, variant, generation, sequence, recipe.id, std::string(token))
                                                                        : nullptr;
                                              if (!inserted || inserted->RowsAffected() != 1)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              --attempt.attemptsRemaining;
                                              attempt.state = CharacterLocalGuildleveAttempt::State::Active;
                                              result.receipts.push_back({ guildleveId, variant, generation, sequence, recipe.id, std::string(token) });
                                                },
                                                &commitAttempted);
    result.applied             = committed;
    result.unknown             = !committed && commitAttempted;
    return result;
}

LocalGuildleveCraftSnapshot CloseLocalGuildleveCraft(std::uint32_t characterId, const LocalGuildleveCraftReceipt& receipt)
{
    LocalGuildleveCraftSnapshot result;
    bool                        commitAttempted = false;
    const bool                  committed       = RunTransaction([&]()
                                                                 {
                                              if (!lockGuildleveCharacter(characterId) || !readLocalCraftReceipts(characterId, result.receipts))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto found = std::find_if(result.receipts.begin(), result.receipts.end(), [&](const auto& row)
                                                                              {
                                                                                  return sameLocalCraft(row, receipt);
                                                                              });
                                              if (found == result.receipts.end())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              if (found->outcome == LocalGuildleveCraftReceipt::Outcome::Reserved)
                                              {
                                                  if (!closeLocalCraftReceiptInCurrentTransaction(characterId, receipt))
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  found->outcome = LocalGuildleveCraftReceipt::Outcome::Closed;
                                              }
                                                                 },
                                                                 &commitAttempted);
    result.applied                              = committed;
    result.unknown                              = !committed && commitAttempted;
    return result;
}

bool CloseLocalGuildleveCraftsForAdmission(std::uint32_t characterId)
{
    return characterId != 0 && RunTransaction([&]()
                                              {
                                                  std::vector<LocalGuildleveCraftReceipt> receipts;
                                                  if (!lockGuildleveCharacter(characterId) || !readLocalCraftReceipts(characterId, receipts))
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  for (const auto& receipt : receipts)
                                                  {
                                                      if (receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved &&
                                                          !closeLocalCraftReceiptInCurrentTransaction(characterId, receipt))
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                  }
                                              });
}

CharacterSaveResult SaveLocalGuildleveCraftResultInCurrentTransaction(
    std::uint32_t characterId, const LocalGuildleveCraftResultUpdate& result)
{
    const auto invalid = CharacterSaveResult{ CharacterRepositoryError::InvalidRow, {}, 0 };
    if (!characterId || !result.journal.attempt || !result.outputQuantity || !result.objectiveQuantity || !std::isfinite(result.finalQuality) ||
        !std::isfinite(result.appraisalMultiplier) || result.appraisalMultiplier < 0 || ((result.rewardItemId == 0) != (result.rewardQuantity == 0)) ||
        result.finalQuality < 0 || result.finalQuality > 1000 || !validLocalCraftToken(result.receipt.token) ||
        result.receipt.outcome != LocalGuildleveCraftReceipt::Outcome::Reserved || !result.receipt.sequence || !result.receipt.recipeId ||
        result.journal.questId != result.receipt.guildleveId || result.journal.attempt->variant != result.receipt.variant ||
        result.journal.attempt->generation != result.receipt.generation || result.journal.attempt->state != CharacterLocalGuildleveAttempt::State::Active)
    {
        return invalid;
    }
    auto rows = db::PreparedStmt(std::string(kReadLocalGuildleveAttemptsSql), characterId);
    if (!rows)
    {
        return invalid;
    }
    bool owned = false;
    while (rows->Next())
    {
        auto journal = DecodeLocalGuildleve(*rows);
        if (!journal)
        {
            return invalid;
        }
        if (journal->slot != result.journal.slot)
        {
            continue;
        }
        if (owned || journal->questId != result.receipt.guildleveId || !journal->attempt ||
            journal->abandoned || journal->completed || journal->attempt->variant != result.receipt.variant ||
            journal->attempt->generation != result.receipt.generation ||
            journal->attempt->state != CharacterLocalGuildleveAttempt::State::Active ||
            journal->attempt->attemptsRemaining != result.journal.attempt->attemptsRemaining)
        {
            return invalid;
        }
        owned = true;
    }
    if (!owned)
    {
        return invalid;
    }
    std::vector<LocalGuildleveCraftReceipt> receipts;
    if (!readLocalCraftReceipts(characterId, receipts))
    {
        return invalid;
    }
    LocalGuildleveCraftSnapshot appraisal;
    appraisal.journal  = result.journal;
    appraisal.receipts = receipts;
    if (!readLocalCraftAppraisal(characterId, appraisal) || !appraisal.appraisalReady)
    {
        return invalid;
    }
    const auto scaled = std::floor(std::floor(result.finalQuality / 5.0) * result.appraisalMultiplier);
    if (!std::isfinite(scaled) || scaled > std::numeric_limits<std::int32_t>::max() - appraisal.appraisalRating)
    {
        return invalid;
    }
    const auto    increment = static_cast<std::uint32_t>(scaled);
    const auto    rating    = appraisal.appraisalRating + increment;
    const auto    item      = appraisal.rewardFrozen ? appraisal.rewardItemId : result.rewardItemId;
    const auto    quantity  = appraisal.rewardFrozen ? appraisal.rewardQuantity : result.rewardQuantity;
    std::uint64_t produced  = 0;
    std::uint32_t sequence  = 0;
    bool          reserved  = false;
    for (const auto& receipt : receipts)
    {
        if (receipt.guildleveId != result.receipt.guildleveId || receipt.generation != result.receipt.generation)
        {
            continue;
        }
        if (receipt.variant != result.receipt.variant || receipt.sequence != ++sequence || sequence > result.receipt.sequence)
        {
            return invalid;
        }
        if (receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved)
        {
            if (reserved || !sameLocalCraft(receipt, result.receipt))
            {
                return invalid;
            }
            reserved = true;
        }
        else if (receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Succeeded)
        {
            produced += *receipt.outputQuantity;
        }
    }
    if (!reserved || sequence != result.receipt.sequence)
    {
        return invalid;
    }
    auto saved = db::PreparedStmt(std::string(kFinishLocalGuildleveCraftSql), result.outputQuantity, result.finalQuality, characterId, result.receipt.guildleveId, result.receipt.variant, result.receipt.generation, result.receipt.sequence, result.receipt.recipeId, result.receipt.token);
    if (!saved || saved->RowsAffected() != 1)
    {
        return invalid;
    }
    std::uint8_t selection = 2; // SQL NULL means the commission has no 300 decision yet.
    if (rating >= 300 && !appraisal.extraRewardSelected)
    {
        if (item == 0)
        {
            selection = 0;
        }
        else
        {
            if (!result.extraRewardDraw)
            {
                return invalid;
            }
            const auto draw = result.extraRewardDraw();
            if (draw >= 100)
            {
                return invalid;
            }
            selection = draw < kLocalGuildleveExtraRewardChancePercent ? 1 : 0;
        }
    }
    auto appraised = db::PreparedStmt(std::string(kInsertLocalGuildleveAppraisalSql), characterId, appraisal.commissionId, result.receipt.guildleveId, result.receipt.variant, result.receipt.generation, result.receipt.sequence, increment, item, quantity, selection);
    if (!appraised || appraised->RowsAffected() != 1)
    {
        return invalid;
    }
    // Persist appraisal and source reward choice in the result/inventory transaction.
    // NPC delivery and raw completion flags remain separate owners.
    produced += result.outputQuantity;
    const auto state = produced >= result.objectiveQuantity
                           ? CharacterLocalGuildleveAttempt::State::Completed
                       : result.journal.attempt->attemptsRemaining == 0
                           ? CharacterLocalGuildleveAttempt::State::Failed
                           : CharacterLocalGuildleveAttempt::State::Active;
    if (state != CharacterLocalGuildleveAttempt::State::Active)
    {
        auto terminal = db::PreparedStmt(std::string(kSetLocalGuildleveCraftStateSql), static_cast<std::uint8_t>(state), characterId, result.journal.slot, result.receipt.guildleveId, result.receipt.variant, result.receipt.generation, result.journal.attempt->attemptsRemaining, result.journal.abandoned, result.journal.completed);
        if (!terminal || terminal->RowsAffected() != 1)
        {
            return invalid;
        }
    }
    return { CharacterRepositoryError::None, {}, 1 };
}

LocalGuildlevePublisherAcceptance AcceptLocalGuildlevePublisherOffer(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint16_t packId, std::uint8_t originalPosition, std::uint32_t guildleveId, std::uint64_t offerGeneration, std::uint64_t expectedAttemptGeneration, bool retry, std::span<const MapLuaLocalGuildleveEntry> definitions)
{
    LocalGuildlevePublisherAcceptance outcome;
    const auto*                       publisher  = FindLocalGuildlevePublisher(publisherId);
    const auto                        definition = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                                                {
                                             return entry.guildleveId == guildleveId;
                                                                });
    if (characterId == 0 || !publisher || definition == definitions.end() || guildleveId == 0 ||
        offerGeneration == 0 || originalPosition < 1 || originalPosition > 4 ||
        retry != (expectedAttemptGeneration != 0) || expectedAttemptGeneration == std::numeric_limits<std::uint64_t>::max() ||
        definition->recommendedClass == 1 || definition->recommendedClass > std::numeric_limits<std::uint8_t>::max() ||
        definition->issuingLocation != publisher->issuingLocation ||
        std::count_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                      {
                          return entry.guildleveId == guildleveId;
                      }) != 1)
    {
        outcome.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return outcome;
    }
    const auto& variant = definition->variants[originalPosition - 1];
    if (variant.variant != originalPosition || variant.numberOfAttempts == 0 ||
        variant.recommendedLevel > std::numeric_limits<std::uint8_t>::max() ||
        packId != static_cast<std::uint16_t>((definition->recommendedClass << 8U) | variant.recommendedLevel))
    {
        outcome.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return outcome;
    }
    const bool committed = RunTransaction([&]()
                                          {
                                              if (!lockGuildleveCharacter(characterId))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto offers    = readPublisherOffers(characterId, publisherId, true);
                                              auto       journal   = db::PreparedStmt(std::string(kReadLocalGuildleveAttemptsSql), characterId);
                                              auto       allowance = db::PreparedStmt("SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE", characterId);
                                              if (!offers || !journal || !allowance || !allowance->Next() || allowance->IsNull("allowance") ||
                                                  !std::any_of(offers->begin(), offers->end(), [&](const auto& offer)
                                                               {
                                                                   return offer.packId == packId && offer.slot == originalPosition - 1 &&
                                                                          offer.guildleveId == guildleveId && offer.generation == offerGeneration;
                                                               }))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto balance = allowance->Get<std::uint16_t>("allowance");
                                              if (balance > kGuildleveAllowanceCap || allowance->Next())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              std::vector<CharacterLocalGuildleve> rows;
                                              std::set<std::uint16_t>              slots;
                                              std::set<std::uint32_t>              ids;
                                              while (journal->Next())
                                              {
                                                  auto row = DecodeLocalGuildleve(*journal);
                                                  // Rows without attempt state prove no active cap and support no paid reset.
                                                  if (!row || !row->attempt || !slots.insert(row->slot).second || !ids.insert(row->questId).second)
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  const auto source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                                                                   {
                                                                                       return entry.guildleveId == row->questId;
                                                                                   });
                                                  if (source == definitions.end() || source->recommendedClass == 1 ||
                                                      row->attempt->attemptsRemaining > source->variants[row->attempt->variant - 1].numberOfAttempts ||
                                                      (row->attempt->state == CharacterLocalGuildleveAttempt::State::Accepted &&
                                                       row->attempt->attemptsRemaining != source->variants[row->attempt->variant - 1].numberOfAttempts))
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  rows.push_back(*row);
                                              }
                                              const auto existing       = std::find_if(rows.begin(), rows.end(), [&](const auto& row)
                                                                                       {
                                                                                     return row.questId == guildleveId;
                                                                                       });
                                              auto       nextGeneration = expectedAttemptGeneration + 1;
                                              if (existing != rows.end() && existing->attempt->variant == originalPosition &&
                                                  (!retry || existing->attempt->generation == nextGeneration) && existing->attempt->state == CharacterLocalGuildleveAttempt::State::Accepted)
                                              {
                                                  outcome.applied   = true;
                                                  outcome.allowance = balance;
                                                  outcome.journal   = *existing;
                                                  return;
                                              }
                                              if (balance == 0 || (existing == rows.end() && retry) ||
                                                  (existing != rows.end() && (!retry || existing->attempt->variant != originalPosition ||
                                                                              existing->attempt->generation != expectedAttemptGeneration || existing->attempt->state != CharacterLocalGuildleveAttempt::State::Failed)))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              std::uint16_t slot = existing != rows.end() ? existing->slot : 0;
                                              if (existing == rows.end())
                                              {
                                                  while (slot < 8 && slots.contains(slot))
                                                  {
                                                      ++slot;
                                                  }
                                                  if (slot == 8)
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  // Retained receipts outlive a commission. A new acceptance
                                                  // must not reuse a prior generation, including other variants.
                                                  auto generations = db::PreparedStmt(std::string(kReadLocalGuildleveCraftGenerationsSql), characterId, guildleveId);
                                                  if (!generations)
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  std::vector<LocalGuildleveTerminalReceipt> archives;
                                                  if (!readLocalTerminalArchives(characterId, definitions, archives))
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  for (const auto& archive : archives)
                                                  {
                                                      if (archive.journal.questId == guildleveId)
                                                      {
                                                          if (archive.journal.attempt->generation == std::numeric_limits<std::uint64_t>::max())
                                                          {
                                                              throw TransactionAbort{};
                                                          }
                                                          nextGeneration = std::max(nextGeneration, archive.journal.attempt->generation + 1);
                                                      }
                                                  }
                                                  while (generations->Next())
                                                  {
                                                      if (generations->IsNull("attempt_generation"))
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                      const auto generation = generations->Get<std::uint64_t>("attempt_generation");
                                                      if (!std::any_of(archives.begin(), archives.end(), [&](const auto& archive)
                                                                       {
                                                                           return archive.journal.questId == guildleveId && archive.firstGeneration <= generation && generation <= archive.journal.attempt->generation;
                                                                       }))
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                      if (!generation || generation == std::numeric_limits<std::uint64_t>::max())
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                      nextGeneration = std::max(nextGeneration, generation + 1);
                                                  }
                                              }
                                              if (existing != rows.end())
                                              {
                                                  auto closed = db::PreparedStmt(std::string(kCloseOldLocalGuildleveCraftsSql), characterId, guildleveId, originalPosition, expectedAttemptGeneration);
                                                  if (!closed)
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                              }
                                              auto saved   = existing == rows.end()
                                                                 ? db::PreparedStmt(std::string(kInsertLocalGuildleveAttemptSql), characterId, slot, guildleveId, originalPosition, nextGeneration, variant.numberOfAttempts)
                                                                 : db::PreparedStmt(std::string(kRetryLocalGuildleveAttemptSql), nextGeneration, variant.numberOfAttempts, characterId, slot, guildleveId, originalPosition, expectedAttemptGeneration);
                                              auto debited = saved ? db::PreparedStmt("UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?", static_cast<std::uint16_t>(balance - 1), characterId) : nullptr;
                                              if (!saved || !debited || saved->RowsAffected() != 1 || debited->RowsAffected() != 1)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              outcome.applied   = true;
                                              outcome.charged   = true;
                                              outcome.allowance = balance - 1;
                                              outcome.journal   = { slot, guildleveId, false, false, CharacterLocalGuildleveAttempt{ originalPosition, nextGeneration, CharacterLocalGuildleveAttempt::State::Accepted, variant.numberOfAttempts } };
                                          });
    if (!committed)
    {
        outcome            = {};
        outcome.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Local Guildleve acceptance failed" });
    }
    return outcome;
}

LocalGuildlevePublisherAcceptance RetryLocalGuildleveAttempt(
    std::uint32_t characterId, std::uint32_t guildleveId, std::uint8_t variantNumber, std::uint64_t expectedGeneration, std::span<const MapLuaLocalGuildleveEntry> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds)
{
    LocalGuildlevePublisherAcceptance outcome;
    const auto                        definition = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                                                {
                                             return entry.guildleveId == guildleveId;
                                                                });
    if (characterId == 0 || guildleveId == 0 || definition == definitions.end() || definition->recommendedClass == 1 ||
        variantNumber < 1 || variantNumber > 4 || expectedGeneration == 0 || expectedGeneration == std::numeric_limits<std::uint64_t>::max() ||
        definition->variants[variantNumber - 1].variant != variantNumber || definition->variants[variantNumber - 1].numberOfAttempts == 0)
    {
        outcome.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return outcome;
    }
    const auto& variant     = definition->variants[variantNumber - 1];
    bool        noAllowance = false;
    const bool  committed   = RunTransaction([&]()
                                             {
                                              outcome     = {};
                                              noAllowance = false;
                                              if (!lockGuildleveCharacter(characterId))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto visit   = readAndAccrueAllowance(characterId, nowUtc, offsetSeconds);
                                              const auto journal = readOwnedLocalCraftJournal(characterId, guildleveId, definitions);
                                              if (!visit || !journal || !journal->attempt || journal->attempt->variant != variantNumber)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto  balance = visit->allowance;
                                              const auto& attempt = *journal->attempt;
                                              // A committed retry whose reply was lost leaves the next generation saved, which returns uncharged.
                                              if (attempt.state == CharacterLocalGuildleveAttempt::State::Accepted && attempt.generation == expectedGeneration + 1)
                                              {
                                                  outcome.applied   = true;
                                                  outcome.allowance = balance;
                                                  outcome.journal   = *journal;
                                                  return;
                                              }
                                              if (attempt.state != CharacterLocalGuildleveAttempt::State::Failed || attempt.generation != expectedGeneration)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              if (balance == 0)
                                              {
                                                  noAllowance = true;
                                                  throw TransactionAbort{};
                                              }
                                              const auto nextGeneration = expectedGeneration + 1;
                                              auto       closed         = db::PreparedStmt(std::string(kCloseOldLocalGuildleveCraftsSql), characterId, guildleveId, variantNumber, expectedGeneration);
                                              auto       saved          = closed ? db::PreparedStmt(std::string(kRetryLocalGuildleveAttemptSql), nextGeneration, variant.numberOfAttempts, characterId, journal->slot, guildleveId, variantNumber, expectedGeneration) : nullptr;
                                              auto       debited        = saved ? db::PreparedStmt("UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?", static_cast<std::uint16_t>(balance - 1), characterId) : nullptr;
                                              if (!saved || !debited || saved->RowsAffected() != 1 || debited->RowsAffected() != 1)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              outcome.applied   = true;
                                              outcome.charged   = true;
                                              outcome.allowance = balance - 1;
                                              outcome.journal   = { journal->slot, guildleveId, false, false, CharacterLocalGuildleveAttempt{ variantNumber, nextGeneration, CharacterLocalGuildleveAttempt::State::Accepted, variant.numberOfAttempts } };
                                             });
    if (!committed)
    {
        outcome             = {};
        outcome.saveResult  = MakeTransactionFailure({ db::DbError::TransactionFailed, "Local Guildleve retry failed" });
        outcome.noAllowance = noAllowance;
    }
    return outcome;
}

namespace
{

std::optional<protocol::SubPacket> buildLocalGuildleveProjection(std::uint32_t actorId, const CharacterLocalGuildleve& guildleve)
{
    auto values = std::vector<protocol::map::SetActorPropertyValue>{ protocol::map::MakeSetActorPropertyUInt32(
        hash::MurmurHash2("playerWork.questGuildleve[" + std::to_string(guildleve.slot) + "]"), guildleve.PackedQuestId()) };
    for (auto& value : BuildLocalGuildleveWorkValues(guildleve.slot, &guildleve))
    {
        values.push_back(std::move(value));
    }
    return protocol::map::BuildSetActorPropertyValuesPacket(actorId, kQuestJournalTargetName, values, false, false);
}

} // namespace

std::optional<protocol::SubPacket> BuildLocalGuildleveUpdatePacket(
    std::uint32_t actorId, const CharacterLocalGuildleve& guildleve)
{
    if (actorId == 0 || guildleve.slot >= 8 || guildleve.questId == 0 || !guildleve.attempt ||
        guildleve.attempt->variant < 1 || guildleve.attempt->variant > 4 || guildleve.attempt->generation == 0 ||
        guildleve.attempt->state != CharacterLocalGuildleveAttempt::State::Accepted || guildleve.attempt->attemptsRemaining == 0)
    {
        return std::nullopt;
    }
    return buildLocalGuildleveProjection(actorId, guildleve);
}

std::optional<protocol::SubPacket> BuildLocalGuildleveStatePacket(
    std::uint32_t actorId, const CharacterLocalGuildleve& guildleve)
{
    if (guildleve.slot >= 8 || guildleve.questId == 0)
    {
        return std::nullopt;
    }
    return buildLocalGuildleveProjection(actorId, guildleve);
}

std::optional<protocol::SubPacket> BuildLocalGuildleveClearPacket(std::uint32_t actorId, std::uint16_t slot)
{
    if (slot >= 8)
    {
        return std::nullopt;
    }
    auto values = std::vector<protocol::map::SetActorPropertyValue>{ protocol::map::MakeSetActorPropertyUInt32(
        hash::MurmurHash2("playerWork.questGuildleve[" + std::to_string(slot) + "]"), 0) };
    for (auto& value : BuildLocalGuildleveWorkValues(slot, nullptr))
    {
        values.push_back(std::move(value));
    }
    return protocol::map::BuildSetActorPropertyValuesPacket(actorId, kQuestJournalTargetName, values, false, false);
}

LocalGuildlevePublisherSnapshot OpenLocalGuildlevePublisher(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint32_t selectedClass, std::uint16_t playerLevel, std::span<const MapLuaLocalGuildleveEntry> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds)
{
    LocalGuildlevePublisherSnapshot snapshot;
    // An empty definition set (offers disabled, or a test hook) opens no packs.
    if (definitions.empty())
    {
        return snapshot;
    }
    const auto* publisher = FindLocalGuildlevePublisher(publisherId);
    if (characterId == 0 || publisher == nullptr)
    {
        snapshot.visit.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return snapshot;
    }

    struct PackCandidates
    {
        std::uint32_t                             classId;
        std::uint32_t                             rank;
        std::array<std::vector<std::uint32_t>, 4> candidates;
    };

    std::map<std::uint16_t, PackCandidates> candidatesByPack;
    std::set<std::uint32_t>                 identities;
    for (const auto& definition : definitions)
    {
        if (definition.guildleveId == 0 || definition.recommendedClass == 0 || definition.recommendedClass == 1 ||
            definition.recommendedClass > std::numeric_limits<std::uint8_t>::max() || !identities.insert(definition.guildleveId).second)
        {
            snapshot.visit.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
            return snapshot;
        }
        for (std::size_t slot = 0; slot < definition.variants.size(); ++slot)
        {
            const auto& variant = definition.variants[slot];
            if (variant.variant != slot + 1 || variant.recommendedLevel > std::numeric_limits<std::uint8_t>::max())
            {
                snapshot.visit.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
                return snapshot;
            }
            if (definition.issuingLocation != publisher->issuingLocation)
            {
                continue;
            }
            // Source class/rank form a stable pack identity; slot n owns source variant n+1.
            const auto packId        = static_cast<std::uint16_t>((definition.recommendedClass << 8U) | variant.recommendedLevel);
            auto       candidatePack = candidatesByPack.try_emplace(packId, PackCandidates{ definition.recommendedClass, variant.recommendedLevel, {} }).first;
            candidatePack->second.candidates[slot].push_back(definition.guildleveId);
        }
    }
    for (auto& [packId, candidatePack] : candidatesByPack)
    {
        for (auto& candidates : candidatePack.candidates)
        {
            std::sort(candidates.begin(), candidates.end());
        }
    }
    const bool committed = RunTransaction([&]()
                                          {
                                              if (!lockGuildleveCharacter(characterId))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto visit    = readAndAccrueAllowance(characterId, nowUtc, offsetSeconds);
                                              const auto stored   = readPublisherOffers(characterId, publisherId, true);
                                              auto       journal  = db::PreparedStmt(std::string(kReadLocalPublisherJournalSql), characterId);
                                              auto       cycleRow = db::PreparedStmt(std::string(kReadLocalPublisherCycleSql), characterId, publisherId);
                                              if (!visit || !stored || !journal || !cycleRow)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              std::set<std::uint32_t> accepted;
                                              std::set<std::uint16_t> localSlots;
                                              while (journal->Next())
                                              {
                                                  for (const auto name : { "slot", "quest_id", "abandoned", "completed" })
                                                  {
                                                      if (journal->IsNull(name))
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                  }
                                                  const auto id   = journal->Get<std::uint32_t>("quest_id");
                                                  const auto slot = journal->Get<std::uint16_t>("slot");
                                                  if (id == 0 || !localSlots.insert(slot).second)
                                                  {
                                                      throw TransactionAbort{};
                                                  }
                                                  // No stored flag proves a variant or an owned terminal result.
                                                  accepted.insert(id);
                                              }
                                              const bool cycleExists = cycleRow->Next();
                                              if (cycleExists && (cycleRow->IsNull("last_boundary_utc") || cycleRow->IsNull("last_generation")))
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const auto    cursor     = cycleExists ? cycleRow->Get<std::int64_t>("last_boundary_utc") : 0;
                                              std::uint64_t generation = cycleExists ? cycleRow->Get<std::uint64_t>("last_generation") : 0;
                                              const auto    progress   = AdvanceGuildleveBoundary(nowUtc, cursor, offsetSeconds);
                                              if (!progress || cycleRow->Next())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              const bool rotate = cycleExists && progress->elapsedBoundaries != 0;
                                              for (const auto& old : *stored)
                                              {
                                                  generation = std::max(generation, old.generation);
                                              }
                                              std::map<std::uint16_t, std::array<bool, 4>>         occupied;
                                              std::map<std::uint16_t, LocalGuildlevePublisherPack> packs;
                                              for (const auto& [packId, candidatePack] : candidatesByPack)
                                              {
                                                  packs.emplace(packId, LocalGuildlevePublisherPack{ packId, ClassIdFromValue(candidatePack.classId), candidatePack.rank, {} });
                                              }
                                              for (const auto& old : *stored)
                                              {
                                                  const auto candidatePack = candidatesByPack.find(old.packId);
                                                  const bool valid         = candidatePack != candidatesByPack.end() && old.slot < 4 &&
                                                                             std::find(candidatePack->second.candidates[old.slot].begin(), candidatePack->second.candidates[old.slot].end(), old.guildleveId) != candidatePack->second.candidates[old.slot].end();
                                                  const bool ownsAttempt   = accepted.contains(old.guildleveId);
                                                  if (valid && (ownsAttempt || !rotate))
                                                  {
                                                      packs.at(old.packId).offers[old.slot] = { old.guildleveId, static_cast<std::uint8_t>(old.slot + 1), old.generation, ownsAttempt };
                                                      occupied[old.packId][old.slot]        = true;
                                                  }
                                                  else if (!ownsAttempt)
                                                  {
                                                      if (!db::PreparedStmt(std::string(kDeleteLocalPublisherOfferSql), characterId, publisherId, old.packId, old.slot))
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                  }
                                                  else if (old.slot < 4)
                                                  {
                                                      // Attempts without an owned variant field: preserve their exact stored slot;
                                                      // this path neither rewrites their opaque data nor interprets a new attempt.
                                                      occupied[old.packId][old.slot] = true;
                                                  }
                                              }
                                              const auto cycle = static_cast<std::uint64_t>(std::max<std::int64_t>(progress->lastBoundaryUtc, 0) / kGuildleveBoundarySeconds);
                                              for (const auto& [packId, candidatePack] : candidatesByPack)
                                              {
                                                  for (std::size_t slot = 0; slot < 4; ++slot)
                                                  {
                                                      if (occupied[packId][slot] || candidatePack.candidates[slot].empty())
                                                      {
                                                          continue;
                                                      }
                                                      std::vector<std::uint32_t> candidates;
                                                      for (const auto id : candidatePack.candidates[slot])
                                                      {
                                                          if (!accepted.contains(id))
                                                          {
                                                              candidates.push_back(id);
                                                          }
                                                      }
                                                      if (candidates.empty())
                                                      {
                                                          continue;
                                                      }
                                                      // Coverage-complete calibration over exact source rank packs and fixed variants.
                                                      const auto id = candidates[(cycle + characterId + publisherId + packId + slot) % candidates.size()];
                                                      if (generation == std::numeric_limits<std::uint64_t>::max())
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                      ++generation;
                                                      if (!db::PreparedStmt(std::string(kSaveLocalPublisherOfferSql), characterId, publisherId, packId, static_cast<std::uint8_t>(slot), id, generation, id, generation))
                                                      {
                                                          throw TransactionAbort{};
                                                      }
                                                      packs.at(packId).offers[slot] = { id, static_cast<std::uint8_t>(slot + 1), generation, false };
                                                  }
                                              }
                                              auto savedCycle = cycleExists
                                                                    ? db::PreparedStmt("UPDATE chara_guildleve_offer_cycle SET last_boundary_utc = ?, last_generation = ? WHERE character_id = ? AND publisher_id = ? AND category = 2", progress->lastBoundaryUtc, generation, characterId, publisherId)
                                                                    : db::PreparedStmt("INSERT INTO chara_guildleve_offer_cycle (character_id, publisher_id, category, last_boundary_utc, last_generation) VALUES (?, ?, 2, ?, ?)", characterId, publisherId, progress->lastBoundaryUtc, generation);
                                              if (!savedCycle)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              snapshot.enabled = true;
                                              snapshot.visit   = *visit;
                                              for (auto& [packId, pack] : packs)
                                              {
                                                  if (pack.classId == ClassIdFromValue(selectedClass) && pack.rank <= static_cast<std::uint32_t>(std::max<std::uint16_t>(playerLevel, 1)) + 5)
                                                  {
                                                      snapshot.packs.push_back(std::move(pack));
                                                  }
                                              }
                                          });
    if (!committed)
    {
        snapshot                  = {};
        snapshot.visit.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Local Guildleve offer visit failed" });
    }
    return snapshot;
}

namespace
{

// Runs inside the character transaction, after the character is locked and any offer is checked.
void acceptRegionalGuildleveRows(
    std::uint32_t characterId, std::uint16_t guildleveId, bool retry, const GuildlevePublisherDefinition& definition, const std::vector<PublisherRegionalRow>& regional, GuildlevePublisherAcceptance& outcome, GuildlevePublisherRefusal& refusal)
{
    auto allowance = db::PreparedStmt("SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE", characterId);
    if (allowance == nullptr || !allowance->Next() || allowance->IsNull("allowance"))
    {
        throw TransactionAbort{};
    }
    const auto balance = allowance->Get<std::uint16_t>("allowance");
    if (balance > kGuildleveAllowanceCap || allowance->Next())
    {
        throw TransactionAbort{};
    }
    const auto* existing = findPublisherRegional(regional, guildleveId);
    if (existing != nullptr && existing->state == 0)
    {
        outcome.applied              = true;
        outcome.allowance            = balance;
        outcome.journal              = { existing->slot, guildleveId, false, false };
        outcome.journal.attemptCount = existing->attempts;
        outcome.journal.aimTargets   = definition.aims;
        outcome.journal.rewardGil    = existing->quote.gil;
        outcome.journal.rewardExp    = existing->quote.exp;
        return;
    }
    if ((existing != nullptr && (existing->state == 1 || !retry || existing->attempts == std::numeric_limits<std::uint16_t>::max())) ||
        (existing == nullptr && (retry || !definition.freshQuote)))
    {
        throw TransactionAbort{};
    }
    if (balance == 0)
    {
        refusal = GuildlevePublisherRefusal::NoAllowance;
        throw TransactionAbort{};
    }
    std::uint16_t slot = existing != nullptr ? existing->slot : 0;
    if (existing == nullptr)
    {
        while (slot < 8 && std::any_of(regional.begin(), regional.end(), [=](const auto& row)
                                       {
                                           return row.slot == slot;
                                       }))
        {
            ++slot;
        }
        if (slot == 8)
        {
            refusal = GuildlevePublisherRefusal::JournalFull;
            throw TransactionAbort{};
        }
    }
    const auto creditCost = publisherOfferCost(definition, existing);
    if (creditCost > 0)
    {
        const auto balances = definition.faction >= 1 && definition.faction <= kFactionCount ? ReadFactionCredits(characterId) : std::nullopt;
        if (!balances)
        {
            throw TransactionAbort{};
        }
        if ((*balances)[definition.faction - 1] < creditCost)
        {
            refusal = GuildlevePublisherRefusal::NoCredits;
            throw TransactionAbort{};
        }
        if (!DebitFactionCredits(characterId, definition.faction, creditCost))
        {
            throw TransactionAbort{};
        }
    }
    if (existing != nullptr)
    {
        auto receipt = db::PreparedStmt(std::string(kReadPublisherTerminalSql), characterId, guildleveId, existing->attempts);
        if (receipt == nullptr)
        {
            throw TransactionAbort{};
        }
        if (receipt->Next())
        {
            for (const auto field : { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" })
            {
                if (receipt->IsNull(field))
                {
                    throw TransactionAbort{};
                }
            }
            if (receipt->Get<std::uint8_t>("difficulty") != existing->difficulty ||
                receipt->Get<std::uint8_t>("outcome") != existing->state ||
                receipt->Get<std::uint32_t>("reward_gil") != existing->quote.gil ||
                receipt->Get<std::uint32_t>("reward_exp") != existing->quote.exp ||
                receipt->Get<bool>("claimed") != existing->claimed || receipt->Next())
            {
                throw TransactionAbort{};
            }
        }
        else
        {
            auto savedReceipt = db::PreparedStmt(std::string(kSavePublisherTerminalSql), characterId, guildleveId, existing->completedAt, existing->completedAt, existing->completedAt, existing->attempts, existing->difficulty, existing->state, existing->quote.gil, existing->quote.exp, existing->claimed);
            if (savedReceipt == nullptr || savedReceipt->RowsAffected() != 1)
            {
                throw TransactionAbort{};
            }
        }
    }
    std::uint16_t freshAttempt = 1;
    if (existing == nullptr)
    {
        auto last = db::PreparedStmt(std::string(kReadPublisherLastAttemptSql), characterId, guildleveId);
        if (last == nullptr)
        {
            throw TransactionAbort{};
        }
        if (last->Next() && !last->IsNull("last_attempt"))
        {
            const auto previous = last->Get<std::uint32_t>("last_attempt");
            if (previous >= std::numeric_limits<std::uint16_t>::max())
            {
                throw TransactionAbort{};
            }
            freshAttempt = static_cast<std::uint16_t>(previous + 1);
        }
    }
    const auto quote   = publisherOfferQuote(definition, existing);
    auto       saved   = existing == nullptr
                             ? db::PreparedStmt(std::string(kInsertPublisherRegionalSql), characterId, slot, guildleveId, definition.aims[0], definition.aims[1], definition.aims[2], definition.aims[3], quote.gil, quote.exp, freshAttempt)
                             : db::PreparedStmt(std::string(kRetryPublisherRegionalSql), static_cast<std::uint16_t>(existing->attempts + 1), definition.aims[0], definition.aims[1], definition.aims[2], definition.aims[3], quote.gil, quote.exp, characterId, guildleveId);
    auto       debited = saved != nullptr ? db::PreparedStmt("UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?", static_cast<std::uint16_t>(balance - 1), characterId) : nullptr;
    if (saved == nullptr || debited == nullptr || saved->RowsAffected() != 1 || debited->RowsAffected() != 1)
    {
        throw TransactionAbort{};
    }
    outcome.applied              = true;
    outcome.charged              = true;
    outcome.creditsSpent         = creditCost;
    outcome.allowance            = balance - 1;
    outcome.journal              = { slot, guildleveId, false, false };
    outcome.journal.attemptCount = existing != nullptr ? static_cast<std::uint16_t>(existing->attempts + 1) : freshAttempt;
    outcome.journal.aimTargets   = definition.aims;
    outcome.journal.rewardGil    = quote.gil;
    outcome.journal.rewardExp    = quote.exp;
}

} // namespace

GuildlevePublisherAcceptance AcceptGuildlevePublisherOffer(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint16_t packId, std::uint8_t originalPosition, std::uint16_t guildleveId, std::uint64_t generation, bool retry, std::span<const GuildlevePublisherDefinition> definitions)
{
    GuildlevePublisherAcceptance outcome;
    const auto*                  pack       = FindGuildlevePublisherPack(publisherId, packId);
    const auto*                  definition = findPublisherDefinition(definitions, guildleveId);
    if (pack == nullptr || originalPosition < 1 || originalPosition > 8 || generation == 0 || definition == nullptr ||
        (pack->count <= 8 && pack->guildleveIds[originalPosition - 1] != guildleveId) ||
        std::find(pack->guildleveIds.begin(), pack->guildleveIds.end(), guildleveId) == pack->guildleveIds.end())
    {
        outcome.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return outcome;
    }
    auto       refusal   = GuildlevePublisherRefusal::None;
    const bool committed = characterId != 0 && RunTransaction([&]()
                                                              {
                                                                  refusal = GuildlevePublisherRefusal::None;
                                                                  if (!lockGuildleveCharacter(characterId))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  const auto offers   = readPublisherOffers(characterId, publisherId);
                                                                  const auto regional = readPublisherRegional(characterId);
                                                                  if (!offers || !regional || !std::any_of(offers->begin(), offers->end(), [&](const auto& offer)
                                                                                                           {
                                                                                                               return offer.packId == packId && offer.slot == originalPosition - 1 && offer.guildleveId == guildleveId && offer.generation == generation;
                                                                                                           }))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  acceptRegionalGuildleveRows(characterId, guildleveId, retry, *definition, *regional, outcome, refusal);
                                                              });
    if (!committed)
    {
        outcome            = {};
        outcome.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve acceptance failed" });
        outcome.refusal    = refusal;
    }
    return outcome;
}

GuildlevePublisherAcceptance AcceptGuildleveWithoutOffer(
    std::uint32_t characterId, std::uint16_t guildleveId, std::span<const GuildlevePublisherDefinition> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds)
{
    GuildlevePublisherAcceptance outcome;
    const auto*                  definition = findPublisherDefinition(definitions, guildleveId);
    if (definition == nullptr)
    {
        outcome.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return outcome;
    }
    auto       refusal   = GuildlevePublisherRefusal::None;
    const bool committed = characterId != 0 && RunTransaction([&]()
                                                              {
                                                                  refusal = GuildlevePublisherRefusal::None;
                                                                  if (!lockGuildleveCharacter(characterId))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  const auto regional = readPublisherRegional(characterId);
                                                                  if (!regional || !readAndAccrueAllowance(characterId, nowUtc, offsetSeconds))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  // A finished row is a Retry, as the publisher offers it.
                                                                  const auto* existing = findPublisherRegional(*regional, guildleveId);
                                                                  acceptRegionalGuildleveRows(characterId, guildleveId, existing != nullptr && existing->state >= 2, *definition, *regional, outcome, refusal);
                                                              });
    if (!committed)
    {
        outcome            = {};
        outcome.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve acceptance failed" });
        outcome.refusal    = refusal;
    }
    return outcome;
}

std::optional<std::uint16_t> ReadGuildleveAllowance(std::uint32_t characterId, std::int64_t nowUtc, std::int32_t offsetSeconds)
{
    auto row = characterId != 0 ? db::PreparedStmt("SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ?", characterId) : nullptr;
    if (row == nullptr)
    {
        return std::nullopt;
    }
    const bool exists = row->Next();
    if (exists && (row->IsNull("allowance") || row->IsNull("last_boundary_utc")))
    {
        return std::nullopt;
    }
    const std::uint16_t allowance = exists ? row->Get<std::uint16_t>("allowance") : kGuildleveInitialAllowance;
    const std::int64_t  cursor    = exists ? row->Get<std::int64_t>("last_boundary_utc") : 0;
    if (allowance > kGuildleveAllowanceCap || row->Next())
    {
        return std::nullopt;
    }
    const auto progress = AdvanceGuildleveBoundary(nowUtc, cursor, offsetSeconds);
    return progress.has_value() ? std::optional<std::uint16_t>(AccrueGuildleveAllowance(allowance, progress->elapsedBoundaries)) : std::nullopt;
}

GuildlevePublisherAcceptance RetryRegionalGuildleve(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t expectedAttempts, std::span<const GuildlevePublisherDefinition> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds)
{
    GuildlevePublisherAcceptance outcome;
    const auto*                  definition = findPublisherDefinition(definitions, guildleveId);
    if (definition == nullptr)
    {
        outcome.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return outcome;
    }
    auto       refusal   = GuildlevePublisherRefusal::None;
    const bool committed = characterId != 0 && expectedAttempts != std::numeric_limits<std::uint16_t>::max() && RunTransaction([&]()
                                                                                                                               {
                                                                                                                                   refusal = GuildlevePublisherRefusal::None;
                                                                                                                                   if (!lockGuildleveCharacter(characterId))
                                                                                                                                   {
                                                                                                                                       throw TransactionAbort{};
                                                                                                                                   }
                                                                                                                                   const auto regional = readPublisherRegional(characterId);
                                                                                                                                   if (!regional || !readAndAccrueAllowance(characterId, nowUtc, offsetSeconds))
                                                                                                                                   {
                                                                                                                                       throw TransactionAbort{};
                                                                                                                                   }
                                                                                                                                   // A committed retry whose reply was lost leaves the next attempt saved, which returns uncharged.
                                                                                                                                   const auto* existing = findPublisherRegional(*regional, guildleveId);
                                                                                                                                   if (existing == nullptr || (existing->state == 3 && existing->attempts != expectedAttempts) ||
                                                                                                                                       (existing->state == 0 && existing->attempts != expectedAttempts + 1) || (existing->state != 0 && existing->state != 3))
                                                                                                                                   {
                                                                                                                                       throw TransactionAbort{};
                                                                                                                                   }
                                                                                                                                   acceptRegionalGuildleveRows(characterId, guildleveId, true, *definition, *regional, outcome, refusal);
                                                                                                                               });
    if (!committed)
    {
        outcome            = {};
        outcome.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve retry failed" });
        outcome.refusal    = refusal;
    }
    return outcome;
}

std::optional<std::uint16_t> RestoreGuildleveAllowance(std::uint32_t characterId)
{
    std::uint16_t balance   = 0;
    const bool    committed = characterId != 0 && RunTransaction([&]()
                                                                 {
                                                                  if (!lockGuildleveCharacter(characterId))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  auto row = db::PreparedStmt("SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE", characterId);
                                                                  if (row == nullptr || !row->Next() || row->IsNull("allowance"))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  const auto current = row->Get<std::uint16_t>("allowance");
                                                                  if (current > kGuildleveAllowanceCap || row->Next())
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  balance    = std::min<std::uint16_t>(current + 1, kGuildleveAllowanceCap);
                                                                  auto saved = db::PreparedStmt("UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?", balance, characterId);
                                                                  if (saved == nullptr)
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                 });
    return committed ? std::optional(balance) : std::nullopt;
}

namespace
{

// Live entries stay, and an unclaimed Completed entry still owes its reward.
[[nodiscard]] bool isPublisherHistory(const PublisherRegionalRow& row)
{
    return row.state == 3 || (row.state == 2 && row.claimed);
}

// Runs inside the character transaction: moves every history entry to its terminal receipt.
void clearPublisherHistory(std::uint32_t characterId, const std::vector<PublisherRegionalRow>& regional, std::vector<std::uint16_t>& clearedSlots)
{
    for (const auto& row : regional)
    {
        if (!isPublisherHistory(row))
        {
            continue;
        }
        auto receipt = db::PreparedStmt(std::string(kReadPublisherTerminalSql), characterId, row.guildleveId, row.attempts);
        if (receipt == nullptr)
        {
            throw TransactionAbort{};
        }
        if (!receipt->Next())
        {
            auto saved = db::PreparedStmt(std::string(kSavePublisherTerminalSql), characterId, row.guildleveId, row.completedAt, row.completedAt, row.completedAt, row.attempts, row.difficulty, row.state, row.quote.gil, row.quote.exp, row.claimed);
            if (saved == nullptr || saved->RowsAffected() != 1)
            {
                throw TransactionAbort{};
            }
        }
        auto removed = db::PreparedStmt(std::string(kDeletePublisherRegionalSql), characterId, row.slot, row.guildleveId);
        if (removed == nullptr || removed->RowsAffected() != 1)
        {
            throw TransactionAbort{};
        }
        clearedSlots.push_back(row.slot);
    }
}

} // namespace

GuildlevePublisherEvaluation EvaluateGuildlevePublisherHistory(std::uint32_t characterId)
{
    GuildlevePublisherEvaluation outcome;
    const bool                   committed = characterId != 0 && RunTransaction([&]()
                                                                                {
                                                                  outcome.clearedSlots.clear();
                                                                  if (!lockGuildleveCharacter(characterId))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  const auto regional = readPublisherRegional(characterId);
                                                                  if (!regional)
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  clearPublisherHistory(characterId, *regional, outcome.clearedSlots);
                                                                                });
    if (!committed)
    {
        outcome            = {};
        outcome.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve history evaluation failed" });
    }
    return outcome;
}

std::optional<GuildleveHistoryBonus> SelectGuildleveHistoryBonus(
    std::span<const std::uint16_t>                historyIds,
    std::span<const std::uint16_t>                heldIds,
    std::span<const std::uint16_t>                candidateIds,
    std::span<const GuildlevePublisherDefinition> definitions,
    std::uint16_t                                 offerLevel,
    std::uint16_t                                 highestLevel)
{
    if (historyIds.size() < kGuildleveHistoryBonusMinEntries || historyIds.size() > kGuildleveHistoryBonusMaxEntries)
    {
        return std::nullopt;
    }
    std::vector<const GuildlevePublisherDefinition*> history;
    for (const auto id : historyIds)
    {
        if (const auto* definition = findPublisherDefinition(definitions, id))
        {
            history.push_back(definition);
        }
    }
    // A full history also offers leves up to ten levels higher.
    const auto levelCap = static_cast<std::uint32_t>(offerLevel) + (historyIds.size() >= kGuildleveHistoryBonusMaxEntries ? 10U : 0U);
    // A candidate scores its level less ten per level away from the player's highest, plus 5, 3
    // and 2 for each history entry sharing its border, objective and location.
    std::optional<std::pair<std::int64_t, std::uint16_t>> best;
    for (const auto id : candidateIds)
    {
        const auto* candidate = findPublisherDefinition(definitions, id);
        if (candidate == nullptr || candidate->factionLeve || !candidate->freshQuote || candidate->level > levelCap ||
            std::find(heldIds.begin(), heldIds.end(), id) != heldIds.end())
        {
            continue;
        }
        const auto   level = static_cast<std::int64_t>(candidate->level);
        const auto   gap   = level > highestLevel ? level - highestLevel : static_cast<std::int64_t>(highestLevel) - level;
        std::int64_t score = level - 10 * gap;
        for (const auto* entry : history)
        {
            score += (entry->borderId == candidate->borderId ? 5 : 0) + (entry->objective == candidate->objective ? 3 : 0) + (entry->location == candidate->location ? 2 : 0);
        }
        if (!best || score > best->first || (score == best->first && id < best->second))
        {
            best = std::pair{ score, id };
        }
    }
    if (!best)
    {
        return std::nullopt;
    }
    const auto distinct = [&history](std::uint32_t GuildlevePublisherDefinition::* field)
    {
        std::set<std::uint32_t> values;
        for (const auto* entry : history)
        {
            if (entry->*field != 0)
            {
                values.insert(entry->*field);
            }
        }
        return values.size();
    };
    const bool sharedBorder = !history.empty() && std::all_of(history.begin(), history.end(), [&history](const auto* entry)
                                                              {
                                                                  return entry->borderId == history.front()->borderId;
                                                              });
    // 10 percent plus 5 per entry above six, plus 5 each for three objectives, three locations or
    // one shared border, and 5 or 10 at a highest level of 30 or 50.
    auto bonus = 10U + 5U * static_cast<std::uint32_t>(historyIds.size() - kGuildleveHistoryBonusMinEntries);
    bonus += distinct(&GuildlevePublisherDefinition::objective) >= 3 ? 5U : 0U;
    bonus += distinct(&GuildlevePublisherDefinition::location) >= 3 ? 5U : 0U;
    bonus += sharedBorder ? 5U : 0U;
    bonus += highestLevel >= 50 ? 10U : (highestLevel >= 30 ? 5U : 0U);
    return GuildleveHistoryBonus{ best->second, static_cast<std::uint8_t>(bonus) };
}

GuildleveHistoryBonusAcceptance AcceptGuildleveHistoryBonus(
    std::uint32_t                                 characterId,
    std::uint16_t                                 guildleveId,
    std::span<const std::uint16_t>                candidateIds,
    std::span<const GuildlevePublisherDefinition> definitions,
    std::uint16_t                                 offerLevel,
    std::uint16_t                                 highestLevel,
    std::int64_t                                  nowUtc,
    std::int32_t                                  offsetSeconds)
{
    GuildleveHistoryBonusAcceptance outcome;
    const auto*                     definition = findPublisherDefinition(definitions, guildleveId);
    if (definition == nullptr)
    {
        outcome.accepted.saveResult = { CharacterRepositoryError::InvalidRow, {}, 0 };
        return outcome;
    }
    auto       refusal   = GuildlevePublisherRefusal::None;
    const bool committed = characterId != 0 && RunTransaction([&]()
                                                              {
                                                                  refusal = GuildlevePublisherRefusal::None;
                                                                  outcome = {};
                                                                  if (!lockGuildleveCharacter(characterId))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  const auto regional = readPublisherRegional(characterId);
                                                                  if (!regional || !readAndAccrueAllowance(characterId, nowUtc, offsetSeconds))
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  std::vector<std::uint16_t>        historyIds;
                                                                  std::vector<std::uint16_t>        heldIds;
                                                                  std::vector<PublisherRegionalRow> kept;
                                                                  for (const auto& row : *regional)
                                                                  {
                                                                      if (isPublisherHistory(row))
                                                                      {
                                                                          historyIds.push_back(row.guildleveId);
                                                                      }
                                                                      else
                                                                      {
                                                                          heldIds.push_back(row.guildleveId);
                                                                          kept.push_back(row);
                                                                      }
                                                                  }
                                                                  const auto selected = SelectGuildleveHistoryBonus(historyIds, heldIds, candidateIds, definitions, offerLevel, highestLevel);
                                                                  if (!selected || selected->guildleveId != guildleveId)
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  clearPublisherHistory(characterId, *regional, outcome.clearedSlots);
                                                                  // The cleared plates are gone, so the bonus leve is a fresh accept.
                                                                  acceptRegionalGuildleveRows(characterId, guildleveId, false, *definition, kept, outcome.accepted, refusal);
                                                                  if (!outcome.accepted.applied || !outcome.accepted.charged)
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  const auto& journal = outcome.accepted.journal;
                                                                  auto        saved   = db::PreparedStmt(std::string(kSavePublisherHistoryBonusSql), selected->bonusPercent, characterId, journal.slot, guildleveId, journal.attemptCount);
                                                                  if (saved == nullptr || saved->RowsAffected() != 1)
                                                                  {
                                                                      throw TransactionAbort{};
                                                                  }
                                                                  outcome.accepted.journal.historyBonus = selected->bonusPercent;
                                                              });
    if (!committed)
    {
        outcome                     = {};
        outcome.accepted.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve history bonus acceptance failed" });
        outcome.accepted.refusal    = refusal;
    }
    return outcome;
}

GuildlevePublisherEvaluation ReturnRegionalGuildleve(std::uint32_t characterId, std::uint16_t guildleveId, bool journalBreak)
{
    GuildlevePublisherEvaluation outcome;
    const bool                   committed = characterId != 0 && guildleveId != 0 && RunTransaction([&]()
                                                                                                    {
                                                                                      outcome.clearedSlots.clear();
                                                                                      if (!lockGuildleveCharacter(characterId))
                                                                                      {
                                                                                          throw TransactionAbort{};
                                                                                      }
                                                                                      const auto regional = readPublisherRegional(characterId);
                                                                                      if (!regional)
                                                                                      {
                                                                                          throw TransactionAbort{};
                                                                                      }
                                                                                      const auto row = std::find_if(regional->begin(), regional->end(), [&](const auto& entry)
                                                                                                                    {
                                                                                                                        return entry.guildleveId == guildleveId &&
                                                                                                                               (entry.state == 3 || (journalBreak && (entry.state == 0 || (entry.state == 2 && entry.claimed))));
                                                                                                                    });
                                                                                      if (row == regional->end())
                                                                                      {
                                                                                          return;
                                                                                      }
                                                                                      // An unstarted attempt has no outcome to record.
                                                                                      auto receipt = row->state >= 2 ? db::PreparedStmt(std::string(kReadPublisherTerminalSql), characterId, row->guildleveId, row->attempts) : nullptr;
                                                                                      if (row->state >= 2 && receipt == nullptr)
                                                                                      {
                                                                                          throw TransactionAbort{};
                                                                                      }
                                                                                      if (row->state >= 2 && !receipt->Next())
                                                                                      {
                                                                                          auto saved = db::PreparedStmt(std::string(kSavePublisherTerminalSql), characterId, row->guildleveId, row->completedAt, row->completedAt, row->completedAt, row->attempts, row->difficulty, row->state, row->quote.gil, row->quote.exp, row->claimed);
                                                                                          if (saved == nullptr || saved->RowsAffected() != 1)
                                                                                          {
                                                                                              throw TransactionAbort{};
                                                                                          }
                                                                                      }
                                                                                      auto removed = db::PreparedStmt(std::string(kDeletePublisherRegionalSql), characterId, row->slot, row->guildleveId);
                                                                                      if (removed == nullptr || removed->RowsAffected() != 1)
                                                                                      {
                                                                                          throw TransactionAbort{};
                                                                                      }
                                                                                      outcome.clearedSlots.push_back(row->slot);
                                                                                                    });
    if (!committed)
    {
        outcome            = {};
        outcome.saveResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "Guildleve return failed" });
    }
    return outcome;
}

std::optional<protocol::SubPacket> BuildRegionalGuildleveUpdatePacket(
    std::uint32_t actorId, const CharacterRegionalGuildleve& guildleve)
{
    if (actorId == 0 || guildleve.slot >= 8 || guildleve.guildleveId == 0)
    {
        return std::nullopt;
    }
    const auto                                                suffix = "[" + std::to_string(guildleve.slot) + "]";
    const std::array<protocol::map::SetActorPropertyValue, 3> values = {
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("work.guildleveId" + suffix), guildleve.guildleveId),
        protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.guildleveDone" + suffix), guildleve.abandoned ? 1 : 0),
        protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.guildleveChecked" + suffix), guildleve.completed ? 1 : 0)
    };
    return protocol::map::BuildSetActorPropertyValuesPacket(actorId, kQuestJournalTargetName, values, false, false);
}

std::optional<protocol::SubPacket> BuildRegionalGuildleveClearPacket(
    std::uint32_t actorId, std::uint16_t slot)
{
    if (actorId == 0 || slot >= 8)
    {
        return std::nullopt;
    }
    const auto                                                suffix = "[" + std::to_string(slot) + "]";
    const std::array<protocol::map::SetActorPropertyValue, 3> values = {
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("work.guildleveId" + suffix), 0),
        protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.guildleveDone" + suffix), 0),
        protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.guildleveChecked" + suffix), 0)
    };
    return protocol::map::BuildSetActorPropertyValuesPacket(actorId, kQuestJournalTargetName, values, false, false);
}

} // namespace bahamut::map
