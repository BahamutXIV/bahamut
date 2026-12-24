#include "lua_handle_resolver.h"
#include "lua_handle_resolver_internal.h"

#include "actor/character_state.h"
#include "actor/player_registry.h"
#include "actor/quest_state.h"
#include "actor/status_effect_container.h"
#include "actor/system_actor_spawn.h"
#include "battle/combat_status.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "log/log.h"
#include "lua_host_runtime.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "quest_journal.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <fmt/format.h>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] std::uint64_t SessionRegistrationIdentity(const MapSession& session) noexcept
{
    if (session.guildleveContinuationDispatch)
    {
        return session.guildleveContinuationGeneration;
    }
    return session.registrationGeneration != 0 ? session.registrationGeneration
                                               : session.sessionId;
}

[[nodiscard]] LuaHandleValue MakeHandleTable(std::initializer_list<std::pair<const std::string, LuaHandleValue>> fields)
{
    return LuaHandleValue::Table(std::map<std::string, LuaHandleValue>(fields));
}

[[nodiscard]] const LuaHandleTable* AsHandleTable(const LuaHandleValue& value)
{
    return value.AsTable();
}

[[nodiscard]] std::optional<double> AsHandleNumber(const LuaHandleValue& value)
{
    const double* number = std::get_if<double>(&value.value);
    return number == nullptr ? std::nullopt : std::optional<double>(*number);
}

[[nodiscard]] std::optional<std::string> AsHandleString(const LuaHandleValue& value)
{
    const std::string* string = std::get_if<std::string>(&value.value);
    return string == nullptr ? std::nullopt : std::optional<std::string>(*string);
}

[[nodiscard]] std::optional<bool> AsHandleBoolean(const LuaHandleValue& value)
{
    const bool* boolean = std::get_if<bool>(&value.value);
    return boolean == nullptr ? std::nullopt : std::optional<bool>(*boolean);
}

[[nodiscard]] const LuaHandleValue* FindHandleValueField(
    const LuaHandleValue& tableValue,
    std::string_view      name)
{
    const LuaHandleTable* table = AsHandleTable(tableValue);
    if (table == nullptr)
    {
        return nullptr;
    }
    const auto found = table->fields.find(std::string(name));
    return found == table->fields.end() ? nullptr : &found->second;
}

[[nodiscard]] std::optional<std::uint32_t> HandleEntityActorId(
    const LuaHandleValue& value)
{
    if (const lua::LuaHandleReference* reference =
            std::get_if<lua::LuaHandleReference>(&value.value))
    {
        return reference->key.kind == lua::LuaHandleKind::Entity
                   ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(
                         reference->key.entity.actorId))
                   : std::nullopt;
    }
    return AsHandleUnsigned<std::uint32_t>(value);
}

[[nodiscard]] const CharacterScenarioQuest* FindSessionScenarioQuest(
    const MapSession& session,
    std::uint64_t     characterId,
    std::uint64_t     questId)
{
    if (!session.character.has_value() || session.character->id != characterId)
    {
        return nullptr;
    }
    const auto found = std::find_if(
        session.character->scenarioQuests.begin(),
        session.character->scenarioQuests.end(),
        [questId](const CharacterScenarioQuest& quest)
        {
            return quest.questId == questId;
        });
    return found == session.character->scenarioQuests.end() ? nullptr : &*found;
}

[[nodiscard]] const MapLuaStaticActorEntry* FindStaticActorEntry(
    std::span<const MapLuaStaticActorEntry> entries,
    std::uint64_t                           actorId)
{
    const auto found = std::find_if(
        entries.begin(), entries.end(), [actorId](const MapLuaStaticActorEntry& actor)
        {
            return actor.actorId == actorId;
        });
    return found == entries.end() ? nullptr : &*found;
}

[[nodiscard]] const MapDirectorState* FindSessionDirector(
    const MapSession& session,
    std::uint64_t     actorId)
{
    const auto found = std::find_if(
        session.directors.begin(), session.directors.end(), [actorId](const MapDirectorState& director)
        {
            return director.actorId == actorId;
        });
    return found == session.directors.end() ? nullptr : &*found;
}

[[nodiscard]] std::string AppendMethodPath(
    std::string_view path,
    std::string_view name)
{
    std::string result(path);
    if (!result.empty())
    {
        result.push_back(kMethodPathSeparator);
    }
    result.append(name);
    return result;
}

// Content spawns run from onCreate, after the map runtime registered the area
// and its slot. An unregistered area has no instance yet and stays on slot 0.
[[nodiscard]] std::uint32_t ContentInstanceSlotFor(
    const ContentAreaView& contentAreas,
    std::uint32_t          contentAreaId)
{
    for (const MapContentAreaState& contentArea : contentAreas)
    {
        if (contentArea.contentAreaId == contentAreaId)
        {
            return contentArea.instanceSlot;
        }
    }
    return 0;
}

