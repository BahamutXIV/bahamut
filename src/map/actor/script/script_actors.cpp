#include "script_actors.h"

#include "actor/actor_event_conditions_json.h"
#include "actor/appearance_packing.h"
#include "db/row_readers.h"
#include "script_actor_init_params.h"

#include <algorithm>
#include <charconv>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::uint32_t readUInt32OrDefault(const db::ResultSet& rset, const std::string& key, std::uint32_t defaultValue)
{
    if (rset.IsNull(key))
    {
        return defaultValue;
    }
    return rset.Get<std::uint32_t>(key);
}

// quest_ids is the GROUP_CONCAT of a placement's gate rows, NULL when it has none.
[[nodiscard]] std::vector<std::uint32_t> readQuestIds(const db::ResultSet& rset)
{
    std::vector<std::uint32_t> questIds;
    if (rset.IsNull("quest_ids"))
    {
        return questIds;
    }
    const std::string list   = rset.Get<std::string>("quest_ids");
    const char*       cursor = list.data();
    const char* const end    = cursor + list.size();
    while (cursor < end)
    {
        std::uint32_t questId = 0;
        const auto    parsed  = std::from_chars(cursor, end, questId);
        if (parsed.ec != std::errc{})
        {
            break;
        }
        questIds.push_back(questId);
        cursor = parsed.ptr == end ? end : parsed.ptr + 1;
    }
    return questIds;
}

[[nodiscard]] std::optional<ScriptActorSpawn> makeScriptActorSpawn(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("actor_class_id") || rset.IsNull("unique_id") || rset.IsNull("zone_id") || rset.IsNull("private_area_name") || rset.IsNull("private_area_level") || rset.IsNull("position_x") || rset.IsNull("position_y") || rset.IsNull("position_z") || rset.IsNull("rotation") || rset.IsNull("animation_id") || rset.IsNull("class_path"))
    {
        return std::nullopt;
    }

    std::optional<std::uint16_t> actorState = ReadUInt16(rset, "actor_state");
    if (!actorState.has_value())
    {
        return std::nullopt;
    }

    std::optional<std::string> customDisplayName;
    ReadOptionalString(rset, "custom_display_name", customDisplayName);

    ScriptActorSpawn spawn;
    spawn.spawnId          = rset.Get<std::uint32_t>("id");
    spawn.actorClassId     = rset.Get<std::uint32_t>("actor_class_id");
    spawn.uniqueId         = rset.Get<std::string>("unique_id");
    spawn.zoneId           = rset.Get<std::uint32_t>("zone_id");
    spawn.privateAreaName  = rset.Get<std::string>("private_area_name");
    spawn.privateAreaLevel = rset.Get<std::uint32_t>("private_area_level");
    spawn.position         = CharacterPosition{
        rset.Get<double>("position_x"),
        rset.Get<double>("position_y"),
        rset.Get<double>("position_z"),
        rset.Get<double>("rotation")
    };
    spawn.actorState        = *actorState;
    spawn.animationId       = rset.Get<std::uint32_t>("animation_id");
    spawn.customDisplayName = std::move(customDisplayName);
    spawn.classPath         = rset.Get<std::string>("class_path");
    spawn.className         = BuildScriptActorClassName(spawn.classPath);
    return spawn;
}

struct ActorSpawnRowExtras
{
    std::uint32_t              propertyFlags = 0;
    std::uint32_t              displayNameId = 0xFFFFFFFFU;
    std::optional<std::string> eventConditionsJson;
    ActorAppearanceColumns     appearance;
    std::uint32_t              spawnKind           = kActorSpawnKindStandard;
    std::uint32_t              mapObjLayout        = 0;
    std::uint32_t              mapObjInstance      = 0;
    bool                       openingActiveTarget = false;
    std::uint16_t              pushCommand         = 0;
    std::uint32_t              pushCommandSub      = 0;
    std::uint8_t               pushCommandPriority = 0;
    std::vector<std::uint32_t> requiredQuestIds;
};

