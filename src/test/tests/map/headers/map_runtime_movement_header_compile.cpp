#include "map/map_runtime_movement.h"

namespace bahamut::map
{

class MapRuntimeSocial;

} // namespace bahamut::map

namespace
{

template <typename T>
concept CompleteType = requires { sizeof(T); };

static_assert(!CompleteType<bahamut::map::MapRuntime>, "map_runtime_movement.h must not define MapRuntime");
static_assert(!CompleteType<bahamut::map::MapRuntimeSocial>, "map_runtime_movement.h must not define MapRuntimeSocial");
static_assert(!CompleteType<bahamut::map::MapRuntimeInventory>, "map_runtime_movement.h must not define MapRuntimeInventory");
static_assert(CompleteType<bahamut::map::MapRuntimeMovement>, "map_runtime_movement.h must define MapRuntimeMovement");

} // namespace
