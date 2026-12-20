#include "status_effect_container.h"
#include "attribute_medicine.h"
#include "character_session_owner.h"

#include "data/enums/status_effect.h"
#include "db/database.h"
#include "db/transaction.h"
#include "inventory/timed_item_effect.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#if defined(_MSC_VER)
#pragma warning(error : 4062)
#endif

namespace bahamut::map
{
namespace
{

inline constexpr std::uint32_t kProtectStatusId       = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect);
inline constexpr std::uint32_t kShellStatusId         = static_cast<std::uint32_t>(bahamut::StatusEffect::Shell);
inline constexpr std::uint32_t kMedicatedStatusId     = static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
inline constexpr std::uint32_t kWarmongerStatusId     = static_cast<std::uint32_t>(bahamut::StatusEffect::Warmonger);
inline constexpr std::uint32_t kSonorousBlastStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::SonorousBlast);

[[nodiscard]] auto findEffect(
    std::vector<StatusEffect>::iterator begin,
    std::vector<StatusEffect>::iterator end,
    const EffectId                      id)
{
    return std::find_if(begin, end, [id](const StatusEffect& effect) noexcept
                        {
                            return effect.id == id;
                        });
}

[[nodiscard]] auto findEffect(
    std::vector<StatusEffect>::const_iterator begin,
    std::vector<StatusEffect>::const_iterator end,
    const EffectId                            id)
{
    return std::find_if(begin, end, [id](const StatusEffect& effect) noexcept
                        {
                            return effect.id == id;
                        });
}

// Control groups of the 1.21 crowd-control diminishing-returns table. Bind
// and Bind II share one group.
enum class ControlGroup : std::uint8_t
{
    Heavy,
    Slow,
    Petrification,
    Paralysis,
    Silence,
    Blind,
    Pacification,
    Amnesia,
    Stun,
    Bind,
    Sleep,
};

// StatusEffectContainer::controlResistance_ holds one slot per group.
static_assert(static_cast<std::size_t>(ControlGroup::Sleep) + 1U == 11U);

[[nodiscard]] std::optional<ControlGroup> controlGroupOf(const std::uint32_t fullStatusId) noexcept
{
    using bahamut::StatusEffect;
    switch (fullStatusId)
    {
        case static_cast<std::uint32_t>(StatusEffect::Heavy):
            return ControlGroup::Heavy;
        case static_cast<std::uint32_t>(StatusEffect::Slow):
            return ControlGroup::Slow;
        case static_cast<std::uint32_t>(StatusEffect::Petrification):
            return ControlGroup::Petrification;
        case static_cast<std::uint32_t>(StatusEffect::Paralysis):
            return ControlGroup::Paralysis;
        case static_cast<std::uint32_t>(StatusEffect::Silence):
            return ControlGroup::Silence;
        case static_cast<std::uint32_t>(StatusEffect::Blind):
            return ControlGroup::Blind;
        case static_cast<std::uint32_t>(StatusEffect::Pacification):
            return ControlGroup::Pacification;
        case static_cast<std::uint32_t>(StatusEffect::Amnesia):
            return ControlGroup::Amnesia;
        case static_cast<std::uint32_t>(StatusEffect::Stun):
            return ControlGroup::Stun;
        case static_cast<std::uint32_t>(StatusEffect::Bind):
        case static_cast<std::uint32_t>(StatusEffect::Bind2):
            return ControlGroup::Bind;
        case static_cast<std::uint32_t>(StatusEffect::Sleep):
            return ControlGroup::Sleep;
        default:
            return std::nullopt;
    }
}

// Stun resets at 30 s, Petrification, Pacification and Amnesia at 300 s, the
// rest at 180 s.
[[nodiscard]] constexpr std::uint64_t controlWindowMillis(const ControlGroup group) noexcept
{
    switch (group)
    {
        case ControlGroup::Stun:
            return 30000U;
        case ControlGroup::Petrification:
        case ControlGroup::Pacification:
        case ControlGroup::Amnesia:
            return 300000U;
        default:
            return 180000U;
    }
}

} // namespace

