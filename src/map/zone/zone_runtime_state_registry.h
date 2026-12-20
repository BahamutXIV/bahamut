#pragma once

#include "zone/zone_runtime_state.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

class ZoneRuntimeStateRegistry final : public NavmeshProviderLookup
{
public:
    [[nodiscard]] ZoneRuntimeState&       GetOrCreate(std::uint32_t zoneId);
    [[nodiscard]] const ZoneRuntimeState* Get(std::uint32_t zoneId) const;
    [[nodiscard]] const NavmeshProvider&  ProviderForZone(std::uint32_t zoneId) const override;

private:
    std::unordered_map<std::uint32_t, ZoneRuntimeState> zones_;
    StraightLineNavmesh                                 fallbackProvider_;
};

} // namespace bahamut::map
