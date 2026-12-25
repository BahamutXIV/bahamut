#include "grand_company.h"

#include "common/db/fake_database.h"
#include "db/database.h"
#include "harness/level_growth_harness.h"
#include "harness/test_char.h"
#include "inventory/item_persistence.h"
#include "map_constants.h"
#include "parameter_data.h"
#include "quest_journal.h"
#include "session_lifecycle.h"
#include "weekly_reset.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace bahamut::map;
using bahamut::db::testing::Row;

void SetTestRank(CharacterCore& character, std::uint32_t company, std::uint32_t rank)
{
    auto& value = company == 1U ? character.gcRankLimsa : company == 2U ? character.gcRankGridania
                                                                        : character.gcRankUldah;
    value       = static_cast<std::uint8_t>(rank);
}

CharacterCore PromotionSeed(std::uint32_t company, std::uint32_t seals)
{
    CharacterCore character;
    character.id                        = 100U;
    character.name                      = "GC Promotion";
    character.currentZoneId             = 23001U;
    character.tribe                     = 1U;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = character.classLevels.thm = 25U;
    character.gcCurrent                                             = static_cast<std::uint8_t>(company);
    character.gcRankLimsa = character.gcRankGridania = character.gcRankUldah = 127U;
    SetTestRank(character, company, 11U);
    CharacterItemPackage currency;
    currency.packageId = kCharacterItemPackageCurrencyCrystals;
    if (seals != 0U)
    {
        currency.items.push_back({ 1001U, *GrandCompanySealItemId(company), seals, 1U, std::nullopt, std::nullopt });
    }
    character.itemPackages.push_back(currency);
    return character;
}

std::vector<GrandCompanyPromotionDuty> PlayableDuties(std::uint32_t company, std::uint32_t rank)
{
    const auto                             source = GrandCompanyPromotionDuties(company, rank);
    std::vector<GrandCompanyPromotionDuty> duties(source.begin(), source.end());
    for (auto& duty : duties)
    {
        duty.authored = true;
    }
    return duties;
}

bahamut::test::TestChar PromotionFixture(std::uint32_t company, std::uint32_t seals)
{
    auto seed = PromotionSeed(company, seals);
    seed.id   = 0U;
    for (auto& item : seed.itemPackages.front().items)
    {
        item.serverItemId = 0U;
    }
    return bahamut::test::TestChar::Create(std::move(seed));
}

void QueueLockedCompany(bahamut::db::testing::FakeDatabase& db, const CharacterCore& character)
{
    db.enqueueUpdate(0U);
    db.enqueueSelect({ "id" }, { Row{ static_cast<std::uint64_t>(character.id) } });
    db.enqueueSelect({ "gc_current", "gc_limsa_rank", "gc_gridania_rank", "gc_uldah_rank" },
                     { Row{ static_cast<std::uint64_t>(character.gcCurrent),
                            static_cast<std::uint64_t>(character.gcRankLimsa),
                            static_cast<std::uint64_t>(character.gcRankGridania),
                            static_cast<std::uint64_t>(character.gcRankUldah) } });
}

class PromotionFault final : public bahamut::db::Database
{
public:
    enum class Fault
    {
        Debit,
        Rank,
        Experience,
        Completion,
        LostSaveReply
    };

    PromotionFault(bahamut::db::Database& database, Fault fault)
    : database_(database)
    , fault_(fault)
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(
        const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        const bool debit = sql == kDeleteGuardedCharacterInventoryItemSql || sql == kUpdateGuardedServerItemQuantitySql;
        const bool rank  = sql == kSaveGuardedGrandCompanyRankSql[0];
        if ((debit && fault_ == Fault::Debit) || (rank && fault_ == Fault::Rank) ||
            (sql == kSaveCharacterClassExperienceSql && fault_ == Fault::Experience) ||
            (sql == kInsertCompletedQuestStrictSql && fault_ == Fault::Completion))
        {
            bahamut::db::detail::SetLastErrorNumber(1U);
            return nullptr;
        }
        auto result = database_.Execute(sql, params);
        if (result && sql == "COMMIT" && fault_ == Fault::LostSaveReply)
        {
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr;
        }
        return result;
    }

    std::string GetVersion() override
    {
        return database_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return database_.GetDriverVersion();
    }

private:
    bahamut::db::Database& database_;
    Fault                  fault_;
};

} // namespace

TEST_CASE("Grand company promotion ladder defines each step cost and stops at the rank 31 cap", "[map][grandcompany][grand-company]")
{
    constexpr std::array<std::uint32_t, 9> ranks{ 11U, 13U, 15U, 17U, 21U, 23U, 25U, 27U, 31U };
    constexpr std::array<std::uint32_t, 8> costs{ 1000U, 1500U, 2000U, 2500U, 3000U, 3500U, 4000U, 25000U };
    for (std::size_t index = 0; index < costs.size(); ++index)
    {
        const auto step = GrandCompanyNextPromotion(ranks[index]);
        REQUIRE(step);
        CHECK(step->rank == ranks[index]);
        CHECK(step->nextRank == ranks[index + 1U]);
        CHECK(step->sealCost == costs[index]);
    }
    CHECK(kGrandCompanyPromotionCap == 31U);
    for (const auto rank : { 0U, 12U, 31U, 33U, 35U, 41U, 43U, 45U, 51U, 53U, 55U, 57U, 100U, 111U, 127U })
    {
        CHECK_FALSE(GrandCompanyNextPromotion(rank));
    }
    CHECK(IsValidGrandCompany(1U, 127U));
    CHECK(IsValidGrandCompany(1U, 33U));
    const CharacterCore fresh;
    CHECK(fresh.gcCurrent == 0U);
    CHECK(fresh.gcRankLimsa == 0U);
    CHECK(fresh.gcRankGridania == 0U);
    CHECK(fresh.gcRankUldah == 0U);
}

