#include "gathering_actions.h"
#include "command/action_metadata.h"
#include "command/action_owner.h"

#include <algorithm>
#include <array>

namespace bahamut::map
{
namespace
{

#include "gathering_actions.generated.inc"

}

std::span<const GatheringAction> GetGatheringActions()
{
    return kDefinitions;
}

const GatheringAction* FindGatheringAction(std::uint32_t id)
{
    const auto found = std::lower_bound(kDefinitions.begin(), kDefinitions.end(), id, [](const GatheringAction& entry, std::uint32_t value)
                                        {
                                            return entry.id < value;
                                        });
    return found != kDefinitions.end() && found->id == id ? &*found : nullptr;
}

std::vector<GatheringAction> LoadGatheringActionsList()
{
    std::vector<GatheringAction> definitions;
    const auto                   readRow = [&definitions](const ActionMetadata& metadata, const db::ResultSet& rows)
    {
        const auto* source = FindGatheringAction(metadata.id);
        if (!source)
        {
            return false;
        }
        GatheringAction action = *source;
        ApplyActionMetadata(action, metadata);
        action.statusId       = rows.Get<std::uint32_t>("status_id");
        action.statusDuration = rows.Get<std::uint32_t>("status_duration");
        action.statusChance   = rows.Get<float>("status_chance");
        definitions.push_back(std::move(action));
        return true;
    };
    ReadActionMetadataRows("SELECT id, class_job, level, recast_time, status_id, status_duration, status_chance FROM actions WHERE family = 'gathering' ORDER BY id", 7, "gathering_actions definition query failed", "gathering_actions has an invalid definition", readRow);
    return definitions;
}

} // namespace bahamut::map
