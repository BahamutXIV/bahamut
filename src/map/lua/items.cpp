#include "items.h"

#include "utils/result_set_columns.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<std::int32_t> readInt32(const db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const std::int64_t wide = rset.Get<std::int64_t>(key);
    if (wide < std::numeric_limits<std::int32_t>::min() || wide > std::numeric_limits<std::int32_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::int32_t>(wide);
}

[[nodiscard]] std::optional<std::uint16_t> readUInt16(const db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const std::int64_t wide = rset.Get<std::int64_t>(key);
    if (wide < 0 || wide > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(wide);
}

[[nodiscard]] std::optional<std::uint32_t> readUInt32(const db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const std::int64_t wide = rset.Get<std::int64_t>(key);
    if (wide < 0 || static_cast<std::uint64_t>(wide) > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(wide);
}

// Absent, null and out-of-range float columns read as zero.
[[nodiscard]] std::int32_t readRoundedInt32(const db::ResultSet& rset, const std::string& key)
{
    if (!HasColumn(rset, key) || rset.IsNull(key))
    {
        return 0;
    }
    const double value = rset.Get<double>(key);
    if (!std::isfinite(value) || value < std::numeric_limits<std::int32_t>::min() ||
        value > std::numeric_limits<std::int32_t>::max())
    {
        return 0;
    }
    return static_cast<std::int32_t>(std::lround(value));
}

[[nodiscard]] std::int32_t readOptionalInt32(
    const db::ResultSet& rset,
    const std::string&   key)
{
    if (!HasColumn(rset, key))
    {
        return 0;
    }

    return readInt32(rset, key).value_or(0);
}

[[nodiscard]] std::uint32_t readOptionalUInt32(
    const db::ResultSet& rset,
    const std::string&   key)
{
    return rset.IsNull(key) ? 0U : rset.Get<std::uint32_t>(key);
}

[[nodiscard]] std::optional<MapLuaItemEntry> makeItemEntry(const db::ResultSet& rset)
{
    if (rset.IsNull("item_id") || rset.IsNull("name") || rset.IsNull("category") || rset.IsNull("max_stack") || rset.IsNull("is_rare") || rset.IsNull("is_exclusive"))
    {
        return std::nullopt;
    }

    std::optional<std::int32_t>  sellPrice  = readInt32(rset, "sell_price");
    std::optional<std::int32_t>  mainSkill  = readInt32(rset, "main_skill");
    std::optional<std::int32_t>  kind       = readInt32(rset, "kind");
    std::optional<std::uint32_t> durability = readUInt32(rset, "durability");
    if (!sellPrice.has_value() || !mainSkill.has_value() || !kind.has_value() || !durability.has_value())
    {
        return std::nullopt;
    }

    MapLuaItemEntry entry;
    entry.itemId                = rset.Get<std::uint32_t>("item_id");
    entry.name                  = rset.Get<std::string>("name");
    entry.category              = rset.Get<std::string>("category");
    entry.maxStack              = rset.Get<std::uint32_t>("max_stack");
    entry.sellPrice             = *sellPrice;
    entry.rarity                = readOptionalInt32(rset, "rarity");
    entry.mainSkill             = *mainSkill;
    entry.kind                  = *kind;
    entry.materializeTable      = readOptionalInt32(rset, "materialize_table");
    entry.materiaRowId          = readOptionalInt32(rset, "materia_row_id");
    entry.materiaBindPermission = readOptionalInt32(rset, "materia_bind_permission") != 0;
    if (rset.ColumnCount() > 7U)
    {
        if (std::optional<std::uint16_t> damagePower = readUInt16(rset, "damage_power"))
        {
            entry.weaponDamagePower = *damagePower;
        }
    }
    if (HasColumn(rset, "ammo_virtual_damage_power"))
    {
        if (std::optional<std::uint16_t> ammoPower = readUInt16(rset, "ammo_virtual_damage_power"))
        {
            entry.ammoVirtualDamagePower = *ammoPower;
        }
    }
    if (HasColumn(rset, "weapon_frequency"))
    {
        if (std::optional<std::uint16_t> frequency = readUInt16(rset, "weapon_frequency"))
        {
            entry.weaponFrequency = *frequency;
        }
    }
    const auto readToolStat = [&rset](const std::string& column, std::uint16_t& destination)
    {
        if (HasColumn(rset, column))
        {
            destination = readUInt16(rset, column).value_or(0);
        }
    };
    readToolStat("craft_processing", entry.toolCraftsmanship);
    readToolStat("craft_magic_processing", entry.toolMagicCraftsmanship);
    readToolStat("craft_process_control", entry.toolControl);
    readToolStat("harvest_potency", entry.toolGathering);
    readToolStat("harvest_limit", entry.toolOutput);
    readToolStat("harvest_rate", entry.toolPerception);
    if (rset.ColumnCount() > 8U && !rset.IsNull("damage_interval"))
    {
        const double intervalSeconds = rset.Get<double>("damage_interval");
        if (std::isfinite(intervalSeconds) && intervalSeconds > 0.0)
        {
            const double intervalMillis = intervalSeconds * 1000.0;
            if (std::isfinite(intervalMillis) && intervalMillis >= 1.0 &&
                intervalMillis < static_cast<double>(std::numeric_limits<std::int64_t>::max()))
            {
                entry.damageIntervalMs = static_cast<std::uint64_t>(std::llround(intervalMillis));
            }
        }
    }
    entry.isRare                      = rset.Get<std::uint32_t>("is_rare") != 0;
    entry.isExclusive                 = rset.Get<std::uint32_t>("is_exclusive") != 0;
    entry.graphicWeaponId             = readOptionalUInt32(rset, "weapon_id");
    entry.graphicEquipmentId          = readOptionalUInt32(rset, "equipment_id");
    entry.graphicVariantId            = readOptionalUInt32(rset, "variant_id");
    entry.graphicColorId              = readOptionalUInt32(rset, "color_id");
    entry.extraGraphicWeaponId        = readOptionalUInt32(rset, "off_hand_weapon_id");
    entry.extraGraphicEquipmentId     = readOptionalUInt32(rset, "off_hand_equipment_id");
    entry.extraGraphicVariantId       = readOptionalUInt32(rset, "off_hand_variant_id");
    entry.equipPoint                  = rset.IsNull("equip_point")
                                            ? 0
                                            : rset.Get<std::int32_t>("equip_point");
    entry.durability                  = *durability;
    std::optional<std::int32_t> level = HasColumn(rset, "equipment_level")
                                            ? readInt32(rset, "equipment_level")
                                            : std::nullopt;
    if (!level.has_value() && HasColumn(rset, "level"))
    {
        level = readInt32(rset, "level");
    }
    if (!level.has_value() || *level < 0)
    {
        return std::nullopt;
    }
    entry.equipmentLevel        = *level;
    entry.levelType             = readOptionalInt32(rset, "level_type");
    entry.compatibility         = readOptionalInt32(rset, "compatibility");
    entry.equipTribe            = HasColumn(rset, "equip_tribe") ? readInt32(rset, "equip_tribe").value_or(29) : 29;
    entry.repairSkill           = readOptionalInt32(rset, "repair_skill");
    entry.repairItem            = readOptionalUInt32(rset, "repair_item");
    entry.repairItemQuantity    = readOptionalUInt32(rset, "repair_item_quantity");
    entry.isEquipment           = !rset.IsNull("equipment_item_id");
    entry.isRepairable          = entry.isEquipment && entry.maxStack == 1 &&
                                  entry.durability > 0 &&
                                  entry.repairSkill > 0 && entry.repairItem != 0 &&
                                  entry.repairItemQuantity >= 1 &&
                                  entry.repairItemQuantity <= 8;
    entry.repairLevel           = readOptionalInt32(rset, "repair_level");
    entry.repairLicense         = readOptionalInt32(rset, "repair_license");
    entry.armorDefense          = readInt32(rset, "armor_defense").value_or(0);
    entry.effectRate            = readRoundedInt32(rset, "effect_rate");
    entry.effectMagnitude       = readRoundedInt32(rset, "effect_magnitude");
    entry.isUseable             = readOptionalInt32(rset, "is_usable") != 0;
    entry.effectDurationSeconds = static_cast<std::uint32_t>(std::max(0, readRoundedInt32(rset, "effect_duration")));
    entry.recastSeconds         = static_cast<std::uint32_t>(std::max(0, readRoundedInt32(rset, "recast_time")));
    if (HasColumn(rset, "param_bonus_type1"))
    {
        entry.conditionId               = readInt32(rset, "param_bonus_type1").value_or(-1);
        entry.conditionValue            = readInt32(rset, "param_bonus_value1").value_or(0);
        entry.conditionalParameterId    = readInt32(rset, "param_bonus_type2").value_or(-1);
        entry.conditionalParameterValue = readInt32(rset, "param_bonus_value2").value_or(0);
    }
    if (HasColumn(rset, "param_bonus_type4"))
    {
        entry.hqParameterId    = readInt32(rset, "param_bonus_type4").value_or(-1);
        entry.hqParameterValue = readInt32(rset, "param_bonus_value4").value_or(0);
    }
    for (std::size_t index = 0; index < entry.wornParameterIds.size(); ++index)
    {
        const std::string suffix = std::to_string(index + 5);
        entry.wornParameterIds[index] =
            readInt32(rset, "param_bonus_type" + suffix).value_or(-1);
        entry.wornParameterValues[index] =
            readInt32(rset, "param_bonus_value" + suffix).value_or(0);
    }
    return entry;
}

} // namespace

bool ItemsResult::Succeeded() const
{
    return error == ItemsError::None && dbStatus.Succeeded();
}

ItemsResult QueryItems::GetItems()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetItemsSql));
    if (rset == nullptr)
    {
        return { ItemsError::QueryFailed, { db::DbError::QueryFailed, "item query failed" }, {} };
    }

    ItemsResult result;
    for (std::size_t rowIndex = 0; rset->Next(); ++rowIndex)
    {
        std::optional<MapLuaItemEntry> entry = makeItemEntry(*rset);
        if (!entry.has_value())
        {
            // Include the item id when reporting a malformed row.
            const std::string itemText = rset->IsNull("item_id")
                                             ? std::string("unavailable")
                                             : std::to_string(rset->Get<std::uint32_t>("item_id"));
            return {
                ItemsError::InvalidRow,
                { db::DbError::QueryFailed,
                  "item query returned an invalid row (index " + std::to_string(rowIndex) + ", item id " + itemText + ")" },
                {}
            };
        }

        result.entries.push_back(std::move(*entry));
    }

    return result;
}

} // namespace bahamut::map