TEST_CASE("Grand company promotion quote uses allegiance seals and rejects a stale or invalid company", "[map][grandcompany][grand-company]")
{
    const auto company   = GENERATE(1U, 2U, 3U);
    auto       character = PromotionSeed(company, 50000U);
    REQUIRE(GrandCompanySealItemId(company));
    CHECK(*GrandCompanySealItemId(company) == 1000200U + company);
    const auto quote = QuoteGrandCompanyPromotion(character, company);
    CHECK(quote.Succeeded());
    CHECK(quote.Affordable());
    CHECK(quote.sealItemId == 1000200U + company);
    CHECK(quote.sealBalance == 50000U);
    CHECK(QuoteGrandCompanyPromotion(character, company % 3U + 1U).error == GrandCompanyProgressError::StaleState);
    CHECK(QuoteGrandCompanyPromotion(character, 0U).error == GrandCompanyProgressError::InvalidCompany);
    CHECK(QuoteGrandCompanyPromotion(character, 4U).error == GrandCompanyProgressError::InvalidCompany);
    for (const auto& step : kGrandCompanyPromotionSteps)
    {
        SetTestRank(character, company, step.rank);
        const auto duties = GrandCompanyPromotionDuties(company, step.rank);
        if (step.rank == 17U || step.rank == 27U)
        {
            REQUIRE(duties.size() == (step.rank == 17U ? 1U : 2U));
            CHECK(duties.front().questId == (step.rank == 17U ? 111228U : 111232U) + company * 200U);
            if (step.rank == 27U)
            {
                CHECK(duties.back().questId == 111234U + company * 200U);
            }
            CHECK(QuoteGrandCompanyPromotion(character, company).error == GrandCompanyProgressError::DutyIncomplete);
            for (const auto& duty : duties)
            {
                CHECK_FALSE(duty.authored);
                character.completedQuests.push_back(duty.questId);
            }
            CHECK(QuoteGrandCompanyPromotion(character, company).error == GrandCompanyProgressError::DutyIncomplete);
        }
        else
        {
            CHECK(duties.empty());
            CHECK(GrandCompanyPromotionMedal(company, step.rank) == 0U);
            CHECK(QuoteGrandCompanyPromotion(character, company).Succeeded());
        }
    }
    SetTestRank(character, company, 31U);
    CHECK(QuoteGrandCompanyPromotion(character, company).error == GrandCompanyProgressError::NotPromotable);
    SetTestRank(character, company, 127U);
    CHECK(QuoteGrandCompanyPromotion(character, company).error == GrandCompanyProgressError::NotPromotable);
    CHECK_FALSE(GrandCompanySealItemId(0U));
    CHECK_FALSE(GrandCompanySealItemId(4U));
}

TEST_CASE("grand company duty ranks take no seals while the duty is not playable", "[map][grandcompany][grand-company]")
{
    const auto company   = GENERATE(1U, 2U, 3U);
    const auto rank      = GENERATE(17U, 27U);
    auto       character = PromotionSeed(company, 50000U);
    SetTestRank(character, company, rank);
    for (const auto& duty : GrandCompanyPromotionDuties(company, rank))
    {
        character.completedQuests.push_back(duty.questId);
    }
    bahamut::db::testing::ScopedFakeDatabase fake;
    const auto                               result = PromoteCharacterGrandCompany(character, company, rank);
    CHECK(result.error == GrandCompanyProgressError::DutyIncomplete);
    CHECK(fake.db.calls.empty());
    CHECK(GrandCompanySealBalance(character, company) == 50000U);
    CHECK(GrandCompanyRank(character, company) == rank);

    // A playable, completed prerequisite does not open payment on its own.
    if (rank == 27U)
    {
        auto duties            = PlayableDuties(company, rank);
        duties.back().authored = false;
        CHECK(PromoteCharacterGrandCompany(character, company, rank, duties).error == GrandCompanyProgressError::DutyIncomplete);
        CHECK(fake.db.calls.empty());
    }
}

TEST_CASE("grand company officer rank asks for United We Stand before the seals", "[map][grandcompany][grand-company]")
{
    const auto company   = GENERATE(1U, 2U, 3U);
    auto       character = PromotionSeed(company, 50000U);
    SetTestRank(character, company, 27U);
    auto duties = PlayableDuties(company, 27U);
    CHECK(QuoteGrandCompanyPromotion(character, company, duties).error == GrandCompanyProgressError::PrerequisiteIncomplete);
    character.completedQuests.push_back(duties.front().questId);
    const auto quote = QuoteGrandCompanyPromotion(character, company, duties);
    CHECK(quote.Succeeded());
    CHECK_FALSE(quote.prerequisiteMissing);
    CHECK(quote.sealCost == 25000U);
}

