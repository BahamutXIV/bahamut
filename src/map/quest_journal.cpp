#include "quest_journal.h"

#include "hash/murmur2.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"

#include "db/database.h"
#include "db/transaction.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <memory>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::uint32_t maskedQuestId(std::uint32_t questId)
{
    return questId & kCharacterScenarioQuestIdMask;
}

[[nodiscard]] bool isMilestoneCharacter(char value) noexcept
{
    const unsigned char byte = static_cast<unsigned char>(value);
    return std::isalnum(byte) != 0 || value == ':' || value == '/' || value == '_' ||
           value == '-' || value == '.';
}

} // namespace

std::string BuildQuestScenarioPropertyName(std::uint16_t slot)
{
    return std::string("playerWork.questScenario[") + std::to_string(slot) + "]";
}

std::optional<protocol::SubPacket> BuildQuestJournalUpdatePacket(
    std::uint32_t actorId,
    std::uint16_t slot,
    std::uint32_t packedQuestId,
    std::uint32_t timestamp)
{
    if (actorId == 0 || slot >= kQuestJournalScenarioSlotCount)
    {
        return std::nullopt;
    }

    const std::string                                         propertyName = BuildQuestScenarioPropertyName(slot);
    const std::array<protocol::map::SetActorPropertyValue, 1> values       = {
        protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2(propertyName),
            packedQuestId)
    };

    return protocol::map::BuildSetActorPropertyValuesPacket(
        actorId,
        kQuestJournalTargetName,
        values,
        false,
        false,
        timestamp);
}

CharacterSaveResult SaveScenarioQuest(
    std::uint32_t                 characterId,
    const CharacterScenarioQuest& quest)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterScenarioQuestSql),
            characterId,
            quest.slot,
            quest.questId,
            quest.currentPhase,
            quest.questData,
            quest.questFlags,
            quest.counters[0],
            quest.counters[1],
            quest.counters[2],
            quest.counters[3],
            quest.npcLsFrom,
            quest.npcLsMsgStep,
            quest.questId,
            quest.currentPhase,
            quest.questData,
            quest.questFlags,
            quest.counters[0],
            quest.counters[1],
            quest.counters[2],
            quest.counters[3],
            quest.npcLsFrom,
            quest.npcLsMsgStep),
        "save scenario quest failed");
}

CharacterSaveResult CompleteScenarioQuest(
    std::uint32_t characterId,
    std::uint32_t questId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kCompleteCharacterScenarioQuestSql), characterId, maskedQuestId(questId)),
        "complete scenario quest failed");
}

CharacterSaveResult RemoveScenarioQuest(
    std::uint32_t characterId,
    std::uint32_t questId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kRemoveCharacterScenarioQuestSql), characterId, maskedQuestId(questId)),
        "remove scenario quest failed");
}

CharacterSaveResult RemoveCompletedQuest(
    std::uint32_t characterId,
    std::uint32_t questId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kRemoveCharacterCompletedQuestSql), characterId, maskedQuestId(questId)),
        "remove completed quest failed");
}

CharacterSaveResult CompleteScenarioQuestAndRemoveActive(
    std::uint32_t characterId,
    std::uint32_t questId)
{
    CharacterSaveResult workResult;
    const bool          committed = db::RunTransaction(
        [&]()
        {
            std::unique_ptr<db::ResultSet> completed = db::PreparedStmt(
                std::string(kCompleteCharacterScenarioQuestSql), characterId, maskedQuestId(questId));
            if (completed == nullptr)
            {
                workResult = { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "complete scenario quest failed" }, 0 };
                throw db::TransactionAbort{};
            }

            std::unique_ptr<db::ResultSet> removed = db::PreparedStmt(
                std::string(kRemoveCharacterScenarioQuestSql), characterId, maskedQuestId(questId));
            if (removed == nullptr)
            {
                workResult = { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "remove scenario quest failed" }, completed->RowsAffected() };
                throw db::TransactionAbort{};
            }

            workResult.rowsAffected = completed->RowsAffected() + removed->RowsAffected();
        });

    if (workResult.error != CharacterRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return MakeTransactionFailure(
            { db::DbError::TransactionFailed, "complete-and-remove scenario quest transaction failed" }, workResult.rowsAffected);
    }

    return workResult;
}

CharacterSaveResult LockScenarioQuestInCurrentTransaction(
    std::uint32_t characterId,
    std::uint32_t questId,
    bool&         present)
{
    present   = false;
    auto rows = db::PreparedStmt(std::string(kLockCharacterScenarioQuestSql), characterId, maskedQuestId(questId));
    if (rows == nullptr)
    {
        return MakeQueryFailure("lock scenario quest failed");
    }
    present = rows->Next();
    return {};
}

