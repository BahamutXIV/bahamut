#include "zone_server.h"

#include <algorithm>
#include <utility>

namespace bahamut::world
{

ZoneServer::ZoneServer(ZoneEndpoint endpoint, std::uint32_t firstZoneId)
: endpoint_(std::move(endpoint))
{
    ownedZoneIds_.push_back(firstZoneId);
}

const ZoneEndpoint& ZoneServer::Endpoint() const
{
    return endpoint_;
}

std::span<const std::uint32_t> ZoneServer::OwnedZoneIds() const
{
    return ownedZoneIds_;
}

bool ZoneServer::OwnsZone(std::uint32_t zoneId) const
{
    return std::find(ownedZoneIds_.begin(), ownedZoneIds_.end(), zoneId) != ownedZoneIds_.end();
}

void ZoneServer::AddLoadedZone(std::uint32_t zoneId)
{
    ownedZoneIds_.push_back(zoneId);
}

} // namespace bahamut::world
