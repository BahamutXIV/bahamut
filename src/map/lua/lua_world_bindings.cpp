#include "lua_world_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "actor/system_actor_spawn.h"
#include "crafting/recipe_support.h"
#include "log/log.h"
#include "lua/lua_host.h"
#include "lua/name_lookup_key.h"
#include "lua_binding_arguments.h"
#include "lua_binding_names.h"
#include "lua_handle_resolver.h"
#include "lua_host_runtime.h"
#include "lua_player_bindings.h"
#include "lua_runtime.h"
#include "map_lua_recipe.h"
#include "map_lua_static_actor.h"
#include "map_session_container.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"

#include <algorithm>
#include <array>
#include <cstddef>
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

// A typed name that several zones share selects the normal zone of that name.
struct ZoneNameAlias
{
    std::string_view nameKey;
    std::uint32_t    zoneId;
};

constexpr std::array<ZoneNameAlias, 1> kZoneNameAliases{ { { "LIMSA_LOMINSA", 133U } } };

// Sorted ids of the zones whose zone name or place name carries the name key.
// An alias narrows a shared name to its one zone.
[[nodiscard]] std::vector<std::uint32_t> findZonesByName(
    std::span<const MapLuaZoneEntry> zones,
    std::string_view                 name)
{
    std::vector<std::uint32_t> ids;
    const std::string          nameKey = lua::NameLookupKey(name);
    if (nameKey.empty())
    {
        return ids;
    }
    for (const MapLuaZoneEntry& zone : zones)
    {
        if (lua::NameLookupKey(zone.zoneName) == nameKey ||
            (!zone.placeName.empty() && lua::NameLookupKey(zone.placeName) == nameKey))
        {
            ids.push_back(zone.zoneId);
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    for (const ZoneNameAlias& alias : kZoneNameAliases)
    {
        if (alias.nameKey == nameKey && std::binary_search(ids.begin(), ids.end(), alias.zoneId))
        {
            return { alias.zoneId };
        }
    }
    return ids;
}

[[nodiscard]] std::optional<std::uint32_t> contentAreaIdArgument(
    const LuaHandleValue& value)
{
    if (const lua::LuaHandleReference* reference =
            std::get_if<lua::LuaHandleReference>(&value.value))
    {
        if (reference->key.kind != lua::LuaHandleKind::Entity)
        {
            return std::nullopt;
        }
        const std::uint32_t actorId =
            static_cast<std::uint32_t>(reference->key.entity.actorId);
        return (actorId & 0xf0000000U) == kSyntheticContentAreaHandleBase
                   ? std::optional<std::uint32_t>(actorId & 0x0fffffffU)
                   : std::nullopt;
    }
    if (const LuaHandleTable* table = AsHandleTable(value))
    {
        const auto contentArea = table->fields.find("contentAreaId");
        if (contentArea != table->fields.end())
        {
            return AsHandleUnsigned<std::uint32_t>(contentArea->second);
        }
        const auto actor = table->fields.find("actorId");
        if (actor != table->fields.end())
        {
            const std::optional<std::uint32_t> actorId =
                AsHandleUnsigned<std::uint32_t>(actor->second);
            if (actorId.has_value() &&
                ((*actorId & 0xf0000000U) == kSyntheticContentAreaHandleBase))
            {
                return *actorId & 0x0fffffffU;
            }
        }
        return std::nullopt;
    }
    return AsHandleUnsigned<std::uint32_t>(value);
}

// getStaticActor looks up by name, getStaticActorById by id; a miss is nil and
// a nil argument is a miss. A wrong-typed argument is nullopt.
[[nodiscard]] std::optional<LuaHandleValue> makeStaticActorReference(
    std::span<const MapLuaStaticActorEntry> actors,
    std::string_view                        name,
    const LuaHandleValue&                   argument)
{
    if (IsHandleNil(argument))
    {
        return LuaHandleValue();
    }
    const MapLuaStaticActorEntry* actor = nullptr;
    if (name == "getStaticActor")
    {
        const std::optional<std::string> lookupName = AsHandleString(argument);
        if (!lookupName.has_value())
        {
            return std::nullopt;
        }
        const auto found = std::find_if(
            actors.begin(), actors.end(), [&](const MapLuaStaticActorEntry& entry)
            {
                return entry.actorName == *lookupName;
            });
        if (found != actors.end())
        {
            actor = &*found;
        }
    }
    else
    {
        const std::optional<std::uint32_t> actorId = AsHandleUnsigned<std::uint32_t>(argument);
        if (!actorId.has_value())
        {
            return std::nullopt;
        }
        actor = FindStaticActorEntry(actors, *actorId);
    }
    return actor == nullptr
               ? LuaHandleValue()
               : LuaHandleValue::Reference(LuaHandleKey::Entity({ actor->actorId }));
}

} // namespace

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerMoveInZoneAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    if (actorId.has_value() && call.arguments.size() == 2)
    {
        std::optional<std::uint32_t> zoneEntranceId =
            ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
        if (!zoneEntranceId.has_value())
        {
            return std::nullopt;
        }

        MapLuaRuntimeAction action;
        action.kind           = MapLuaRuntimeActionKind::WorldManagerDoPlayerMoveInZone;
        action.actorId        = *actorId;
        action.zoneEntranceId = *zoneEntranceId;
        return action;
    }

    std::optional<CharacterPosition> position =
        ReadPositionArguments(call.arguments, 1);
    if (!actorId.has_value() || !position.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::WorldManagerDoPlayerMoveInZone;
    action.actorId             = *actorId;
    action.destinationPosition = *position;
    const std::optional<std::uint16_t> spawnTypeValue =
        ReadOptionalUnsignedArgument<std::uint16_t>(call.arguments, 5, static_cast<std::uint16_t>(0x0F));
    if (!spawnTypeValue.has_value())
    {
        return std::nullopt;
    }
    action.spawnType = *spawnTypeValue;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerZoneChangeAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    if (actorId.has_value() && call.arguments.size() == 2)
    {
        std::optional<std::uint32_t> zoneEntranceId =
            ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
        if (!zoneEntranceId.has_value())
        {
            return std::nullopt;
        }

        MapLuaRuntimeAction action;
        action.kind           = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
        action.actorId        = *actorId;
        action.zoneEntranceId = *zoneEntranceId;
        return action;
    }

    std::optional<std::uint32_t> destinationZoneId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 8);
    std::optional<std::string>  destinationPrivateArea;
    std::optional<std::int32_t> destinationPrivateAreaType =
        ReadSignedNumberArgument<std::int32_t>(call.arguments, 2);
    std::optional<std::uint16_t> spawnType =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 3);
    std::optional<CharacterPosition> position =
        ReadPositionArguments(call.arguments, 4);
    if (!actorId.has_value() || !destinationZoneId.has_value() || !ReadNullableStringArgument(call.arguments, 1, destinationPrivateArea) || !destinationPrivateAreaType.has_value() || !spawnType.has_value() || !position.has_value())
    {
        ShowWarningFmt(
            "lua: MakeWorldManagerZoneChangeAction rejected changeZone for actor {}",
            actorId.value_or(0));
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                       = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    action.actorId                    = *actorId;
    action.destinationZoneId          = *destinationZoneId;
    action.destinationPrivateArea     = std::move(destinationPrivateArea);
    action.destinationPrivateAreaType = *destinationPrivateAreaType;
    action.spawnType                  = *spawnType;
    action.destinationPosition        = *position;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerPlayerAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaRuntimeActionKind                  kind)
{
    std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value() || *actorId == 0 || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = kind;
    action.actorId = *actorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerSetPlayerLevelAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint16_t> level   = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    if (!actorId.has_value() || !level.has_value() || *actorId == 0 || call.arguments.size() != 2)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
    action.actorId     = *actorId;
    action.playerLevel = *level;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToPrivateAreaAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string> privateAreaName;
    if (!ReadNullableStringArgument(call.arguments, 1, privateAreaName) || !privateAreaName.has_value())
    {
        return std::nullopt;
    }
    std::optional<std::int32_t> privateAreaType =
        ReadSignedNumberArgument<std::int32_t>(call.arguments, 2);
    if (!actorId.has_value() || !privateAreaType.has_value() || (call.arguments.size() != 3 && call.arguments.size() != 7))
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                       = MapLuaRuntimeActionKind::WorldManagerWarpToPrivateArea;
    action.actorId                    = *actorId;
    action.destinationPrivateArea     = std::move(privateAreaName);
    action.destinationPrivateAreaType = *privateAreaType;
    action.spawnType                  = 15;
    if (call.arguments.size() == 7)
    {
        std::optional<CharacterPosition> position =
            ReadPositionArguments(call.arguments, 3);
        if (!position.has_value())
        {
            return std::nullopt;
        }

        action.destinationPosition    = *position;
        action.hasDestinationPosition = true;
    }

    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerReleasePlayerAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!actorId.has_value() || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::WorldManagerReleasePlayer;
    action.actorId = *actorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToActorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // Accepts an actor-lookup entry or a bare numeric actor id.
    std::optional<std::uint32_t> targetActorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!targetActorId.has_value() || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::WorldManagerWarpToActor;
    action.actorId = *targetActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerAmbientMobAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaRuntimeActionKind                  kind)
{
    std::optional<std::uint32_t> bnpcId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!bnpcId.has_value() || *bnpcId == 0U || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = kind;
    action.battleNpcId = *bnpcId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerSpawnActorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorClassId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    std::optional<CharacterPosition> position =
        ReadPositionArguments(call.arguments, 1);
    if (!actorClassId.has_value() || *actorClassId == 0U ||
        !position.has_value() || call.arguments.size() != 5)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                 = MapLuaRuntimeActionKind::WorldManagerSpawnActor;
    action.contentActorClassId  = *actorClassId;
    action.contentActorPosition = *position;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerActorAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaRuntimeActionKind                  kind)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value() || *actorId == 0U || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = kind;
    action.actorId = *actorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerSetActorStateAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> mainState =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<std::uint32_t> subState =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    if (!actorId.has_value() || *actorId == 0U || !mainState.has_value() ||
        !subState.has_value() || call.arguments.size() != 3)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::WorldManagerSetActorState;
    action.actorId       = *actorId;
    action.actorState    = *mainState;
    action.actorSubState = *subState;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerMovePlayerToActorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> targetActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::uint32_t> destinationActorId =
        ReadActorIdArgument(call.arguments, 1);
    if (!targetActorId.has_value() || !destinationActorId.has_value() ||
        call.arguments.size() != 2)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::WorldManagerMovePlayerToActor;
    action.actorId       = *targetActorId;
    action.targetActorId = *destinationActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerGmBehestAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::string> verb = ReadStringArgument(call.arguments, 0);
    if (!verb.has_value() || call.arguments.size() != 1 ||
        (*verb != "status" && *verb != "signup" && *verb != "start" && *verb != "reset"))
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::WorldManagerGmBehest;
    action.message = *verb;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerGmGuildleveAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MapLuaRuntimeActionKind            kind)
{
    const auto id = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    if (!id.has_value() || *id == 0 || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = kind;
    action.guildleveId = *id;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToPublicAreaAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!actorId.has_value() || (call.arguments.size() != 1 && call.arguments.size() != 5))
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::WorldManagerWarpToPublicArea;
    action.actorId   = *actorId;
    action.spawnType = 15;
    if (call.arguments.size() == 5)
    {
        std::optional<CharacterPosition> position =
            ReadPositionArguments(call.arguments, 1);
        if (!position.has_value())
        {
            return std::nullopt;
        }

        action.destinationPosition    = *position;
        action.hasDestinationPosition = true;
    }

    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToAetheryteAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> aetheryteId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<std::uint32_t> sourceAetheryteId;
    bool                         returnRequest = false;
    bool                         innReturn     = false;
    if (call.arguments.size() == 3)
    {
        const std::optional<bool> returnArgument =
            ReadBooleanArgument(call.arguments, 2);
        if (returnArgument.has_value())
        {
            returnRequest = true;
            innReturn     = *returnArgument;
        }
        else
        {
            sourceAetheryteId =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
            if (!sourceAetheryteId.has_value())
            {
                return std::nullopt;
            }
        }
    }
    if (!actorId.has_value() || !aetheryteId.has_value() ||
        (!returnRequest && *aetheryteId == 0) ||
        (call.arguments.size() != 2 && call.arguments.size() != 3))
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::WorldManagerWarpToAetheryte;
    action.actorId           = *actorId;
    action.aetheryteId       = *aetheryteId;
    action.sourceAetheryteId = sourceAetheryteId.value_or(0U);
    action.returnRequest     = returnRequest;
    action.innReturn         = innReturn;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerWarpToPositionAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<CharacterPosition> position =
        ReadPositionArguments(call.arguments, 1);
    if (!actorId.has_value() || !position.has_value() || call.arguments.size() != 5)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                   = MapLuaRuntimeActionKind::WorldManagerDoPlayerMoveInZone;
    action.actorId                = *actorId;
    action.destinationPosition    = *position;
    action.hasDestinationPosition = true;
    action.spawnType              = protocol::map::kSetActorPositionSpawnTypeWarpDuty;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerZoneChangeContentAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::uint32_t> contentAreaId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<CharacterPosition> position =
        ReadPositionArguments(call.arguments, 2);
    if (!actorId.has_value() || !position.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent;
    action.actorId = *actorId;
    if (contentAreaId.has_value())
    {
        action.contentAreaId    = *contentAreaId;
        action.hasContentAreaId = true;
    }
    action.destinationPosition = *position;
    const std::optional<std::uint16_t> spawnTypeValue =
        ReadOptionalUnsignedArgument<std::uint16_t>(call.arguments, 6, static_cast<std::uint16_t>(16));
    if (!spawnTypeValue.has_value())
    {
        return std::nullopt;
    }
    action.spawnType = *spawnTypeValue;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellCreateAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string>   linkshellName = ReadStringArgument(call.arguments, 1);
    std::optional<std::uint16_t> crestId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 2);
    if (!playerActorId.has_value() || !linkshellName.has_value() || !crestId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCreate;
    action.actorId          = *playerActorId;
    action.linkshellName    = std::move(*linkshellName);
    action.linkshellCrestId = *crestId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellChangeActiveAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string> linkshellName = ReadStringArgument(call.arguments, 1);
    if (!playerActorId.has_value() || !linkshellName.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellChangeActive;
    action.actorId       = *playerActorId;
    action.linkshellName = std::move(*linkshellName);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellInviteAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string> linkshellName = ReadStringArgument(call.arguments, 1);
    if (!playerActorId.has_value() || !linkshellName.has_value() || call.arguments.size() < 3)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellInviteMember;
    action.actorId       = *playerActorId;
    action.linkshellName = std::move(*linkshellName);

    if (call.arguments[2].type == lua::LuaCallbackArgumentType::String)
    {
        std::optional<std::string> inviteeName = ReadStringArgument(call.arguments, 2);
        if (!inviteeName.has_value() || inviteeName->empty())
        {
            return std::nullopt;
        }
        action.linkshellMemberName = std::move(*inviteeName);
        return action;
    }

    std::optional<std::uint32_t> invitedActorId =
        ReadActorIdOrNumberArgument(call.arguments, 2);
    if (!invitedActorId.has_value())
    {
        return std::nullopt;
    }
    action.memberActorId = *invitedActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellCancelInviteAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!playerActorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCancelInvite;
    action.actorId = *playerActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellLeaveAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string> linkshellName = ReadStringArgument(call.arguments, 1);
    if (!playerActorId.has_value() || !linkshellName.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellLeave;
    action.actorId       = *playerActorId;
    action.linkshellName = std::move(*linkshellName);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellKickAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string> linkshellName = ReadStringArgument(call.arguments, 1);
    std::optional<std::string> kickedName    = ReadStringArgument(call.arguments, 2);
    if (!playerActorId.has_value() || !linkshellName.has_value() || !kickedName.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellKick;
    action.actorId             = *playerActorId;
    action.linkshellName       = std::move(*linkshellName);
    action.linkshellMemberName = std::move(*kickedName);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldManagerLinkshellRankChangeAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string>  linkshellName = ReadStringArgument(call.arguments, 1);
    std::optional<std::string>  memberName    = ReadStringArgument(call.arguments, 2);
    std::optional<std::uint8_t> rank =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 3);
    if (!playerActorId.has_value() || !linkshellName.has_value() || !memberName.has_value() || !rank.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellRankChange;
    action.actorId             = *playerActorId;
    action.linkshellName       = std::move(*linkshellName);
    action.linkshellMemberName = std::move(*memberName);
    action.linkshellRank       = *rank;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePartyRequestAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaPartyRequest                       nameRequest,
    MapLuaPartyRequest                       actorIdRequest)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!playerActorId.has_value() || call.arguments.size() < 2)
    {
        return std::nullopt;
    }

    if (call.arguments[1].type == lua::LuaCallbackArgumentType::String)
    {
        std::optional<std::string> targetName = ReadStringArgument(call.arguments, 1);
        if (!targetName.has_value() || targetName->empty())
        {
            return std::nullopt;
        }

        MapLuaRuntimeAction action;
        action.kind            = MapLuaRuntimeActionKind::WorldManagerRequestPartyChange;
        action.actorId         = *playerActorId;
        action.partyRequest    = nameRequest;
        action.partyTargetName = std::move(*targetName);
        return action;
    }

    if (call.arguments[1].type == lua::LuaCallbackArgumentType::ActorId ||
        call.arguments[1].type == lua::LuaCallbackArgumentType::Number)
    {
        std::optional<std::uint32_t> targetActorId =
            ReadActorIdOrNumberArgument(call.arguments, 1);
        if (!targetActorId.has_value() || *targetActorId == 0U)
        {
            return std::nullopt;
        }

        MapLuaRuntimeAction action;
        action.kind          = MapLuaRuntimeActionKind::WorldManagerRequestPartyChange;
        action.actorId       = *playerActorId;
        action.partyRequest  = actorIdRequest;
        action.memberActorId = *targetActorId;
        return action;
    }

    return std::nullopt;
}

std::optional<LuaHandleValue> MapLuaHandleResolver::CallGlobalMethod(
    std::string_view                name,
    std::span<const LuaHandleValue> arguments) const
{
    if (name == "getRecipeIdsForCrafter")
    {
        const std::optional<std::uint8_t>     classId = arguments.empty()
                                                            ? std::nullopt
                                                            : AsHandleUnsigned<std::uint8_t>(arguments.front());
        std::vector<const MapLuaRecipeEntry*> recipes;
        if (classId.has_value())
        {
            for (const MapLuaRecipeEntry& recipe : impl_->context.recipes)
            {
                const auto crafters = crafting::RecipeCraftersForJob(recipe.job);
                if (crafters.empty() ||
                    std::find(crafters.begin(), crafters.end(), *classId) != crafters.end())
                {
                    recipes.push_back(&recipe);
                }
            }
        }
        // An optional second argument narrows the class catalog to one result
        // item before the eight-result cap; nil means no filter.
        if (arguments.size() > 1 && !arguments[1].IsNil())
        {
            const std::optional<std::uint32_t> resultItemId = AsHandleUnsigned<std::uint32_t>(arguments[1]);
            std::erase_if(recipes, [&](const MapLuaRecipeEntry* recipe)
                          {
                              return !resultItemId.has_value() || recipe->resultItemId != *resultItemId;
                          });
        }
        std::stable_sort(recipes.begin(), recipes.end(), [](const auto* left, const auto* right)
                         {
                             return left->resultItemId < right->resultItemId;
                         });
        std::map<std::int64_t, LuaHandleValue> indexed;
        for (std::size_t index = 0; index < std::min(recipes.size(), std::size_t{ 8 }); ++index)
        {
            indexed.emplace(static_cast<std::int64_t>(index + 1),
                            static_cast<double>(recipes[index]->id));
        }
        return LuaHandleValue::Table({}, std::move(indexed));
    }

    if (name == "getWorldManager")
    {
        return LuaHandleValue::Reference(
            LuaHandleKey::Entity({ kWorldManagerHandleActorId }));
    }

    if (name == "getWorldMaster")
    {
        return LuaHandleValue::Reference(
            LuaHandleKey::Entity({ kWorldMasterActorId }));
    }

    if (name == "getLuaInstance")
    {
        return LuaHandleValue::Reference(
            LuaHandleKey::Entity({ kLuaInstanceHandleActorId }));
    }

    if (name == "getStaticActor" || name == "getStaticActorById")
    {
        if (arguments.empty())
        {
            return LuaHandleValue();
        }

        return makeStaticActorReference(impl_->context.staticActors, name, arguments.front());
    }

    return std::nullopt;
}

ArmResult ResolveEntityScope::ResolveWorldHandles() const
{
    if (key.actorId == kWorldManagerHandleActorId)
    {
        fields.emplace("actorId", static_cast<double>(kWorldManagerHandleActorId));
        for (std::string_view name : {
                 "getActorInWorldByUniqueId", "getPCInWorld", "getOnlinePlayers", "getArea", "getZoneIdByName", "getZoneEntranceId", "changeZone", "changeZoneContent", "warpToPublicArea", "warpToPrivateArea", "warpToAetheryte", "warpToPosition", "movePlayerInZone", "releasePlayer", "warpToActor", "movePlayerToActor", "spawnActor", "despawnActor", "setActorState", "spawnAmbientMob", "despawnAmbientMob", "spawnBattleNpcById", "engageContentBattleNpc", "jailPlayer", "pardonPlayer", "setPlayerLevel", "toggleImmortal", "toggleGmBadge", "gmBehest", "gmAcceptGuildleve", "gmRestoreGuildleveAllowance", "requestWorldLinkshellCreate", "requestWorldLinkshellModify", "requestWorldLinkshellDisband", "requestWorldLinkshellChangeActive", "requestWorldLinkshellInviteMember", "requestWorldLinkshellCancelInvite", "requestWorldLinkshellLeave", "requestWorldLinkshellKick", "requestWorldLinkshellRankChange", "requestWorldPartyInvite", "requestWorldPartyJoin", "requestWorldPartyPromote", "requestWorldPartyKick", "requestWorldPartyLeave", "requestWorldPartyDisband", "requestWorldGroupInviteResult", "requestWorldTradeOffer", "requestWorldTradeCancel", "requestWorldTradeAccept" })
        {
            method(name);
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    if (key.actorId == kLuaInstanceHandleActorId)
    {
        fields.emplace("getID", LuaHandleValue::Method("getID"));
        fields.emplace("onSignal", LuaHandleValue::Method("onSignal"));
        return LuaHandleValue::Table(std::move(fields));
    }
    if (key.actorId == kWorldMasterActorId)
    {
        fields.emplace("actorId", static_cast<double>(kWorldMasterActorId));
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ResultsArmResult CallResultsScope::CallWorldZoneLookupArm() const
{
    if (key.actorId == kWorldManagerHandleActorId && name == "getZoneIdByName" && !arguments.empty())
    {
        // A name shared by several zones returns nil and the sorted candidate ids.
        const std::optional<std::string> lookupName = AsHandleString(arguments.front());
        if (lookupName.has_value())
        {
            const std::vector<std::uint32_t> ids = findZonesByName(impl_->context.zones, *lookupName);
            if (ids.size() > 1U)
            {
                std::map<std::int64_t, LuaHandleValue> candidates;
                for (const std::uint32_t id : ids)
                {
                    candidates.emplace(static_cast<std::int64_t>(candidates.size() + 1U), static_cast<double>(id));
                }
                return std::vector<LuaHandleValue>{ LuaHandleValue(), LuaHandleValue::Table({}, std::move(candidates)) };
            }
        }
    }

    return {};
}

ArmResult CallEntityScope::CallWorldManagerArm() const
{
    if (key.actorId == kWorldManagerHandleActorId)
    {
        const auto findEntryByName = [](std::span<const lua::LuaCallbackActorLookupEntry> entries,
                                        std::string_view                                  lookupName)
            -> std::optional<std::uint32_t>
        {
            const auto found = std::find_if(
                entries.begin(), entries.end(), [lookupName](const lua::LuaCallbackActorLookupEntry& entry)
                {
                    return entry.name == lookupName;
                });
            return found == entries.end()
                       ? std::nullopt
                       : std::optional<std::uint32_t>(found->actorId);
        };
        if (name == "getActorInWorldByUniqueId" || name == "getPCInWorld")
        {
            if (arguments.empty())
            {
                return LuaHandleValue();
            }
            if (IsHandleNil(arguments.front()))
            {
                return LuaHandleValue();
            }
            const std::optional<std::string> lookupName = AsHandleString(arguments.front());
            if (!lookupName.has_value())
            {
                return std::nullopt;
            }
            std::optional<std::uint32_t> actorId =
                findEntryByName(impl_->context.playersInWorld, *lookupName);
            if (name == "getPCInWorld" && !actorId.has_value())
            {
                // Typed names match by the shared name key when exactly one player does.
                const std::string wanted = lua::NameLookupKey(*lookupName);
                for (const lua::LuaCallbackActorLookupEntry& entry : impl_->context.playersInWorld)
                {
                    if (wanted.empty() || lua::NameLookupKey(entry.name) != wanted)
                    {
                        continue;
                    }
                    if (actorId.has_value())
                    {
                        actorId.reset();
                        break;
                    }
                    actorId = entry.actorId;
                }
            }
            if (name == "getActorInWorldByUniqueId" && !actorId.has_value())
            {
                const auto found = std::find_if(
                    impl_->context.worldActors.begin(), impl_->context.worldActors.end(), [&](const MapLuaStaticActorEntry& entry)
                    {
                        return entry.actorName == *lookupName;
                    });
                if (found != impl_->context.worldActors.end())
                {
                    actorId = found->actorId;
                }
            }
            return actorId.has_value()
                       ? LuaHandleValue::Reference(LuaHandleKey::Entity({ *actorId }))
                       : LuaHandleValue();
        }
        if (name == "getOnlinePlayers")
        {
            std::vector<LuaHandleValue> players;
            if (impl_->context.sessions != nullptr)
            {
                for (const std::uint32_t sessionId : impl_->context.sessions->SessionIds())
                {
                    const MapSession* online = impl_->context.sessions->GetSession(sessionId);
                    if (online == nullptr || !online->character.has_value() || online->isClientless)
                    {
                        continue;
                    }
                    const auto zone = std::find_if(
                        impl_->context.zones.begin(), impl_->context.zones.end(), [online](const MapLuaZoneEntry& entry)
                        {
                            return entry.zoneId == online->character->EffectiveZoneId();
                        });
                    players.push_back(MakeHandleTable({ { "name", online->character->name },
                                                        { "zone", zone != impl_->context.zones.end() ? zone->placeName : std::string() } }));
                }
            }
            return MakeArray(std::move(players));
        }
        if (name == "getArea")
        {
            if (arguments.empty())
            {
                return LuaHandleValue();
            }
            if (IsHandleNil(arguments.front()))
            {
                return LuaHandleValue();
            }
            const std::optional<std::uint32_t> zoneId =
                AsHandleUnsigned<std::uint32_t>(arguments.front());
            if (!zoneId.has_value())
            {
                return std::nullopt;
            }
            const lua::LuaZoneKey zoneKey{
                *zoneId,
                *zoneId == impl_->context.zoneId ? impl_->context.instanceGeneration : 0
            };
            return impl_->ZoneExists(zoneKey)
                       ? std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                             LuaHandleKey::Zone(zoneKey)))
                       : std::optional<LuaHandleValue>(LuaHandleValue());
        }
        if (name == "getZoneIdByName")
        {
            if (arguments.empty())
            {
                return LuaHandleValue(0.0);
            }
            const std::optional<std::string> lookupName = AsHandleString(arguments.front());
            if (!lookupName.has_value())
            {
                return LuaHandleValue(0.0);
            }
            const std::vector<std::uint32_t> ids = findZonesByName(impl_->context.zones, *lookupName);
            return LuaHandleValue(ids.size() == 1U ? static_cast<double>(ids.front()) : 0.0);
        }
        if (name == "getZoneEntranceId")
        {
            if (arguments.empty())
            {
                return LuaHandleValue(0.0);
            }
            const std::optional<std::size_t> index =
                AsHandleUnsigned<std::size_t>(arguments.front());
            return !index.has_value() || *index >= impl_->context.zoneEntranceDefaults.size()
                       ? LuaHandleValue(0.0)
                       : LuaHandleValue(static_cast<double>(
                             impl_->context.zoneEntranceDefaults[*index]));
        }
        if (name == "spawnBattleNpcById")
        {
            const std::optional<std::uint32_t> battleNpcId = arguments.empty()
                                                                 ? std::nullopt
                                                                 : AsHandleUnsigned<std::uint32_t>(
                                                                       arguments.front());
            const MapContentBattleSpawnPoint*  spawnPoint =
                battleNpcId.has_value()
                    ? FindBattleSpawnPointByBattleNpcId(
                          impl_->context.mobSpawnPoints, *battleNpcId)
                    : nullptr;
            if (spawnPoint == nullptr)
            {
                return LuaHandleValue();
            }
            // A class override outside the companion band yields nil, so the
            // script's nil guard sees the dropped spawn.
            if (arguments.size() > 2 && !arguments[2].IsNil())
            {
                const std::optional<std::uint32_t> classOverride =
                    AsHandleUnsigned<std::uint32_t>(arguments[2]);
                if (!classOverride.has_value() || *classOverride < kSnpcCompanionClassFirst ||
                    *classOverride > kSnpcCompanionClassLast)
                {
                    return LuaHandleValue();
                }
            }
            std::vector<LuaHandleValue> routed(arguments.begin(), arguments.end());
            std::uint32_t               contentAreaId = 0;
            if (arguments.size() > 1)
            {
                const std::optional<std::uint32_t> resolvedContentAreaId =
                    contentAreaIdArgument(arguments[1]);
                if (resolvedContentAreaId.has_value())
                {
                    contentAreaId = *resolvedContentAreaId;
                    routed[1]     = static_cast<double>(contentAreaId);
                }
            }
            const std::uint32_t actorId = MakeContentBattleNpcActorId(
                spawnPoint->zoneId,
                ContentInstanceSlotFor(impl_->contentAreas, contentAreaId),
                ContentBattleNpcMemberNumber(*spawnPoint));
            // Argument 2 is the slotted id the handle was minted for;
            // ContentAreaSpawnBattleNpc reads it back instead of re-deriving.
            while (routed.size() < 2)
            {
                routed.emplace_back(static_cast<double>(contentAreaId));
            }
            routed.insert(
                routed.begin() + 2,
                LuaHandleValue::Reference(LuaHandleKey::Entity({ actorId })));
            impl_->Record(LuaHandleKey::Entity(key), name, routed);
            impl_->RememberGeneratedContentActor(actorId, contentAreaId, true);
            return LuaHandleValue::Reference(LuaHandleKey::Entity({ actorId }));
        }
        if (name == "changeZoneContent" && arguments.size() > 1)
        {
            std::vector<LuaHandleValue> routed(arguments.begin(), arguments.end());
            if (const std::optional<std::uint32_t> contentAreaId =
                    contentAreaIdArgument(arguments[1]);
                contentAreaId.has_value())
            {
                routed[1] = static_cast<double>(*contentAreaId);
            }
            impl_->Record(LuaHandleKey::Entity(key), name, routed);
            return LuaHandleValue();
        }
    }

    return {};
}

namespace
{

inline constexpr std::string_view kGetActorInWorldByUniqueIdFunction =
    "getActorInWorldByUniqueId";
inline constexpr std::string_view kGetPCInWorldFunction      = "getPCInWorld";
inline constexpr std::string_view kGetAreaFunction           = "getArea";
inline constexpr std::string_view kGetZoneEntranceIdFunction = "getZoneEntranceId";
inline constexpr std::string_view kRequestWorldLinkshellCreateFunction =
    "requestWorldLinkshellCreate";
inline constexpr std::string_view kRequestWorldLinkshellModifyFunction = "requestWorldLinkshellModify";
inline constexpr std::string_view kRequestWorldLinkshellDisbandFunction =
    "requestWorldLinkshellDisband";
inline constexpr std::string_view kRequestWorldLinkshellChangeActiveFunction =
    "requestWorldLinkshellChangeActive";
inline constexpr std::string_view kRequestWorldLinkshellInviteMemberFunction =
    "requestWorldLinkshellInviteMember";
inline constexpr std::string_view kRequestWorldLinkshellCancelInviteFunction =
    "requestWorldLinkshellCancelInvite";
inline constexpr std::string_view kRequestWorldLinkshellLeaveFunction =
    "requestWorldLinkshellLeave";
inline constexpr std::string_view kRequestWorldLinkshellKickFunction =
    "requestWorldLinkshellKick";
inline constexpr std::string_view kRequestWorldLinkshellRankChangeFunction =
    "requestWorldLinkshellRankChange";
inline constexpr std::string_view kRequestWorldPartyInviteFunction =
    "requestWorldPartyInvite";
inline constexpr std::string_view kRequestWorldPartyJoinFunction =
    "requestWorldPartyJoin";
inline constexpr std::string_view kRequestWorldPartyPromoteFunction =
    "requestWorldPartyPromote";
inline constexpr std::string_view kRequestWorldPartyKickFunction =
    "requestWorldPartyKick";
inline constexpr std::string_view kRequestWorldPartyLeaveFunction =
    "requestWorldPartyLeave";
inline constexpr std::string_view kRequestWorldPartyDisbandFunction =
    "requestWorldPartyDisband";
inline constexpr std::string_view kRequestWorldGroupInviteResultFunction =
    "requestWorldGroupInviteResult";
inline constexpr std::string_view kRequestWorldTradeOfferFunction =
    "requestWorldTradeOffer";
inline constexpr std::string_view kRequestWorldTradeCancelFunction =
    "requestWorldTradeCancel";
inline constexpr std::string_view kRequestWorldTradeAcceptFunction =
    "requestWorldTradeAccept";

[[nodiscard]] std::vector<lua::LuaCallbackActorLookupEntry>
makeStarterBattleNpcLookupEntries(
    std::span<const MapContentBattleSpawnPoint> spawnPoints)
{
    std::vector<lua::LuaCallbackActorLookupEntry> lookupEntries;
    lookupEntries.reserve(spawnPoints.size());
    for (const MapContentBattleSpawnPoint& spawnPoint : spawnPoints)
    {
        lua::LuaCallbackActorLookupEntry lookupEntry;
        lookupEntry.name = std::string(spawnPoint.uniqueId);
        // Installed only on the no-resolver fallback, which has no content
        // instance to slot against.
        lookupEntry.actorId = MakeContentBattleNpcActorId(
            spawnPoint.zoneId,
            0,
            ContentBattleNpcMemberNumber(spawnPoint));
        lookupEntry.actorClassId = spawnPoint.actorClassId;
        lookupEntry.lookupKey    = static_cast<std::int32_t>(spawnPoint.battleNpcId);
        // Content onCreate drives battle NPC state through the returned handle
        // before a roster snapshot exists.
        lookupEntry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kChangeStateFunction));
        lookupEntry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kSetModFunction));
        lookupEntry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kMoveToFunction));
        lookupEntries.push_back(std::move(lookupEntry));
    }

    return lookupEntries;
}

