#include "zone/zone_runtime_state_registry.h"

namespace bahamut::map
{

ZoneRuntimeState& ZoneRuntimeStateRegistry::GetOrCreate(const std::uint32_t zoneId)
{
    auto [iter, inserted] = zones_.try_emplace(zoneId);
    if (inserted)
    {
        iter->second.zoneId = zoneId;
    }
    return iter->second;
}

const ZoneRuntimeState* ZoneRuntimeStateRegistry::Get(const std::uint32_t zoneId) const
{
    const auto found = zones_.find(zoneId);
    return found != zones_.end() ? &found->second : nullptr;
}

const NavmeshProvider& ZoneRuntimeStateRegistry::ProviderForZone(const std::uint32_t zoneId) const
{
    const ZoneRuntimeState* state = Get(zoneId);
    if (state != nullptr && state->navmeshProvider != nullptr)
    {
        return *state->navmeshProvider;
    }
    return fallbackProvider_;
}

} // namespace bahamut::map
