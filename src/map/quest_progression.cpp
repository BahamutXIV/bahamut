#include "quest_progression.h"

#include "inventory/item_persistence.h"
#include "quest_journal.h"

#include "db/database.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::uint32_t maskedQuestId(std::uint32_t questId)
{
    return questId & kCharacterScenarioQuestIdMask;
}

[[nodiscard]] std::optional<std::int32_t> liveVarValue(
    const CharacterCore& character,
    const std::string&   name,
    std::uint32_t        nowUtc)
{
    for (const CharacterVar& var : character.vars)
    {
        if (var.name == name)
        {
            if (var.expiry != 0 && var.expiry <= nowUtc)
            {
                return std::nullopt;
            }
            return var.value;
        }
    }
    return std::nullopt;
}

[[nodiscard]] const CharacterItemPackage* findPackage(const CharacterCore& character, std::uint16_t packageId)
{
    for (const CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == packageId)
        {
            return &package;
        }
    }
    return nullptr;
}

[[nodiscard]] std::uint32_t currencyCount(const CharacterCore& character, std::uint32_t itemId)
{
    const CharacterItemPackage* package = findPackage(character, kCharacterItemPackageCurrencyCrystals);
    if (package == nullptr)
    {
        return 0;
    }
    std::uint64_t total = 0;
    for (const CharacterInventoryItem& item : package->items)
    {
        if (item.itemId == itemId)
        {
            total += item.quantity;
        }
    }
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(total, UINT32_MAX));
}

// Currency keeps one quality-1 stack per item, so an add either tops up that
// stack or opens the first one; it never splits.
[[nodiscard]] bool currencyAdmits(
    const CharacterCore& character,
    std::uint32_t        itemId,
    std::uint32_t        amount,
    std::uint32_t        maxStack)
{
    const CharacterItemPackage* package = findPackage(character, kCharacterItemPackageCurrencyCrystals);
    if (package == nullptr)
    {
        return false;
    }
    std::uint64_t held   = 0;
    std::size_t   stacks = 0;
    for (const CharacterInventoryItem& item : package->items)
    {
        if (item.itemId == itemId)
        {
            if (item.quality != 1)
            {
                return false;
            }
            held += item.quantity;
            ++stacks;
        }
    }
    const std::uint64_t ceiling = maxStack == 0 ? UINT32_MAX : maxStack;
    return stacks <= 1 && held + amount <= ceiling;
}

// Quest handoffs come from the bag or the key item package; other packages
// carry wallet, equipment or listing semantics a quest must not reach into.
[[nodiscard]] bool consumedItemsSupported(const std::vector<QuestConsumedItem>& items)
{
    if (items.size() > kQuestConsumedItemLimit)
    {
        return false;
    }
    return std::all_of(items.begin(), items.end(), [](const QuestConsumedItem& item)
                       {
                           return item.itemId != 0 && item.quantity != 0 &&
                                  (item.packageId == kCharacterItemPackageNormal ||
                                   item.packageId == kCharacterItemPackageKeyItems);
                       });
}

struct ConsumedItemDemand
{
    std::uint16_t packageId = 0;
    std::uint32_t itemId    = 0;
    std::uint64_t quantity  = 0;
};

// Entries naming the same item in the same package draw on one pool.
[[nodiscard]] std::vector<ConsumedItemDemand> aggregateConsumedItems(const std::vector<QuestConsumedItem>& items)
{
    std::vector<ConsumedItemDemand> demands;
    for (const QuestConsumedItem& item : items)
    {
        auto existing = std::find_if(demands.begin(), demands.end(), [&item](const ConsumedItemDemand& demand)
                                     {
                                         return demand.packageId == item.packageId && demand.itemId == item.itemId;
                                     });
        if (existing == demands.end())
        {
            demands.push_back({ item.packageId, item.itemId, item.quantity });
        }
        else
        {
            existing->quantity += item.quantity;
        }
    }
    return demands;
}

