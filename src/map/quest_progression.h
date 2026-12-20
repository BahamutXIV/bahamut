#pragma once

#include "actor/character_state.h"
#include "inventory/item_persistence.h"
#include "parameter_data.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

// An item the quest takes back in the settling transaction. Only
// normal-quality (quality 1) stacks in the named package satisfy it.
struct QuestConsumedItem
{
    std::uint32_t itemId    = 0;
    std::uint32_t quantity  = 0;
    std::uint16_t packageId = 0;
};

inline constexpr std::size_t kQuestConsumedItemLimit = 4;

struct QuestRewardItem
{
    std::uint32_t itemId    = 0;
    std::uint32_t quantity  = 0;
    std::uint16_t packageId = 0;
    std::uint32_t maxStack  = 0;
    bool          unique    = false;
};

struct QuestRewardPackage
{
    std::uint32_t                  exp         = 0;
    std::uint32_t                  gil         = 0;
    std::uint32_t                  sealCompany = 0;
    std::uint32_t                  sealAmount  = 0;
    std::vector<QuestConsumedItem> consume;
    // Pending and saved together with consume and quest completion.
    std::vector<QuestRewardItem> items;
};

// A completing outcome for one active scenario quest.
struct QuestOutcomeRequest
{
    std::uint32_t      questId = 0;
    std::string        milestone;
    std::int32_t       progFrom = 0;
    QuestRewardPackage rewards;
    bool               allowCompletedExchange = false;
};

enum class QuestOutcomeRefusal
{
    None,
    QuestNotActive,
    ProgressChanged,
    InvalidMilestone,
    UnsupportedReward,
    SealCap,
    InventoryFull,
    ExperienceUnavailable,
    MissingConsumedItem,
    DuplicateRewardItem
};

struct QuestRewardGrant
{
    std::uint32_t itemId = 0;
    std::uint32_t amount = 0;
};

struct PendingQuestOutcome
{
    std::uint32_t characterId = 0;
    std::uint32_t questId     = 0;
    std::int32_t  progFrom    = 0;
    std::string   progVarName;
    std::string   markerVarName;
    std::string   varPrefix;
    // An active quest whose milestone was already saved by the per-call path
    // completes without paying again.
    bool                                   milestoneAlreadySaved = false;
    CharacterCore                          character;
    std::vector<ItemChange>                itemChanges;
    std::vector<protocol::SubPacket>       itemClientSends;
    std::vector<QuestRewardGrant>          currencyGrants;
    std::optional<PendingPlayerExperience> experience;
    bool                                   alreadyCompleted = false;
};

// Zero means the item has no stack limit.
using QuestRewardStackLimit = std::function<std::uint32_t(std::uint32_t itemId)>;

// Works on a copy of character; nothing saved or live changes.
[[nodiscard]] QuestOutcomeRefusal PrepareQuestOutcome(
    const CharacterCore&         character,
    const QuestOutcomeRequest&   request,
    const LevelGrowth*           growth,
    const QuestRewardStackLimit& stackLimit,
    std::uint32_t                nowUtc,
    PendingQuestOutcome&         pending);

// One transaction: progress and marker checks against the locked rows, item
// and EXP writes, completed row in, active row out, then quest vars cleared.
[[nodiscard]] CharacterTransactionResult SaveQuestOutcome(
    const PendingQuestOutcome& pending,
    std::uint32_t              nowUtc);

// One transaction: active row in, quest vars cleared and, when given, the
// recruit induction. copy receives the induction only on a success.
[[nodiscard]] CharacterTransactionResult SaveQuestAcceptance(
    CharacterCore&                copy,
    const CharacterScenarioQuest& quest,
    std::optional<std::uint32_t>  recruitCompany);

} // namespace bahamut::map
