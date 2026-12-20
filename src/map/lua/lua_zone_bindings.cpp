#include "lua_zone_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "actor/system_actor_spawn.h"
#include "content/content_state.h"
#include "director/director_state.h"
#include "lua/lua_handles.h"
#include "lua/lua_host.h"
#include "lua_binding_arguments.h"
#include "lua_binding_names.h"
#include "lua_director_bindings.h"
#include "lua_handle_resolver.h"
#include "lua_host_runtime.h"
#include "lua_runtime.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

namespace
{

void appendContentAreaCreateSignature(
    std::string&               result,
    const lua::LuaHandleValue& value)
{
    if (std::holds_alternative<std::monostate>(value.value))
    {
        result += "n;";
        return;
    }
    if (const bool* boolean = std::get_if<bool>(&value.value))
    {
        result += *boolean ? "b1;" : "b0;";
        return;
    }
    if (const double* number = std::get_if<double>(&value.value))
    {
        result += "d";
        result += std::to_string(*number);
        result.push_back(';');
        return;
    }
    if (const std::string* string = std::get_if<std::string>(&value.value))
    {
        result += "s";
        result += std::to_string(string->size());
        result.push_back(':');
        result += *string;
        result.push_back(';');
        return;
    }
    if (const lua::LuaHandleReference* reference =
            std::get_if<lua::LuaHandleReference>(&value.value))
    {
        result += "r";
        result += std::to_string(static_cast<int>(reference->key.kind));
        result.push_back(':');
        switch (reference->key.kind)
        {
            case lua::LuaHandleKind::Entity:
                result += std::to_string(reference->key.entity.actorId);
                break;
            case lua::LuaHandleKind::Quest:
                result += std::to_string(reference->key.quest.characterId);
                result.push_back(',');
                result += std::to_string(reference->key.quest.questId);
                break;
            case lua::LuaHandleKind::Zone:
                result += std::to_string(reference->key.zone.zoneId);
                result.push_back(',');
                result += std::to_string(reference->key.zone.instanceId);
                break;
            case lua::LuaHandleKind::Status:
                result += std::to_string(reference->key.status.ownerActorId);
                result.push_back(',');
                result += std::to_string(reference->key.status.statusEffectId);
                break;
        }
        result.push_back(';');
        return;
    }
    if (const lua::LuaHandleMethod* method = std::get_if<lua::LuaHandleMethod>(&value.value))
    {
        result += "m";
        result += std::to_string(method->name.size());
        result.push_back(':');
        result += method->name;
        result.push_back(';');
        return;
    }
    if (const lua::LuaHandleValue::TablePtr* table =
            std::get_if<lua::LuaHandleValue::TablePtr>(&value.value))
    {
        result += "t{";
        if (*table != nullptr)
        {
            for (const auto& [name, field] : (*table)->fields)
            {
                result += std::to_string(name.size());
                result.push_back(':');
                result += name;
                appendContentAreaCreateSignature(result, field);
            }
            for (const auto& [index, field] : (*table)->indexedFields)
            {
                result += std::to_string(index);
                result.push_back(':');
                appendContentAreaCreateSignature(result, field);
            }
        }
        result += "};";
        return;
    }
    if (const lua::LuaHandleValue::IteratorPtr* iterator =
            std::get_if<lua::LuaHandleValue::IteratorPtr>(&value.value))
    {
        result += "i{";
        if (*iterator != nullptr)
        {
            for (const lua::LuaHandleValue& item : (*iterator)->values)
            {
                appendContentAreaCreateSignature(result, item);
            }
        }
        result += "};";
        return;
    }
    result += "?;";
}

[[nodiscard]] std::string contentAreaCreateSignature(
    std::uint64_t                        zoneId,
    std::uint64_t                        instanceId,
    std::span<const lua::LuaHandleValue> arguments)
{
    std::string result = "zone:" + std::to_string(zoneId) + ",instance:" +
                         std::to_string(instanceId) + ";args:";
    for (const lua::LuaHandleValue& argument : arguments)
    {
        appendContentAreaCreateSignature(result, argument);
    }
    return result;
}

// settle's rewards.consume: one to four { itemId, quantity, package } rows.
// createPartyContentArea(player, entrantIds, maxPartySize, ...): one to
// maxPartySize - 1 distinct actor ids in a plain list, the cap within the client party size.
[[nodiscard]] bool isPartyContentEntrantList(std::span<const LuaHandleValue> arguments)
{
    if (arguments.size() < 3)
    {
        return false;
    }
    const std::optional<std::uint32_t> maxPartySize = AsHandleUnsigned<std::uint32_t>(arguments[2]);
    const LuaHandleTable*              list         = arguments[1].AsTable();
    if (!maxPartySize.has_value() || *maxPartySize < 1 || *maxPartySize > kContentMaxPartySizeLimit ||
        list == nullptr || !list->fields.empty() || list->indexedFields.empty() ||
        list->indexedFields.size() >= *maxPartySize)
    {
        return false;
    }
    std::vector<std::uint32_t> seen;
    std::int64_t               expectedIndex = 1;
    for (const auto& [index, entry] : list->indexedFields)
    {
        const std::optional<std::uint32_t> actorId = AsHandleUnsigned<std::uint32_t>(entry);
        if (index != expectedIndex++ || !actorId.has_value() || *actorId == 0 ||
            std::find(seen.begin(), seen.end(), *actorId) != seen.end())
        {
            return false;
        }
        seen.push_back(*actorId);
    }
    return true;
}

} // namespace

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateGuildleveContentAreaAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const auto areaDirector  = ReadActorIdArgument(call.arguments, 0);
    const auto player        = ReadActorIdArgument(call.arguments, 1);
    const auto ownerDirector = ReadActorIdArgument(call.arguments, 2);
    const auto id            = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 3);
    if (call.arguments.size() != 4 || !areaDirector || !player || !ownerDirector || !id)
    {
        return std::nullopt;
    }
    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ZoneCreateGuildleveContentArea;
    action.actorId       = *areaDirector;
    action.memberActorId = *player;
    action.targetActorId = *ownerDirector;
    action.guildleveId   = *id;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::string> directorPath =
        ReadStringArgument(call.arguments, 1);
    std::optional<bool> hasContentGroup =
        ReadBooleanArgument(call.arguments, 2);
    if (!actorId.has_value() || !directorPath.has_value() || !hasContentGroup.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::ZoneCreateDirector;
    action.actorId = *actorId;
    if (call.arguments[0].type == lua::LuaCallbackArgumentType::Number)
    {
        action.destinationZoneId = DirectorActorZoneId(*actorId);
    }
    action.directorPath            = std::move(*directorPath);
    action.directorHasContentGroup = *hasContentGroup;
    AppendRuntimeActionParameters(action, call.arguments, 3);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateGuildleveDirectorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint16_t> guildleveId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    const std::optional<std::uint32_t> difficulty =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    const std::optional<std::uint32_t> playerActorId =
        ReadActorIdOrNumberArgument(call.arguments, 3);
    std::optional<std::string> directorPath =
        ReadStringArgument(call.arguments, 4);
    if (!actorId.has_value() || !guildleveId.has_value() ||
        !difficulty.has_value() || !playerActorId.has_value() ||
        !directorPath.has_value() || directorPath->empty())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    action.actorId             = *actorId;
    action.memberActorId       = *playerActorId;
    action.guildleveId         = *guildleveId;
    action.guildleveDifficulty = *difficulty;
    action.directorPath        = std::move(*directorPath);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreateContentAreaAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> directorActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::uint32_t> starterActorId =
        ReadActorIdArgument(call.arguments, 1);
    std::optional<std::string> areaClassPath =
        ReadStringArgument(call.arguments, 2);
    std::optional<std::string> contentScript =
        ReadStringArgument(call.arguments, 3);
    std::optional<std::string> areaName =
        ReadStringArgument(call.arguments, 4);
    std::optional<std::string> directorPath =
        ReadStringArgument(call.arguments, 5);
    if (!directorActorId.has_value() || !starterActorId.has_value() || !areaClassPath.has_value() || !contentScript.has_value() || !areaName.has_value() || !directorPath.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                     = MapLuaRuntimeActionKind::ZoneCreateContentArea;
    action.actorId                  = *directorActorId;
    action.memberActorId            = *starterActorId;
    action.contentAreaClassPath     = std::move(*areaClassPath);
    action.contentAreaContentScript = std::move(*contentScript);
    action.contentAreaName          = std::move(*areaName);
    action.directorPath             = std::move(*directorPath);
    // Argument 6 optionally selects the content zone. Later arguments are director parameters.
    std::optional<std::uint32_t> contentZoneId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 6);
    std::size_t firstParamIndex = 6;
    if (contentZoneId.has_value())
    {
        action.destinationZoneId = *contentZoneId;
        firstParamIndex          = 7;
    }
    AppendRuntimeActionParameters(action, call.arguments, firstParamIndex);
    return action;
}

