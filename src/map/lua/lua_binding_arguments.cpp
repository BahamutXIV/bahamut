#include "lua_binding_arguments.h"

#include "actor/character_state.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

std::optional<double> FindNumberField(
    const std::vector<lua::LuaCallbackTableNumberField>& fields,
    std::string_view                                     fieldName)
{
    for (const lua::LuaCallbackTableNumberField& field : fields)
    {
        if (field.name == fieldName)
        {
            return field.value;
        }
    }

    return std::nullopt;
}

std::optional<double> ReadNumberArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::Number)
    {
        return std::nullopt;
    }

    const double value = arguments[index].numberValue;
    if (!std::isfinite(value))
    {
        return std::nullopt;
    }

    return value;
}

std::optional<std::uint32_t> ReadActorIdArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::ActorId)
    {
        return std::nullopt;
    }

    return arguments[index].actorId;
}

std::optional<std::uint32_t> ReadActorIdOrNumberArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    std::optional<std::uint32_t> actorId = ReadActorIdArgument(arguments, index);
    if (actorId.has_value())
    {
        return actorId;
    }

    return ReadUnsignedNumberArgument<std::uint32_t>(arguments, index);
}

std::optional<std::string> ReadStringArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::String)
    {
        return std::nullopt;
    }

    return arguments[index].stringValue;
}

std::optional<bool> ReadBooleanArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::Boolean)
    {
        return std::nullopt;
    }

    return arguments[index].boolValue;
}

const lua::LuaCallbackTableField* FindTableField(
    const lua::LuaCallbackArgument& table,
    std::string_view                name)
{
    if (table.type != lua::LuaCallbackArgumentType::Table)
    {
        return nullptr;
    }
    for (const lua::LuaCallbackTableField& field : table.tableFields)
    {
        if (field.key == lua::LuaCallbackTableFieldKey::Name && field.name == name)
        {
            return &field;
        }
    }
    return nullptr;
}

const lua::LuaCallbackTableField* FindTableIndex(
    const lua::LuaCallbackArgument& table,
    std::int32_t                    index)
{
    if (table.type != lua::LuaCallbackArgumentType::Table)
    {
        return nullptr;
    }
    for (const lua::LuaCallbackTableField& field : table.tableFields)
    {
        if (field.key == lua::LuaCallbackTableFieldKey::Integer && field.integerKey == index)
        {
            return &field;
        }
    }
    return nullptr;
}

std::optional<lua::LuaCallbackArgument> ReadItemRefArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::ItemRef)
    {
        return std::nullopt;
    }

    return arguments[index];
}

bool ReadNullableStringArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index,
    std::optional<std::string>&                  output)
{
    if (index >= arguments.size())
    {
        return false;
    }

    if (arguments[index].type == lua::LuaCallbackArgumentType::Nil)
    {
        output = std::nullopt;
        return true;
    }

    if (arguments[index].type != lua::LuaCallbackArgumentType::String)
    {
        return false;
    }

    output = arguments[index].stringValue;
    return true;
}

std::optional<CharacterPosition> ReadPositionArguments(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  startIndex)
{
    std::optional<double> x        = ReadNumberArgument(arguments, startIndex);
    std::optional<double> y        = ReadNumberArgument(arguments, startIndex + 1);
    std::optional<double> z        = ReadNumberArgument(arguments, startIndex + 2);
    std::optional<double> rotation = ReadNumberArgument(arguments, startIndex + 3);
    if (!x.has_value() || !y.has_value() || !z.has_value() || !rotation.has_value())
    {
        return std::nullopt;
    }

    return CharacterPosition{ *x, *y, *z, *rotation };
}

[[nodiscard]] MapLuaRuntimeActionArgument MakeRuntimeActionArgument(
    const lua::LuaCallbackArgument& argument)
{
    MapLuaRuntimeActionArgument result;
    switch (argument.type)
    {
        case lua::LuaCallbackArgumentType::Nil:
        case lua::LuaCallbackArgumentType::Table:
            result.type = MapLuaRuntimeActionArgumentType::Nil;
            return result;
        case lua::LuaCallbackArgumentType::ActorId:
            result.type    = MapLuaRuntimeActionArgumentType::ActorId;
            result.actorId = argument.actorId;
            return result;
        case lua::LuaCallbackArgumentType::ItemRef:
            result.type             = MapLuaRuntimeActionArgumentType::ItemRef;
            result.actorId          = argument.actorId;
            result.itemRefUnknown   = argument.itemRefUnknown;
            result.itemRefSlot      = argument.itemRefSlot;
            result.itemRefPackageId = argument.itemRefPackageId;
            return result;
        case lua::LuaCallbackArgumentType::Boolean:
            result.type      = MapLuaRuntimeActionArgumentType::Boolean;
            result.boolValue = argument.boolValue;
            return result;
        case lua::LuaCallbackArgumentType::Number:
            result.type        = MapLuaRuntimeActionArgumentType::Number;
            result.numberValue = argument.numberValue;
            return result;
        case lua::LuaCallbackArgumentType::String:
            result.type        = MapLuaRuntimeActionArgumentType::String;
            result.stringValue = argument.stringValue;
            return result;
    }

    return result;
}

void AppendRuntimeActionParameters(
    MapLuaRuntimeAction&                         action,
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  startIndex)
{
    if (startIndex >= arguments.size())
    {
        return;
    }

    action.luaParams.reserve(arguments.size() - startIndex);
    for (std::size_t index = startIndex; index < arguments.size(); ++index)
    {
        action.luaParams.push_back(MakeRuntimeActionArgument(arguments[index]));
    }
}

std::size_t ReadTargetCharacter(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::uint32_t&                               targetCharacterId)
{
    const std::optional<std::uint32_t> actorId = ReadActorIdArgument(arguments, 0);
    if (!actorId.has_value())
    {
        return 0;
    }
    targetCharacterId = *actorId;
    return 1;
}

} // namespace bahamut::map
