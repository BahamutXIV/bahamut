#include "ipc_client.h"

namespace bahamut::map
{

class MapRuntime;

}

namespace
{

template <typename T>
concept CompleteType = requires { sizeof(T); };

static_assert(!CompleteType<bahamut::map::MapRuntime>, "ipc_client.h must not define MapRuntime");

} // namespace
