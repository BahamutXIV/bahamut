#include "crafting_facility.h"
#include "synthesis_session.h"

#include "actor/actor_status_update.h"
#include "data/enums/crafting_facility.h"
#include "data/enums/status_effect.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"

#include <algorithm>
#include <array>
#include <limits>

namespace bahamut::map::crafting
{

[[nodiscard]] int CraftingFacilityProviderClass(std::uint32_t actorClassId)
{
    const auto provider = std::ranges::find(kCraftingFacilityProviders, actorClassId, &CraftingFacilityProvider::actorClassId);
    return provider == kCraftingFacilityProviders.end() ? -1 : provider->supportedClass;
}

[[nodiscard]] int CraftingFacilityPrice(std::uint32_t actorClassId, int tier)
{
    const int provider = CraftingFacilityProviderClass(actorClassId);
    if (provider < 0 || tier < 1 || tier > 3 || (provider == 0 && tier != 1))
    {
        return -1;
    }
    return kCraftingFacilityTierPrices[static_cast<std::size_t>(tier - 1)];
}

[[nodiscard]] int CraftingFacilityId(ClassId classId, int tier, int supportedClass)
{
    const int classValue = static_cast<int>(ClassIdValue(classId));
    if (classId < ClassId::Crp || classId > ClassId::Cul || tier < 1 || tier > 3 ||
        (supportedClass != 0 && supportedClass != classValue))
    {
        return 0;
    }
    return 10001 + (classValue - static_cast<int>(ClassIdValue(ClassId::Crp))) * 3 + tier - 1;
}

std::optional<CraftingFacilityPurchaseResult> PurchaseCraftingFacility(
    CharacterCore&              character,
    StatusEffectContainer&      effects,
    const std::uint32_t         providerClassId,
    const std::uint8_t          tier,
    const std::uint64_t         nowMillis,
    const SynthesisTransaction* synthesisTransaction,
    InventorySaveResult*        resultCode)
{
    if (resultCode)
    {
        *resultCode = InventorySaveResult::NotSaved;
    }
    const int price         = CraftingFacilityPrice(providerClassId, tier);
    const int providerClass = CraftingFacilityProviderClass(providerClassId);
    if (price < 0 || providerClass < 0)
    {
        return std::nullopt;
    }

    const auto    currency = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& package)
                                          {
                                           return package.packageId == kCharacterItemPackageCurrencyCrystals;
                                          });
    std::uint64_t gil      = 0U;
    if (currency != character.itemPackages.end())
    {
        for (const auto& item : currency->items)
        {
            if (item.itemId == kGilItemId && item.quality == 1U)
            {
                gil += item.quantity;
            }
        }
    }
    if (gil < static_cast<std::uint64_t>(price))
    {
        return std::nullopt;
    }

    CharacterCore      copy = character;
    InventoryOperation debit;
    debit.kind      = InventoryOperationKind::RemoveItem;
    debit.packageId = kCharacterItemPackageCurrencyCrystals;
    debit.itemId    = kGilItemId;
    debit.quantity  = static_cast<std::uint32_t>(price);
    debit.quality   = 1U;
    const std::array<InventoryOperation, 1> operations{ debit };
    auto                                    transaction = ApplyInventoryOperations(copy, character.id, operations);
    if (!transaction.Succeeded() || (synthesisTransaction && !synthesisTransaction->PreservesClaims(copy)))
    {
        return std::nullopt;
    }

    CharacterStatusEffect support;
    support.statusId          = static_cast<std::uint32_t>(bahamut::StatusEffect::SynthesisSupport);
    support.duration          = kCraftingFacilityDurationSec;
    support.magnitude         = static_cast<std::uint64_t>(providerClass);
    support.tier              = tier;
    const auto existing       = std::find_if(copy.statusEffects.begin(), copy.statusEffects.end(), [&support](const auto& effect)
                                             {
                                           return effect.statusId == support.statusId;
                                             });
    const auto slot           = static_cast<std::uint16_t>(std::count_if(copy.statusEffects.begin(), existing, [](const auto& effect)
                                                                         {
                                                                   return effect.PresentedStatusId().has_value();
                                                                         }));
    const auto clientStatusId = support.ClientStatusId();
    if (!clientStatusId.has_value())
    {
        return std::nullopt;
    }
    const auto shownTime  = static_cast<std::uint32_t>(std::min<std::uint64_t>(
        nowMillis / 1000U + support.duration, std::numeric_limits<std::uint32_t>::max()));
    auto       statusPlan = BuildActorStatusUpdatePlan(character.id, slot, *clientStatusId, shownTime);
    if (!statusPlan.Succeeded())
    {
        return std::nullopt;
    }
    for (const auto& entry : statusPlan.entries)
    {
        if (!entry.HasPacket())
        {
            return std::nullopt;
        }
    }
    if (existing == copy.statusEffects.end())
    {
        copy.statusEffects.push_back(support);
    }
    else
    {
        *existing = support;
    }

    for (const auto& change : transaction.stateChanges)
    {
        if (change.kind != ItemChangeKind::RemoveItem &&
            change.kind != ItemChangeKind::UpdateItemQuantity)
        {
            return std::nullopt;
        }
    }
    const auto saved = RunCharacterTransaction(
        character.id,
        [&]()
        {
            CharacterSaveResult written = WriteItemChangesInCurrentTransaction(character.id, transaction.stateChanges);
            if (!written.Succeeded())
            {
                return written;
            }
            return SaveStatusRowInCurrentTransaction(character.id, support);
        });
    if (resultCode)
    {
        *resultCode = saved.outcome;
    }
    if (!saved.save.Succeeded())
    {
        return std::nullopt;
    }

    character.itemPackages  = std::move(copy.itemPackages);
    character.statusEffects = std::move(copy.statusEffects);
    effects.Add(StatusEffect::FromCharacterRow(support, nowMillis));
    CraftingFacilityPurchaseResult result;
    result.clientSends = std::move(transaction.clientSends);
    for (auto& entry : statusPlan.entries)
    {
        result.clientSends.push_back(*entry.packet);
        result.statusSends.push_back(std::move(*entry.packet));
    }
    return result;
}

} // namespace bahamut::map::crafting