[[nodiscard]] std::uint64_t heldNormalQuality(
    const CharacterCore& character,
    std::uint16_t        packageId,
    std::uint32_t        itemId)
{
    const CharacterItemPackage* package = findPackage(character, packageId);
    if (package == nullptr)
    {
        return 0;
    }
    std::uint64_t held = 0;
    for (const CharacterInventoryItem& item : package->items)
    {
        if (item.itemId == itemId && item.quality == 1)
        {
            held += item.quantity;
        }
    }
    return held;
}

// The removal may take any matching stack, so one listed for trade or bazaar refuses it.
[[nodiscard]] bool consumedItemStackDealt(
    const CharacterCore& character,
    std::uint16_t        packageId,
    std::uint32_t        itemId)
{
    const CharacterItemPackage* package = findPackage(character, packageId);
    return package != nullptr &&
           std::any_of(package->items.begin(), package->items.end(), [itemId](const CharacterInventoryItem& item)
                       {
                           return item.itemId == itemId && item.quality == 1 && item.dealing.has_value();
                       });
}

[[nodiscard]] std::uint8_t recruitRank(const CharacterCore& character, std::uint32_t company)
{
    switch (company)
    {
        case 1U:
            return character.gcRankLimsa;
        case 2U:
            return character.gcRankGridania;
        case 3U:
            return character.gcRankUldah;
        default:
            return 0;
    }
}

[[nodiscard]] CharacterSaveResult settlementFailure(CharacterRepositoryError error, const char* context)
{
    return { error, { db::DbError::QueryFailed, context }, 0 };
}

} // namespace

