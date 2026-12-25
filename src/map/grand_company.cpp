#include "grand_company.h"

#include "db/database.h"
#include "inventory/item_package.h"
#include "parameter_data.h"
#include "quest_journal.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

// These quest scripts contain identity headers only. Completion rows cannot enable unauthored duties.
// The last duty of a step follows the seal payment and grants the rank, so it
// must do that before it is marked authored. Earlier ones come before payment.
constexpr std::array<std::array<GrandCompanyPromotionDuty, 1>, 3> kPettyOfficerDuties = { {
    { { { 111428U, false } } },
    { { { 111628U, false } } },
    { { { 111828U, false } } },
} };
constexpr std::array<std::array<GrandCompanyPromotionDuty, 2>, 3> kOfficerDuties      = { {
    { { { 111432U, false }, { 111434U, false } } },
    { { { 111632U, false }, { 111634U, false } } },
    { { { 111832U, false }, { 111834U, false } } },
} };

// Medal key items per company for ranks 17 and 27.
constexpr std::array<std::array<std::uint32_t, 2>, 3> kPromotionMedals = { {
    { 2001009U, 2001028U },
    { 2001010U, 2001029U },
    { 2001011U, 2001030U },
} };

bool allPlayable(std::span<const GrandCompanyPromotionDuty> duties)
{
    return std::all_of(duties.begin(), duties.end(), [](const auto& duty)
                       {
                           return duty.authored;
                       });
}

std::span<const GrandCompanyPromotionDuty> prerequisitesOf(std::span<const GrandCompanyPromotionDuty> duties)
{
    return duties.empty() ? duties : duties.first(duties.size() - 1U);
}

bool holdsKeyItem(const CharacterCore& character, std::uint32_t itemId)
{
    const auto* package = FindCharacterItemPackage(character, kCharacterItemPackageKeyItems);
    return package != nullptr && std::any_of(package->items.begin(), package->items.end(), [itemId](const auto& item)
                                             {
                                                 return item.itemId == itemId && item.quantity != 0U;
                                             });
}

void setRank(CharacterCore& character, std::uint32_t company, std::uint32_t rank)
{
    auto& value = company == 1U ? character.gcRankLimsa : company == 2U ? character.gcRankGridania
                                                                        : character.gcRankUldah;
    value       = static_cast<std::uint8_t>(rank);
}

CharacterSaveResult refuse(GrandCompanyProgressResult& result, GrandCompanyProgressError error)
{
    result.error = error;
    return { CharacterRepositoryError::InvalidRow, {}, 0 };
}

CharacterSaveResult readGrandCompany(CharacterCore& copy)
{
    auto rows = db::PreparedStmt(std::string(kLoadGrandCompanyForUpdateSql), copy.id);
    if (!rows)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "read grand company failed" }, 0 };
    }
    if (!rows->Next())
    {
        return { CharacterRepositoryError::NotFound, {}, 0 };
    }
    copy.gcCurrent      = rows->Get<std::uint8_t>("gc_current");
    copy.gcRankLimsa    = rows->Get<std::uint8_t>("gc_limsa_rank");
    copy.gcRankGridania = rows->Get<std::uint8_t>("gc_gridania_rank");
    copy.gcRankUldah    = rows->Get<std::uint8_t>("gc_uldah_rank");
    return {};
}

CharacterSaveResult revalidatePrerequisitesInCurrentTransaction(
    const CharacterCore& character, std::span<const GrandCompanyPromotionDuty> duties, GrandCompanyProgressResult& result)
{
    for (const auto& duty : prerequisitesOf(duties))
    {
        auto rows = db::PreparedStmt(
            "SELECT quest_id FROM chara_quest_completed WHERE character_id = ? AND quest_id = ? FOR UPDATE",
            character.id,
            duty.questId);
        if (!rows)
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "read grand company duty failed" }, 0 };
        }
        if (!rows->Next())
        {
            return refuse(result, GrandCompanyProgressError::PrerequisiteIncomplete);
        }
    }
    return {};
}

