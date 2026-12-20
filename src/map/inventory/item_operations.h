#pragma once

#include "actor/character_persistence.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

enum class InventoryOperationError
{
    None,
    MissingItemPackage,
    UnknownPackage,
    InvalidOperation,
    InvalidQuality,
    InvalidRepairTarget,
    StaleRepairTarget,
    InsufficientResource,
    Full,
    AlreadyHasUnique,
    PacketBuildFailed
};

enum class InventoryOperationKind
{
    AddItem,
    RemoveItem,
    RemoveItemAtSlot,
    UpdateItemDurability,
    UpdateItemWear
};

struct InventoryOperation
{
    InventoryOperationKind kind               = InventoryOperationKind::AddItem;
    std::uint16_t          packageId          = 0;
    std::uint32_t          itemId             = 0;
    std::uint32_t          quantity           = 0;
    std::uint16_t          quality            = 0;
    std::uint16_t          slot               = 0;
    std::uint64_t          serverItemId       = 0;
    std::uint32_t          expectedDurability = 0;
    std::uint32_t          targetDurability   = 0;
    // Wear targets for UpdateItemWear: durability only decreases and
    // spiritbind only increases toward kSpiritbondMax.
    std::uint16_t expectedSpiritbond = 0;
    std::uint16_t targetSpiritbond   = 0;
    // Catalog metadata supplied by production Lua actions when known.
    // Zero maxStack preserves the unbounded-stack default.
    std::uint32_t                         maxStack    = 0;
    bool                                  isRare      = false;
    bool                                  isExclusive = false;
    std::optional<CharacterItemModifiers> modifiers;
    // A trade of a complete stack may move the persisted item instance
    // instead of allocating a new server item id.
    std::optional<CharacterInventoryItem> exactItem;
    // Attempt-owned outputs need an isolated identity for exact later removal.
    bool isolateInstance = false;
};

struct InventoryPackageUpdate
{
    std::uint16_t              packageId = 0;
    std::vector<std::uint16_t> removedSlots;
};

struct InventoryOperationResult
{
    InventoryOperationError             error = InventoryOperationError::None;
    std::vector<InventoryPackageUpdate> packageUpdates;
    std::vector<ItemChange>             stateChanges;
    std::vector<protocol::SubPacket>    clientSends;

    [[nodiscard]] bool Succeeded() const;
    [[nodiscard]] bool Changed() const;
};

// RemoveItem here is permissive: a short balance leaves the package unchanged
// and still succeeds. Callers that must take a payment check it first or use a
// required-removal transaction below.
[[nodiscard]] InventoryOperationResult ApplyInventoryOperations(
    CharacterCore&                      character,
    std::uint32_t                       actorId,
    std::span<const InventoryOperation> operations);

// One shop purchase: a required quality-1 currency debit, then the item add,
// so package capacity is counted after the debit. A short balance refuses the
// purchase with InsufficientResource and leaves character unchanged.
[[nodiscard]] InventoryOperationResult ApplyShopPurchaseTransaction(
    CharacterCore&            character,
    std::uint32_t             actorId,
    const InventoryOperation& item,
    std::uint32_t             currencyItemId,
    std::uint32_t             price);

// Grand Company chocobo issuance key items and the whistle they grant.
inline constexpr std::uint32_t kStormChocoboIssuanceItemId   = 2001004U;
inline constexpr std::uint32_t kSerpentChocoboIssuanceItemId = 2001005U;
inline constexpr std::uint32_t kFlameChocoboIssuanceItemId   = 2001006U;
inline constexpr std::uint32_t kChocoboWhistleItemId         = 2001007U;

[[nodiscard]] constexpr bool IsChocoboIssuanceItemId(std::uint32_t itemId) noexcept
{
    return itemId == kStormChocoboIssuanceItemId || itemId == kSerpentChocoboIssuanceItemId ||
           itemId == kFlameChocoboIssuanceItemId;
}

// One chocobo issuance: a required removal of exactly one issuance key item,
// then the whistle add (a no-op when the whistle is already held). A missing
// issuance refuses with InsufficientResource and leaves character unchanged.
// whistle carries the catalog metadata of the add and must target the
// whistle in the key item package.
[[nodiscard]] InventoryOperationResult ApplyChocoboIssuanceTransaction(
    CharacterCore&            character,
    std::uint32_t             actorId,
    std::uint32_t             issuanceItemId,
    const InventoryOperation& whistle);

// Applies the deliberately narrow crafting batch contract. Unlike the
// general inventory mutator, every requested removal must be satisfiable.
// A supplied craft may add its output without a debit: the native local
// reservation owner already authorized its inputs.
[[nodiscard]] InventoryOperationResult ApplyCraftInventoryOperations(
    CharacterCore&                      character,
    std::uint32_t                       actorId,
    std::span<const InventoryOperation> operations,
    bool                                supplied = false);

// Rebind the cached normal-inventory projections of active equipment by
// serverItemId after a package operation.  The vector slot is transient and
// must be refreshed whenever normal inventory compacts.
void RefreshEquipmentItemReferences(CharacterCore& character);

// An attach saves only ownership. This is the modifier-row write that goes with
// an attached item whose spiritbond was reset.
[[nodiscard]] ItemChange MakeAttachedBondReset(const ItemChange& attach);

// Plan-building primitives for owners that assemble their own item changes.
[[nodiscard]] std::uint64_t           NextRuntimeServerItemId(const CharacterCore& character);
[[nodiscard]] InventoryPackageUpdate& GetPackageUpdate(
    InventoryOperationResult& result,
    std::uint16_t             packageId);
void AddStateChange(
    InventoryOperationResult&     result,
    ItemChangeKind                kind,
    std::uint16_t                 packageId,
    std::uint16_t                 slot,
    const CharacterInventoryItem& item,
    std::optional<std::uint32_t>  expectedQuantity   = std::nullopt,
    std::optional<std::uint32_t>  expectedDurability = std::nullopt);
[[nodiscard]] bool AppendPackageUpdatePackets(
    InventoryOperationResult& result,
    CharacterCore&            character,
    std::uint32_t             actorId);

} // namespace bahamut::map
