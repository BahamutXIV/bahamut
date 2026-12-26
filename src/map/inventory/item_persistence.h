#pragma once

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "item_operations.h"
#include "parameter_data.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kInsertServerItemSql =
    "INSERT INTO item_instances "
    "(id, item_id, quantity, quality) "
    "VALUES (?, ?, ?, ?)";

inline constexpr std::string_view kInsertCharacterInventoryItemSql =
    "INSERT INTO chara_inventory "
    "(character_id, item_package, item_instance_id, slot) "
    "VALUES (?, ?, ?, ?)";

inline constexpr std::string_view kInsertItemModifiersSql =
    "INSERT INTO item_instance_modifiers "
    "(item_instance_id, durability, main_quality, sub_quality1, sub_quality2, sub_quality3, "
    "param1, param2, param3, spiritbind, materia1, materia2, materia3, materia4, materia5) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

inline constexpr std::string_view kDeleteCharacterInventoryItemSql =
    "DELETE inventory FROM chara_inventory AS inventory "
    "INNER JOIN item_instances AS item ON item.id = inventory.item_instance_id "
    "WHERE inventory.character_id = ? AND inventory.item_instance_id = ? "
    "AND item.quantity = ?";

// A guarded removal also pins the stack's item, quality and package, and refuses
// a stack listed for trade or bazaar, so a changed instance rolls the write back.
inline constexpr std::string_view kDeleteGuardedCharacterInventoryItemSql =
    "DELETE inventory FROM chara_inventory AS inventory "
    "INNER JOIN item_instances AS item ON item.id = inventory.item_instance_id "
    "WHERE inventory.character_id = ? AND inventory.item_instance_id = ? "
    "AND item.quantity = ? AND item.item_id = ? AND item.quality = ? "
    "AND inventory.item_package = ? "
    "AND NOT EXISTS (SELECT 1 FROM item_instance_dealing AS dealing "
    "WHERE dealing.item_instance_id = item.id)";

inline constexpr std::string_view kUnlinkCharacterInventoryEquipmentSql =
    "DELETE FROM chara_inventory_equipment "
    "WHERE character_id = ? AND item_instance_id = ?";

inline constexpr std::string_view kUpdateServerItemQuantitySql =
    "UPDATE item_instances AS item "
    "INNER JOIN chara_inventory AS inventory ON inventory.item_instance_id = item.id "
    "SET item.quantity = ? "
    "WHERE item.id = ? AND item.quantity = ? "
    "AND inventory.character_id = ? AND inventory.item_package = ?";

inline constexpr std::string_view kUpdateGuardedServerItemQuantitySql =
    "UPDATE item_instances AS item "
    "INNER JOIN chara_inventory AS inventory ON inventory.item_instance_id = item.id "
    "SET item.quantity = ? "
    "WHERE item.id = ? AND item.quantity = ? AND item.item_id = ? AND item.quality = ? "
    "AND inventory.character_id = ? AND inventory.item_package = ? "
    "AND NOT EXISTS (SELECT 1 FROM item_instance_dealing AS dealing "
    "WHERE dealing.item_instance_id = item.id)";

inline constexpr std::string_view kUpdateCharacterInventorySlotSql =
    "UPDATE chara_inventory "
    "SET slot = ? "
    "WHERE item_instance_id = ?";

inline constexpr std::string_view kUpdateItemFirstMateriaSql =
    "UPDATE item_instance_modifiers SET materia1 = ? WHERE item_instance_id = ? AND materia1 = 0";

inline constexpr std::string_view kUpdateItemDurabilitySql =
    "UPDATE item_instance_modifiers "
    "SET durability = ?, spiritbind = ? "
    "WHERE item_instance_id = ? AND durability = ?";

inline constexpr std::string_view kInsertMissingItemDurabilitySql =
    "INSERT INTO item_instance_modifiers (item_instance_id, durability, spiritbind) "
    "SELECT instance.id, ?, ? FROM item_instances AS instance "
    "INNER JOIN item AS catalog ON catalog.item_id = instance.item_id "
    "WHERE instance.id = ? AND catalog.durability = ? AND catalog.durability > 0 "
    "AND NOT EXISTS (SELECT 1 FROM item_instance_modifiers AS modifiers "
    "WHERE modifiers.item_instance_id = instance.id)";

inline constexpr std::string_view kEquipCharacterInventoryItemSql =
    "INSERT INTO chara_inventory_equipment "
    "(character_id, class_id, equip_slot, item_instance_id) "
    "VALUES (?, ?, ?, ?) "
    "ON DUPLICATE KEY UPDATE item_instance_id = ?";

