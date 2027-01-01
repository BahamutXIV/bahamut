#pragma once

#include "lua/map_lua_guildleve_data.h"
#include "lua/map_lua_recipe.h"

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "class_id.h"
#include "faction_credits.h"
#include "protocol/sub_packet.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kFindCharacterRegionalGuildleveForUpdateSql =
    "SELECT id, slot, guildleve_id, abandoned, completed, attempt_state, attempt_count, difficulty, start_time, completion_time, aim_num1, aim_num2, aim_num3, aim_num4, aim_num_now1, aim_num_now2, aim_num_now3, aim_num_now4, reward_claimed, reward_gil, reward_exp, history_bonus, clear_seconds, exp_paid "
    "FROM chara_quest_guildleve_regional "
    "WHERE character_id = ? AND slot = ? AND guildleve_id = ? FOR UPDATE";

inline constexpr std::string_view kSaveCharacterRegionalGuildleveSql =
    "UPDATE chara_quest_guildleve_regional "
    "SET abandoned = ?, completed = ?, attempt_state = ?, difficulty = ?, "
    "start_time = ?, completion_time = ?, aim_num1 = ?, aim_num2 = ?, aim_num3 = ?, aim_num4 = ?, "
    "aim_num_now1 = ?, aim_num_now2 = ?, aim_num_now3 = ?, aim_num_now4 = ?, reward_gil = ?, reward_exp = ?, exp_paid = ? "
    "WHERE id = ? AND character_id = ? AND attempt_count = ?";

inline constexpr std::string_view kSaveRegionalGuildleveClearSecondsSql =
    "UPDATE chara_quest_guildleve_regional SET clear_seconds = ? WHERE id = ? AND character_id = ? AND attempt_count = ?";

[[nodiscard]] std::optional<CharacterRegionalGuildleve> DecodeRegionalGuildleve(
    const db::ResultSet& row);

// One successful owned DOL step. Live actor/area provenance stays map-owned.
struct GuildleveGatherAction
{
    std::uint64_t dolSessionId     = 0;
    std::uint64_t stepSequence     = 0;
    std::uint32_t sourceActorId    = 0;
    std::uint32_t gatheringPointId = 0;
    std::uint8_t  aimSlot          = 0;
    bool          itemAcquisition  = false;
    std::uint32_t itemId           = 0;
    std::uint32_t quantity         = 0;
    std::uint16_t quality          = 0;
    std::uint64_t itemInstanceId   = 0;
    std::uint32_t acquiredAt       = 0;
    bool          consumed         = false;
};

inline constexpr std::string_view kReadGuildleveGatherActionsSql =
    "SELECT dol_session_id,step_sequence,source_actor_id,gathering_point_id,aim_slot,action_mode,item_id,quantity,quality,item_instance_id,UNIX_TIMESTAMP(acquired_at) AS acquired_at_utc,consumed_at "
    "FROM chara_quest_guildleve_gather_action WHERE character_id=? AND guildleve_id=? AND attempt_count=? ORDER BY dol_session_id,step_sequence FOR UPDATE";
inline constexpr std::string_view kInsertGuildleveGatherActionSql =
    "INSERT INTO chara_quest_guildleve_gather_action(character_id,guildleve_id,attempt_count,dol_session_id,step_sequence,source_actor_id,gathering_point_id,aim_slot,action_mode,item_id,quantity,quality,item_instance_id,acquired_at) "
    "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,NULLIF(?,0),FROM_UNIXTIME(?))";
[[nodiscard]] CharacterSaveResult ReadGuildleveGatherActionsInCurrentTransaction(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount, std::vector<GuildleveGatherAction>& actions);

struct GuildleveGatherActionUpdate
{
    CharacterRegionalGuildleve journal;
    GuildleveGatherAction      action;
    std::uint32_t              deadlineUtc = 0;
    // Consumed by the inventory owner to avoid repeating inventory/EXP on replay.
    bool replayed = false;
};

[[nodiscard]] CharacterSaveResult RecordGuildleveGatherActionInCurrentTransaction(
    std::uint32_t characterId, GuildleveGatherActionUpdate& update);

// Ordered receipts retain stage identity, save time and exact item output.
// Actor, placement, area and registration provenance stay with the live owner.
inline constexpr std::string_view kReadGuildleveEvidenceSql =
    "SELECT stage_index,UNIX_TIMESTAMP(acquired_at) AS acquired_at_utc,item_id,item_instance_id,quantity,consumed_at FROM chara_quest_guildleve_evidence "
    "WHERE character_id=? AND guildleve_id=? AND attempt_count=? ORDER BY stage_index FOR UPDATE";
