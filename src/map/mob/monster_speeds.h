#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// The walk and run slots of an actor's 0x00D0 list.
struct ActorGaitSpeeds
{
    float walk;
    float run;
    // Captured heights above ground of an airborne class; empty for the rest.
    std::vector<float> hover = {};
};

// Monster speed lists by actor class id.
using MonsterSpeeds = std::map<std::uint32_t, ActorGaitSpeeds>;

// Decodes data/monster_speeds.yaml. Throws std::runtime_error on malformed input.
[[nodiscard]] MonsterSpeeds DecodeMonsterSpeeds(std::string_view yamlText);

// Replaces the table ResolveActorGaitSpeeds reads. Called at population startup.
void SetMonsterSpeeds(MonsterSpeeds speeds);

[[nodiscard]] bool IsListedMonsterSpeedClass(std::uint32_t actorClassId);

// The class list, or walk 2 run 5 for an unlisted class. An authored run speed
// scales walk by the class ratio, so 0 stays immobile.
[[nodiscard]] ActorGaitSpeeds ResolveActorGaitSpeeds(std::uint32_t actorClassId, std::optional<float> authoredRun = std::nullopt);

// The height above ground this actor keeps: one of its class's captured heights, the same for
// the actor's life, or 0.
[[nodiscard]] float ResolveActorHoverHeight(std::uint32_t actorClassId, std::uint32_t actorId);

} // namespace bahamut::map
