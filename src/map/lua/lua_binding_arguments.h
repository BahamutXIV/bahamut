#pragma once

#include "lua/lua_host.h"

#include "lua_runtime.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace bahamut::map
{

struct CharacterPosition;

// Readers over the arguments and table fields a Lua call recorded. An absent,
// mistyped, fractional or out-of-range value yields nullopt or nullptr.

// True when a whole, finite double lies in the range of T. The upper bound is
// exclusive 2^digits, which a double represents exactly even for 64-bit types.
template <typename T>
[[nodiscard]] inline bool IsIntegerInRange(double value)
{
    constexpr double upperExclusive =
        static_cast<double>(std::numeric_limits<T>::max() / 2 + 1) * 2.0;
    constexpr double lower = std::is_signed_v<T> ? static_cast<double>(std::numeric_limits<T>::min()) : 0.0;
    return std::isfinite(value) && value == std::trunc(value) && value >= lower && value < upperExclusive;
}

[[nodiscard]] std::optional<double> FindNumberField(
    const std::vector<lua::LuaCallbackTableNumberField>& fields,
    std::string_view                                     fieldName);

template <typename T>
[[nodiscard]] std::optional<T> ReadUnsignedNumberArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::Number)
    {
        return std::nullopt;
    }

    const double value = arguments[index].numberValue;
    if (!IsIntegerInRange<T>(value) || value < 0.0)
    {
        return std::nullopt;
    }

    return static_cast<T>(value);
}

template <typename T>
[[nodiscard]] std::optional<std::vector<T>> ReadUnsignedNumberTableArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::Table)
    {
        return std::nullopt;
    }

    std::vector<T> values;
    values.reserve(arguments[index].tableFields.size());
    for (const lua::LuaCallbackTableField& field : arguments[index].tableFields)
    {
        if (field.key != lua::LuaCallbackTableFieldKey::Integer || field.type != lua::LuaCallbackArgumentType::Number)
        {
            return std::nullopt;
        }

        if (!IsIntegerInRange<T>(field.numberValue) || field.numberValue < 0.0)
        {
            return std::nullopt;
        }

        values.push_back(static_cast<T>(field.numberValue));
    }

    return values;
}

template <typename T>
[[nodiscard]] std::optional<T> ReadSignedNumberArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index)
{
    if (index >= arguments.size() || arguments[index].type != lua::LuaCallbackArgumentType::Number)
    {
        return std::nullopt;
    }

    const double value = arguments[index].numberValue;
    if (!IsIntegerInRange<T>(value))
    {
        return std::nullopt;
    }

    return static_cast<T>(value);
}

// The default applies only to an absent or nil argument. A present argument of
// the wrong type, a fraction or an out-of-range value yields nullopt, so the
// decoder rejects the call instead of acting on a silent default.
template <typename T>
[[nodiscard]] std::optional<T> ReadOptionalUnsignedArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index,
    T                                            defaultValue)
{
    if (index >= arguments.size() || arguments[index].type == lua::LuaCallbackArgumentType::Nil)
    {
        return defaultValue;
    }
    return ReadUnsignedNumberArgument<T>(arguments, index);
}

template <typename T>
[[nodiscard]] std::optional<T> ReadOptionalSignedArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index,
    T                                            defaultValue)
{
    if (index >= arguments.size() || arguments[index].type == lua::LuaCallbackArgumentType::Nil)
    {
        return defaultValue;
    }
    return ReadSignedNumberArgument<T>(arguments, index);
}

[[nodiscard]] std::optional<double> ReadNumberArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index);

[[nodiscard]] std::optional<std::uint32_t> ReadActorIdArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index);

[[nodiscard]] std::optional<std::uint32_t> ReadActorIdOrNumberArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index);

// A call recorded against another player starts with that player's actor id.
// Returns the offset of the call's own arguments and sets targetCharacterId,
// which stays zero for a call on the dispatching character.
[[nodiscard]] std::size_t ReadTargetCharacter(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::uint32_t&                               targetCharacterId);

[[nodiscard]] std::optional<std::string> ReadStringArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index);

[[nodiscard]] std::optional<bool> ReadBooleanArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index);

[[nodiscard]] const lua::LuaCallbackTableField* FindTableField(
    const lua::LuaCallbackArgument& table,
    std::string_view                name);

[[nodiscard]] const lua::LuaCallbackTableField* FindTableIndex(
    const lua::LuaCallbackArgument& table,
    std::int32_t                    index);

template <typename T>
[[nodiscard]] std::optional<T> ReadSignedIntegerField(
    const lua::LuaCallbackTableField* field)
{
    if (field == nullptr || field->type != lua::LuaCallbackArgumentType::Number ||
        !IsIntegerInRange<T>(field->numberValue))
    {
        return std::nullopt;
    }
    return static_cast<T>(field->numberValue);
}

template <typename T>
[[nodiscard]] std::optional<T> ReadUnsignedIntegerField(
    const lua::LuaCallbackTableField* field)
{
    if (field == nullptr || field->type != lua::LuaCallbackArgumentType::Number ||
        !IsIntegerInRange<T>(field->numberValue) || field->numberValue < 0.0)
    {
        return std::nullopt;
    }
    return static_cast<T>(field->numberValue);
}

[[nodiscard]] std::optional<lua::LuaCallbackArgument> ReadItemRefArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index);

[[nodiscard]] bool ReadNullableStringArgument(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index,
    std::optional<std::string>&                  output);

[[nodiscard]] std::optional<CharacterPosition> ReadPositionArguments(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  startIndex);

// Converts a recorded Lua argument to its runtime-action form; a nil or table
// argument becomes Nil.
[[nodiscard]] MapLuaRuntimeActionArgument MakeRuntimeActionArgument(
    const lua::LuaCallbackArgument& argument);

// Appends arguments[startIndex..] to action.luaParams.
void AppendRuntimeActionParameters(
    MapLuaRuntimeAction&                         action,
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  startIndex);

} // namespace bahamut::map
