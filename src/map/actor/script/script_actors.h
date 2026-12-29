#pragma once

#include "db/database.h"
#include "script_actor_lookup.h"
#include "script_actor_spawn.h"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMapScriptActorsSql =
    "SELECT actor_spawn_locations.id, actor_class_id, unique_id, zone_id, "
    "private_area_name, private_area_level, position_x, position_y, position_z, "
    "rotation, actor_state, animation_id, custom_display_name, "
    "actor_class.class_path "
    "FROM actor_spawn_locations "
    "INNER JOIN actor_class "
    "ON actor_spawn_locations.actor_class_id = actor_class.id "
    "WHERE actor_class.class_path <> '' "
    "ORDER BY actor_spawn_locations.id";

inline constexpr std::string_view kGetMapActorSpawnSqlPrefix =
    "SELECT actor_spawn_locations.id, actor_spawn_locations.actor_class_id AS actor_class_id, unique_id, zone_id, "
    "private_area_name, private_area_level, position_x, position_y, position_z, "
    "rotation, actor_state, animation_id, custom_display_name, "
    "actor_class.class_path, actor_class.property_flags, "
    "actor_class.display_name_id, actor_class.event_conditions, "
    "actor_class_graphic.base, actor_class_graphic.size, "
    "actor_class_graphic.hair_style, actor_class_graphic.hair_highlight_color, "
    "actor_class_graphic.hair_variation, actor_class_graphic.face_type, "
    "actor_class_graphic.characteristics, actor_class_graphic.characteristics_color, "
    "actor_class_graphic.face_eyebrows, actor_class_graphic.face_iris_size, "
    "actor_class_graphic.face_eye_shape, actor_class_graphic.face_nose, "
    "actor_class_graphic.face_features, actor_class_graphic.face_mouth, "
    "actor_class_graphic.ears, actor_class_graphic.hair_color, "
    "actor_class_graphic.skin_color, actor_class_graphic.eye_color, "
    "actor_class_graphic.voice, actor_class_graphic.main_hand, "
    "actor_class_graphic.off_hand, actor_class_graphic.sp_main_hand, "
    "actor_class_graphic.sp_off_hand, actor_class_graphic.throwing, "
    "actor_class_graphic.pack, actor_class_graphic.pouch, "
    "actor_class_graphic.head, actor_class_graphic.body, "
    "actor_class_graphic.legs, actor_class_graphic.hands, "
    "actor_class_graphic.feet, actor_class_graphic.waist, "
    "actor_class_graphic.neck, actor_class_graphic.left_ear, "
    "actor_class_graphic.right_ear, actor_class_graphic.left_index, "
    "actor_class_graphic.right_index, actor_class_graphic.left_finger, "
    "actor_class_graphic.right_finger, "
    "spawn_actor_replays.replay_kind, spawn_actor_replays.map_obj_layout, "
    "spawn_actor_replays.map_obj_instance, spawn_actor_replays.opening_active_target, "
    "COALESCE(actor_push_commands.push_command, 0) AS push_command, "
    "COALESCE(actor_push_commands.push_command_sub, 0) AS push_command_sub, "
    "COALESCE(actor_push_commands.push_command_priority, 0) AS push_command_priority, "
    "(SELECT GROUP_CONCAT(quest_id ORDER BY quest_id) FROM actor_spawn_quest_gates "
    "WHERE actor_spawn_quest_gates.spawn_location_id = actor_spawn_locations.id) AS quest_ids "
    "FROM actor_spawn_locations "
    "INNER JOIN actor_class "
    "ON actor_spawn_locations.actor_class_id = actor_class.id "
    "LEFT JOIN actor_class_graphic "
    "ON actor_class_graphic.id = actor_class.id "
    "LEFT JOIN spawn_actor_replays "
    "ON spawn_actor_replays.spawn_location_id = actor_spawn_locations.id "
    "LEFT JOIN actor_push_commands "
    "ON actor_push_commands.actor_class_id = actor_spawn_locations.actor_class_id "
    "WHERE actor_class.class_path <> ''";

inline constexpr std::uint32_t kActorSpawnKindStandard   = 0;
inline constexpr std::uint32_t kActorSpawnKindMapObjDoor = 1;
inline constexpr std::uint32_t kActorSpawnKindOpeningNpc = 2;
// DoorServer's seven-value init tail (kActorSpawnKindMapObjDoor is six values).
inline constexpr std::uint32_t kActorSpawnKindMapObjDoorServer = 3;

inline constexpr std::string_view kGetMapActorSpawnSqlZoneFilter =
    " AND actor_spawn_locations.zone_id = ?";

inline constexpr std::string_view kGetMapActorSpawnSqlOrderBy =
    " ORDER BY actor_spawn_locations.id";

enum class ScriptActorsError
{
    None,
    QueryFailed,
    InvalidRow
};

struct ScriptActorsResult
{
    ScriptActorsError             error = ScriptActorsError::None;
    db::DbStatus                  dbStatus;
    std::vector<ScriptActorSpawn> spawns;

    [[nodiscard]] bool Succeeded() const;
};

struct ActorSpawnDefinitionsResult
{
    ScriptActorsError                       error = ScriptActorsError::None;
    db::DbStatus                            dbStatus;
    std::vector<ScriptActorSpawnDefinition> definitions;

    [[nodiscard]] bool Succeeded() const;
};

class QueryScriptActors
{
public:
    [[nodiscard]] ScriptActorsResult GetScriptActors();

    // Class and graphic metadata without persisted placement rows.
    [[nodiscard]] ActorSpawnDefinitionsResult GetActorClassDefinitions(
        std::span<const std::uint32_t> actorClassIds);

    [[nodiscard]] ActorSpawnDefinitionsResult GetActorSpawnDefinitions(
        const ZoneRegistry&          zoneRegistry,
        std::optional<std::uint32_t> zoneId = std::nullopt);
};

} // namespace bahamut::map
