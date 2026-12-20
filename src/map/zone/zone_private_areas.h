#pragma once

#include "db/database.h"
#include "zone/zone_private_area.h"

#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMapZonePrivateAreasSql =
    "SELECT id, parent_zone_id, class_path, private_area_name, private_area_type, "
    "day_music, night_music, battle_music "
    "FROM zone_private_areas "
    "WHERE private_area_name IS NOT NULL "
    "ORDER BY id";

enum class ZonePrivateAreasError
{
    None,
    QueryFailed,
    InvalidRow
};

struct ZonePrivateAreasResult
{
    ZonePrivateAreasError        error = ZonePrivateAreasError::None;
    db::DbStatus                 dbStatus;
    std::vector<ZonePrivateArea> privateAreas;

    [[nodiscard]] bool Succeeded() const;
};

class QueryZonePrivateAreas final
{
public:
    [[nodiscard]] ZonePrivateAreasResult GetZonePrivateAreas();
};

} // namespace bahamut::map