inline constexpr std::string_view kInsertGuildleveEvidenceSql =
    "INSERT INTO chara_quest_guildleve_evidence(character_id,guildleve_id,attempt_count,stage_index,acquired_at,item_id,item_instance_id,quantity) "
    "SELECT ?,?,?,?,FROM_UNIXTIME(?),?,NULLIF(?,0),?";
inline constexpr std::string_view kDeleteGuildleveEvidenceSql =
    "DELETE FROM chara_quest_guildleve_evidence WHERE character_id=? AND guildleve_id=? AND attempt_count=? AND item_id=0";
inline constexpr std::string_view kSaveGuildleveEvidenceAimSql =
    "UPDATE chara_quest_guildleve_regional SET aim_num_now1=?,aim_num_now2=?,aim_num_now3=?,aim_num_now4=? "
    "WHERE character_id=? AND slot=? AND guildleve_id=? AND attempt_count=? AND attempt_state=1 AND reward_claimed=0";

struct GuildleveInteractionProgress
{
    CharacterSaveResult        save;
    CharacterRegionalGuildleve journal;
    std::uint16_t              stageCount     = 0;
    std::uint32_t              lastRecordedAt = 0;
};

struct GuildleveInteractionOutput
{
    std::uint32_t itemId   = 0;
    std::uint32_t quantity = 0;
};

struct GuildleveInteractionItemReceipt
{
    std::uint32_t itemId         = 0;
    std::uint64_t itemInstanceId = 0;
    std::uint32_t quantity       = 0;
    bool          consumed       = false;
};

// The inventory owner calls this under its character fence and transaction.
[[nodiscard]] GuildleveInteractionProgress ChangeGuildleveInteractionProgressInCurrentTransaction(
    std::uint32_t characterId, const CharacterRegionalGuildleve& quote, std::span<const std::uint8_t> stageAimSlots, std::optional<std::uint16_t> stageIndex, std::uint32_t deadlineUtc, std::span<const GuildleveInteractionOutput> stageOutputs = {}, std::uint64_t itemInstanceId = 0);
[[nodiscard]] CharacterSaveResult ReadGuildleveInteractionItemsInCurrentTransaction(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount, std::vector<GuildleveInteractionItemReceipt>& receipts);

[[nodiscard]] GuildleveInteractionProgress RecordGuildleveInteractionStage(
    std::uint32_t characterId, const CharacterRegionalGuildleve& quote, std::span<const std::uint8_t> stageAimSlots, std::uint16_t stageIndex, std::uint32_t deadlineUtc);
[[nodiscard]] GuildleveInteractionProgress ReadGuildleveInteractionProgress(
    std::uint32_t characterId, const CharacterRegionalGuildleve& quote, std::span<const std::uint8_t> stageAimSlots, std::uint32_t deadlineUtc);

[[nodiscard]] CharacterSaveResult SaveRegionalGuildleve(
    std::uint32_t                     characterId,
    const CharacterRegionalGuildleve& guildleve);

// SaveRegionalGuildleve for a caller that owns the transaction.
[[nodiscard]] CharacterSaveResult SaveRegionalGuildleveInCurrentTransaction(
    std::uint32_t                     characterId,
    const CharacterRegionalGuildleve& guildleve);
inline constexpr std::string_view kRecordGuildleveRosterItemSql =
    "INSERT INTO chara_quest_guildleve_item_acquisition "
    "(character_id,guildleve_id,attempt_count,battle_npc_id,aim_slot,item_id,item_instance_id,quantity) "
    "SELECT ?,?,?,?,?,?,?,? WHERE UNIX_TIMESTAMP()>=? AND UNIX_TIMESTAMP()<=?";

struct GuildleveAttemptItemReceipt
{
    std::uint32_t battleNpcId    = 0;
    std::uint8_t  aimSlot        = 0;
    std::uint32_t itemId         = 0;
    std::uint64_t itemInstanceId = 0;
    std::uint32_t quantity       = 0;
    std::uint32_t acquiredAt     = 0;
    bool          consumed       = false;
};

