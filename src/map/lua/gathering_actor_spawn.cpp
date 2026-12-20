#include "gathering_actor_spawn.h"

#include "actor/actor_event_conditions_json.h"
#include "actor/script/script_actor_init_params.h"
#include "actor/system_actor_spawn.h"
#include "protocol/game/s2c/0x0130_run_event_function.h"
#include "protocol/game/support/lua_params.h"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace bahamut::map
{
namespace
{

inline constexpr std::array<std::uint32_t, 6> kGatheringActorClassIds = {
    gathering::kActorMine,
    gathering::kActorQuarry,
    gathering::kActorLog,
    gathering::kActorHarvest,
    gathering::kActorFish,
    gathering::kActorSpearfish,
};

// BuildScriptActorLookup caps zone-local public actor numbers here.
// Keep the appended catalog actors within the same range.
inline constexpr std::uint32_t kScriptActorNumberCap = 3844;

[[nodiscard]] bool isLandNodeClass(std::uint32_t actorClassId)
{
    return actorClassId == gathering::kActorMine || actorClassId == gathering::kActorQuarry ||
           actorClassId == gathering::kActorLog || actorClassId == gathering::kActorHarvest;
}

[[nodiscard]] GatheringActorClassesResult queryFailure()
{
    const bool missingTable = db::LastErrorNumber() == 1146;
    return {
        missingTable ? GatheringActorClassesError::MissingTable
                     : GatheringActorClassesError::QueryFailed,
        { db::DbError::QueryFailed,
          missingTable ? "actor_class query failed because the table is missing"
                       : "actor_class query failed" },
        {}
    };
}

[[nodiscard]] bool hasNodePushConditions(const ActorEventConditions& conditions)
{
    const bool hasPushCommand = std::any_of(
        conditions.noticeEventConditions.begin(), conditions.noticeEventConditions.end(), [](const NoticeEventCondition& condition)
        {
            return condition.conditionName == "pushCommand";
        });
    const bool hasPushIn = std::any_of(
        conditions.pushWithCircleEventConditions.begin(), conditions.pushWithCircleEventConditions.end(), [](const PushCircleEventCondition& condition)
        {
            return condition.conditionName == "pushCommandIn";
        });
    const bool hasPushOut = std::any_of(
        conditions.pushWithCircleEventConditions.begin(), conditions.pushWithCircleEventConditions.end(), [](const PushCircleEventCondition& condition)
        {
            return condition.conditionName == "pushCommandOut";
        });
    return hasPushCommand && hasPushIn && hasPushOut;
}

[[nodiscard]] std::optional<std::uint32_t> actorClassForCommand(std::uint32_t commandId)
{
    switch (commandId)
    {
        case gathering::kCommandMine:
            return gathering::kActorMine;
        case gathering::kCommandQuarry:
            return gathering::kActorQuarry;
        case gathering::kCommandLog:
            return gathering::kActorLog;
        case gathering::kCommandHarvest:
            return gathering::kActorHarvest;
        case gathering::kCommandFish:
            return gathering::kActorFish;
        case gathering::kCommandSpearfish:
            return gathering::kActorSpearfish;
        default:
            return std::nullopt;
    }
}

[[nodiscard]] std::string gatheringActorName(std::uint32_t pointId)
{
    return "gathering_point_" + std::to_string(pointId);
}

} // namespace

bool GatheringActorClassesResult::Succeeded() const
{
    return error == GatheringActorClassesError::None && dbStatus.Succeeded() &&
           classes.size() == kGatheringActorClassIds.size();
}

GatheringActorClassesResult QueryGatheringActorClasses::GetActorClasses()
{
    std::unique_ptr<db::ResultSet> rows =
        db::PreparedStmt(std::string(kGetGatheringActorClassesSql));
    if (!rows)
    {
        return queryFailure();
    }
    if (rows->ColumnCount() < 8)
    {
        return {
            GatheringActorClassesError::InvalidRow,
            { db::DbError::QueryFailed, "actor_class query returned an invalid row shape" },
            {}
        };
    }

    GatheringActorClassesResult       result;
    std::unordered_set<std::uint32_t> seenIds;
    for (std::size_t rowIndex = 0; rows->Next(); ++rowIndex)
    {
        if (rows->IsNull("id") || rows->IsNull("class_path") ||
            rows->IsNull("property_flags") || rows->IsNull("display_name_id") ||
            rows->IsNull("event_conditions") || rows->IsNull("push_command") ||
            rows->IsNull("push_command_sub") || rows->IsNull("push_command_priority"))
        {
            return {
                GatheringActorClassesError::InvalidRow,
                { db::DbError::QueryFailed,
                  "actor_class query returned an incomplete gathering actor row (index " +
                      std::to_string(rowIndex) + ")" },
                {}
            };
        }

        GatheringActorClass actorClass;
        actorClass.actorClassId                                  = rows->Get<std::uint32_t>("id");
        actorClass.classPath                                     = rows->Get<std::string>("class_path");
        actorClass.propertyFlags                                 = rows->Get<std::uint32_t>("property_flags");
        actorClass.displayNameId                                 = rows->Get<std::uint32_t>("display_name_id");
        actorClass.pushCommand                                   = rows->Get<std::uint16_t>("push_command");
        actorClass.pushCommandSub                                = rows->Get<std::uint32_t>("push_command_sub");
        actorClass.pushCommandPriority                           = rows->Get<std::uint8_t>("push_command_priority");
        const std::string                         conditionsJson = rows->Get<std::string>("event_conditions");
        const std::optional<ActorEventConditions> conditions =
            ParseActorEventConditions(conditionsJson);
        if (actorClass.actorClassId == 0 || actorClass.classPath.empty() ||
            !seenIds.insert(actorClass.actorClassId).second || !conditions ||
            !hasNodePushConditions(*conditions))
        {
            return {
                GatheringActorClassesError::InvalidRow,
                { db::DbError::QueryFailed,
                  "actor_class query returned invalid gathering actor data (class " +
                      std::to_string(actorClass.actorClassId) + ")" },
                {}
            };
        }
        actorClass.eventConditions = *conditions;
        result.classes.push_back(std::move(actorClass));
    }

    for (const std::uint32_t expectedId : kGatheringActorClassIds)
    {
        if (!seenIds.contains(expectedId))
        {
            return {
                GatheringActorClassesError::MissingClass,
                { db::DbError::QueryFailed,
                  "actor_class is missing gathering actor class " + std::to_string(expectedId) },
                {}
            };
        }
    }

    return result;
}

bool GatheringActorSpawnResult::Succeeded() const
{
    return error == GatheringActorSpawnError::None;
}

ActorEventConditionPacketPlan BuildGatheringActorEventStatusPacketPlan(
    const ScriptActorSpawnDefinition& actor,
    bool                              pushEnabled)
{
    if (!actor.eventConditions)
    {
        return {};
    }
    if (!isLandNodeClass(actor.actorClassId))
    {
        return BuildActorEventStatusPacketPlan(actor.actorId, *actor.eventConditions, pushEnabled);
    }
    return BuildActorEventStatusPacketPlan(
        actor.actorId, *actor.eventConditions, ActorEventConditionEnables{ true, true, true, pushEnabled });
}

bool AppendGatheringActorMarkerClear(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     viewerActorId,
    std::uint32_t                     actorId,
    std::uint32_t                     actorClassId)
{
    if (!isLandNodeClass(actorClassId))
    {
        return true;
    }
    namespace support = protocol::game::support;
    const std::array<std::uint8_t, 2> params{ support::LUA_PARAM_NIL, support::LUA_PARAM_END };
    auto                              packet = protocol::map::BuildRunEventFunctionPacket(viewerActorId, actorId, "noticeEvent", 5, "_setMapMarker", params);
    if (!packet)
    {
        return false;
    }
    sends.push_back(std::move(*packet));
    return true;
}

std::string_view GatheringActorSpawnErrorName(GatheringActorSpawnError error)
{
    switch (error)
    {
        case GatheringActorSpawnError::None:
            return "none";
        case GatheringActorSpawnError::MissingActorClass:
            return "missing actor class";
        case GatheringActorSpawnError::MissingAppearance:
            return "missing actor appearance";
        case GatheringActorSpawnError::InvalidPoint:
            return "invalid point";
        case GatheringActorSpawnError::ActorNumberOverflow:
            return "actor number overflow";
        case GatheringActorSpawnError::DuplicateActorId:
            return "duplicate actor id";
    }
    return "unknown";
}

GatheringActorSpawnResult BuildGatheringActorSpawn(
    const GatheringCatalog&                      catalog,
    const FishingCatalog&                        fishingCatalog,
    const ZoneRegistry&                          zoneRegistry,
    const ScriptActorLookup&                     existingActors,
    const GatheringActorClassesResult&           actorClasses,
    std::span<const MapBattleNpcAppearanceEntry> appearances)
{
    GatheringActorSpawnResult result;
    if (!actorClasses.Succeeded())
    {
        result.error = GatheringActorSpawnError::MissingActorClass;
        return result;
    }

    std::unordered_map<std::uint32_t, const GatheringActorClass*> actorClassById;
    actorClassById.reserve(actorClasses.classes.size());
    for (const GatheringActorClass& actorClass : actorClasses.classes)
    {
        if (!actorClassById.emplace(actorClass.actorClassId, &actorClass).second)
        {
            result.error = GatheringActorSpawnError::MissingActorClass;
            return result;
        }
    }

    std::unordered_map<std::uint32_t, const CharacterAppearance*> appearanceByClassId;
    appearanceByClassId.reserve(appearances.size());
    for (const MapBattleNpcAppearanceEntry& appearance : appearances)
    {
        appearanceByClassId.try_emplace(appearance.actorClassId, &appearance.appearance);
    }

    std::unordered_map<std::uint32_t, std::uint32_t> nextActorNumberByZone;
    std::unordered_set<std::uint32_t>                allocatedActorIds;
    for (const ScriptActorLookupEntry& entry : existingActors.Entries())
    {
        std::uint32_t& nextActorNumber = nextActorNumberByZone[entry.spawn.zoneId];
        nextActorNumber                = std::max(nextActorNumber, entry.actorNumber);
        allocatedActorIds.insert(entry.actorId);
    }

    const std::vector<const gathering::GatheringPoint*> points = catalog.UsablePoints(fishingCatalog);
    result.scriptActors.reserve(points.size());
    result.bindings.reserve(points.size());
    result.spawnDefinitions.reserve(points.size());
    for (const gathering::GatheringPoint* point : points)
    {
        if (point == nullptr || zoneRegistry.GetZone(point->zoneId) == nullptr)
        {
            continue;
        }

        const std::optional<std::uint32_t> expectedActorClass =
            actorClassForCommand(point->commandId);
        if (!expectedActorClass || *expectedActorClass != point->actorClassId)
        {
            result.error   = GatheringActorSpawnError::InvalidPoint;
            result.pointId = point->id;
            return result;
        }

        const auto actorClassFound = actorClassById.find(point->actorClassId);
        if (actorClassFound == actorClassById.end())
        {
            result.error   = GatheringActorSpawnError::MissingActorClass;
            result.pointId = point->id;
            return result;
        }
        const auto appearanceFound = appearanceByClassId.find(point->actorClassId);
        if (appearanceFound == appearanceByClassId.end())
        {
            result.error   = GatheringActorSpawnError::MissingAppearance;
            result.pointId = point->id;
            return result;
        }

        std::uint32_t& actorNumber =
            nextActorNumberByZone.try_emplace(point->zoneId, kAreaMasterActorNumber).first->second;
        ++actorNumber;
        if (actorNumber >= kScriptActorNumberCap)
        {
            result.error   = GatheringActorSpawnError::ActorNumberOverflow;
            result.pointId = point->id;
            return result;
        }

        const std::uint32_t actorId = MakeNpcActorId(point->zoneId, actorNumber);
        if (!NpcActorIdInZone(actorId, point->zoneId) ||
            !allocatedActorIds.insert(actorId).second)
        {
            result.error   = GatheringActorSpawnError::DuplicateActorId;
            result.pointId = point->id;
            return result;
        }

        const std::optional<gathering::ActorSpawnCache> cache =
            gathering::ProjectPointForActorSpawn(*point, actorId);
        if (!cache)
        {
            result.error   = GatheringActorSpawnError::InvalidPoint;
            result.pointId = point->id;
            return result;
        }

        const GatheringActorClass& actorClass = *actorClassFound->second;
        const ZoneDefinition*      zone       = zoneRegistry.GetZone(point->zoneId);
        if (zone == nullptr)
        {
            continue;
        }

        const std::string actorName = gatheringActorName(point->id);
        const std::string clientClassPath =
            BuildScriptActorClientClassPath(actorClass.classPath);
        const std::string className = BuildScriptActorClassName(actorClass.classPath);

        MapLuaStaticActorEntry luaActor;
        luaActor.actorId      = actorId;
        luaActor.actorName    = actorName;
        luaActor.actorClassId = point->actorClassId;
        luaActor.classPath    = clientClassPath;
        luaActor.className    = className;
        luaActor.hasPosition  = true;
        luaActor.position     = CharacterPosition{
            point->posX,
            point->posY,
            point->posZ,
            point->rot
        };
        result.scriptActors.push_back(std::move(luaActor));
        result.bindings.push_back({ actorId,
                                    point->id,
                                    point->zoneId,
                                    point->hidden,
                                    point->requiresTruth });

        ScriptActorSpawnDefinition definition;
        definition.actorId       = actorId;
        definition.actorNumber   = actorNumber;
        definition.actorClassId  = point->actorClassId;
        definition.propertyFlags = actorClass.propertyFlags;
        definition.uniqueId      = actorName;
        definition.zoneId        = point->zoneId;
        definition.zoneName      = zone->zoneName;
        definition.classPath     = clientClassPath;
        definition.className     = className;
        definition.position      = CharacterPosition{
            point->posX,
            point->posY,
            point->posZ,
            point->rot
        };
        definition.displayNameId     = actorClass.displayNameId;
        definition.appearance        = *appearanceFound->second;
        definition.encodedInitParams = BuildScriptActorInitParams(
            definition.classPath,
            definition.actorClassId,
            DeriveActorInitReturnParams(definition.classPath, definition.actorClassId));
        definition.eventConditions     = actorClass.eventConditions;
        definition.pushCommand         = actorClass.pushCommand;
        definition.pushCommandSub      = actorClass.pushCommandSub;
        definition.pushCommandPriority = actorClass.pushCommandPriority;
        result.spawnDefinitions.push_back(std::move(definition));
    }

    return result;
}

} // namespace bahamut::map