QuestOutcomeRefusal PrepareQuestOutcome(
    const CharacterCore&         character,
    const QuestOutcomeRequest&   request,
    const LevelGrowth*           growth,
    const QuestRewardStackLimit& stackLimit,
    const std::uint32_t          nowUtc,
    PendingQuestOutcome&         pending)
{
    pending                  = {};
    pending.characterId      = character.id;
    pending.questId          = maskedQuestId(request.questId);
    pending.progFrom         = request.progFrom;
    const bool active        = std::any_of(character.scenarioQuests.begin(), character.scenarioQuests.end(), [&pending](const CharacterScenarioQuest& quest)
                                           {
                                        return maskedQuestId(quest.questId) == pending.questId;
                                           });
    pending.alreadyCompleted = request.allowCompletedExchange &&
                               std::any_of(character.completedQuests.begin(), character.completedQuests.end(), [&pending](const auto id)
                                           {
                                               return maskedQuestId(id) == pending.questId;
                                           });
    if (pending.questId == 0 || (!active && !pending.alreadyCompleted))
    {
        return QuestOutcomeRefusal::QuestNotActive;
    }
    const std::optional<std::string> marker = BuildQuestTransitionMarkerName(pending.questId, request.milestone);
    if (!marker.has_value())
    {
        return QuestOutcomeRefusal::InvalidMilestone;
    }
    pending.markerVarName = *marker;
    pending.progVarName   = BuildQuestProgVarName(pending.questId);
    pending.varPrefix     = BuildQuestVarPrefix(pending.questId);
    if (liveVarValue(character, pending.progVarName, nowUtc).value_or(0) != request.progFrom)
    {
        return QuestOutcomeRefusal::ProgressChanged;
    }

    const QuestRewardPackage& rewards = request.rewards;
    if ((rewards.sealAmount != 0) != (rewards.sealCompany != 0) ||
        (rewards.sealCompany != 0 && !GrandCompanySealItemId(rewards.sealCompany).has_value()) ||
        !consumedItemsSupported(rewards.consume))
    {
        return QuestOutcomeRefusal::UnsupportedReward;
    }

    pending.character             = character;
    pending.milestoneAlreadySaved = !pending.alreadyCompleted && liveVarValue(character, pending.markerVarName, nowUtc).value_or(0) != 0;
    if (pending.milestoneAlreadySaved)
    {
        return QuestOutcomeRefusal::None;
    }

    // Removals go first and must each be met in full, so a handoff never
    // takes part of what it asks for.
    const std::vector<ConsumedItemDemand> demands = aggregateConsumedItems(rewards.consume);
    for (const ConsumedItemDemand& demand : demands)
    {
        if (heldNormalQuality(character, demand.packageId, demand.itemId) < demand.quantity ||
            consumedItemStackDealt(character, demand.packageId, demand.itemId))
        {
            return QuestOutcomeRefusal::MissingConsumedItem;
        }
    }
    std::vector<InventoryOperation> operations;
    for (const QuestConsumedItem& item : rewards.consume)
    {
        InventoryOperation operation;
        operation.kind      = InventoryOperationKind::RemoveItem;
        operation.packageId = item.packageId;
        operation.itemId    = item.itemId;
        operation.quantity  = item.quantity;
        operation.quality   = 1;
        operations.push_back(operation);
    }
    auto addCurrency = [&](std::uint32_t itemId, std::uint32_t amount)
    {
        InventoryOperation operation;
        operation.kind      = InventoryOperationKind::AddItem;
        operation.packageId = kCharacterItemPackageCurrencyCrystals;
        operation.itemId    = itemId;
        operation.quantity  = amount;
        operation.quality   = 1;
        operation.maxStack  = stackLimit ? stackLimit(itemId) : 0;
        operations.push_back(operation);
        pending.currencyGrants.push_back({ itemId, amount });
        return currencyAdmits(character, itemId, amount, operation.maxStack);
    };
    if (rewards.gil != 0 && !addCurrency(kGilItemId, rewards.gil))
    {
        return QuestOutcomeRefusal::InventoryFull;
    }
    if (rewards.sealAmount != 0)
    {
        const std::uint32_t                sealItem = *GrandCompanySealItemId(rewards.sealCompany);
        const std::optional<std::uint32_t> cap      = GrandCompanySealCap(recruitRank(character, rewards.sealCompany));
        const std::uint32_t                held     = currencyCount(character, sealItem);
        if (!cap.has_value() || *cap == 0 || held > *cap || rewards.sealAmount > *cap - held)
        {
            return QuestOutcomeRefusal::SealCap;
        }
        if (!addCurrency(sealItem, rewards.sealAmount))
        {
            return QuestOutcomeRefusal::InventoryFull;
        }
    }
    for (const auto& item : rewards.items)
    {
        if (item.itemId == 0 || item.quantity == 0 || item.packageId != kCharacterItemPackageNormal ||
            (item.unique && item.quantity != 1))
        {
            return QuestOutcomeRefusal::UnsupportedReward;
        }
        for (const auto& package : character.itemPackages)
        {
            if (item.unique && std::any_of(package.items.begin(), package.items.end(), [&](const auto& held)
                                           {
                                               return held.itemId == item.itemId;
                                           }))
            {
                return QuestOutcomeRefusal::DuplicateRewardItem;
            }
        }
        InventoryOperation operation;
        operation.packageId = item.packageId;
        operation.itemId    = item.itemId;
        operation.quantity  = item.quantity;
        operation.quality   = 1;
        operation.maxStack  = item.maxStack;
        operation.isRare    = item.unique;
        operations.push_back(operation);
    }
    if (!operations.empty())
    {
        InventoryOperationResult transaction =
            ApplyInventoryOperations(pending.character, pending.character.id, operations);
        if (!transaction.Succeeded())
        {
            return QuestOutcomeRefusal::InventoryFull;
        }
        for (const ConsumedItemDemand& demand : demands)
        {
            if (heldNormalQuality(character, demand.packageId, demand.itemId) -
                    heldNormalQuality(pending.character, demand.packageId, demand.itemId) !=
                demand.quantity)
            {
                return QuestOutcomeRefusal::MissingConsumedItem;
            }
        }
        for (ItemChange& operation : transaction.stateChanges)
        {
            operation.guardItemIdentity =
                (operation.kind == ItemChangeKind::RemoveItem ||
                 operation.kind == ItemChangeKind::UpdateItemQuantity) &&
                std::any_of(demands.begin(), demands.end(), [&operation](const ConsumedItemDemand& demand)
                            {
                                return demand.packageId == operation.packageId && demand.itemId == operation.item.itemId;
                            });
        }
        pending.itemChanges     = std::move(transaction.stateChanges);
        pending.itemClientSends = std::move(transaction.clientSends);
    }

    if (rewards.exp != 0)
    {
        PendingPlayerExperience experience;
        if (PreparePlayerExperience(pending.character, rewards.exp, growth, true, experience) !=
            PlayerExperienceError::None)
        {
            return QuestOutcomeRefusal::ExperienceUnavailable;
        }
        pending.character.classExperience = experience.progress.experience;
        pending.character.classLevels     = experience.progress.levels;
        experience.reward                 = true;
        pending.experience                = std::move(experience);
    }
    return QuestOutcomeRefusal::None;
}

