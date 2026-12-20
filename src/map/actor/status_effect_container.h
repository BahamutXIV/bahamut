#pragma once

#include "character_persistence.h"
#include "character_state.h"
#include "data/enums/status_effect.h"
#include "status_effect.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kSavePlayerStatusEffectSql =
    "REPLACE INTO chara_status_effects "
    "(character_id, status_id, magnitude, duration, tick, tier, extra) "
    "VALUES (?, ?, ?, ?, ?, ?, ?)";

inline constexpr std::string_view kDeletePlayerStatusEffectsSql =
    "DELETE FROM chara_status_effects WHERE character_id = ?";

// Mirrors the status_effects.overwrite column when a same-id instance exists.
enum class AddPolicy : std::uint8_t
{
    KeepExisting       = 0, // never replaces
    Replace            = 1, // always replaces
    ReplaceIfNotWeaker = 2, // replaces when the new duration or magnitude is >= the old
    ReplaceIfStronger  = 3, // replaces when the new duration or magnitude is > the old
    RejectDuplicate    = 4, // refuses any second instance
};

// An unknown column value falls back to Replace.
[[nodiscard]] constexpr AddPolicy AddPolicyFromOverwrite(const std::uint32_t overwrite) noexcept
{
    return overwrite <= static_cast<std::uint32_t>(AddPolicy::RejectDuplicate)
               ? static_cast<AddPolicy>(overwrite)
               : AddPolicy::Replace;
}

// Whether an incoming instance may replace an existing one under the policy.
// The retail overwrite rule passes when either the duration or the magnitude
// satisfies the comparison, so a weaker but longer instance replaces a
// stronger shorter one. Both durations use one unit; zero and the 32-bit
// maximum mean permanent and rank longest.
[[nodiscard]] constexpr bool ReplacementAllowed(
    const AddPolicy     policy,
    const std::uint64_t existingMagnitude,
    const std::uint32_t existingDuration,
    const std::uint64_t incomingMagnitude,
    const std::uint32_t incomingDuration) noexcept
{
    const auto rank = [](const std::uint32_t duration) noexcept
    {
        return duration == 0U ? UINT32_MAX : duration;
    };
    switch (policy)
    {
        case AddPolicy::KeepExisting:
        case AddPolicy::RejectDuplicate:
            return false;
        case AddPolicy::ReplaceIfNotWeaker:
            return rank(incomingDuration) >= rank(existingDuration) ||
                   incomingMagnitude >= existingMagnitude;
        case AddPolicy::ReplaceIfStronger:
            return rank(incomingDuration) > rank(existingDuration) ||
                   incomingMagnitude > existingMagnitude;
        case AddPolicy::Replace:
            break;
    }
    return true;
}

enum class AddResult
{
    Applied,
    Rejected,
};

using StatusEffectCallback = std::function<void(const StatusEffect&)>;

class StatusEffectContainer
{
public:
    StatusEffectContainer() = default;

    AddResult Add(StatusEffect effect, AddPolicy policy = AddPolicy::Replace);
    bool      Remove(EffectId id);
    // Stoneskin shield accounting: lowers the stored magnitude in place so
    // the row (and its instance generation) survives partial absorbs.
    bool UpdateMagnitude(EffectId id, std::uint64_t magnitude);
    // Script field updates keep the instance generation, so a second update
    // from the same callback still matches the live effect.
    bool UpdateFields(const StatusEffect& effect);
    // Mutate the existing slot only; replacement generations cannot receive an old hit.
    bool UpdateTier(EffectId id, std::uint8_t tier, std::uint64_t expectedGeneration);
    // Restart expiry without changing the effect identity or tick schedule.
    bool                                RefreshTime(EffectId id, std::uint64_t nowMillis);
    void                                RemoveAll();
    [[nodiscard]] std::vector<EffectId> RemoveFlagged(std::uint32_t flag);
    void                                CheckExpiry(std::uint64_t nowMillis, const StatusEffectCallback& onExpired = {}, bool preserveWellFed = false, bool preserveMedicine = false, bool preserveRaisePenalties = false, bool preserveProtect = false, std::uint32_t preserveFriendlyStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect), std::span<const std::uint32_t> preserveCleanseStatusIds = {});
    void                                TickEffects(std::uint64_t nowMillis, const StatusEffectCallback& onTick = {});

    // Crowd-control diminishing returns for the holder: each control group keeps one
    // timer that halves, then quarters, then refuses reapplications. Other statuses
    // pass through unchanged. A result of 0 means the group is immune.
    // PreviewControlDuration reads the reduced duration without spending a step;
    // RecordControlStep spends it once the status is actually applied or replaces.
    // AdjustControlDuration is both in one call.
    [[nodiscard]] std::uint32_t PreviewControlDuration(
        std::uint32_t fullStatusId, std::uint32_t seconds, std::uint64_t nowMillis) const;
    void RecordControlStep(
        std::uint32_t fullStatusId, std::uint32_t seconds, std::uint64_t nowMillis);
    [[nodiscard]] std::uint32_t AdjustControlDuration(
        std::uint32_t fullStatusId, std::uint32_t seconds, std::uint64_t nowMillis);
    [[nodiscard]] bool                          HasActiveStatus(std::uint32_t fullStatusId, std::uint64_t nowMillis) const;
    [[nodiscard]] bool                          Has(EffectId id) const;
    [[nodiscard]] const StatusEffect*           Get(EffectId id) const;
    [[nodiscard]] std::size_t                   Size() const;
    [[nodiscard]] bool                          Empty() const;
    [[nodiscard]] std::span<const StatusEffect> Effects() const;

    [[nodiscard]] std::vector<CharacterStatusEffect> SerializeForPersistence() const;
    void                                             LoadFromPersistence(
        std::span<const CharacterStatusEffect> rows,
        std::uint64_t                          nowMillis);

private:
    struct ControlResistance
    {
        std::uint32_t applications = 0;
        std::uint64_t resetAt      = 0;
    };

    std::array<ControlResistance, 11> controlResistance_{};
    std::vector<StatusEffect>         effects_;
    std::uint64_t                     nextInstanceGeneration_ = 1;
};

// Shown time of a held row. The row stores the total duration, so it only
// stands in, starting at nowMillis, when no live effect exists.
[[nodiscard]] std::uint32_t StatusShownTime(
    const StatusEffectContainer* effects,
    const CharacterStatusEffect& row,
    std::uint64_t                nowMillis);

[[nodiscard]] CharacterSaveResult SavePlayerStatusEffects(
    std::uint32_t                          characterId,
    std::span<const CharacterStatusEffect> statusEffects,
    bool                                   preserveCraftingFacilitySupport = false,
    bool                                   preserveWellFed                 = false);

} // namespace bahamut::map