void applyGrandCompany(CharacterCore& live, const CharacterCore& copy)
{
    live.gcCurrent      = copy.gcCurrent;
    live.gcRankLimsa    = copy.gcRankLimsa;
    live.gcRankGridania = copy.gcRankGridania;
    live.gcRankUldah    = copy.gcRankUldah;
}

void finishResult(GrandCompanyProgressResult& result)
{
    if (result.transaction.outcome != InventorySaveResult::Saved && result.error == GrandCompanyProgressError::None)
    {
        result.error = GrandCompanyProgressError::PersistenceFailed;
    }
}

} // namespace

std::optional<GrandCompanyPromotionStep> GrandCompanyNextPromotion(std::uint32_t rank)
{
    for (const auto& step : kGrandCompanyPromotionSteps)
    {
        if (step.rank == rank)
        {
            return step;
        }
    }
    return std::nullopt;
}

std::span<const GrandCompanyPromotionDuty> GrandCompanyPromotionDuties(std::uint32_t company, std::uint32_t rank)
{
    if (company >= 1U && company <= 3U)
    {
        if (rank == 17U)
        {
            return kPettyOfficerDuties[company - 1U];
        }
        if (rank == 27U)
        {
            return kOfficerDuties[company - 1U];
        }
    }
    return {};
}

std::uint32_t GrandCompanyPromotionMedal(std::uint32_t company, std::uint32_t rank)
{
    if (company < 1U || company > 3U || (rank != 17U && rank != 27U))
    {
        return 0U;
    }
    return kPromotionMedals[company - 1U][rank == 17U ? 0U : 1U];
}

std::uint32_t GrandCompanyRank(const CharacterCore& character, std::uint32_t company)
{
    return company == 1U ? character.gcRankLimsa : company == 2U ? character.gcRankGridania
                                               : company == 3U   ? character.gcRankUldah
                                                                 : 0U;
}

std::uint64_t GrandCompanySealBalance(const CharacterCore& character, std::uint32_t company)
{
    const auto    itemId  = GrandCompanySealItemId(company);
    const auto*   package = FindCharacterItemPackage(character, kCharacterItemPackageCurrencyCrystals);
    std::uint64_t balance = 0;
    if (itemId && package)
    {
        for (const auto& item : package->items)
        {
            if (item.itemId == *itemId && item.quality == 1U && !item.dealing)
            {
                balance += item.quantity;
            }
        }
    }
    return balance;
}

GrandCompanyPromotionQuote QuoteGrandCompanyPromotion(const CharacterCore& character, std::uint32_t company)
{
    return QuoteGrandCompanyPromotion(character, company, GrandCompanyPromotionDuties(company, GrandCompanyRank(character, company)));
}

GrandCompanyPromotionQuote QuoteGrandCompanyPromotion(
    const CharacterCore& character, std::uint32_t company, std::span<const GrandCompanyPromotionDuty> duties)
{
    GrandCompanyPromotionQuote quote;
    quote.company   = company;
    const auto item = GrandCompanySealItemId(company);
    if (!item)
    {
        quote.error = GrandCompanyProgressError::InvalidCompany;
        return quote;
    }
    quote.rank        = GrandCompanyRank(character, company);
    quote.sealItemId  = *item;
    quote.sealBalance = GrandCompanySealBalance(character, company);
    if (character.gcCurrent != company)
    {
        quote.error = GrandCompanyProgressError::StaleState;
        return quote;
    }
    const auto step = GrandCompanyNextPromotion(quote.rank);
    if (!step)
    {
        quote.error = GrandCompanyProgressError::NotPromotable;
        return quote;
    }
    quote.nextRank    = step->nextRank;
    quote.sealCost    = step->sealCost;
    quote.medalItemId = GrandCompanyPromotionMedal(company, quote.rank);
    // Paid already: the duty is outstanding and nothing more is charged.
    if (quote.medalItemId != 0U && holdsKeyItem(character, quote.medalItemId))
    {
        quote.error = GrandCompanyProgressError::DutyIncomplete;
        return quote;
    }
    const auto prerequisites  = prerequisitesOf(duties);
    quote.prerequisiteMissing = !std::all_of(prerequisites.begin(), prerequisites.end(), [&](const auto& duty)
                                             {
                                                 return duty.authored && std::find(character.completedQuests.begin(), character.completedQuests.end(), duty.questId) != character.completedQuests.end();
                                             });
    if (!allPlayable(duties))
    {
        quote.error = GrandCompanyProgressError::DutyIncomplete;
    }
    else if (quote.prerequisiteMissing)
    {
        quote.error = GrandCompanyProgressError::PrerequisiteIncomplete;
    }
    else if (!quote.Affordable())
    {
        quote.error = GrandCompanyProgressError::InsufficientSeals;
    }
    return quote;
}