[[nodiscard]] std::vector<lua::LuaCallbackActorLookupEntry> makeAreaLookupEntries(
    std::span<const MapLuaZoneEntry> zones,
    std::uint32_t                    nextDirectorId)
{
    std::vector<lua::LuaCallbackActorLookupEntry> entries;
    entries.reserve(zones.size());
    for (const MapLuaZoneEntry& zone : zones)
    {
        lua::LuaCallbackActorLookupEntry entry;
        entry.lookupKey                          = static_cast<std::int32_t>(zone.zoneId);
        entry.actorId                            = MakeDirectorActorId(zone.zoneId, nextDirectorId);
        entry.globalCallFunctionNamesWithActorId = {
            std::string(kCreateDirectorFunction)
        };
        entries.push_back(std::move(entry));
    }

    return entries;
}

// The caller parks on waitForSignal('ls_result') until LinkshellResult resumes it.

[[nodiscard]] std::optional<MapLuaRuntimeAction> makePartyLeaveAction(
    const lua::LuaCallbackTableRecordedCall& call,
    MapLuaPartyRequest                       request)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!playerActorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind         = MapLuaRuntimeActionKind::WorldManagerRequestPartyChange;
    action.actorId      = *playerActorId;
    action.partyRequest = request;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeGroupInviteResultAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::uint32_t> groupType =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<std::uint32_t> result =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    if (!playerActorId.has_value() || !groupType.has_value() || !result.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::WorldManagerRequestGroupInviteResult;
    action.actorId           = *playerActorId;
    action.groupType         = *groupType;
    action.groupInviteResult = *result;
    return action;
}

} // namespace

