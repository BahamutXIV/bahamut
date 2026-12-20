#include "map/map_runtime_social.h"

namespace
{

template <typename T>
concept CompleteType = requires { sizeof(T); };

static_assert(!CompleteType<bahamut::map::MapRuntime>, "map_runtime_social.h must not define MapRuntime");
static_assert(CompleteType<bahamut::map::MapRuntimeSocial>, "map_runtime_social.h must define MapRuntimeSocial");

} // namespace
