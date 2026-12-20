#include "environment/region_weather_pools.h"

#include "db/row_readers.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace bahamut::map
{

bool RegionWeatherPoolsResult::Succeeded() const
{
    return error == RegionWeatherPoolsError::None && dbStatus.Succeeded();
}

RegionWeatherPoolsResult QueryRegionWeatherPools::GetRegionWeatherPools()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetRegionWeatherPoolsSql));
    if (rset == nullptr)
    {
        return { RegionWeatherPoolsError::QueryFailed, { db::DbError::QueryFailed, "region_weather_pool query failed" }, {} };
    }

    RegionWeatherPoolsResult result;

    std::uint16_t              currentRegion = 0;
    bool                       haveRegion    = false;
    std::vector<std::uint16_t> currentWeathers;

    const auto flush = [&]()
    {
        if (haveRegion && !currentWeathers.empty())
        {
            RegionWeatherPool pool;
            pool.regionId   = currentRegion;
            pool.weatherIds = std::move(currentWeathers);
            result.pools.push_back(std::move(pool));
        }
        currentWeathers.clear();
    };

    while (rset->Next())
    {
        std::optional<std::uint16_t> regionId  = ReadUInt16(*rset, "region_id");
        std::optional<std::uint16_t> weatherId = ReadUInt16(*rset, "weather_id");
        if (!regionId.has_value() || !weatherId.has_value())
        {
            return {
                RegionWeatherPoolsError::InvalidRow,
                { db::DbError::QueryFailed, "region_weather_pool query returned an invalid row" },
                {}
            };
        }

        if (!haveRegion || *regionId != currentRegion)
        {
            flush();
            currentRegion = *regionId;
            haveRegion    = true;
        }
        currentWeathers.push_back(*weatherId);
    }
    flush();

    return result;
}

} // namespace bahamut::map