GrandCompanyProgressResult PromoteCharacterGrandCompany(CharacterCore& character, std::uint32_t expectedCompany, std::uint32_t expectedRank)
{
    return PromoteCharacterGrandCompany(character, expectedCompany, expectedRank, GrandCompanyPromotionDuties(expectedCompany, expectedRank));
}

GrandCompanyProgressResult PromoteCharacterGrandCompany(
    CharacterCore& character, std::uint32_t expectedCompany, std::uint32_t expectedRank, std::span<const GrandCompanyPromotionDuty> duties)
{
    GrandCompanyProgressResult result;
    const auto                 quote = QuoteGrandCompanyPromotion(character, expectedCompany, duties);
    if (!quote.Succeeded() || quote.rank != expectedRank)
    {
        result.error = quote.Succeeded() ? GrandCompanyProgressError::StaleState : quote.error;
        return result;
    }
    CharacterCore            copy = character;
    InventoryOperationResult inventory;
    const auto               work = [&]() -> CharacterSaveResult
    {
        auto saved = readGrandCompany(copy);
        if (!saved.Succeeded())
        {
            return saved;
        }
        if (copy.gcCurrent != expectedCompany || GrandCompanyRank(copy, expectedCompany) != expectedRank)
        {
            return refuse(result, GrandCompanyProgressError::StaleState);
        }
        const auto current = QuoteGrandCompanyPromotion(copy, expectedCompany, duties);
        if (!current.Succeeded())
        {
            return refuse(result, current.error);
        }
        saved = revalidatePrerequisitesInCurrentTransaction(copy, duties, result);
        if (!saved.Succeeded())
        {
            return saved;
        }
        InventoryOperation debit;
        debit.kind      = InventoryOperationKind::RemoveItem;
        debit.packageId = kCharacterItemPackageCurrencyCrystals;
        debit.itemId    = current.sealItemId;
        debit.quantity  = current.sealCost;
        debit.quality   = 1U;
        std::vector<InventoryOperation> operations{ debit };
        if (current.medalItemId != 0U)
        {
            InventoryOperation medal;
            medal.kind        = InventoryOperationKind::AddItem;
            medal.packageId   = kCharacterItemPackageKeyItems;
            medal.itemId      = current.medalItemId;
            medal.quantity    = 1U;
            medal.quality     = 1U;
            medal.maxStack    = 1U;
            medal.isRare      = true;
            medal.isExclusive = true;
            operations.push_back(medal);
        }
        inventory = ApplyInventoryOperations(copy, character.id, operations);
        if (!inventory.Succeeded() ||
            GrandCompanySealBalance(copy, expectedCompany) + current.sealCost != current.sealBalance)
        {
            return refuse(result, GrandCompanyProgressError::InsufficientSeals);
        }
        for (ItemChange& change : inventory.stateChanges)
        {
            change.guardItemIdentity = true;
        }
        saved = WriteItemChangesInCurrentTransaction(character.id, inventory.stateChanges);
        if (!saved.Succeeded() || current.medalItemId != 0U)
        {
            return saved;
        }
        const auto rankSaved = WriteGrandCompanyRankInCurrentTransaction(character.id, expectedCompany, expectedCompany, expectedRank, current.nextRank);
        if (!rankSaved.Succeeded())
        {
            return rankSaved;
        }
        saved.rowsAffected += rankSaved.rowsAffected;
        setRank(copy, expectedCompany, current.nextRank);
        return saved;
    };
    result.transaction = RunCharacterTransaction(character.id, work);
    finishResult(result);
    if (result.Succeeded())
    {
        applyGrandCompany(character, copy);
        character.itemPackages                   = std::move(copy.itemPackages);
        character.nextGeneratedServerItemIdFloor = std::max(character.nextGeneratedServerItemIdFloor, copy.nextGeneratedServerItemIdFloor);
        result.rank                              = GrandCompanyRank(character, expectedCompany);
        result.sealBalance                       = GrandCompanySealBalance(character, expectedCompany);
        result.inventory                         = std::move(inventory);
    }
    return result;
}

