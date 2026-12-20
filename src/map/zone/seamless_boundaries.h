#pragma once

#include "db/database.h"
#include "zone/seamless_boundary.h"

#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMapSeamlessBoundariesSql =
    "SELECT id, region_id, zone1_id, zone2_id, "
    "zone1_bounding_box_x1, zone1_bounding_box_z1, "
    "zone1_bounding_box_x2, zone1_bounding_box_z2, "
    "zone2_bounding_box_x1, zone2_bounding_box_z1, "
    "zone2_bounding_box_x2, zone2_bounding_box_z2, "
    "merge_bounding_box_x1, merge_bounding_box_z1, "
    "merge_bounding_box_x2, merge_bounding_box_z2, "
    "zone1_bounding_box_height_min, zone1_bounding_box_height_max, "
    "zone2_bounding_box_height_min, zone2_bounding_box_height_max, "
    "merge_bounding_box_height_min, merge_bounding_box_height_max "
    "FROM seamless_zone_change_bounds "
    "ORDER BY id";

enum class SeamlessBoundariesError
{
    None,
    QueryFailed,
    InvalidRow
};

struct SeamlessBoundariesResult
{
    SeamlessBoundariesError       error = SeamlessBoundariesError::None;
    db::DbStatus                  dbStatus;
    std::vector<SeamlessBoundary> boundaries;

    [[nodiscard]] bool Succeeded() const;
};

class QuerySeamlessBoundaries final
{
public:
    [[nodiscard]] SeamlessBoundariesResult GetSeamlessBoundaries();
};

} // namespace bahamut::map