AddResult StatusEffectContainer::Add(StatusEffect effect, const AddPolicy policy)
{
    if (effect.id == EffectId::None)
    {
        return AddResult::Rejected;
    }

    const auto existing = findEffect(effects_.begin(), effects_.end(), effect.id);
    if (existing != effects_.end() &&
        !ReplacementAllowed(policy, existing->magnitude, existing->durationMs, effect.magnitude, effect.durationMs))
    {
        return AddResult::Rejected;
    }

    effect.instanceGeneration = nextInstanceGeneration_++;
    if (existing != effects_.end())
    {
        *existing = std::move(effect);
        return AddResult::Applied;
    }

    effects_.push_back(std::move(effect));
    return AddResult::Applied;
}

bool StatusEffectContainer::Remove(const EffectId id)
{
    const auto it = findEffect(effects_.begin(), effects_.end(), id);
    if (it == effects_.end())
    {
        return false;
    }
    effects_.erase(it);
    return true;
}

bool StatusEffectContainer::UpdateMagnitude(const EffectId id, const std::uint64_t magnitude)
{
    const auto it = findEffect(effects_.begin(), effects_.end(), id);
    if (it == effects_.end())
    {
        return false;
    }
    it->magnitude = magnitude;
    return true;
}

bool StatusEffectContainer::UpdateFields(const StatusEffect& effect)
{
    const auto it = findEffect(effects_.begin(), effects_.end(), effect.id);
    if (it == effects_.end())
    {
        return false;
    }
    const std::uint64_t generation = it->instanceGeneration;
    *it                            = effect;
    it->instanceGeneration         = generation;
    return true;
}

bool StatusEffectContainer::UpdateTier(
    const EffectId id, const std::uint8_t tier, const std::uint64_t expectedGeneration)
{
    const auto it = findEffect(effects_.begin(), effects_.end(), id);
    if (it == effects_.end() || expectedGeneration == 0U ||
        it->instanceGeneration != expectedGeneration)
    {
        return false;
    }
    it->tier = tier;
    return true;
}

bool StatusEffectContainer::RefreshTime(const EffectId id, const std::uint64_t nowMillis)
{
    const auto it = findEffect(effects_.begin(), effects_.end(), id);
    if (it == effects_.end())
    {
        return false;
    }
    it->appliedAt = nowMillis;
    return true;
}

void StatusEffectContainer::RemoveAll()
{
    effects_.clear();
}

std::vector<EffectId> StatusEffectContainer::RemoveFlagged(const std::uint32_t flag)
{
    std::vector<EffectId> removed;
    const auto            keepEnd = std::partition(
        effects_.begin(),
        effects_.end(),
        [flag](const StatusEffect& effect) noexcept
        {
            return !effect.HasFlag(flag);
        });
    for (auto it = keepEnd; it != effects_.end(); ++it)
    {
        removed.push_back(it->id);
    }
    effects_.erase(keepEnd, effects_.end());
    return removed;
}

void StatusEffectContainer::CheckExpiry(
    const std::uint64_t                  nowMillis,
    const StatusEffectCallback&          onExpired,
    const bool                           preserveWellFed,
    const bool                           preserveMedicine,
    const bool                           preserveRaisePenalties,
    const bool                           preserveProtect,
    const std::uint32_t                  preserveFriendlyStatusId,
    const std::span<const std::uint32_t> preserveCleanseStatusIds)
{
    const auto firstExpired = std::partition(
        effects_.begin(),
        effects_.end(),
        [nowMillis, preserveWellFed, preserveMedicine, preserveRaisePenalties, preserveProtect, preserveFriendlyStatusId, preserveCleanseStatusIds](const StatusEffect& effect) noexcept
        {
            return std::find(preserveCleanseStatusIds.begin(), preserveCleanseStatusIds.end(), ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase) != preserveCleanseStatusIds.end() ||
                   DecodeAttributeMedicineRow(effect.ToCharacterRow()).has_value() ||
                   (preserveProtect && (preserveFriendlyStatusId == kProtectStatusId || preserveFriendlyStatusId == kShellStatusId) &&
                    ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase == preserveFriendlyStatusId) ||
                   (preserveWellFed && ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase ==
                                           static_cast<std::uint32_t>(bahamut::StatusEffect::WellFed)) ||
                   (preserveMedicine && (ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase == kMedicatedStatusId ||
                                         ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase == kProtectStatusId ||
                                         ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase == kWarmongerStatusId ||
                                         ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase == kSonorousBlastStatusId)) ||
                   (preserveRaisePenalties &&
                    (ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase ==
                         static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness) ||
                     ToRawEffectId(effect.id) + kCharacterStatusEffectIdBase ==
                         static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath))) ||
                   !effect.IsExpired(nowMillis);
        });
    if (onExpired)
    {
        for (auto it = firstExpired; it != effects_.end(); ++it)
        {
            onExpired(*it);
        }
    }
    effects_.erase(firstExpired, effects_.end());
}