[[nodiscard]] const MapContentActorState* FindContentAreaActor(
    const ContentAreaView& contentAreas,
    std::uint64_t          actorId)
{
    for (const MapContentAreaState& area : contentAreas)
    {
        for (const MapContentActorState& actor : area.spawnedActors)
        {
            if (actor.actorId == actorId && !area.isFinished)
            {
                return &actor;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] bool IsContentRosterPlayerAttacking(const MapSession& session, const ContentAreaView& contentAreas)
{
    if (!session.character.has_value() || !session.isAutoAttackEnabled ||
        session.attackTarget == 0 ||
        session.attackTarget == protocol::map::kSetTargetNoAttackTarget ||
        session.attackTarget == session.character->id)
    {
        return false;
    }
    for (const MapContentAreaState& area : contentAreas)
    {
        for (const MapContentActorState& actor : area.spawnedActors)
        {
            if (actor.actorId == session.attackTarget)
            {
                return !(actor.isBattleNpc && !actor.isHostile);
            }
        }
    }
    return true;
}

[[nodiscard]] std::optional<CharacterPosition> PlayerPosition(
    const MapSession&                       session,
    const std::optional<CharacterPosition>& pending)
{
    if (pending.has_value())
    {
        return pending;
    }
    return session.character.has_value()
               ? std::optional<CharacterPosition>(session.character->position)
               : std::nullopt;
}

[[nodiscard]] LuaHandleValue MakeStatusEffectsHandle()
{
    std::map<std::string, LuaHandleValue> fields;
    for (std::string_view name : {
             "hasStatusEffect",
             "hasStatusEffectByFlag",
             "getStatusEffect",
             "getRandomEffectByFlag",
             "addStatusEffect",
             "removeStatusEffect",
             "replaceEffect",
             "getEffects" })
    {
        fields.emplace(
            std::string(name),
            LuaHandleValue::Method(AppendMethodPath("statusEffects", name)));
    }
    return LuaHandleValue::Table(std::move(fields));
}

[[nodiscard]] std::uint32_t NormalizeStatusEffectId(std::uint64_t statusEffectId)
{
    return statusEffectId >= kCharacterStatusEffectIdBase
               ? static_cast<std::uint32_t>(statusEffectId - kCharacterStatusEffectIdBase)
               : static_cast<std::uint32_t>(statusEffectId);
}

[[nodiscard]] bool IsCharacterVarExpired(const CharacterVar& var)
{
    return var.expiry != 0 && static_cast<std::time_t>(var.expiry) <= std::time(nullptr);
}

[[nodiscard]] const LuaHandleValue* FindHandleTableField(
    const LuaHandleTable& table,
    std::string_view      name)
{
    const auto found = table.fields.find(std::string(name));
    return found == table.fields.end() ? nullptr : &found->second;
}

[[nodiscard]] bool HasNamePrefix(
    std::string_view value,
    std::string_view prefix)
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

// A Lua array from its elements, numbered from 1.
[[nodiscard]] LuaHandleValue MakeArray(std::vector<LuaHandleValue> elements)
{
    std::map<std::int64_t, LuaHandleValue> indexed;
    std::int64_t                           position = 1;
    for (LuaHandleValue& element : elements)
    {
        indexed.emplace(position++, std::move(element));
    }
    return LuaHandleValue::Table({}, std::move(indexed));
}

[[nodiscard]] std::uint32_t PackedStatusEffectId(std::uint64_t statusEffectId)
{
    return kCharacterStatusEffectIdBase + NormalizeStatusEffectId(statusEffectId);
}

[[nodiscard]] std::string PublicMethodName(std::string_view methodPath)
{
    const std::size_t separator = methodPath.rfind(kMethodPathSeparator);
    return std::string(separator == std::string_view::npos
                           ? methodPath
                           : methodPath.substr(separator + 1));
}

// One { name, value } row per local variable, in name order.
[[nodiscard]] LuaHandleValue MakeLocalVarsArray(const std::map<std::string, double>& variables)
{
    std::vector<LuaHandleValue> rows;
    rows.reserve(variables.size());
    for (const auto& [name, value] : variables)
    {
        rows.push_back(LuaHandleValue::Table({ { "name", name }, { "value", value } }));
    }
    return MakeArray(std::move(rows));
}

[[nodiscard]] std::optional<std::uint64_t> ExactServerItemId(const LuaHandleValue& value)
{
    if (const std::string* text = std::get_if<std::string>(&value.value))
    {
        if (text->empty() || text->front() == '0')
        {
            return std::nullopt;
        }
        std::uint64_t parsed = 0;
        const auto    result = std::from_chars(text->data(), text->data() + text->size(), parsed);
        if (result.ec != std::errc{} || result.ptr != text->data() + text->size() || parsed == 0)
        {
            return std::nullopt;
        }
        return parsed;
    }
    const std::optional<double> number              = AsHandleNumber(value);
    constexpr double            kMaxExactLuaInteger = 9007199254740991.0;
    if (!number.has_value() || !std::isfinite(*number) || std::floor(*number) != *number ||
        *number < 1 || *number > kMaxExactLuaInteger)
    {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(*number);
}

namespace
{

struct DescriptorConversion
{
    std::map<std::string, lua::LuaCallbackTableFunction> methods;
};

[[nodiscard]] LuaHandleValue convertDescriptorTable(
    const std::vector<lua::LuaCallbackTableField>&    fields,
    const std::vector<lua::LuaCallbackTableFunction>& functions,
    std::string_view                                  path,
    DescriptorConversion&                             conversion);

[[nodiscard]] LuaHandleValue convertDescriptorField(
    const lua::LuaCallbackTableField& field,
    std::string_view                  path,
    DescriptorConversion&             conversion)
{
    switch (field.type)
    {
        case lua::LuaCallbackArgumentType::Nil:
            return LuaHandleValue();
        case lua::LuaCallbackArgumentType::Boolean:
            return field.boolValue;
        case lua::LuaCallbackArgumentType::Number:
        case lua::LuaCallbackArgumentType::ActorId:
            return field.numberValue;
        case lua::LuaCallbackArgumentType::String:
            return field.stringValue;
        case lua::LuaCallbackArgumentType::Table:
            return convertDescriptorTable(
                field.tableFields,
                field.tableFunctions,
                AppendMethodPath(path,
                                 field.key == lua::LuaCallbackTableFieldKey::Name
                                     ? field.name
                                     : std::to_string(field.integerKey)),
                conversion);
        case lua::LuaCallbackArgumentType::ItemRef:
        case lua::LuaCallbackArgumentType::Handle:
            return LuaHandleValue();
    }
    return LuaHandleValue();
}

[[nodiscard]] LuaHandleValue convertDescriptorTable(
    const std::vector<lua::LuaCallbackTableField>&    fields,
    const std::vector<lua::LuaCallbackTableFunction>& functions,
    std::string_view                                  path,
    DescriptorConversion&                             conversion)
{
    std::map<std::string, LuaHandleValue>  named;
    std::map<std::int64_t, LuaHandleValue> indexed;
    for (const lua::LuaCallbackTableField& field : fields)
    {
        LuaHandleValue value = convertDescriptorField(field, path, conversion);
        if (field.key == lua::LuaCallbackTableFieldKey::Integer)
        {
            indexed.emplace(field.integerKey, std::move(value));
        }
        else
        {
            named.emplace(field.name, std::move(value));
        }
    }
    for (const lua::LuaCallbackTableFunction& function : functions)
    {
        const std::string methodPath   = AppendMethodPath(path, function.name);
        conversion.methods[methodPath] = function;
        named[function.name]           = LuaHandleValue::Method(methodPath);
    }
    return LuaHandleValue::Table(std::move(named), std::move(indexed));
}

[[nodiscard]] LuaHandleValue convertPlayerDescriptor(
    const lua::LuaCallbackArgument& descriptor,
    DescriptorConversion&           conversion)
{
    return convertDescriptorTable(
        descriptor.tableFields, descriptor.tableFunctions, {}, conversion);
}

[[nodiscard]] lua::LuaCallbackArgument toCallbackArgument(const LuaHandleValue& value)
{
    if (const bool* boolean = std::get_if<bool>(&value.value))
    {
        return lua::LuaCallbackArgument::Boolean(*boolean);
    }
    if (const double* number = std::get_if<double>(&value.value))
    {
        return lua::LuaCallbackArgument::Number(*number);
    }
    if (const std::string* string = std::get_if<std::string>(&value.value))
    {
        return lua::LuaCallbackArgument::String(*string);
    }
    if (const lua::LuaHandleReference* reference =
            std::get_if<lua::LuaHandleReference>(&value.value))
    {
        switch (reference->key.kind)
        {
            case lua::LuaHandleKind::Entity:
                return lua::LuaCallbackArgument::ActorId(
                    static_cast<std::uint32_t>(reference->key.entity.actorId));
            case lua::LuaHandleKind::Quest:
                return lua::LuaCallbackArgument::ActorId(
                    kCharacterScenarioQuestPrefix |
                    static_cast<std::uint32_t>(reference->key.quest.questId & kQuestIdMask));
            case lua::LuaHandleKind::Zone:
                return lua::LuaCallbackArgument::Number(
                    static_cast<double>(reference->key.zone.zoneId));
            case lua::LuaHandleKind::Status:
                return lua::LuaCallbackArgument::Number(
                    static_cast<double>(reference->key.status.statusEffectId));
        }
    }
    if (value.IsNil())
    {
        return lua::LuaCallbackArgument::Nil();
    }

    std::vector<lua::LuaCallbackTableField> fields;
    const LuaHandleTable*                   table = AsHandleTable(value);
    if (table != nullptr)
    {
        const auto numberField = [table](std::string_view name)
            -> std::optional<std::uint32_t>
        {
            const auto found = table->fields.find(std::string(name));
            return found == table->fields.end()
                       ? std::nullopt
                       : AsHandleUnsigned<std::uint32_t>(found->second);
        };
        const auto actorId     = numberField("actorId");
        const auto unknown     = numberField("unknown");
        const auto slot        = numberField("slot");
        const auto itemPackage = numberField("itemPackage");
        if (table->fields.size() == 4 && table->indexedFields.empty() &&
            actorId.has_value() && unknown.has_value() && slot.has_value() &&
            itemPackage.has_value() && *unknown <= 0xffU && *slot <= 0xffU &&
            *itemPackage <= 0xffU)
        {
            return lua::LuaCallbackArgument::ItemRef(
                *actorId, static_cast<std::uint8_t>(*unknown), static_cast<std::uint8_t>(*slot), static_cast<std::uint8_t>(*itemPackage));
        }
        fields.reserve(table->fields.size() + table->indexedFields.size());
        const auto appendField = [&fields](const LuaHandleValue&      nested,
                                           lua::LuaCallbackTableField field)
        {
            const lua::LuaCallbackArgument converted = toCallbackArgument(nested);
            field.type                               = converted.type;
            field.boolValue                          = converted.boolValue;
            field.numberValue                        = converted.numberValue;
            field.stringValue                        = converted.stringValue;
            field.handleKey                          = converted.handleKey;
            field.handlePath                         = converted.handlePath;
            field.tableFields                        = converted.tableFields;
            field.tableFunctions                     = converted.tableFunctions;
            fields.push_back(std::move(field));
        };
        for (const auto& [name, field] : table->fields)
        {
            lua::LuaCallbackTableField descriptor;
            descriptor.key  = lua::LuaCallbackTableFieldKey::Name;
            descriptor.name = name;
            appendField(field, std::move(descriptor));
        }
        for (const auto& [index, field] : table->indexedFields)
        {
            lua::LuaCallbackTableField descriptor;
            descriptor.key        = lua::LuaCallbackTableFieldKey::Integer;
            descriptor.integerKey = static_cast<std::int32_t>(index);
            appendField(field, std::move(descriptor));
        }
    }
    return lua::LuaCallbackArgument::Table(std::move(fields), {});
}

[[nodiscard]] bool hasStatusEffect(
    const MapSession& session,
    std::uint64_t     ownerActorId,
    std::uint64_t     statusEffectId);

[[nodiscard]] std::optional<LuaHandleValue> invokeDescriptorFunction(
    const lua::LuaCallbackTableFunction&                                                        function,
    LuaHandleKey                                                                                key,
    std::span<const LuaHandleValue>                                                             arguments,
    const MapLuaDispatchContext&                                                                context,
    const std::function<void(LuaHandleKey, std::string_view, std::span<const LuaHandleValue>)>& record)
{
    using Mode = lua::LuaCallbackTableFunctionMode;
    switch (function.mode)
    {
        case Mode::Constant:
            switch (function.returnType)
            {
                case lua::LuaCallbackArgumentType::Nil:
                    return LuaHandleValue();
                case lua::LuaCallbackArgumentType::Boolean:
                    return LuaHandleValue(function.boolValue);
                case lua::LuaCallbackArgumentType::Number:
                case lua::LuaCallbackArgumentType::ActorId:
                    return LuaHandleValue(function.numberValue);
                case lua::LuaCallbackArgumentType::String:
                    return LuaHandleValue(function.stringValue);
                case lua::LuaCallbackArgumentType::Table:
                {
                    DescriptorConversion conversion;
                    return convertDescriptorTable(
                        function.tableFields, function.tableFunctions, function.name, conversion);
                }
                default:
                    return LuaHandleValue();
            }
        case Mode::RecordCall:
        case Mode::RecordCallAndAddQuestLookup:
        case Mode::RecordGlobalCall:
        case Mode::RecordCallWithLeadingNumber:
        case Mode::RecordGlobalCallWithLeadingNumber:
        case Mode::RecordCallWithOwnerActorId:
        {
            std::vector<LuaHandleValue> recorded;
            if (function.mode == Mode::RecordCallWithLeadingNumber ||
                function.mode == Mode::RecordGlobalCallWithLeadingNumber ||
                function.mode == Mode::RecordCallWithOwnerActorId)
            {
                recorded.emplace_back(function.leadingNumber);
            }
            recorded.insert(recorded.end(), arguments.begin(), arguments.end());
            record(key, PublicMethodName(function.name), recorded);
            return LuaHandleValue();
        }
        case Mode::BooleanForNumberArgumentSet:
        {
            if (arguments.empty())
            {
                return false;
            }
            if (IsHandleNil(arguments.front()))
            {
                return false;
            }
            const auto value = AsHandleSigned<std::int32_t>(arguments.front());
            if (!value.has_value())
            {
                return std::nullopt;
            }
            return std::find(
                       function.numberArgumentSet.begin(), function.numberArgumentSet.end(), *value) != function.numberArgumentSet.end();
        }
        case Mode::NumberForNumberArgumentMap:
        {
            if (arguments.empty())
            {
                return 0.0;
            }
            if (IsHandleNil(arguments.front()))
            {
                return 0.0;
            }
            const auto value = AsHandleSigned<std::int64_t>(arguments.front());
            if (!value.has_value())
            {
                return std::nullopt;
            }
            return *value >= 0 && static_cast<std::size_t>(*value) < function.numberArgumentSet.size()
                       ? LuaHandleValue(static_cast<double>(function.numberArgumentSet[static_cast<std::size_t>(*value)]))
                       : LuaHandleValue(0.0);
        }
        case Mode::NumberForStringArgumentMap:
        {
            if (arguments.empty())
            {
                return 0.0;
            }
            if (IsHandleNil(arguments.front()))
            {
                return 0.0;
            }
            const auto name = AsHandleString(arguments.front());
            if (!name.has_value())
            {
                return std::nullopt;
            }
            const auto found = std::find_if(
                function.stringNumberArgumentMap.begin(),
                function.stringNumberArgumentMap.end(),
                [&](const auto& entry)
                {
                    return entry.first == *name;
                });
            return found == function.stringNumberArgumentMap.end()
                       ? LuaHandleValue(0.0)
                       : LuaHandleValue(found->second);
        }
        case Mode::RecordCallReturnTable:
        {
            DescriptorConversion conversion;
            return convertDescriptorTable(
                function.tableFields, function.tableFunctions, function.name, conversion);
        }
        case Mode::ActorLookupByName:
        case Mode::ActorLookupById:
        case Mode::ActorLookupByLookupKey:
        case Mode::RecordGlobalCallReturnActorLookupByNumberArgument:
        {
            if (arguments.empty())
            {
                return LuaHandleValue();
            }
            if (IsHandleNil(arguments.front()))
            {
                return LuaHandleValue();
            }
            std::optional<std::uint32_t> actorId;
            if (function.mode == Mode::ActorLookupByName)
            {
                const auto name = AsHandleString(arguments.front());
                if (!name.has_value())
                {
                    return std::nullopt;
                }
                const auto found = std::find_if(
                    function.actorLookupEntries.begin(), function.actorLookupEntries.end(), [&](const auto& entry)
                    {
                        return entry.name == *name;
                    });
                if (found != function.actorLookupEntries.end())
                {
                    actorId = found->actorId;
                }
            }
            else
            {
                actorId = AsHandleUnsigned<std::uint32_t>(arguments.front());
                if (!actorId.has_value())
                {
                    return std::nullopt;
                }
            }
            return actorId.has_value()
                       ? LuaHandleValue::Reference(LuaHandleKey::Entity({ *actorId }))
                       : LuaHandleValue();
        }
        case Mode::BooleanForQuestLookupByNameOrId:
            if (arguments.empty() || IsHandleNil(arguments.front()))
            {
                return false;
            }
            if (!AsHandleUnsigned<std::uint32_t>(arguments.front()).has_value() &&
                !AsHandleString(arguments.front()).has_value())
            {
                return std::nullopt;
            }
            return true;
        case Mode::QuestLookupByNameOrId:
            if (!arguments.empty() && !IsHandleNil(arguments.front()) &&
                !std::holds_alternative<std::string>(arguments.front().value))
            {
                const auto questId = AsHandleUnsigned<std::uint32_t>(arguments.front());
                if (!questId.has_value())
                {
                    return std::nullopt;
                }
                return LuaHandleValue::Reference(
                    LuaHandleKey::Quest({ context.session.character.has_value()
                                              ? context.session.character->id
                                              : 0,
                                          *questId }));
            }
            return LuaHandleValue();
        case Mode::StatusEffectLookupById:
            if (!arguments.empty() && !IsHandleNil(arguments.front()))
            {
                const auto statusId = AsHandleUnsigned<std::uint32_t>(arguments.front());
                if (!statusId.has_value())
                {
                    return std::nullopt;
                }
                if (key.kind == lua::LuaHandleKind::Entity &&
                    hasStatusEffect(context.session, key.entity.actorId, *statusId))
                {
                    return LuaHandleValue::Reference(
                        LuaHandleKey::Status({ key.entity.actorId, *statusId }));
                }
            }
            return LuaHandleValue();
        default:
            return std::nullopt;
    }
}

[[nodiscard]] bool hasStatusEffect(
    const MapSession& session,
    std::uint64_t     ownerActorId,
    std::uint64_t     statusEffectId)
{
    if (!session.character.has_value() || session.character->id != ownerActorId)
    {
        return false;
    }
    const std::uint32_t rawEffectId = statusEffectId >= kCharacterStatusEffectIdBase
                                          ? static_cast<std::uint32_t>(
                                                statusEffectId - kCharacterStatusEffectIdBase)
                                          : static_cast<std::uint32_t>(statusEffectId);
    const EffectId      effectId    = ToEffectId(rawEffectId);
    if (session.statusEffects.Get(effectId) != nullptr)
    {
        return true;
    }
    return std::any_of(
        session.character->statusEffects.begin(), session.character->statusEffects.end(), [statusEffectId](const CharacterStatusEffect& effect)
        {
            const std::optional<std::uint16_t> clientId = effect.ClientStatusId();
            return effect.statusId == statusEffectId ||
                   (clientId.has_value() && *clientId == statusEffectId);
        });
}

} // namespace

const CharacterLocalGuildleve* MapLuaHandleResolver::Impl::LocalPresentation(lua::LuaQuestKey key) const
{
    if (!context.session.character || context.session.character->id != key.characterId ||
        !context.localGuildlevePublisherDefinitions || key.questId > std::numeric_limits<std::uint32_t>::max() ||
        FindSessionScenarioQuest(context.session, key.characterId, key.questId))
    {
        return nullptr;
    }
    const auto definitions = context.localGuildlevePublisherDefinitions();
    const auto source      = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                          {
                                         return row.guildleveId == key.questId;
                                          });
    const auto actor       = FindStaticActorEntry(context.staticActors, kCharacterGuildleveQuestPrefix | static_cast<std::uint32_t>(key.questId));
    // Catalog quest entries keep only the last class-path component, and
    // PgConv and PgAeth occur only under /Quest/PassiveGuildleve/Craft/.
    if (source == definitions.end() || source->recommendedClass == 1 || !actor || !actor->isQuest ||
        (actor->actorName != "PgConv" && actor->actorName != "PgAeth"))
    {
        return nullptr;
    }
    const auto&                    rows  = context.session.character->localGuildleves;
    const auto                     found = std::find_if(rows.begin(), rows.end(), [&](const auto& row)
                                                        {
                                        return row.questId == key.questId;
                                                        });
    const CharacterLocalGuildleve* row   = found == rows.end() ? nullptr : &*found;
    if (row && std::count_if(rows.begin(), rows.end(), [&](const auto& entry)
                             {
                                 return entry.questId == key.questId;
                             }) != 1)
    {
        return nullptr;
    }
    if (!row)
    {
        const auto terminalPresentation = localTerminalPresentations.find(static_cast<std::uint32_t>(key.questId));
        row                             = terminalPresentation == localTerminalPresentations.end() ? nullptr : &terminalPresentation->second;
    }
    if (!row || !row->attempt || row->slot >= 8 || !row->attempt->generation ||
        row->attempt->variant < 1 || row->attempt->variant > 4 ||
        row->attempt->attemptsRemaining > source->variants[row->attempt->variant - 1].numberOfAttempts)
    {
        return nullptr;
    }
    return row;
}

void MapLuaHandleResolver::Impl::RefreshDescriptor() const
{
    if (descriptorBuilt)
    {
        return;
    }
    descriptorBuilt  = true;
    playerDescriptor = LuaHandleValue();
    descriptorMethods.clear();
    if (!context.playerDescriptorBuilder)
    {
        return;
    }
    DescriptorConversion conversion;
    playerDescriptor = convertPlayerDescriptor(
        context.playerDescriptorBuilder(), conversion);
    descriptorMethods = std::move(conversion.methods);
}

std::optional<std::int32_t> MapLuaHandleResolver::Impl::CurrentCharVar(const std::string& name) const
{
    const auto pending = characterVars.find(name);
    if (pending != characterVars.end())
    {
        return pending->second;
    }
    if (!context.session.character.has_value() ||
        std::any_of(characterVarClearedPrefixes.begin(), characterVarClearedPrefixes.end(), [&](const std::string& prefix)
                    {
                        return HasNamePrefix(name, prefix);
                    }))
    {
        return std::nullopt;
    }
    for (const CharacterVar& variable : context.session.character->vars)
    {
        if (variable.name == name && !IsCharacterVarExpired(variable))
        {
            return variable.value;
        }
    }
    return std::nullopt;
}

bool MapLuaHandleResolver::Impl::QuestJournalFull(std::uint64_t questId) const
{
    questId &= kQuestIdMask;
    if (questAdditions.count(questId) != 0 || !context.session.character.has_value())
    {
        return false;
    }
    std::size_t held = questAdditions.size();
    for (const CharacterScenarioQuest& quest : context.session.character->scenarioQuests)
    {
        const std::uint64_t heldId = quest.questId & kQuestIdMask;
        if (questTombstones.count(heldId) != 0)
        {
            continue;
        }
        if (heldId == questId)
        {
            return false;
        }
        ++held;
    }
    return held >= kScenarioQuestSlotCount;
}

void MapLuaHandleResolver::Impl::AddQuestAddition(std::uint64_t questId) const
{
    questId &= kQuestIdMask;
    if (questAdditions.count(questId) != 0 || QuestJournalFull(questId))
    {
        return;
    }
    const bool replacesRemovedQuest = questTombstones.count(questId) != 0;
    if (!replacesRemovedQuest && context.session.character.has_value() &&
        FindSessionScenarioQuest(
            context.session,
            context.session.character->id,
            questId) != nullptr)
    {
        return;
    }
    questPhases.erase(questId);
    questFlags.erase(questId);
    for (auto it = questCounters.begin(); it != questCounters.end();)
    {
        it = it->first.first == questId ? questCounters.erase(it) : ++it;
    }
    questAdditions.insert(questId);
    questAdditionIdentities[questId] =
        QuestIdentity(nextQuestAdditionRegistrationGeneration++);
}

void MapLuaHandleResolver::Impl::TombstoneQuest(std::uint64_t questId) const
{
    questId &= kQuestIdMask;
    questTombstones[questId] = nextIntentSequence;
    RemoveQuestAddition(questId);
    questPhases.erase(questId);
    questFlags.erase(questId);
    for (auto it = questCounters.begin(); it != questCounters.end();)
    {
        it = it->first.first == questId ? questCounters.erase(it) : ++it;
    }
    // Flags, Prog, Counter0..3, and Milestone:* all live on named
    // CharVars; a same-id re-add must read fresh state even when no
    // framework hook ran the clear yet, or a stale milestone marker
    // would silently skip re-paying a replayed quest's reward.
    // Erasing pending entries alone would un-shadow the persisted
    // values, so the prefix also registers as cleared.
    const std::string prefix = BuildQuestVarPrefix(static_cast<std::uint32_t>(questId));
    characterVarClearedPrefixes.insert(prefix);
    for (auto it = characterVars.begin(); it != characterVars.end();)
    {
        it = HasNamePrefix(it->first, prefix) ? characterVars.erase(it) : ++it;
    }
}

void MapLuaHandleResolver::Impl::RemoveQuestAddition(std::uint64_t questId) const
{
    questId &= kQuestIdMask;
    questAdditions.erase(questId);
    questAdditionIdentities.erase(questId);
}

void MapLuaHandleResolver::Impl::PruneGeneratedDirector(std::uint32_t actorId) const
{
    if (generatedDirectorPaths.count(actorId) != 0)
    {
        return;
    }
    for (const auto& entry : generatedContentAreas)
    {
        if (entry.second.first == actorId)
        {
            return;
        }
    }
    generatedDirectorActorIds.erase(actorId);
    generatedDirectorIdentities.erase(actorId);
    generatedDirectorGenerations.erase(actorId);
}

void MapLuaHandleResolver::Impl::RememberGeneratedContentArea(
    std::uint32_t handleActorId,
    std::uint32_t directorActorId,
    std::uint32_t areaId,
    bool          forceNew) const
{
    const auto          existing           = generatedContentAreas.find(handleActorId);
    const bool          associationChanged = existing == generatedContentAreas.end() ||
                                             existing->second != std::make_pair(directorActorId, areaId);
    const std::uint32_t oldDirectorActorId = existing == generatedContentAreas.end()
                                                 ? 0
                                                 : existing->second.first;
    generatedContentAreas[handleActorId]   = { directorActorId, areaId };
    const auto identity                    = generatedContentAreaIdentities.find(handleActorId);
    if (forceNew || associationChanged || identity == generatedContentAreaIdentities.end())
    {
        const std::uint64_t generation                = NextGeneratedIdentity();
        generatedContentAreaIdentities[handleActorId] = generation;
        generatedContentAreaGenerations[areaId]       = generation;
    }
    else if (generatedContentAreaGenerations.count(areaId) == 0)
    {
        generatedContentAreaGenerations[areaId] = identity->second;
    }
    RememberGeneratedDirector(directorActorId, forceNew || associationChanged);
    generatedDirectorGenerations[directorActorId] = generatedContentAreaGenerations[areaId];
    if (associationChanged && oldDirectorActorId != 0 && oldDirectorActorId != directorActorId)
    {
        PruneGeneratedDirector(oldDirectorActorId);
    }
}

void MapLuaHandleResolver::Impl::RememberGeneratedContentActor(
    std::uint32_t actorId,
    std::uint32_t areaId,
    bool          forceNew) const
{
    const auto existing             = generatedContentActors.find(actorId);
    const bool associationChanged   = existing == generatedContentActors.end() ||
                                      existing->second != areaId;
    generatedContentActors[actorId] = areaId;
    const auto identity             = generatedContentActorIdentities.find(actorId);
    if (forceNew || associationChanged || identity == generatedContentActorIdentities.end())
    {
        generatedContentActorIdentities[actorId] = NextGeneratedIdentity();
    }
    const auto areaGeneration                 = generatedContentAreaGenerations.find(areaId);
    generatedContentActorGenerations[actorId] = areaGeneration == generatedContentAreaGenerations.end()
                                                    ? 0
                                                    : areaGeneration->second;
}

bool MapLuaHandleResolver::Impl::IsGeneratedTombstoneBefore(
    LuaHandleKey  key,
    std::uint64_t sequence) const
{
    if (key.kind != lua::LuaHandleKind::Entity)
    {
        return false;
    }
    const std::uint32_t actorId = static_cast<std::uint32_t>(key.entity.actorId);
    const auto          before  = [this, sequence](std::uint32_t areaId)
    {
        const auto found = generatedContentAreaTombstones.find(areaId);
        return found != generatedContentAreaTombstones.end() && sequence < found->second;
    };
    if ((actorId & 0xf0000000U) == kSyntheticContentAreaHandleBase &&
        before(actorId & 0x0fffffffU))
    {
        return true;
    }
    const auto generatedArea = generatedContentAreas.find(actorId);
    if (generatedArea != generatedContentAreas.end() && before(generatedArea->second.second))
    {
        return true;
    }
    const auto generatedActor = generatedContentActors.find(actorId);
    if (generatedActor != generatedContentActors.end() && before(generatedActor->second))
    {
        return true;
    }
    if (generatedDirectorActorIds.count(actorId) != 0)
    {
        for (const auto& entry : generatedContentAreas)
        {
            if (entry.second.first == actorId && before(entry.second.second))
            {
                return true;
            }
        }
    }
    return false;
}

std::optional<std::uint64_t> MapLuaHandleResolver::Impl::GeneratedDirectorIdentity(
    std::uint32_t actorId) const
{
    const auto identity = generatedDirectorIdentities.find(actorId);
    if (identity == generatedDirectorIdentities.end())
    {
        return std::nullopt;
    }
    bool associated = false;
    for (const auto& entry : generatedContentAreas)
    {
        if (entry.second.first != actorId)
        {
            continue;
        }
        associated = true;
        if (!GeneratedAreaIsCurrent(entry.second.second))
        {
            continue;
        }
        const auto active = std::find_if(
            contentAreas.begin(),
            contentAreas.end(),
            [&](const MapContentAreaState& area)
            {
                return area.contentAreaId == entry.second.second;
            });
        if (active == contentAreas.end() || !active->isFinished)
        {
            return identity->second;
        }
    }
    if (!associated || generatedDirectorPaths.count(actorId) != 0)
    {
        return identity->second;
    }
    return std::nullopt;
}

std::vector<CharacterInventoryItem>& MapLuaHandleResolver::Impl::ProjectedPackage(std::uint16_t packageId) const
{
    if (itemPackageItemsSeeded.insert(packageId).second &&
        context.session.character.has_value())
    {
        if (const CharacterItemPackage* package =
                FindCharacterItemPackage(*context.session.character, packageId))
        {
            itemPackageItems[packageId] = package->items;
        }
    }
    return itemPackageItems[packageId];
}

const RetainerStorage* MapLuaHandleResolver::Impl::SummonedRetainerStorage() const
{
    const MapSession& session = context.session;
    if (!session.sentRetainerSpawn || !session.currentSpawnedRetainer.has_value() || !session.character.has_value() ||
        session.currentSpawnedRetainer->ownerCharacterId != session.character->id)
    {
        return nullptr;
    }
    if (!retainerStorage.has_value())
    {
        const RetainerMeetingRetainerState& retainer = *session.currentSpawnedRetainer;
        retainerStorage                              = CharacterOwnsRetainer(session.character->id, retainer.retainerId)
                                                           ? LoadRetainerStorage(retainer.retainerId)
                                                           : RetainerStorageLoadResult{ CharacterRepositoryError::NotFound, {}, std::nullopt };
    }
    return retainerStorage->Succeeded() ? &*retainerStorage->storage : nullptr;
}

bool MapLuaHandleResolver::Impl::EntityExists(lua::LuaEntityKey key) const
{
    if (IsRetainerActor(key.actorId))
    {
        return true;
    }
    if (key.actorId == kWorldManagerHandleActorId)
    {
        return true;
    }
    if (key.actorId == kLuaInstanceHandleActorId)
    {
        return true;
    }
    if (context.session.activeTradeTransaction.has_value() &&
        key.actorId == context.session.activeTradeTransaction->otherTraderActorId)
    {
        return true;
    }
    if (key.actorId == kWorldMasterActorId)
    {
        return true;
    }
    if (context.session.character.has_value() &&
        context.session.character->id == key.actorId)
    {
        return true;
    }
    if (context.currentTarget.has_value() && context.currentTarget->actorId == key.actorId)
    {
        return true;
    }
    const std::uint32_t actorId = static_cast<std::uint32_t>(key.actorId);
    if ((actorId & 0xf0000000U) == kSyntheticContentAreaHandleBase)
    {
        const std::uint32_t areaId = actorId & 0x0fffffffU;
        if (GeneratedAreaIsCurrent(areaId) &&
            std::any_of(
                contentAreas.begin(), contentAreas.end(), [areaId](const MapContentAreaState& area)
                {
                    return area.contentAreaId == areaId && !area.isFinished;
                }))
        {
            return true;
        }
    }
    const auto activeArea = [this](std::uint32_t areaId)
    {
        if (!GeneratedAreaIsCurrent(areaId))
        {
            return false;
        }
        const auto found = std::find_if(
            contentAreas.begin(), contentAreas.end(), [areaId](const MapContentAreaState& area)
            {
                return area.contentAreaId == areaId;
            });
        return found == contentAreas.end() || !found->isFinished;
    };
    const std::uint32_t requestedActorId      = static_cast<std::uint32_t>(key.actorId);
    const auto          generatedArea         = generatedContentAreas.find(requestedActorId);
    const auto          generatedContentActor = generatedContentActors.find(requestedActorId);
    const bool          generatedAreaAlive    = generatedArea != generatedContentAreas.end() &&
                                                activeArea(generatedArea->second.second);
    const bool          generatedContentActorAlive =
        generatedContentActor != generatedContentActors.end() &&
        activeArea(generatedContentActor->second);
    const bool generatedDirectorAlive = [&]()
    {
        if (generatedDirectorActorIds.count(requestedActorId) == 0)
        {
            return false;
        }
        bool associated = false;
        for (const auto& entry : generatedContentAreas)
        {
            if (entry.second.first == requestedActorId)
            {
                associated = true;
                if (activeArea(entry.second.second))
                {
                    return true;
                }
            }
        }
        return !associated;
    }();
    // A rezoned director stays addressable under its recorded id through
    // the session alias map; the apply layer resolves the alias.
    if (context.session.directorActorIdAliases.count(requestedActorId) != 0)
    {
        return true;
    }
    if (FindStaticActorEntry(context.staticActors, key.actorId) != nullptr ||
        FindStaticActorEntry(context.worldActors, key.actorId) != nullptr ||
        FindContentAreaActor(contentAreas, key.actorId) != nullptr ||
        FindSessionDirector(context.session, key.actorId) != nullptr ||
        generatedAreaAlive || generatedContentActorAlive || generatedDirectorAlive)
    {
        return true;
    }
    return std::any_of(
        context.playersInWorld.begin(), context.playersInWorld.end(), [key](const lua::LuaCallbackActorLookupEntry& actor)
        {
            return actor.actorId == key.actorId;
        });
}

std::uint64_t MapLuaHandleResolver::Impl::EntityIdentity(lua::LuaEntityKey key) const
{
    const auto mix = [](std::uint64_t seed, std::uint64_t value)
    {
        return (seed ^ value) * 1099511628211ULL;
    };
    const auto mixString = [&](std::uint64_t seed, std::string_view value)
    {
        for (const unsigned char byte : value)
        {
            seed = mix(seed, byte);
        }
        return seed;
    };
    std::uint64_t       identity        = mix(1469598103934665603ULL, key.actorId);
    const std::uint64_t sessionIdentity = SessionRegistrationIdentity(context.session);
    const auto          scoped          = [&](std::uint64_t domain, std::uint64_t generation)
    {
        return mix(mix(mix(identity, domain), sessionIdentity), generation);
    };
    if (context.session.character.has_value() &&
        context.session.character->id == key.actorId)
    {
        return scoped(0x504c41594552554cULL, context.session.guildleveContinuationDispatch ? context.session.guildleveContinuationArrivalCount : context.session.zoneInArrivalCount);
    }
    if (IsRetainerActor(key.actorId))
    {
        // The same handle spans the pending spawn and the bound retainer;
        // an arrival elsewhere clears it.
        return scoped(0x52544e4552414354ULL, context.session.zoneInArrivalCount);
    }
    if (context.session.activeTradeTransaction.has_value() &&
        context.session.activeTradeTransaction->otherTraderActorId == key.actorId)
    {
        return scoped(
            0x545241444552454cULL,
            context.session.activeTradeTransaction->relationGroupId);
    }
    const std::uint32_t actorId = static_cast<std::uint32_t>(key.actorId);
    if ((actorId & 0xf0000000U) == kSyntheticContentAreaHandleBase)
    {
        const std::uint32_t areaId = actorId & 0x0fffffffU;
        if (!GeneratedAreaIsCurrent(areaId))
        {
            return 0;
        }
        const auto area = std::find_if(
            contentAreas.begin(), contentAreas.end(), [areaId](const MapContentAreaState& entry)
            {
                return entry.contentAreaId == areaId && !entry.isFinished;
            });
        if (area != contentAreas.end())
        {
            return area->registrationGeneration != 0
                       ? mix(scoped(0x434f4e5441524541ULL, area->registrationGeneration), area->runId)
                       : mix(identity, areaId);
        }
        const auto generated = generatedContentAreas.find(actorId);
        if (generated != generatedContentAreas.end())
        {
            const auto generatedIdentity = generatedContentAreaIdentities.find(actorId);
            return generatedIdentity == generatedContentAreaIdentities.end()
                       ? 0
                       : generatedIdentity->second;
        }
    }
    if (context.currentTarget.has_value() &&
        context.currentTarget->actorId == key.actorId)
    {
        const MapLuaCurrentTargetEntry& target = *context.currentTarget;
        if (target.sourceIdentity != 0)
        {
            return mix(mix(identity, 0x43555252454e5454ULL), target.sourceIdentity);
        }
        identity = mix(identity, sessionIdentity);
        identity = mix(identity, target.actorClassId);
        identity = mix(identity, target.zoneId);
        identity = mixString(identity, target.actorName);
        return mixString(identity, target.className);
    }
    const auto worldPlayer = std::find_if(
        context.playersInWorld.begin(), context.playersInWorld.end(), [key](const lua::LuaCallbackActorLookupEntry& actor)
        {
            return actor.actorId == key.actorId;
        });
    if (worldPlayer != context.playersInWorld.end())
    {
        if (worldPlayer->sourceIdentity != 0)
        {
            return mix(mix(identity, 0x574f524c44504c52ULL), worldPlayer->sourceIdentity);
        }
        identity = mix(identity, sessionIdentity);
        identity = mix(identity, worldPlayer->actorClassId);
        identity = mix(identity, worldPlayer->zoneId);
        identity = mix(identity, worldPlayer->privateAreaType);
        identity = mixString(identity, worldPlayer->className);
        return mixString(identity, worldPlayer->privateAreaName);
    }
    if (const MapContentActorState* actor = FindContentAreaActor(contentAreas, key.actorId))
    {
        if (actor->registrationGeneration != 0)
        {
            return scoped(0x434f4e544143544fULL, actor->registrationGeneration);
        }
        identity = mix(identity, actor->contentAreaId);
        identity = mix(identity, actor->actorNumber);
        identity = mix(identity, actor->actorClassId);
        return mixString(identity, actor->uniqueId);
    }
    if (const MapDirectorState* director = FindSessionDirector(context.session, key.actorId))
    {
        if (director->registrationGeneration != 0)
        {
            // A director record can outlive a run, so the run it serves is part of its identity.
            const auto run = std::find_if(
                contentAreas.begin(), contentAreas.end(), [director](const MapContentAreaState& entry)
                {
                    return !entry.isFinished && entry.directorActorId == director->actorId;
                });
            return mix(
                scoped(0x4449524543544f52ULL, director->registrationGeneration),
                run != contentAreas.end() ? run->runId : 0);
        }
        identity = mix(identity, director->directorId);
        identity = mix(identity, director->zoneId);
        identity = mix(identity, director->contentGroupId);
        return mixString(identity, director->scriptPath);
    }
    const auto generatedActor = generatedContentActors.find(actorId);
    if (generatedActor != generatedContentActors.end())
    {
        const auto tombstone       = generatedContentAreaTombstoneGenerations.find(generatedActor->second);
        const auto actorGeneration = generatedContentActorGenerations.find(actorId);
        if (tombstone != generatedContentAreaTombstoneGenerations.end() &&
            (actorGeneration == generatedContentActorGenerations.end() ||
             actorGeneration->second == tombstone->second))
        {
            return 0;
        }
        const auto generatedIdentity = generatedContentActorIdentities.find(actorId);
        return generatedIdentity == generatedContentActorIdentities.end()
                   ? 0
                   : generatedIdentity->second;
    }
    if (generatedDirectorActorIds.count(actorId) != 0)
    {
        return GeneratedDirectorIdentity(actorId).value_or(0);
    }
    const MapLuaStaticActorEntry* actor = FindStaticActorEntry(context.staticActors, key.actorId);
    if (actor == nullptr)
    {
        actor = FindStaticActorEntry(context.worldActors, key.actorId);
    }
    if (actor != nullptr)
    {
        if (actor->sourceIdentity != 0)
        {
            identity = mix(identity, actor->sourceIdentity);
        }
        identity = mix(identity, actor->actorClassId);
        identity = mix(identity, actor->privateAreaLevel);
        identity = mixString(identity, actor->actorName);
        identity = mixString(identity, actor->classPath);
        return mixString(identity, actor->privateAreaName);
    }
    return EntityExists(key) ? identity : 0;
}

std::optional<std::uint64_t> MapLuaHandleResolver::Impl::HandleIdentity(LuaHandleKey key) const
{
    switch (key.kind)
    {
        case lua::LuaHandleKind::Entity:
        {
            const std::uint32_t actorId = static_cast<std::uint32_t>(key.entity.actorId);
            if (context.session.activeTradeTransaction.has_value() &&
                context.session.activeTradeTransaction->otherTraderActorId == key.entity.actorId)
            {
                const std::uint64_t identity = EntityIdentity(key.entity);
                return identity == 0 ? std::nullopt
                                     : std::optional<std::uint64_t>(identity);
            }
            if ((context.currentTarget.has_value() &&
                 context.currentTarget->actorId == key.entity.actorId) ||
                std::any_of(
                    context.playersInWorld.begin(),
                    context.playersInWorld.end(),
                    [key](const lua::LuaCallbackActorLookupEntry& actor)
                    {
                        return actor.actorId == key.entity.actorId;
                    }))
            {
                const std::uint64_t identity = EntityIdentity(key.entity);
                return identity == 0 ? std::nullopt
                                     : std::optional<std::uint64_t>(identity);
            }
            if (const MapContentActorState* actor = FindContentAreaActor(contentAreas, key.entity.actorId))
            {
                const std::uint64_t identity = EntityIdentity(key.entity);
                return identity == 0 ? std::nullopt
                                     : std::optional<std::uint64_t>(identity);
            }
            if (const MapDirectorState* director = FindSessionDirector(context.session, key.entity.actorId))
            {
                const std::uint64_t identity = EntityIdentity(key.entity);
                return identity == 0 ? std::nullopt
                                     : std::optional<std::uint64_t>(identity);
            }
            if (HasGeneratedIdentity(actorId))
            {
                const std::uint64_t generatedIdentity = EntityIdentity(key.entity);
                return generatedIdentity == 0 ? std::nullopt
                                              : std::optional<std::uint64_t>(generatedIdentity);
            }
            const std::uint64_t identity = EntityIdentity(key.entity);
            return identity == 0 ? std::nullopt : std::optional<std::uint64_t>(identity);
        }
        case lua::LuaHandleKind::Quest:
        {
            if (const auto local = LocalPresentation(key.quest))
            {
                return QuestIdentity(local->attempt->generation);
            }
            const auto pending = questAdditionIdentities.find(key.quest.questId);
            if (pending != questAdditionIdentities.end())
            {
                return pending->second;
            }
            const CharacterScenarioQuest* quest = FindSessionScenarioQuest(
                context.session, key.quest.characterId, key.quest.questId);
            if (quest != nullptr && quest->registrationGeneration != 0)
            {
                return QuestIdentity(quest->registrationGeneration);
            }
            return std::nullopt;
        }
        case lua::LuaHandleKind::Zone:
            return ZoneExists(key.zone)
                       ? std::optional<std::uint64_t>(
                             (key.zone.instanceId << 32U) ^ key.zone.zoneId ^ 0x5a4f4e45ULL)
                       : std::nullopt;
        case lua::LuaHandleKind::Status:
        {
            const StatusMembershipOverlay* projected = ProjectedStatus(
                key.status.ownerActorId, key.status.statusEffectId);
            if (projected != nullptr)
            {
                return projected->present
                           ? std::optional<std::uint64_t>(projected->identity)
                           : std::nullopt;
            }
            const std::uint64_t generation = ExpectedInstanceGeneration(key);
            if (generation == 0)
            {
                return std::nullopt;
            }
            constexpr std::uint64_t kStatusDomain = 0x5354415455535247ULL;
            return std::optional<std::uint64_t>(
                (SessionRegistrationIdentity(context.session) ^ kStatusDomain) *
                    1099511628211ULL ^
                generation);
        }
    }
    return std::nullopt;
}

bool MapLuaHandleResolver::Impl::ZoneExists(lua::LuaZoneKey key) const
{
    if (key.zoneId == context.zoneId)
    {
        return key.instanceId == 0 || key.instanceId == context.instanceGeneration;
    }
    if (key.instanceId != 0)
    {
        return false;
    }
    return std::any_of(
        context.zones.begin(), context.zones.end(), [key](const MapLuaZoneEntry& zone)
        {
            return zone.zoneId == key.zoneId;
        });
}

bool MapLuaHandleResolver::Impl::ValidateTarget(LuaHandleKey key) const
{
    switch (key.kind)
    {
        case lua::LuaHandleKind::Entity:
            return EntityExists(key.entity);
        case lua::LuaHandleKind::Quest:
            return LocalPresentation(key.quest) || questAdditions.count(key.quest.questId) != 0 ||
                   (questTombstones.count(key.quest.questId) == 0 &&
                    FindSessionScenarioQuest(context.session, key.quest.characterId, key.quest.questId) != nullptr);
        case lua::LuaHandleKind::Zone:
            return ZoneExists(key.zone);
        case lua::LuaHandleKind::Status:
            return context.session.character.has_value() &&
                   context.session.character->id == key.status.ownerActorId &&
                   HasProjectedStatus(key.status.ownerActorId, key.status.statusEffectId);
    }
    return false;
}

bool MapLuaHandleResolver::Impl::ValidateValue(
    const LuaHandleValue& value,
    std::uint64_t         sequence) const
{
    if (const auto* reference = std::get_if<lua::LuaHandleReference>(&value.value))
    {
        // A rezone renames a director by design, so a handle whose
        // recorded id the session alias map forwards stays valid even
        // though its captured identity no longer matches.
        if (reference->key.kind == lua::LuaHandleKind::Entity &&
            context.session.directorActorIdAliases.count(
                static_cast<std::uint32_t>(reference->key.entity.actorId)) != 0)
        {
            return true;
        }
        const bool tombstonedBefore = IsGeneratedTombstoneBefore(reference->key, sequence);
        if (!ValidateTarget(reference->key) && !tombstonedBefore)
        {
            return false;
        }
        if (reference->identity == 0)
        {
            return true;
        }
        const std::optional<std::uint64_t> currentIdentity =
            HandleIdentity(reference->key);
        return currentIdentity == reference->identity ||
               tombstonedBefore;
    }
    const LuaHandleTable* table = value.AsTable();
    if (table == nullptr)
    {
        return true;
    }
    for (const auto& [name, field] : table->fields)
    {
        static_cast<void>(name);
        if (!ValidateValue(field, sequence))
        {
            return false;
        }
    }
    for (const auto& [index, field] : table->indexedFields)
    {
        static_cast<void>(index);
        if (!ValidateValue(field, sequence))
        {
            return false;
        }
    }
    return true;
}

bool MapLuaHandleResolver::Impl::HasProjectedStatus(
    std::uint64_t ownerActorId,
    std::uint64_t statusEffectId) const
{
    const StatusMembershipOverlay* projected = ProjectedStatus(ownerActorId, statusEffectId);
    return projected != nullptr
               ? projected->present
               : hasStatusEffect(context.session, ownerActorId, statusEffectId);
}

const StatusEffect* MapLuaHandleResolver::Impl::FindTargetStatus(
    std::uint64_t ownerActorId,
    std::uint64_t statusEffectId) const
{
    if (!context.currentTarget.has_value() || context.currentTarget->actorId != ownerActorId ||
        (context.session.character.has_value() && context.session.character->id == ownerActorId))
    {
        return nullptr;
    }
    const StatusMembershipOverlay* projected = ProjectedStatus(ownerActorId, statusEffectId);
    if (projected != nullptr && !projected->present)
    {
        return nullptr;
    }
    const EffectId effectId = ToEffectId(NormalizeStatusEffectId(statusEffectId));
    const auto     found    = std::find_if(
        context.currentTarget->statusEffects.begin(),
        context.currentTarget->statusEffects.end(),
        [effectId](const StatusEffect& effect)
        {
            return effect.id == effectId;
        });
    return found == context.currentTarget->statusEffects.end() ? nullptr : &*found;
}

bool MapLuaHandleResolver::Impl::RememberStatusAdded(
    std::uint64_t                   ownerActorId,
    std::uint64_t                   statusEffectId,
    std::span<const LuaHandleValue> arguments,
    std::uint64_t                   sequence) const
{
    StatusMembershipOverlay projected;
    projected.present        = true;
    projected.statusEffectId = PackedStatusEffectId(statusEffectId);
    projected.statusId       = NormalizeStatusEffectId(statusEffectId);
    projected.sequence       = sequence;
    projected.identity =
        (SessionRegistrationIdentity(context.session) ^ 0x5354415455534144ULL) *
            1099511628211ULL ^
        nextStatusMembershipIdentity++;
    // Argument positions follow the call shape: (id, tier, magnitude, duration,
    // tick), (id, magnitude, tick, duration), (id, tier, magnitude) or (id, tier).
    const std::size_t argumentCount = arguments.size();
    const auto        read          = [&arguments](std::size_t index, auto& target) -> bool
    {
        using Target      = std::remove_reference_t<decltype(target)>;
        const auto parsed = HandleUnsignedOr<Target>(arguments[index], 0);
        if (parsed.has_value())
        {
            target = *parsed;
        }
        return parsed.has_value();
    };
    bool valid = true;
    if (argumentCount >= 5)
    {
        valid = read(1, projected.tier) && read(2, projected.magnitude) &&
                read(3, projected.duration) && read(4, projected.tick);
    }
    else if (argumentCount >= 4)
    {
        valid = read(1, projected.magnitude) && read(2, projected.tick) &&
                read(3, projected.duration);
    }
    else if (argumentCount >= 3)
    {
        valid = read(1, projected.tier) && read(2, projected.magnitude);
    }
    else if (argumentCount >= 2)
    {
        valid = read(1, projected.tier);
    }
    if (!valid)
    {
        return false;
    }
    const auto key        = StatusKey(ownerActorId, statusEffectId);
    statusMembership[key] = projected;
    statusAddedAt[key]    = sequence;
    statusOverlays.erase(key);
    return true;
}

std::uint64_t MapLuaHandleResolver::Impl::ExpectedInstanceGeneration(LuaHandleKey key) const
{
    if (key.kind != lua::LuaHandleKind::Status ||
        !context.session.character.has_value() ||
        context.session.character->id != key.status.ownerActorId)
    {
        return 0;
    }
    const StatusMembershipOverlay* projected = ProjectedStatus(
        key.status.ownerActorId, key.status.statusEffectId);
    if (projected != nullptr)
    {
        return 0;
    }
    const std::uint32_t rawEffectId = NormalizeStatusEffectId(key.status.statusEffectId);
    const StatusEffect* effect      = context.session.statusEffects.Get(ToEffectId(rawEffectId));
    return effect == nullptr ? 0 : effect->instanceGeneration;
}

void MapLuaHandleResolver::Impl::Record(LuaHandleKey key, std::string_view name, std::span<const LuaHandleValue> arguments, std::uint64_t sequence) const
{
    MapLuaHandleIntent intent;
    intent.target = key;
    intent.name   = std::string(name);
    intent.arguments.assign(arguments.begin(), arguments.end());
    intent.sequence                   = sequence == 0 ? NextSequence() : sequence;
    intent.expectedInstanceGeneration = ExpectedInstanceGeneration(key);
    intent.expectedSessionGeneration  = key.kind == lua::LuaHandleKind::Status ||
                                                key.kind == lua::LuaHandleKind::Quest
                                            ? SessionRegistrationIdentity(context.session)
                                            : 0;
    intent.expectedEntityIdentity =
        key.kind == lua::LuaHandleKind::Entity || key.kind == lua::LuaHandleKind::Quest
            ? HandleIdentity(key).value_or(0)
            : 0;
    intent.hasIdentity = key.kind == lua::LuaHandleKind::Status &&
                         intent.expectedInstanceGeneration != 0;
    if (!intent.hasIdentity && !arguments.empty() &&
        (name == "removeStatusEffect" || name == "replaceEffect"))
    {
        if (const auto* reference = std::get_if<lua::LuaHandleReference>(
                &arguments.front().value);
            reference != nullptr && reference->key.kind == lua::LuaHandleKind::Status)
        {
            intent.expectedInstanceGeneration = ExpectedInstanceGeneration(reference->key);
            intent.expectedSessionGeneration  = SessionRegistrationIdentity(context.session);
            intent.hasIdentity                = intent.expectedInstanceGeneration != 0;
        }
    }
    if (!intent.hasIdentity && key.kind == lua::LuaHandleKind::Entity &&
        !arguments.empty() && (name == "removeStatusEffect" || name == "replaceEffect") &&
        std::get_if<lua::LuaHandleReference>(&arguments.front().value) == nullptr)
    {
        // Numeric fronts (the replace handler numbers its status
        // reference before recording) resolve against the owner's live
        // container so the runtime action carries the same instance
        // identity as the reference form above. ExpectedInstanceGeneration
        // scopes this to player-owned effects; anything else stays 0.
        if (const std::optional<std::uint32_t> statusEffectId =
                AsHandleUnsigned<std::uint32_t>(arguments.front());
            statusEffectId.has_value())
        {
            const std::uint64_t liveGeneration = ExpectedInstanceGeneration(
                lua::LuaHandleKey::Status({ key.entity.actorId, *statusEffectId }));
            if (liveGeneration != 0)
            {
                intent.expectedInstanceGeneration = liveGeneration;
                intent.expectedSessionGeneration  = SessionRegistrationIdentity(context.session);
                intent.hasIdentity                = true;
            }
        }
    }
    if (name == "removeStatusEffect" && !arguments.empty())
    {
        if (const auto* reference = std::get_if<lua::LuaHandleReference>(
                &arguments.front().value);
            reference != nullptr && reference->key.kind == lua::LuaHandleKind::Status)
        {
            RememberStatusRemoved(
                reference->key.status.ownerActorId,
                reference->key.status.statusEffectId,
                intent.sequence);
        }
    }
    intents.push_back(std::move(intent));
}

MapLuaHandleResolver::MapLuaHandleResolver(MapLuaDispatchContext context)
: impl_(std::make_shared<Impl>(std::move(context)))
{
}

std::optional<LuaHandleValue> MapLuaHandleResolver::ResolveEntity(lua::LuaEntityKey key) const
{
    if (impl_->context.session.character.has_value() &&
        impl_->context.session.character->id == key.actorId)
    {
        impl_->RefreshDescriptor();
    }
    if (!impl_->EntityExists(key))
    {
        return std::nullopt;
    }

    const MapSession&                     session = impl_->context.session;
    std::map<std::string, LuaHandleValue> fields;
    const ResolveEntityScope              resolveScope{ impl_, key, session, fields };

    if (ArmResult arm = resolveScope.ResolveRetainerActor(); arm)
    {
        return std::move(arm.value);
    }

    resolveScope.AddMappedNpcZoneMethod();

    if (ArmResult arm = resolveScope.ResolveGeneratedContent(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = resolveScope.ResolveGeneratedDirector(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = resolveScope.ResolveWorldHandles(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = resolveScope.ResolvePlayerArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = resolveScope.ResolveCurrentTargetActor(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = resolveScope.ResolveContentActor(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = resolveScope.ResolveRegisteredDirector(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = resolveScope.ResolveStaticActor(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = resolveScope.ResolveWorldPlayer(); arm)
    {
        return std::move(arm.value);
    }

    return std::nullopt;
}

std::optional<std::vector<LuaHandleValue>> MapLuaHandleResolver::CallEntityMethodResults(
    lua::LuaEntityKey               key,
    std::string_view                name,
    std::span<const LuaHandleValue> arguments) const
{
    const CallResultsScope callScope{ impl_, *this, key, name, arguments };
    if (ResultsArmResult arm = callScope.CallWorldZoneLookupArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ResultsArmResult arm = callScope.CallLocalGuildlevePublisherArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ResultsArmResult arm = callScope.CallSynthesisArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ResultsArmResult arm = callScope.CallPartyEntrantsArm(); arm)
    {
        return std::move(arm.value);
    }
    if (name != "applyInventoryOperations")
    {
        const std::optional<LuaHandleValue> result =
            CallEntityMethod(key, name, arguments);
        return result.has_value()
                   ? std::optional<std::vector<LuaHandleValue>>(
                         std::vector<LuaHandleValue>{ *result })
                   : std::nullopt;
    }

    return callScope.CallApplyInventoryOperations();
}

std::optional<LuaHandleValue> MapLuaHandleResolver::CallEntityMethod(
    lua::LuaEntityKey               key,
    std::string_view                name,
    std::span<const LuaHandleValue> arguments) const
{
    const MapSession&     session   = impl_->context.session;
    const bool            isPlayer  = session.character.has_value() && session.character->id == key.actorId;
    const CharacterCore*  character = isPlayer ? &*session.character : nullptr;
    const CallEntityScope callScope{ impl_, *this, key, name, arguments, session, isPlayer, character };
    if (ArmResult arm = callScope.CallPlayerPreGuardArms(); arm)
    {
        return std::move(arm.value);
    }
    if (!impl_->EntityExists(key))
    {
        return std::nullopt;
    }
    if (ArmResult arm = callScope.CallStatusEffectsReadArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallNpcActorArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallBehestArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallGuildleveInteractionArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallGuildleveRewardArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallPlayerDolTradeArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallEnmityArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallContentRosterArm(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallStatusEffectArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallItemPackageArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallActorQueryArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallRegisteredDirectorArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallGeneratedContentActorArm(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallGeneratedContentAreaArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallGeneratedDirectorArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallWorldManagerArm(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallPlayerCharVarArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallWorldPlayerVarArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallContentGateArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallPartyRosterArm(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallWorldPlayerArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallRetainerPackageArm(); arm)
    {
        return std::move(arm.value);
    }
    if (!isPlayer)
    {
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }

    if (ArmResult arm = callScope.CallPlayerStateArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallCraftingArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallPlayerEventArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallRetainerBazaarArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallPlayerServiceArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallGuildleveJournalArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallPlayerTargetArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallQuestQueryArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallPlayerStatArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallQuestArms(); arm)
    {
        return std::move(arm.value);
    }

    if (ArmResult arm = callScope.CallPlayerCleanupArms(); arm)
    {
        return std::move(arm.value);
    }
    if (ArmResult arm = callScope.CallRetainerSpawnArm(); arm)
    {
        return std::move(arm.value);
    }
    const auto descriptorMethod = impl_->descriptorMethods.find(std::string(name));
    if (descriptorMethod != impl_->descriptorMethods.end())
    {
        if (descriptorMethod->second.mode ==
                lua::LuaCallbackTableFunctionMode::RecordCallAndAddQuestLookup &&
            !arguments.empty())
        {
            const std::optional<std::string>   requestedName = AsHandleString(arguments.front());
            const std::optional<std::uint64_t> requestedId =
                AsHandleUnsigned<std::uint64_t>(arguments.front());
            for (const lua::LuaCallbackQuestLookupEntry& entry :
                 descriptorMethod->second.questLookupEntries)
            {
                if ((requestedName.has_value() && entry.name == *requestedName) ||
                    (requestedId.has_value() &&
                     (entry.actorId == *requestedId || entry.questId == *requestedId)))
                {
                    impl_->AddQuestAddition(entry.questId);
                    break;
                }
            }
        }
        const auto record = [this](LuaHandleKey target, std::string_view method, std::span<const LuaHandleValue> values)
        {
            impl_->Record(target, method, values);
        };
        const std::optional<LuaHandleValue> invoked = invokeDescriptorFunction(
            descriptorMethod->second, LuaHandleKey::Entity(key), arguments, impl_->context, record);
        if (invoked.has_value())
        {
            return invoked;
        }
        // A descriptor method with an unsupported mode is a contract error;
        // do not silently fall back to a snapshot or fabricate an intent.
        return std::nullopt;
    }
    impl_->Record(LuaHandleKey::Entity(key), name, arguments);
    return LuaHandleValue();
}

bool MapLuaHandleResolver::HasMethod(LuaHandleKey key, std::string_view name) const
{
    const std::optional<LuaHandleValue> root = [&]() -> std::optional<LuaHandleValue>
    {
        switch (key.kind)
        {
            case lua::LuaHandleKind::Entity:
                return ResolveEntity(key.entity);
            case lua::LuaHandleKind::Quest:
                return ResolveQuest(key.quest);
            case lua::LuaHandleKind::Zone:
                return ResolveZone(key.zone);
            case lua::LuaHandleKind::Status:
                return ResolveStatus(key.status);
        }
        return std::nullopt;
    }();
    const LuaHandleTable* table = root.has_value() ? root->AsTable() : nullptr;
    return table != nullptr && table->fields.count(std::string(name)) != 0 &&
           std::holds_alternative<lua::LuaHandleMethod>(table->fields.at(std::string(name)).value);
}

std::optional<std::uint64_t> MapLuaHandleResolver::HandleIdentity(LuaHandleKey key) const
{
    return impl_->HandleIdentity(key);
}

bool MapLuaHandleResolver::SetField(
    LuaHandleKey                           key,
    std::span<const lua::LuaHandlePathKey> path,
    std::string_view                       name,
    const LuaHandleValue&                  value) const
{
    if (key.kind != lua::LuaHandleKind::Entity || !path.empty() ||
        !impl_->context.session.character.has_value() ||
        impl_->context.session.character->id != key.entity.actorId)
    {
        return false;
    }
    if (name != "positionX" && name != "positionY" && name != "positionZ" &&
        name != "rotation")
    {
        return false;
    }
    const std::optional<double> number = AsHandleNumber(value);
    if (!number.has_value() || !std::isfinite(*number))
    {
        return false;
    }
    CharacterPosition position = PlayerPosition(
                                     impl_->context.session, impl_->playerPosition)
                                     .value();
    if (name == "positionX")
    {
        position.x = *number;
    }
    if (name == "positionY")
    {
        position.y = *number;
    }
    if (name == "positionZ")
    {
        position.z = *number;
    }
    if (name == "rotation")
    {
        position.rotation = *number;
    }
    impl_->playerPosition = position;
    impl_->Record(key, std::string("set.") + std::string(name), std::span<const LuaHandleValue>(&value, 1));
    return true;
}

std::vector<MapLuaStatusUpdateIntent> MapLuaHandleResolver::StatusUpdateIntents() const
{
    std::vector<MapLuaStatusUpdateIntent> intents;
    intents.reserve(impl_->statusUpdateIntents.size());
    for (const MapLuaStatusUpdateIntent& intent : impl_->statusUpdateIntents)
    {
        const auto key     = impl_->StatusKey(intent.ownerActorId, intent.statusEffectId);
        const auto removed = impl_->statusRemovedAt.find(key);
        const auto added   = impl_->statusAddedAt.find(key);
        const bool addedAfterRemoval =
            removed != impl_->statusRemovedAt.end() &&
            added != impl_->statusAddedAt.end() &&
            added->second > removed->second && added->second < intent.sequence;
        const bool removedAfterIntent =
            removed != impl_->statusRemovedAt.end() && removed->second > intent.sequence;
        if ((removed == impl_->statusRemovedAt.end() ||
             removedAfterIntent || addedAfterRemoval) &&
            (removedAfterIntent ||
             impl_->ValidateTarget(LuaHandleKey::Status({ intent.ownerActorId, intent.statusEffectId }))))
        {
            intents.push_back(intent);
        }
    }
    return intents;
}

std::vector<MapLuaResolverRecordedCall> MapLuaHandleResolver::OrderedRecordedCalls() const
{
    std::vector<MapLuaResolverRecordedCall> calls;
    calls.reserve(impl_->intents.size());
    for (const MapLuaHandleIntent& intent : impl_->intents)
    {
        const bool tombstonedBefore =
            impl_->IsGeneratedTombstoneBefore(intent.target, intent.sequence);
        bool targetIsValid = impl_->ValidateTarget(intent.target);
        if (!targetIsValid && tombstonedBefore)
        {
            targetIsValid = true;
        }
        if (targetIsValid &&
            (intent.target.kind == lua::LuaHandleKind::Entity ||
             intent.target.kind == lua::LuaHandleKind::Quest) &&
            intent.expectedEntityIdentity != 0)
        {
            const std::optional<std::uint64_t> currentIdentity =
                impl_->HandleIdentity(intent.target);
            targetIsValid = currentIdentity == intent.expectedEntityIdentity ||
                            tombstonedBefore;
        }
        if (!targetIsValid && intent.target.kind == lua::LuaHandleKind::Quest)
        {
            const auto removed = impl_->questTombstones.find(intent.target.quest.questId);
            targetIsValid      = removed != impl_->questTombstones.end() &&
                                 intent.sequence < removed->second;
        }
        const bool isQuestRemoval =
            intent.name == "completeQuest" || intent.name == "abandonQuest";
        const bool preservesRemovalArgument =
            isQuestRemoval || intent.name == "removeStatusEffect" ||
            intent.name == "replaceEffect";
        const bool argumentsValid =
            preservesRemovalArgument ||
            std::all_of(intent.arguments.begin(), intent.arguments.end(), [this, &intent](const LuaHandleValue& argument)
                        {
                            return impl_->ValidateValue(argument, intent.sequence);
                        });
        if (!targetIsValid ||
            intent.target.kind == lua::LuaHandleKind::Status ||
            intent.name.rfind("set.", 0) == 0 ||
            !argumentsValid)
        {
            // Dropping a mutating call must be visible: a silent drop strands
            // whatever client contract the call was about to fulfil.
            if (intent.name.rfind("set.", 0) != 0 &&
                intent.target.kind != lua::LuaHandleKind::Status)
            {
                std::string argumentSummary;
                for (const LuaHandleValue& argument : intent.arguments)
                {
                    if (!argumentSummary.empty())
                    {
                        argumentSummary += ',';
                    }
                    if (const auto* reference =
                            std::get_if<lua::LuaHandleReference>(&argument.value))
                    {
                        argumentSummary += fmt::format(
                            "ref:kind={}:id={:#x}:identity={:#x}",
                            static_cast<int>(reference->key.kind),
                            reference->key.kind == lua::LuaHandleKind::Entity
                                ? reference->key.entity.actorId
                                : 0,
                            reference->identity);
                    }
                    else
                    {
                        argumentSummary += "value";
                    }
                }
                ShowInfoFmt(
                    "lua: dropped recorded call name={} targetValid={} argumentsValid={} args=[{}]",
                    intent.name,
                    targetIsValid,
                    argumentsValid,
                    argumentSummary);
            }
            continue;
        }
        lua::LuaCallbackTableRecordedCall call;
        call.name = intent.name;
        if (intent.target.kind == lua::LuaHandleKind::Quest)
        {
            call.arguments.push_back(lua::LuaCallbackArgument::Number(
                static_cast<double>(kCharacterScenarioQuestPrefix |
                                    (intent.target.quest.questId & kQuestIdMask))));
        }
        else if (intent.target.kind == lua::LuaHandleKind::Entity &&
                 intent.target.entity.actorId != impl_->context.session.ActorId() &&
                 intent.target.entity.actorId != kWorldManagerHandleActorId)
        {
            call.arguments.push_back(lua::LuaCallbackArgument::ActorId(
                static_cast<std::uint32_t>(intent.target.entity.actorId)));
        }
        for (const LuaHandleValue& argument : intent.arguments)
        {
            call.arguments.push_back(toCallbackArgument(argument));
        }
        calls.push_back({ std::move(call),
                          intent.sequence,
                          intent.expectedInstanceGeneration,
                          intent.expectedSessionGeneration,
                          intent.expectedEntityIdentity,
                          intent.hasIdentity });
    }
    return calls;
}

std::vector<lua::LuaCallbackTableRecordedCall> MapLuaHandleResolver::RecordedCalls() const
{
    std::vector<lua::LuaCallbackTableRecordedCall> calls;
    for (MapLuaResolverRecordedCall& ordered : OrderedRecordedCalls())
    {
        calls.push_back(std::move(ordered.call));
    }
    return calls;
}

std::optional<CharacterPosition> MapLuaHandleResolver::PendingPlayerPosition() const
{
    return impl_->playerPosition;
}

std::vector<std::shared_ptr<const RetainerTransferTransaction>> MapLuaHandleResolver::SavedRetainerTransfers() const
{
    return impl_->savedTransfers;
}

std::shared_ptr<RetainerTransferTransaction> MapLuaHandleResolver::UnknownRetainerTransfer() const
{
    return impl_->unknownTransfer;
}

lua::LuaCoroutineOwnership MakeMapLuaCoroutineOwnership(
    std::uint64_t          sessionId,
    std::uint64_t          sessionGeneration,
    std::uint32_t          playerId,
    std::uint32_t          zoneId,
    std::uint64_t          instanceGeneration,
    lua::LuaHandleWaitKind waitKind,
    std::uint64_t          scriptGeneration)
{
    lua::LuaCoroutineOwnership ownership;
    ownership.sessionId         = sessionId;
    ownership.sessionGeneration = sessionGeneration;
    ownership.playerId          = playerId;
    ownership.zoneId            = zoneId;
    ownership.instanceId        = instanceGeneration;
    ownership.scriptGeneration  = scriptGeneration;
    ownership.waitKind          = waitKind;
    return ownership;
}

std::uint32_t MakeMapLuaContentAreaHandleActorId(
    const std::uint32_t contentAreaId) noexcept
{
    return kSyntheticContentAreaHandleBase | (contentAreaId & 0x0fffffffU);
}

} // namespace bahamut::map