// These helpers share the inventory owner's character fence and transaction.
// Rows without an exact instance/quantity are kept as recorded evidence.
[[nodiscard]] CharacterSaveResult ReadGuildleveAttemptItemsInCurrentTransaction(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount, std::vector<GuildleveAttemptItemReceipt>& receipts);
[[nodiscard]] CharacterSaveResult RecordGuildleveRosterItemInCurrentTransaction(
    std::uint32_t characterId, const CharacterRegionalGuildleve& journal, const GuildleveAttemptItemReceipt& receipt, std::uint32_t deadlineUtc);
[[nodiscard]] CharacterSaveResult ConsumeGuildleveAttemptItemsInCurrentTransaction(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount);

struct GuildlevePublisherVisit
{
    CharacterSaveResult saveResult;
    std::uint16_t       allowance       = 0;
    std::int64_t        nextBoundaryUtc = 0;
};

struct GuildlevePublisherQuote
{
    std::uint32_t gil = 0;
    std::uint32_t exp = 0;
};

struct GuildlevePublisherDefinition
{
    std::uint16_t                          guildleveId = 0;
    std::uint16_t                          level       = 0;
    std::uint8_t                           faction     = 0;
    std::array<std::uint8_t, 4>            aims{};
    std::optional<GuildlevePublisherQuote> freshQuote;
    // Set for a faction placement: credits a fresh accept takes and the first claim pays.
    bool          factionLeve  = false;
    std::uint16_t creditCost   = 0;
    std::uint16_t creditReward = 0;
    // Catalog fields the history bonus compares.
    std::uint32_t borderId  = 0;
    std::uint32_t objective = 0;
    std::uint32_t location  = 0;
};

struct GuildlevePublisherOffer
{
    std::uint16_t guildleveId         = 0;
    std::uint64_t generation          = 0;
    std::uint8_t  attemptState        = 0;
    bool          previouslyCompleted = false;
    // The gil an acceptance of this offer would freeze, read from the same quote rule as the accept.
    std::uint32_t gil = 0;
    // Credits a fresh acceptance would take, or 0 for retries and regional offers.
    std::uint16_t creditCost = 0;
};

struct GuildlevePublisherPackSnapshot
{
    std::uint16_t                          packId = 0;
    std::array<GuildlevePublisherOffer, 8> offers{};
};

struct GuildlevePublisherSnapshot
{
    GuildlevePublisherVisit                     visit;
    std::vector<GuildlevePublisherPackSnapshot> packs;
    // Read only when a faction leve is loaded, and zero otherwise.
    FactionCredits credits{};
};

enum class GuildlevePublisherRefusal : std::uint8_t
{
    None,
    NoAllowance,
    JournalFull,
    NoCredits
};

struct GuildlevePublisherAcceptance
{
    CharacterSaveResult saveResult;
    bool                applied   = false;
    bool                charged   = false;
    std::uint16_t       allowance = 0;
    // Faction credits a fresh acceptance took, in the same transaction.
    std::uint16_t              creditsSpent = 0;
    CharacterRegionalGuildleve journal;
    // Set only when a well-formed offer is declined for a player-facing reason.
    GuildlevePublisherRefusal refusal = GuildlevePublisherRefusal::None;
};

// Journal slots a return or break removed, whose terminal receipts stay in the history table.
struct GuildlevePublisherEvaluation
{
    CharacterSaveResult        saveResult;
    std::vector<std::uint16_t> clearedSlots;
};

inline constexpr std::string_view kReadPublisherCycleSql =
    "SELECT last_boundary_utc, last_generation FROM chara_guildleve_offer_cycle WHERE character_id = ? AND publisher_id = ? AND category = 0 FOR UPDATE";
inline constexpr std::string_view kReadPublisherOffersSql =
    "SELECT pack_id, slot, guildleve_id, generation FROM chara_guildleve_offer WHERE character_id = ? AND publisher_id = ? AND category = 0 ORDER BY pack_id, slot FOR UPDATE";
inline constexpr std::string_view kReadPublisherRegionalSql =
    "SELECT slot, guildleve_id, attempt_state, attempt_count, reward_gil, reward_exp, difficulty, completion_time, reward_claimed FROM chara_quest_guildleve_regional WHERE character_id = ? FOR UPDATE";
inline constexpr std::string_view kReadPublisherHistorySql =
    "SELECT DISTINCT guildleve_id FROM chara_quest_guildleve_history WHERE character_id = ? AND outcome = 2";
