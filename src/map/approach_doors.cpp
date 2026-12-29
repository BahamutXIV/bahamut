#include "approach_doors.h"

#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "actor/script/script_actors.h"

#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace bahamut::map
{

bool ApproachDoorCatalog::Valid() const
{
    if (scanIntervalMillis <= 0 || settleMillis <= 0)
    {
        return false;
    }
    std::unordered_set<std::string_view> ids;
    for (const auto& door : doors)
    {
        const auto& rule = door.rule;
        if (door.uniqueId.empty() || !ids.insert(door.uniqueId).second ||
            !(std::isfinite(rule.openRadius) && std::isfinite(rule.holdRadius) && std::isfinite(rule.verticalTolerance)) ||
            !(rule.openRadius > 0 && rule.holdRadius >= rule.openRadius && rule.verticalTolerance > 0 && rule.closeDelayMillis > 0))
        {
            return false;
        }
        if (door.centre && !(std::isfinite(door.centre->x) && std::isfinite(door.centre->z)))
        {
            return false;
        }
    }
    return true;
}

ApproachDoorResolution ResolveApproachDoors(
    const ApproachDoorCatalog&                  catalog,
    const ScriptActorLookup&                    lookup,
    std::span<const ScriptActorSpawnDefinition> definitions)
{
    if (!catalog.Valid())
    {
        return { {}, {}, "invalid values" };
    }
    std::unordered_map<std::uint32_t, const ScriptActorSpawnDefinition*> spawned;
    spawned.reserve(definitions.size());
    for (const auto& definition : definitions)
    {
        spawned.emplace(definition.actorId, &definition);
    }

    ApproachDoorResolution result;
    for (const auto& door : catalog.doors)
    {
        const auto* entry = lookup.FindByUniqueId(door.uniqueId);
        if (entry == nullptr || !entry->spawn.privateAreaName.empty())
        {
            return { {}, {}, door.uniqueId };
        }
        const auto found = spawned.find(entry->actorId);
        if (found == spawned.end())
        {
            result.skippedZones.push_back(entry->spawn.zoneId);
            continue;
        }
        const auto& definition = *found->second;
        if (definition.spawnKind != kActorSpawnKindMapObjDoor)
        {
            return { {}, {}, door.uniqueId };
        }
        result.doors.push_back({
            definition.actorId,
            door.centre ? door.centre->x : definition.position.x,
            definition.position.y,
            door.centre ? door.centre->z : definition.position.z,
            door.rule,
        });
    }
    return result;
}

} // namespace bahamut::map