// Arguments 2 and 3 carry the entrant actor ids and the party cap; the rest
// match createContentArea.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneCreatePartyContentAreaAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (call.arguments.size() < 4 || call.arguments[2].type != lua::LuaCallbackArgumentType::Table)
    {
        return std::nullopt;
    }
    const std::optional<std::uint8_t> maxPartySize =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 3);
    if (!maxPartySize.has_value() || *maxPartySize < 1 || *maxPartySize > kContentMaxPartySizeLimit)
    {
        return std::nullopt;
    }
    const lua::LuaCallbackArgument& entrants = call.arguments[2];
    if (!entrants.tableFunctions.empty() || entrants.tableFields.empty() ||
        entrants.tableFields.size() >= *maxPartySize)
    {
        return std::nullopt;
    }
    std::vector<std::uint32_t> entrantIds;
    for (std::int32_t index = 1; index <= static_cast<std::int32_t>(entrants.tableFields.size()); ++index)
    {
        const std::optional<std::uint32_t> actorId =
            ReadUnsignedIntegerField<std::uint32_t>(FindTableIndex(entrants, index));
        if (!actorId.has_value() || *actorId == 0 ||
            std::find(entrantIds.begin(), entrantIds.end(), *actorId) != entrantIds.end())
        {
            return std::nullopt;
        }
        entrantIds.push_back(*actorId);
    }

    lua::LuaCallbackTableRecordedCall solo;
    solo.name = call.name;
    solo.arguments.reserve(call.arguments.size() - 2);
    solo.arguments.push_back(call.arguments[0]);
    solo.arguments.push_back(call.arguments[1]);
    solo.arguments.insert(solo.arguments.end(), call.arguments.begin() + 4, call.arguments.end());
    std::optional<MapLuaRuntimeAction> action = MakeZoneCreateContentAreaAction(solo);
    if (!action.has_value())
    {
        return std::nullopt;
    }
    action->contentParticipantActorIds = std::move(entrantIds);
    action->contentMaxPartySize        = *maxPartySize;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneChangeWeatherAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> weatherId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::uint16_t> transitionTime =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    if (!weatherId.has_value() || !transitionTime.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                  = MapLuaRuntimeActionKind::ZoneChangeWeather;
    action.weatherId             = *weatherId;
    action.weatherTransitionTime = *transitionTime;
    action.weatherZoneWide       = ReadBooleanArgument(call.arguments, 3).value_or(false);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeZoneSetDalamudAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint8_t> dalamudLevel =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    if (!dalamudLevel.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind         = MapLuaRuntimeActionKind::ZoneSetDalamud;
    action.dalamudLevel = *dalamudLevel;
    return action;
}

std::optional<LuaHandleValue> MapLuaHandleResolver::ResolveZone(lua::LuaZoneKey key) const
{
    if (!impl_->ZoneExists(key))
    {
        return std::nullopt;
    }
    std::map<std::string, LuaHandleValue> fields;
    for (std::string_view name : { "getZoneId", "createDirector", "createGuildleveDirector", "createGuildleveContentArea", "createContentArea", "createPartyContentArea", "getDirector", "getContentArea", "setWeather", "setDalamud", "contentFinished", "contentFailed" })
    {
        fields.emplace(std::string(name), LuaHandleValue::Method(std::string(name)));
    }
    return LuaHandleValue::Table(std::move(fields));
}

std::optional<LuaHandleValue> MapLuaHandleResolver::CallZoneMethod(
    lua::LuaZoneKey                 key,
    std::string_view                name,
    std::span<const LuaHandleValue> arguments) const
{
    if (!impl_->ValidateTarget(LuaHandleKey::Zone(key)))
    {
        return std::nullopt;
    }
    if (name == "getZoneId")
    {
        return static_cast<double>(key.zoneId);
    }
    const LuaHandleKey zoneHandle = LuaHandleKey::Zone(key);
    if (name == "createDirector" || name == "createGuildleveDirector")
    {
        const std::uint32_t directorOrdinal =
            impl_->context.session.nextDirectorId +
            static_cast<std::uint32_t>(impl_->generatedDirectorActorIds.size());
        const std::uint32_t actorId = MakeDirectorActorId(
            static_cast<std::uint32_t>(key.zoneId), directorOrdinal);
        impl_->RememberGeneratedDirector(actorId, true);
        if (name == "createDirector" && !arguments.empty())
        {
            if (const std::optional<std::string> scriptPath = AsHandleString(arguments.front());
                scriptPath.has_value())
            {
                impl_->generatedDirectorPaths[actorId] = *scriptPath;
            }
        }
        else if (name == "createGuildleveDirector" && arguments.size() == 4)
        {
            const std::optional<std::uint16_t> guildleveId =
                AsHandleUnsigned<std::uint16_t>(arguments[0]);
            const std::optional<std::uint32_t> difficulty =
                AsHandleUnsigned<std::uint32_t>(arguments[1]);
            const std::optional<std::uint32_t> playerActorId =
                HandleEntityActorId(arguments[2]);
            const std::optional<std::string> directorPath =
                AsHandleString(arguments[3]);
            if (!guildleveId.has_value() || !difficulty.has_value() ||
                !playerActorId.has_value() || !directorPath.has_value() ||
                directorPath->empty() ||
                !impl_->context.session.character.has_value() ||
                *playerActorId != impl_->context.session.character->id ||
                *difficulty > 4 || !impl_->context.guildleveDefinition)
            {
                return std::nullopt;
            }
            const auto definition = impl_->context.guildleveDefinition(*guildleveId);
            if (!definition || definition->directorPath != *directorPath ||
                (definition->catalog.placement && definition->catalog.placement->heldBack))
            {
                return LuaHandleValue();
            }
            impl_->generatedDirectorPaths[actorId] = *directorPath;
            impl_->generatedGuildleves[actorId]    = { *guildleveId, *difficulty };
        }
        else if (name == "createGuildleveDirector")
        {
            return std::nullopt;
        }
        std::vector<LuaHandleValue> routed;
        routed.emplace_back(static_cast<double>(actorId));
        routed.insert(routed.end(), arguments.begin(), arguments.end());
        impl_->Record(zoneHandle, name, routed);
        return LuaHandleValue::Reference(LuaHandleKey::Entity({ actorId }));
    }
    if (name == "createGuildleveContentArea")
    {
        if (arguments.size() != 2 || !impl_->context.session.character ||
            HandleEntityActorId(arguments[0]) != impl_->context.session.character->id ||
            !impl_->context.guildleveDefinition)
        {
            return LuaHandleValue();
        }
        const auto ownerId = HandleEntityActorId(arguments[1]);
        const auto owner   = std::find_if(impl_->context.session.directors.begin(),
                                          impl_->context.session.directors.end(),
                                          [ownerId](const auto& director)
                                          {
                                            return ownerId && director.actorId == *ownerId && director.isOwned && director.guildleve;
                                          });
        if (owner == impl_->context.session.directors.end())
        {
            return LuaHandleValue();
        }
        const auto definition = impl_->context.guildleveDefinition(owner->guildleve->guildleveId);
        if (!definition || !definition->catalog.placement || definition->catalog.placement->heldBack || definition->contentScript.empty())
        {
            return LuaHandleValue();
        }
        const auto          zoneId    = definition->catalog.placement->markers[0].zoneId;
        const std::uint32_t actorId   = MakeDirectorActorId(zoneId,
                                                            impl_->context.session.nextDirectorId + static_cast<std::uint32_t>(impl_->generatedDirectorActorIds.size()));
        const std::uint32_t areaId    = impl_->context.session.nextContentAreaId +
                                        static_cast<std::uint32_t>(impl_->generatedContentAreaSignatures.size());
        const std::string   signature = "guildleve:" + std::to_string(owner->actorId);
        if (impl_->generatedContentAreaSignatures.contains(signature))
        {
            return LuaHandleValue();
        }
        impl_->generatedContentAreaSignatures.emplace(signature, std::make_pair(actorId, areaId));
        impl_->RememberGeneratedDirector(actorId, true);
        impl_->generatedDirectorPaths[actorId] = "Guildleve/GuildleveContentArea";
        const auto handle                      = kSyntheticContentAreaHandleBase | (areaId & 0x0fffffffU);
        impl_->RememberGeneratedContentArea(handle, actorId, areaId, true);
        const std::array<LuaHandleValue, 4> routed = {
            LuaHandleValue::Reference(LuaHandleKey::Entity({ actorId })), arguments[0], arguments[1], LuaHandleValue(static_cast<double>(owner->guildleve->guildleveId))
        };
        impl_->Record(zoneHandle, name, routed);
        return LuaHandleValue::Reference(LuaHandleKey::Entity({ handle }));
    }
    if (name == "createContentArea" || name == "createPartyContentArea")
    {
        const bool party = name == "createPartyContentArea";
        if (party && !isPartyContentEntrantList(arguments))
        {
            return LuaHandleValue();
        }
        // The entrant table makes a party signature distinct from any solo one.
        const std::string signature = contentAreaCreateSignature(
            key.zoneId, key.instanceId, arguments);
        auto          generated = impl_->generatedContentAreaSignatures.find(signature);
        std::uint32_t actorId   = 0;
        std::uint32_t areaId    = 0;
        const bool    existingProjection =
            generated != impl_->generatedContentAreaSignatures.end();
        if (existingProjection)
        {
            actorId = generated->second.first;
            areaId  = generated->second.second;
        }
        else
        {
            const std::uint32_t directorOrdinal =
                impl_->context.session.nextDirectorId +
                static_cast<std::uint32_t>(impl_->generatedDirectorActorIds.size());
            actorId = MakeDirectorActorId(
                static_cast<std::uint32_t>(key.zoneId), directorOrdinal);
            areaId = impl_->context.session.nextContentAreaId +
                     static_cast<std::uint32_t>(impl_->generatedContentAreaSignatures.size());
            impl_->generatedContentAreaSignatures.emplace(signature, std::make_pair(actorId, areaId));
        }
        const std::uint32_t handleActorId =
            kSyntheticContentAreaHandleBase | (areaId & 0x0fffffffU);
        impl_->RememberGeneratedContentArea(
            handleActorId,
            actorId,
            areaId,
            true);
        std::vector<LuaHandleValue> routed;
        // MakeZoneCreateContentAreaAction requires the generated director
        // identity to retain its ActorId callback type.
        routed.emplace_back(LuaHandleValue::Reference(
            LuaHandleKey::Entity({ actorId })));
        routed.insert(routed.end(), arguments.begin(), arguments.end());
        impl_->Record(zoneHandle, name, routed);
        return LuaHandleValue::Reference(LuaHandleKey::Entity({ handleActorId }));
    }
    if (name == "getDirector" && !arguments.empty())
    {
        std::optional<std::uint32_t> actorId = AsHandleUnsigned<std::uint32_t>(arguments.front());
        if (!actorId.has_value())
        {
            const std::optional<std::string> scriptPath = AsHandleString(arguments.front());
            if (scriptPath.has_value())
            {
                const auto found = std::find_if(
                    impl_->context.session.directors.begin(),
                    impl_->context.session.directors.end(),
                    [&](const MapDirectorState& director)
                    {
                        return director.scriptPath == *scriptPath;
                    });
                if (found != impl_->context.session.directors.end())
                {
                    actorId = found->actorId;
                }
                if (!actorId.has_value())
                {
                    const auto generated = std::find_if(
                        impl_->generatedDirectorPaths.begin(),
                        impl_->generatedDirectorPaths.end(),
                        [&](const auto& entry)
                        {
                            return entry.second == *scriptPath;
                        });
                    if (generated != impl_->generatedDirectorPaths.end())
                    {
                        actorId = generated->first;
                    }
                }
            }
        }
        return actorId.has_value() && impl_->EntityExists({ *actorId })
                   ? std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                         LuaHandleKey::Entity({ *actorId })))
                   : std::optional<LuaHandleValue>(LuaHandleValue());
    }
    if (name == "getContentArea" && !arguments.empty())
    {
        const std::optional<std::uint32_t> areaId =
            AsHandleUnsigned<std::uint32_t>(arguments.front());
        if (areaId.has_value())
        {
            for (const auto& [handleActorId, content] : impl_->generatedContentAreas)
            {
                if (content.second == *areaId &&
                    impl_->GeneratedAreaIsCurrent(*areaId))
                {
                    return LuaHandleValue::Reference(LuaHandleKey::Entity({ handleActorId }));
                }
            }
            const auto found = std::find_if(
                impl_->contentAreas.begin(),
                impl_->contentAreas.end(),
                [areaId](const MapContentAreaState& content)
                {
                    return content.contentAreaId == *areaId && !content.isFinished;
                });
            if (found != impl_->contentAreas.end())
            {
                const std::uint32_t handleActorId =
                    kSyntheticContentAreaHandleBase | (*areaId & 0x0fffffffU);
                impl_->RememberGeneratedContentArea(
                    handleActorId,
                    found->directorActorId,
                    found->contentAreaId,
                    false);
                return LuaHandleValue::Reference(
                    LuaHandleKey::Entity({ handleActorId }));
            }
        }
        return LuaHandleValue();
    }
    if (name == "contentFinished" || name == "contentFailed")
    {
        std::uint32_t activeAreaId  = 0;
        bool          hasActiveArea = false;
        const auto    found         = std::find_if(
            impl_->contentAreas.begin(),
            impl_->contentAreas.end(),
            [](const MapContentAreaState& content)
            {
                return !content.isFinished;
            });
        if (found != impl_->contentAreas.end())
        {
            activeAreaId  = found->contentAreaId;
            hasActiveArea = true;
        }
        if (!hasActiveArea)
        {
            const auto generated = std::find_if(
                impl_->generatedContentAreas.begin(),
                impl_->generatedContentAreas.end(),
                [this](const auto& entry)
                {
                    return impl_->GeneratedAreaIsCurrent(entry.second.second);
                });
            if (generated != impl_->generatedContentAreas.end())
            {
                activeAreaId  = generated->second.second;
                hasActiveArea = true;
            }
        }
        std::vector<LuaHandleValue> routed;
        routed.emplace_back(static_cast<double>(activeAreaId));
        routed.insert(routed.end(), arguments.begin(), arguments.end());
        const std::uint64_t sequence = impl_->NextSequence();
        impl_->Record(zoneHandle, name, routed, sequence);
        if (hasActiveArea)
        {
            impl_->TombstoneGeneratedContentArea(activeAreaId, sequence);
        }
        return LuaHandleValue();
    }
    impl_->Record(LuaHandleKey::Zone(key), name, arguments);
    return LuaHandleValue();
}

