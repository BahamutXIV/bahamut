#include "lua_actor_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "lua_binding_arguments.h"
#include "lua_binding_names.h"
#include "lua_host_runtime.h"
#include "map_session_container.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "quest_journal.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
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

[[nodiscard]] LuaHandleValue positionValue(
    const CharacterPosition& position,
    std::uint32_t            zoneId)
{
    return LuaHandleValue::Table({}, {
                                         { 0, position.x },
                                         { 1, position.y },
                                         { 2, position.z },
                                         { 3, position.rotation },
                                         { 4, static_cast<double>(zoneId) },
                                     });
}

[[nodiscard]] std::optional<std::uint32_t> findMappedNpcZoneId(
    std::span<const MapLuaZoneEntry> zones,
    std::uint32_t                    actorId)
{
    const std::optional<std::uint32_t> zoneId = ZoneIdFromNpcActorId(actorId);
    if (!zoneId.has_value())
    {
        return std::nullopt;
    }

    const auto zone = std::find_if(zones.begin(), zones.end(), [zoneId](const MapLuaZoneEntry& entry)
                                   {
                                       return entry.zoneId == *zoneId && !entry.zoneName.empty();
                                   });
    return zone == zones.end() ? std::nullopt : zoneId;
}

[[nodiscard]] LuaHandleValue makeEffectsReadHandle()
{
    return LuaHandleValue::Table({ { "getEffects", LuaHandleValue::Method(AppendMethodPath("statusEffects", "getEffects")) } });
}

// Recorded names of another player's quest writes; the quest handle's own
// setQuestFlag and setCounter calls keep their names and meaning.
inline constexpr std::string_view kSetPlayerQuestFlagCall    = "setPlayerQuestFlag";
inline constexpr std::string_view kSetPlayerQuestCounterCall = "setPlayerQuestCounter";

// The methods a player's key answers for another player's world snapshot;
// every projection that a player's key can reach installs them.
template <typename AddMethod>
void addWorldPlayerMethods(const AddMethod& method)
{
    for (std::string_view name : { "getLocalVars", "setCharVar", "setLocalVar", "getQuestState", "setQuestFlag", "setQuestCounter", "getContentState", "getPartyRoster", "isTrust" })
    {
        method(name);
    }
}

} // namespace

void ResolveEntityScope::AddMappedNpcZoneMethod() const
{
    if (findMappedNpcZoneId(impl_->context.zones, requestedActorId).has_value())
    {
        method("getZoneId");
    }
}

