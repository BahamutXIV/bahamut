#include "synthesis_actions.h"
#include "command/action_metadata.h"
#include "command/action_owner.h"

#include <algorithm>
#include <array>

namespace bahamut::map
{
namespace
{

#include "synthesis_actions.generated.inc"

}

std::span<const SynthesisAction> GetSynthesisActions()
{
    return kDefinitions;
}

const SynthesisAction* FindSynthesisAction(std::uint32_t id)
{
    const auto found = std::lower_bound(kDefinitions.begin(), kDefinitions.end(), id, [](const SynthesisAction& entry, std::uint32_t value)
                                        {
                                            return entry.id < value;
                                        });
    return found != kDefinitions.end() && found->id == id ? &*found : nullptr;
}

std::vector<SynthesisAction> LoadSynthesisActionsList()
{
    std::vector<SynthesisAction> definitions;
    const auto                   readRow = [&definitions](const ActionMetadata& metadata, const db::ResultSet&)
    {
        const auto* source = FindSynthesisAction(metadata.id);
        if (!source)
        {
            return false;
        }
        SynthesisAction action = *source;
        ApplyActionMetadata(action, metadata);
        definitions.push_back(std::move(action));
        return true;
    };
    ReadActionMetadataRows("SELECT id, class_job, level, recast_time FROM actions WHERE family = 'synthesis' ORDER BY id", 4, "synthesis_actions definition query failed", "synthesis_actions has an invalid definition", readRow);
    return definitions;
}

} // namespace bahamut::map
