#pragma once

#include "armoire.h"
#include "item_persistence.h"

#include <cstdint>
#include <string_view>

namespace bahamut::map
{

inline constexpr std::string_view kSelectArmoireStateSql =
    "SELECT item_id FROM chara_armoire WHERE character_id = ? ORDER BY item_id FOR UPDATE";
inline constexpr std::string_view kInsertArmoireItemSql =
    "INSERT INTO chara_armoire (character_id, item_id) VALUES (?, ?)";
inline constexpr std::string_view kDeleteArmoireItemSql =
    "DELETE FROM chara_armoire WHERE character_id = ? AND item_id = ?";

struct ArmoireSettlementResult
{
    ArmoireReason       reason     = ArmoireReason::RepositoryFailed;
    InventorySaveResult resultCode = InventorySaveResult::NotSaved;
};

// Return the loaded set only when the fenced read itself commits successfully.
[[nodiscard]] CharacterSaveResult LoadArmoireStateFenced(std::uint32_t characterId, ArmoireState& state);

// Saves the plan in one transaction after re-reading the stored set, the catalog row, the
// inventory rows and the equipment lock. Unknown means a lost save reply: the caller
// holds the inventory and the rows decide, so nothing is written again.
[[nodiscard]] ArmoireSettlementResult SaveArmoireOperation(
    const CharacterCore& before, const ArmoireState& storedBefore, std::uint32_t catalogId, const ArmoireCatalogItem& catalog, const ArmoirePlan& plan);

} // namespace bahamut::map