GrandCompanyProgressResult EnlistCharacterGrandCompany(CharacterCore& character, std::uint32_t company)
{
    GrandCompanyProgressResult result;
    if (company < 1U || company > 3U)
    {
        result.error = GrandCompanyProgressError::InvalidCompany;
        return result;
    }
    if (character.gcCurrent != 0U)
    {
        result.error = GrandCompanyProgressError::AlreadyEnlisted;
        return result;
    }
    const auto expectedRank = GrandCompanyRank(character, company);
    if (expectedRank != 0U && expectedRank != 127U)
    {
        result.error = GrandCompanyProgressError::StaleState;
        return result;
    }
    CharacterCore copy = character;
    const auto    work = [&]() -> CharacterSaveResult
    {
        const auto saved = readGrandCompany(copy);
        if (!saved.Succeeded())
        {
            return saved;
        }
        if (copy.gcCurrent != 0U || GrandCompanyRank(copy, company) != expectedRank)
        {
            return refuse(result, GrandCompanyProgressError::StaleState);
        }
        return WriteGrandCompanyRankInCurrentTransaction(character.id, 0U, company, expectedRank, kGrandCompanyInitialRank);
    };
    result.transaction = RunCharacterTransaction(character.id, work);
    finishResult(result);
    if (result.Succeeded())
    {
        copy.gcCurrent = static_cast<std::uint8_t>(company);
        setRank(copy, company, kGrandCompanyInitialRank);
        applyGrandCompany(character, copy);
        result.rank        = kGrandCompanyInitialRank;
        result.sealBalance = GrandCompanySealBalance(character, company);
    }
    return result;
}

std::uint32_t GrandCompanyEnlistmentQuest(std::uint32_t company)
{
    constexpr std::array<std::uint32_t, 3> quests{ 111407U, 111607U, 111807U };
    return company >= 1U && company <= quests.size() ? quests[company - 1U] : 0U;
}

namespace
{

GrandCompanyProgressError enlistmentEligibility(const CharacterCore& character, std::uint32_t company)
{
    if (GrandCompanyEnlistmentQuest(company) == 0U)
    {
        return GrandCompanyProgressError::InvalidCompany;
    }
    if (character.gcCurrent != 0U)
    {
        return GrandCompanyProgressError::AlreadyEnlisted;
    }
    const auto rank = GrandCompanyRank(character, company);
    if (rank != 0U && rank != 127U)
    {
        return GrandCompanyProgressError::StaleState;
    }
    // xivl-captures:sources/lodestone-manual/objects/pages/grand-company-guide.md (Official Enlistment).
    const auto classId = character.parameters.mainSkill;
    if (!IsCombatDisciplineClass(classId) || character.classLevels.GetLevelForClassId(classId).value_or(0U) < 25U)
    {
        return GrandCompanyProgressError::PrerequisiteIncomplete;
    }
    // data/quests.yaml: Com0l7, Com0g7 and Com0u7 also require their company's sixth quest.
    const auto questId = GrandCompanyEnlistmentQuest(company);
    for (const auto prerequisite : { 111405U, 111605U, 111805U, questId - 1U })
    {
        if (std::find(character.completedQuests.begin(), character.completedQuests.end(), prerequisite) == character.completedQuests.end())
        {
            return GrandCompanyProgressError::PrerequisiteIncomplete;
        }
    }
    return std::find(character.completedQuests.begin(), character.completedQuests.end(), questId) == character.completedQuests.end()
               ? GrandCompanyProgressError::None
               : GrandCompanyProgressError::StaleState;
}

} // namespace