[[nodiscard]] lua::LuaCallbackTableFunction MakeWorldManagerFunction(
    std::vector<lua::LuaCallbackActorLookupEntry> worldActorLookupEntries,
    std::vector<lua::LuaCallbackActorLookupEntry> playerLookupEntries,
    std::span<const MapLuaZoneEntry>              zones,
    std::span<const std::int32_t>                 zoneEntranceDefaults,
    std::span<const MapContentBattleSpawnPoint>   mobSpawnPoints,
    std::uint32_t                                 nextDirectorId)
{
    return lua::LuaCallbackTableFunction::Table(
        std::string(kGetWorldManagerFunction),
        { lua::LuaCallbackTableFunction::ActorLookupByName(
              std::string(kGetActorInWorldByUniqueIdFunction),
              std::move(worldActorLookupEntries)),
          lua::LuaCallbackTableFunction::ActorLookupByName(
              std::string(kGetPCInWorldFunction),
              std::move(playerLookupEntries)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kReleasePlayerFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kWarpToActorFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kMovePlayerToActorFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kSpawnActorFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kDespawnActorFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kSetActorStateFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kSpawnAmbientMobFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kDespawnAmbientMobFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCallReturnActorLookupByNumberArgument(
              std::string(kSpawnBattleNpcByIdFunction),
              makeStarterBattleNpcLookupEntries(mobSpawnPoints)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kEngageContentBattleNpcFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kDoZoneChangeFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kDoZoneChangeContentFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kWarpToPublicAreaFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kWarpToPrivateAreaFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kWarpToAetheryteFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kJailPlayerFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kPardonPlayerFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kSetPlayerLevelFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kToggleImmortalFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kToggleGmBadgeFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kGmBehestFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kGmAcceptGuildleveFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kGmRestoreAllowanceFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kWarpToPositionFunction)),
          lua::LuaCallbackTableFunction::ActorLookupByLookupKey(
              std::string(kGetAreaFunction),
              makeAreaLookupEntries(zones, nextDirectorId)),
          lua::LuaCallbackTableFunction::NumberForNumberArgumentMap(
              std::string(kGetZoneEntranceIdFunction),
              std::vector<std::int32_t>(
                  zoneEntranceDefaults.begin(), zoneEntranceDefaults.end())),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kDoPlayerMoveInZoneFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellCreateFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(std::string(kRequestWorldLinkshellModifyFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellDisbandFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellChangeActiveFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellInviteMemberFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellCancelInviteFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellLeaveFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellKickFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldLinkshellRankChangeFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldPartyInviteFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldPartyJoinFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldPartyPromoteFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldPartyKickFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldPartyLeaveFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldPartyDisbandFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldGroupInviteResultFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldTradeOfferFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldTradeCancelFunction)),
          lua::LuaCallbackTableFunction::RecordGlobalCall(
              std::string(kRequestWorldTradeAcceptFunction)) });
}

