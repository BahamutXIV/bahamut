#pragma once

#include "actor/character_state.h"
#include "data/item_compatibility.h"
#include "lua/map_lua_item_data.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

// Server use of the client's quality and degrade display arithmetic:
// xivl-client-scripts:docs/item-quality-spiritbond-materia-totals.md,
// docs/equipment-degrade-rate-contract.md and docs/item-equip-tribe-level-gates.md.

namespace bahamut::map
{

inline constexpr std::uint32_t kHighQualityWeaponDamagePercent = 105;
inline constexpr std::uint32_t kHighQualityArmorDefensePercent = 105;
inline constexpr std::uint32_t kHighQualityShieldPercent       = 103;
inline constexpr std::uint32_t kHighQualityToolStatPercent     = 103;

// ceil(value * percent / 100) without floating point.
[[nodiscard]] constexpr std::int32_t ScaleEquipmentValue(std::int32_t value, std::uint32_t percent) noexcept
{
    const std::int64_t product = std::int64_t{ value } * percent;
    return static_cast<std::int32_t>(product > 0 ? (product + 99) / 100 : product / 100);
}

// The client's name index is the stack quality; 2 and above is high quality.
[[nodiscard]] constexpr std::int32_t HighQualityValue(std::int32_t base, std::uint8_t quality, std::uint32_t percent) noexcept
{
    return quality >= 2 ? std::max(base + 1, ScaleEquipmentValue(base, percent)) : base;
}

// Equipment sheet column 70.
[[nodiscard]] constexpr bool EquipmentTribeAdmits(std::int32_t code, std::uint8_t tribe) noexcept
{
    const auto bits = [](auto... tribes)
    {
        return ((std::uint32_t{ 1 } << tribes) | ...);
    };
    std::uint32_t admitted = 0;
    switch (code)
    {
        case 0:
            return false;
        case 16:
            admitted = bits(1, 3);
            break;
        case 17:
            admitted = bits(2);
            break;
        case 18:
            admitted = bits(4, 6);
            break;
        case 19:
            admitted = bits(5, 7);
            break;
        case 20:
            admitted = bits(8, 10);
            break;
        case 21:
            admitted = bits(9, 11);
            break;
        case 22:
            admitted = bits(14, 15);
            break;
        case 23:
            admitted = bits(12, 13);
            break;
        case 24:
            admitted = bits(1, 2, 3);
            break;
        case 25:
            admitted = bits(4, 5, 6, 7);
            break;
        case 26:
            admitted = bits(8, 9, 10, 11);
            break;
        case 27:
            admitted = bits(1, 3, 4, 6, 8, 10, 14, 15);
            break;
        case 28:
            admitted = bits(2, 5, 7, 9, 11, 12, 13);
            break;
        default:
            return code < 1 || code > 15 || code == tribe;
    }
    return tribe < 32 && (admitted & (std::uint32_t{ 1 } << tribe)) != 0;
}

// Percent of its primary weapon, shield or armor values that an equipped item keeps.
[[nodiscard]] inline std::uint32_t EquipmentDegradePercent(
    const CharacterCore&          character,
    const CharacterInventoryItem& owned,
    const MapLuaItemEntry&        item)
{
    if (item.durability > 0 && owned.modifiers.has_value() && owned.modifiers->durability == 0)
    {
        return 0;
    }
    if (!EquipmentTribeAdmits(item.equipTribe, character.tribe))
    {
        return 0;
    }
    const ClassId       skill         = character.currentJob != kNoClassId ? character.currentJob : character.parameters.mainSkill;
    const std::uint32_t compatibility = ItemCompatibilityPercent(item.compatibility, ClassIdValue<std::uint8_t>(skill));
    if (compatibility == 0)
    {
        return 0;
    }
    const std::int32_t level = std::max<std::int32_t>(
        character.classLevels.GetLevelForClassId(character.parameters.mainSkill).value_or(1), 1);
    const std::int32_t gap = item.equipmentLevel - level;
    if (gap <= 0)
    {
        return compatibility;
    }
    if (item.levelType == 1)
    {
        return 0;
    }
    // Item level bands 31 and up, 11 to 30, 10 and below; the gap caps at 7.
    constexpr std::array<std::array<std::uint32_t, 7>, 3> kLevelPercent = { {
        { 70, 60, 50, 40, 30, 20, 10 },
        { 90, 80, 70, 60, 50, 40, 30 },
        { 90, 85, 80, 75, 70, 60, 50 },
    } };
    std::size_t                                           band          = 2;
    if (item.equipmentLevel >= 31)
    {
        band = 0;
    }
    else if (item.equipmentLevel >= 11)
    {
        band = 1;
    }
    const auto         step   = static_cast<std::size_t>(std::min(gap, 7) - 1);
    const std::int32_t factor = static_cast<std::int32_t>(kLevelPercent[band][step] + compatibility) - 100;
    return static_cast<std::uint32_t>(std::clamp(factor, 10, 100));
}

} // namespace bahamut::map
