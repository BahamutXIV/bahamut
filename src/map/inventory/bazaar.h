#pragma once

#include "class_id.h"
#include "item_persistence.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

// One Normal, Bazaar or currency row of an owner, with the catalog facts the
// purchase fences read.
struct BazaarPurchaseRawItem
{
    std::uint32_t          ownerId   = 0;
    std::uint16_t          packageId = 0;
    std::uint16_t          slot      = 0;
    CharacterInventoryItem item;
    std::uint32_t          catalogDurability = 0;
    std::uint32_t          maxStack          = 0;
    bool                   isExclusive       = false;
};

struct BazaarPurchaseTransaction
{
    CharacterCore           buyerBefore;
    CharacterCore           sellerBefore;
    CharacterCore           buyerAfter;
    CharacterCore           sellerAfter;
    std::vector<ItemChange> buyerChanges;
    std::vector<ItemChange> sellerChanges;
    std::uint64_t           listingInstanceId = 0;
    std::uint32_t           quantity          = 0;
    std::uint32_t           total             = 0;
    // A repair returns this second escrowed instance to the requester.
    std::uint64_t repairTargetInstanceId = 0;
    ClassId       repairSkill            = kNoClassId;
    std::uint16_t repairLevel            = 0;
    // Crafter EXP saved with a repair; the caller owns the pointee.
    const CharacterExperienceProgress* repairExperience = nullptr;
};

// Saves the purchase in one transaction under both character row locks. The
// pre-write fences refuse a changed listing or participant, and the rows read
// back must match both after states. A lost save reply returns Unknown for the
// caller to resync from the rows.
[[nodiscard]] InventorySaveResult SaveBazaarPurchase(BazaarPurchaseTransaction& bazaarTransaction);

// Catalog facts the listing planners need; the caller reads them from the item
// catalog so this module stays independent of the Lua runtime.
struct BazaarListingCatalog
{
    std::uint32_t itemId         = 0;
    std::uint32_t maxStack       = 0;
    bool          isRare         = false;
    bool          isExclusive    = false;
    bool          normalCategory = false;
    std::uint32_t durability     = 0;
};

// The dealing row of a purchasable listing: tag 0xc9, value 0, mode 2, the unit
// price in attached2 and the listing mode (11 single, 12 stack) as bazaarMode.
inline constexpr std::uint8_t kBazaarDealingTag  = 0xc9;
inline constexpr std::uint8_t kBazaarDealingMode = 2;
inline constexpr std::uint8_t kBazaarModeSingle  = 11;
inline constexpr std::uint8_t kBazaarModeStack   = 12;
// [CL] The price is for the whole offered count and the buyer takes all of it.
inline constexpr std::uint8_t kBazaarModeLot = 13;
// xivl-client-scripts:docs/repair-request-client-contract.md, separate kind 30.
inline constexpr std::uint8_t kBazaarModeRepair = 30;
// The paired escrow row uses the attached-item tag.
inline constexpr std::uint8_t kBazaarAttachedTag = 0xca;

// One seller-side Deal or Undeal pending on a copy of the seller. The refusal
// codes are invalid_input, invalid_item, invalid_listing, invalid_quantity,
// ineligible, equipped, damaged, held_modified_partial, bazaar_full,
// normal_full, unique and unavailable. Nothing is persisted or published by planning.
struct BazaarListingPlan
{
    std::string             error;
    CharacterCore           copy;
    std::vector<ItemChange> changes;
    // Written after the item changes (Deal) or before them (Undeal).
    std::optional<std::pair<std::uint64_t, CharacterItemDealing>> insertDealing;
    std::optional<std::uint64_t>                                  deleteDealingFor;
    std::optional<std::pair<std::uint64_t, CharacterItemDealing>> attachedDealing;
    std::optional<std::uint64_t>                                  deleteAttachedDealingFor;
    std::optional<CharacterCore>                                  before;

    [[nodiscard]] bool Succeeded() const
    {
        return error.empty();
    }
};

// Lists quantity of the Normal-package item at normalSlot. A whole stack moves
// its instance; a partial quantity splits a new instance into the Bazaar.
[[nodiscard]] BazaarListingPlan PlanBazaarDeal(
    const CharacterCore&        seller,
    std::uint16_t               normalSlot,
    std::uint32_t               mode,
    std::uint32_t               quantity,
    std::uint32_t               unitPrice,
    const BazaarListingCatalog& catalog);

// Moves the whole listed instance back to the Normal package.
[[nodiscard]] BazaarListingPlan PlanBazaarUndeal(
    const CharacterCore&        seller,
    std::uint16_t               bazaarSlot,
    const BazaarListingCatalog& catalog);

// Persists the plan in one transaction under the seller's character row lock.
// result distinguishes a confirmed save from a lost save reply.
[[nodiscard]] CharacterSaveResult SaveBazaarListing(
    const BazaarListingPlan& plan,
    InventorySaveResult&     resultCode);

// Lists or withdraws in retainer_inventory under the character and retainer row locks.
// The plan's before state and copy use the retainer id as inventory owner.
[[nodiscard]] CharacterSaveResult SaveRetainerBazaarListing(
    std::uint32_t            characterId,
    const BazaarListingPlan& plan,
    InventorySaveResult&     resultCode);

// Appends the removal packets for `slots`, batched by the widest packet that fits.
[[nodiscard]] bool AppendRemovalPackets(std::uint32_t actorId, std::span<const std::uint16_t> slots, std::vector<protocol::SubPacket>& sends);

// Builds the client publication for a saved Bazaar change. [CL] The update
// starts in mode 0 (mode 2 would restage a package fresh). Each changed package
// among Normal, Bazaar and currency gets a package start, its full item records,
// removals for the tail slots it no longer fills, and a package end.
[[nodiscard]] bool BuildBazaarInventoryPublication(
    std::uint32_t                     actorId,
    const CharacterCore&              current,
    const CharacterCore&              previous,
    std::vector<protocol::SubPacket>& sends,
    bool                              retainer = false);

// Rebind packed package/slot attachments after Bazaar compaction.
[[nodiscard]] bool RefreshBazaarRepairLinks(CharacterCore& copy, const CharacterCore& previous);

} // namespace bahamut::map
