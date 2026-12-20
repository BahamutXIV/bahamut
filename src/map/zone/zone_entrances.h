#pragma once

#include "db/database.h"
#include "zone/zone_entrance.h"

#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMapZoneEntrancesSql =
    "SELECT id, zone_id, private_area_name, spawn_type, "
    "spawn_x, spawn_y, spawn_z, spawn_rotation "
    "FROM zone_entrances "
    "ORDER BY id";

enum class ZoneEntrancesError
{
    None,
    QueryFailed,
    InvalidRow
};

struct ZoneEntrancesResult
{
    ZoneEntrancesError        error = ZoneEntrancesError::None;
    db::DbStatus              dbStatus;
    std::vector<ZoneEntrance> entrances;

    [[nodiscard]] bool Succeeded() const;
};

class QueryZoneEntrances final
{
public:
    [[nodiscard]] ZoneEntrancesResult GetZoneEntrances();
};

} // namespace bahamut::map