[[nodiscard]] ActorSpawnRowExtras readActorSpawnRowExtras(const db::ResultSet& rset)
{
    ActorSpawnRowExtras extras;
    extras.propertyFlags = ReadUInt32OrZero(rset, "property_flags");
    extras.displayNameId = readUInt32OrDefault(rset, "display_name_id", 0xFFFFFFFFU);
    ReadOptionalString(rset, "event_conditions", extras.eventConditionsJson);
    extras.appearance          = ReadActorAppearanceColumns(rset);
    extras.spawnKind           = ReadUInt32OrZero(rset, "replay_kind");
    extras.mapObjLayout        = ReadUInt32OrZero(rset, "map_obj_layout");
    extras.mapObjInstance      = ReadUInt32OrZero(rset, "map_obj_instance");
    extras.openingActiveTarget = ReadUInt32OrZero(rset, "opening_active_target") != 0;
    extras.pushCommand         = rset.Get<std::uint16_t>("push_command");
    extras.pushCommandSub      = rset.Get<std::uint32_t>("push_command_sub");
    extras.pushCommandPriority = rset.Get<std::uint8_t>("push_command_priority");
    extras.requiredQuestIds    = readQuestIds(rset);
    return extras;
}

// Retail sends extra stat 1 for exactly the populace NPCs with a motion pack.
// xivl-captures:sources/pcap-1.23b/objects/from_gridania_to_blackshroud.pcapng
[[nodiscard]] bool isPopulaceClassPath(std::string_view classPath)
{
    return classPath.find("/npc/populace/") != std::string_view::npos;
}

[[nodiscard]] std::vector<std::uint8_t> selectActorInitReturnTail(
    const ActorSpawnRowExtras&                     extras,
    std::string_view                               classPath,
    std::uint32_t                                  actorClassId,
    std::uint32_t                                  animationId,
    std::optional<ScriptActorMapObjectProperties>& mapObjectProperties)
{
    if (extras.spawnKind == kActorSpawnKindMapObjDoorServer)
    {
        if (extras.mapObjLayout != 0 && extras.mapObjInstance != 0)
        {
            mapObjectProperties =
                ScriptActorMapObjectProperties{ extras.mapObjLayout, extras.mapObjInstance };
        }
        return BuildDoorServerInitReturnParams(extras.mapObjLayout, extras.mapObjInstance);
    }

    // DoorStandard also covers doors without spawn rows.
    if (extras.spawnKind == kActorSpawnKindMapObjDoor ||
        BuildScriptActorClassName(classPath) == "DoorStandard")
    {
        if (extras.mapObjLayout != 0 && extras.mapObjInstance != 0)
        {
            mapObjectProperties =
                ScriptActorMapObjectProperties{ extras.mapObjLayout, extras.mapObjInstance };
        }
        return BuildDoorStandardInitReturnParams(extras.mapObjLayout, extras.mapObjInstance);
    }

    if (extras.spawnKind == kActorSpawnKindOpeningNpc)
    {
        return BuildOpeningNpcInitReturnParams(extras.openingActiveTarget);
    }

    return DeriveStaticNpcInitReturnParams(classPath, actorClassId, animationId);
}

} // namespace

bool ScriptActorsResult::Succeeded() const
{
    return error == ScriptActorsError::None && dbStatus.Succeeded();
}

bool ActorSpawnDefinitionsResult::Succeeded() const
{
    return error == ScriptActorsError::None && dbStatus.Succeeded();
}

ScriptActorsResult QueryScriptActors::GetScriptActors()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetMapScriptActorsSql));
    if (rset == nullptr)
    {
        return { ScriptActorsError::QueryFailed, { db::DbError::QueryFailed, "actor_spawn_locations query failed" }, {} };
    }

    ScriptActorsResult result;
    for (std::size_t rowIndex = 0; rset->Next(); ++rowIndex)
    {
        std::optional<ScriptActorSpawn> spawn = makeScriptActorSpawn(*rset);
        if (!spawn.has_value())
        {
            const std::string spawnIdText = rset->IsNull("id")
                                                ? std::string("unavailable")
                                                : std::to_string(rset->Get<std::uint32_t>("id"));
            return {
                ScriptActorsError::InvalidRow,
                { db::DbError::QueryFailed,
                  "actor_spawn_locations query returned an invalid row (index " + std::to_string(rowIndex) + ", spawn id " + spawnIdText + ")" },
                {}
            };
        }

        result.spawns.push_back(std::move(*spawn));
    }

    return result;
}

