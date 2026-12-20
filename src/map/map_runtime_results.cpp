#include "map_runtime_results.h"

namespace bahamut::map
{

bool MapRuntimeResult::Succeeded() const
{
    return error == MapRuntimeError::None && !events.empty();
}

bool SameZoneMoveRuntimeResult::Succeeded() const
{
    return error == SameZoneMoveRuntimeError::None && plan.Succeeded();
}

bool EventRuntimeResult::Succeeded() const
{
    return error == EventRuntimeError::None;
}

} // namespace bahamut::map
