#pragma once

#include "db/database.h"
#include "environment/region_weather_pool.h"

#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetRegionWeatherPoolsSql =
    "SELECT region_id, weather_id FROM region_weather_pool ORDER BY region_id, weather_id";

enum class RegionWeatherPoolsError
{
    None,
    QueryFailed,
    InvalidRow
};

struct RegionWeatherPoolsResult
{
    RegionWeatherPoolsError        error = RegionWeatherPoolsError::None;
    db::DbStatus                   dbStatus;
    std::vector<RegionWeatherPool> pools;

    [[nodiscard]] bool Succeeded() const;
};

class QueryRegionWeatherPools final
{
public:
    [[nodiscard]] RegionWeatherPoolsResult GetRegionWeatherPools();
};

} // namespace bahamut::map
