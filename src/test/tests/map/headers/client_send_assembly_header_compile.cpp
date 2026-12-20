#include "map/client_send_assembly.h"

namespace bahamut::map
{

class MapRuntime;

}

namespace
{

template <typename T>
concept CompleteType = requires { sizeof(T); };

static_assert(!CompleteType<bahamut::map::MapRuntime>, "client_send_assembly.h must not define MapRuntime");

} // namespace