inline constexpr std::string_view kSavePublisherOfferSql =
    "INSERT INTO chara_guildleve_offer (character_id, publisher_id, category, pack_id, slot, guildleve_id, generation) VALUES (?, ?, 0, ?, ?, ?, ?) ON DUPLICATE KEY UPDATE guildleve_id = ?, generation = ?";
inline constexpr std::string_view kDeletePublisherOfferSql =
    "DELETE FROM chara_guildleve_offer WHERE character_id = ? AND publisher_id = ? AND category = 0 AND pack_id = ? AND slot = ?";
inline constexpr std::string_view kInsertPublisherRegionalSql =
    "INSERT INTO chara_quest_guildleve_regional (character_id, slot, guildleve_id, aim_num1, aim_num2, aim_num3, aim_num4, reward_gil, reward_exp, attempt_count) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
inline constexpr std::string_view kRetryPublisherRegionalSql =
    "UPDATE chara_quest_guildleve_regional SET abandoned = 0, completed = 0, attempt_state = 0, attempt_count = ?, difficulty = 0, start_time = 0, completion_time = 0, aim_num1 = ?, aim_num2 = ?, aim_num3 = ?, aim_num4 = ?, aim_num_now1 = 0, aim_num_now2 = 0, aim_num_now3 = 0, aim_num_now4 = 0, reward_claimed = 0, reward_gil = ?, reward_exp = ?, history_bonus = 0, clear_seconds = 0, exp_paid = 0 WHERE character_id = ? AND guildleve_id = ?";
inline constexpr std::string_view kSavePublisherHistoryBonusSql =
    "UPDATE chara_quest_guildleve_regional SET history_bonus = ? WHERE character_id = ? AND slot = ? AND guildleve_id = ? AND attempt_count = ?";

[[nodiscard]] GuildlevePublisherSnapshot OpenGuildlevePublisher(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint16_t playerLevel, std::span<const GuildlevePublisherDefinition> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds);

// originalPosition is the client's returned argument position, not its compacted button number.
[[nodiscard]] GuildlevePublisherAcceptance AcceptGuildlevePublisherOffer(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint16_t packId, std::uint8_t originalPosition, std::uint16_t guildleveId, std::uint64_t generation, bool retry, std::span<const GuildlevePublisherDefinition> definitions);

// The GM accept: the publisher's acceptance without its event owner, pack and offer row. It
// charges and refuses exactly as the player path does.
[[nodiscard]] GuildlevePublisherAcceptance AcceptGuildleveWithoutOffer(
    std::uint32_t characterId, std::uint16_t guildleveId, std::span<const GuildlevePublisherDefinition> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds);

// The balance after accrual, without saving the accrual.
[[nodiscard]] std::optional<std::uint16_t> ReadGuildleveAllowance(std::uint32_t characterId, std::int64_t nowUtc, std::int32_t offsetSeconds);

// The journal Retry of a Failed regional entry holding expectedAttempts. It charges and keeps
// the receipt, quote and refusals exactly as the publisher Retry does, with no offer row.
// An Accepted row one attempt past expectedAttempts returns uncharged, so a retry whose
// reply was lost heals.
[[nodiscard]] GuildlevePublisherAcceptance RetryRegionalGuildleve(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t expectedAttempts, std::span<const GuildlevePublisherDefinition> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds);

// Gives one allowance back, up to the cap; returns the new balance.
[[nodiscard]] std::optional<std::uint16_t> RestoreGuildleveAllowance(std::uint32_t characterId);

// An evaluation of 6 to 8 history entries, the Failed and claimed Completed plates,
// trades them for one bonus leve.
inline constexpr std::size_t kGuildleveHistoryBonusMinEntries = 6;
inline constexpr std::size_t kGuildleveHistoryBonusMaxEntries = 8;

struct GuildleveHistoryBonus
{
    std::uint16_t guildleveId  = 0;
    std::uint8_t  bonusPercent = 0;
};

// The bonus leve a history earns among the candidates, and its reward bonus. Nullopt outside
// 6 to 8 entries or without an eligible candidate. Held leves are the plates the evaluation keeps.
// `offerLevel` caps a candidate's level and `highestLevel` is the player's highest class level.
[[nodiscard]] std::optional<GuildleveHistoryBonus> SelectGuildleveHistoryBonus(
    std::span<const std::uint16_t>                historyIds,
    std::span<const std::uint16_t>                heldIds,
    std::span<const std::uint16_t>                candidateIds,
    std::span<const GuildlevePublisherDefinition> definitions,
    std::uint16_t                                 offerLevel,
    std::uint16_t                                 highestLevel);