inline constexpr std::string_view kUnequipCharacterInventoryItemSql =
    "DELETE FROM chara_inventory_equipment "
    "WHERE character_id = ? AND class_id = ? AND equip_slot = ?";

inline constexpr std::string_view kSaveCharacterEquipmentAppearanceSql =
    "UPDATE chara_appearance SET "
    "main_hand = ?, off_hand = ?, head = ?, body = ?, hands = ?, legs = ?, "
    "feet = ?, waist = ?, neck = ?, left_index = ?, right_index = ?, "
    "left_finger = ?, right_finger = ?, left_ear = ?, right_ear = ? "
    "WHERE character_id = ?";

// A slot emptied by an equipment change, with the class id its row is keyed by.
struct CharacterEquipmentClearedSlot
{
    std::uint16_t equipSlot = 0;
    std::uint16_t classId   = 0;
};

struct CharacterEquipmentChange
{
    std::uint32_t                characterId = 0;
    std::uint16_t                classId     = 0;
    ClassId                      jobId       = kNoClassId;
    std::uint16_t                equipSlot   = 0;
    std::optional<std::uint64_t> serverItemId;
    // A second slot unequipped in the same transaction, e.g. a shield dropped
    // by a two-handed main hand. It keeps its own class id because slot 1 is
    // class-bound while a common slot is not.
    std::optional<std::uint16_t> clearedEquipSlot;
    std::uint16_t                clearedClassId = 0;
    // Pieces a class swap sheds because the new class cannot wear them.
    std::vector<CharacterEquipmentClearedSlot> shedSlots;
    CharacterAppearance                        appearance;
    bool                                       changesClass = false;
    std::vector<CharacterHotbarChange>         hotbarChanges;
    std::optional<CharacterClassLevels>        initializedLevels;
};

// Writes the change's rows inside the caller's transaction, in fixed order.
[[nodiscard]] CharacterSaveResult SaveEquipmentChangeInCurrentTransaction(
    const CharacterEquipmentChange& change);

[[nodiscard]] CharacterSaveResult SaveCharacterEquipmentAppearance(
    std::uint32_t              characterId,
    const CharacterAppearance& appearance);

enum class InventorySaveResult
{
    NotSaved,
    Saved,
    Unknown
};

struct InventoryRawBeforeItem
{
    std::uint16_t          packageId = 0;
    std::uint16_t          slot      = 0;
    CharacterInventoryItem item;
    std::uint32_t          catalogDurability = 0;
};

inline constexpr std::string_view kLockCharacterRowSql = "SELECT id FROM chara WHERE id = ? FOR UPDATE";

struct TransactionAbort
{
};

struct InventoryTransactionDetail
{
    bool         started              = false;
    bool         commitAttempted      = false;
    bool         committed            = false;
    bool         rollbackAcknowledged = false;
    unsigned int errorNumber          = 0;
};

[[nodiscard]] bool RunTransaction(const std::function<void()>& work, InventoryTransactionDetail* detail = nullptr);

[[nodiscard]] InventorySaveResult InventoryResultCode(const InventoryTransactionDetail& detail);

CharacterRepositoryError LockCharacterRow(std::uint32_t id);

[[nodiscard]] CharacterSaveResult ExecuteItemChangeStatements(
    std::uint32_t     characterId,
    const ItemChange& change);

// Unknown means the save was sent without a confirmed reply; the rows decide.

struct CharacterTransactionResult
{
    InventorySaveResult outcome = InventorySaveResult::NotSaved;
    CharacterSaveResult save;
};

// Locks the character row, then runs work in one transaction. A work result
// that did not succeed rolls back.
[[nodiscard]] CharacterTransactionResult RunCharacterTransaction(
    std::uint32_t                               characterId,
    const std::function<CharacterSaveResult()>& work);

// Locks both character rows in ascending id order, then runs work in one
// transaction. A work result that did not succeed rolls back.
[[nodiscard]] CharacterTransactionResult RunTwoCharacterTransaction(
    std::uint32_t                               first,
    std::uint32_t                               second,
    const std::function<CharacterSaveResult()>& work);

// Writes pending item changes inside the caller's transaction, links last.
[[nodiscard]] CharacterSaveResult WriteItemChangesInCurrentTransaction(
    std::uint32_t               characterId,
    std::span<const ItemChange> changes);

// Writes the item changes, then the class experience, inside the caller's transaction.
[[nodiscard]] CharacterSaveResult WriteItemChangesWithExperienceInCurrentTransaction(
    std::uint32_t                      characterId,
    std::span<const ItemChange>        changes,
    const CharacterExperienceProgress& progress);

