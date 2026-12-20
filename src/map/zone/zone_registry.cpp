#include "zone/zone_registry.h"

#include <utility>

namespace bahamut::map
{

std::span<const ZoneDefinition> ZoneRegistry::Zones() const
{
    return zones_;
}

const ZoneDefinition* ZoneRegistry::GetZone(std::uint32_t zoneId) const
{
    const auto zone = zoneToIndex_.find(zoneId);
    return zone != zoneToIndex_.end() ? &zones_[zone->second] : nullptr;
}

std::size_t ZoneRegistry::ZoneCount() const
{
    return zones_.size();
}

ZoneRegistryError ZoneRegistry::AddZone(ZoneDefinition zone)
{
    if (zoneToIndex_.contains(zone.id))
    {
        return ZoneRegistryError::DuplicateZoneId;
    }

    std::size_t index     = zones_.size();
    zoneToIndex_[zone.id] = index;
    zones_.push_back(std::move(zone));
    return ZoneRegistryError::None;
}

bool ZoneRegistryBuildResult::Succeeded() const
{
    return registry.has_value() && error == ZoneRegistryError::None;
}

ZoneRegistryBuildResult BuildZoneRegistry(std::span<const ZoneDefinition> zones)
{
    ZoneRegistry registry;
    for (const ZoneDefinition& zone : zones)
    {
        ZoneRegistryError error = registry.AddZone(zone);
        if (error != ZoneRegistryError::None)
        {
            return { std::nullopt, error, zone.id };
        }
    }

    return { std::move(registry), ZoneRegistryError::None, 0 };
}

} // namespace bahamut::map
