#include "lua_director_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "data/datasets/guildleves/dataset.h"
#include "director/director_state.h"
#include "lua/lua_handles.h"
#include "lua/lua_host.h"
#include "lua_binding_arguments.h"
#include "lua_binding_names.h"
#include "lua_handle_resolver.h"
#include "lua_runtime.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

ArmResult ResolveEntityScope::ResolveGeneratedDirector() const
{
    if (impl_->generatedDirectorActorIds.count(static_cast<std::uint32_t>(key.actorId)) != 0)
    {
        fields.emplace("actorId", static_cast<double>(key.actorId));
        // Zero until the area this director serves registers.
        const auto serving = std::find_if(
            impl_->contentAreas.begin(), impl_->contentAreas.end(), [&](const MapContentAreaState& content)
            {
                return !content.isFinished && content.directorActorId == key.actorId;
            });
        fields.emplace("runId", serving != impl_->contentAreas.end() ? static_cast<double>(serving->runId) : 0.0);
        const auto guildleve = impl_->generatedGuildleves.find(
            static_cast<std::uint32_t>(key.actorId));
        if (guildleve != impl_->generatedGuildleves.end())
        {
            fields.emplace("guildleveId", static_cast<double>(guildleve->second.first));
            fields.emplace("selectedDifficulty", static_cast<double>(guildleve->second.second));
            fields.emplace("completionTime", 0.0);
        }
        for (std::string_view name : {
                 "startDirector", "addMember", "startContentGroup", "updateCaravan", "completeCaravan", "setCaravanStep", "failCaravan" })
        {
            method(name);
        }
        if (guildleve != impl_->generatedGuildleves.end())
        {
            for (std::string_view name : {
                     "startGuildleve", "syncAllInfo", "updateAimNumNow", "updateMarkers", "updateWork", "endGuildleve", "abandonGuildleve", "lowerGuildleveDifficulty", "endDirector" })
            {
                method(name);
            }
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult ResolveEntityScope::ResolveRegisteredDirector() const
{
    if (const MapDirectorState* director = FindSessionDirector(session, key.actorId))
    {
        fields.emplace("actorId", static_cast<double>(director->actorId));
        fields.emplace("directorActorId", static_cast<double>(director->actorId));
        fields.emplace("hasContentGroup", director->hasContentGroup);
        const auto area = std::find_if(impl_->contentAreas.begin(), impl_->contentAreas.end(), [director](const MapContentAreaState& content)
                                       {
                                           return !content.isFinished && content.directorActorId == director->actorId;
                                       });
        if (area != impl_->contentAreas.end())
        {
            fields.emplace("contentAreaId", static_cast<double>(area->contentAreaId));
            fields.emplace("runId", static_cast<double>(area->runId));
        }
        fields.emplace("isPartyParticipant", director->isParticipantMirror);
        if (director->isParticipantMirror && session.contentParticipation.has_value())
        {
            fields.emplace("ownerId", static_cast<double>(session.contentParticipation->ownerSessionId));
        }
        if (director->guildleve.has_value())
        {
            fields.emplace("guildleveId", static_cast<double>(director->guildleve->guildleveId));
            fields.emplace("selectedDifficulty", static_cast<double>(director->guildleve->selectedDifficulty));
            fields.emplace("completionTime", static_cast<double>(director->guildleve->completionTime));
            fields.emplace("startTime", static_cast<double>(director->guildleve->startTime));
            if (impl_->context.guildleveDefinition)
            {
                const auto definition = impl_->context.guildleveDefinition(director->guildleve->guildleveId);
                if (definition)
                {
                    fields.emplace("campId", static_cast<double>(definition->catalog.placement ? definition->catalog.placement->campOverride.value_or(definition->catalog.aetheryte) : definition->catalog.aetheryte));
                }
            }
            fields.emplace("aimsComplete", director->guildleve->aimNumNow == director->guildleve->aimNum);
            fields.emplace("isCompleted", director->guildleve->phase == MapDirectorState::Guildleve::Phase::Completed);
            fields.emplace("isFailed", director->guildleve->phase == MapDirectorState::Guildleve::Phase::Failed);
            fields.emplace("attemptCount", static_cast<double>(director->guildleve->attemptCount));
            const auto run = std::find_if(impl_->contentAreas.begin(), impl_->contentAreas.end(), [director](const MapContentAreaState& content)
                                          {
                                              return !content.isFinished && content.guildleveDirectorActorId == director->actorId;
                                          });
            fields.emplace("partyParticipantCount", run == impl_->contentAreas.end() ? 0.0 : static_cast<double>(run->participants.size()));
            method("syncGuildleveInteraction");
        }
        for (std::string_view name : {
                 "startDirector", "addMember", "startContentGroup", "getContentGroup", "getPlayerMembers", "getZone", "updateCaravan", "completeCaravan", "setCaravanStep", "failCaravan" })
        {
            method(name);
        }
        if (director->guildleve.has_value())
        {
            for (std::string_view name : {
                     "startGuildleve", "syncAllInfo", "updateAimNumNow", "updateMarkers", "updateWork", "endGuildleve", "abandonGuildleve", "lowerGuildleveDifficulty", "endDirector" })
            {
                method(name);
            }
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult CallEntityScope::CallRegisteredDirectorArms() const
{
    if (const MapDirectorState* director = FindSessionDirector(session, key.actorId))
    {
        if (name == "getPlayerMembers")
        {
            std::map<std::int64_t, LuaHandleValue> members;
            if (session.character.has_value())
            {
                members.emplace(
                    1, LuaHandleValue::Reference(LuaHandleKey::Entity({ session.character->id })));
            }
            return LuaHandleValue::Table({}, std::move(members));
        }
        if (name == "getZone")
        {
            return LuaHandleValue::Reference(
                LuaHandleKey::Zone({ director->zoneId,
                                     director->zoneId == impl_->context.zoneId
                                         ? impl_->context.instanceGeneration
                                         : 0 }));
        }
        if (name == "getContentGroup")
        {
            return director->hasContentGroup
                       ? std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                             LuaHandleKey::Entity(key)))
                       : std::optional<LuaHandleValue>(LuaHandleValue());
        }
    }

    return {};
}

ArmResult CallEntityScope::CallGeneratedDirectorArms() const
{
    if (impl_->generatedDirectorActorIds.count(
            static_cast<std::uint32_t>(key.actorId)) != 0)
    {
        const bool isDirectorMethod = name == "startDirector" ||
                                      name == "addMember" ||
                                      name == "startContentGroup" ||
                                      name == "updateCaravan" ||
                                      name == "completeCaravan" ||
                                      name == "setCaravanStep" ||
                                      name == "failCaravan";
        const bool isGuildleveMethod =
            impl_->generatedGuildleves.count(
                static_cast<std::uint32_t>(key.actorId)) != 0 &&
            (name == "startGuildleve" || name == "syncAllInfo" ||
             name == "updateAimNumNow" || name == "updateMarkers" ||
             name == "updateWork" ||
             name == "endGuildleve" || name == "abandonGuildleve" ||
             name == "lowerGuildleveDifficulty" || name == "endDirector");
        if (isDirectorMethod || isGuildleveMethod)
        {
            std::vector<LuaHandleValue> routed;
            routed.emplace_back(static_cast<double>(key.actorId));
            routed.insert(routed.end(), arguments.begin(), arguments.end());
            impl_->Record(LuaHandleKey::Zone({ impl_->context.zoneId,
                                               impl_->context.instanceGeneration }),
                          name,
                          routed);
            return LuaHandleValue();
        }
    }

    return {};
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeAddDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::AddDirector;
    action.actorId = *actorId;
    action.directorSpawnImmediate =
        ReadBooleanArgument(call.arguments, 1).value_or(false);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeSetLoginDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::SetLoginDirector;
    action.actorId = *actorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDirectorStartDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::DirectorStartDirector;
    action.actorId = *actorId;
    action.directorSpawnImmediate =
        ReadBooleanArgument(call.arguments, 1).value_or(false);
    AppendRuntimeActionParameters(action, call.arguments, 2);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDirectorAddMemberAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> memberActorId =
        ReadActorIdOrNumberArgument(call.arguments, 1);
    if (!actorId.has_value() || !memberActorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::DirectorAddMember;
    action.actorId       = *actorId;
    action.memberActorId = *memberActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDirectorStartContentGroupAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::DirectorStartContentGroup;
    action.actorId = *actorId;
    return action;
}

namespace
{

inline constexpr std::string_view kStartGuildleveFunction         = "startGuildleve";
inline constexpr std::string_view kSyncGuildleveFunction          = "syncAllInfo";
inline constexpr std::string_view kUpdateGuildleveAimFunction     = "updateAimNumNow";
inline constexpr std::string_view kUpdateGuildleveMarkersFunction = "updateMarkers";
inline constexpr std::string_view kUpdateGuildleveWorkFunction    = "updateWork";
inline constexpr std::string_view kEndGuildleveFunction           = "endGuildleve";
inline constexpr std::string_view kAbandonGuildleveFunction       = "abandonGuildleve";
inline constexpr std::string_view kLowerDifficultyFunction        = "lowerGuildleveDifficulty";
inline constexpr std::string_view kEndDirectorFunction            = "endDirector";

} // namespace

[[nodiscard]] std::vector<lua::LuaCallbackTableFunction> MakeDirectorFunctions(
    std::uint32_t directorActorId,
    bool          includeGuildleveFunctions)
{
    const auto record = [directorActorId](std::string_view name)
    {
        return lua::LuaCallbackTableFunction::RecordCallWithLeadingNumber(
            std::string(name), static_cast<double>(directorActorId));
    };

    std::vector<lua::LuaCallbackTableFunction> functions{
        record(kStartDirectorFunction),
        record(kAddMemberFunction),
        record(kStartContentGroupFunction)
    };

    if (!includeGuildleveFunctions)
    {
        functions.push_back(record("updateCaravan"));
        functions.push_back(record("completeCaravan"));
        functions.push_back(record("setCaravanStep"));
        functions.push_back(record("failCaravan"));
        return functions;
    }

    for (const std::string_view name : { kStartGuildleveFunction,
                                         kSyncGuildleveFunction,
                                         kUpdateGuildleveAimFunction,
                                         kUpdateGuildleveMarkersFunction,
                                         kUpdateGuildleveWorkFunction,
                                         kEndGuildleveFunction,
                                         kAbandonGuildleveFunction,
                                         kLowerDifficultyFunction,
                                         kEndDirectorFunction })
    {
        functions.push_back(record(name));
    }
    return functions;
}

[[nodiscard]] std::vector<lua::LuaCallbackActorLookupEntry> MakeDirectorLookupEntries(
    const MapSession& session)
{
    std::vector<lua::LuaCallbackActorLookupEntry> entries;
    entries.reserve(session.directors.size());
    for (const MapDirectorState& director : session.directors)
    {
        if (!director.isOwned)
        {
            continue;
        }

        lua::LuaCallbackActorLookupEntry entry;
        entry.name    = director.scriptPath;
        entry.actorId = director.actorId;
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kStartDirectorFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kAddMemberFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kStartContentGroupFunction));
        if (director.guildleve.has_value())
        {
            for (std::string_view functionName : {
                     kStartGuildleveFunction,
                     kSyncGuildleveFunction,
                     kUpdateGuildleveAimFunction,
                     kUpdateGuildleveMarkersFunction,
                     kUpdateGuildleveWorkFunction,
                     kEndGuildleveFunction,
                     kAbandonGuildleveFunction,
                     kLowerDifficultyFunction,
                     kEndDirectorFunction })
            {
                entry.globalCallFunctionNamesWithActorId.push_back(
                    std::string(functionName));
            }
        }
        entries.push_back(std::move(entry));
    }

    return entries;
}

namespace
{

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeGuildleveDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaRuntimeActionKind                  kind)
{
    const std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = kind;
    action.actorId = *actorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeGuildleveAimAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<MapLuaRuntimeAction> action = makeGuildleveDirectorAction(
        call, MapLuaRuntimeActionKind::DirectorUpdateGuildleveAim);
    const std::optional<std::uint8_t> index =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
    const std::optional<std::uint8_t> value =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 2);
    if (!action.has_value() || !index.has_value() || !value.has_value())
    {
        return std::nullopt;
    }
    action->guildleveIndex    = *index;
    action->guildleveAimValue = *value;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeGuildleveMarkersAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<MapLuaRuntimeAction> action = makeGuildleveDirectorAction(
        call, MapLuaRuntimeActionKind::DirectorUpdateGuildleveMarkers);
    const std::optional<std::uint8_t> index =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
    const std::optional<double> x = ReadNumberArgument(call.arguments, 2);
    const std::optional<double> y = ReadNumberArgument(call.arguments, 3);
    const std::optional<double> z = ReadNumberArgument(call.arguments, 4);
    if (!action.has_value() || !index.has_value() || !x.has_value() ||
        !y.has_value() || !z.has_value())
    {
        return std::nullopt;
    }
    action->guildleveIndex            = *index;
    action->guildleveMarkerPosition.x = static_cast<float>(*x);
    action->guildleveMarkerPosition.y = static_cast<float>(*y);
    action->guildleveMarkerPosition.z = static_cast<float>(*z);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeEndGuildleveAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<MapLuaRuntimeAction> action = makeGuildleveDirectorAction(
        call, MapLuaRuntimeActionKind::DirectorEndGuildleve);
    const std::optional<bool> succeeded = ReadBooleanArgument(call.arguments, 1);
    if (!action.has_value() || !succeeded.has_value())
    {
        return std::nullopt;
    }
    action->guildleveSucceeded = *succeeded;
    return action;
}

} // namespace

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeGuildleveRuntimeAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (call.name == "setCaravanStep")
    {
        MapLuaRuntimeAction action;
        action.kind        = MapLuaRuntimeActionKind::DirectorSetCaravanStep;
        const auto actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
        const auto step    = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
        if (call.arguments.size() == 2 && actorId && step)
        {
            action.actorId     = *actorId;
            action.caravanStep = *step;
        }
        return action;
    }
    if (call.name == "failCaravan")
    {
        MapLuaRuntimeAction action;
        action.kind        = MapLuaRuntimeActionKind::DirectorFailCaravan;
        const auto actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
        const auto greens  = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
        if (call.arguments.size() == 2 && actorId && greens)
        {
            action.actorId       = *actorId;
            action.caravanGreens = *greens;
        }
        return action;
    }
    if (call.name == "updateCaravan" || call.name == "completeCaravan")
    {
        MapLuaRuntimeAction action;
        action.kind        = call.name == "updateCaravan" ? MapLuaRuntimeActionKind::DirectorUpdateCaravan
                                                          : MapLuaRuntimeActionKind::DirectorCompleteCaravan;
        const auto actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
        if (call.name == "completeCaravan")
        {
            const auto cargo   = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            const auto company = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
            const auto offset  = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
            const auto seals   = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
            if (call.arguments.size() == 5 && actorId && cargo && company && offset && seals)
            {
                action.caravanSeals      = *seals;
                action.actorId           = *actorId;
                action.caravanCargo      = *cargo;
                action.caravanCompany    = *company;
                action.caravanNameOffset = *offset;
            }
            return action;
        }
        const auto finish   = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
        const auto progress = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 2);
        const auto movement = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 3);
        const auto hp       = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 4);
        const auto x        = ReadNumberArgument(call.arguments, 5);
        const auto y        = ReadNumberArgument(call.arguments, 6);
        const auto z        = ReadNumberArgument(call.arguments, 7);
        if (call.arguments.size() == 8 && actorId && finish && progress && movement && hp && x && y && z)
        {
            action.actorId             = *actorId;
            action.caravanFinishTime   = *finish;
            action.caravanProgress     = *progress;
            action.caravanStatus       = *movement;
            action.caravanHpStatus     = *hp;
            action.destinationPosition = CharacterPosition{ *x, *y, *z, 0 };
        }
        return action;
    }
    const auto parseOrInvalid = [](
                                    std::optional<MapLuaRuntimeAction> parsed)
    {
        if (parsed.has_value())
        {
            return std::move(*parsed);
        }
        MapLuaRuntimeAction invalid;
        invalid.kind = MapLuaRuntimeActionKind::InvalidGuildleveCall;
        return invalid;
    };

    if (call.name == kStartGuildleveFunction)
    {
        const auto kind = MapLuaRuntimeActionKind::DirectorStartGuildleve;
        return parseOrInvalid(
            call.arguments.size() == 1
                ? makeGuildleveDirectorAction(call, kind)
                : std::nullopt);
    }
    if (call.name == kSyncGuildleveFunction)
    {
        const auto kind = MapLuaRuntimeActionKind::DirectorSyncGuildleve;
        return parseOrInvalid(
            call.arguments.size() == 1
                ? makeGuildleveDirectorAction(call, kind)
                : std::nullopt);
    }
    if (call.name == kUpdateGuildleveAimFunction)
    {
        return parseOrInvalid(
            call.arguments.size() == 3
                ? makeGuildleveAimAction(call)
                : std::nullopt);
    }
    if (call.name == kUpdateGuildleveMarkersFunction)
    {
        return parseOrInvalid(
            call.arguments.size() == 5
                ? makeGuildleveMarkersAction(call)
                : std::nullopt);
    }
    if (call.name == kUpdateGuildleveWorkFunction)
    {
        std::optional<MapLuaRuntimeAction> action = call.arguments.size() == 4
                                                        ? makeGuildleveDirectorAction(call, MapLuaRuntimeActionKind::DirectorUpdateGuildleveWork)
                                                        : std::nullopt;
        const auto                         kind   = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
        const auto                         first  = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
        const auto                         second = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
        if (action.has_value() && kind.has_value() && first.has_value() && second.has_value())
        {
            action->guildleveIndex = *kind;
            action->guildleveWork  = { *first, *second };
        }
        else
        {
            action.reset();
        }
        return parseOrInvalid(std::move(action));
    }
    if (call.name == kEndGuildleveFunction)
    {
        return parseOrInvalid(
            call.arguments.size() == 2
                ? makeEndGuildleveAction(call)
                : std::nullopt);
    }
    if (call.name == kAbandonGuildleveFunction)
    {
        const auto kind = MapLuaRuntimeActionKind::DirectorAbandonGuildleve;
        return parseOrInvalid(
            call.arguments.size() == 1
                ? makeGuildleveDirectorAction(call, kind)
                : std::nullopt);
    }
    if (call.name == kLowerDifficultyFunction)
    {
        std::optional<MapLuaRuntimeAction> action = call.arguments.size() == 2
                                                        ? makeGuildleveDirectorAction(call, MapLuaRuntimeActionKind::DirectorLowerGuildleveDifficulty)
                                                        : std::nullopt;
        const auto                         level  = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
        if (action.has_value() && level.has_value())
        {
            action->guildleveIndex = *level;
            return *action;
        }
        return parseOrInvalid(std::nullopt);
    }
    if (call.name == kEndDirectorFunction)
    {
        const auto kind = MapLuaRuntimeActionKind::DirectorEnd;
        return parseOrInvalid(
            call.arguments.size() == 1
                ? makeGuildleveDirectorAction(call, kind)
                : std::nullopt);
    }
    return std::nullopt;
}

} // namespace bahamut::map
