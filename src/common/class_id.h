#pragma once

#include "data/enums/class_name.h"

#include <concepts>
#include <cstdint>

namespace bahamut
{

// Zero is no class: an unset slot, or common equipment. The generated enum has
// no zero member, so fields of this type default to this.
inline constexpr ClassId kNoClassId{};

// Database, Lua and wire boundaries only. The raw integers it replaces were
// never range checked, so neither is this.
[[nodiscard]] constexpr ClassId ClassIdFromValue(std::uint32_t value) noexcept
{
    return static_cast<ClassId>(value);
}

// T is the exact column or wire width the caller emitted before the retype.
template <std::unsigned_integral T = std::uint32_t>
[[nodiscard]] constexpr T ClassIdValue(ClassId id) noexcept
{
    return static_cast<T>(id);
}

[[nodiscard]] constexpr bool IsDiscipleOfHandOrLand(ClassId id) noexcept
{
    return ClassIdValue(id) >= ClassIdValue(ClassId::Crp) && ClassIdValue(id) <= ClassIdValue(ClassId::Fsh);
}

// Stone Throw, the attack every Disciple of the Hand and Land holds from level 1 (client text xtx/_text_ui 9053).
inline constexpr std::uint32_t kStoneThrowCommandId = 22114;

// Throw, held by every class from level 1.
inline constexpr std::uint32_t kThrowCommandId = 22113;

} // namespace bahamut
