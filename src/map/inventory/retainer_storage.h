#pragma once

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "item_persistence.h"
#include "protocol/sub_packet.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// A retainer owns Normal, crystals-and-gil and Bazaar packages in
// retainer_inventory. The package ids and slot semantics match the character's.
inline constexpr std::array<std::uint16_t, 3> kRetainerLoadedItemPackages = {
    kCharacterItemPackageNormal,
    kCharacterItemPackageCurrencyCrystals,
    kCharacterItemPackageBazaar
};

// nullopt for a package a retainer does not own. Defined with the character
// capacities in item_package.cpp.
[[nodiscard]] std::optional<std::uint16_t> GetRetainerItemPackageCapacity(std::uint16_t packageId);

inline constexpr std::string_view kLockRetainerRowSql = "SELECT id FROM retainers WHERE id = ? FOR UPDATE";

inline constexpr std::string_view kSelectRetainerRowSql = "SELECT id FROM retainers WHERE id = ?";

inline constexpr std::string_view kGetRetainerItemPackageSql =
    "SELECT retainer_inventory.item_instance_id, retainer_inventory.slot, item_instances.item_id, "
    "item_instance_modifiers.item_instance_id AS modifierId, quantity, quality, "
    "dealing_value, dealing_mode, dealing_attached1, dealing_attached2, dealing_attached3, "
    "dealing_tag, bazaar_mode, item_instance_modifiers.durability, main_quality, sub_quality1, sub_quality2, sub_quality3, "
    "param1, param2, param3, spiritbind, materia1, materia2, materia3, materia4, materia5, "
    "item.durability AS catalog_durability "
    "FROM retainer_inventory "
    "INNER JOIN item_instances ON retainer_inventory.item_instance_id = item_instances.id "
    "LEFT JOIN item ON item_instances.item_id = item.item_id "
    "LEFT JOIN item_instance_modifiers ON item_instances.id = item_instance_modifiers.item_instance_id "
    "LEFT JOIN item_instance_dealing ON item_instances.id = item_instance_dealing.item_instance_id "
    "WHERE retainer_id = ? AND item_package = ? ORDER BY slot ASC";

inline constexpr std::string_view kInsertRetainerInventoryItemSql =
    "INSERT INTO retainer_inventory "
    "(retainer_id, item_package, item_instance_id, slot) "
    "VALUES (?, ?, ?, ?)";

// A removal pins the stack's quantity, item, quality and package and refuses a
// stack with a dealing row, so a changed instance rolls the write back.
inline constexpr std::string_view kDeleteRetainerInventoryItemSql =
    "DELETE inventory FROM retainer_inventory AS inventory "
    "INNER JOIN item_instances AS item ON item.id = inventory.item_instance_id "
    "WHERE inventory.retainer_id = ? AND inventory.item_instance_id = ? "
    "AND item.quantity = ? AND item.item_id = ? AND item.quality = ? "
    "AND inventory.item_package = ? "
    "AND NOT EXISTS (SELECT 1 FROM item_instance_dealing AS dealing "
    "WHERE dealing.item_instance_id = item.id)";

inline constexpr std::string_view kUpdateRetainerItemQuantitySql =
    "UPDATE item_instances AS item "
    "INNER JOIN retainer_inventory AS inventory ON inventory.item_instance_id = item.id "
    "SET item.quantity = ? "
    "WHERE item.id = ? AND item.quantity = ? AND item.item_id = ? AND item.quality = ? "
    "AND inventory.retainer_id = ? AND inventory.item_package = ? "
    "AND NOT EXISTS (SELECT 1 FROM item_instance_dealing AS dealing "
    "WHERE dealing.item_instance_id = item.id)";

inline constexpr std::string_view kUpdateRetainerInventorySlotSql =
    "UPDATE retainer_inventory "
    "SET slot = ? "
    "WHERE retainer_id = ? AND item_package = ? AND item_instance_id = ?";

// A source instance that merged away or was replaced by a new one has no owner
// row left after the detach. These delete its leftover rows only when neither
// owner table links it, so a rolled-back or concurrent change cannot drop a
// held instance.

// Locks the moved item's row in the active loadout, if any. The active loadout is
// the stored main class plus class 0, as kGetCharacterEquipmentSql loads it. An
// actively equipped item cannot be entrusted, and the plan's equipment view may
// predate an equip. References in other classes' loadouts do not block: the
// whole-stack removal unlinks them in the same transaction, as a discard does.
inline constexpr std::string_view kLockEquippedItemSql =
    "SELECT e.item_instance_id FROM chara_inventory_equipment AS e "
    "WHERE e.character_id = ? AND e.item_instance_id = ? "
    "AND (e.class_id = 0 OR e.class_id = (SELECT p.main_skill FROM chara_parametersave AS p "
    "WHERE p.character_id = e.character_id)) FOR UPDATE";

