#include "route_table.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace bahamut::world
{

std::span<const ZoneServer> RouteTable::ZoneServers() const
{
    return zoneServers_;
}

const ZoneServer* RouteTable::GetZoneServer(std::uint32_t zoneId) const
{
    auto found = zoneToServer_.find(zoneId);
    if (found == zoneToServer_.end())
    {
        return nullptr;
    }

    return &zoneServers_[found->second];
}

std::size_t RouteTable::ZoneServerCount() const
{
    return zoneServers_.size();
}

std::size_t RouteTable::ZoneCount() const
{
    return zoneToServer_.size();
}

RouteTableError RouteTable::AddServerZone(const ServerZoneRecord& record)
{
    if (!record.endpoint.has_value())
    {
        return RouteTableError::MissingEndpoint;
    }

    if (zoneToServer_.contains(record.id))
    {
        return RouteTableError::DuplicateZoneId;
    }

    auto found = std::find_if(
        zoneServers_.begin(),
        zoneServers_.end(),
        [&record](const ZoneServer& zoneServer)
        {
            return zoneServer.Endpoint() == *record.endpoint;
        });

    std::size_t zoneServerIndex = 0;
    if (found == zoneServers_.end())
    {
        zoneServers_.emplace_back(*record.endpoint, record.id);
        zoneServerIndex = zoneServers_.size() - 1;
    }
    else
    {
        zoneServerIndex = static_cast<std::size_t>(std::distance(zoneServers_.begin(), found));
        found->AddLoadedZone(record.id);
    }

    zoneToServer_.emplace(record.id, zoneServerIndex);
    return RouteTableError::None;
}

bool RouteTableBuildResult::Succeeded() const
{
    return table.has_value() && error == RouteTableError::None;
}

RouteTableBuildResult BuildRouteTable(std::span<const ServerZoneRecord> records)
{
    RouteTable table;
    for (const ServerZoneRecord& record : records)
    {
        RouteTableError error = table.AddServerZone(record);
        if (error != RouteTableError::None)
        {
            return { std::nullopt, error, record.id };
        }
    }

    return { std::move(table), RouteTableError::None, 0 };
}

} // namespace bahamut::world
