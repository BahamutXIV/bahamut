#pragma once

#include "character_state.h"

#include "db/database.h"
#include "session/session_types.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

enum class CharacterRepositoryError
{
    None,
    NotFound,
    QueryFailed,
    TransactionFailed,
    InvalidRow
};

struct CharacterLoadResult
{
    CharacterRepositoryError     error = CharacterRepositoryError::None;
    db::DbStatus                 dbStatus;
    std::optional<CharacterCore> character;

    [[nodiscard]] bool Succeeded() const;
};

struct CharacterJailLoadResult
{
    CharacterRepositoryError           error = CharacterRepositoryError::None;
    db::DbStatus                       dbStatus;
    std::optional<CharacterJailOrigin> origin;

    [[nodiscard]] bool Succeeded() const
    {
        return error == CharacterRepositoryError::None && dbStatus.Succeeded();
    }
};

[[nodiscard]] CharacterJailLoadResult LoadCharacterJail(std::uint32_t characterId);

struct CharacterSaveResult
{
    CharacterRepositoryError error = CharacterRepositoryError::None;
    db::DbStatus             dbStatus;
    std::uint64_t            rowsAffected = 0;

    [[nodiscard]] bool Succeeded() const;
};

inline bool CharacterLoadResult::Succeeded() const
{
    return error == CharacterRepositoryError::None && dbStatus.Succeeded() && character.has_value();
}

inline bool CharacterSaveResult::Succeeded() const
{
    return error == CharacterRepositoryError::None && dbStatus.Succeeded();
}

[[nodiscard]] inline CharacterSaveResult MakeTransactionFailure(db::DbStatus status, std::uint64_t rowsAffected = 0)
{
    return { CharacterRepositoryError::TransactionFailed, std::move(status), rowsAffected };
}

[[nodiscard]] inline CharacterSaveResult MakeQueryFailure(std::string_view context)
{
    return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, std::string(context) }, 0 };
}

// Converts a write statement's result; a null result is a query failure.
[[nodiscard]] inline CharacterSaveResult MakeSaveResult(std::unique_ptr<db::ResultSet> rset, std::string_view failureContext)
{
    if (rset == nullptr)
    {
        return MakeQueryFailure(failureContext);
    }

    CharacterSaveResult result;
    result.rowsAffected = rset->RowsAffected();
    return result;
}

struct AchievementProgressChange
{
    std::uint32_t achievementId    = 0;
    std::uint32_t progress         = 0;
    std::uint32_t listStepMask     = 0;
    std::uint32_t requiredProgress = 0;
    bool          increment        = false;
};

struct AchievementSaveResult
{
    CharacterSaveResult        save;
    std::vector<std::uint32_t> earnedIds;
    std::uint32_t              points = 0;
    // The commit was sent without a confirmed reply, so the rows may hold it.
    bool replyLost = false;
};

[[nodiscard]] std::vector<AchievementProgressChange> MobKillAchievementChanges();
[[nodiscard]] std::vector<AchievementProgressChange> ClassLevelAchievementChanges(
    ClassId classId, const CharacterClassLevels& levels);

// The family a claimed levequest counts toward. None pays gil without counting a completion.
enum class LevequestKind
{
    None,
    Regional,
    Local,
    Faction,
};

[[nodiscard]] std::vector<AchievementProgressChange> LevequestAchievementChanges(LevequestKind completed, std::uint32_t gil);

[[nodiscard]] AchievementSaveResult SaveCharacterAchievementProgress(
    std::uint32_t characterId, std::span<const AchievementProgressChange> changes);

// The same writes inside the caller's character transaction. result takes the
// earned ids and points, which hold only if that transaction commits.
[[nodiscard]] CharacterSaveResult SaveCharacterAchievementProgressInCurrentTransaction(
    std::uint32_t characterId, std::span<const AchievementProgressChange> changes, AchievementSaveResult& result);

// Completes the category's master row and pays what the category already holds.
// earnedIds starts with the category and is empty when it was already unlocked.
[[nodiscard]] AchievementSaveResult SaveAchievementCategoryUnlock(
    std::uint32_t characterId, std::uint32_t categoryId);

