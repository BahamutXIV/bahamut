#include "map/map_diagnostics.h"

namespace bahamut::map
{

class MapRuntime;

}

namespace
{

template <typename T>
concept CompleteType = requires { sizeof(T); };

static_assert(!CompleteType<bahamut::map::MapRuntime>, "map_diagnostics.h must not define MapRuntime");
static_assert(CompleteType<bahamut::map::MapPacketProcessorEvent>, "listener spans need a complete event type");

} // namespace
