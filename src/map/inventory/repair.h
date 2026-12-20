#pragma once

#include "bazaar.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

struct InventoryRepairRequest
{
    std::uint16_t targetPackageId    = 0;
    std::uint16_t targetSlot         = 0;
    std::uint64_t targetServerItemId = 0;
    std::uint32_t targetItemId       = 0;
    std::uint32_t expectedDurability = 0;
    std::uint32_t targetDurability   = 0;
    std::uint16_t resourcePackageId  = 0;
    std::uint32_t resourceItemId     = 0;
    std::uint16_t resourceQuality    = 0;
    std::uint32_t resourceQuantity   = 0;
};

// Values accepted at the NPC confirmation, independent of later slot occupants.
struct NpcRepairQuote
{
    std::uint16_t packageId          = 0;
    std::uint16_t slot               = 0;
    std::uint64_t serverItemId       = 0;
    std::uint32_t itemId             = 0;
    std::uint32_t quantity           = 0;
    std::uint8_t  quality            = 0;
    ClassId       classId            = kNoClassId;
    std::uint16_t equipSlot          = 0;
    std::uint32_t expectedDurability = 0;
    std::uint32_t targetDurability   = 0;
    std::uint32_t gil                = 0;
};

// CALIBRATION: NPC repair costs ceil(level^2 / 10) gil, at least 1. Retail repair
// quotes are known only as 1 gil at item levels 15 to 30, with no scaling rule.
inline constexpr std::uint64_t kNpcRepairPriceLevelSquareDivisor = 10;

[[nodiscard]] constexpr std::uint32_t NpcRepairPrice(std::int32_t equipmentLevel)
{
    const auto level = static_cast<std::uint64_t>(equipmentLevel > 1 ? equipmentLevel : 1);
    return static_cast<std::uint32_t>((level * level + kNpcRepairPriceLevelSquareDivisor - 1) / kNpcRepairPriceLevelSquareDivisor);
}

struct NpcRepairCatalog
{
    std::uint32_t itemId         = 0;
    bool          isRepairable   = false;
    std::uint32_t durability     = 0;
    std::int32_t  equipmentLevel = 0;
};

struct NpcRepairRepositoryResult
{
    InventorySaveResult              resultCode      = InventorySaveResult::NotSaved;
    InventoryOperationError          error           = InventoryOperationError::None;
    CharacterRepositoryError         repositoryError = CharacterRepositoryError::None;
    std::optional<CharacterCore>     character;
    std::vector<protocol::SubPacket> clientSends;
};

[[nodiscard]] bool MatchesNpcRepairQuote(const CharacterCore& character, const NpcRepairQuote& quote);
// Restores every quoted item and debits their summed gil once. A refusal
// changes nothing.
[[nodiscard]] InventoryOperationResult ApplyNpcRepairTransaction(
    CharacterCore& character, std::uint32_t actorId, std::span<const NpcRepairQuote> quotes);
// catalogs[i] describes quotes[i]. All items save in one transaction or none.
[[nodiscard]] NpcRepairRepositoryResult SaveNpcRepairForGil(
    std::uint32_t characterId, std::uint32_t actorId, std::span<const NpcRepairQuote> quotes, std::span<const NpcRepairCatalog> catalogs);

[[nodiscard]] InventoryOperationResult ApplyInventoryRepairTransaction(
    CharacterCore&                character,
    std::uint32_t                 actorId,
    const InventoryRepairRequest& request);

// Plans against copies; neither live owner changes if either half is refused.
[[nodiscard]] InventoryOperationResult ApplyInventoryRepairTransaction(
    CharacterCore& targetOwner, std::uint32_t actorId, const InventoryRepairRequest& request, CharacterCore& resourceOwner, InventoryOperationResult& resourceChanges);

struct PlayerRepairCatalog
{
    BazaarListingCatalog item;
    bool                 isRepairable     = false;
    std::uint32_t        durability       = 0;
    ClassId              repairSkill      = kNoClassId;
    std::uint16_t        repairLevel      = 0;
    std::uint32_t        materialItemId   = 0;
    std::uint32_t        materialQuantity = 0;
    std::int32_t         equipmentLevel   = 0;
};

