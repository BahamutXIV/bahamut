#include "status_effect.h"
#include "attribute_medicine.h"

#include <algorithm>
#include <limits>

namespace bahamut::map
{
namespace
{

constexpr std::uint64_t kMillisPerSecond = 1000u;

[[nodiscard]] constexpr std::uint32_t secondsToMillisU32(std::uint32_t seconds) noexcept
{
    if (seconds == std::numeric_limits<std::uint32_t>::max())
    {
        return seconds;
    }
    constexpr std::uint32_t kMaxSeconds = std::numeric_limits<std::uint32_t>::max() / kMillisPerSecond;
    if (seconds > kMaxSeconds)
    {
        return std::numeric_limits<std::uint32_t>::max() - 1;
    }
    return seconds * static_cast<std::uint32_t>(kMillisPerSecond);
}

[[nodiscard]] constexpr std::uint32_t millisToSecondsU32(std::uint32_t millis) noexcept
{
    if (millis == std::numeric_limits<std::uint32_t>::max())
    {
        return millis;
    }
    return millis / static_cast<std::uint32_t>(kMillisPerSecond);
}

} // namespace

StatusEffect StatusEffect::FromCharacterRow(
    const CharacterStatusEffect& row,
    const std::uint64_t          nowMillis)
{
    StatusEffect effect;
    if (row.statusId >= kCharacterStatusEffectIdBase)
    {
        effect.id = ToEffectId(row.statusId - kCharacterStatusEffectIdBase);
    }
    effect.magnitude      = row.magnitude;
    effect.durationMs     = secondsToMillisU32(row.duration);
    effect.tickIntervalMs = secondsToMillisU32(row.tick);
    effect.tier           = row.tier;
    effect.extra          = row.extra;
    effect.appliedAt      = nowMillis;
    effect.lastTickAt     = nowMillis;
    effect.tickCount      = 0;
    effect.sourceActorId  = 0;
    effect.flags          = status_effect_flag::kNone;
    effect.iconId         = static_cast<std::uint16_t>(ToRawEffectId(effect.id));
    if (HasWallClockExpiry(row.statusId) && row.extra != 0U)
    {
        effect.appliedAt  = row.extra - effect.durationMs;
        effect.lastTickAt = effect.appliedAt;
    }
    if (DecodeAttributeMedicineRow(row).has_value())
    {
        effect.appliedAt  = row.extra - effect.durationMs;
        effect.lastTickAt = effect.appliedAt;
        effect.flags |= status_effect_flag::kSilent;
        effect.iconId = 0U;
    }
    return effect;
}

CharacterStatusEffect StatusEffect::ToCharacterRow() const
{
    CharacterStatusEffect row;
    row.statusId  = ToRawEffectId(id) + kCharacterStatusEffectIdBase;
    row.duration  = millisToSecondsU32(durationMs);
    row.magnitude = magnitude;
    row.tick      = millisToSecondsU32(tickIntervalMs);
    row.tier      = tier;
    row.extra     = extra;
    return row;
}

bool StatusEffect::HasFlag(const std::uint32_t flag) const noexcept
{
    return (flags & flag) != 0;
}

bool StatusEffect::IsPermanent() const noexcept
{
    return durationMs == 0 || durationMs == std::numeric_limits<std::uint32_t>::max();
}

std::uint64_t StatusEffect::ExpiresAt() const noexcept
{
    if (IsPermanent())
    {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return appliedAt + durationMs;
}

bool StatusEffect::IsExpired(const std::uint64_t nowMillis) const noexcept
{
    if (IsPermanent())
    {
        return false;
    }
    return nowMillis >= ExpiresAt();
}

bool StatusEffect::HasTickSchedule() const noexcept
{
    return tickIntervalMs > 0;
}

std::uint64_t StatusEffect::NextTickAt() const noexcept
{
    if (!HasTickSchedule())
    {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return lastTickAt + tickIntervalMs;
}

bool StatusEffect::ShouldTick(const std::uint64_t nowMillis) const noexcept
{
    if (!HasTickSchedule())
    {
        return false;
    }
    return nowMillis >= NextTickAt();
}

std::uint32_t StatusShownTime(const StatusEffect& effect) noexcept
{
    constexpr std::uint64_t kNever = std::numeric_limits<std::uint32_t>::max();
    return static_cast<std::uint32_t>(
        effect.IsPermanent() ? kNever : std::min(kNever, effect.ExpiresAt() / kMillisPerSecond));
}

} // namespace bahamut::map