// Linkshell, party, and trade calls all terminate in a world-service request,
// so they share one dispatch step instead of extending the recorded-call chain.
[[nodiscard]] bool IsWorldServiceRequestFunction(std::string_view name)
{
    return name == kRequestWorldLinkshellModifyFunction || name == kRequestWorldLinkshellCreateFunction ||
           name == kRequestWorldLinkshellDisbandFunction ||
           name == kRequestWorldLinkshellChangeActiveFunction ||
           name == kRequestWorldLinkshellInviteMemberFunction ||
           name == kRequestWorldLinkshellCancelInviteFunction ||
           name == kRequestWorldLinkshellLeaveFunction ||
           name == kRequestWorldLinkshellKickFunction ||
           name == kRequestWorldLinkshellRankChangeFunction ||
           name == kRequestWorldPartyInviteFunction ||
           name == kRequestWorldPartyJoinFunction ||
           name == kRequestWorldPartyPromoteFunction ||
           name == kRequestWorldPartyKickFunction ||
           name == kRequestWorldPartyLeaveFunction ||
           name == kRequestWorldPartyDisbandFunction ||
           name == kRequestWorldGroupInviteResultFunction ||
           name == kRequestWorldTradeOfferFunction ||
           name == kRequestWorldTradeCancelFunction ||
           name == kRequestWorldTradeAcceptFunction;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeWorldServiceRequestAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (call.name == kRequestWorldLinkshellModifyFunction)
    {
        auto action = MakeWorldManagerLinkshellCreateAction(call);
        if (action.has_value())
        {
            action->kind = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellModify;
        }
        return action;
    }
    if (call.name == kRequestWorldLinkshellCreateFunction)
    {
        return MakeWorldManagerLinkshellCreateAction(call);
    }
    if (call.name == kRequestWorldLinkshellDisbandFunction)
    {
        auto action = MakeWorldManagerLinkshellChangeActiveAction(call);
        if (action.has_value())
        {
            action->kind = MapLuaRuntimeActionKind::WorldManagerRequestLinkshellDisband;
        }
        return action;
    }
    if (call.name == kRequestWorldLinkshellChangeActiveFunction)
    {
        return MakeWorldManagerLinkshellChangeActiveAction(call);
    }
    if (call.name == kRequestWorldLinkshellInviteMemberFunction)
    {
        return MakeWorldManagerLinkshellInviteAction(call);
    }
    if (call.name == kRequestWorldLinkshellCancelInviteFunction)
    {
        return MakeWorldManagerLinkshellCancelInviteAction(call);
    }
    if (call.name == kRequestWorldLinkshellLeaveFunction)
    {
        return MakeWorldManagerLinkshellLeaveAction(call);
    }
    if (call.name == kRequestWorldLinkshellKickFunction)
    {
        return MakeWorldManagerLinkshellKickAction(call);
    }
    if (call.name == kRequestWorldLinkshellRankChangeFunction)
    {
        return MakeWorldManagerLinkshellRankChangeAction(call);
    }
    if (call.name == kRequestWorldPartyInviteFunction)
    {
        return MakePartyRequestAction(call, MapLuaPartyRequest::InviteByName, MapLuaPartyRequest::InviteByActorId);
    }
    if (call.name == kRequestWorldPartyJoinFunction)
    {
        auto action = MakePartyRequestAction(call, MapLuaPartyRequest::JoinRecruitmentByName, MapLuaPartyRequest::None);
        return action.has_value() && action->partyRequest == MapLuaPartyRequest::JoinRecruitmentByName ? action : std::nullopt;
    }
    if (call.name == kRequestWorldPartyPromoteFunction)
    {
        return MakePartyRequestAction(call, MapLuaPartyRequest::PromoteByName, MapLuaPartyRequest::PromoteByActorId);
    }
    if (call.name == kRequestWorldPartyKickFunction)
    {
        return MakePartyRequestAction(call, MapLuaPartyRequest::OustByName, MapLuaPartyRequest::OustByActorId);
    }
    if (call.name == kRequestWorldPartyLeaveFunction)
    {
        return makePartyLeaveAction(call, MapLuaPartyRequest::Leave);
    }
    if (call.name == kRequestWorldPartyDisbandFunction)
    {
        return makePartyLeaveAction(call, MapLuaPartyRequest::Disband);
    }
    if (call.name == kRequestWorldGroupInviteResultFunction)
    {
        return makeGroupInviteResultAction(call);
    }
    if (call.name == kRequestWorldTradeOfferFunction)
    {
        return MakeTradeOfferAction(call);
    }
    if (call.name == kRequestWorldTradeCancelFunction)
    {
        return MakeTradeCancelAction(call);
    }
    if (call.name == kRequestWorldTradeAcceptFunction)
    {
        return MakeTradeAcceptRequestAction(call);
    }

    return std::nullopt;
}

[[nodiscard]] lua::LuaCallbackTableFunction MakeWorldMasterFunction()
{
    return lua::LuaCallbackTableFunction::Table(
        std::string(kGetWorldMasterFunction),
        { lua::LuaCallbackTableField::Number(
            "actorId",
            static_cast<double>(kWorldMasterActorId)) },
        {});
}

[[nodiscard]] lua::LuaCallbackTableFunction MakeLuaInstanceFunction()
{
    return lua::LuaCallbackTableFunction::Table(
        std::string(kGetLuaInstanceFunction),
        { lua::LuaCallbackTableFunction::RecordGlobalCall(
            std::string(kOnSignalFunction)) });
}

} // namespace bahamut::map
