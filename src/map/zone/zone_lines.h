#pragma once

#include "db/database.h"
#include "zone/zone_line.h"

#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMapZoneLinesSql =
    "SELECT id, source_zone_id, "
    "source_bounding_box_x1, source_bounding_box_z1, "
    "source_bounding_box_x2, source_bounding_box_z2, "
    "source_height_min, source_height_max, "
    "destination_zone_id, spawn_type, "
    "destination_x, destination_y, destination_z, "
    "destination_rotation, destination_lateral_spread "
    "FROM zone_lines "
    "ORDER BY id";

enum class ZoneLinesError
{
    None,
    QueryFailed,
    InvalidRow
};

struct ZoneLinesResult
{
    ZoneLinesError        error = ZoneLinesError::None;
    db::DbStatus          dbStatus;
    std::vector<ZoneLine> lines;

    [[nodiscard]] bool Succeeded() const;
};

class QueryZoneLines final
{
public:
    [[nodiscard]] ZoneLinesResult GetZoneLines();
};

} // namespace bahamut::map