GrandCompanyProgressError PrepareGrandCompanyEnlistment(
    const CharacterCore& character, std::uint32_t company, const LevelGrowth* growth, const QuestRewardStackLimit& stackLimit, std::uint32_t nowUtc, PendingQuestOutcome& pending, CharacterScenarioQuest& quest)
{
    const auto eligibility = enlistmentEligibility(character, company);
    if (eligibility != GrandCompanyProgressError::None)
    {
        return eligibility;
    }
    CharacterCore copy    = character;
    const auto    questId = GrandCompanyEnlistmentQuest(company);
    const auto    active  = std::find_if(copy.scenarioQuests.begin(), copy.scenarioQuests.end(), [questId](const auto& row)
                                         {
                                         return (row.questId & kCharacterScenarioQuestIdMask) == questId;
                                         });
    if (active != copy.scenarioQuests.end())
    {
        quest = *active;
        if (quest.currentPhase != 0U)
        {
            return GrandCompanyProgressError::StaleState;
        }
    }
    else
    {
        quest         = {};
        quest.questId = questId;
        for (; quest.slot < 16U; ++quest.slot)
        {
            if (std::none_of(copy.scenarioQuests.begin(), copy.scenarioQuests.end(), [&quest](const auto& row)
                             {
                                 return row.slot == quest.slot;
                             }))
            {
                break;
            }
        }
        if (quest.slot == 16U)
        {
            return GrandCompanyProgressError::RewardUnavailable;
        }
        copy.scenarioQuests.push_back(quest);
    }
    copy.gcCurrent = static_cast<std::uint8_t>(company);
    setRank(copy, company, kGrandCompanyInitialRank);
    QuestOutcomeRequest request;
    request.questId   = questId;
    request.milestone = "completion:event";
    // xivl-client-data:docs/grand-company-reward-rows.md (111407/111607/111807).
    // xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (same quest IDs).
    request.rewards    = { 1080U, 0U, company, 1000U, {} };
    const auto refusal = PrepareQuestOutcome(copy, request, growth, stackLimit, nowUtc, pending);
    if (refusal != QuestOutcomeRefusal::None || pending.milestoneAlreadySaved)
    {
        return refusal == QuestOutcomeRefusal::ProgressChanged || pending.milestoneAlreadySaved
                   ? GrandCompanyProgressError::StaleState
                   : GrandCompanyProgressError::RewardUnavailable;
    }
    for (auto& change : pending.itemChanges)
    {
        change.guardItemIdentity = true;
    }
    return GrandCompanyProgressError::None;
}

