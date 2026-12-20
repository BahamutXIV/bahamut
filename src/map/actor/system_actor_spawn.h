#pragma once

#include "actor/spawn_plan.h"
#include "actor_event_conditions.h"
#include "zone/zone_definition.h"
#include "zone/zone_private_area.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::uint32_t kWorldMasterActorId    = 0x5FF80001;
inline constexpr std::uint32_t kDebugActorId          = 0x5FF80002;
inline constexpr std::uint32_t kAreaMasterActorNumber = 1;

enum class SystemActorSpawnEntryKind
{
    AddActorPacket,
    ActorEventConditionPacket,
    SetActorSpeedPacket,
    SetActorPositionPacket,
    SetDisplayNamePacket,
    SetActorStatePacket,
    SetActorIsZoningPacket,
    ActorInstantiatePacket
};

using SystemActorSpawnEntry = ConditionSpawnPlanEntry<SystemActorSpawnEntryKind>;
using SystemActorSpawnPlan  = SpawnPlan<SystemActorSpawnEntry>;

struct SystemActorSpawnDefinition
{
    std::uint32_t                 actorId = 0;
    std::string_view              actorName;
    std::string_view              displayName;
    std::string_view              className;
    std::span<const std::uint8_t> initParams;
    const ActorEventConditions*   eventConditions = nullptr;
};

[[nodiscard]] std::string   BuildAreaMasterActorName(std::uint32_t zoneId);
[[nodiscard]] std::uint32_t MakeAreaMasterActorId(std::uint32_t zoneId);
[[nodiscard]] std::string   BuildClassNameFromPath(std::string_view classPath);
[[nodiscard]] std::uint32_t MakeDirectorActorId(
    std::uint32_t zoneId,
    std::uint32_t directorId);
[[nodiscard]] std::uint32_t DirectorActorZoneId(std::uint32_t actorId);
[[nodiscard]] std::uint32_t RezoneDirectorActorId(
    std::uint32_t actorId,
    std::uint32_t zoneId);
[[nodiscard]] SystemActorSpawnPlan BuildSystemActorSpawnPlan(const SystemActorSpawnDefinition& actor);
[[nodiscard]] SystemActorSpawnPlan BuildAreaMasterSpawnPlan(const ZoneDefinition& zone);
[[nodiscard]] SystemActorSpawnPlan BuildAreaMasterSpawnPlan(
    const ZoneDefinition&  zone,
    const ZonePrivateArea& privateArea);
[[nodiscard]] SystemActorSpawnPlan BuildDebugActorSpawnPlan();
[[nodiscard]] SystemActorSpawnPlan BuildWorldMasterSpawnPlan();

} // namespace bahamut::map
