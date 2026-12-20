#include "zone/zone_private_area.h"

#include <functional>
#include <utility>

namespace bahamut::map
{

const ZonePrivateArea* ZonePrivateAreaRegistry::GetPrivateArea(
    std::uint32_t privateAreaId) const
{
    auto found = idToIndex_.find(privateAreaId);
    if (found == idToIndex_.end())
    {
        return nullptr;
    }

    return &privateAreas_[found->second];
}

const ZonePrivateArea* ZonePrivateAreaRegistry::GetPrivateArea(
    std::uint32_t    parentZoneId,
    std::string_view privateAreaName,
    std::uint32_t    privateAreaType) const
{
    ZonePrivateAreaKey key;
    key.parentZoneId    = parentZoneId;
    key.privateAreaName = std::string(privateAreaName);
    key.privateAreaType = privateAreaType;

    auto found = keyToIndex_.find(key);
    if (found == keyToIndex_.end())
    {
        return nullptr;
    }

    return &privateAreas_[found->second];
}

ZonePrivateAreaRegistryError ZonePrivateAreaRegistry::AddPrivateArea(
    ZonePrivateArea privateArea)
{
    if (idToIndex_.contains(privateArea.id))
    {
        return ZonePrivateAreaRegistryError::DuplicatePrivateAreaId;
    }

    ZonePrivateAreaKey key;
    key.parentZoneId    = privateArea.parentZoneId;
    key.privateAreaName = privateArea.privateAreaName;
    key.privateAreaType = privateArea.privateAreaType;
    if (keyToIndex_.contains(key))
    {
        return ZonePrivateAreaRegistryError::DuplicatePrivateAreaKey;
    }

    const std::size_t index     = privateAreas_.size();
    idToIndex_[privateArea.id]  = index;
    keyToIndex_[std::move(key)] = index;
    privateAreas_.push_back(std::move(privateArea));
    return ZonePrivateAreaRegistryError::None;
}

bool ZonePrivateAreaRegistry::ZonePrivateAreaKey::operator==(
    const ZonePrivateAreaKey& other) const
{
    return parentZoneId == other.parentZoneId && privateAreaName == other.privateAreaName && privateAreaType == other.privateAreaType;
}

std::size_t ZonePrivateAreaRegistry::ZonePrivateAreaKeyHash::operator()(
    const ZonePrivateAreaKey& key) const
{
    std::size_t hash = std::hash<std::uint32_t>{}(key.parentZoneId);
    hash ^= std::hash<std::string>{}(key.privateAreaName) + 0x9E3779B9U + (hash << 6U) + (hash >> 2U);
    hash ^= std::hash<std::uint32_t>{}(key.privateAreaType) + 0x9E3779B9U + (hash << 6U) + (hash >> 2U);
    return hash;
}

bool ZonePrivateAreaRegistryBuildResult::Succeeded() const
{
    return registry.has_value() && error == ZonePrivateAreaRegistryError::None;
}

ZonePrivateAreaRegistryBuildResult BuildZonePrivateAreaRegistry(
    std::span<const ZonePrivateArea> privateAreas)
{
    ZonePrivateAreaRegistry registry;
    for (const ZonePrivateArea& privateArea : privateAreas)
    {
        ZonePrivateAreaRegistryError error = registry.AddPrivateArea(privateArea);
        if (error != ZonePrivateAreaRegistryError::None)
        {
            ZonePrivateAreaRegistryBuildResult result;
            result.error           = error;
            result.privateAreaId   = privateArea.id;
            result.parentZoneId    = privateArea.parentZoneId;
            result.privateAreaName = privateArea.privateAreaName;
            result.privateAreaType = privateArea.privateAreaType;
            return result;
        }
    }

    ZonePrivateAreaRegistryBuildResult result;
    result.registry = std::move(registry);
    return result;
}

} // namespace bahamut::map