inline constexpr std::string_view kGetCharacterCoreSql =
    "SELECT chara.id, name, position_x, position_y, position_z, rotation, actor_state, "
    "current_zone_id, destination_zone_id, destination_spawn_type, current_private_area, "
    "current_private_area_type, guardian, birth_day, birth_month, initial_town, tribe, "
    "gc_current, gc_limsa_rank, gc_gridania_rank, gc_uldah_rank, current_title, current_job, "
    "rest_bonus, rest_bonus_checkpoint, achievement_points, play_time, homepoint, homepoint_inn, hp, mp, "
    "main_skill, gm_level, gm_badge, head_hidden, main_hand_hidden, action_queue_enabled, anima, anima_recovery_time, "
    "content_return_zone_id, content_return_x, "
    "content_return_y, content_return_z, content_return_rotation "
    "FROM chara INNER JOIN chara_parametersave "
    "ON chara.id = chara_parametersave.character_id "
    "WHERE chara.id = ? AND chara.state = 2";

inline constexpr std::string_view kFindCharacterIdByAccountAndNameSql =
    "SELECT chara.id FROM chara INNER JOIN accounts ON accounts.id = chara.account_id "
    "WHERE accounts.username = ? AND chara.name = ? AND chara.state = 2 "
    "ORDER BY chara.id LIMIT 1";

inline constexpr std::string_view kGetCharacterClassLevelsSql =
    "SELECT pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, gsm, ltw, wvr, alc, cul, min, btn, fsh "
    "FROM chara_class_levels WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterClassExperienceSql =
    "SELECT pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, gsm, ltw, wvr, alc, cul, min, btn, fsh "
    "FROM chara_class_exp WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterAttributeAllocationSql =
    "SELECT strength_spent, vitality_spent, dexterity_spent, intelligence_spent, mind_spent, piety_spent "
    "FROM chara_custom_attributes WHERE character_id = ? AND class_id = ?";

struct CharacterAttributeAllocationLoadResult
{
    CharacterRepositoryError     error = CharacterRepositoryError::None;
    db::DbStatus                 dbStatus;
    CharacterAttributeAllocation allocation;

    [[nodiscard]] bool Succeeded() const
    {
        return error == CharacterRepositoryError::None && dbStatus.Succeeded();
    }
};

[[nodiscard]] CharacterAttributeAllocationLoadResult LoadCharacterAttributeAllocation(
    std::uint32_t characterId,
    ClassId       classId);

inline constexpr std::string_view kGetCharacterAppearanceSql =
    "SELECT base_id, size, voice, skin_color, hair_style, hair_color, hair_highlight_color, "
    "hair_variation, eye_color, characteristics, characteristics_color, face_type, ears, "
    "face_mouth, face_features, face_nose, face_eye_shape, face_iris_size, face_eyebrows, "
    "main_hand, off_hand, head, body, legs, hands, feet, waist, neck, left_index, "
    "right_index, left_finger, right_finger, left_ear, right_ear "
    "FROM chara_appearance WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterStatusEffectsSql =
    "SELECT status_id, duration, magnitude, tick, tier, extra "
    "FROM chara_status_effects WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterCompanionSql =
    "SELECT skin, personality, coordinate, nickname "
    "FROM chara_companion WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterTimersSql =
    "SELECT thousand_maws, dzemael_darkhold, bowl_of_embers_hard, bowl_of_embers, "
    "thornmarch, aurum_vale, cutters_cry, battle_aleport, battle_hyrstmill, "
    "battle_golden_bazaar, howling_eye_hard, howling_eye, castrum_novum, "
    "bowl_of_embers_extreme, rivenroad, rivenroad_hard, behests, company_behests, "
    "return_timer, skirmish FROM chara_timers WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterHotbarSql =
    "SELECT hotbar_slot, command_id, recast_time FROM chara_hotbar "
    "WHERE character_id = ? AND class_id = ? ORDER BY hotbar_slot";

inline constexpr std::string_view kGetCharacterScenarioQuestsSql =
    "SELECT slot, quest_id, quest_data, quest_flags, current_phase, "
    "current_counter_0, current_counter_1, current_counter_2, current_counter_3, "
    "npc_ls_from, npc_ls_msg_step "
    "FROM chara_quest_scenario WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterCompletedQuestsSql =
    "SELECT quest_id FROM chara_quest_completed WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterAetherytesSql =
    "SELECT aetheryte_id FROM chara_aetherytes WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterCommandsSql =
    "SELECT command_id FROM chara_commands WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterLocalGuildlevesSql =
    "SELECT slot, quest_id, abandoned, completed, variant, attempt_generation, attempt_state, attempts_remaining "
    "FROM chara_quest_guildleve_local WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterRegionalGuildlevesSql =
    "SELECT slot, guildleve_id, abandoned, completed, attempt_state, attempt_count, difficulty, start_time, completion_time, aim_num1, aim_num2, aim_num3, aim_num4, aim_num_now1, aim_num_now2, aim_num_now3, aim_num_now4, reward_claimed, reward_gil, reward_exp, history_bonus, clear_seconds, exp_paid "
    "FROM chara_quest_guildleve_regional WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterNpcLinkshellsSql =
    "SELECT npc_linkshell_id, is_calling, is_extra "
    "FROM chara_npc_linkshells WHERE character_id = ?";

