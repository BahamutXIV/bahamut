#pragma once

#include "zone/zone_definition.h"
#include "zone/zone_registry.h"

#include <cstdint>
#include <vector>

// Internal linkage: other test files define their own MakeZoneRegistry.
namespace
{

inline bahamut::map::ZoneDefinition MakeZone(std::uint32_t id)
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = id;
    zone.zoneName  = "sea0Field01";
    zone.regionId  = 101;
    zone.classPath = "/Area/Zone/ZoneMasterSeaS0";
    return zone;
}

inline bahamut::map::ZoneRegistry MakeZoneRegistry(std::vector<std::uint32_t> zoneIds = { 23001 })
{
    bahamut::map::ZoneRegistry registry;
    for (std::uint32_t zoneId : zoneIds)
    {
        (void)registry.AddZone(MakeZone(zoneId));
    }

    return registry;
}

} // namespace
