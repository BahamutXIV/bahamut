#pragma once

#include "character_state.h"
#include "data/enums/status_effect.h"

#include <cstdint>

namespace bahamut::map
{

enum class EffectId : std::uint32_t
{
    None = 0,
};

[[nodiscard]] constexpr std::uint32_t ToRawEffectId(EffectId id) noexcept
{
    return static_cast<std::uint32_t>(id);
}

[[nodiscard]] constexpr EffectId ToEffectId(std::uint32_t raw) noexcept
{
    return static_cast<EffectId>(raw);
}

// Sanction and the company manual statuses run on the wall clock: the row's
// extra holds the expiry in Unix milliseconds, so a reload does not restart it.
[[nodiscard]] constexpr bool HasWallClockExpiry(std::uint32_t statusId) noexcept
{
    return statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Sanction) ||
           statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::CraftersGrace) ||
           statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::GatherersGrace);
}

namespace status_effect_flag
{

inline constexpr std::uint32_t kNone         = 0u;
inline constexpr std::uint32_t kLostOnDeath  = 1u << 0;
inline constexpr std::uint32_t kLostOnHit    = 1u << 1;
inline constexpr std::uint32_t kLostOnZone   = 1u << 2;
inline constexpr std::uint32_t kLostOnLogout = 1u << 3;
inline constexpr std::uint32_t kSilent       = 1u << 4;
inline constexpr std::uint32_t kFood         = 1u << 5;

} // namespace status_effect_flag

// Bits of the status_effects.flags word, the Lua statusEffectFlags layout.
// This layout differs from status_effect_flag above, which is the native
// per-effect word.
namespace catalog_flag
{

inline constexpr std::uint32_t kLoseOnZoning      = 1u << 1;
inline constexpr std::uint32_t kLoseOnLogout      = 1u << 4;
inline constexpr std::uint32_t kLoseOnAggro       = 1u << 7;
inline constexpr std::uint32_t kLoseOnClassChange = 1u << 8;

} // namespace catalog_flag

struct StatusEffect
{
    EffectId      id             = EffectId::None;
    std::uint64_t magnitude      = 0;
    std::uint32_t durationMs     = 0;
    std::uint32_t tickIntervalMs = 0;
    std::uint8_t  tier           = 0;
    std::uint64_t extra          = 0;
    std::uint64_t appliedAt      = 0;
    // Monotonic server-owned identity for an effect slot. Unlike appliedAt,
    // this remains unique when an effect is removed and re-added in one tick.
    std::uint64_t instanceGeneration = 0;
    std::uint64_t lastTickAt         = 0;
    std::uint32_t tickCount          = 0;
    std::uint32_t sourceActorId      = 0;
    // The source session's registration at gain; a relogged source differs.
    std::uint64_t sourceGeneration = 0;
    std::uint32_t flags            = 0;
    std::uint16_t iconId           = 0;

    [[nodiscard]] static StatusEffect FromCharacterRow(
        const CharacterStatusEffect& row,
        std::uint64_t                nowMillis);

    [[nodiscard]] CharacterStatusEffect ToCharacterRow() const;

    [[nodiscard]] bool HasFlag(std::uint32_t flag) const noexcept;

    [[nodiscard]] bool          IsPermanent() const noexcept;
    [[nodiscard]] std::uint64_t ExpiresAt() const noexcept;
    [[nodiscard]] bool          IsExpired(std::uint64_t nowMillis) const noexcept;

    [[nodiscard]] bool          HasTickSchedule() const noexcept;
    [[nodiscard]] std::uint64_t NextTickAt() const noexcept;
    [[nodiscard]] bool          ShouldTick(std::uint64_t nowMillis) const noexcept;
};

// charaWork.statusShownTime: the Unix second the effect ends, all ones if never.
// xivl-captures:studies/property-stream-hash-catalog/derived/property-records.csv
[[nodiscard]] std::uint32_t StatusShownTime(const StatusEffect& effect) noexcept;

} // namespace bahamut::map
