#pragma once

#include "zone/zone_entrance.h"

#include <cstdint>
#include <vector>

namespace bahamut::map
{

// Lowest registered entrance by zone id. Zero means no entrance.
[[nodiscard]] std::vector<std::int32_t> MakeZoneEntranceDefaultsFromRegistry(
    const ZoneEntranceRegistry& entranceRegistry);

} // namespace bahamut::map
