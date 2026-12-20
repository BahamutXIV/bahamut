#include "parley_actions.h"
#include "command/action_metadata.h"
#include "command/action_owner.h"

#include <algorithm>
#include <array>

namespace bahamut::map
{
namespace
{

#include "parley_actions.generated.inc"

}

std::span<const ParleyAction> GetParleyActions()
{
    return kDefinitions;
}

const ParleyAction* FindParleyAction(std::uint32_t id)
{
    const auto found = std::lower_bound(kDefinitions.begin(), kDefinitions.end(), id, [](const ParleyAction& entry, std::uint32_t value)
                                        {
                                            return entry.id < value;
                                        });
    return found != kDefinitions.end() && found->id == id ? &*found : nullptr;
}

std::vector<ParleyAction> LoadParleyActionsList()
{
    std::vector<ParleyAction> definitions;
    const auto                readRow = [&definitions](const ActionMetadata& metadata, const db::ResultSet&)
    {
        const auto* source = FindParleyAction(metadata.id);
        if (!source)
        {
            return false;
        }
        ParleyAction action = *source;
        ApplyActionMetadata(action, metadata);
        definitions.push_back(std::move(action));
        return true;
    };
    ReadActionMetadataRows("SELECT id, class_job, level, recast_time FROM actions WHERE family = 'parley' ORDER BY id", 4, "parley_actions definition query failed", "parley_actions has an invalid definition", readRow);
    return definitions;
}

} // namespace bahamut::map
