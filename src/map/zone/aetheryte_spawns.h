#pragma once

#include "db/database.h"
#include "zone/aetheryte_spawn.h"

#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetAetheryteSpawnsSql =
    "SELECT aetheryte_id, position_x, position_y, position_z, rotation, zone_id "
    "FROM aetheryte_spawns ORDER BY aetheryte_id";

enum class AetheryteSpawnsError
{
    None,
    QueryFailed,
    InvalidRow
};

struct AetheryteSpawnsResult
{
    AetheryteSpawnsError        error = AetheryteSpawnsError::None;
    db::DbStatus                dbStatus;
    std::vector<AetheryteSpawn> spawns;

    [[nodiscard]] bool Succeeded() const;
};

class QueryAetheryteSpawns final
{
public:
    [[nodiscard]] AetheryteSpawnsResult GetAetheryteSpawns();
};

} // namespace bahamut::map