CharacterSaveResult ReadQuestVarInCurrentTransaction(
    std::uint32_t                characterId,
    std::string_view             name,
    std::uint32_t                nowUtc,
    std::optional<std::int32_t>& value)
{
    value     = std::nullopt;
    auto rows = db::PreparedStmt(std::string(kLockQuestVarSql), characterId, std::string(name));
    if (rows == nullptr)
    {
        return MakeQueryFailure("read quest var failed");
    }
    if (!rows->Next())
    {
        return {};
    }
    if (rows->IsNull("value") || rows->IsNull("expiry"))
    {
        return { CharacterRepositoryError::InvalidRow, { db::DbError::QueryFailed, "invalid quest var row" }, 0 };
    }
    const auto expiry = rows->Get<std::uint32_t>("expiry");
    if (expiry == 0 || expiry > nowUtc)
    {
        value = rows->Get<std::int32_t>("value");
    }
    return {};
}

CharacterSaveResult CompleteScenarioQuestInCurrentTransaction(
    std::uint32_t characterId,
    std::uint32_t questId)
{
    auto inserted = db::PreparedStmt(std::string(kInsertCompletedQuestStrictSql), characterId, maskedQuestId(questId));
    if (inserted == nullptr || inserted->RowsAffected() != 1)
    {
        return MakeQueryFailure("insert completed quest failed");
    }
    auto removed = db::PreparedStmt(std::string(kRemoveCharacterScenarioQuestSql), characterId, maskedQuestId(questId));
    if (removed == nullptr || removed->RowsAffected() != 1)
    {
        return MakeQueryFailure("remove active quest failed");
    }
    return { CharacterRepositoryError::None, {}, 2 };
}

void UpsertCharacterVar(
    CharacterCore&   character,
    std::string_view name,
    std::int32_t     value)
{
    const auto found = std::find_if(
        character.vars.begin(),
        character.vars.end(),
        [name](const CharacterVar& var)
        {
            return var.name == name;
        });
    if (found != character.vars.end())
    {
        found->value  = value;
        found->expiry = 0;
    }
    else
    {
        character.vars.push_back(CharacterVar{ std::string(name), value, 0 });
    }
}

std::string BuildQuestVarPrefix(std::uint32_t questId)
{
    // Same prefix as Quest.getVarPrefix, so a native full-prefix
    // clear reaches exactly the CharVars a Lua clearVarsWithPrefix call would.
    return "Quest[" + std::to_string(maskedQuestId(questId)) + "]";
}

std::string BuildQuestProgVarName(std::uint32_t questId)
{
    return BuildQuestVarPrefix(questId) + "Prog";
}

std::string BuildQuestCounterVarName(std::uint32_t questId, std::uint8_t index)
{
    return BuildQuestVarPrefix(questId) + "Counter" +
           std::to_string(static_cast<unsigned>(index));
}

std::optional<std::string> BuildQuestTransitionMarkerName(
    std::uint32_t    questId,
    std::string_view milestone)
{
    // Milestones are deliberately namespaced by content (for example,
    // "food_for_thought:rumor_1") so unrelated scripts cannot collide.
    if (milestone.empty() || milestone.find(':') == std::string_view::npos ||
        milestone.size() > 48 ||
        !std::all_of(milestone.begin(), milestone.end(), isMilestoneCharacter))
    {
        return std::nullopt;
    }

    std::string result = BuildQuestVarPrefix(questId) + "Milestone:";
    result += milestone;
    if (result.size() > 64)
    {
        return std::nullopt;
    }
    return result;
}