inline constexpr std::string_view kGetCharacterItemPackageSql =
    "SELECT chara_inventory.item_instance_id, item_instances.item_id, "
    "item_instance_modifiers.item_instance_id AS modifierId, quantity, quality, "
    "dealing_value, dealing_mode, dealing_attached1, dealing_attached2, dealing_attached3, "
    "dealing_tag, bazaar_mode, item_instance_modifiers.durability, main_quality, sub_quality1, sub_quality2, sub_quality3, "
    "param1, param2, param3, spiritbind, materia1, materia2, materia3, materia4, materia5, "
    "item.durability AS catalog_durability, item.is_exclusive AS catalog_exclusive "
    "FROM chara_inventory "
    "INNER JOIN item_instances ON chara_inventory.item_instance_id = item_instances.id "
    "LEFT JOIN item ON item_instances.item_id = item.item_id "
    "LEFT JOIN item_instance_modifiers ON item_instances.id = item_instance_modifiers.item_instance_id "
    "LEFT JOIN item_instance_dealing ON item_instances.id = item_instance_dealing.item_instance_id "
    "WHERE character_id = ? AND item_package = ? ORDER BY slot ASC";

inline constexpr std::string_view kGetCharacterEquipmentSql =
    "SELECT equip_slot, item_instance_id FROM chara_inventory_equipment "
    "WHERE character_id = ? AND (class_id = ? OR class_id = 0) ORDER BY equip_slot";

inline constexpr std::string_view kSelectMaxServerItemIdSql =
    "SELECT MAX(id) FROM item_instances WHERE id >= ? AND id <= ?";

inline constexpr std::string_view kGetCharacterVarsSql =
    "SELECT name, value, expiry FROM chara_vars WHERE character_id = ?";

inline constexpr std::string_view kDeleteExpiredCharacterVarsSql =
    "DELETE FROM chara_vars WHERE character_id = ? AND expiry > 0 AND expiry <= ?";

// The pending API has no NULL bind. Each content_return_* value follows the
// return zone id, and a zero zone writes NULL to all five columns.
inline constexpr std::string_view kSavePlayerPositionSql =
    "UPDATE chara SET "
    "position_x = ?, "
    "position_y = ?, "
    "position_z = ?, "
    "rotation = ?, "
    "destination_zone_id = ?, "
    "destination_spawn_type = ?, "
    "current_zone_id = ?, "
    "current_private_area = ?, "
    "current_private_area_type = ?, "
    "content_return_zone_id = NULLIF(?, 0), "
    "content_return_x = IF(? = 0, NULL, ?), "
    "content_return_y = IF(? = 0, NULL, ?), "
    "content_return_z = IF(? = 0, NULL, ?), "
    "content_return_rotation = IF(? = 0, NULL, ?) "
    "WHERE id = ?";

inline constexpr std::string_view kSavePlayerPlayTimeSql =
    "UPDATE chara SET "
    "play_time = ? "
    "WHERE id = ?";

[[nodiscard]] CharacterLoadResult LoadCharacterCore(std::uint32_t characterId);
// Same read as LoadCharacterCore without its load-time repairs (expired var delete, anima save).
[[nodiscard]] CharacterLoadResult LoadCharacterCoreReadOnly(std::uint32_t characterId);
// Core row, item id floor, regional Guildleve journal, item packages and equipment only: the
// fields an inventory operation and its resync read. Skips the remaining load queries and repairs.
[[nodiscard]] CharacterLoadResult LoadCharacterInventoryCore(std::uint32_t characterId);

// Read-only lookup of a state-2 character by its account username and character name.
[[nodiscard]] std::optional<std::uint32_t> FindCharacterIdByAccountAndName(
    std::string_view accountName,
    std::string_view characterName);

[[nodiscard]] CharacterSaveResult SavePlayerPosition(
    const CharacterCore& character,
    PositionSaveRouting  routing = PositionSaveRouting::Live);