// Saves the item changes, then the appearance, then the optional marker, in one
// locked character transaction.
[[nodiscard]] CharacterTransactionResult SaveItemChangesWithLoadout(
    std::uint32_t               characterId,
    std::span<const ItemChange> changes,
    const CharacterAppearance&  appearance,
    const CharacterVar*         marker);

struct CharacterItemChanges
{
    std::uint32_t               characterId = 0;
    std::span<const ItemChange> changes;
};

// Writes both characters' changes inside the caller's transaction: every detach
// first, then every attach, so one instance can move between the two owners.
[[nodiscard]] CharacterSaveResult WriteItemTransferInCurrentTransaction(
    const CharacterItemChanges& first,
    const CharacterItemChanges& second);

// Replaces one status row inside the caller's transaction.
[[nodiscard]] CharacterSaveResult SaveStatusRowInCurrentTransaction(
    std::uint32_t                characterId,
    const CharacterStatusEffect& row);

inline constexpr std::string_view kRawItemProjection =
    "item.id AS server_id,item.item_id,item.quantity,item.quality,"
    "modifiers.item_instance_id AS modifier_id,modifiers.durability,modifiers.main_quality,"
    "modifiers.sub_quality1,modifiers.sub_quality2,modifiers.sub_quality3,modifiers.param1,"
    "modifiers.param2,modifiers.param3,modifiers.spiritbind,modifiers.materia1,modifiers.materia2,"
    "modifiers.materia3,modifiers.materia4,modifiers.materia5,"
    "dealing.item_instance_id AS dealing_id,dealing.dealing_value,dealing.dealing_mode,"
    "dealing.dealing_attached1,dealing.dealing_attached2,dealing.dealing_attached3,dealing.dealing_tag,dealing.bazaar_mode,"
    "catalog.max_stack,catalog.is_rare,catalog.is_exclusive,catalog.durability AS catalog_durability";
inline constexpr std::string_view kRawItemJoins =
    " LEFT JOIN item_instance_modifiers AS modifiers ON modifiers.item_instance_id=item.id"
    " LEFT JOIN item_instance_dealing AS dealing ON dealing.item_instance_id=item.id"
    " LEFT JOIN item AS catalog ON catalog.item_id=item.item_id ";
inline const std::string kItemInstanceSql =
    "SELECT inventory.character_id AS owner_id," + std::string(kRawItemProjection) +
    " FROM item_instances AS item LEFT JOIN chara_inventory AS inventory ON inventory.item_instance_id=item.id" +
    std::string(kRawItemJoins) + "WHERE item.id=? FOR UPDATE";

inline constexpr std::string_view kNormalLootAllocatedItemSql =
    "SELECT id FROM item_instances WHERE id = ? FOR UPDATE";

// One stored item row with the catalog facts joined to it.
struct RawItem
{
    std::uint16_t          packageId = 0;
    std::uint16_t          slot      = 0;
    CharacterInventoryItem item;
    std::uint32_t          maxStack          = 0;
    bool                   isRare            = false;
    bool                   isExclusive       = false;
    std::uint32_t          catalogDurability = 0;
};

// Reads the projected columns; the package and slot stay for the caller.
RawItem ReadRawItem(db::ResultSet& rows);
// Reads the LEFT JOINed modifier and dealing columns. Outer empty means a
// malformed row; inner empty means the join found no row.
[[nodiscard]] std::optional<std::optional<CharacterItemModifiers>> ReadItemModifiers(const db::ResultSet& rset);
[[nodiscard]] std::optional<std::optional<CharacterItemDealing>>   ReadItemDealing(const db::ResultSet& rset);
// Locks and reads the normal and currency rows. Sets error and throws
// TransactionAbort on a failed query or an invalid row.
std::vector<RawItem> ReadOwnedRawItems(std::uint32_t id, CharacterRepositoryError& error);

// Compares item id, quality, modifiers and dealing; not instance or quantity.
[[nodiscard]] bool SameItemMetadata(const CharacterInventoryItem& left, const CharacterInventoryItem& right);

bool InventoryRawBeforeMatches(
    std::uint32_t                        characterId,
    const CharacterCore&                 before,
    std::vector<InventoryRawBeforeItem>& rawBefore,
    bool&                                rawBeforePrepared,
    const std::vector<std::uint64_t>&    allocatedItemIds,
    CharacterRepositoryError&            error);

[[nodiscard]] CharacterItemPackage*       FindCharacterItemPackage(CharacterCore& character, std::uint16_t packageId);
[[nodiscard]] const CharacterItemPackage* FindCharacterItemPackage(const CharacterCore& character, std::uint16_t packageId);

[[nodiscard]] const CharacterItemPackage* FindNormalItemPackage(const CharacterCore& character);

} // namespace bahamut::map
