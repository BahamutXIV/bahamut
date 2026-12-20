#pragma once

#include "navigation/navmesh_loader.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace bahamut::map
{

struct ZoneRuntimeState
{
    std::uint32_t                    zoneId = 0;
    std::optional<NavmeshHandle>     navmesh;
    std::unique_ptr<NavmeshProvider> navmeshProvider;
};

} // namespace bahamut::map