CharacterSaveResult SaveQuestTransitionInCurrentTransaction(
    std::uint32_t                                         characterId,
    const CharacterScenarioQuest&                         quest,
    std::string_view                                      progVarName,
    std::int32_t                                          progValue,
    std::string_view                                      markerVarName,
    std::span<const std::pair<std::string, std::int32_t>> counterVars)
{
    CharacterSaveResult result;
    if (characterId == 0 || quest.questId == 0 || progVarName.empty() || markerVarName.empty())
    {
        return MakeQueryFailure("invalid quest transition arguments");
    }

    std::unique_ptr<db::ResultSet> questResult = db::PreparedStmt(
        std::string(kSaveCharacterScenarioQuestSql),
        characterId,
        quest.slot,
        quest.questId,
        quest.currentPhase,
        quest.questData,
        quest.questFlags,
        quest.counters[0],
        quest.counters[1],
        quest.counters[2],
        quest.counters[3],
        quest.npcLsFrom,
        quest.npcLsMsgStep,
        quest.questId,
        quest.currentPhase,
        quest.questData,
        quest.questFlags,
        quest.counters[0],
        quest.counters[1],
        quest.counters[2],
        quest.counters[3],
        quest.npcLsFrom,
        quest.npcLsMsgStep);
    if (questResult == nullptr)
    {
        result = MakeQueryFailure("save quest transition journal failed");
        return result;
    }

    std::unique_ptr<db::ResultSet> progResult = db::PreparedStmt(
        std::string(kSaveQuestTransitionVarSql),
        characterId,
        std::string(progVarName),
        progValue,
        progValue);
    if (progResult == nullptr)
    {
        result              = MakeQueryFailure("save quest transition Prog failed");
        result.rowsAffected = questResult->RowsAffected();
        return result;
    }

    std::unique_ptr<db::ResultSet> markerResult = db::PreparedStmt(
        std::string(kSaveQuestTransitionVarSql),
        characterId,
        std::string(markerVarName),
        static_cast<std::int32_t>(1),
        static_cast<std::int32_t>(1));
    if (markerResult == nullptr)
    {
        result              = MakeQueryFailure("save quest transition milestone failed");
        result.rowsAffected = questResult->RowsAffected() + progResult->RowsAffected();
        return result;
    }

    result.rowsAffected = questResult->RowsAffected() + progResult->RowsAffected() +
                          markerResult->RowsAffected();

    // Counters land on named CharVars in the same transaction as
    // Prog/milestone, so a mid-write failure rolls the whole
    // transition back atomically.
    std::uint64_t rowsBeforeCounters = result.rowsAffected;
    for (const auto& [counterName, counterValue] : counterVars)
    {
        std::unique_ptr<db::ResultSet> counterResult = db::PreparedStmt(
            std::string(kSaveQuestTransitionVarSql),
            characterId,
            counterName,
            counterValue,
            counterValue);
        if (counterResult == nullptr)
        {
            result              = MakeQueryFailure("save quest transition counter failed");
            result.rowsAffected = rowsBeforeCounters;
            return result;
        }
        rowsBeforeCounters += counterResult->RowsAffected();
    }
    result.rowsAffected = rowsBeforeCounters;
    return result;
}

QuestTransitionSaveResult SaveQuestTransition(
    std::uint32_t                                         characterId,
    const CharacterScenarioQuest&                         quest,
    std::string_view                                      progVarName,
    std::int32_t                                          progValue,
    std::string_view                                      markerVarName,
    std::span<const std::pair<std::string, std::int32_t>> counterVars)
{
    QuestTransitionSaveResult result;
    if (characterId == 0 || quest.questId == 0 || progVarName.empty() || markerVarName.empty())
    {
        result.saveResult = MakeQueryFailure("invalid quest transition arguments");
        return result;
    }

    CharacterSaveResult workResult;
    const bool          committed = db::RunTransaction(
        [&]()
        {
            workResult = SaveQuestTransitionInCurrentTransaction(
                characterId, quest, progVarName, progValue, markerVarName, counterVars);
            if (!workResult.Succeeded())
            {
                throw db::TransactionAbort{};
            }
        });

    if (workResult.error != CharacterRepositoryError::None)
    {
        result.saveResult = workResult;
        return result;
    }
    if (!committed)
    {
        result.saveResult = MakeTransactionFailure(
            { db::DbError::TransactionFailed, "save quest transition transaction failed" },
            workResult.rowsAffected);
        return result;
    }

    result.outcome    = QuestTransitionStoreResult::Applied;
    result.saveResult = workResult;
    return result;
}

std::vector<protocol::map::SetActorPropertyValue> BuildLocalGuildleveWorkValues(
    std::uint16_t slot, const CharacterLocalGuildleve* row)
{
    constexpr std::uint32_t kLocalIdBase = 120000;
    constexpr std::uint32_t kLocalIdMax  = kLocalIdBase + 0xFFFF;
    if (slot >= 8 || (row != nullptr && (row->questId <= kLocalIdBase || row->questId > kLocalIdMax)))
    {
        return {};
    }
    using State              = CharacterLocalGuildleveAttempt::State;
    const std::string suffix = "[" + std::to_string(8U + slot) + "]";
    const State       state  = row != nullptr && row->attempt ? row->attempt->state : State::Accepted;
    const bool        done   = state == State::Completed || state == State::Failed;
    // (done, checked) as the client journal reads them: xivl-client-scripts:docs/guildleve-journal-lifecycle.md.
    const bool checked = state == State::Active || state == State::Completed;
    return {
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("work.guildleveId" + suffix), row != nullptr ? static_cast<std::uint16_t>(row->questId - kLocalIdBase) : 0),
        protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.guildleveDone" + suffix), done ? 1 : 0),
        protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.guildleveChecked" + suffix), checked ? 1 : 0)
    };
}

} // namespace bahamut::map