ActorSpawnDefinitionsResult QueryScriptActors::GetActorSpawnDefinitions(
    const ZoneRegistry&          zoneRegistry,
    std::optional<std::uint32_t> zoneId)
{
    std::string sql(kGetMapActorSpawnSqlPrefix);
    if (zoneId.has_value())
    {
        sql += std::string(kGetMapActorSpawnSqlZoneFilter);
    }
    sql += std::string(kGetMapActorSpawnSqlOrderBy);

    std::unique_ptr<db::ResultSet> rset = zoneId.has_value()
                                              ? db::PreparedStmt(sql, *zoneId)
                                              : db::PreparedStmt(sql);
    if (rset == nullptr)
    {
        return { ScriptActorsError::QueryFailed, { db::DbError::QueryFailed, "actor_spawn_locations spawn query failed" }, {} };
    }

    std::vector<ScriptActorSpawn>                          spawns;
    std::unordered_map<std::uint32_t, ActorSpawnRowExtras> extrasBySpawnId;

    for (std::size_t rowIndex = 0; rset->Next(); ++rowIndex)
    {
        std::optional<ScriptActorSpawn> spawn = makeScriptActorSpawn(*rset);
        if (!spawn.has_value())
        {
            const std::string spawnIdText = rset->IsNull("id")
                                                ? std::string("unavailable")
                                                : std::to_string(rset->Get<std::uint32_t>("id"));
            return {
                ScriptActorsError::InvalidRow,
                { db::DbError::QueryFailed,
                  "actor_spawn_locations spawn query returned an invalid row (index " + std::to_string(rowIndex) + ", spawn id " + spawnIdText + ")" },
                {}
            };
        }

        extrasBySpawnId[spawn->spawnId] = readActorSpawnRowExtras(*rset);
        spawns.push_back(std::move(*spawn));
    }

    ScriptActorLookupBuildResult lookupResult = BuildScriptActorLookup(spawns, zoneRegistry);
    if (!lookupResult.Succeeded())
    {
        return {
            ScriptActorsError::InvalidRow,
            { db::DbError::QueryFailed,
              "actor_spawn_locations spawn query produced a duplicate actor id (" + std::to_string(lookupResult.actorId) + ", unique id " + lookupResult.uniqueId + ")" },
            {}
        };
    }

    ActorSpawnDefinitionsResult result;
    for (const ScriptActorLookupEntry& entry : lookupResult.lookup.Entries())
    {
        const auto extrasFound = extrasBySpawnId.find(entry.spawn.spawnId);
        if (extrasFound == extrasBySpawnId.end())
        {
            continue;
        }
        const ActorSpawnRowExtras& extras = extrasFound->second;

        const ZoneDefinition* zone = zoneRegistry.GetZone(entry.spawn.zoneId);
        if (zone == nullptr)
        {
            continue;
        }

        ScriptActorSpawnDefinition definition;
        definition.actorId                             = entry.actorId;
        definition.actorNumber                         = entry.actorNumber;
        definition.actorClassId                        = entry.spawn.actorClassId;
        definition.propertyFlags                       = extras.propertyFlags;
        definition.spawnKind                           = extras.spawnKind;
        definition.uniqueId                            = entry.spawn.uniqueId;
        definition.zoneId                              = entry.spawn.zoneId;
        definition.zoneName                            = zone->zoneName;
        definition.isPrivateArea                       = false;
        definition.privateAreaName                     = entry.spawn.privateAreaName;
        definition.privateAreaLevel                    = entry.spawn.privateAreaLevel;
        definition.requiredQuestIds                    = extras.requiredQuestIds;
        definition.classPath                           = BuildScriptActorClientClassPath(entry.spawn.classPath);
        definition.className                           = BuildScriptActorClassName(definition.classPath);
        definition.position                            = entry.spawn.position;
        definition.actorState                          = entry.spawn.actorState;
        definition.animationId                         = entry.spawn.animationId;
        definition.actorIcon                           = isPopulaceClassPath(definition.classPath) && (entry.spawn.animationId & 0xFFFFU) != 0U ? 1U : 0U;
        definition.displayNameId                       = extras.displayNameId;
        definition.customDisplayName                   = entry.spawn.customDisplayName;
        definition.appearance                          = MakeActorAppearance(extras.appearance);
        definition.pushCommand                         = extras.pushCommand;
        definition.pushCommandSub                      = extras.pushCommandSub;
        definition.pushCommandPriority                 = extras.pushCommandPriority;
        const std::vector<std::uint8_t> initReturnTail = selectActorInitReturnTail(
            extras,
            entry.spawn.classPath,
            entry.spawn.actorClassId,
            entry.spawn.animationId,
            definition.mapObjectProperties);
        definition.encodedInitParams = BuildScriptActorInitParams(
            definition.classPath,
            definition.actorClassId,
            initReturnTail);
        if (extras.eventConditionsJson.has_value())
        {
            definition.eventConditions =
                ParseActorEventConditions(*extras.eventConditionsJson);
        }

        result.definitions.push_back(std::move(definition));
    }

    return result;
}

