#include "mob_transitions.h"
#include "command/action_metadata.h"

#include <algorithm>
#include <array>

namespace bahamut::map
{
namespace
{

#include "mob_transitions.generated.inc"

}

bool IsMobTransition(std::uint32_t id)
{
    return std::binary_search(kDefinitions.begin(), kDefinitions.end(), id);
}

void ValidateMobTransitionRows()
{
    const auto readRow = [](const ActionMetadata& metadata, const db::ResultSet&)
    {
        return IsMobTransition(metadata.id);
    };
    ReadActionMetadataRows("SELECT id, class_job, level, recast_time FROM actions WHERE family = 'mob_transition' ORDER BY id", 4, "mob_transitions definition query failed", "mob_transitions has an invalid definition", readRow);
}

} // namespace bahamut::map
