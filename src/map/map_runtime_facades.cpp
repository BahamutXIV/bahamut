#include "map_runtime_facades.h"

#include "map_runtime.h"

namespace bahamut::map
{

MapRuntimeSocial& MapRuntime::Social() noexcept
{
    return facades_->social;
}

MapRuntimeInventory& MapRuntime::Inventory() noexcept
{
    return facades_->inventory;
}

const MapRuntimeInventory& MapRuntime::Inventory() const noexcept
{
    return facades_->inventory;
}

MapRuntimeMovement& MapRuntime::Movement() noexcept
{
    return facades_->movement;
}

const MapRuntimeMovement& MapRuntime::Movement() const noexcept
{
    return facades_->movement;
}

} // namespace bahamut::map