CharacterTransactionResult SaveQuestOutcome(
    const PendingQuestOutcome& pending,
    const std::uint32_t        nowUtc)
{
    return RunCharacterTransaction(
        pending.characterId,
        [&]() -> CharacterSaveResult
        {
            bool                active = false;
            CharacterSaveResult step   = LockScenarioQuestInCurrentTransaction(pending.characterId, pending.questId, active);
            if (!step.Succeeded())
            {
                return step;
            }
            if (pending.alreadyCompleted)
            {
                auto rows = db::PreparedStmt("SELECT quest_id FROM chara_quest_completed WHERE character_id = ? AND quest_id = ? FOR UPDATE",
                                             pending.characterId,
                                             pending.questId);
                if (!rows || !rows->Next() || active)
                {
                    return settlementFailure(CharacterRepositoryError::InvalidRow, "completed exchange eligibility changed");
                }
            }
            else if (!active)
            {
                return settlementFailure(CharacterRepositoryError::NotFound, "quest outcome found no active quest");
            }

            if (!pending.alreadyCompleted)
            {
                std::optional<std::int32_t> prog;
                step = ReadQuestVarInCurrentTransaction(pending.characterId, pending.progVarName, nowUtc, prog);
                if (!step.Succeeded())
                {
                    return step;
                }
                if (prog.value_or(0) != pending.progFrom)
                {
                    return settlementFailure(CharacterRepositoryError::InvalidRow, "quest outcome progress changed");
                }
                std::optional<std::int32_t> marker;
                step = ReadQuestVarInCurrentTransaction(pending.characterId, pending.markerVarName, nowUtc, marker);
                if (!step.Succeeded())
                {
                    return step;
                }
                if ((marker.value_or(0) != 0) != pending.milestoneAlreadySaved)
                {
                    return settlementFailure(CharacterRepositoryError::InvalidRow, "quest outcome milestone changed");
                }
            }

            for (const auto& change : pending.itemChanges)
            {
                if (change.kind != ItemChangeKind::AddItem || change.packageId != kCharacterItemPackageNormal)
                {
                    continue;
                }
                static_assert(kCharacterLoadedItemPackages.size() == 6);
                auto owned = db::PreparedStmt(
                    "SELECT item.id FROM chara_inventory AS inventory INNER JOIN item_instances AS item ON item.id = inventory.item_instance_id WHERE inventory.character_id = ? AND item.item_id = ? AND inventory.item_package IN (?, ?, ?, ?, ?, ?) FOR UPDATE",
                    pending.characterId,
                    change.item.itemId,
                    kCharacterLoadedItemPackages[0],
                    kCharacterLoadedItemPackages[1],
                    kCharacterLoadedItemPackages[2],
                    kCharacterLoadedItemPackages[3],
                    kCharacterLoadedItemPackages[4],
                    kCharacterLoadedItemPackages[5]);
                if (!owned)
                {
                    return settlementFailure(CharacterRepositoryError::QueryFailed, "quest reward ownership unavailable");
                }
                // Compare the ownership before state, allowing normal rewards already held.
                // A unique reward's before state remains empty after preparation rejects duplicates.
                std::vector<std::uint64_t> expected;
                for (const auto& package : pending.character.itemPackages)
                {
                    for (const auto& item : package.items)
                    {
                        if (item.itemId == change.item.itemId &&
                            std::none_of(pending.itemChanges.begin(), pending.itemChanges.end(), [&](const auto& added)
                                         {
                                             return added.kind == ItemChangeKind::AddItem &&
                                                    added.item.serverItemId == item.serverItemId;
                                         }))
                        {
                            expected.push_back(item.serverItemId);
                        }
                    }
                }
                for (const auto& removed : pending.itemChanges)
                {
                    if (removed.kind == ItemChangeKind::RemoveItem && removed.item.itemId == change.item.itemId)
                    {
                        expected.push_back(removed.item.serverItemId);
                    }
                }
                std::vector<std::uint64_t> actual;
                while (owned->Next())
                {
                    actual.push_back(owned->Get<std::uint64_t>("id"));
                }
                std::sort(expected.begin(), expected.end());
                std::sort(actual.begin(), actual.end());
                if (actual != expected)
                {
                    return settlementFailure(CharacterRepositoryError::InvalidRow, "quest reward ownership changed");
                }
            }

            std::uint64_t rows = 0;
            if (!pending.itemChanges.empty())
            {
                step = WriteItemChangesInCurrentTransaction(pending.characterId, pending.itemChanges);
                if (!step.Succeeded())
                {
                    return step;
                }
                rows += step.rowsAffected;
            }
            if (pending.experience.has_value())
            {
                step = SaveExperienceProgressInCurrentTransaction(
                    std::span{ &pending.experience->progress, std::size_t{ 1 } });
                if (!step.Succeeded())
                {
                    return step;
                }
                rows += step.rowsAffected;
            }
            if (pending.alreadyCompleted)
            {
                return { CharacterRepositoryError::None, {}, rows };
            }
            step = CompleteScenarioQuestInCurrentTransaction(pending.characterId, pending.questId);
            if (!step.Succeeded())
            {
                return step;
            }
            rows += step.rowsAffected;

            GenericVarTransactionContext context{ true, false };
            const GenericVarResult       cleared = ApplyGenericCharacterVar(
                pending.characterId, pending.varPrefix, GenericVarOperation::ClearPrefix, 0, 0, &context);
            if (!cleared.Pending())
            {
                return settlementFailure(CharacterRepositoryError::QueryFailed, "quest outcome var cleanup failed");
            }
            return { CharacterRepositoryError::None, {}, rows + cleared.rowsAffected };
        });
}

