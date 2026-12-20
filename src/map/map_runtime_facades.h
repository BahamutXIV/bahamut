#pragma once

#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_runtime_social.h"

namespace bahamut::map
{

class MapRuntime;

// Holds the domain facades behind one allocation so map_runtime.h stays free of
// their headers. Only map_runtime.cpp and map_runtime_facades.cpp include it.
class MapRuntimeFacades final
{
public:
    explicit MapRuntimeFacades(MapRuntime& runtime)
    : social(runtime)
    , inventory(runtime)
    , movement(runtime)
    {
    }

    MapRuntimeFacades(const MapRuntimeFacades&)            = delete;
    MapRuntimeFacades& operator=(const MapRuntimeFacades&) = delete;

    MapRuntimeSocial    social;
    MapRuntimeInventory inventory;
    MapRuntimeMovement  movement;
};

} // namespace bahamut::map