GrandCompanyProgressResult EnlistCharacterGrandCompany(
    CharacterCore& character, std::uint32_t company, const PendingQuestOutcome& pending, const CharacterScenarioQuest& quest, std::uint32_t nowUtc)
{
    GrandCompanyProgressResult result;
    result.error = enlistmentEligibility(character, company);
    if (result.error != GrandCompanyProgressError::None)
    {
        return result;
    }
    if (pending.characterId != character.id || pending.questId != GrandCompanyEnlistmentQuest(company) ||
        quest.questId != pending.questId || pending.milestoneAlreadySaved || !pending.experience)
    {
        result.error = GrandCompanyProgressError::StaleState;
        return result;
    }
    CharacterCore copy = pending.character;
    const auto    work = [&]() -> CharacterSaveResult
    {
        // The character lock taken by RunCharacterTransaction also serializes quest and inventory writers.
        const auto loaded = LoadCharacterCore(character.id);
        if (!loaded.Succeeded())
        {
            return { CharacterRepositoryError::QueryFailed, {}, 0 };
        }
        const auto& saved       = *loaded.character;
        const auto  eligibility = enlistmentEligibility(saved, company);
        if (eligibility != GrandCompanyProgressError::None)
        {
            return refuse(result, eligibility);
        }
        if (GrandCompanyRank(saved, company) != GrandCompanyRank(character, company) ||
            GrandCompanySealBalance(saved, company) != GrandCompanySealBalance(character, company) ||
            saved.parameters.mainSkill != character.parameters.mainSkill)
        {
            return refuse(result, GrandCompanyProgressError::StaleState);
        }
        for (std::uint16_t classId = 0; classId <= UINT8_MAX; ++classId)
        {
            const auto id = ClassIdFromValue(classId);
            if (saved.classExperience.GetExperienceForClassId(id) != character.classExperience.GetExperienceForClassId(id) ||
                saved.classLevels.GetLevelForClassId(id) != character.classLevels.GetLevelForClassId(id))
            {
                return refuse(result, GrandCompanyProgressError::StaleState);
            }
        }
        const auto active         = std::find_if(saved.scenarioQuests.begin(), saved.scenarioQuests.end(), [&quest](const auto& row)
                                                 {
                                             return (row.questId & kCharacterScenarioQuestIdMask) == quest.questId;
                                                 });
        const bool expectedActive = std::any_of(character.scenarioQuests.begin(), character.scenarioQuests.end(), [&quest](const auto& row)
                                                {
                                                    return (row.questId & kCharacterScenarioQuestIdMask) == quest.questId;
                                                });
        if (expectedActive != (active != saved.scenarioQuests.end()) ||
            (expectedActive && (active->slot != quest.slot || active->currentPhase != quest.currentPhase)) ||
            (!expectedActive && std::any_of(saved.scenarioQuests.begin(), saved.scenarioQuests.end(), [&quest](const auto& row)
                                            {
                                                return row.slot == quest.slot;
                                            })))
        {
            return refuse(result, GrandCompanyProgressError::StaleState);
        }
        for (const auto& name : { pending.progVarName, pending.markerVarName })
        {
            std::optional<std::int32_t> value;
            const auto                  read = ReadQuestVarInCurrentTransaction(character.id, name, nowUtc, value);
            if (!read.Succeeded())
            {
                return read;
            }
            if (value.value_or(0) != 0)
            {
                return refuse(result, GrandCompanyProgressError::StaleState);
            }
        }
        auto step = WriteGrandCompanyRankInCurrentTransaction(character.id, 0U, company, GrandCompanyRank(character, company), kGrandCompanyInitialRank);
        if (!step.Succeeded())
        {
            return step;
        }
        applyGrandCompany(copy, saved);
        copy.gcCurrent = static_cast<std::uint8_t>(company);
        setRank(copy, company, kGrandCompanyInitialRank);
        step = WriteItemChangesInCurrentTransaction(character.id, pending.itemChanges);
        if (!step.Succeeded())
        {
            return step;
        }
        step = SaveExperienceProgressInCurrentTransaction(std::span{ &pending.experience->progress, std::size_t{ 1 } });
        if (!step.Succeeded())
        {
            return step;
        }
        if (!expectedActive)
        {
            step = SaveScenarioQuest(character.id, quest);
            if (!step.Succeeded())
            {
                return step;
            }
        }
        step = CompleteScenarioQuestInCurrentTransaction(character.id, quest.questId);
        if (!step.Succeeded())
        {
            return step;
        }
        GenericVarTransactionContext context{ true, false };
        const auto                   cleared = ApplyGenericCharacterVar(character.id, pending.varPrefix, GenericVarOperation::ClearPrefix, 0, 0, &context);
        return cleared.Pending() ? step : CharacterSaveResult{ CharacterRepositoryError::QueryFailed, {}, 0 };
    };
    result.transaction = RunCharacterTransaction(character.id, work);
    finishResult(result);
    if (result.Succeeded())
    {
        applyGrandCompany(character, copy);
        character.itemPackages                   = std::move(copy.itemPackages);
        character.nextGeneratedServerItemIdFloor = std::max(character.nextGeneratedServerItemIdFloor, copy.nextGeneratedServerItemIdFloor);
        character.classExperience                = copy.classExperience;
        character.classLevels                    = copy.classLevels;
        std::erase_if(character.scenarioQuests, [&quest](const auto& row)
                      {
                          return (row.questId & kCharacterScenarioQuestIdMask) == quest.questId;
                      });
        character.completedQuests.push_back(quest.questId);
        std::erase_if(character.vars, [&pending](const auto& var)
                      {
                          return var.name.starts_with(pending.varPrefix);
                      });
        result.rank        = kGrandCompanyInitialRank;
        result.sealBalance = GrandCompanySealBalance(character, company);
    }
    return result;
}

