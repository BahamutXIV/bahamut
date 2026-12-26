#pragma once

#include "inventory/item_persistence.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

// Reach of a shared drop from its corpse or coffer [CALIBRATION].
inline constexpr double kPartyLootAdmissionRange = 40.0;

enum class NormalLootStatus
{
    Unissued,
    Saving,
    Unknown,
    Saved,
    Conflict,
    Terminal
};
enum class NormalLootResultCode
{
    Saved,
    NotSaved,
    Unknown,
    Conflict,
    Held
};

// Retained handles share terminal status even after the Runtime index and
// saved marker clear. No API recreates a missing transaction.
struct NormalLootSharedStatus
{
    NormalLootStatus status            = NormalLootStatus::Unissued;
    bool             mayHaveIssued     = false;
    bool             saved             = false;
    bool             cleanupInProgress = false;
};

struct NormalLootTransaction
{
    std::shared_ptr<NormalLootSharedStatus> sharedStatus = std::make_shared<NormalLootSharedStatus>();
    std::uint32_t                           characterId  = 0;
    std::string                             markerName;
    CharacterCore                           before;
    // Captured under the first character fence before any issue. Core may
    // contain effective default modifiers; this retains actual row presence.
    std::vector<InventoryRawBeforeItem> rawBefore;
    bool                                rawBeforePrepared = false;
    std::vector<ItemChange>             changes;
    std::vector<std::uint64_t>          allocatedItemIds;
    std::uint64_t                       reservedItemIdFloor = 0;
};

// Freezes a planned grant onto the transaction: its before state, changes, id floor and
// the instance ids the plan allocates.
inline void FreezeNormalLootPlan(
    NormalLootTransaction&  transaction,
    CharacterCore           before,
    std::vector<ItemChange> changes,
    std::uint64_t           reservedItemIdFloor)
{
    transaction.before              = std::move(before);
    transaction.changes             = std::move(changes);
    transaction.reservedItemIdFloor = reservedItemIdFloor;
    for (const auto& change : transaction.changes)
    {
        if (change.kind == ItemChangeKind::AddItem)
        {
            transaction.allocatedItemIds.push_back(change.item.serverItemId);
        }
    }
}

struct NormalLootRepositoryResult
{
    NormalLootResultCode         resultCode = NormalLootResultCode::Held;
    CharacterRepositoryError     error      = CharacterRepositoryError::None;
    std::optional<CharacterCore> character;

    [[nodiscard]] bool Succeeded() const noexcept
    {
        return resultCode == NormalLootResultCode::Saved && error == CharacterRepositoryError::None && character.has_value();
    }
};

inline constexpr std::string_view kDeleteNormalLootReceiptSql =
    "DELETE FROM chara_vars WHERE character_id = ? AND BINARY name = BINARY ?";

[[nodiscard]] NormalLootRepositoryResult SaveNormalLootInventory(NormalLootTransaction& transaction);
[[nodiscard]] NormalLootRepositoryResult ReadNormalLootOutcomeFenced(NormalLootTransaction& transaction);
// The owning Runtime marks shared status Terminal before quiescent cleanup.
[[nodiscard]] bool CleanupNormalLootReceipt(NormalLootTransaction& transaction);

} // namespace bahamut::map