TEST_CASE("grand company duty rank trades the seals for a medal once", "[map][grandcompany][database][grand-company]")
{
    const auto company = GENERATE(1U, 2U, 3U);
    const auto rank    = GENERATE(17U, 27U);
    auto       seed    = PromotionSeed(company, 30000U);
    SetTestRank(seed, company, rank);
    seed.id = 0U;
    for (auto& item : seed.itemPackages.front().items)
    {
        item.serverItemId = 0U;
    }
    const auto duties = PlayableDuties(company, rank);
    if (rank == 27U)
    {
        seed.completedQuests.push_back(duties.front().questId);
    }
    auto fixture = bahamut::test::TestChar::Create(std::move(seed));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    const auto cost   = rank == 17U ? 2500U : 25000U;
    const auto result = PromoteCharacterGrandCompany(*live.character, company, rank, duties);
    REQUIRE(result.Succeeded());
    CHECK(result.rank == rank);
    const auto* held = FindCharacterItemPackage(*live.character, kCharacterItemPackageKeyItems);
    REQUIRE(held != nullptr);
    REQUIRE(held->items.size() == 1U);
    CHECK(live.character->nextGeneratedServerItemIdFloor > held->items.front().serverItemId);

    auto reloaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(reloaded.Succeeded());
    CHECK(GrandCompanyRank(*reloaded.character, company) == rank);
    CHECK(GrandCompanySealBalance(*reloaded.character, company) == 30000U - cost);
    const auto* keyItems = FindCharacterItemPackage(*reloaded.character, kCharacterItemPackageKeyItems);
    REQUIRE(keyItems != nullptr);
    CHECK(std::count_if(keyItems->items.begin(), keyItems->items.end(), [&](const auto& item)
                        {
                            return item.itemId == GrandCompanyPromotionMedal(company, rank);
                        }) == 1);
    CHECK(PromoteCharacterGrandCompany(*reloaded.character, company, rank, duties).error == GrandCompanyProgressError::DutyIncomplete);
    CHECK(GrandCompanySealBalance(*reloaded.character, company) == 30000U - cost);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company promotion counts only allegiance seals in the currency package", "[map][grandcompany][grand-company]")
{
    const auto           company   = GENERATE(1U, 2U, 3U);
    auto                 character = PromotionSeed(company, 999U);
    CharacterItemPackage normal;
    normal.packageId = kCharacterItemPackageNormal;
    normal.items.push_back({ 2001U, *GrandCompanySealItemId(company), 50000U, 1U, std::nullopt, std::nullopt });
    character.itemPackages.push_back(normal);
    auto& currency = character.itemPackages.front();
    currency.items.push_back({ 2002U, *GrandCompanySealItemId(company % 3U + 1U), 50000U, 1U, std::nullopt, std::nullopt });
    currency.items.push_back({ 2003U, *GrandCompanySealItemId(company), 50000U, 2U, std::nullopt, std::nullopt });
    CHECK(GrandCompanySealBalance(character, company) == 999U);
    const auto quote = QuoteGrandCompanyPromotion(character, company);
    CHECK_FALSE(quote.Affordable());
    CHECK(quote.error == GrandCompanyProgressError::InsufficientSeals);
}

TEST_CASE("Weekly reset falls on Tuesday at 02:00 of the fixed offset", "[map][grandcompany][grand-company]")
{
    // 2026-12-15 is a Tuesday.
    constexpr std::uint32_t kBoundary = 1797321600U; // 08:00:00 UTC
    constexpr std::uint32_t kWeek     = 7U * 24U * 60U * 60U;
    CHECK(NextWeeklyReset(kBoundary - 1U, kDefaultWeeklyResetUtcOffsetSeconds) == kBoundary);
    CHECK(NextWeeklyReset(kBoundary, kDefaultWeeklyResetUtcOffsetSeconds) == kBoundary + kWeek);
    CHECK(NextWeeklyReset(kBoundary - kWeek, kDefaultWeeklyResetUtcOffsetSeconds) == kBoundary);
    CHECK(NextWeeklyReset(kBoundary - 8U * 60U * 60U - 1U, 0) == kBoundary - 6U * 60U * 60U);
}

namespace
{

// Cobalt ingots at 8 seals, 1900 a week, for a Maelstrom rank 11 character.
bahamut::test::TestChar SupplyFixture(std::uint32_t seals, std::uint32_t stack)
{
    auto seed = PromotionSeed(1U, seals);
    seed.id   = 0U;
    for (auto& item : seed.itemPackages.front().items)
    {
        item.serverItemId = 0U;
    }
    CharacterItemPackage normal;
    normal.packageId = kCharacterItemPackageNormal;
    normal.items.push_back({ 0U, 10002015U, stack, 1U, std::nullopt, std::nullopt });
    seed.itemPackages.push_back(normal);
    return bahamut::test::TestChar::Create(std::move(seed));
}

GrandCompanySupplyRequest SupplyRequest(std::uint32_t quantity, std::uint32_t cap)
{
    return { 1U, 1U, 1U, 10002015U, 8U, 12U, cap, 0U, quantity };
}

std::uint32_t SupplyStack(const CharacterCore& character)
{
    const auto* package = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    return package == nullptr || package->items.empty() ? 0U : package->items.front().quantity;
}

constexpr std::uint32_t kSupplyNow   = 1797300000U;
constexpr std::uint32_t kSupplyReset = 4000000000U;

} // namespace

TEST_CASE("Grand company supply hand-in saves items, seals and the weekly count together", "[map][grandcompany][database][grand-company]")
{
    auto fixture = SupplyFixture(0U, 20U);
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());

    const auto first = DeliverGrandCompanySupply(*live.character, SupplyRequest(5U, 8U), kSupplyNow, kSupplyReset);
    REQUIRE(first.Succeeded());
    CHECK(first.sealsPaid == 40U);
    CHECK(first.delivered == 5U);

    // A reload keeps the count, and the next hand-in takes only what the cap leaves.
    auto reloaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(reloaded.Succeeded());
    CHECK(SupplyStack(*reloaded.character) == 15U);
    CHECK(GrandCompanySealBalance(*reloaded.character, 1U) == 40U);
    const auto second = DeliverGrandCompanySupply(*reloaded.character, SupplyRequest(5U, 8U), kSupplyNow, kSupplyReset);
    REQUIRE(second.Succeeded());
    CHECK(second.quantity == 3U);
    CHECK(second.delivered == 8U);
    CHECK(SupplyStack(*reloaded.character) == 12U);
    CHECK(GrandCompanySealBalance(*reloaded.character, 1U) == 64U);

    const auto full = DeliverGrandCompanySupply(*reloaded.character, SupplyRequest(1U, 8U), kSupplyNow, kSupplyReset);
    CHECK(full.error == GrandCompanyProgressError::QuotaFilled);
    CHECK(SupplyStack(*reloaded.character) == 12U);

    // Past the reset the count starts again.
    const auto nextWeek = DeliverGrandCompanySupply(*reloaded.character, SupplyRequest(1U, 8U), kSupplyReset, kSupplyReset + 1U);
    REQUIRE(nextWeek.Succeeded());
    CHECK(nextWeek.delivered == 1U);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Grand company supply hand-in takes nothing when refused or unsaved", "[map][grandcompany][database][grand-company]")
{
    const auto scenario = GENERATE(std::string("seal cap"), std::string("seal write"));
    auto       fixture  = SupplyFixture(scenario == "seal cap" ? *GrandCompanySealCap(11U) : 100U, 20U);
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    const auto balance = GrandCompanySealBalance(*live.character, 1U);

    GrandCompanySupplyResult result;
    if (scenario == "seal cap")
    {
        result = DeliverGrandCompanySupply(*live.character, SupplyRequest(5U, 1900U), kSupplyNow, kSupplyReset);
        CHECK(result.error == GrandCompanyProgressError::SealCapExceeded);
    }
    else
    {
        // The seal stack changed under the session, after the items would leave.
        auto* currency = FindCharacterItemPackage(*live.character, kCharacterItemPackageCurrencyCrystals);
        REQUIRE(currency);
        auto changed = bahamut::db::PreparedStmt("UPDATE item_instances SET quantity = ? WHERE id = ?", 101U, currency->items.front().serverItemId);
        REQUIRE(changed);
        result = DeliverGrandCompanySupply(*live.character, SupplyRequest(5U, 1900U), kSupplyNow, kSupplyReset);
    }
    CHECK_FALSE(result.Succeeded());
    CHECK(result.sealsPaid == 0U);
    CHECK(result.inventory.clientSends.empty());
    CHECK(SupplyStack(*live.character) == 20U);
    CHECK(GrandCompanySealBalance(*live.character, 1U) == balance);
    const auto reloaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(reloaded.Succeeded());
    CHECK(SupplyStack(*reloaded.character) == 20U);
    CHECK(std::none_of(reloaded.character->vars.begin(), reloaded.character->vars.end(), [](const auto& var)
                       {
                           return var.name == GrandCompanySupplyCountName(1U, 1U, 1U);
                       }));
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company new reservation defaults preserve existing recruits", "[map][grandcompany][database][grand-company]")
{
    auto fixture = PromotionFixture(1U, 0U);
    REQUIRE(fixture.Error().empty());
    std::optional<std::array<std::uint32_t, 4>> defaults;
    const auto                                  work = [&]() -> CharacterSaveResult
    {
        // Reservation omits GC fields, so this exercises the database defaults.
        auto inserted = bahamut::db::PreparedStmt(
            "INSERT INTO chara(account_id, slot, server_id, name, state) "
            "SELECT account_id, slot, server_id, CONCAT('GC New ', id), 0 FROM chara WHERE id = ?",
            fixture.CharacterId());
        if (!inserted || inserted->RowsAffected() != 1U)
        {
            return { CharacterRepositoryError::QueryFailed, {}, 0 };
        }
        auto rows = bahamut::db::PreparedStmt(
            "SELECT gc_current, gc_limsa_rank, gc_gridania_rank, gc_uldah_rank FROM chara WHERE id = LAST_INSERT_ID()");
        if (!rows || !rows->Next())
        {
            return { CharacterRepositoryError::QueryFailed, {}, 0 };
        }
        defaults = std::array<std::uint32_t, 4>{ rows->Get<std::uint32_t>("gc_current"),
                                                 rows->Get<std::uint32_t>("gc_limsa_rank"),
                                                 rows->Get<std::uint32_t>("gc_gridania_rank"),
                                                 rows->Get<std::uint32_t>("gc_uldah_rank") };
        // Roll back the temporary reservation, including on an assertion failure.
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    };
    const auto transaction = RunCharacterTransaction(fixture.CharacterId(), work);
    REQUIRE(transaction.outcome == InventorySaveResult::NotSaved);
    REQUIRE(defaults);
    CHECK((*defaults == std::array<std::uint32_t, 4>{ 0U, 0U, 0U, 0U }));
    const auto existing = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(existing.Succeeded());
    CHECK(existing.character->gcRankLimsa == 11U);
    CHECK(existing.character->gcRankGridania == 127U);
    CHECK(existing.character->gcRankUldah == 127U);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company promotion guarded writes save before live state", "[map][grandcompany][grand-company]")
{
    using bahamut::db::testing::ParamAs;
    bahamut::db::testing::ScopedFakeDatabase fake;
    auto                                     character = PromotionSeed(1U, 1000U);
    QueueLockedCompany(fake.db, character);
    fake.db.enqueueUpdate(1U);
    fake.db.enqueueUpdate(1U);
    fake.db.enqueueUpdate(0U);
    const auto result = PromoteCharacterGrandCompany(character, 1U, 11U);
    REQUIRE(result.Succeeded());
    CHECK(character.gcRankLimsa == 13U);
    CHECK(character.gcRankGridania == 127U);
    CHECK(character.gcRankUldah == 127U);
    CHECK(GrandCompanySealBalance(character, 1U) == 0U);
    CHECK(result.sealBalance == 0U);
    REQUIRE(fake.db.calls.size() == 6U);
    CHECK(fake.db.calls[3].query == kDeleteGuardedCharacterInventoryItemSql);
    CHECK(fake.db.calls[4].query == kSaveGuardedGrandCompanyRankSql[0]);
    CHECK(fake.db.calls[5].query == "COMMIT");
    const auto& params = fake.db.calls[4].params;
    REQUIRE(params.size() == 5U);
    CHECK(ParamAs<std::uint32_t>(params[0]) == 1U);
    CHECK(ParamAs<std::uint32_t>(params[1]) == 13U);
    CHECK(ParamAs<std::uint32_t>(params[2]) == character.id);
    CHECK(ParamAs<std::uint32_t>(params[3]) == 1U);
    CHECK(ParamAs<std::uint32_t>(params[4]) == 11U);
    const auto count = fake.db.calls.size();
    CHECK_FALSE(PromoteCharacterGrandCompany(character, 1U, 11U).Succeeded());
    CHECK(fake.db.calls.size() == count);
}

TEST_CASE("grand company promotion failed guarded rank write leaves live state intact", "[map][grandcompany][grand-company]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    auto                                     character = PromotionSeed(1U, 1001U);
    QueueLockedCompany(fake.db, character);
    fake.db.enqueueUpdate(1U);
    fake.db.enqueueUpdate(0U);
    fake.db.enqueueUpdate(0U);
    const auto result = PromoteCharacterGrandCompany(character, 1U, 11U);
    CHECK_FALSE(result.Succeeded());
    CHECK(result.transaction.outcome == InventorySaveResult::NotSaved);
    CHECK(result.inventory.clientSends.empty());
    CHECK(result.inventory.stateChanges.empty());
    CHECK(character.gcRankLimsa == 11U);
    CHECK(GrandCompanySealBalance(character, 1U) == 1001U);
    CHECK(fake.db.calls.back().query == "ROLLBACK");
}

TEST_CASE("Grand company promotion repository spends the seals and keeps the rank after a reload", "[map][grandcompany][database][grand-company]")
{
    const auto company = GENERATE(1U, 2U, 3U);
    const auto seals   = GENERATE(1000U, 1001U);
    auto       fixture = PromotionFixture(company, seals);
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    const auto result = PromoteCharacterGrandCompany(*live.character, company, 11U);
    REQUIRE(result.Succeeded());
    CHECK(result.rank == 13U);
    CHECK(result.sealBalance == seals - 1000U);
    const auto reloaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->gcCurrent == company);
    CHECK(GrandCompanyRank(*reloaded.character, company) == 13U);
    CHECK(GrandCompanySealBalance(*reloaded.character, company) == seals - 1000U);
    for (const auto other : { 1U, 2U, 3U })
    {
        CHECK(GrandCompanyRank(*reloaded.character, other) == (other == company ? 13U : 127U));
    }
    CHECK_FALSE(PromoteCharacterGrandCompany(*live.character, company, 11U).Succeeded());
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company promotion repository rejects insufficient and stale state", "[map][grandcompany][database][grand-company]")
{
    const auto scenario = GENERATE(std::string("insufficient"), std::string("rank"), std::string("company"), std::string("seals"));
    auto       fixture  = PromotionFixture(1U, scenario == "insufficient" ? 999U : 2000U);
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    auto saved = *live.character;
    if (scenario == "rank")
    {
        REQUIRE(SetCharacterGrandCompany(saved, 1U, 13U).Succeeded());
    }
    else if (scenario == "company")
    {
        REQUIRE(SetCharacterGrandCompany(saved, 2U, 11U).Succeeded());
    }
    else if (scenario == "seals")
    {
        auto* currency = FindCharacterItemPackage(saved, kCharacterItemPackageCurrencyCrystals);
        REQUIRE(currency);
        REQUIRE(currency->items.size() == 1U);
        auto changed = bahamut::db::PreparedStmt("UPDATE item_instances SET quantity = ? WHERE id = ?", 999U, currency->items.front().serverItemId);
        REQUIRE(changed);
        REQUIRE(changed->RowsAffected() == 1U);
    }
    const auto result = PromoteCharacterGrandCompany(*live.character, 1U, 11U);
    CHECK_FALSE(result.Succeeded());
    CHECK(result.transaction.outcome == InventorySaveResult::NotSaved);
    CHECK(result.inventory.clientSends.empty());
    CHECK(live.character->gcCurrent == 1U);
    CHECK(live.character->gcRankLimsa == 11U);
    CHECK(GrandCompanySealBalance(*live.character, 1U) == (scenario == "insufficient" ? 999U : 2000U));
    const auto reloaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->gcCurrent == (scenario == "company" ? 2U : 1U));
    CHECK(reloaded.character->gcRankLimsa == (scenario == "rank" ? 13U : 11U));
    CHECK(GrandCompanySealBalance(*reloaded.character, 1U) == ((scenario == "insufficient" || scenario == "seals") ? 999U : 2000U));
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company promotion repository rolls back debit and rank or reports unknown save", "[map][grandcompany][database][grand-company]")
{
    const auto fault   = GENERATE(PromotionFault::Fault::Debit, PromotionFault::Fault::Rank, PromotionFault::Fault::LostSaveReply);
    auto       fixture = PromotionFixture(1U, 2000U);
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    PromotionFault             backend(bahamut::db::GetDatabase(), fault);
    GrandCompanyProgressResult result;
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&backend);
        result = PromoteCharacterGrandCompany(*live.character, 1U, 11U);
    }
    CHECK_FALSE(result.Succeeded());
    CHECK(result.transaction.outcome == (fault == PromotionFault::Fault::LostSaveReply ? InventorySaveResult::Unknown : InventorySaveResult::NotSaved));
    CHECK(result.inventory.clientSends.empty());
    CHECK(result.inventory.stateChanges.empty());
    CHECK(live.character->gcRankLimsa == 11U);
    CHECK(GrandCompanySealBalance(*live.character, 1U) == 2000U);
    const auto reloaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->gcRankLimsa == (fault == PromotionFault::Fault::LostSaveReply ? 13U : 11U));
    CHECK(GrandCompanySealBalance(*reloaded.character, 1U) == (fault == PromotionFault::Fault::LostSaveReply ? 1000U : 2000U));
    if (fault == PromotionFault::Fault::LostSaveReply)
    {
        CHECK_FALSE(PromoteCharacterGrandCompany(*live.character, 1U, 11U).Succeeded());
        const auto retried = LoadCharacterCore(fixture.CharacterId());
        REQUIRE(retried.Succeeded());
        CHECK(retried.character->gcRankLimsa == 13U);
        CHECK(GrandCompanySealBalance(*retried.character, 1U) == 1000U);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company first enlistment preserves other recruits and balances", "[map][grandcompany][database][grand-company]")
{
    const auto company      = GENERATE(1U, 2U, 3U);
    const auto selectedRank = GENERATE(0U, 127U);
    auto       seed         = PromotionSeed(company, 1000U);
    seed.id                 = 0U;
    seed.gcCurrent          = 0U;
    SetTestRank(seed, company, selectedRank);
    seed.itemPackages.front().items.clear();
    for (const auto other : { 1U, 2U, 3U })
    {
        seed.itemPackages.front().items.push_back({ 0U, *GrandCompanySealItemId(other), 1000U, 1U, std::nullopt, std::nullopt });
    }
    auto fixture = bahamut::test::TestChar::Create(std::move(seed));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    const auto result = EnlistCharacterGrandCompany(*live.character, company);
    REQUIRE(result.Succeeded());
    CHECK(result.rank == 11U);
    CHECK(result.sealBalance == 1000U);
    CHECK(result.inventory.stateChanges.empty());
    const auto reloaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->gcCurrent == company);
    CHECK(GrandCompanySealBalance(*reloaded.character, company) == 1000U);
    for (const auto other : { 1U, 2U, 3U })
    {
        CHECK(GrandCompanyRank(*reloaded.character, other) == (other == company ? 11U : 127U));
        CHECK(GrandCompanySealBalance(*reloaded.character, other) == 1000U);
    }
    CHECK(EnlistCharacterGrandCompany(*live.character, company).error == GrandCompanyProgressError::AlreadyEnlisted);
    CHECK(EnlistCharacterGrandCompany(*live.character, company % 3U + 1U).error == GrandCompanyProgressError::AlreadyEnlisted);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company first enlistment rejects stale state and rolls back failed writes", "[map][grandcompany][grand-company]")
{
    const auto                               scenario = GENERATE(std::string("company"), std::string("rank"), std::string("write"), std::string("save"));
    bahamut::db::testing::ScopedFakeDatabase fake;
    auto                                     character = PromotionSeed(1U, 1000U);
    character.gcCurrent                                = 0U;
    character.gcRankLimsa                              = 127U;
    auto saved                                         = character;
    if (scenario == "company")
    {
        saved.gcCurrent = 2U;
    }
    if (scenario == "rank")
    {
        saved.gcRankLimsa = 11U;
    }
    QueueLockedCompany(fake.db, saved);
    if (scenario == "write")
    {
        fake.db.enqueueFailure(1U);
    }
    if (scenario == "save")
    {
        fake.db.enqueueUpdate(1U);
        fake.db.enqueueFailure(2013U);
    }
    fake.db.enqueueUpdate(0U);
    const auto result = EnlistCharacterGrandCompany(character, 1U);
    CHECK_FALSE(result.Succeeded());
    CHECK(result.transaction.outcome == (scenario == "save" ? InventorySaveResult::Unknown : InventorySaveResult::NotSaved));
    CHECK(character.gcCurrent == 0U);
    CHECK(character.gcRankLimsa == 127U);
    CHECK(character.gcRankGridania == 127U);
    CHECK(character.gcRankUldah == 127U);
    CHECK(GrandCompanySealBalance(character, 1U) == 1000U);
    CHECK(fake.db.calls.back().query == "ROLLBACK");
    const auto count = fake.db.calls.size();
    CHECK(EnlistCharacterGrandCompany(character, 0U).error == GrandCompanyProgressError::InvalidCompany);
    CHECK(EnlistCharacterGrandCompany(character, 4U).error == GrandCompanyProgressError::InvalidCompany);
    CHECK(fake.db.calls.size() == count);
}

namespace
{

CharacterCore EnlistmentSeed(std::uint32_t company, std::uint32_t seals = 1000U)
{
    auto seed      = PromotionSeed(company, seals);
    seed.id        = 0U;
    seed.gcCurrent = 0U;
    SetTestRank(seed, company, 127U);
    seed.completedQuests = { 111405U, 111605U, 111805U, GrandCompanyEnlistmentQuest(company) - 1U };
    seed.itemPackages.front().items.clear();
    for (const auto wallet : { 1U, 2U, 3U })
    {
        if (wallet != company || seals != 0U)
        {
            seed.itemPackages.front().items.push_back({ 0U, *GrandCompanySealItemId(wallet), wallet == company ? seals : 1000U, 1U, std::nullopt, std::nullopt });
        }
    }
    return seed;
}

GrandCompanyProgressError PrepareEnlistment(const CharacterCore& character, std::uint32_t company, PendingQuestOutcome& pending, CharacterScenarioQuest& quest)
{
    const auto growth = bahamut::tests::harness::MakeTestLevelGrowth();
    return PrepareGrandCompanyEnlistment(character, company, &growth, {}, 100U, pending, quest);
}

void CheckUnenlisted(const CharacterCore& character, std::uint32_t company, std::uint32_t seals)
{
    CHECK(character.gcCurrent == 0U);
    CHECK(GrandCompanyRank(character, company) == 127U);
    CHECK(GrandCompanySealBalance(character, company) == seals);
    CHECK(character.classExperience.thm == 0U);
    CHECK(std::find(character.completedQuests.begin(), character.completedQuests.end(), GrandCompanyEnlistmentQuest(company)) == character.completedQuests.end());
}

} // namespace

TEST_CASE("grand company quest enlistment saves rank seals EXP and completion once", "[map][grandcompany][database][grand-company]")
{
    const auto company = GENERATE(1U, 2U, 3U);
    const auto rank    = GENERATE(0U, 127U);
    const auto seals   = GENERATE(0U, 1000U);
    auto       seed    = EnlistmentSeed(company, seals);
    SetTestRank(seed, company, rank);
    auto fixture = bahamut::test::TestChar::Create(std::move(seed));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    PendingQuestOutcome    pending;
    CharacterScenarioQuest quest;
    REQUIRE(PrepareEnlistment(*live.character, company, pending, quest) == GrandCompanyProgressError::None);
    CHECK(live.character->scenarioQuests.empty());
    const auto result = EnlistCharacterGrandCompany(*live.character, company, pending, quest, 100U);
    REQUIRE(result.Succeeded());
    CHECK(result.rank == 11U);
    CHECK(result.sealBalance == seals + 1000U);
    CHECK(live.character->classExperience.thm == 1080U);
    CHECK(live.character->scenarioQuests.empty());
    const auto saved = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->gcCurrent == company);
    CHECK(saved.character->classExperience.thm == 1080U);
    CHECK(saved.character->scenarioQuests.empty());
    CHECK(std::count(saved.character->completedQuests.begin(), saved.character->completedQuests.end(), quest.questId) == 1);
    for (const auto wallet : { 1U, 2U, 3U })
    {
        CHECK(GrandCompanyRank(*saved.character, wallet) == (wallet == company ? 11U : 127U));
        CHECK(GrandCompanySealBalance(*saved.character, wallet) == (wallet == company ? seals + 1000U : 1000U));
    }
    const auto quote = QuoteGrandCompanyPromotion(*saved.character, company);
    CHECK(quote.Succeeded());
    CHECK(quote.rank == 11U);
    CHECK(quote.nextRank == 13U);
    CHECK(EnlistCharacterGrandCompany(*live.character, company, pending, quest, 100U).error == GrandCompanyProgressError::AlreadyEnlisted);
    CHECK(PrepareEnlistment(*live.character, company % 3U + 1U, pending, quest) == GrandCompanyProgressError::AlreadyEnlisted);
    const auto retry = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(retry.Succeeded());
    CHECK(GrandCompanySealBalance(*retry.character, company) == seals + 1000U);
    CHECK(retry.character->classExperience.thm == 1080U);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company quest enlistment refuses every prerequisite before writes", "[map][grandcompany][grand-company]")
{
    const auto company   = GENERATE(1U, 2U, 3U);
    const auto missing   = GENERATE(0U, 1U, 2U, 3U, 4U, 5U);
    auto       character = EnlistmentSeed(company);
    if (missing < 4U)
    {
        character.completedQuests.erase(character.completedQuests.begin() + missing);
    }
    else if (missing == 4U)
    {
        character.classLevels.thm = 24U;
    }
    else
    {
        character.parameters.mainSkill = bahamut::ClassId::Crp;
        character.classLevels.crp      = 25U;
    }
    bahamut::db::testing::ScopedFakeDatabase fake;
    PendingQuestOutcome                      pending;
    CharacterScenarioQuest                   quest;
    CHECK(PrepareEnlistment(character, company, pending, quest) == GrandCompanyProgressError::PrerequisiteIncomplete);
    CHECK(fake.db.calls.empty());
    CheckUnenlisted(character, company, 1000U);
    CHECK(character.scenarioQuests.empty());
}

TEST_CASE("grand company quest enlistment capacity refusal is unchanged and retryable", "[map][grandcompany][database][grand-company]")
{
    const auto company = GENERATE(1U, 2U, 3U);
    const auto cap     = GrandCompanySealCap(11U);
    REQUIRE(cap);
    auto fixture = bahamut::test::TestChar::Create(EnlistmentSeed(company, *cap));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    PendingQuestOutcome    pending;
    CharacterScenarioQuest quest;
    CHECK(PrepareEnlistment(*live.character, company, pending, quest) == GrandCompanyProgressError::RewardUnavailable);
    const auto unchanged = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(unchanged.Succeeded());
    CheckUnenlisted(*unchanged.character, company, *cap);
    CHECK(unchanged.character->scenarioQuests.empty());
    REQUIRE(bahamut::db::PreparedStmt(
        "UPDATE item_instances AS item INNER JOIN chara_inventory AS inventory ON inventory.item_instance_id = item.id "
        "SET item.quantity = ? WHERE inventory.character_id = ? AND item.item_id = ?",
        *cap - 1000U,
        fixture.CharacterId(),
        *GrandCompanySealItemId(company)));
    live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    REQUIRE(PrepareEnlistment(*live.character, company, pending, quest) == GrandCompanyProgressError::None);
    CHECK(EnlistCharacterGrandCompany(*live.character, company, pending, quest, 100U).Succeeded());
    CHECK(GrandCompanySealBalance(*live.character, company) == *cap);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company quest enlistment rejects stale saved state", "[map][grandcompany][database][grand-company]")
{
    const auto scenario = GENERATE(std::string("rank"), std::string("company"), std::string("prerequisite"), std::string("seals"), std::string("EXP"));
    auto       fixture  = bahamut::test::TestChar::Create(EnlistmentSeed(1U));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    PendingQuestOutcome    pending;
    CharacterScenarioQuest quest;
    REQUIRE(PrepareEnlistment(*live.character, 1U, pending, quest) == GrandCompanyProgressError::None);
    if (scenario == "rank")
    {
        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET gc_limsa_rank = 11 WHERE id = ?", fixture.CharacterId()));
    }
    else if (scenario == "company")
    {
        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET gc_current = 2 WHERE id = ?", fixture.CharacterId()));
    }
    else if (scenario == "prerequisite")
    {
        REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_quest_completed WHERE character_id = ? AND quest_id = 111405", fixture.CharacterId()));
    }
    else if (scenario == "seals")
    {
        REQUIRE(bahamut::db::PreparedStmt(
            "UPDATE item_instances AS item INNER JOIN chara_inventory AS inventory ON inventory.item_instance_id = item.id "
            "SET item.quantity = 999 WHERE inventory.character_id = ? AND item.item_id = 1000201",
            fixture.CharacterId()));
    }
    else
    {
        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_class_exp SET thm = 1 WHERE character_id = ?", fixture.CharacterId()));
    }
    const auto result = EnlistCharacterGrandCompany(*live.character, 1U, pending, quest, 100U);
    CHECK_FALSE(result.Succeeded());
    CHECK(result.error == (scenario == "company"        ? GrandCompanyProgressError::AlreadyEnlisted
                           : scenario == "prerequisite" ? GrandCompanyProgressError::PrerequisiteIncomplete
                                                        : GrandCompanyProgressError::StaleState));
    CHECK(result.transaction.outcome == InventorySaveResult::NotSaved);
    CheckUnenlisted(*live.character, 1U, 1000U);
    const auto saved = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(saved.Succeeded());
    CHECK(GrandCompanySealBalance(*saved.character, 1U) == (scenario == "seals" ? 999U : 1000U));
    CHECK(saved.character->classExperience.thm == (scenario == "EXP" ? 1U : 0U));
    CHECK(saved.character->scenarioQuests.empty());
    CHECK(std::count(saved.character->completedQuests.begin(), saved.character->completedQuests.end(), quest.questId) == 0);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company quest enlistment rolls back the entire outcome on failed writes", "[map][grandcompany][database][grand-company]")
{
    const auto fault   = GENERATE(PromotionFault::Fault::Rank, PromotionFault::Fault::Debit, PromotionFault::Fault::Experience, PromotionFault::Fault::Completion);
    auto       fixture = bahamut::test::TestChar::Create(EnlistmentSeed(1U));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    PendingQuestOutcome    pending;
    CharacterScenarioQuest quest;
    REQUIRE(PrepareEnlistment(*live.character, 1U, pending, quest) == GrandCompanyProgressError::None);
    PromotionFault             backend(bahamut::db::GetDatabase(), fault);
    GrandCompanyProgressResult result;
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&backend);
        result = EnlistCharacterGrandCompany(*live.character, 1U, pending, quest, 100U);
    }
    CHECK_FALSE(result.Succeeded());
    CHECK(result.transaction.outcome == InventorySaveResult::NotSaved);
    CheckUnenlisted(*live.character, 1U, 1000U);
    const auto unchanged = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(unchanged.Succeeded());
    CheckUnenlisted(*unchanged.character, 1U, 1000U);
    CHECK(unchanged.character->scenarioQuests.empty());
    CHECK(EnlistCharacterGrandCompany(*live.character, 1U, pending, quest, 100U).Succeeded());
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company quest enlistment lost save reply cannot pay twice", "[map][grandcompany][database][grand-company]")
{
    auto fixture = bahamut::test::TestChar::Create(EnlistmentSeed(1U));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    PendingQuestOutcome    pending;
    CharacterScenarioQuest quest;
    REQUIRE(PrepareEnlistment(*live.character, 1U, pending, quest) == GrandCompanyProgressError::None);
    PromotionFault             backend(bahamut::db::GetDatabase(), PromotionFault::Fault::LostSaveReply);
    GrandCompanyProgressResult result;
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&backend);
        result = EnlistCharacterGrandCompany(*live.character, 1U, pending, quest, 100U);
    }
    CHECK(result.transaction.outcome == InventorySaveResult::Unknown);
    CheckUnenlisted(*live.character, 1U, 1000U);
    CHECK_FALSE(EnlistCharacterGrandCompany(*live.character, 1U, pending, quest, 100U).Succeeded());
    const auto saved = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->gcCurrent == 1U);
    CHECK(saved.character->gcRankLimsa == 11U);
    CHECK(GrandCompanySealBalance(*saved.character, 1U) == 2000U);
    CHECK(saved.character->classExperience.thm == 1080U);
    CHECK(std::count(saved.character->completedQuests.begin(), saved.character->completedQuests.end(), quest.questId) == 1);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("grand company quest enlistment retries an accepted quest", "[map][grandcompany][database][grand-company]")
{
    auto                   seed = EnlistmentSeed(1U);
    CharacterScenarioQuest accepted;
    accepted.questId = 111407U;
    seed.scenarioQuests.push_back(accepted);
    auto fixture = bahamut::test::TestChar::Create(std::move(seed));
    REQUIRE(fixture.Error().empty());
    auto live = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(live.Succeeded());
    PendingQuestOutcome    pending;
    CharacterScenarioQuest quest;
    REQUIRE(PrepareEnlistment(*live.character, 1U, pending, quest) == GrandCompanyProgressError::None);
    CHECK(EnlistCharacterGrandCompany(*live.character, 1U, pending, quest, 100U).Succeeded());
    CHECK(live.character->scenarioQuests.empty());
    CHECK(live.character->classExperience.thm == 1080U);
    REQUIRE(fixture.Cleanup());
}