[[nodiscard]] bool              CanPlayerRepair(const CharacterCore& repairer, const PlayerRepairCatalog& catalog);
[[nodiscard]] std::uint32_t     PlayerRepairCommission(const PlayerRepairCatalog& catalog);
[[nodiscard]] BazaarListingPlan PlanBazaarRepairDeal(
    const CharacterCore& requester, std::uint16_t targetSlot, std::uint16_t rewardPackage, std::uint16_t rewardSlot, std::uint32_t rewardQuantity, const PlayerRepairCatalog& targetCatalog, const BazaarListingCatalog& rewardCatalog);
[[nodiscard]] BazaarListingPlan PlanBazaarRepairUndeal(
    const CharacterCore& requester, std::uint16_t rewardSlot, const BazaarListingCatalog& targetCatalog, const BazaarListingCatalog& rewardCatalog);

struct PlayerRepairPlan
{
    std::string               error;
    BazaarPurchaseTransaction transaction;

    [[nodiscard]] bool Succeeded() const
    {
        return error.empty();
    }
};

[[nodiscard]] PlayerRepairPlan PlanBazaarRepairPurchase(
    const CharacterCore& requester, const CharacterCore& repairer, std::uint16_t rewardSlot, const PlayerRepairCatalog& targetCatalog, const BazaarListingCatalog& rewardCatalog);

// One item the requester wears in equipSlot, offered for a requested repair.
struct EquippedRepairTarget
{
    std::uint16_t       equipSlot = 0;
    PlayerRepairCatalog catalog;
};

// A requested repair of equipped gear: for each repaired item the requester
// pays the catalog material and PlayerRepairCommission, and the repairer
// receives the commission. Refusal codes are invalid_input, not_equipped,
// full_condition, not_repairable, cannot_repair, insufficient_material,
// insufficient_gil, fee_full and nothing_to_repair.
struct EquippedRepairPlan
{
    std::string                error;
    CharacterCore              requesterBefore;
    CharacterCore              repairerBefore;
    CharacterCore              requesterAfter;
    CharacterCore              repairerAfter;
    std::vector<ItemChange>    requesterChanges;
    std::vector<ItemChange>    repairerChanges;
    std::vector<std::uint64_t> repairedInstanceIds;
    std::vector<std::uint16_t> repairedEquipSlots;
    std::vector<std::uint16_t> repairLevels;
    ClassId                    repairSkill = kNoClassId;
    std::uint16_t              repairLevel = 0;

    [[nodiscard]] bool Succeeded() const
    {
        return error.empty();
    }
};

// Plans against copies. A target that cannot settle is skipped, and the plan
// fails with the first refusal when none settles.
[[nodiscard]] EquippedRepairPlan PlanEquippedRepair(
    const CharacterCore& requester, const CharacterCore& repairer, std::span<const EquippedRepairTarget> targets);

// Saves both sides and the optional repairer EXP in one transaction under both
// character row locks, after fencing the repairer's class and level and the
// requester's equipped items. A lost save reply returns Unknown.
[[nodiscard]] InventorySaveResult SaveEquippedRepair(
    const EquippedRepairPlan& plan, const CharacterExperienceProgress* experience);

// NPC purchase changes condition only; all other raw modifier values survive.
inline constexpr std::string_view kUpdateNpcRepairDurabilitySql =
    "UPDATE item_instance_modifiers AS m "
    "INNER JOIN item_instances AS i ON i.id = m.item_instance_id "
    "INNER JOIN chara_inventory AS v ON v.item_instance_id = i.id "
    "INNER JOIN chara_inventory_equipment AS e ON e.item_instance_id = i.id AND e.character_id = v.character_id "
    "INNER JOIN chara_parametersave AS p ON p.character_id = v.character_id "
    "SET m.durability = ? WHERE v.character_id = ? AND v.item_package = ? AND v.slot = ? "
    "AND m.item_instance_id = ? AND i.item_id = ? AND i.quantity = ? AND i.quality = ? "
    "AND e.equip_slot = ? AND (e.class_id = ? OR e.class_id = 0) "
    "AND p.main_skill = ? AND m.durability = ?";

} // namespace bahamut::map
