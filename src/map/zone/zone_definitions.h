#pragma once

#include "db/database.h"
#include "zone/zone_definition.h"
#include "zone/zone_record.h"

#include <optional>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMapZoneDefinitionsSql =
    "SELECT id, zone_name, place_name, region_id, class_path, day_music, night_music, battle_music, "
    "is_isolated, is_inn, can_ride_chocobo, can_stealth, is_instance_raid, load_nav_mesh, is_ward "
    "FROM zones "
    "WHERE zone_name IS NOT NULL AND server_ip = ? AND server_port = ? "
    "ORDER BY id";

inline constexpr std::string_view kGetAllMapZoneDefinitionsSql =
    "SELECT id, zone_name, place_name, region_id, class_path, day_music, night_music, battle_music, "
    "is_isolated, is_inn, can_ride_chocobo, can_stealth, is_instance_raid, load_nav_mesh, is_ward "
    "FROM zones "
    "WHERE zone_name IS NOT NULL "
    "ORDER BY id";

enum class ZoneDefinitionsError
{
    None,
    QueryFailed,
    InvalidRow
};

struct ZoneDefinitionsResult
{
    ZoneDefinitionsError        error = ZoneDefinitionsError::None;
    db::DbStatus                dbStatus;
    std::vector<ZoneDefinition> zones;

    [[nodiscard]] bool Succeeded() const;
};

class QueryZoneDefinitions final
{
public:
    QueryZoneDefinitions() = default;
    explicit QueryZoneDefinitions(ZoneEndpoint bindEndpoint);

    [[nodiscard]] ZoneDefinitionsResult GetZoneDefinitions();

private:
    std::optional<ZoneEndpoint> bindEndpoint_;
};

} // namespace bahamut::map