std::string GrandCompanySupplyCountName(std::uint32_t company, std::uint32_t category, std::uint32_t listSlot)
{
    return "gcSupply." + std::to_string(company) + "." + std::to_string(category) + "." + std::to_string(listSlot);
}

GrandCompanySupplyResult DeliverGrandCompanySupply(
    CharacterCore& character, const GrandCompanySupplyRequest& request, std::uint32_t nowUtc, std::uint32_t resetUtc)
{
    GrandCompanySupplyResult result;
    const auto               sealItem = GrandCompanySealItemId(request.company);
    if (!sealItem || request.category < 1U || request.category > 2U || request.listSlot < 1U || request.listSlot > 4U ||
        request.itemId == 0U || request.seals == 0U || request.highSeals == 0U || request.cap == 0U ||
        request.quantity == 0U || resetUtc <= nowUtc)
    {
        result.error = GrandCompanyProgressError::InvalidCompany;
        return result;
    }
    const auto               name = GrandCompanySupplyCountName(request.company, request.category, request.listSlot);
    CharacterCore            copy = character;
    InventoryOperationResult inventory;
    const auto               work = [&]() -> CharacterSaveResult
    {
        const auto refuseSupply = [&](GrandCompanyProgressError error) -> CharacterSaveResult
        {
            result.error = error;
            return { CharacterRepositoryError::InvalidRow, {}, 0 };
        };
        auto saved = readGrandCompany(copy);
        if (!saved.Succeeded())
        {
            return saved;
        }
        if (copy.gcCurrent != request.company)
        {
            return refuseSupply(GrandCompanyProgressError::StaleState);
        }
        std::optional<std::int32_t> stored;
        saved = ReadQuestVarInCurrentTransaction(character.id, name, nowUtc, stored);
        if (!saved.Succeeded())
        {
            return saved;
        }
        const auto delivered = static_cast<std::uint32_t>(std::max(stored.value_or(0), 0));
        result.delivered     = delivered;
        if (delivered >= request.cap)
        {
            return refuseSupply(GrandCompanyProgressError::QuotaFilled);
        }

        const auto* package = FindCharacterItemPackage(copy, kCharacterItemPackageNormal);
        if (package == nullptr || request.packageSlot >= package->items.size())
        {
            return refuseSupply(GrandCompanyProgressError::ItemUnavailable);
        }
        const CharacterInventoryItem item     = package->items[request.packageSlot];
        const bool                   equipped = std::any_of(copy.activeEquipment.entries.begin(), copy.activeEquipment.entries.end(), [&item](const auto& entry)
                                                            {
                                              return entry.serverItemId == item.serverItemId;
                                                            });
        if (item.itemId != request.itemId || item.serverItemId == 0U || item.quantity < request.quantity ||
            item.dealing || equipped)
        {
            return refuseSupply(GrandCompanyProgressError::ItemUnavailable);
        }

        const std::uint32_t quantity = std::min(request.quantity, request.cap - delivered);
        const std::uint64_t paid     = std::uint64_t{ quantity } * (item.quality > 1U ? request.highSeals : request.seals);
        const auto          sealCap  = GrandCompanySealCap(GrandCompanyRank(copy, request.company));
        const std::uint64_t balance  = GrandCompanySealBalance(copy, request.company);
        if (!sealCap || balance > *sealCap || paid > *sealCap - balance)
        {
            return refuseSupply(GrandCompanyProgressError::SealCapExceeded);
        }

        std::array<InventoryOperation, 2> operations;
        operations[0].kind         = InventoryOperationKind::RemoveItemAtSlot;
        operations[0].packageId    = kCharacterItemPackageNormal;
        operations[0].slot         = static_cast<std::uint16_t>(request.packageSlot);
        operations[0].serverItemId = item.serverItemId;
        operations[0].itemId       = item.itemId;
        operations[0].quantity     = quantity;
        operations[0].quality      = item.quality;
        operations[1].kind         = InventoryOperationKind::AddItem;
        operations[1].packageId    = kCharacterItemPackageCurrencyCrystals;
        operations[1].itemId       = *sealItem;
        operations[1].quantity     = static_cast<std::uint32_t>(paid);
        operations[1].quality      = 1U;
        inventory                  = ApplyInventoryOperations(copy, character.id, operations);
        if (!inventory.Succeeded() || GrandCompanySealBalance(copy, request.company) != balance + paid)
        {
            return refuseSupply(GrandCompanyProgressError::RewardUnavailable);
        }
        for (ItemChange& change : inventory.stateChanges)
        {
            change.guardItemIdentity = true;
            // Another class's loadout may still name a stack that leaves whole.
            if (change.kind == ItemChangeKind::RemoveItem)
            {
                change.unlinkEquipmentReferences = true;
            }
        }
        saved = WriteItemChangesInCurrentTransaction(character.id, inventory.stateChanges);
        if (!saved.Succeeded())
        {
            return saved;
        }
        GenericVarTransactionContext context{ true, false };
        const auto                   counted = ApplyGenericCharacterVar(
            character.id, name, GenericVarOperation::Set, static_cast<std::int32_t>(delivered + quantity), resetUtc, &context);
        if (!counted.Pending())
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "save supply count failed" }, 0 };
        }
        result.quantity  = quantity;
        result.delivered = delivered + quantity;
        result.sealsPaid = static_cast<std::uint32_t>(paid);
        return saved;
    };
    result.transaction = RunCharacterTransaction(character.id, work);
    if (result.transaction.outcome != InventorySaveResult::Saved && result.error == GrandCompanyProgressError::None)
    {
        result.error = GrandCompanyProgressError::PersistenceFailed;
    }
    if (!result.Succeeded())
    {
        result.quantity  = 0U;
        result.sealsPaid = 0U;
        return result;
    }
    character.itemPackages                   = std::move(copy.itemPackages);
    character.activeEquipment                = std::move(copy.activeEquipment);
    character.nextGeneratedServerItemIdFloor = std::max(character.nextGeneratedServerItemIdFloor, copy.nextGeneratedServerItemIdFloor);
    std::erase_if(character.vars, [&name](const auto& var)
                  {
                      return var.name == name;
                  });
    character.vars.push_back({ name, static_cast<std::int32_t>(result.delivered), resetUtc });
    result.sealBalance = GrandCompanySealBalance(character, request.company);
    result.inventory   = std::move(inventory);
    return result;
}

} // namespace bahamut::map
