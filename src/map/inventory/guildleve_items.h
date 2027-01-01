#pragma once

#include "guildleve_journal.h"
#include "item_persistence.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] CharacterSaveResult SaveLocalGuildleveTerminal(std::uint32_t                              characterId,
                                                             const LocalGuildleveTerminalReceipt&       expected,
                                                             std::span<const MapLuaLocalGuildleveEntry> definitions,
                                                             std::span<const ItemChange>                changes,
                                                             InventorySaveResult&                       resultCode,
                                                             bool&                                      replayed);

// The stored Completed quote, inventory/EXP grant and both claim bits share
// the character fence and transaction. A stale attempt never grants a reward.
inline constexpr std::string_view kClaimGuildleveRegionalSql =
    "UPDATE chara_quest_guildleve_regional SET reward_claimed = 1 "
    "WHERE character_id = ? AND slot = ? AND guildleve_id = ? AND attempt_count = ? "
    "AND attempt_state = 2 AND reward_claimed = 0 AND reward_gil = ? AND reward_exp = ?";
inline constexpr std::string_view kClaimGuildleveHistorySql =
    "UPDATE chara_quest_guildleve_history SET claimed = 1 "
    "WHERE character_id = ? AND guildleve_id = ? AND attempt_count = ? "
    "AND outcome = 2 AND claimed = 0 AND reward_gil = ? AND reward_exp = ?";

// `itemGrants` are the offer items the claim adds after the gil, built as the runtime adds them.
// Faction credits the claim pays with the claim bit: only for the leve's first claimed completion,
// capped by the ledger. A zero faction or amount pays nothing.
struct GuildleveFactionAward
{
    std::uint8_t  faction = 0;
    std::uint16_t credits = 0;
};

[[nodiscard]] CharacterSaveResult SaveItemChangesWithGuildleveReward(
    const CharacterCore&                before,
    const CharacterRegionalGuildleve&   quote,
    std::span<const ItemChange>         changes,
    const CharacterExperienceProgress&  experience,
    InventorySaveResult&                resultCode,
    const GuildleveFactionAward&        award      = {},
    std::span<const InventoryOperation> itemGrants = {});

// Saves a completed attempt and, with before and experience, its class EXP in the same transaction.
// stale means the rows no longer match before. replayed means the attempt was already completed,
// and journal then holds the saved row.
[[nodiscard]] CharacterTransactionResult SaveRegionalGuildleveCompletion(
    std::uint32_t                      characterId,
    CharacterRegionalGuildleve&        journal,
    const CharacterCore*               before,
    const CharacterExperienceProgress* experience,
    bool&                              stale,
    bool&                              replayed);

// Saves the gather record, then unless the rows already hold it, the items and EXP.
[[nodiscard]] CharacterTransactionResult SaveGuildleveGatherAward(
    std::uint32_t                      characterId,
    std::span<const ItemChange>        changes,
    const CharacterExperienceProgress& experience,
    GuildleveGatherActionUpdate&       update);

struct GuildleveGatherResolveResult
{
    CharacterSaveResult          save;
    std::optional<CharacterCore> character;
    bool                         found                = false;
    std::uint32_t                finalProgressTimeUtc = 0;
};

[[nodiscard]] GuildleveGatherResolveResult ResolveGuildleveGatherAction(
    std::uint32_t characterId, const GuildleveGatherActionUpdate& captured);

struct GuildleveRosterItemRequest
{
    CharacterRegionalGuildleve journal;
    std::uint32_t              battleNpcId = 0;
    std::uint8_t               aimSlot     = 0;
    std::uint32_t              deadlineUtc = 0;
    InventoryOperation         output;
};

struct GuildleveRosterClearRequest
{
    CharacterRegionalGuildleve journal;
    std::uint32_t              battleNpcId             = 0;
    std::uint32_t              requiredItemBattleNpcId = 0;
    std::uint32_t              requiredItemId          = 0;
    std::uint8_t               aimSlot                 = 0;
    std::uint32_t              deadlineUtc             = 0;
    std::uint32_t              observedTimeUtc         = 0;
};

inline constexpr std::string_view kAdvanceGuildleveMixedClearSql =
    "UPDATE chara_quest_guildleve_regional SET aim_num_now1=? "
    "WHERE character_id=? AND slot=? AND guildleve_id=? AND attempt_count=? AND attempt_state=1 "
    "AND aim_num_now1=? AND aim_num_now2=0 AND aim_num_now3=0 AND aim_num_now4=0 "
    "AND ?>=? AND ?<=?";

struct GuildleveItemRepositoryResult
{
    InventorySaveResult              resultCode = InventorySaveResult::NotSaved;
    CharacterRepositoryError         error      = CharacterRepositoryError::None;
    std::optional<CharacterCore>     character;
    std::vector<protocol::SubPacket> clientSends;
    std::uint32_t                    savedProgressTimeUtc = 0;

    [[nodiscard]] bool Succeeded() const
    {
        return resultCode == InventorySaveResult::Saved && error == CharacterRepositoryError::None && character.has_value();
    }
};

[[nodiscard]] GuildleveItemRepositoryResult AcquireGuildleveRosterItem(
    std::uint32_t characterId, const GuildleveRosterItemRequest& request);
[[nodiscard]] GuildleveItemRepositoryResult AdvanceGuildleveRosterClear(
    std::uint32_t characterId, const GuildleveRosterClearRequest& request);

struct GuildleveCollectionStageRequest
{
    CharacterRegionalGuildleve      journal;
    std::vector<std::uint8_t>       stageAimSlots;
    std::vector<InventoryOperation> stageOutputs;
    std::optional<std::uint16_t>    stageIndex;
    std::uint32_t                   deadlineUtc = 0;
};

struct GuildleveCollectionStageResult
{
    GuildleveItemRepositoryResult items;
    GuildleveInteractionProgress  progress;
};

[[nodiscard]] GuildleveCollectionStageResult AcquireGuildleveCollectionStage(
    std::uint32_t characterId, const GuildleveCollectionStageRequest& request);
// Appends exact normal outputs only; unbound rows never select a catalog copy.
[[nodiscard]] CharacterSaveResult BuildGuildleveAttemptItemRemovals(
    const CharacterCore& character, std::uint16_t guildleveId, std::uint16_t attemptCount, std::vector<InventoryOperation>& removals);
[[nodiscard]] GuildleveItemRepositoryResult CleanupGuildleveAttemptItems(
    std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount);

} // namespace bahamut::map
