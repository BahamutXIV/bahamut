#pragma once

#include "db/database.h"
#include "map_lua_item_data.h"

#include <string_view>
#include <vector>

namespace bahamut::map
{

// Contains only fields consumed by GetItems.
inline constexpr std::string_view kGetItemsSql =
    "SELECT item.item_id, item.name, item.category, item.max_stack, "
    "item.sell_price, item.rarity, item.is_rare, item.is_exclusive, weapon.damage_power, weapon.damage_interval, "
    "item.main_skill, item_graphics.weapon_id, item_graphics.equipment_id, "
    "item_graphics.variant_id, item_graphics.color_id, "
    "item_graphics.off_hand_weapon_id, "
    "item_graphics.off_hand_equipment_id, "
    "item_graphics.off_hand_variant_id, equipment.equip_point, item.durability, "
    "item.level AS equipment_level, item.level_type, item.compatibility, "
    "equipment.equip_tribe, item.repair_skill, item.repair_item, "
    "item.repair_item_quantity, item.repair_level, item.repair_license, "
    "armor.defense AS armor_defense, "
    "item.effect_rate, item.effect_magnitude, "
    "item.is_usable, item.effect_duration, item.recast_time, "
    "equipment.param_bonus_type1, equipment.param_bonus_value1, "
    "equipment.param_bonus_type2, equipment.param_bonus_value2, "
    "equipment.param_bonus_type4, equipment.param_bonus_value4, "
    "equipment.param_bonus_type5, equipment.param_bonus_value5, "
    "equipment.param_bonus_type6, equipment.param_bonus_value6, "
    "equipment.param_bonus_type7, equipment.param_bonus_value7, "
    "equipment.param_bonus_type8, equipment.param_bonus_value8, "
    "equipment.param_bonus_type9, equipment.param_bonus_value9, "
    "equipment.param_bonus_type10, equipment.param_bonus_value10, "
    "equipment.item_id AS equipment_item_id, item.kind, "
    "equipment.materialize_table, equipment.materia_bind_permission, item.materia_row_id, "
    "weapon.ammo_virtual_damage_power, weapon.frequency AS weapon_frequency, "
    "weapon.craft_processing, weapon.craft_magic_processing, weapon.craft_process_control, "
    "weapon.harvest_potency, weapon.harvest_limit, weapon.harvest_rate "
    "FROM item "
    "LEFT JOIN weapon ON item.item_id = weapon.item_id "
    "LEFT JOIN equipment ON item.item_id = equipment.item_id "
    "LEFT JOIN armor ON item.item_id = armor.item_id "
    "LEFT JOIN item_graphics ON item.item_id = item_graphics.item_id "
    "ORDER BY item.item_id";

enum class ItemsError
{
    None,
    QueryFailed,
    InvalidRow
};

struct ItemsResult
{
    ItemsError                   error = ItemsError::None;
    db::DbStatus                 dbStatus;
    std::vector<MapLuaItemEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

// Loads the item catalog used by GetItems.
class QueryItems
{
public:
    [[nodiscard]] ItemsResult GetItems();
};

} // namespace bahamut::map