CharacterTransactionResult SaveQuestAcceptance(
    CharacterCore&                     copy,
    const CharacterScenarioQuest&      quest,
    const std::optional<std::uint32_t> recruitCompany)
{
    CharacterCore              working = copy;
    CharacterTransactionResult result  = RunCharacterTransaction(
        copy.id,
        [&]() -> CharacterSaveResult
        {
            working                    = copy;
            bool                active = false;
            CharacterSaveResult step   = LockScenarioQuestInCurrentTransaction(copy.id, quest.questId, active);
            if (!step.Succeeded())
            {
                return step;
            }
            if (active)
            {
                return settlementFailure(CharacterRepositoryError::InvalidRow, "quest acceptance found an active quest");
            }
            step = SaveScenarioQuest(copy.id, quest);
            if (!step.Succeeded())
            {
                return step;
            }
            std::uint64_t rows = step.rowsAffected;

            GenericVarTransactionContext context{ true, false };
            const GenericVarResult       cleared = ApplyGenericCharacterVar(
                copy.id, BuildQuestVarPrefix(quest.questId), GenericVarOperation::ClearPrefix, 0, 0, &context);
            if (!cleared.Pending())
            {
                return settlementFailure(CharacterRepositoryError::QueryFailed, "quest acceptance var cleanup failed");
            }
            rows += cleared.rowsAffected;

            if (recruitCompany.has_value())
            {
                bool changed = false;
                step         = InductGrandCompanyRecruitInCurrentTransaction(working, *recruitCompany, changed);
                if (!step.Succeeded())
                {
                    return step;
                }
                rows += step.rowsAffected;
            }
            return { CharacterRepositoryError::None, {}, rows };
        });
    if (result.outcome == InventorySaveResult::Saved)
    {
        copy.gcRankLimsa    = working.gcRankLimsa;
        copy.gcRankGridania = working.gcRankGridania;
        copy.gcRankUldah    = working.gcRankUldah;
    }
    return result;
}

} // namespace bahamut::map