[[nodiscard]] CharacterSaveResult SavePlayerPlayTime(
    std::uint32_t characterId,
    std::uint32_t playTime);

inline constexpr std::string_view kSaveCharacterAnimaSql =
    "UPDATE chara SET anima = ?, anima_recovery_time = ? WHERE id = ?";

inline constexpr std::string_view kSaveCharacterReturnTimerSql =
    "INSERT INTO chara_timers (character_id, return_timer) VALUES (?, ?) "
    "ON DUPLICATE KEY UPDATE return_timer = VALUES(return_timer)";

inline constexpr std::string_view kSaveCharacterBehestTimerSql =
    "INSERT INTO chara_timers (character_id, behests) VALUES (?, ?) "
    "ON DUPLICATE KEY UPDATE behests = VALUES(behests)";

// Writes only over the endpoint the restore replaces, so a newer sign-up saved elsewhere stands.
inline constexpr std::string_view kRestoreCharacterBehestTimerSql =
    "UPDATE chara_timers SET behests = ? WHERE character_id = ? AND behests = ?";

// Keeps the later end, so a second run's shorter outcome never shortens a lockout.
inline constexpr std::string_view kSaveCharacterSkirmishTimerSql =
    "INSERT INTO chara_timers (character_id, skirmish) VALUES (?, ?) "
    "ON DUPLICATE KEY UPDATE skirmish = GREATEST(COALESCE(skirmish, 0), VALUES(skirmish))";

[[nodiscard]] CharacterSaveResult SaveCharacterAnima(
    std::uint32_t characterId,
    std::uint8_t  anima,
    std::uint32_t recoveryTime);

[[nodiscard]] CharacterSaveResult SaveCharacterReturnTimer(
    std::uint32_t characterId,
    std::uint32_t returnTime);
[[nodiscard]] CharacterSaveResult SaveCharacterBehestTimer(
    std::uint32_t characterId,
    std::uint32_t endpoint);
// rowsAffected is zero when the slot no longer holds the replaced endpoint.
[[nodiscard]] CharacterSaveResult RestoreCharacterBehestTimer(
    std::uint32_t characterId,
    std::uint32_t endpoint,
    std::uint32_t replaced);
[[nodiscard]] CharacterSaveResult SaveCharacterSkirmishTimer(
    std::uint32_t characterId,
    std::uint32_t endpoint);
// One of the sixteen content retry timers. Keeps the later end, as Skirmish does.
[[nodiscard]] CharacterSaveResult SaveCharacterContentTimer(
    std::uint32_t      characterId,
    CharacterTimerSlot slot,
    std::uint32_t      endpoint);

inline constexpr std::string_view kSaveCharacterClassExperienceSql =
    "INSERT INTO chara_class_exp "
    "(character_id, pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, "
    "gsm, ltw, wvr, alc, cul, min, btn, fsh) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
    "ON DUPLICATE KEY UPDATE "
    "pug=?, gla=?, mrd=?, arc=?, lnc=?, thm=?, cnj=?, crp=?, bsm=?, "
    "arm=?, gsm=?, ltw=?, wvr=?, alc=?, cul=?, min=?, btn=?, fsh=?";

inline constexpr std::string_view kSaveCharacterClassLevelsSql =
    "INSERT INTO chara_class_levels "
    "(character_id, pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, "
    "gsm, ltw, wvr, alc, cul, min, btn, fsh) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
    "ON DUPLICATE KEY UPDATE "
    "pug=?, gla=?, mrd=?, arc=?, lnc=?, thm=?, cnj=?, crp=?, bsm=?, "
    "arm=?, gsm=?, ltw=?, wvr=?, alc=?, cul=?, min=?, btn=?, fsh=?";

inline constexpr std::string_view kSaveCharacterAttributeAllocationSql =
    "INSERT INTO chara_custom_attributes "
    "(character_id, class_id, strength_spent, vitality_spent, dexterity_spent, "
    "intelligence_spent, mind_spent, piety_spent) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?) "
    "ON DUPLICATE KEY UPDATE "
    "strength_spent=?, vitality_spent=?, dexterity_spent=?, intelligence_spent=?, "
    "mind_spent=?, piety_spent=?";

inline constexpr std::string_view kDeleteCharacterAttributeAllocationSql =
    "DELETE FROM chara_custom_attributes WHERE character_id = ? AND class_id = ?";

