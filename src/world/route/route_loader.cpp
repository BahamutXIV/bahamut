#include "route_loader.h"

#include <utility>

namespace bahamut::world
{

bool RouteTableLoadResult::Succeeded() const
{
    return table.has_value() && dbStatus.Succeeded();
}

RouteTableLoadResult LoadRouteTable()
{
    ServerZoneRecordsResult records = GetServerZones();
    if (!records.Succeeded() || records.records.empty())
    {
        return { std::nullopt, records.dbStatus };
    }

    RouteTableBuildResult routeTable = BuildRouteTable(records.records);
    return { std::move(routeTable.table), records.dbStatus };
}

} // namespace bahamut::world
