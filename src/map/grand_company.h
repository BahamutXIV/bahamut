#pragma once

#include "actor/character_state.h"
#include "data/enums/grand_company.h"
#include "inventory/item_persistence.h"
#include "quest_progression.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace bahamut::map
{

inline constexpr std::uint32_t kGrandCompanyInitialRank = 11U;

struct GrandCompanyPromotionDuty
{
    std::uint32_t questId;
    bool          authored;
};

[[nodiscard]] std::optional<GrandCompanyPromotionStep>   GrandCompanyNextPromotion(std::uint32_t rank);
[[nodiscard]] std::span<const GrandCompanyPromotionDuty> GrandCompanyPromotionDuties(
    std::uint32_t company, std::uint32_t rank);
// Key item taken with the seals at ranks 17 and 27, 0 at other ranks.
[[nodiscard]] std::uint32_t GrandCompanyPromotionMedal(std::uint32_t company, std::uint32_t rank);
[[nodiscard]] std::uint32_t GrandCompanyRank(const CharacterCore& character, std::uint32_t company);
[[nodiscard]] std::uint64_t GrandCompanySealBalance(const CharacterCore& character, std::uint32_t company);

enum class GrandCompanyProgressError
{
    None,
    InvalidCompany,
    StaleState,
    NotPromotable,
    DutyIncomplete,
    InsufficientSeals,
    AlreadyEnlisted,
    PrerequisiteIncomplete,
    RewardUnavailable,
    PersistenceFailed,
    ItemUnavailable,
    QuotaFilled,
    SealCapExceeded
};

struct GrandCompanyPromotionQuote
{
    GrandCompanyProgressError error       = GrandCompanyProgressError::None;
    std::uint32_t             company     = 0;
    std::uint32_t             rank        = 0;
    std::uint32_t             nextRank    = 0;
    std::uint32_t             sealItemId  = 0;
    std::uint32_t             sealCost    = 0;
    std::uint64_t             sealBalance = 0;
    std::uint32_t             medalItemId = 0;
    // A quest required before the seals are taken is not complete.
    bool prerequisiteMissing = false;

    [[nodiscard]] bool Affordable() const
    {
        return sealCost != 0U && sealBalance >= sealCost;
    }

    [[nodiscard]] bool Succeeded() const
    {
        return error == GrandCompanyProgressError::None;
    }
};

[[nodiscard]] GrandCompanyPromotionQuote QuoteGrandCompanyPromotion(const CharacterCore& character, std::uint32_t company);
// The duties of the character's current rank, passed in so tests can mark them playable.
[[nodiscard]] GrandCompanyPromotionQuote QuoteGrandCompanyPromotion(
    const CharacterCore& character, std::uint32_t company, std::span<const GrandCompanyPromotionDuty> duties);

struct GrandCompanyProgressResult
{
    GrandCompanyProgressError  error = GrandCompanyProgressError::None;
    CharacterTransactionResult transaction;
    std::uint32_t              rank        = 0;
    std::uint64_t              sealBalance = 0;
    InventoryOperationResult   inventory;

    [[nodiscard]] bool Succeeded() const
    {
        return error == GrandCompanyProgressError::None && transaction.outcome == InventorySaveResult::Saved;
    }
};

inline constexpr std::string_view kLoadGrandCompanyForUpdateSql =
    "SELECT gc_current, gc_limsa_rank, gc_gridania_rank, gc_uldah_rank FROM chara WHERE id = ? FOR UPDATE";

// Revalidates the menu's company/rank, saves the debit with the medal (ranks 17 and 27,
// rank unchanged) or with the next rank, then applies live state.
// An Unknown result has no live changes or publication; the caller must reload before continuing.
[[nodiscard]] GrandCompanyProgressResult PromoteCharacterGrandCompany(
    CharacterCore& character, std::uint32_t expectedCompany, std::uint32_t expectedRank);
[[nodiscard]] GrandCompanyProgressResult PromoteCharacterGrandCompany(
    CharacterCore& character, std::uint32_t expectedCompany, std::uint32_t expectedRank, std::span<const GrandCompanyPromotionDuty> duties);

// Storage interface for the official quest owner, which must enforce its quest prerequisites.
[[nodiscard]] GrandCompanyProgressResult EnlistCharacterGrandCompany(CharacterCore& character, std::uint32_t company);

[[nodiscard]] std::uint32_t             GrandCompanyEnlistmentQuest(std::uint32_t company);
[[nodiscard]] GrandCompanyProgressError PrepareGrandCompanyEnlistment(
    const CharacterCore& character, std::uint32_t company, const LevelGrowth* growth, const QuestRewardStackLimit& stackLimit, std::uint32_t nowUtc, PendingQuestOutcome& pending, CharacterScenarioQuest& quest);

// Acceptance, allegiance, seals, EXP and completion share one save. A refusal changes no state.
[[nodiscard]] GrandCompanyProgressResult EnlistCharacterGrandCompany(
    CharacterCore& character, std::uint32_t company, const PendingQuestOutcome& pending, const CharacterScenarioQuest& quest, std::uint32_t nowUtc);

// One Company supply hand-in. The officer script owns the request list, so the
// prices and the weekly cap arrive with the request.
struct GrandCompanySupplyRequest
{
    std::uint32_t company     = 0;
    std::uint32_t category    = 0; // 1 supply, 2 provision
    std::uint32_t listSlot    = 0; // 1 to 4
    std::uint32_t itemId      = 0;
    std::uint32_t seals       = 0; // unit price at normal quality
    std::uint32_t highSeals   = 0; // unit price above normal quality
    std::uint32_t cap         = 0; // requested quantity per week
    std::uint32_t packageSlot = 0; // slot in the normal item package
    std::uint32_t quantity    = 0;
};

struct GrandCompanySupplyResult
{
    GrandCompanyProgressError  error = GrandCompanyProgressError::None;
    CharacterTransactionResult transaction;
    std::uint32_t              quantity    = 0; // taken by this hand-in
    std::uint32_t              delivered   = 0; // total for the week
    std::uint32_t              sealsPaid   = 0;
    std::uint64_t              sealBalance = 0;
    InventoryOperationResult   inventory;

    [[nodiscard]] bool Succeeded() const
    {
        return error == GrandCompanyProgressError::None && transaction.outcome == InventorySaveResult::Saved;
    }
};

// Character variable holding the week's delivered count; it expires at the reset.
[[nodiscard]] std::string GrandCompanySupplyCountName(std::uint32_t company, std::uint32_t category, std::uint32_t listSlot);

// Takes the items, pays the seals and saves the weekly count in one transaction.
// Takes at most what the week's cap still allows.
[[nodiscard]] GrandCompanySupplyResult DeliverGrandCompanySupply(
    CharacterCore& character, const GrandCompanySupplyRequest& request, std::uint32_t nowUtc, std::uint32_t resetUtc);

} // namespace bahamut::map
