#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace bahamut::map
{

[[nodiscard]] inline constexpr std::uint32_t PackItemGraphic(
    std::uint32_t weaponId,
    std::uint32_t equipmentId,
    std::uint32_t variantId,
    std::uint32_t colorId)
{
    const std::uint32_t mixedVariantId =
        weaponId == 0 ? (((variantId & 0x1FU) << 5U) | (colorId & 0x1FU))
                      : variantId;
    return ((weaponId & 0x3FFU) << 20U) |
           ((equipmentId & 0x3FFU) << 10U) |
           (mixedVariantId & 0x3FFU);
}

struct MapLuaItemEntry
{
    std::uint32_t itemId = 0;
    std::string   name;
    std::string   category;
    std::uint32_t maxStack    = 0;
    std::int32_t  sellPrice   = 0;
    bool          isRare      = false;
    bool          isExclusive = false;
    // Weapon damage_power, when present. Zero denotes a nonweapon or an
    // invalid value and lets combat use its internal player fallback.
    std::uint16_t weaponDamagePower = 0;
    // Normalized weapon.damage_interval seconds, in integer milliseconds.
    // Zero denotes a missing or invalid interval and lets combat use its
    // internal player fallback.
    std::uint64_t damageIntervalMs        = 0;
    std::int32_t  mainSkill               = 0;
    std::uint32_t graphicWeaponId         = 0;
    std::uint32_t graphicEquipmentId      = 0;
    std::uint32_t graphicVariantId        = 0;
    std::uint32_t graphicColorId          = 0;
    std::uint32_t extraGraphicWeaponId    = 0;
    std::uint32_t extraGraphicEquipmentId = 0;
    std::uint32_t extraGraphicVariantId   = 0;
    std::int32_t  equipPoint              = 0;
    std::uint32_t durability              = 0;
    std::int32_t  equipmentLevel          = -1;
    // Item level type is kept distinct from the numeric level because the
    // client uses the type to distinguish class/job level requirements.
    std::int32_t levelType = 0;
    // Compatibility is the catalog restriction code.  Only restrictions with
    // an established server rule should be interpreted by map runtime code.
    std::int32_t compatibility = 0;
    // Equipment sheet column 70; 29 admits every tribe and 0 admits none.
    std::int32_t  equipTribe         = 29;
    std::int32_t  repairSkill        = 0;
    std::uint32_t repairItem         = 0;
    std::uint32_t repairItemQuantity = 0;
    bool          isEquipment        = false;
    bool          isRepairable       = false;
    std::int32_t  repairLevel        = 0;
    std::int32_t  repairLicense      = 0;
    std::int32_t  armorDefense       = 0;
    // Item-sheet effect rate and magnitude, rounded; dispatch reads a shield's as its block rate and strength.
    std::int32_t effectRate      = 0;
    std::int32_t effectMagnitude = 0;
    // Equipment columns 77/78, worn only at high quality.
    std::int32_t hqParameterId    = -1;
    std::int32_t hqParameterValue = 0;
    // Equipment columns 71-74: a set or Sanction condition and the stat it grants.
    std::int32_t conditionId               = -1;
    std::int32_t conditionValue            = 0;
    std::int32_t conditionalParameterId    = -1;
    std::int32_t conditionalParameterValue = 0;
    // Only the six worn append pairs; condition, special and HQ pairs are separate.
    std::array<std::int32_t, 6> wornParameterIds{ -1, -1, -1, -1, -1, -1 };
    std::array<std::int32_t, 6> wornParameterValues{};
    std::int32_t                kind             = 0;
    std::int32_t                materializeTable = 0;
    std::int32_t                materiaRowId     = 0;
    // Equipment column 138, the meld permission.
    bool materiaBindPermission = false;
    // weapon.ammo_virtual_damage_power: the ammunition damage a bow adds to a
    // weaponskill. Zero for every other item.
    std::uint16_t ammoVirtualDamagePower = 0;
    // weapon.frequency: base hits per auto-attack swing (fists swing twice).
    // Zero for a nonweapon; combat treats it as one.
    std::uint16_t weaponFrequency = 0;
    // Tool columns of the weapon sheet; only a primary tool contributes them.
    std::uint16_t toolCraftsmanship      = 0;
    std::uint16_t toolMagicCraftsmanship = 0;
    std::uint16_t toolControl            = 0;
    std::uint16_t toolGathering          = 0;
    std::uint16_t toolOutput             = 0;
    std::uint16_t toolPerception         = 0;
    // item.rarity catalog column; gathering selectors weigh it with item level.
    std::int32_t rarity = 0;
    // item.is_usable and the item-sheet effect duration / recast, in seconds.
    // Food without a generated effect profile reads these.
    bool          isUseable             = false;
    std::uint32_t effectDurationSeconds = 0;
    std::uint32_t recastSeconds         = 0;

    [[nodiscard]] std::uint32_t PackedGraphic() const
    {
        return PackItemGraphic(
            graphicWeaponId,
            graphicEquipmentId,
            graphicVariantId,
            graphicColorId);
    }

    [[nodiscard]] std::uint32_t PackedExtraGraphic() const
    {
        return PackItemGraphic(
            extraGraphicWeaponId,
            extraGraphicEquipmentId,
            extraGraphicVariantId,
            0);
    }
};

} // namespace bahamut::map
