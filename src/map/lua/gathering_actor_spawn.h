#pragma once

#include "actor/actor_event_conditions.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "db/database.h"
#include "gathering/gathering_point.h"
#include "lua/battle_npc_appearances.h"
#include "lua/gathering_catalog.h"
#include "lua_runtime.h"
#include "map_lua_static_actor.h"
#include "zone/zone_registry.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetGatheringActorClassesSql =
    "SELECT actor_class.id, class_path, property_flags, display_name_id, event_conditions, "
    "COALESCE(actor_push_commands.push_command, 0) AS push_command, "
    "COALESCE(actor_push_commands.push_command_sub, 0) AS push_command_sub, "
    "COALESCE(actor_push_commands.push_command_priority, 0) AS push_command_priority "
    "FROM actor_class LEFT JOIN actor_push_commands "
    "ON actor_push_commands.actor_class_id = actor_class.id "
    "WHERE actor_class.id IN (1200052, 1200053, 1200054, 1200055, 1200056, 1200057) "
    "ORDER BY actor_class.id";

struct GatheringActorClass
{
    std::uint32_t        actorClassId = 0;
    std::string          classPath;
    std::uint32_t        propertyFlags = 0;
    std::uint32_t        displayNameId = 0;
    ActorEventConditions eventConditions;
    std::uint16_t        pushCommand         = 0;
    std::uint32_t        pushCommandSub      = 0;
    std::uint8_t         pushCommandPriority = 0;
};

enum class GatheringActorClassesError
{
    None,
    QueryFailed,
    MissingTable,
    InvalidRow,
    MissingClass
};

struct GatheringActorClassesResult
{
    GatheringActorClassesError       error = GatheringActorClassesError::None;
    db::DbStatus                     dbStatus;
    std::vector<GatheringActorClass> classes;

    [[nodiscard]] bool Succeeded() const;
};

class QueryGatheringActorClasses
{
public:
    [[nodiscard]] GatheringActorClassesResult GetActorClasses();
};

enum class GatheringActorSpawnError
{
    None,
    MissingActorClass,
    MissingAppearance,
    InvalidPoint,
    ActorNumberOverflow,
    DuplicateActorId
};

struct GatheringActorSpawnResult
{
    GatheringActorSpawnError                      error   = GatheringActorSpawnError::None;
    std::uint32_t                                 pointId = 0;
    std::vector<MapLuaStaticActorEntry>           scriptActors;
    std::vector<MapLuaGatheringPointActorBinding> bindings;
    std::vector<ScriptActorSpawnDefinition>       spawnDefinitions;

    [[nodiscard]] bool Succeeded() const;
};

// Appends virtual gathering-node actors after the existing script actor number
// for each zone. The same actor ids feed the Lua lookup and zone-in spawn.
[[nodiscard]] GatheringActorSpawnResult BuildGatheringActorSpawn(
    const GatheringCatalog&                      catalog,
    const FishingCatalog&                        fishingCatalog,
    const ZoneRegistry&                          zoneRegistry,
    const ScriptActorLookup&                     existingActors,
    const GatheringActorClassesResult&           actorClasses,
    std::span<const MapBattleNpcAppearanceEntry> appearances);

[[nodiscard]] std::string_view GatheringActorSpawnErrorName(
    GatheringActorSpawnError error);

// Land node markers and click events remain available when proximity commands are disabled.
[[nodiscard]] ActorEventConditionPacketPlan BuildGatheringActorEventStatusPacketPlan(
    const ScriptActorSpawnDefinition& actor,
    bool                              pushEnabled);

// Release a land node marker's position reference before removing its actor.
[[nodiscard]] bool AppendGatheringActorMarkerClear(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     viewerActorId,
    std::uint32_t                     actorId,
    std::uint32_t                     actorClassId);

} // namespace bahamut::map
