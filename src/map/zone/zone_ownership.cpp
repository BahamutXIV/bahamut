#include "zone/zone_ownership.h"

#include <utility>

namespace bahamut::map
{

ZoneOwnership::ZoneOwnership(ZoneEndpoint bindEndpoint)
: bindEndpoint_(std::move(bindEndpoint))
{
}

const ZoneEndpoint& ZoneOwnership::BindEndpoint() const
{
    return bindEndpoint_;
}

bool ZoneOwnership::OwnsZone(std::uint32_t zoneId) const
{
    return zoneSet_.contains(zoneId);
}

std::span<const std::uint32_t> ZoneOwnership::ZoneIds() const
{
    return zoneIds_;
}

void ZoneOwnership::AddZone(std::uint32_t zoneId)
{
    if (zoneSet_.insert(zoneId).second)
    {
        zoneIds_.push_back(zoneId);
    }
}

ZoneOwnership BuildZoneOwnership(
    const ZoneEndpoint&               bindEndpoint,
    std::span<const ServerZoneRecord> records)
{
    ZoneOwnership ownership(bindEndpoint);

    for (const ServerZoneRecord& record : records)
    {
        if (record.endpoint.has_value() && *record.endpoint == bindEndpoint)
        {
            ownership.AddZone(record.id);
        }
    }

    return ownership;
}

} // namespace bahamut::map