inline constexpr std::string_view kSavePlayerClassJobSql =
    "UPDATE chara INNER JOIN chara_parametersave "
    "ON chara.id = chara_parametersave.character_id SET "
    "chara_parametersave.main_skill = ?, chara.current_job = ? "
    "WHERE chara.id = ?";

inline constexpr std::string_view kSaveRestedExperienceSql =
    "UPDATE chara SET rest_bonus = ?, rest_bonus_checkpoint = ? WHERE id = ?";

// Life state follows the pools: zero HP stores the dead actor state, and a
// living save clears a stale dead or revival-pending state while keeping any
// other state.
// Binds: hp, mp, dead flag, stored dead state, dead state, alternate dead state,
// revival-pending state, passive state, character id.
inline constexpr std::string_view kSavePlayerPoolsSql =
    "UPDATE chara_parametersave INNER JOIN chara "
    "ON chara.id = chara_parametersave.character_id SET "
    "chara_parametersave.hp = ?, chara_parametersave.mp = ?, "
    "chara.actor_state = IF(? <> 0, ?, IF(chara.actor_state IN (?, ?, ?), ?, chara.actor_state)) "
    "WHERE chara.id = ?";

inline constexpr std::string_view kEquipCharacterHotbarSql =
    "INSERT INTO chara_hotbar "
    "(character_id, class_id, hotbar_slot, command_id, recast_time) "
    "VALUES (?, ?, ?, ?, ?) "
    "ON DUPLICATE KEY UPDATE "
    "command_id = ?, recast_time = ?";

inline constexpr std::string_view kUnequipCharacterHotbarSql =
    "DELETE FROM chara_hotbar "
    "WHERE character_id = ? AND class_id = ? AND hotbar_slot = ?";

// Clears the saved recast of every class's hotbar in one statement.
inline constexpr std::string_view kClearCharacterHotbarRecastsSql =
    "UPDATE chara_hotbar SET recast_time = 0 "
    "WHERE character_id = ? AND recast_time <> 0";

// Repeated attunement is intentionally a silent no-op.
inline constexpr std::string_view kSaveCharacterAetheryteSql =
    "INSERT IGNORE INTO chara_aetherytes (character_id, aetheryte_id) VALUES (?, ?)";

// Re-granting a command a character already holds is a silent no-op.
inline constexpr std::string_view kSaveCharacterCommandSql =
    "INSERT IGNORE INTO chara_commands (character_id, command_id) VALUES (?, ?)";

inline constexpr std::string_view kSaveHomePointSql =
    "UPDATE chara SET homepoint = ? WHERE id = ?";

inline constexpr std::string_view kSaveGmBadgeSql =
    "UPDATE chara SET gm_badge = ? WHERE id = ?";

inline constexpr std::string_view kSaveGearVisibilitySql =
    "UPDATE chara SET head_hidden = ?, main_hand_hidden = ? WHERE id = ?";

inline constexpr std::string_view kSaveActionQueueSql =
    "UPDATE chara SET action_queue_enabled = ? WHERE id = ?";

inline constexpr std::string_view kSaveHomePointInnSql =
    "UPDATE chara SET homepoint_inn = ? WHERE id = ?";

inline constexpr std::string_view kSaveGrandCompanySql =
    "UPDATE chara SET gc_current = ?, gc_limsa_rank = ?, "
    "gc_gridania_rank = ?, gc_uldah_rank = ? WHERE id = ?";

inline constexpr std::array<std::string_view, 3> kSaveGuardedGrandCompanyRankSql = {
    "UPDATE chara SET gc_current = ?, gc_limsa_rank = ? WHERE id = ? AND gc_current = ? AND gc_limsa_rank = ?",
    "UPDATE chara SET gc_current = ?, gc_gridania_rank = ? WHERE id = ? AND gc_current = ? AND gc_gridania_rank = ?",
    "UPDATE chara SET gc_current = ?, gc_uldah_rank = ? WHERE id = ? AND gc_current = ? AND gc_uldah_rank = ?"
};

// Caller owns the character transaction; this writes no live state.
[[nodiscard]] CharacterSaveResult WriteGrandCompanyRankInCurrentTransaction(
    std::uint32_t characterId,
    std::uint32_t expectedAllegiance,
    std::uint32_t company,
    std::uint32_t expectedRank,
    std::uint32_t rank);

[[nodiscard]] CharacterSaveResult SetCharacterGrandCompany(
    CharacterCore& character,
    std::uint32_t  company,
    std::uint32_t  rank);
