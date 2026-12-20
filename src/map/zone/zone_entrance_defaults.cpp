#include "zone_entrance_defaults.h"

#include <algorithm>

namespace bahamut::map
{

std::vector<std::int32_t> MakeZoneEntranceDefaultsFromRegistry(
    const ZoneEntranceRegistry& entranceRegistry)
{
    std::uint32_t maxZoneId = 0;
    for (const ZoneEntrance& entrance : entranceRegistry.Entrances())
    {
        maxZoneId = std::max(maxZoneId, entrance.zoneId);
    }

    // Prefer the lowest public entrance. Use private entrances only as fallback.
    std::vector<std::int32_t> publicDefaults(static_cast<std::size_t>(maxZoneId) + 1, 0);
    std::vector<std::int32_t> anyDefaults(static_cast<std::size_t>(maxZoneId) + 1, 0);
    for (const ZoneEntrance& entrance : entranceRegistry.Entrances())
    {
        const bool isPublic =
            !entrance.privateAreaName.has_value() || entrance.privateAreaName->empty();

        std::int32_t& anySlot = anyDefaults[entrance.zoneId];
        if (anySlot == 0 || entrance.id < static_cast<std::uint32_t>(anySlot))
        {
            anySlot = static_cast<std::int32_t>(entrance.id);
        }

        if (isPublic)
        {
            std::int32_t& publicSlot = publicDefaults[entrance.zoneId];
            if (publicSlot == 0 || entrance.id < static_cast<std::uint32_t>(publicSlot))
            {
                publicSlot = static_cast<std::int32_t>(entrance.id);
            }
        }
    }

    std::vector<std::int32_t> defaults(static_cast<std::size_t>(maxZoneId) + 1, 0);
    for (std::size_t zoneId = 0; zoneId < defaults.size(); ++zoneId)
    {
        defaults[zoneId] = publicDefaults[zoneId] != 0 ? publicDefaults[zoneId] : anyDefaults[zoneId];
    }

    return defaults;
}

} // namespace bahamut::map