ArmResult ResolveEntityScope::ResolveCurrentTargetActor() const
{
    if (impl_->context.currentTarget.has_value() &&
        impl_->context.currentTarget->actorId == key.actorId)
    {
        const MapLuaCurrentTargetEntry& actor = *impl_->context.currentTarget;
        fields.emplace("actorId", static_cast<double>(actor.actorId));
        fields.emplace("actorName", actor.actorName);
        fields.emplace("className", actor.className);
        if (actor.className == "Monster")
        {
            method("setMobMod");
        }
        if (actor.className == "Player")
        {
            method("isReadyForPositionChange");
            addWorldPlayerMethods(method);
        }
        fields.emplace("actorClassId", static_cast<double>(actor.actorClassId));
        fields.emplace("positionX", actor.position.x);
        fields.emplace("positionY", actor.position.y);
        fields.emplace("positionZ", actor.position.z);
        fields.emplace("rotation", actor.position.rotation);
        fields.emplace("hp", static_cast<double>(actor.hp));
        fields.emplace("hpMax", static_cast<double>(actor.hpMax));
        fields.emplace("mp", static_cast<double>(actor.mp));
        fields.emplace("mpMax", static_cast<double>(actor.mpMax));
        fields.emplace("tp", static_cast<double>(actor.tp));
        fields.emplace("enmityContainer", LuaHandleValue::Table({
                                              { "addBaseEnmity", LuaHandleValue::Method(AppendMethodPath("enmityContainer", "addBaseEnmity")) },
                                              { "updateEnmity", LuaHandleValue::Method(AppendMethodPath("enmityContainer", "updateEnmity")) },
                                              { "hasEnmityForTarget", LuaHandleValue::Method(AppendMethodPath("enmityContainer", "hasEnmityForTarget")) },
                                          }));
        fields.emplace("statusEffects", MakeStatusEffectsHandle());
        for (std::string_view name : { "getID", "getName", "getActorClassId", "getPos", "moveTo", "getHP", "getMaxHP", "isAlive", "isDead", "getCharVar", "getLocalVar", "setHP", "setMP", "setTP", "addStatusEffect", "removeStatusEffect", "setMod", "graphicChange", "sendAppearance", "raise", "offerRaise", "setQuestGraphic" })
        {
            method(name);
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult ResolveEntityScope::ResolveStaticActor() const
{
    const MapLuaStaticActorEntry* actor = FindStaticActorEntry(impl_->context.worldActors, key.actorId);
    if (actor == nullptr)
    {
        actor = FindStaticActorEntry(impl_->context.staticActors, key.actorId);
    }
    if (actor != nullptr)
    {
        fields.emplace("actorId", static_cast<double>(actor->actorId));
        fields.emplace("actorName", actor->actorName);
        fields.emplace("actorClassId", static_cast<double>(actor->actorClassId));
        if (actor->isOpenWorldCoffer)
        {
            fields.emplace("openWorldCofferKeyItemId", static_cast<double>(actor->openWorldCofferKeyItemId));
        }
        method("getID");
        method("getName");
        method("getActorClassId");
        if (actor->hasPosition)
        {
            fields.emplace("positionX", actor->position.x);
            fields.emplace("positionY", actor->position.y);
            fields.emplace("positionZ", actor->position.z);
            fields.emplace("rotation", actor->position.rotation);
            method("getPos");
            method("moveTo");
        }
        std::string_view classPath = actor->classPath;
        if (classPath.starts_with('/'))
        {
            classPath.remove_prefix(1U);
        }
        if (classPath.starts_with("chara/npc/monster/"))
        {
            method("setMobMod");
        }
        method("setQuestGraphic");
        method("playBgAnimation");
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult CallEntityScope::CallNpcActorArms() const
{
    if (!isPlayer && name == "getZoneId")
    {
        const std::optional<std::uint32_t> zoneId = findMappedNpcZoneId(
            impl_->context.zones, static_cast<std::uint32_t>(key.actorId));
        return zoneId.has_value() ? LuaHandleValue(static_cast<double>(*zoneId)) : LuaHandleValue();
    }

    if (!isPlayer && name == "setMobMod")
    {
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }

    return {};
}

ArmResult CallEntityScope::CallEnmityArms() const
{
    const std::string enmityMethodPath =
        AppendMethodPath("enmityContainer", "addBaseEnmity");
    // Nested container calls arrive with the path relative to the container,
    // so both the bare and the contentRoster-prefixed spellings route here.
    const bool isEnmityCall =
        name == enmityMethodPath ||
        (name.rfind(contentRosterPrefix, 0) == 0 &&
         name.substr(contentRosterPrefix.size()) == enmityMethodPath);
    // A player's bare container call is a self-targeted action's enmity;
    // its contentRoster spelling keeps the roster route below.
    if (isEnmityCall && (!isPlayer || name == enmityMethodPath))
    {
        // Mob enmity carries explicit actor ids from the script, but the
        // drain prepends the intent owner (OrderedRecordedCalls), so the
        // script's redundant holder id must be stripped here. A colon call
        // on the container proxy can also prepend the container itself as a
        // reference; drop that self marker too. Genuine target references
        // (other actors) are preserved.
        std::span<const LuaHandleValue> enmityArguments = arguments;
        // The drain prepends no owner to a player's call, so its holder id stays.
        if (!isPlayer && enmityArguments.size() >= 3)
        {
            if (const lua::LuaHandleReference* self =
                    std::get_if<lua::LuaHandleReference>(&enmityArguments.front().value);
                self != nullptr && self->key.kind == lua::LuaHandleKind::Entity &&
                self->key.entity.actorId == key.actorId)
            {
                enmityArguments = enmityArguments.subspan(1);
            }
        }
        if (!isPlayer && enmityArguments.size() >= 3)
        {
            if (const double* holder = std::get_if<double>(&enmityArguments.front().value);
                holder != nullptr && static_cast<std::uint64_t>(*holder) == key.actorId)
            {
                enmityArguments = enmityArguments.subspan(1);
            }
        }
        impl_->Record(
            LuaHandleKey::Entity(key),
            "addBaseEnmity",
            std::vector<LuaHandleValue>(enmityArguments.begin(), enmityArguments.end()));
        return LuaHandleValue();
    }
    if (!isPlayer &&
        impl_->context.currentTarget.has_value() &&
        impl_->context.currentTarget->actorId == key.actorId &&
        (name == "setMP" || name == "setTP") && !arguments.empty())
    {
        // OrderedRecordedCalls prepends this non-player target's actor ID.
        // Keep only the Lua arguments here so setMP/setTP are not routed twice.
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }

    return {};
}

ArmResult CallEntityScope::CallActorQueryArms() const
{
    if (name == "getID")
    {
        return static_cast<double>(key.actorId);
    }
    if (key.actorId == kLuaInstanceHandleActorId && name == "onSignal")
    {
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }
    if (name == "getName")
    {
        const auto            root  = ResolveEntity(key);
        const LuaHandleTable* table = root.has_value() ? root->AsTable() : nullptr;
        if (table != nullptr)
        {
            const auto found = table->fields.find("actorName");
            if (found != table->fields.end())
            {
                return found->second;
            }
        }
        return std::string();
    }
    if (name == "getActorClassId")
    {
        const auto            root  = ResolveEntity(key);
        const LuaHandleTable* table = root.has_value() ? root->AsTable() : nullptr;
        if (table != nullptr)
        {
            const auto found = table->fields.find("actorClassId");
            if (found != table->fields.end())
            {
                return found->second;
            }
        }
        return 0.0;
    }
    if (name == "getPos")
    {
        if (isPlayer)
        {
            return positionValue(PlayerPosition(session, impl_->playerPosition).value(), impl_->context.zoneId);
        }
        const auto            root  = ResolveEntity(key);
        const LuaHandleTable* table = root.has_value() ? root->AsTable() : nullptr;
        if (table == nullptr)
        {
            return std::nullopt;
        }
        const auto number = [table](std::string_view field)
        {
            const auto found = table->fields.find(std::string(field));
            return found == table->fields.end() ? 0.0 : AsHandleNumber(found->second).value_or(0.0);
        };
        CharacterPosition position;
        position.x        = static_cast<float>(number("positionX"));
        position.y        = static_cast<float>(number("positionY"));
        position.z        = static_cast<float>(number("positionZ"));
        position.rotation = static_cast<float>(number("rotation"));
        return positionValue(position, impl_->context.zoneId);
    }
    const MapLuaStaticActorEntry* positionedActor =
        FindStaticActorEntry(impl_->context.worldActors, key.actorId);
    if (positionedActor == nullptr)
    {
        positionedActor = FindStaticActorEntry(impl_->context.staticActors, key.actorId);
    }
    if (positionedActor != nullptr && positionedActor->hasPosition)
    {
        if (name == "moveTo")
        {
            impl_->Record(LuaHandleKey::Entity(key), "moveTo", arguments);
            return LuaHandleValue();
        }
    }
    if (impl_->context.currentTarget.has_value() &&
        impl_->context.currentTarget->actorId == key.actorId &&
        name == "moveTo")
    {
        // Current-target actors already carry a live position projection. The
        // existing ContentActorMoveTo runtime action owns the packet and
        // script-actor override; OrderedRecordedCalls adds the target actor id.
        impl_->Record(LuaHandleKey::Entity(key), "moveTo", arguments);
        return LuaHandleValue();
    }
    if (name == "getHP" || name == "getMaxHP")
    {
        const auto            root  = ResolveEntity(key);
        const LuaHandleTable* table = root.has_value() ? root->AsTable() : nullptr;
        const std::string     field = name == "getHP" ? "hp" : "hpMax";
        return table != nullptr && table->fields.count(field) != 0
                   ? std::optional<LuaHandleValue>(table->fields.at(field))
                   : std::optional<LuaHandleValue>(0.0);
    }
    // Another player's level and class, read from the projection: party gates
    // check every member, not just the speaker.
    if (!isPlayer && (name == "getLevel" || name == "isDiscipleOfWar" || name == "isDiscipleOfMagic"))
    {
        const auto            root  = ResolveEntity(key);
        const LuaHandleTable* table = root.has_value() ? root->AsTable() : nullptr;
        const auto            field = [table](const char* fieldName)
        {
            if (table == nullptr || table->fields.count(fieldName) == 0)
            {
                return 0.0;
            }
            const double* value = std::get_if<double>(&table->fields.at(fieldName).value);
            return value != nullptr ? *value : 0.0;
        };
        if (name == "getLevel")
        {
            return field("mainSkillLevel");
        }
        const auto classId = static_cast<std::uint8_t>(field("mainSkill"));
        if (name == "isDiscipleOfWar")
        {
            return classId == 2 || classId == 3 || classId == 4 || classId == 7 || classId == 8;
        }
        return classId == 22 || classId == 23;
    }
    if (name == "isAlive" || name == "isDead")
    {
        // A player on this process, the dispatching one or another, reads its own
        // session; any other key is a content actor.
        const MapSession* lifeSession = isPlayer ? &session
                                        : key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr
                                            ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId))
                                            : nullptr;
        const bool        alive       = lifeSession != nullptr ? lifeSession->playerState != PlayerLifeState::KO
                                                               : !FindContentAreaActor(impl_->contentAreas, key.actorId) ||
                                                                     !FindContentAreaActor(impl_->contentAreas, key.actorId)->isDefeated;
        return name == "isAlive" ? alive : !alive;
    }
    if (name == "isEngaged")
    {
        if (isPlayer)
        {
            return session.isAutoAttackEnabled && session.attackTarget != 0 &&
                   session.attackTarget != protocol::map::kSetTargetNoAttackTarget;
        }
        const MapContentActorState* actor = FindContentAreaActor(impl_->contentAreas, key.actorId);
        return actor != nullptr && actor->combatEngaged;
    }
    if (name == std::string("enmityContainer") + kMethodPathSeparator + "addBaseEnmity")
    {
        impl_->Record(LuaHandleKey::Entity(key), "addBaseEnmity", arguments);
        return LuaHandleValue();
    }
    if (name == std::string("enmityContainer") + kMethodPathSeparator + "updateEnmity")
    {
        // A negative delta is a signed cut with its own runtime action. The
        // script form is (caster, delta); the drain prepends the holder, so
        // only those two are recorded. A colon call can prepend the
        // container itself; drop that self marker first.
        std::span<const LuaHandleValue> enmityArguments = arguments;
        if (enmityArguments.size() >= 2)
        {
            if (const lua::LuaHandleReference* self =
                    std::get_if<lua::LuaHandleReference>(&enmityArguments.front().value);
                self != nullptr && self->key.kind == lua::LuaHandleKind::Entity &&
                self->key.entity.actorId == key.actorId)
            {
                enmityArguments = enmityArguments.subspan(1);
            }
        }
        const std::uint32_t                holderId = static_cast<std::uint32_t>(key.actorId);
        const std::optional<std::uint32_t> casterId =
            enmityArguments.empty() ? std::nullopt : HandleEntityActorId(enmityArguments.front());
        const std::optional<std::int32_t> deltaArg =
            enmityArguments.size() < 2 ? std::optional<std::int32_t>(0)
                                       : HandleSignedOr<std::int32_t>(enmityArguments[1], 0);
        if (!deltaArg.has_value())
        {
            return std::nullopt;
        }
        const std::int32_t delta = *deltaArg;
        if (holderId != 0U && casterId.has_value() && *casterId != 0U && delta < 0)
        {
            const std::array<LuaHandleValue, 2> cut = {
                static_cast<double>(*casterId),
                static_cast<double>(delta),
            };
            impl_->Record(
                LuaHandleKey::Entity(key),
                "enmityCut",
                std::span<const LuaHandleValue>(cut.data(), cut.size()));
            return LuaHandleValue();
        }
        if (holderId == 0 || !casterId.has_value() || delta <= 0)
        {
            return LuaHandleValue();
        }
        const std::array<LuaHandleValue, 2> routed = {
            static_cast<double>(*casterId),
            static_cast<double>(delta),
        };
        impl_->Record(
            LuaHandleKey::Entity(key),
            "addBaseEnmity",
            std::span<const LuaHandleValue>(routed.data(), routed.size()));
        return LuaHandleValue();
    }
    if (name == std::string("enmityContainer") + kMethodPathSeparator + "hasEnmityForTarget")
    {
        // Mob enmity lives outside the resolver snapshot; assume none until
        // the dispatcher projects enmity into the target entry.
        return LuaHandleValue(false);
    }

    return {};
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayBgAnimationAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId   = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::string>   animation = ReadStringArgument(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !animation.has_value() || animation->empty())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                     = MapLuaRuntimeActionKind::ActorPlayBgAnimation;
    action.actorId                  = *actorId;
    action.message                  = *animation;
    action.bgAnimationOffsetSeconds = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    action.bgAnimationPlainFirst    = ReadBooleanArgument(call.arguments, 3).value_or(false);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeActorChangeStateAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> actorState =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!actorId.has_value() || !actorState.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind       = MapLuaRuntimeActionKind::ActorChangeState;
    action.actorId    = *actorId;
    action.actorState = *actorState;
    return action;
}

ArmResult ResolveEntityScope::ResolveWorldPlayer() const
{
    const auto worldPlayer = std::find_if(
        impl_->context.playersInWorld.begin(), impl_->context.playersInWorld.end(), [key = key](const lua::LuaCallbackActorLookupEntry& actor)
        {
            return actor.actorId == key.actorId;
        });
    if (worldPlayer != impl_->context.playersInWorld.end())
    {
        fields.emplace("actorId", static_cast<double>(worldPlayer->actorId));
        fields.emplace("actorName", worldPlayer->name);
        fields.emplace("actorClassId", static_cast<double>(worldPlayer->actorClassId));
        fields.emplace("className", worldPlayer->className);
        const auto* target = impl_->context.sessions != nullptr ? impl_->context.sessions->FindSessionByCharacterId(worldPlayer->actorId) : nullptr;
        // Movement and combat do not rebuild the snapshot, so a live session answers first.
        const CharacterCore* live = target != nullptr && target->character ? &*target->character : nullptr;
        fields.emplace("positionX", live != nullptr ? live->position.x : worldPlayer->positionX);
        fields.emplace("positionY", live != nullptr ? live->position.y : worldPlayer->positionY);
        fields.emplace("positionZ", live != nullptr ? live->position.z : worldPlayer->positionZ);
        fields.emplace("rotation", live != nullptr ? live->position.rotation : worldPlayer->rotation);
        fields.emplace("hp", static_cast<double>(live != nullptr ? live->parameters.hp : worldPlayer->hp));
        fields.emplace("hpMax", static_cast<double>(live != nullptr ? live->parameters.hpMax : worldPlayer->hpMax));
        fields.emplace("mp", static_cast<double>(live != nullptr ? live->parameters.mp : worldPlayer->mp));
        fields.emplace("mpMax", static_cast<double>(live != nullptr ? live->parameters.mpMax : worldPlayer->mpMax));
        fields.emplace("tp", static_cast<double>(live != nullptr ? live->parameters.tp : worldPlayer->tp));
        if (live != nullptr)
        {
            impl_->ProjectGrandCompany(fields, *live);
            fields.emplace("skirmishTimer", static_cast<double>(live->timers.GetValue(CharacterTimerSlot::Skirmish)));
            fields.emplace("mainSkill", static_cast<double>(live->parameters.mainSkill));
            fields.emplace("mainSkillLevel", static_cast<double>(live->parameters.mainSkillLevel));
        }
        fields.emplace("statusEffects", makeEffectsReadHandle());
        addWorldPlayerMethods(method);
        for (std::string_view name : { "getID", "getName", "getActorClassId", "getPos", "isReadyForPositionChange", "getHP", "getMaxHP", "isAlive", "isDead", "getLevel", "isDiscipleOfWar", "isDiscipleOfMagic", "getCharVar", "getLocalVar", "hasCompletedQuest", "getContentTimer", "setGrandCompany", "inductGrandCompanyRecruit", "setHP", "setMP", "setTP", "addStatusEffect", "removeStatusEffect", "setMod", "graphicChange", "sendAppearance", "raise", "offerRaise", "resetRecasts" })
        {
            method(name);
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult CallEntityScope::CallWorldPlayerVarArm() const
{
    const auto worldPlayer = std::find_if(
        impl_->context.playersInWorld.begin(), impl_->context.playersInWorld.end(), [key = key](const lua::LuaCallbackActorLookupEntry& entry)
        {
            return entry.actorId == key.actorId;
        });
    if (worldPlayer != impl_->context.playersInWorld.end() &&
        (name == "getCharVar" || name == "getLocalVar"))
    {
        if (arguments.empty())
        {
            return 0.0;
        }
        const std::optional<std::string> variableArg = HandleStringOr(arguments.front(), std::string());
        if (!variableArg.has_value())
        {
            return std::nullopt;
        }
        const std::string variable  = *variableArg;
        const auto&       variables = name == "getCharVar"
                                          ? worldPlayer->characterVars
                                          : worldPlayer->localVars;
        const auto        found     = std::find_if(
            variables.begin(), variables.end(), [&variable](const auto& entry)
            {
                return entry.first == variable;
            });
        return found == variables.end() ? 0.0 : found->second;
    }

    return {};
}

ArmResult CallEntityScope::CallWorldPlayerArms() const
{
    const auto worldPlayer = std::find_if(
        impl_->context.playersInWorld.begin(), impl_->context.playersInWorld.end(), [key = key](const lua::LuaCallbackActorLookupEntry& entry)
        {
            return entry.actorId == key.actorId;
        });
    if (!isPlayer && name == "getLocalVars")
    {
        if (worldPlayer == impl_->context.playersInWorld.end())
        {
            return std::nullopt;
        }
        return MakeLocalVarsArray(std::map<std::string, double>(worldPlayer->localVars.begin(), worldPlayer->localVars.end()));
    }
    if (!isPlayer && worldPlayer != impl_->context.playersInWorld.end())
    {
        const MapSession*                  target  = key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr
                                                         ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId))
                                                         : nullptr;
        const std::optional<std::uint32_t> questId = (name == "getQuestState" || name == "setQuestFlag" || name == "setQuestCounter") && !arguments.empty()
                                                         ? AsHandleUnsigned<std::uint32_t>(arguments[0])
                                                         : std::nullopt;
        if (name == "getQuestState")
        {
            const CharacterScenarioQuest* quest = target != nullptr && questId.has_value() && *questId <= kQuestIdMask
                                                      ? FindSessionScenarioQuest(*target, key.actorId, *questId)
                                                      : nullptr;
            if (quest == nullptr)
            {
                return LuaHandleValue();
            }
            // Counters live on named CharVars, as CallQuestMethod reads them.
            std::vector<LuaHandleValue> counters;
            for (std::uint8_t index = 0; index < quest->counters.size(); ++index)
            {
                const std::string variable = BuildQuestCounterVarName(quest->questId, index);
                const auto&       vars     = target->character->vars;
                const auto        found    = std::find_if(vars.begin(), vars.end(), [&](const CharacterVar& value)
                                                          {
                                                    return value.name == variable && !IsCharacterVarExpired(value);
                                                          });
                counters.emplace_back(found == vars.end() ? 0.0 : static_cast<double>(found->value));
            }
            return MakeHandleTable({ { "phase", static_cast<double>(quest->currentPhase) },
                                     { "flags", static_cast<double>(quest->questFlags) },
                                     { "counters", MakeArray(std::move(counters)) } });
        }
        if (name == "getContentState")
        {
            if (target == nullptr || !target->character)
            {
                return std::nullopt;
            }
            const CharacterCore&                  targetCharacter = *target->character;
            std::map<std::string, LuaHandleValue> state           = {
                { "contentGroupId", static_cast<double>(target->currentContentGroupId) },
                { "zoneId", static_cast<double>(targetCharacter.EffectiveZoneId()) },
            };
            if (targetCharacter.currentPrivateArea.has_value())
            {
                state.emplace("privateAreaName", *targetCharacter.currentPrivateArea);
                state.emplace("privateAreaType", static_cast<double>(targetCharacter.currentPrivateAreaType));
            }
            // The run the target stands in is its own, or its owner's.
            const MapSession* owner       = target->contentParticipation.has_value()
                                                ? impl_->context.sessions->GetSession(target->contentParticipation->ownerSessionId)
                                                : target;
            const auto        runningArea = [owner](auto matches) -> const MapContentAreaState*
            {
                if (owner == nullptr)
                {
                    return nullptr;
                }
                const auto found = std::find_if(owner->contentAreas.begin(), owner->contentAreas.end(), [&](const MapContentAreaState& area)
                                                {
                                                    return !area.isFinished && matches(area);
                                                });
                return found == owner->contentAreas.end() ? nullptr : &*found;
            };
            // An owned Guildleve director wins; otherwise the area's director.
            const auto                 guildleve       = std::find_if(target->directors.begin(), target->directors.end(), [](const MapDirectorState& director)
                                                                      {
                                                    return director.isOwned && director.guildleve.has_value();
                                                                      });
            const MapContentAreaState* area            = nullptr;
            std::uint32_t              directorActorId = 0;
            std::string                directorPath;
            if (guildleve != target->directors.end())
            {
                directorActorId = guildleve->actorId;
                directorPath    = guildleve->scriptPath;
                area            = runningArea([&](const MapContentAreaState& candidate)
                                              {
                                       return candidate.guildleveDirectorActorId == guildleve->actorId;
                                              });
            }
            else if (targetCharacter.currentContentInstanceId != 0)
            {
                area = runningArea([&](const MapContentAreaState& candidate)
                                   {
                                       return ContentInstanceIdOf(candidate) == targetCharacter.currentContentInstanceId;
                                   });
                if (area != nullptr)
                {
                    directorActorId = area->directorActorId;
                    directorPath    = area->directorPath;
                }
            }
            if (area != nullptr)
            {
                state.emplace("contentAreaId", static_cast<double>(area->contentAreaId));
                if (directorActorId != 0)
                {
                    state.emplace("directorRunId", static_cast<double>(area->runId));
                }
            }
            if (directorActorId != 0)
            {
                state.emplace("directorActorId", static_cast<double>(directorActorId));
                state.emplace("directorPath", directorPath);
            }
            return LuaHandleValue::Table(std::move(state));
        }
        if (name == "setCharVar" || name == "setLocalVar")
        {
            // Another player's variable write validates here; the drain applies it
            // to that player's session.
            const std::optional<std::string> variable = arguments.size() >= 2 ? AsHandleString(arguments[0]) : std::nullopt;
            const bool                       valid    = variable.has_value() && !variable->empty() &&
                                                        (name == "setCharVar" ? AsHandleSigned<std::int32_t>(arguments[1]).has_value() &&
                                                                                    (arguments.size() < 3 || HandleUnsignedOr<std::uint32_t>(arguments[2], 0U).has_value())
                                                                              : AsHandleUnsigned<std::uint32_t>(arguments[1]).has_value());
            if (!valid)
            {
                return std::nullopt;
            }
            // setCharVar keeps its optional expiry; setLocalVar has none.
            impl_->Record(LuaHandleKey::Entity(key), name, name == "setCharVar" ? arguments : arguments.first(2));
            return LuaHandleValue();
        }
        if (name == "setQuestFlag" || name == "setQuestCounter")
        {
            const bool                    isFlag = name == "setQuestFlag";
            const CharacterScenarioQuest* quest  = target != nullptr && questId.has_value() && *questId <= kQuestIdMask
                                                       ? FindSessionScenarioQuest(*target, key.actorId, *questId)
                                                       : nullptr;
            const auto                    index  = arguments.size() == 3 ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::nullopt;
            const bool                    value  = arguments.size() == 3 &&
                                                   (isFlag ? AsHandleBoolean(arguments[2]).has_value() : AsHandleUnsigned<std::uint32_t>(arguments[2]).has_value());
            if (quest == nullptr || !index.has_value() || !value || *index >= (isFlag ? 32U : quest->counters.size()))
            {
                return std::nullopt;
            }
            // The drain prepends this player's actor id; the quest is named by its packed id.
            std::vector<LuaHandleValue> routed(arguments.begin(), arguments.end());
            routed[0] = static_cast<double>(kCharacterScenarioQuestPrefix | *questId);
            impl_->Record(LuaHandleKey::Entity(key), isFlag ? kSetPlayerQuestFlagCall : kSetPlayerQuestCounterCall, routed);
            return LuaHandleValue();
        }
    }

    return {};
}

[[nodiscard]] std::vector<lua::LuaCallbackActorLookupEntry> MakeActorLookupEntries(
    const std::vector<MapLuaStaticActorEntry>& entries)
{
    std::vector<lua::LuaCallbackActorLookupEntry> lookupEntries;
    lookupEntries.reserve(entries.size());
    for (const MapLuaStaticActorEntry& entry : entries)
    {
        lua::LuaCallbackActorLookupEntry lookupEntry;
        lookupEntry.name           = entry.actorName;
        lookupEntry.actorId        = entry.actorId;
        lookupEntry.sourceIdentity = entry.sourceIdentity;
        lookupEntry.actorClassId   = entry.actorClassId;
        lookupEntry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kSetQuestGraphicFunction));
        lookupEntries.push_back(std::move(lookupEntry));
    }

    return lookupEntries;
}

[[nodiscard]] lua::LuaCallbackTableFunction MakeStaticActorFunction(
    std::vector<lua::LuaCallbackActorLookupEntry> lookupEntries)
{
    return lua::LuaCallbackTableFunction::ActorLookupByName(
        std::string(kGetStaticActorFunction),
        std::move(lookupEntries));
}

[[nodiscard]] lua::LuaCallbackTableFunction MakeStaticActorByIdFunction(
    std::vector<lua::LuaCallbackActorLookupEntry> lookupEntries)
{
    return lua::LuaCallbackTableFunction::ActorLookupById(
        std::string(kGetStaticActorByIdFunction),
        std::move(lookupEntries));
}

} // namespace bahamut::map