[[nodiscard]] CharacterSaveResult InductCharacterGrandCompanyRecruit(CharacterCore& character, std::uint32_t company, bool& changed);
// Issues only the rank UPDATE, so it joins a caller-owned transaction.
[[nodiscard]] CharacterSaveResult InductGrandCompanyRecruitInCurrentTransaction(CharacterCore& character, std::uint32_t company, bool& changed);

[[nodiscard]] CharacterSaveResult SaveClassExperience(
    std::uint32_t                   characterId,
    const CharacterClassExperience& experience);
[[nodiscard]] CharacterSaveResult SaveClassLevels(
    std::uint32_t               characterId,
    const CharacterClassLevels& levels);
[[nodiscard]] CharacterSaveResult SaveRestedExperience(
    std::uint32_t characterId,
    std::uint32_t restBonus,
    std::uint32_t checkpoint);

[[nodiscard]] CharacterSaveResult SavePlayerPools(
    std::uint32_t characterId,
    std::uint16_t hp,
    std::uint16_t mp,
    bool          returnRevivePending);

struct CharacterExperienceProgress
{
    std::uint32_t            characterId = 0;
    CharacterClassExperience experience;
    CharacterClassLevels     levels;
    bool                     levelsChanged = false;
    std::uint32_t            restBonus     = 0;
    std::uint32_t            checkpoint    = 0;
    // A company manual row whose remaining bonus this award spent.
    std::optional<CharacterStatusEffect> manualStatus;
};

// One saved hotbar row operation. A zero command id removes the row; nonzero
// command ids replace or insert it. Callers submit the complete set of row
// changes so moves and swaps save atomically.
struct CharacterHotbarChange
{
    ClassId       classId    = kNoClassId;
    std::uint16_t hotbarSlot = 0;
    std::uint32_t commandId  = 0;
    std::uint32_t recastTime = 0;
};

[[nodiscard]] CharacterSaveResult SaveExperienceProgressBatch(
    std::span<const CharacterExperienceProgress> progress);
// Persists experience rows without starting or committing a transaction. Use
// only when the caller owns an active transaction for a combined write.
[[nodiscard]] CharacterSaveResult SaveExperienceProgressInCurrentTransaction(
    std::span<const CharacterExperienceProgress> progress);
[[nodiscard]] CharacterSaveResult SaveCharacterAttributeAllocation(
    std::uint32_t                       characterId,
    ClassId                             classId,
    const CharacterAttributeAllocation& allocation);
[[nodiscard]] CharacterSaveResult SavePlayerClassJob(
    std::uint32_t                          characterId,
    ClassId                                classId,
    ClassId                                jobId,
    std::span<const CharacterHotbarChange> hotbarChanges     = {},
    const CharacterClassLevels*            initializedLevels = nullptr);
[[nodiscard]] CharacterSaveResult EquipCommand(
    std::uint32_t characterId,
    ClassId       classId,
    std::uint16_t hotbarSlot,
    std::uint32_t commandId,
    std::uint32_t recastTime);
[[nodiscard]] CharacterSaveResult UnequipCommand(
    std::uint32_t characterId,
    ClassId       classId,
    std::uint16_t hotbarSlot);
[[nodiscard]] CharacterSaveResult ClearCharacterHotbarRecasts(std::uint32_t characterId);
[[nodiscard]] CharacterSaveResult SaveCharacterHotbarBatch(
    std::uint32_t                          characterId,
    std::span<const CharacterHotbarChange> operations);
[[nodiscard]] CharacterSaveResult SaveAetheryteUnlock(
    std::uint32_t characterId,
    std::uint32_t aetheryteId);
[[nodiscard]] CharacterSaveResult SaveAcquiredCommand(
    std::uint32_t characterId,
    std::uint32_t commandId);
[[nodiscard]] CharacterSaveResult SaveHomePoint(
    std::uint32_t characterId,
    std::uint32_t aetheryteId);
[[nodiscard]] CharacterSaveResult SaveHomePointInn(
    std::uint32_t characterId,
    std::uint8_t  innId);
[[nodiscard]] CharacterSaveResult SaveGmBadge(
    std::uint32_t characterId,
    bool          enabled);
[[nodiscard]] CharacterSaveResult SaveGearVisibility(
    std::uint32_t characterId,
    bool          headHidden,
    bool          mainHandHidden);
[[nodiscard]] CharacterSaveResult SaveActionQueueEnabled(
    std::uint32_t characterId,
    bool          enabled);

} // namespace bahamut::map