void StatusEffectContainer::TickEffects(
    const std::uint64_t         nowMillis,
    const StatusEffectCallback& onTick)
{
    for (StatusEffect& effect : effects_)
    {
        if (!effect.ShouldTick(nowMillis))
        {
            continue;
        }
        effect.lastTickAt = nowMillis;
        ++effect.tickCount;
        if (onTick)
        {
            onTick(effect);
        }
    }
}

std::uint32_t StatusEffectContainer::PreviewControlDuration(
    const std::uint32_t fullStatusId, const std::uint32_t seconds, const std::uint64_t nowMillis) const
{
    const auto group = controlGroupOf(fullStatusId);
    if (!group.has_value() || seconds == 0U)
    {
        return seconds;
    }
    // Reapplications retain the holder's fixed reset window: full, half,
    // quarter, then immunity. A later success does not restart the window.
    const auto&         state = controlResistance_[static_cast<std::size_t>(*group)];
    const std::uint32_t prior = nowMillis >= state.resetAt ? 0U : state.applications;
    return prior == 0U ? seconds : prior == 1U ? std::max(1U, seconds / 2U)
                               : prior == 2U   ? std::max(1U, seconds / 4U)
                                               : 0U;
}

void StatusEffectContainer::RecordControlStep(
    const std::uint32_t fullStatusId, const std::uint32_t seconds, const std::uint64_t nowMillis)
{
    const auto group = controlGroupOf(fullStatusId);
    if (!group.has_value() || seconds == 0U)
    {
        return;
    }
    auto& state = controlResistance_[static_cast<std::size_t>(*group)];
    if (nowMillis >= state.resetAt)
    {
        state.applications = 0U;
        state.resetAt      = nowMillis + controlWindowMillis(*group);
    }
    if (state.applications < 3U)
    {
        ++state.applications;
    }
}

std::uint32_t StatusEffectContainer::AdjustControlDuration(
    const std::uint32_t fullStatusId, const std::uint32_t seconds, const std::uint64_t nowMillis)
{
    const std::uint32_t reduced = PreviewControlDuration(fullStatusId, seconds, nowMillis);
    RecordControlStep(fullStatusId, seconds, nowMillis);
    return reduced;
}

bool StatusEffectContainer::HasActiveStatus(
    const std::uint32_t fullStatusId, const std::uint64_t nowMillis) const
{
    const auto  normalized = fullStatusId >= kCharacterStatusEffectIdBase
                                 ? fullStatusId - kCharacterStatusEffectIdBase
                                 : fullStatusId;
    const auto* effect     = Get(ToEffectId(normalized));
    if (effect == nullptr)
    {
        effect = Get(ToEffectId(fullStatusId));
    }
    return effect != nullptr && !effect->IsExpired(nowMillis);
}

bool StatusEffectContainer::Has(const EffectId id) const
{
    return findEffect(effects_.begin(), effects_.end(), id) != effects_.end();
}

const StatusEffect* StatusEffectContainer::Get(const EffectId id) const
{
    const auto it = findEffect(effects_.begin(), effects_.end(), id);
    if (it == effects_.end())
    {
        return nullptr;
    }
    return &(*it);
}

std::size_t StatusEffectContainer::Size() const
{
    return effects_.size();
}

bool StatusEffectContainer::Empty() const
{
    return effects_.empty();
}

std::span<const StatusEffect> StatusEffectContainer::Effects() const
{
    return std::span<const StatusEffect>(effects_.data(), effects_.size());
}

std::vector<CharacterStatusEffect> StatusEffectContainer::SerializeForPersistence() const
{
    std::vector<CharacterStatusEffect> rows;
    rows.reserve(effects_.size());
    for (const StatusEffect& effect : effects_)
    {
        rows.push_back(effect.ToCharacterRow());
    }
    return rows;
}

void StatusEffectContainer::LoadFromPersistence(
    const std::span<const CharacterStatusEffect> rows,
    const std::uint64_t                          nowMillis)
{
    effects_.clear();
    nextInstanceGeneration_ = 1;
    effects_.reserve(rows.size());
    for (const CharacterStatusEffect& row : rows)
    {
        if (FindAttributeMedicineFamily(row.statusId) != nullptr && !AttributeMedicineRowIsActive(row, nowMillis))
        {
            continue;
        }
        StatusEffect effect = StatusEffect::FromCharacterRow(row, nowMillis);
        if (effect.id == EffectId::None)
        {
            continue;
        }
        Add(std::move(effect));
    }
}

