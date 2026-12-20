#include "open_world_coffer_actors.h"

#include "actor/script/script_actor_init_params.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/system_actor_spawn.h"

#include <algorithm>
#include <utility>

namespace bahamut::map::data
{

std::vector<ScriptActorSpawnDefinition> BuildOpenWorldCofferActors(
    std::span<const OpenWorldCoffer> coffers, const ZoneRegistry& zones, std::span<const ScriptActorSpawnDefinition> existing, const CharacterAppearance& appearance, const ActorEventConditions& eventConditions)
{
    std::vector<ScriptActorSpawnDefinition> result;
    for (const auto& coffer : coffers)
    {
        const auto* zone = zones.GetZone(coffer.zoneId);
        if (zone == nullptr)
        {
            continue;
        }
        std::uint32_t number   = kAreaMasterActorNumber + 1;
        const auto    occupied = [&](std::uint32_t actorId)
        {
            const auto has = [actorId](const auto& actor)
            {
                return actor.actorId == actorId;
            };
            return std::any_of(existing.begin(), existing.end(), has) || std::any_of(result.begin(), result.end(), has);
        };
        // Ambient mobs own actor numbers 3000-3843 (mob/ambient_mob_spawn.h).
        while (number < 3000 && occupied(MakeNpcActorId(coffer.zoneId, number)))
        {
            ++number;
        }
        RequireCofferEntry(number < 3000 && coffer.positions.size() == 1);
        ScriptActorSpawnDefinition actor;
        actor.actorId           = MakeNpcActorId(coffer.zoneId, number);
        actor.actorNumber       = number;
        actor.actorClassId      = kOpenWorldCofferActorClassId;
        actor.classPath         = BuildScriptActorClientClassPath(kOpenWorldCofferClassPath);
        actor.className         = BuildScriptActorClassName(actor.classPath);
        actor.uniqueId          = "coffer_" + coffer.id;
        actor.zoneId            = coffer.zoneId;
        actor.zoneName          = zone->zoneName;
        actor.customDisplayName = coffer.name;
        actor.appearance        = appearance;
        actor.position          = coffer.positions.front().position;
        // Borrowed talkDefault and noticeEvent; the evidence binds no notice hook
        // (xivl-client-scripts:docs/keyed-treasure-box-registration.md).
        actor.eventConditions = eventConditions;
        // C, false, false, 0, 0, with no Public leaf tail
        // (xivl-client-scripts:docs/keyed-treasure-box-registration.md).
        actor.encodedInitParams = BuildScriptActorInitParams(actor.classPath, actor.actorClassId, BuildPopulaceStandardInitReturnParams());
        result.push_back(std::move(actor));
    }
    return result;
}

} // namespace bahamut::map::data
