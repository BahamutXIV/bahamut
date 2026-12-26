#pragma once

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

inline constexpr std::uint16_t    kQuestJournalScenarioSlotCount = 16;
inline constexpr std::string_view kQuestJournalTargetName        = "playerWork/journal";
// Closes work.guildleve* updates: xivl-captures:studies/property-stream-hash-catalog/derived/property-records.csv.
inline constexpr std::string_view kGuildleveJournalTargetName = "work/guildleve";

// Find-or-insert write for a CharVar: storage only, no clamping or delta
// policy. Callers compute the final value and pass it in.
void UpsertCharacterVar(
    CharacterCore&   character,
    std::string_view name,
    std::int32_t     value);

[[nodiscard]] std::string                        BuildQuestScenarioPropertyName(std::uint16_t slot);
[[nodiscard]] std::optional<protocol::SubPacket> BuildQuestJournalUpdatePacket(
    std::uint32_t actorId,
    std::uint16_t slot,
    std::uint32_t packedQuestId,
    std::uint32_t timestamp = 0);

// Work-array projection of a local leve at index 8 + slot, value = id - 120000. A null row
// clears it. Empty outside slots 0..7 and ids 120001..185535. Done marks a Failed attempt.
[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> BuildLocalGuildleveWorkValues(
    std::uint16_t slot, const CharacterLocalGuildleve* row);

inline constexpr std::string_view kSaveCharacterScenarioQuestSql =
    "INSERT INTO chara_quest_scenario "
    "(character_id, slot, quest_id, current_phase, quest_data, quest_flags, "
    "current_counter_0, current_counter_1, current_counter_2, current_counter_3, "
    "npc_ls_from, npc_ls_msg_step) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
    "ON DUPLICATE KEY UPDATE "
    "quest_id = ?, current_phase = ?, quest_data = ?, quest_flags = ?, "
    "current_counter_0 = ?, current_counter_1 = ?, current_counter_2 = ?, "
    "current_counter_3 = ?, npc_ls_from = ?, npc_ls_msg_step = ?";

inline constexpr std::string_view kSaveQuestTransitionVarSql =
    "INSERT INTO chara_vars (character_id, name, value, expiry) "
    "VALUES (?, ?, ?, 0) "
    "ON DUPLICATE KEY UPDATE value = ?, expiry = 0";

inline constexpr std::string_view kCompleteCharacterScenarioQuestSql =
    "INSERT INTO chara_quest_completed "
    "(character_id, quest_id) "
    "VALUES (?, ?) "
    "ON DUPLICATE KEY UPDATE character_id=character_id";

inline constexpr std::string_view kRemoveCharacterScenarioQuestSql =
    "DELETE FROM chara_quest_scenario "
    "WHERE character_id = ? and quest_id = ?";

inline constexpr std::string_view kInsertCompletedQuestStrictSql =
    "INSERT INTO chara_quest_completed (character_id, quest_id) VALUES (?, ?)";

inline constexpr std::string_view kLockCharacterScenarioQuestSql =
    "SELECT slot FROM chara_quest_scenario "
    "WHERE character_id = ? AND quest_id = ? FOR UPDATE";

inline constexpr std::string_view kLockQuestVarSql =
    "SELECT value, expiry FROM chara_vars WHERE character_id = ? AND name = ? FOR UPDATE";

inline constexpr std::string_view kRemoveCharacterCompletedQuestSql =
    "DELETE FROM chara_quest_completed "
    "WHERE character_id = ? AND quest_id = ?";

[[nodiscard]] CharacterSaveResult SaveScenarioQuest(
    std::uint32_t                 characterId,
    const CharacterScenarioQuest& quest);
[[nodiscard]] CharacterSaveResult CompleteScenarioQuest(
    std::uint32_t characterId,
    std::uint32_t questId);
[[nodiscard]] CharacterSaveResult RemoveScenarioQuest(
    std::uint32_t characterId,
    std::uint32_t questId);
[[nodiscard]] CharacterSaveResult RemoveCompletedQuest(
    std::uint32_t characterId,
    std::uint32_t questId);

[[nodiscard]] CharacterSaveResult CompleteScenarioQuestAndRemoveActive(
    std::uint32_t characterId,
    std::uint32_t questId);

enum class QuestTransitionStoreResult
{
    Applied,
    PersistenceFailed,
};

struct QuestTransitionSaveResult
{
    QuestTransitionStoreResult outcome = QuestTransitionStoreResult::PersistenceFailed;
    CharacterSaveResult        saveResult;

    [[nodiscard]] bool Succeeded() const
    {
        return outcome != QuestTransitionStoreResult::PersistenceFailed &&
               saveResult.Succeeded();
    }
};

[[nodiscard]] std::string BuildQuestVarPrefix(std::uint32_t questId);
[[nodiscard]] std::string BuildQuestProgVarName(std::uint32_t questId);
[[nodiscard]] std::string BuildQuestCounterVarName(
    std::uint32_t questId,
    std::uint8_t  index);
[[nodiscard]] std::optional<std::string> BuildQuestTransitionMarkerName(
    std::uint32_t    questId,
    std::string_view milestone);
// The in-transaction writers below never start or commit; the caller owns
// the transaction and rolls back on any failure they report.
[[nodiscard]] CharacterSaveResult SaveQuestTransitionInCurrentTransaction(
    std::uint32_t                                         characterId,
    const CharacterScenarioQuest&                         quest,
    std::string_view                                      progVarName,
    std::int32_t                                          progValue,
    std::string_view                                      markerVarName,
    std::span<const std::pair<std::string, std::int32_t>> counterVars = {});
[[nodiscard]] CharacterSaveResult LockScenarioQuestInCurrentTransaction(
    std::uint32_t characterId,
    std::uint32_t questId,
    bool&         present);
// An expired row reads as absent.
[[nodiscard]] CharacterSaveResult ReadQuestVarInCurrentTransaction(
    std::uint32_t                characterId,
    std::string_view             name,
    std::uint32_t                nowUtc,
    std::optional<std::int32_t>& value);
// Unlike CompleteScenarioQuest, a completed row that already exists fails.
[[nodiscard]] CharacterSaveResult CompleteScenarioQuestInCurrentTransaction(
    std::uint32_t characterId,
    std::uint32_t questId);
[[nodiscard]] QuestTransitionSaveResult SaveQuestTransition(
    std::uint32_t                                         characterId,
    const CharacterScenarioQuest&                         quest,
    std::string_view                                      progVarName,
    std::int32_t                                          progValue,
    std::string_view                                      markerVarName,
    std::span<const std::pair<std::string, std::int32_t>> counterVars = {});

} // namespace bahamut::map