struct GuildleveHistoryBonusAcceptance
{
    GuildlevePublisherAcceptance accepted;
    std::vector<std::uint16_t>   clearedSlots;
};

// Clears the history and accepts its bonus leve in one transaction, spending one allowance.
// Nothing changes unless the saved history still selects `guildleveId`.
[[nodiscard]] GuildleveHistoryBonusAcceptance AcceptGuildleveHistoryBonus(
    std::uint32_t                                 characterId,
    std::uint16_t                                 guildleveId,
    std::span<const std::uint16_t>                candidateIds,
    std::span<const GuildlevePublisherDefinition> definitions,
    std::uint16_t                                 offerLevel,
    std::uint16_t                                 highestLevel,
    std::int64_t                                  nowUtc,
    std::int32_t                                  offsetSeconds);

// Removes one Failed entry, keeping its terminal receipt. clearedSlots stays empty when the
// leve is not held as Failed.
// A journal Break also removes an unstarted entry and a Completed one whose reward is claimed.
[[nodiscard]] GuildlevePublisherEvaluation ReturnRegionalGuildleve(std::uint32_t characterId, std::uint16_t guildleveId, bool journalBreak = false);

inline constexpr std::string_view kDeletePublisherRegionalSql =
    "DELETE FROM chara_quest_guildleve_regional WHERE character_id = ? AND slot = ? AND guildleve_id = ?";

// One existing synthesis token owns one durably spent local attempt.
struct LocalGuildleveCraftReceipt
{
    enum class Outcome : std::uint8_t
    {
        Reserved  = 0,
        Succeeded = 1,
        Closed    = 2
    };
    std::uint32_t                guildleveId = 0;
    std::uint8_t                 variant     = 0;
    std::uint64_t                generation  = 0;
    std::uint32_t                sequence    = 0;
    std::uint32_t                recipeId    = 0;
    std::string                  token;
    Outcome                      outcome = Outcome::Reserved;
    std::optional<std::uint32_t> outputQuantity;
    std::optional<double>        finalQuality;
};

inline constexpr std::uint32_t kLocalGuildleveExtraRewardChancePercent = 50;

struct LocalGuildleveCraftSnapshot
{
    bool                                    applied = false;
    bool                                    unknown = false;
    CharacterLocalGuildleve                 journal;
    std::vector<LocalGuildleveCraftReceipt> receipts;
    std::uint32_t                           commissionId    = 0;
    std::uint64_t                           firstGeneration = 0;
    bool                                    appraisalReady  = true;
    bool                                    rewardFrozen    = false;
    std::uint32_t                           appraisalRating = 0;
    // The current attempt's latest recorded craft, not the running total.
    std::uint32_t       appraisalIncrement = 0;
    std::uint32_t       rewardItemId       = 0;
    std::uint32_t       rewardQuantity     = 0;
    std::optional<bool> extraRewardSelected;
    std::uint64_t       plannedRewardQuantity = 0;
};

struct LocalGuildleveCraftResultUpdate
{
    CharacterLocalGuildleve    journal;
    LocalGuildleveCraftReceipt receipt;
    std::uint32_t              outputQuantity      = 0;
    double                     finalQuality        = 0.0;
    std::uint32_t              objectiveQuantity   = 0;
    std::uint32_t              rewardItemId        = 0;
    std::uint32_t              rewardQuantity      = 0;
    double                     appraisalMultiplier = 1.0;
    // The native inventory caller supplies the roll; Lua cannot select it.
    std::function<std::uint32_t()> extraRewardDraw;
};

inline constexpr std::string_view kReadLocalGuildleveCommissionSql =
    "SELECT id FROM chara_quest_guildleve_local WHERE character_id=? AND slot=? AND quest_id=? AND variant=? AND attempt_generation=? FOR UPDATE";
inline constexpr std::string_view kReadLocalGuildleveAppraisalsSql =
    "SELECT guildleve_id,variant,attempt_generation,craft_sequence,appraisal_increment,reward_item_id,reward_quantity,extra_reward_selected FROM chara_quest_guildleve_local_appraisals WHERE character_id=? AND commission_id=? ORDER BY attempt_generation,craft_sequence FOR UPDATE";
