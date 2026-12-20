#pragma once

#include "db/database.h"
#include "map_lua_guildleve_data.h"

#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetGuildlevesSql =
    "SELECT id, class_type, location, level, aetheryte, plate_id, border_id, "
    "objective, party_recommended, target_location, authority, time_limit, "
    "skill, favor_count, aim_num1, aim_num2, aim_num3, aim_num4, item1, "
    "item2, item3, item4, mob1, mob2, mob3, mob4, faction_credit_required "
    "FROM guildleve "
    "ORDER BY id";

inline constexpr std::string_view kGetLocalGuildlevesSql =
    "SELECT id, plate_id, border_id, recommended_class, issuing_location, "
    "guildleve_location, delivery_display_name, unk1, unk2, unk3, "
    "unk4, objective_item_id1, objective_quantity1, number_of_attempts1, recommended_level1, "
    "reward_item_id1, reward_quantity1, objective_item_id2, objective_quantity2, number_of_attempts2, "
    "recommended_level2, reward_item_id2, reward_quantity2, objective_item_id3, objective_quantity3, "
    "number_of_attempts3, recommended_level3, reward_item_id3, reward_quantity3, objective_item_id4, "
    "objective_quantity4, number_of_attempts4, recommended_level4, reward_item_id4, reward_quantity4 FROM passive_guildleve_craft ORDER BY id";

enum class GuildlevesError
{
    None,
    QueryFailed,
    InvalidRow
};

struct GuildlevesResult
{
    GuildlevesError                   error = GuildlevesError::None;
    db::DbStatus                      dbStatus;
    std::vector<MapLuaGuildleveEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

struct LocalGuildlevesResult
{
    GuildlevesError                        error = GuildlevesError::None;
    db::DbStatus                           dbStatus;
    std::vector<MapLuaLocalGuildleveEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

class QueryGuildleves
{
public:
    [[nodiscard]] GuildlevesResult      GetGuildleves();
    [[nodiscard]] LocalGuildlevesResult GetLocalGuildleves(
        std::span<const MapLuaGuildleveEntry> generalCatalog);
};

} // namespace bahamut::map