inline constexpr std::string_view kDeleteOrphanedItemModifiersSql =
    "DELETE FROM item_instance_modifiers "
    "WHERE item_instance_id = ? "
    "AND NOT EXISTS (SELECT 1 FROM chara_inventory AS owner WHERE owner.item_instance_id = ?) "
    "AND NOT EXISTS (SELECT 1 FROM retainer_inventory AS owner WHERE owner.item_instance_id = ?)";

inline constexpr std::string_view kDeleteOrphanedItemInstanceSql =
    "DELETE FROM item_instances "
    "WHERE id = ? AND quantity = ? AND item_id = ? AND quality = ? "
    "AND NOT EXISTS (SELECT 1 FROM chara_inventory AS owner WHERE owner.item_instance_id = ?) "
    "AND NOT EXISTS (SELECT 1 FROM retainer_inventory AS owner WHERE owner.item_instance_id = ?) "
    "AND NOT EXISTS (SELECT 1 FROM item_instance_dealing AS dealing WHERE dealing.item_instance_id = ?)";

// One package of one owner as stored, with the raw modifier and dealing rows
// and the catalog durability the loader falls back on when an item has no
// modifier row. The catalog comes from a subquery, so FOR UPDATE locks only the
// owner's rows. The transfer compares it to the plan's before and after images.
inline constexpr std::string_view kGetCharacterPackageImageSql =
    "SELECT inventory.slot, instance.id AS server_id, instance.item_id, instance.quantity, instance.quality, "
    "modifiers.item_instance_id AS modifierId, modifiers.durability, modifiers.main_quality, "
    "modifiers.sub_quality1, modifiers.sub_quality2, modifiers.sub_quality3, "
    "modifiers.param1, modifiers.param2, modifiers.param3, modifiers.spiritbind, "
    "modifiers.materia1, modifiers.materia2, modifiers.materia3, modifiers.materia4, modifiers.materia5, "
    "dealing.dealing_value, dealing.dealing_mode, dealing.dealing_attached1, dealing.dealing_attached2, "
    "dealing.dealing_attached3, dealing.dealing_tag, dealing.bazaar_mode, "
    "(SELECT catalog.durability FROM item AS catalog WHERE catalog.item_id = instance.item_id) AS catalog_durability "
    "FROM chara_inventory AS inventory "
    "INNER JOIN item_instances AS instance ON instance.id = inventory.item_instance_id "
    "LEFT JOIN item_instance_modifiers AS modifiers ON modifiers.item_instance_id = instance.id "
    "LEFT JOIN item_instance_dealing AS dealing ON dealing.item_instance_id = instance.id "
    "WHERE inventory.character_id = ? AND inventory.item_package = ? "
    "ORDER BY inventory.slot FOR UPDATE";

inline constexpr std::string_view kGetRetainerPackageImageSql =
    "SELECT inventory.slot, instance.id AS server_id, instance.item_id, instance.quantity, instance.quality, "
    "modifiers.item_instance_id AS modifierId, modifiers.durability, modifiers.main_quality, "
    "modifiers.sub_quality1, modifiers.sub_quality2, modifiers.sub_quality3, "
    "modifiers.param1, modifiers.param2, modifiers.param3, modifiers.spiritbind, "
    "modifiers.materia1, modifiers.materia2, modifiers.materia3, modifiers.materia4, modifiers.materia5, "
    "dealing.dealing_value, dealing.dealing_mode, dealing.dealing_attached1, dealing.dealing_attached2, "
    "dealing.dealing_attached3, dealing.dealing_tag, dealing.bazaar_mode, "
    "(SELECT catalog.durability FROM item AS catalog WHERE catalog.item_id = instance.item_id) AS catalog_durability "
    "FROM retainer_inventory AS inventory "
    "INNER JOIN item_instances AS instance ON instance.id = inventory.item_instance_id "
    "LEFT JOIN item_instance_modifiers AS modifiers ON modifiers.item_instance_id = instance.id "
    "LEFT JOIN item_instance_dealing AS dealing ON dealing.item_instance_id = instance.id "
    "WHERE inventory.retainer_id = ? AND inventory.item_package = ? "
    "ORDER BY inventory.slot FOR UPDATE";

// Package contents in slot order. The vector index is the stored slot.
struct RetainerStorage
{
    std::uint32_t                     retainerId = 0;
    std::vector<CharacterItemPackage> itemPackages;
};

[[nodiscard]] CharacterItemPackage*       FindRetainerItemPackage(RetainerStorage& storage, std::uint16_t packageId);
[[nodiscard]] const CharacterItemPackage* FindRetainerItemPackage(const RetainerStorage& storage, std::uint16_t packageId);

struct RetainerStorageLoadResult
{
    CharacterRepositoryError       error = CharacterRepositoryError::None;
    db::DbStatus                   dbStatus;
    std::optional<RetainerStorage> storage;

    [[nodiscard]] bool Succeeded() const
    {
        return error == CharacterRepositoryError::None && dbStatus.Succeeded() && storage.has_value();
    }
};

// Reads every retainer package. NotFound when no retainers row has the id;
// InvalidRow for a slot gap, a package over capacity or a malformed row.
[[nodiscard]] RetainerStorageLoadResult LoadRetainerStorage(std::uint32_t retainerId);