inline constexpr std::string_view kInsertLocalGuildleveAppraisalSql =
    "INSERT INTO chara_quest_guildleve_local_appraisals (character_id,commission_id,guildleve_id,variant,attempt_generation,craft_sequence,appraisal_increment,reward_item_id,reward_quantity,extra_reward_selected) VALUES (?,?,?,?,?,?,?,?,?,NULLIF(?,2))";
inline constexpr std::string_view kSetLocalGuildleveCraftStateSql =
    "UPDATE chara_quest_guildleve_local SET attempt_state=? WHERE character_id=? AND slot=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=1 AND attempts_remaining=? AND abandoned=? AND completed=?";
inline constexpr std::string_view kReadLocalGuildleveCraftsSql =
    "SELECT guildleve_id,variant,attempt_generation,craft_sequence,recipe_id,token,outcome,output_quantity,final_quality FROM chara_quest_guildleve_local_crafts WHERE character_id=? ORDER BY guildleve_id,attempt_generation,craft_sequence FOR UPDATE";
inline constexpr std::string_view kInsertLocalGuildleveCraftSql =
    "INSERT INTO chara_quest_guildleve_local_crafts (character_id,guildleve_id,variant,attempt_generation,craft_sequence,recipe_id,token,outcome,output_quantity,final_quality) VALUES (?,?,?,?,?,?,?,0,NULL,NULL)";
inline constexpr std::string_view kSpendLocalGuildleveCraftSql =
    "UPDATE chara_quest_guildleve_local SET attempt_state=1,attempts_remaining=attempts_remaining-1 WHERE character_id=? AND slot=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=? AND attempts_remaining=?";
inline constexpr std::string_view kFinishLocalGuildleveCraftSql =
    "UPDATE chara_quest_guildleve_local_crafts SET outcome=1,output_quantity=?,final_quality=? WHERE character_id=? AND guildleve_id=? AND variant=? AND attempt_generation=? AND craft_sequence=? AND recipe_id=? AND BINARY token=BINARY ? AND outcome=0";
inline constexpr std::string_view kCloseLocalGuildleveCraftSql =
    "UPDATE chara_quest_guildleve_local_crafts SET outcome=2 WHERE character_id=? AND guildleve_id=? AND variant=? AND attempt_generation=? AND craft_sequence=? AND recipe_id=? AND BINARY token=BINARY ? AND outcome=0";
inline constexpr std::string_view kCloseOldLocalGuildleveCraftsSql =
    "UPDATE chara_quest_guildleve_local_crafts SET outcome=2 WHERE character_id=? AND guildleve_id=? AND variant=? AND attempt_generation=? AND outcome=0";

[[nodiscard]] LocalGuildleveCraftSnapshot ReadLocalGuildleveCraftSnapshot(
    std::uint32_t characterId, std::uint32_t guildleveId, std::span<const MapLuaLocalGuildleveEntry> definitions);
[[nodiscard]] LocalGuildleveCraftSnapshot ReserveLocalGuildleveCraft(
    std::uint32_t characterId, std::uint32_t guildleveId, std::uint8_t variant, std::uint64_t generation, const MapLuaRecipeEntry& recipe, std::string_view token, std::span<const MapLuaLocalGuildleveEntry> definitions);
[[nodiscard]] LocalGuildleveCraftSnapshot CloseLocalGuildleveCraft(
    std::uint32_t characterId, const LocalGuildleveCraftReceipt& receipt);
[[nodiscard]] bool CloseLocalGuildleveCraftsForAdmission(std::uint32_t characterId);
// Called only by the fenced inventory/EXP transaction, before any output write.
[[nodiscard]] CharacterSaveResult SaveLocalGuildleveCraftResultInCurrentTransaction(
    std::uint32_t characterId, const LocalGuildleveCraftResultUpdate& result);

struct LocalGuildleveTerminalReceipt
{
    enum class Outcome : std::uint8_t
    {
        Delivered,
        Abandoned
    };
    std::uint32_t           commissionId = 0;
    CharacterLocalGuildleve journal;
    std::uint64_t           firstGeneration = 0;
    Outcome                 outcome         = Outcome::Abandoned;
    std::uint32_t           rewardItemId    = 0;
    std::uint64_t           rewardQuantity  = 0;
};