ActorSpawnDefinitionsResult QueryScriptActors::GetActorClassDefinitions(
    const std::span<const std::uint32_t> actorClassIds)
{
    ActorSpawnDefinitionsResult result;
    std::vector<std::uint32_t>  classes(actorClassIds.begin(), actorClassIds.end());
    std::sort(classes.begin(), classes.end());
    classes.erase(std::unique(classes.begin(), classes.end()), classes.end());
    if (classes.empty())
    {
        return result;
    }
    std::string                 query = "SELECT actor_class.id AS actor_class_id, actor_class.class_path, "
                                        "actor_class.property_flags, actor_class.display_name_id, actor_class.event_conditions, "
                                        "actor_class_graphic.* FROM actor_class "
                                        "LEFT JOIN actor_class_graphic ON actor_class_graphic.id = actor_class.id "
                                        "WHERE actor_class.id IN (";
    std::vector<db::BoundValue> params;
    for (const auto actorClassId : classes)
    {
        if (!params.empty())
        {
            query += ", ";
        }
        query += "?";
        params.emplace_back(actorClassId);
    }
    query += ") ORDER BY actor_class.id";
    std::unique_ptr<db::ResultSet> rset = db::GetDatabase().Execute(query, params);
    if (rset == nullptr)
    {
        return { ScriptActorsError::QueryFailed,
                 { db::DbError::QueryFailed, "actor_class metadata query failed" },
                 {} };
    }
    while (rset->Next())
    {
        if (rset->IsNull("class_path") || rset->IsNull("base"))
        {
            return { ScriptActorsError::InvalidRow,
                     { db::DbError::QueryFailed, "actor_class metadata missing class path or graphic" },
                     {} };
        }
        ScriptActorSpawnDefinition definition;
        definition.actorClassId     = rset->Get<std::uint32_t>("actor_class_id");
        const std::string classPath = rset->Get<std::string>("class_path");
        if (classPath.empty())
        {
            return { ScriptActorsError::InvalidRow,
                     { db::DbError::QueryFailed, "actor_class.class_path is empty for " + std::to_string(definition.actorClassId) },
                     {} };
        }
        if (!std::binary_search(classes.begin(), classes.end(), definition.actorClassId) ||
            std::any_of(result.definitions.begin(), result.definitions.end(), [&](const auto& entry)
                        {
                            return entry.actorClassId == definition.actorClassId;
                        }))
        {
            return { ScriptActorsError::InvalidRow,
                     { db::DbError::QueryFailed, "invalid actor_class metadata for " + std::to_string(definition.actorClassId) },
                     {} };
        }
        definition.classPath         = BuildScriptActorClientClassPath(classPath);
        definition.className         = BuildScriptActorClassName(definition.classPath);
        definition.propertyFlags     = ReadUInt32OrZero(*rset, "property_flags");
        definition.displayNameId     = readUInt32OrDefault(*rset, "display_name_id", 0xFFFFFFFFU);
        definition.appearance        = MakeActorAppearance(ReadActorAppearanceColumns(*rset));
        definition.encodedInitParams = BuildScriptActorInitParams(
            definition.classPath, definition.actorClassId, DeriveActorInitReturnParams(definition.classPath, definition.actorClassId));
        std::optional<std::string> eventConditions;
        ReadOptionalString(*rset, "event_conditions", eventConditions);
        if (eventConditions.has_value())
        {
            definition.eventConditions = ParseActorEventConditions(*eventConditions);
        }
        result.definitions.push_back(std::move(definition));
    }
    if (result.definitions.size() != classes.size())
    {
        return { ScriptActorsError::InvalidRow,
                 { db::DbError::QueryFailed, "actor_class metadata missing requested classes" },
                 {} };
    }
    return result;
}

} // namespace bahamut::map
