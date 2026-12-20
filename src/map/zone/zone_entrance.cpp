#include "zone/zone_entrance.h"

#include <utility>

namespace bahamut::map
{

std::span<const ZoneEntrance> ZoneEntranceRegistry::Entrances() const
{
    return entrances_;
}

const ZoneEntrance* ZoneEntranceRegistry::GetEntrance(std::uint32_t entranceId) const
{
    auto entrance = entranceToIndex_.find(entranceId);
    if (entrance == entranceToIndex_.end())
    {
        return nullptr;
    }

    return &entrances_[entrance->second];
}

std::size_t ZoneEntranceRegistry::EntranceCount() const
{
    return entrances_.size();
}

ZoneEntranceRegistryError ZoneEntranceRegistry::AddEntrance(ZoneEntrance entrance)
{
    if (entranceToIndex_.contains(entrance.id))
    {
        return ZoneEntranceRegistryError::DuplicateEntranceId;
    }

    const std::size_t index       = entrances_.size();
    entranceToIndex_[entrance.id] = index;
    entrances_.push_back(std::move(entrance));
    return ZoneEntranceRegistryError::None;
}

bool ZoneEntranceRegistryBuildResult::Succeeded() const
{
    return registry.has_value() && error == ZoneEntranceRegistryError::None;
}

ZoneEntranceRegistryBuildResult BuildZoneEntranceRegistry(
    std::span<const ZoneEntrance> entrances)
{
    ZoneEntranceRegistry registry;
    for (const ZoneEntrance& entrance : entrances)
    {
        ZoneEntranceRegistryError error = registry.AddEntrance(entrance);
        if (error != ZoneEntranceRegistryError::None)
        {
            return { std::nullopt, error, entrance.id };
        }
    }

    return { std::move(registry), ZoneEntranceRegistryError::None, 0 };
}

} // namespace bahamut::map