// Persists one retainer's pending item changes in one transaction under the
// retainer row lock. Supported kinds: AddItem, AttachItem, RemoveItem,
// UpdateItemQuantity and UpdateItemSlot; the attaches run after the rest.
[[nodiscard]] CharacterSaveResult SaveRetainerItemChanges(
    std::uint32_t               retainerId,
    std::span<const ItemChange> changes,
    InventorySaveResult*        resultCode = nullptr);

enum class RetainerTransferDirection
{
    Entrust,
    Retrieve,
    Discard
};

enum class RetainerTransferError
{
    None,
    InvalidRequest,
    PackageNotTransferable,
    MissingPackage,
    StaleSource,
    InsufficientQuantity,
    Full,
    StackLimit,
    AlreadyHasUnique,
    Exclusive,
    Equipped,
    Listed,
    ModifiedPartial,
    StaleState,
    RepositoryFailed
};

// Catalog facts for the moved item. maxStack 0 means unbounded. An Exclusive
// item is refused on entrust and still comes back on retrieve.
struct RetainerTransferCatalog
{
    std::uint32_t itemId      = 0;
    std::uint32_t maxStack    = 0;
    bool          isRare      = false;
    bool          isExclusive = false;
};

// Moves quantity of the item at slot of a source package to the same package
// of the other owner. Only the Normal and crystals-and-gil packages move. The
// serverItemId must be the instance now in the slot, so a compacted slot
// cannot move a different item. Gil is the catalog 1000001 row of package 99.
// Discard has no destination: it deletes a whole Normal stack of the retainer
// and leaves the player's package as it was.
struct RetainerTransferRequest
{
    RetainerTransferDirection direction    = RetainerTransferDirection::Entrust;
    std::uint16_t             packageId    = kCharacterItemPackageNormal;
    std::uint16_t             slot         = 0;
    std::uint64_t             serverItemId = 0;
    std::uint32_t             quantity     = 0;
    RetainerTransferCatalog   catalog;
};

// A transfer transaction. error and result are separate: error names the
// refusal or failure, and only result says whether rows changed. A lost
// save reply leaves Unknown; keep the transaction and save it again to reconcile.
struct RetainerTransferTransaction
{
    RetainerTransferRequest request;
    std::uint32_t           characterId = 0;
    std::uint32_t           retainerId  = 0;
    // True once planning accepted the request, whatever a later save reports.
    bool planned = false;

    RetainerTransferError error      = RetainerTransferError::None;
    InventorySaveResult   resultCode = InventorySaveResult::NotSaved;
    CharacterSaveResult   save;

    // The transferred package on each side, before and after.
    CharacterItemPackage playerBefore;
    CharacterItemPackage playerAfter;
    CharacterItemPackage retainerBefore;
    CharacterItemPackage retainerAfter;

    std::uint64_t playerNextItemIdFloor = 0;

    std::vector<ItemChange> playerChanges;
    std::vector<ItemChange> retainerChanges;

    // Source instances left without an owner row by a merge or a split. The
    // save deletes them after every detach, inside the same transaction.
    std::vector<CharacterInventoryItem> removedItems;

    [[nodiscard]] bool Saved() const
    {
        return planned && error == RetainerTransferError::None && resultCode == InventorySaveResult::Saved;
    }
};

// Plans the transfer on copies of the two packages. Writes nothing and leaves
// player and retainer unchanged; error names a refusal.
[[nodiscard]] RetainerTransferTransaction PlanRetainerTransfer(
    const CharacterCore&           player,
    const RetainerStorage&         retainer,
    const RetainerTransferRequest& request);

// Writes both owners' changes in one transaction: the character row lock, the
// retainer row lock, a check that both stored packages still match the plan's
// before image, all detaches and quantity changes, then all attaches and new
// instances, then the instances the move removed. A saved transaction in Unknown is only read: the stored rows decide
// between Saved and NotSaved, and nothing is written again.
[[nodiscard]] CharacterSaveResult SaveRetainerTransfer(RetainerTransferTransaction& transaction);

// Takes the transaction's after image into both owners. Does nothing unless the
// transaction is Saved.
void ApplyRetainerTransfer(
    CharacterCore&                     player,
    RetainerStorage&                   retainer,
    const RetainerTransferTransaction& transaction);

// The client packets for a saved transfer, in send order: the player's own
// package update in an inventory bracket (with the equipment links a compacted
// Normal package moves), then the retainer's package view for the open widget.
// A discard sends only the retainer's view.
// player is the applied state. A retainerActorId of 0 publishes the player's
// side only. nullopt for a transaction that is not Saved or
// when a packet fails to build.
[[nodiscard]] std::optional<std::vector<protocol::SubPacket>> BuildRetainerTransferPackets(
    const CharacterCore&               player,
    std::uint32_t                      retainerActorId,
    const RetainerTransferTransaction& transaction);

} // namespace bahamut::map