std::uint32_t StatusShownTime(
    const StatusEffectContainer* effects,
    const CharacterStatusEffect& row,
    const std::uint64_t          nowMillis)
{
    const StatusEffect* live =
        effects != nullptr && row.statusId >= kCharacterStatusEffectIdBase
            ? effects->Get(ToEffectId(row.statusId - kCharacterStatusEffectIdBase))
            : nullptr;
    return StatusShownTime(live != nullptr ? *live : StatusEffect::FromCharacterRow(row, nowMillis));
}

CharacterSaveResult SavePlayerStatusEffects(
    std::uint32_t                          characterId,
    std::span<const CharacterStatusEffect> statusEffects,
    bool                                   preserveCraftingFacilitySupport,
    bool                                   preserveWellFed)
{
    CharacterSaveResult workResult;
    const bool          committed = db::RunTransaction(
        [&]()
        {
            if (LockCharacterSessionOwnership(characterId) != CharacterSessionOwnership::Owned)
            {
                workResult = MakeTransactionFailure({ db::DbError::TransactionFailed, "status effect save rejected: character owned by a newer login" });
                throw db::TransactionAbort{};
            }
            const auto supportId = static_cast<std::uint32_t>(bahamut::StatusEffect::SynthesisSupport);
            // preserveWellFed holds every item-use row while an item-use reload is pending.
            const auto isPreserved = [&](const std::uint32_t id)
            {
                return (preserveCraftingFacilitySupport && id == supportId) ||
                       (preserveWellFed && std::ranges::find(kItemUseStatusIds, id) != kItemUseStatusIds.end());
            };
            const std::string attributeExclusion = []
            {
                std::string clause = " AND status_id NOT IN (";
                for (const auto& family : kAttributeMedicineFamilies)
                {
                    if (clause.back() != '(')
                    {
                        clause += ",";
                    }
                    clause += std::to_string(family.statusId);
                }
                return clause + ")";
            }();
            std::unique_ptr<db::ResultSet> deleted;
            if (preserveWellFed)
            {
                std::string ids;
                for (const auto id : kItemUseStatusIds)
                {
                    ids += (ids.empty() ? "" : ",") + std::to_string(id);
                }
                if (preserveCraftingFacilitySupport)
                {
                    ids += "," + std::to_string(supportId);
                }
                deleted = db::PreparedStmt(std::string(kDeletePlayerStatusEffectsSql) + " AND status_id NOT IN (" + ids + ")" + attributeExclusion, characterId);
            }
            else if (preserveCraftingFacilitySupport)
            {
                deleted = db::PreparedStmt(std::string("DELETE FROM chara_status_effects WHERE character_id = ? AND status_id <> ?") + attributeExclusion, characterId, supportId);
            }
            else
            {
                deleted = db::PreparedStmt(std::string(kDeletePlayerStatusEffectsSql) + attributeExclusion, characterId);
            }
            if (deleted == nullptr)
            {
                workResult = { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "delete status effects failed" }, 0 };
                throw db::TransactionAbort{};
            }

            std::uint64_t rowsAffected = 0;

            for (const CharacterStatusEffect& statusEffect : statusEffects)
            {
                if (FindAttributeMedicineFamily(statusEffect.statusId) != nullptr || isPreserved(statusEffect.statusId))
                {
                    continue;
                }
                std::unique_ptr<db::ResultSet> inserted = db::PreparedStmt(
                    std::string(kSavePlayerStatusEffectSql),
                    characterId,
                    statusEffect.statusId,
                    statusEffect.magnitude,
                    statusEffect.duration,
                    statusEffect.tick,
                    statusEffect.tier,
                    statusEffect.extra);
                if (inserted == nullptr)
                {
                    workResult = { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "save status effect failed" }, rowsAffected };
                    throw db::TransactionAbort{};
                }

                rowsAffected += inserted->RowsAffected();
            }

            workResult.rowsAffected = rowsAffected;
        });

    if (workResult.error != CharacterRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return MakeTransactionFailure(
            { db::DbError::TransactionFailed, "save status effects transaction failed" }, workResult.rowsAffected);
    }

    return workResult;
}

} // namespace bahamut::map