inline constexpr std::string_view kReadLocalGuildleveTerminalsSql =
    "SELECT commission_id,slot,quest_id,abandoned,completed,variant,first_attempt_generation,attempt_generation,attempt_state,attempts_remaining,terminal_outcome,reward_item_id,reward_quantity FROM chara_quest_guildleve_local_terminals WHERE character_id=? ORDER BY quest_id,first_attempt_generation FOR UPDATE";
inline constexpr std::string_view kArchiveLocalGuildleveTerminalSql =
    "INSERT INTO chara_quest_guildleve_local_terminals (commission_id,character_id,slot,quest_id,quest_data,abandoned,completed,variant,first_attempt_generation,attempt_generation,attempt_state,attempts_remaining,terminal_outcome,reward_item_id,reward_quantity) SELECT id,character_id,slot,quest_id,quest_data,abandoned,completed,variant,?,attempt_generation,attempt_state,attempts_remaining,?,?,? FROM chara_quest_guildleve_local WHERE id=? AND character_id=? AND slot=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=? AND attempts_remaining=? AND abandoned=? AND completed=?";
inline constexpr std::string_view kDeleteLocalGuildleveTerminalSql =
    "DELETE FROM chara_quest_guildleve_local WHERE id=? AND character_id=? AND slot=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=? AND attempts_remaining=? AND abandoned=? AND completed=?";

[[nodiscard]] bool ReadLocalGuildleveTerminalReceipt(
    std::uint32_t characterId, std::uint32_t commissionId, std::span<const MapLuaLocalGuildleveEntry> definitions, std::optional<LocalGuildleveTerminalReceipt>& receipt);
[[nodiscard]] CharacterSaveResult SaveLocalGuildleveTerminalInCurrentTransaction(
    std::uint32_t characterId, const LocalGuildleveTerminalReceipt& expected, std::span<const MapLuaLocalGuildleveEntry> definitions, bool& replayed);

struct LocalGuildlevePublisherOffer
{
    std::uint32_t guildleveId = 0;
    std::uint8_t  variant     = 0;
    std::uint64_t generation  = 0;
    bool          accepted    = false;
};

struct LocalGuildlevePublisherPack
{
    std::uint16_t                               packId  = 0;
    ClassId                                     classId = kNoClassId;
    std::uint32_t                               rank    = 0;
    std::array<LocalGuildlevePublisherOffer, 4> offers{};
};

struct LocalGuildlevePublisherSnapshot
{
    bool                                     enabled = false;
    GuildlevePublisherVisit                  visit;
    std::vector<LocalGuildlevePublisherPack> packs;
};

inline constexpr std::string_view kReadLocalPublisherCycleSql =
    "SELECT last_boundary_utc, last_generation FROM chara_guildleve_offer_cycle WHERE character_id = ? AND publisher_id = ? AND category = 2 FOR UPDATE";
inline constexpr std::string_view kReadLocalPublisherOffersSql =
    "SELECT pack_id, slot, guildleve_id, generation FROM chara_guildleve_offer WHERE character_id = ? AND publisher_id = ? AND category = 2 ORDER BY pack_id, slot FOR UPDATE";
inline constexpr std::string_view kReadLocalPublisherJournalSql =
    "SELECT slot, quest_id, abandoned, completed FROM chara_quest_guildleve_local WHERE character_id = ? FOR UPDATE";
inline constexpr std::string_view kSaveLocalPublisherOfferSql =
    "INSERT INTO chara_guildleve_offer (character_id, publisher_id, category, pack_id, slot, guildleve_id, generation) VALUES (?, ?, 2, ?, ?, ?, ?) ON DUPLICATE KEY UPDATE guildleve_id = ?, generation = ?";
inline constexpr std::string_view kDeleteLocalPublisherOfferSql =
    "DELETE FROM chara_guildleve_offer WHERE character_id = ? AND publisher_id = ? AND category = 2 AND pack_id = ? AND slot = ?";

// Definitions are exact typed catalog records admitted by the native caller.
// An empty disabled registry performs no SQL. Acceptance and attempt writes are separate.
[[nodiscard]] LocalGuildlevePublisherSnapshot OpenLocalGuildlevePublisher(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint32_t selectedClass, std::uint16_t playerLevel, std::span<const MapLuaLocalGuildleveEntry> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds);

struct LocalGuildlevePublisherAcceptance
{
    CharacterSaveResult     saveResult;
    bool                    applied     = false;
    bool                    charged     = false;
    bool                    noAllowance = false;
    std::uint16_t           allowance   = 0;
    CharacterLocalGuildleve journal;
};