namespace
{

inline constexpr std::string_view kGetContentDirectorFunction = "getContentDirector";

[[nodiscard]] lua::LuaCallbackTableFunction makeCreateGuildleveDirectorFunction(
    std::uint32_t zoneId,
    std::uint32_t directorId)
{
    const std::uint32_t directorActorId = MakeDirectorActorId(zoneId, directorId);
    return lua::LuaCallbackTableFunction::RecordCallReturnTable(
        std::string(kCreateGuildleveDirectorFunction),
        { lua::LuaCallbackTableField::Number(
            "actorId",
            static_cast<double>(directorActorId)) },
        MakeDirectorFunctions(
            directorActorId,
            true),
        true);
}

[[nodiscard]] lua::LuaCallbackTableFunction makeCreateDirectorFunction(
    std::uint32_t zoneId,
    std::uint32_t directorId)
{
    const std::uint32_t directorActorId =
        MakeDirectorActorId(zoneId, directorId);
    return lua::LuaCallbackTableFunction::RecordCallReturnTable(
        std::string(kCreateDirectorFunction),
        { lua::LuaCallbackTableField::Number(
            "actorId",
            static_cast<double>(directorActorId)) },
        MakeDirectorFunctions(directorActorId),
        true);
}

[[nodiscard]] lua::LuaCallbackTableFunction makeCreateContentAreaFunction(
    std::uint32_t zoneId,
    std::uint32_t directorId,
    std::uint32_t contentAreaId)
{
    const std::uint32_t directorActorId =
        MakeDirectorActorId(zoneId, directorId);
    // Generated spawnActor ids count up from this floor, so it sits in the
    // spawn-ordinal band rather than aliasing the battle NPC numbers.
    const std::uint32_t contentActorIdBase =
        MakeContentSpawnActorId(zoneId, 0, 0);
    return lua::LuaCallbackTableFunction::RecordCallReturnTable(
        std::string(kCreateContentAreaFunction),
        { lua::LuaCallbackTableField::Number(
              "actorId",
              static_cast<double>(directorActorId)),
          lua::LuaCallbackTableField::Number(
              "contentAreaId",
              static_cast<double>(contentAreaId)),
          // The run id is assigned when native registers the area.
          lua::LuaCallbackTableField::Number("runId", 0.0) },
        { lua::LuaCallbackTableFunction::Table(
              std::string(kGetContentDirectorFunction),
              { lua::LuaCallbackTableField::Number(
                  "actorId",
                  static_cast<double>(directorActorId)) },
              MakeDirectorFunctions(directorActorId)),
          lua::LuaCallbackTableFunction::RecordCallWithLeadingNumberReturnGeneratedActor(
              std::string(kSpawnActorFunction),
              static_cast<double>(contentAreaId),
              static_cast<double>(contentActorIdBase),
              { std::string(kChangeStateFunction) }),
          lua::LuaCallbackTableFunction::RecordCallWithLeadingNumber(
              std::string(kContentFinishedFunction),
              static_cast<double>(contentAreaId)) },
        true);
}

} // namespace

[[nodiscard]] std::vector<lua::LuaCallbackTableFunction> MakeZoneObjectFunctions(
    std::uint32_t effectiveZoneId,
    std::uint32_t nextDirectorId,
    std::uint32_t nextContentAreaId,
    double        activeContentAreaId)
{
    return {
        makeCreateDirectorFunction(effectiveZoneId, nextDirectorId),
        makeCreateGuildleveDirectorFunction(effectiveZoneId, nextDirectorId),
        makeCreateContentAreaFunction(
            effectiveZoneId,
            nextDirectorId,
            nextContentAreaId),
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kChangeWeatherFunction)),
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSetDalamudFunction)),
        // Finishes the player's active content area.
        lua::LuaCallbackTableFunction::RecordCallWithLeadingNumber(
            std::string(kContentFinishedFunction),
            activeContentAreaId),
        lua::LuaCallbackTableFunction::RecordCallWithLeadingNumber(
            std::string(kContentFailedFunction),
            activeContentAreaId)
    };
}

} // namespace bahamut::map
