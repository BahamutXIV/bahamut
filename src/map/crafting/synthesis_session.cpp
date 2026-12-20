#include "synthesis_session.h"

#include "crafting/recipe_support.h"
#include "inventory/item_persistence.h"

#include <algorithm>
#include <limits>
#include <map>
#include <tuple>
#include <utility>

namespace bahamut::map::crafting
{
namespace
{

// Map command dispatch allocates transaction tokens on the main thread.
std::uint64_t nextTransactionToken = 1;
using MaterialKey                  = std::pair<std::uint16_t, std::uint32_t>;

std::optional<std::map<std::uint64_t, std::uint32_t>> reserveDebitInstances(
    const CharacterCore& character, std::span<const SynthesisIngredient> debits)
{
    std::map<std::uint64_t, std::uint32_t> reserved;
    for (const auto& debit : debits)
    {
        if (debit.itemId == 0 || debit.quantity == 0 ||
            (debit.packageId != kCharacterItemPackageNormal &&
             debit.packageId != kCharacterItemPackageCurrencyCrystals))
        {
            return std::nullopt;
        }
        const auto package = FindCharacterItemPackage(character, debit.packageId);
        if (!package)
        {
            return std::nullopt;
        }
        std::uint32_t remaining = debit.quantity;
        // RemoveItem consumes matching stacks from the package's end.
        for (std::size_t index = package->items.size(); index > 0 && remaining > 0; --index)
        {
            const auto  slot = index - 1;
            const auto& item = package->items[slot];
            if (item.itemId != debit.itemId || item.quality != debit.quality ||
                (debit.atSlot && (slot != debit.slot || item.serverItemId != debit.serverItemId)))
            {
                continue;
            }
            if (item.serverItemId == 0 || item.dealing || slot > std::numeric_limits<std::uint16_t>::max())
            {
                return std::nullopt;
            }
            auto& quantity = reserved[item.serverItemId];
            if (quantity > item.quantity)
            {
                return std::nullopt;
            }
            const auto take = std::min(remaining, item.quantity - quantity);
            quantity += take;
            remaining -= take;
        }
        if (remaining != 0)
        {
            return std::nullopt;
        }
    }
    return reserved;
}

bool sameItem(const CharacterInventoryItem& left, const CharacterInventoryItem& right)
{
    if (std::tie(left.serverItemId, left.itemId, left.quantity, left.quality) !=
            std::tie(right.serverItemId, right.itemId, right.quantity, right.quality) ||
        left.modifiers.has_value() != right.modifiers.has_value() ||
        left.dealing.has_value() != right.dealing.has_value())
    {
        return false;
    }
    if (left.modifiers)
    {
        const auto& a = *left.modifiers;
        const auto& b = *right.modifiers;
        if (std::tie(a.durability, a.mainQuality, a.subQuality, a.param1, a.param2, a.param3, a.spiritbind, a.materia) !=
            std::tie(b.durability, b.mainQuality, b.subQuality, b.param1, b.param2, b.param3, b.spiritbind, b.materia))
        {
            return false;
        }
    }
    if (left.dealing)
    {
        const auto& a = *left.dealing;
        const auto& b = *right.dealing;
        if (std::tie(a.dealingValue, a.dealingMode, a.dealingAttached1, a.dealingAttached2, a.dealingAttached3, a.dealingTag, a.bazaarMode) !=
            std::tie(b.dealingValue, b.dealingMode, b.dealingAttached1, b.dealingAttached2, b.dealingAttached3, b.dealingTag, b.bazaarMode))
        {
            return false;
        }
    }
    return true;
}

} // namespace

std::optional<SynthesisTransaction> SynthesisTransaction::Begin(
    const CharacterCore& character, const MapLuaRecipeEntry& recipe, std::span<const SynthesisIngredient> debits, std::uint16_t toolSlot, bool supplied)
{
    const auto crafters = RecipeCraftersForJob(recipe.job);
    if (character.id == 0 || recipe.id == 0 || recipe.resultItemId == 0 ||
        recipe.resultQuantity == 0 || (!supplied && debits.empty()) || toolSlot > 1 ||
        std::find(crafters.begin(), crafters.end(), ClassIdValue<std::uint8_t>(character.parameters.mainSkill)) == crafters.end())
    {
        return std::nullopt;
    }

    std::map<MaterialKey, std::uint64_t> required;
    for (const auto itemId : recipe.materials)
    {
        if (itemId != 0)
        {
            ++required[{ kCharacterItemPackageNormal, itemId }];
        }
    }
    if (recipe.crystalId1 != 0 && recipe.crystalQuantity1 != 0)
    {
        required[{ kCharacterItemPackageCurrencyCrystals, recipe.crystalId1 }] += recipe.crystalQuantity1;
    }
    if (recipe.crystalId2 != 0 && recipe.crystalQuantity2 != 0)
    {
        required[{ kCharacterItemPackageCurrencyCrystals, recipe.crystalId2 }] += recipe.crystalQuantity2;
    }

    const auto reserved = reserveDebitInstances(character, debits);
    if (!reserved)
    {
        return std::nullopt;
    }
    std::map<MaterialKey, std::uint64_t> owned;
    for (const auto& debit : debits)
    {
        if (supplied && (!debit.atSlot || debit.packageId != kCharacterItemPackageNormal || debit.quality != 2))
        {
            return std::nullopt;
        }
        owned[{ debit.packageId, debit.itemId }] += debit.quantity;
    }
    if (supplied ? std::any_of(owned.begin(), owned.end(), [&](const auto& entry)
                               {
                                   const auto found = required.find(entry.first);
                                   return found == required.end() || entry.second > found->second;
                               })
                 : owned != required)
    {
        return std::nullopt;
    }
    SynthesisTransaction transaction;
    transaction.debitQuantities_ = *reserved;
    for (const auto& package : character.itemPackages)
    {
        for (std::size_t slot = 0; slot < package.items.size(); ++slot)
        {
            if (reserved->contains(package.items[slot].serverItemId))
            {
                transaction.claims_.push_back({ package.packageId, static_cast<std::uint16_t>(slot), package.items[slot], {} });
            }
        }
    }

    const auto normal       = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    bool       selectedTool = false;
    if (!normal || character.activeEquipment.classId != character.parameters.mainSkill)
    {
        return std::nullopt;
    }
    for (const auto& tool : character.activeEquipment.entries)
    {
        if (tool.equipSlot > 1 || tool.serverItemId == 0)
        {
            continue;
        }
        const auto item = std::find_if(normal->items.begin(), normal->items.end(), [&](const auto& owned)
                                       {
                                           return owned.serverItemId == tool.serverItemId && owned.itemId == tool.itemId;
                                       });
        if (item == normal->items.end() || item->quantity == 0 || item->dealing ||
            std::distance(normal->items.begin(), item) > std::numeric_limits<std::uint16_t>::max())
        {
            return std::nullopt;
        }
        transaction.tools_.push_back(tool);
        transaction.claims_.push_back({ kCharacterItemPackageNormal,
                                        static_cast<std::uint16_t>(std::distance(normal->items.begin(), item)),
                                        *item,
                                        {} });
        selectedTool = selectedTool || tool.equipSlot == toolSlot;
    }
    if (!selectedTool)
    {
        return std::nullopt;
    }

    for (auto& claim : transaction.claims_)
    {
        for (const auto& entry : character.activeEquipment.entries)
        {
            if (entry.serverItemId == claim.item.serverItemId)
            {
                claim.equipmentSlots.push_back(entry.equipSlot);
            }
        }
        std::sort(claim.equipmentSlots.begin(), claim.equipmentSlots.end());
    }

    // Lua carries the native identifier as an opaque string, preserving all bits.
    const auto token = nextTransactionToken++;
    if (token == 0)
    {
        return std::nullopt;
    }
    transaction.token_          = std::to_string(token);
    transaction.characterId_    = character.id;
    transaction.classId_        = character.parameters.mainSkill;
    transaction.resultItemId_   = recipe.resultItemId;
    transaction.resultQuantity_ = recipe.resultQuantity;
    transaction.debits_.assign(debits.begin(), debits.end());
    transaction.terminalStatus_ = std::make_shared<TerminalStatus>();
    return transaction;
}

const std::string& SynthesisTransaction::Token() const
{
    return token_;
}

bool SynthesisTransaction::IsTerminal() const
{
    return !terminalStatus_ || terminalStatus_->consumed;
}

void SynthesisTransaction::Cancel()
{
    if (terminalStatus_)
    {
        terminalStatus_->consumed            = true;
        terminalStatus_->experiencePublished = true;
        terminalStatus_->experiencePackets.clear();
    }
}

bool SynthesisTransaction::ClaimsItem(std::uint64_t serverItemId) const
{
    return !IsTerminal() && std::any_of(claims_.begin(), claims_.end(), [serverItemId](const auto& claim)
                                        {
                                            return claim.item.serverItemId == serverItemId;
                                        });
}

bool SynthesisTransaction::PreservesClaims(const CharacterCore& character) const
{
    return IsTerminal() || MatchesClaims(character);
}

bool SynthesisTransaction::MatchesClaims(const CharacterCore& character) const
{
    if (character.id != characterId_ || character.parameters.mainSkill != classId_ ||
        character.activeEquipment.classId != classId_)
    {
        return false;
    }
    const auto reserved = reserveDebitInstances(character, debits_);
    if (!reserved || *reserved != debitQuantities_)
    {
        return false;
    }
    for (const auto& tool : tools_)
    {
        const auto found = std::find_if(character.activeEquipment.entries.begin(), character.activeEquipment.entries.end(), [&](const auto& equipped)
                                        {
                                            return equipped.equipSlot == tool.equipSlot;
                                        });
        if (found == character.activeEquipment.entries.end() ||
            found->serverItemId != tool.serverItemId || found->itemId != tool.itemId)
        {
            return false;
        }
    }
    for (const auto& claim : claims_)
    {
        const auto package = FindCharacterItemPackage(character, claim.packageId);
        if (!package || claim.slot >= package->items.size() ||
            !sameItem(package->items[claim.slot], claim.item))
        {
            return false;
        }
        std::vector<std::uint16_t> equipmentSlots;
        for (const auto& entry : character.activeEquipment.entries)
        {
            if (entry.serverItemId == claim.item.serverItemId)
            {
                equipmentSlots.push_back(entry.equipSlot);
            }
        }
        std::sort(equipmentSlots.begin(), equipmentSlots.end());
        if (equipmentSlots != claim.equipmentSlots)
        {
            return false;
        }
    }
    return true;
}

void SynthesisTransaction::StageSavedExperience(std::vector<protocol::SubPacket> packets)
{
    terminalStatus_->experiencePackets = std::move(packets);
    terminalStatus_->experienceSaved   = true;
}

std::optional<std::vector<protocol::SubPacket>> SynthesisTransaction::TakeSavedExperience(
    std::string_view token, const CharacterCore& character)
{
    if (!terminalStatus_ || !terminalStatus_->consumed || !terminalStatus_->experienceSaved || terminalStatus_->experiencePublished ||
        token != token_ || character.id != characterId_ || character.parameters.mainSkill != classId_)
    {
        return std::nullopt;
    }
    terminalStatus_->experiencePublished = true;
    return std::move(terminalStatus_->experiencePackets);
}

bool SynthesisTransaction::Consume(
    std::string_view token, const CharacterCore& character, std::span<const SynthesisIngredient> debits, std::uint32_t resultItemId, std::uint32_t resultQuantity, std::uint16_t resultQuality, std::uint32_t experience)
{
    if (IsTerminal() || token != token_)
    {
        return false;
    }
    // Close authority before entering the inventory/database transaction.
    terminalStatus_->consumed = true;
    if (experience > 75000 || !MatchesClaims(character) ||
        !std::equal(debits.begin(), debits.end(), debits_.begin(), debits_.end()) ||
        resultQuantity != resultQuantity_ || resultQuality < 1 || resultQuality > 2 ||
        (resultItemId != resultItemId_ &&
         (resultItemId != HqResultItemId(resultItemId_) || resultQuality != 1)))
    {
        return false;
    }
    return true;
}

} // namespace bahamut::map::crafting