inline constexpr std::string_view kReadLocalGuildleveAttemptsSql =
    "SELECT slot,quest_id,abandoned,completed,variant,attempt_generation,attempt_state,attempts_remaining FROM chara_quest_guildleve_local WHERE character_id=? ORDER BY slot FOR UPDATE";
inline constexpr std::string_view kReadLocalGuildleveCraftGenerationsSql =
    "SELECT attempt_generation FROM chara_quest_guildleve_local_crafts WHERE character_id=? AND guildleve_id=? ORDER BY attempt_generation FOR UPDATE";
inline constexpr std::string_view kInsertLocalGuildleveAttemptSql =
    "INSERT INTO chara_quest_guildleve_local(character_id,slot,quest_id,abandoned,completed,variant,attempt_generation,attempt_state,attempts_remaining) VALUES (?,?,?,0,0,?,?,0,?)";
inline constexpr std::string_view kRetryLocalGuildleveAttemptSql =
    "UPDATE chara_quest_guildleve_local SET abandoned=0,completed=0,attempt_generation=?,attempt_state=0,attempts_remaining=? WHERE character_id=? AND slot=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=3";

[[nodiscard]] std::optional<CharacterLocalGuildleve> DecodeLocalGuildleve(const db::ResultSet& row);
[[nodiscard]] LocalGuildlevePublisherAcceptance      AcceptLocalGuildlevePublisherOffer(
    std::uint32_t characterId, std::uint32_t publisherId, std::uint16_t packId, std::uint8_t originalPosition, std::uint32_t guildleveId, std::uint64_t offerGeneration, std::uint64_t expectedAttemptGeneration, bool retry, std::span<const MapLuaLocalGuildleveEntry> definitions);
// Paid reset of the Failed attempt the client holds (same variant and generation). An Accepted
// next generation is a committed retry whose reply was lost and returns uncharged.
[[nodiscard]] LocalGuildlevePublisherAcceptance RetryLocalGuildleveAttempt(
    std::uint32_t characterId, std::uint32_t guildleveId, std::uint8_t variant, std::uint64_t expectedGeneration, std::span<const MapLuaLocalGuildleveEntry> definitions, std::int64_t nowUtc, std::int32_t offsetSeconds);
[[nodiscard]] std::optional<protocol::SubPacket> BuildLocalGuildleveUpdatePacket(
    std::uint32_t actorId, const CharacterLocalGuildleve& guildleve);
// Projects a row in any state, so a Failed row reaches the client's work array.
[[nodiscard]] std::optional<protocol::SubPacket> BuildLocalGuildleveStatePacket(
    std::uint32_t actorId, const CharacterLocalGuildleve& guildleve);
[[nodiscard]] std::optional<protocol::SubPacket> BuildLocalGuildleveClearPacket(std::uint32_t actorId, std::uint16_t slot);

inline constexpr std::string_view kReadPublisherTerminalSql =
    "SELECT difficulty, outcome, reward_gil, reward_exp, claimed FROM chara_quest_guildleve_history WHERE character_id = ? AND guildleve_id = ? AND attempt_count = ? FOR UPDATE";
// A fresh acceptance continues after the newest retained receipt so it cannot collide with one.
inline constexpr std::string_view kReadPublisherLastAttemptSql =
    "SELECT MAX(attempt_count) AS last_attempt FROM chara_quest_guildleve_history WHERE character_id = ? AND guildleve_id = ? FOR UPDATE";
inline constexpr std::string_view kSavePublisherTerminalSql =
    "INSERT INTO chara_quest_guildleve_history (character_id, guildleve_id, time_completed, attempt_count, difficulty, outcome, reward_gil, reward_exp, claimed) "
    "VALUES (?, ?, CASE WHEN ? > 0 AND FROM_UNIXTIME(?) IS NOT NULL THEN FROM_UNIXTIME(?) ELSE CURRENT_TIMESTAMP END, ?, ?, ?, ?, ?, ?)";
[[nodiscard]] std::optional<protocol::SubPacket> BuildRegionalGuildleveUpdatePacket(
    std::uint32_t actorId, const CharacterRegionalGuildleve& guildleve);
[[nodiscard]] std::optional<protocol::SubPacket> BuildRegionalGuildleveClearPacket(
    std::uint32_t actorId, std::uint16_t slot);

} // namespace bahamut::map
