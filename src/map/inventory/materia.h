#pragma once

#include "item_persistence.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

inline constexpr std::uint32_t kMateriaAssimilatorItemId = 2001001U;
// Stock input lacks an after-event replay discriminator, so the route relies
// on the server-side single-settlement guard: each accepted event occurrence
// settles at most once and a repeated input within it is refused.
inline constexpr bool kMateriaConversionRouteReady = true;

enum class MateriaConversionStatus
{
    Unissued,
    Saving,
    Unknown,
    Saved,
    Conflict,
    Terminal
};

struct MateriaConversionTransaction
{
    MateriaConversionStatus             status             = MateriaConversionStatus::Unissued;
    std::uint32_t                       characterId        = 0;
    std::uint64_t                       sourceServerItemId = 0;
    std::uint32_t                       resultItemId       = 0;
    std::uint8_t                        resultQuality      = 0;
    CharacterCore                       before;
    std::vector<InventoryRawBeforeItem> rawBefore;
    bool                                rawBeforePrepared = false;
    std::vector<ItemChange>             changes;
    std::vector<std::uint64_t>          allocatedItemIds;
    std::uint64_t                       reservedItemIdFloor = 0;
};

struct MateriaConversionRepositoryResult
{
    InventorySaveResult          resultCode = InventorySaveResult::Unknown;
    CharacterRepositoryError     error      = CharacterRepositoryError::None;
    std::optional<CharacterCore> character;

    [[nodiscard]] bool Succeeded() const noexcept
    {
        return resultCode == InventorySaveResult::Saved &&
               error == CharacterRepositoryError::None && character.has_value();
    }
};

[[nodiscard]] MateriaConversionRepositoryResult SaveMateriaConversionInventory(MateriaConversionTransaction& materiaTransaction);
[[nodiscard]] MateriaConversionRepositoryResult ReadMateriaConversionOutcomeFenced(MateriaConversionTransaction& materiaTransaction);

// Writes the materia into an empty first slot and debits the changed stacks in
// one transaction. The modifiers seed a row for equipment that has none.
[[nodiscard]] CharacterTransactionResult SaveMateriaMeldInventory(
    std::uint32_t                 characterId,
    std::uint64_t                 equipmentServerItemId,
    const CharacterItemModifiers& melded,
    std::span<const ItemChange>   changes);

} // namespace bahamut::map
