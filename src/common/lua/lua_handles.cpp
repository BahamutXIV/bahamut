#include "lua/lua_handles.h"

#include "lua.hpp"

#include <algorithm>
#include <cmath>
#include <new>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace bahamut::lua
{
namespace
{

struct LuaHandleUserdata
{
    std::shared_ptr<LuaHandleResolverSlot> slot;
    LuaHandleKey                           key;
    std::vector<LuaHandlePathKey>          path;
    std::vector<std::string>               knownMethods;
    std::uint64_t                          identity = 0;
};

constexpr const char* kEntityMetatable = "bahamut.lua.handle.entity";
constexpr const char* kQuestMetatable  = "bahamut.lua.handle.quest";
constexpr const char* kZoneMetatable   = "bahamut.lua.handle.zone";
constexpr const char* kStatusMetatable = "bahamut.lua.handle.status";

[[nodiscard]] int AbsoluteIndex(lua_State* state, int index)
{
    return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(state) + index + 1;
}

[[nodiscard]] bool IsInteger(lua_State* state, int index)
{
    if (lua_isnumber(state, index) == 0)
    {
        return false;
    }
    const lua_Number value = lua_tonumber(state, index);
    return std::isfinite(value) && std::floor(value) == value;
}

[[nodiscard]] LuaHandleUserdata* CheckHandle(lua_State* state, int index)
{
    const int absolute = AbsoluteIndex(state, index);
    for (const char* name : { kEntityMetatable, kQuestMetatable, kZoneMetatable, kStatusMetatable })
    {
        if (luaL_testudata(state, absolute, name) != nullptr)
        {
            return static_cast<LuaHandleUserdata*>(lua_touserdata(state, absolute));
        }
    }
    luaL_argerror(state, index, "expected a bahamut handle");
    return nullptr;
}

[[nodiscard]] std::optional<LuaHandleValue> ResolveRoot(const LuaHandleUserdata& handle)
{
    if (!handle.slot)
    {
        return std::nullopt;
    }
    const std::shared_ptr<const LuaHandleResolver> resolver = handle.slot->Resolver();
    if (!resolver)
    {
        return std::nullopt;
    }
    if (handle.identity != 0)
    {
        const std::optional<std::uint64_t> current = resolver->HandleIdentity(handle.key);
        if (!current.has_value() || *current != handle.identity)
        {
            return std::nullopt;
        }
    }
    switch (handle.key.kind)
    {
        case LuaHandleKind::Entity:
            return resolver->ResolveEntity(handle.key.entity);
        case LuaHandleKind::Quest:
            return resolver->ResolveQuest(handle.key.quest);
        case LuaHandleKind::Zone:
            return resolver->ResolveZone(handle.key.zone);
        case LuaHandleKind::Status:
            return resolver->ResolveStatus(handle.key.status);
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<LuaHandleValue> ResolvePathFromRoot(
    const LuaHandleUserdata& handle,
    const LuaHandleValue&    root)
{
    const LuaHandleValue* current = &root;
    for (const LuaHandlePathKey& field : handle.path)
    {
        const LuaHandleTable* table = current->AsTable();
        if (table == nullptr)
        {
            return std::nullopt;
        }
        const LuaHandleValue* found = nullptr;
        if (const auto* name = std::get_if<std::string>(&field))
        {
            const auto it = table->fields.find(*name);
            if (it != table->fields.end())
            {
                found = &it->second;
            }
        }
        else
        {
            const auto it = table->indexedFields.find(std::get<std::int64_t>(field));
            if (it != table->indexedFields.end())
            {
                found = &it->second;
            }
        }
        if (found == nullptr)
        {
            return std::nullopt;
        }
        current = found;
    }
    return *current;
}

[[nodiscard]] std::optional<LuaHandleValue> ResolvePath(const LuaHandleUserdata& handle)
{
    const std::optional<LuaHandleValue> root = ResolveRoot(handle);
    if (!root.has_value() || root->IsNil())
    {
        return std::nullopt;
    }
    return ResolvePathFromRoot(handle, *root);
}

int LuaHandleIteratorNext(lua_State* state)
{
    const int    valuesIndex = lua_upvalueindex(1);
    const double cursor      = lua_tonumber(state, lua_upvalueindex(2)) + 1.0;
    lua_pushnumber(state, cursor);
    lua_replace(state, lua_upvalueindex(2));
    lua_rawgeti(state, valuesIndex, static_cast<int>(cursor));
    return 1;
}

void PushValue(lua_State* state, const LuaHandleValue& value, const std::shared_ptr<LuaHandleResolverSlot>& slot = {})
{
    if (std::holds_alternative<std::monostate>(value.value))
    {
        lua_pushnil(state);
    }
    else if (const auto* boolean = std::get_if<bool>(&value.value))
    {
        lua_pushboolean(state, *boolean ? 1 : 0);
    }
    else if (const auto* number = std::get_if<double>(&value.value))
    {
        lua_pushnumber(state, *number);
    }
    else if (const auto* string = std::get_if<std::string>(&value.value))
    {
        lua_pushlstring(state, string->data(), string->size());
    }
    else if (const auto* iterator = std::get_if<LuaHandleValue::IteratorPtr>(&value.value))
    {
        lua_createtable(state, static_cast<int>((*iterator)->values.size()), 0);
        int index = 1;
        for (const LuaHandleValue& item : (*iterator)->values)
        {
            PushValue(state, item, slot);
            lua_rawseti(state, -2, index++);
        }
        lua_pushnumber(state, 0.0);
        lua_pushcclosure(state, LuaHandleIteratorNext, 2);
    }
    else if (const auto* table = value.AsTable())
    {
        lua_createtable(state, 0, static_cast<int>(table->fields.size()));
        for (const auto& [name, field] : table->fields)
        {
            lua_pushlstring(state, name.data(), name.size());
            PushValue(state, field, slot);
            lua_settable(state, -3);
        }
        for (const auto& [index, field] : table->indexedFields)
        {
            lua_pushinteger(state, static_cast<lua_Integer>(index));
            PushValue(state, field, slot);
            lua_settable(state, -3);
        }
    }
    else if (const auto* reference = std::get_if<LuaHandleReference>(&value.value))
    {
        PushLuaHandle(state, reference->key, slot);
        LuaHandleUserdata* pushed = CheckHandle(state, -1);
        pushed->path              = reference->path;
        if (reference->identity != 0)
        {
            pushed->identity = reference->identity;
        }
    }
    else
    {
        lua_pushnil(state);
    }
}

void PushLuaHandleValueInternal(lua_State* state, const LuaHandleValue& value, std::shared_ptr<LuaHandleResolverSlot> slot)
{
    PushValue(state, value, std::move(slot));
}

constexpr std::size_t kMaxReadValueDepth = 64;

struct ReadValueContext
{
    std::unordered_set<const void*> activeTables;
    std::size_t                     depth  = 0;
    bool                            failed = false;
};

[[nodiscard]] LuaHandleValue ReadValue(
    lua_State*        state,
    int               index,
    ReadValueContext& context)
{
    const int absoluteIndex = AbsoluteIndex(state, index);
    if (const std::optional<LuaHandleReference> reference =
            ReadLuaHandleReference(state, absoluteIndex))
    {
        return LuaHandleValue::Reference(reference->key, reference->path, reference->identity);
    }
    switch (lua_type(state, absoluteIndex))
    {
        case LUA_TNIL:
            return LuaHandleValue();
        case LUA_TBOOLEAN:
            return LuaHandleValue(lua_toboolean(state, absoluteIndex) != 0);
        case LUA_TNUMBER:
            return LuaHandleValue(static_cast<double>(lua_tonumber(state, absoluteIndex)));
        case LUA_TSTRING:
            return LuaHandleValue(std::string(lua_tostring(state, absoluteIndex)));
        case LUA_TTABLE:
        {
            const void* tableIdentity = lua_topointer(state, absoluteIndex);
            if (context.depth >= kMaxReadValueDepth ||
                !context.activeTables.insert(tableIdentity).second)
            {
                context.failed = true;
                return LuaHandleValue();
            }
            ++context.depth;
            std::map<std::string, LuaHandleValue>  fields;
            std::map<std::int64_t, LuaHandleValue> indexedFields;
            lua_pushnil(state);
            while (lua_next(state, absoluteIndex) != 0)
            {
                if (lua_type(state, -2) == LUA_TSTRING)
                {
                    fields.emplace(lua_tostring(state, -2), ReadValue(state, -1, context));
                }
                else if (lua_type(state, -2) == LUA_TNUMBER && IsInteger(state, -2))
                {
                    indexedFields.emplace(
                        static_cast<std::int64_t>(lua_tointeger(state, -2)),
                        ReadValue(state, -1, context));
                }
                lua_pop(state, 1);
            }
            --context.depth;
            context.activeTables.erase(tableIdentity);
            if (context.failed)
            {
                return LuaHandleValue();
            }
            return LuaHandleValue::Table(std::move(fields), std::move(indexedFields));
        }
        default:
            return LuaHandleValue();
    }
}

LuaHandleValue ReadLuaHandleValueInternal(lua_State* state, int index)
{
    ReadValueContext context;
    return ReadValue(state, index, context);
}

[[nodiscard]] std::optional<std::vector<LuaHandleValue>> CallResolverMethod(
    const LuaHandleUserdata&        handle,
    std::string_view                name,
    std::span<const LuaHandleValue> arguments)
{
    const std::shared_ptr<const LuaHandleResolver> resolver =
        handle.slot ? handle.slot->Resolver() : nullptr;
    if (!resolver)
    {
        return std::nullopt;
    }
    switch (handle.key.kind)
    {
        case LuaHandleKind::Entity:
            return resolver->CallEntityMethodResults(handle.key.entity, name, arguments);
        case LuaHandleKind::Quest:
        {
            const std::optional<LuaHandleValue> value =
                resolver->CallQuestMethod(handle.key.quest, name, arguments);
            return value.has_value()
                       ? std::optional<std::vector<LuaHandleValue>>(
                             std::vector<LuaHandleValue>{ *value })
                       : std::nullopt;
        }
        case LuaHandleKind::Zone:
        {
            const std::optional<LuaHandleValue> value =
                resolver->CallZoneMethod(handle.key.zone, name, arguments);
            return value.has_value()
                       ? std::optional<std::vector<LuaHandleValue>>(
                             std::vector<LuaHandleValue>{ *value })
                       : std::nullopt;
        }
        case LuaHandleKind::Status:
        {
            const std::optional<LuaHandleValue> value =
                resolver->CallStatusMethod(handle.key.status, name, arguments);
            return value.has_value()
                       ? std::optional<std::vector<LuaHandleValue>>(
                             std::vector<LuaHandleValue>{ *value })
                       : std::nullopt;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::string HandleIdentity(const LuaHandleUserdata& handle)
{
    std::string result = LuaHandleKindName(handle.key.kind);
    result.push_back('(');
    switch (handle.key.kind)
    {
        case LuaHandleKind::Entity:
            result += std::to_string(handle.key.entity.actorId);
            break;
        case LuaHandleKind::Quest:
            result += std::to_string(handle.key.quest.characterId);
            result.push_back(',');
            result += std::to_string(handle.key.quest.questId);
            break;
        case LuaHandleKind::Zone:
            result += std::to_string(handle.key.zone.zoneId);
            result.push_back(',');
            result += std::to_string(handle.key.zone.instanceId);
            break;
        case LuaHandleKind::Status:
            result += std::to_string(handle.key.status.ownerActorId);
            result.push_back(',');
            result += std::to_string(handle.key.status.statusEffectId);
            break;
    }
    result.push_back(')');
    return result;
}

// A handle field the resolver does not own may be a method the script tier
// declares for that handle kind. The closure runs in Lua with the handle as
// self, so the behavior behind such a method never leaves the script tier.
[[nodiscard]] bool PushScriptHandleMethod(lua_State* state, LuaHandleKind kind, const char* field)
{
    lua_getglobal(state, "bahamut");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return false;
    }
    lua_getfield(state, -1, "handleMethods");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 2);
        return false;
    }
    lua_getfield(state, -1, LuaHandleKindName(kind));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 3);
        return false;
    }
    lua_getfield(state, -1, field);
    if (lua_isfunction(state, -1) == 0)
    {
        lua_pop(state, 4);
        return false;
    }
    lua_insert(state, -4);
    lua_pop(state, 3);
    return true;
}

// The Lua runtime may unwind past destructors when it raises, so handlers do
// all C++ work in an inner function and return what the thin outer
// lua_CFunction, which owns no destructors, must raise.
struct HandleOutcome
{
    int  results      = 0;
    int  badStringArg = 0;
    bool raise        = false;

    HandleOutcome(int count)
    : results(count)
    {
    }

    [[nodiscard]] static HandleOutcome Raised()
    {
        HandleOutcome outcome(0);
        outcome.raise = true;
        return outcome;
    }

    [[nodiscard]] static HandleOutcome BadStringArg(int index)
    {
        HandleOutcome outcome(0);
        outcome.badStringArg = index;
        return outcome;
    }
};

[[nodiscard]] int FinishHandleCall(lua_State* state, HandleOutcome outcome)
{
    if (outcome.badStringArg != 0)
    {
        // Re-running the check raises the identical argument error.
        static_cast<void>(luaL_checkstring(state, outcome.badStringArg));
        return 0;
    }
    return outcome.raise ? lua_error(state) : outcome.results;
}

// Pushes the message with the position prefix luaL_error would add.
void PushPositionedMessage(lua_State* state, const std::string& message)
{
    luaL_where(state, 1);
    lua_pushlstring(state, message.data(), message.size());
    lua_concat(state, 2);
}

void PushStaleError(lua_State* state, const LuaHandleUserdata& handle, const char* method = nullptr)
{
    lua_newtable(state);
    lua_pushliteral(state, "stale_handle");
    lua_setfield(state, -2, "kind");
    lua_pushliteral(state, "LUA_HANDLE_STALE");
    lua_setfield(state, -2, "code");
    const std::string identity = HandleIdentity(handle);
    const std::string message  = method == nullptr
                                     ? "stale " + identity + " handle"
                                     : "stale " + identity + " handle method " + method;
    lua_pushlstring(state, message.data(), message.size());
    lua_setfield(state, -2, "message");
}

void PushInvalidArgumentsError(
    lua_State*               state,
    const LuaHandleUserdata& handle,
    std::string_view         method)
{
    lua_newtable(state);
    lua_pushliteral(state, "invalid_arguments");
    lua_setfield(state, -2, "kind");
    lua_pushliteral(state, "LUA_HANDLE_ARGUMENT");
    lua_setfield(state, -2, "code");
    const std::string message =
        "invalid arguments for live " + HandleIdentity(handle) +
        " handle method " + std::string(method);
    lua_pushlstring(state, message.data(), message.size());
    lua_setfield(state, -2, "message");
}

HandleOutcome HandleMethodImpl(lua_State* state)
{
    LuaHandleUserdata*                  handle = CheckHandle(state, lua_upvalueindex(1));
    const char*                         method = lua_tostring(state, lua_upvalueindex(2));
    const std::string_view              methodName(method != nullptr ? method : "");
    const std::optional<LuaHandleValue> value = ResolvePath(*handle);
    const bool                          valid = value.has_value() && !value->IsNil();

    if (methodName == "isValid")
    {
        lua_pushboolean(state, valid ? 1 : 0);
        return 1;
    }
    if (methodName == "id")
    {
        if (!valid)
        {
            PushStaleError(state, *handle, method);
            return HandleOutcome::Raised();
        }
        switch (handle->key.kind)
        {
            case LuaHandleKind::Entity:
                lua_pushinteger(state, static_cast<lua_Integer>(handle->key.entity.actorId));
                break;
            case LuaHandleKind::Quest:
                lua_pushinteger(state, static_cast<lua_Integer>(handle->key.quest.questId));
                break;
            case LuaHandleKind::Zone:
                lua_pushinteger(state, static_cast<lua_Integer>(handle->key.zone.zoneId));
                break;
            case LuaHandleKind::Status:
                lua_pushinteger(state, static_cast<lua_Integer>(handle->key.status.statusEffectId));
                break;
        }
        return 1;
    }
    if (!valid)
    {
        PushStaleError(state, *handle, method);
        return HandleOutcome::Raised();
    }
    if (methodName == "get")
    {
        const int   fieldIndex = lua_rawequal(state, 1, lua_upvalueindex(1)) != 0 ? 2 : 1;
        const char* field      = lua_tostring(state, fieldIndex);
        if (field == nullptr)
        {
            return HandleOutcome::BadStringArg(fieldIndex);
        }
        const LuaHandleTable* table       = value->AsTable();
        const LuaHandleValue* nestedValue = nullptr;
        if (table != nullptr)
        {
            const auto found = table->fields.find(field);
            nestedValue      = found == table->fields.end() ? nullptr : &found->second;
        }
        if (nestedValue == nullptr || nestedValue->IsNil())
        {
            lua_pushnil(state);
            return 1;
        }
        LuaHandleUserdata nested = *handle;
        nested.path.emplace_back(field);
        if (nestedValue->AsTable() != nullptr)
        {
            // Preserve dynamic resolution for nested proxies, rather than
            // freezing a table returned by the previous resolver generation.
            LuaHandleRuntime* runtime = nullptr;
            lua_getfield(state, LUA_REGISTRYINDEX, "bahamut.lua.handle.runtime");
            if (lua_islightuserdata(state, -1) != 0)
            {
                runtime = static_cast<LuaHandleRuntime*>(lua_touserdata(state, -1));
            }
            lua_pop(state, 1);
            if (runtime == nullptr)
            {
                lua_pushnil(state);
                return 1;
            }
            runtime->PushHandle(state, nested.key, nested.slot);
            LuaHandleUserdata* pushed = CheckHandle(state, -1);
            pushed->path              = std::move(nested.path);
            pushed->knownMethods      = nested.knownMethods;
            return 1;
        }
        PushValue(state, *nestedValue, handle->slot);
        return 1;
    }
    const LuaHandleTable*  table      = value->AsTable();
    const LuaHandleMethod* descriptor = nullptr;
    if (table != nullptr)
    {
        const auto methodEntry = table->fields.find(std::string(methodName));
        if (methodEntry != table->fields.end())
        {
            descriptor = std::get_if<LuaHandleMethod>(&methodEntry->second.value);
        }
    }
    if (descriptor == nullptr)
    {
        PushPositionedMessage(state, "unknown " + HandleIdentity(*handle) + " handle method");
        return HandleOutcome::Raised();
    }
    std::vector<LuaHandleValue> arguments;
    ReadValueContext            readContext;
    const int                   firstArgument = lua_rawequal(state, 1, lua_upvalueindex(1)) != 0 ? 2 : 1;
    for (int index = firstArgument; index <= lua_gettop(state); ++index)
    {
        arguments.push_back(ReadValue(state, index, readContext));
    }
    if (readContext.failed)
    {
        PushPositionedMessage(state, "Lua handle argument table is cyclic or too deep");
        return HandleOutcome::Raised();
    }
    const std::optional<std::vector<LuaHandleValue>> results =
        CallResolverMethod(*handle, descriptor->name, arguments);
    if (!results.has_value())
    {
        const std::optional<LuaHandleValue> current = ResolvePath(*handle);
        if (current.has_value() && !current->IsNil())
        {
            PushInvalidArgumentsError(state, *handle, descriptor->name);
        }
        else
        {
            PushStaleError(state, *handle, descriptor->name.c_str());
        }
        return HandleOutcome::Raised();
    }
    for (const LuaHandleValue& result : *results)
    {
        PushValue(state, result, handle->slot);
    }
    return static_cast<int>(results->size());
}

int HandleMethod(lua_State* state)
{
    return FinishHandleCall(state, HandleMethodImpl(state));
}

int HandleIndex(lua_State* state)
{
    LuaHandleUserdata* handle     = CheckHandle(state, 1);
    const bool         numericKey = lua_type(state, 2) == LUA_TNUMBER;
    const char*        field      = lua_tostring(state, 2);
    if (field == nullptr && lua_type(state, 2) != LUA_TNUMBER)
    {
        lua_pushnil(state);
        return 1;
    }
    if (!numericKey &&
        (std::string_view(field) == "isValid" || std::string_view(field) == "id" ||
         std::string_view(field) == "get"))
    {
        lua_pushvalue(state, 1);
        lua_pushstring(state, field);
        lua_pushcclosure(state, HandleMethod, 2);
        return 1;
    }

    const std::optional<LuaHandleValue> rootValue = ResolveRoot(*handle);
    if (!rootValue.has_value() || rootValue->IsNil())
    {
        const std::shared_ptr<const LuaHandleResolver> resolver =
            handle->slot ? handle->slot->Resolver() : nullptr;
        if (!numericKey &&
            (std::find(handle->knownMethods.begin(), handle->knownMethods.end(), field) !=
                 handle->knownMethods.end() ||
             (resolver && resolver->HasMethod(handle->key, field))))
        {
            lua_pushvalue(state, 1);
            lua_pushstring(state, field);
            lua_pushcclosure(state, HandleMethod, 2);
            return 1;
        }
        // A script method still resolves on a dead handle, so the call fails
        // inside that method exactly as it does through the definition.
        if (!numericKey && PushScriptHandleMethod(state, handle->key.kind, field))
        {
            return 1;
        }
        lua_pushnil(state);
        return 1;
    }
    const std::optional<LuaHandleValue> currentValue =
        ResolvePathFromRoot(*handle, *rootValue);
    if (!currentValue.has_value() || currentValue->IsNil())
    {
        if (!numericKey && PushScriptHandleMethod(state, handle->key.kind, field))
        {
            return 1;
        }
        lua_pushnil(state);
        return 1;
    }
    const LuaHandleTable* table = currentValue->AsTable();
    const LuaHandleValue* value = nullptr;
    if (table != nullptr && numericKey)
    {
        const auto found = table->indexedFields.find(lua_tointeger(state, 2));
        value            = found == table->indexedFields.end() ? nullptr : &found->second;
    }
    else if (table != nullptr)
    {
        const auto found = table->fields.find(field);
        value            = found == table->fields.end() ? nullptr : &found->second;
    }
    if (value == nullptr || value->IsNil())
    {
        if (!numericKey && PushScriptHandleMethod(state, handle->key.kind, field))
        {
            return 1;
        }
        lua_pushnil(state);
        return 1;
    }
    if (std::holds_alternative<LuaHandleMethod>(value->value))
    {
        if (std::find(handle->knownMethods.begin(), handle->knownMethods.end(), field) ==
            handle->knownMethods.end())
        {
            handle->knownMethods.emplace_back(field);
        }
        lua_pushvalue(state, 1);
        lua_pushstring(state, field);
        lua_pushcclosure(state, HandleMethod, 2);
        return 1;
    }
    if (value->AsTable() != nullptr)
    {
        LuaHandleUserdata nested = *handle;
        if (numericKey)
        {
            nested.path.emplace_back(static_cast<std::int64_t>(lua_tointeger(state, 2)));
        }
        else
        {
            nested.path.emplace_back(std::string(field));
        }
        LuaHandleRuntime* runtime = nullptr;
        lua_getfield(state, LUA_REGISTRYINDEX, "bahamut.lua.handle.runtime");
        if (lua_islightuserdata(state, -1) != 0)
        {
            runtime = static_cast<LuaHandleRuntime*>(lua_touserdata(state, -1));
        }
        lua_pop(state, 1);
        if (runtime != nullptr)
        {
            runtime->PushHandle(state, nested.key, nested.slot);
            LuaHandleUserdata* pushed = CheckHandle(state, -1);
            pushed->path              = std::move(nested.path);
            pushed->knownMethods      = nested.knownMethods;
            return 1;
        }
    }
    PushValue(state, *value, handle->slot);
    return 1;
}

HandleOutcome HandleNewIndexImpl(lua_State* state)
{
    LuaHandleUserdata*                  handle = CheckHandle(state, 1);
    const std::optional<LuaHandleValue> root   = ResolvePath(*handle);
    if (!root.has_value() || root->IsNil())
    {
        PushStaleError(state, *handle);
        return HandleOutcome::Raised();
    }
    ReadValueContext     readContext;
    const LuaHandleValue value = ReadValue(state, 3, readContext);
    if (readContext.failed)
    {
        PushPositionedMessage(state, "Lua handle argument table is cyclic or too deep");
        return HandleOutcome::Raised();
    }
    const std::shared_ptr<const LuaHandleResolver> resolver =
        handle->slot ? handle->slot->Resolver() : nullptr;
    const char* field = lua_tostring(state, 2);
    if (field == nullptr)
    {
        return HandleOutcome::BadStringArg(2);
    }
    if (resolver != nullptr && resolver->SetField(handle->key, handle->path, field, value))
    {
        return 0;
    }
    PushPositionedMessage(state, HandleIdentity(*handle) + " handle payload is immutable");
    return HandleOutcome::Raised();
}

int HandleNewIndex(lua_State* state)
{
    return FinishHandleCall(state, HandleNewIndexImpl(state));
}

int HandleGc(lua_State* state)
{
    LuaHandleUserdata* handle = static_cast<LuaHandleUserdata*>(lua_touserdata(state, 1));
    if (handle != nullptr)
    {
        handle->~LuaHandleUserdata();
    }
    return 0;
}

void InstallMetatable(lua_State* state, const char* name)
{
    if (luaL_newmetatable(state, name) != 0)
    {
        lua_pushcfunction(state, HandleIndex);
        lua_setfield(state, -2, "__index");
        lua_pushcfunction(state, HandleNewIndex);
        lua_setfield(state, -2, "__newindex");
        lua_pushcfunction(state, HandleGc);
        lua_setfield(state, -2, "__gc");
    }
    lua_pop(state, 1);
}

} // namespace

void PushLuaHandleValue(lua_State* state, const LuaHandleValue& value, std::shared_ptr<LuaHandleResolverSlot> slot)
{
    PushValue(state, value, std::move(slot));
}

LuaHandleValue ReadLuaHandleValue(lua_State* state, int index)
{
    ReadValueContext context;
    return ReadValue(state, index, context);
}

LuaHandleValue::LuaHandleValue(LuaHandleTable table)
: value(std::make_shared<const LuaHandleTable>(std::move(table)))
{
}

LuaHandleValue LuaHandleValue::Table(std::map<std::string, LuaHandleValue> fields)
{
    LuaHandleTable table;
    table.fields = std::move(fields);
    return LuaHandleValue(std::move(table));
}

LuaHandleValue LuaHandleValue::Table(
    std::map<std::string, LuaHandleValue>  fields,
    std::map<std::int64_t, LuaHandleValue> indexedFields)
{
    LuaHandleTable table;
    table.fields        = std::move(fields);
    table.indexedFields = std::move(indexedFields);
    return LuaHandleValue(std::move(table));
}

LuaHandleValue LuaHandleValue::Method(std::string name)
{
    LuaHandleValue result;
    result.value = LuaHandleMethod{ std::move(name) };
    return result;
}

LuaHandleValue LuaHandleValue::Iterator(std::vector<LuaHandleValue> values)
{
    LuaHandleValue result;
    auto           iterator = std::make_shared<LuaHandleIterator>();
    iterator->values        = std::move(values);
    result.value            = std::move(iterator);
    return result;
}

LuaHandleValue LuaHandleValue::Reference(LuaHandleKey key)
{
    LuaHandleValue result;
    result.value = LuaHandleReference{ key, {}, 0 };
    return result;
}

LuaHandleValue LuaHandleValue::Reference(LuaHandleKey key, std::vector<LuaHandlePathKey> path)
{
    LuaHandleValue result;
    result.value = LuaHandleReference{ key, std::move(path), 0 };
    return result;
}

LuaHandleValue LuaHandleValue::Reference(
    LuaHandleKey                  key,
    std::vector<LuaHandlePathKey> path,
    std::uint64_t                 identity)
{
    LuaHandleValue result;
    result.value = LuaHandleReference{ key, std::move(path), identity };
    return result;
}

bool LuaHandleValue::IsNil() const
{
    return std::holds_alternative<std::monostate>(value);
}

const LuaHandleTable* LuaHandleValue::AsTable() const
{
    const auto* table = std::get_if<TablePtr>(&value);
    return table != nullptr && *table != nullptr ? table->get() : nullptr;
}

LuaHandleResolverSlot::LuaHandleResolverSlot(std::shared_ptr<const LuaHandleResolver> resolver)
: resolver_(std::move(resolver))
{
}

void LuaHandleResolverSlot::SetResolver(std::shared_ptr<const LuaHandleResolver> resolver)
{
    resolver_ = std::move(resolver);
}

std::shared_ptr<const LuaHandleResolver> LuaHandleResolverSlot::Resolver() const
{
    return resolver_;
}

struct LuaHandleRuntime::Impl
{
    lua_State*                             state = nullptr;
    std::shared_ptr<LuaHandleResolverSlot> globalSlot =
        std::make_shared<LuaHandleResolverSlot>();
    std::shared_ptr<LuaHandleResolverSlot>                     activeSlot;
    std::unordered_map<std::uint64_t, LuaHandleCoroutineState> coroutines;
};

LuaHandleRuntime::~LuaHandleRuntime() = default;

LuaHandleRuntime::LuaHandleRuntime()
: impl_(std::make_unique<Impl>())
{
}

const char* LuaHandleKindName(LuaHandleKind kind)
{
    switch (kind)
    {
        case LuaHandleKind::Entity:
            return "entity";
        case LuaHandleKind::Quest:
            return "quest";
        case LuaHandleKind::Zone:
            return "zone";
        case LuaHandleKind::Status:
            return "status";
    }
    return "handle";
}

void LuaHandleRuntime::Install(lua_State* state)
{
    impl_->state = state;
    InstallMetatable(state, kEntityMetatable);
    InstallMetatable(state, kQuestMetatable);
    InstallMetatable(state, kZoneMetatable);
    InstallMetatable(state, kStatusMetatable);
    lua_pushlightuserdata(state, this);
    lua_setfield(state, LUA_REGISTRYINDEX, "bahamut.lua.handle.runtime");
}

void LuaHandleRuntime::SetResolver(std::shared_ptr<const LuaHandleResolver> resolver)
{
    impl_->globalSlot->SetResolver(resolver);
}

std::shared_ptr<const LuaHandleResolver> LuaHandleRuntime::Resolver() const
{
    return impl_->globalSlot->Resolver();
}

std::shared_ptr<LuaHandleResolverSlot> LuaHandleRuntime::CreateResolverSlot()
{
    return std::make_shared<LuaHandleResolverSlot>(impl_->globalSlot->Resolver());
}

void LuaHandleRuntime::SetActiveResolverSlot(std::shared_ptr<LuaHandleResolverSlot> slot)
{
    impl_->activeSlot = std::move(slot);
}

std::shared_ptr<LuaHandleResolverSlot> LuaHandleRuntime::ActiveResolverSlot() const
{
    return impl_->activeSlot;
}

void LuaHandleRuntime::PushHandle(lua_State* state, LuaHandleKey key, std::shared_ptr<LuaHandleResolverSlot> slot)
{
    if (!slot)
    {
        slot = impl_->globalSlot;
    }
    const std::shared_ptr<const LuaHandleResolver> resolver = slot->Resolver();
    const std::uint64_t                            identity = resolver != nullptr
                                                                  ? resolver->HandleIdentity(key).value_or(0)
                                                                  : 0;
    auto*                                          userdata = static_cast<LuaHandleUserdata*>(lua_newuserdata(state, sizeof(LuaHandleUserdata)));
    new (userdata) LuaHandleUserdata{ std::move(slot), key, {}, {}, identity };
    const char* metatable = kEntityMetatable;
    switch (key.kind)
    {
        case LuaHandleKind::Entity:
            metatable = kEntityMetatable;
            break;
        case LuaHandleKind::Quest:
            metatable = kQuestMetatable;
            break;
        case LuaHandleKind::Zone:
            metatable = kZoneMetatable;
            break;
        case LuaHandleKind::Status:
            metatable = kStatusMetatable;
            break;
    }
    luaL_getmetatable(state, metatable);
    lua_setmetatable(state, -2);
}

void PushLuaHandle(lua_State* state, LuaHandleKey key, std::shared_ptr<LuaHandleResolverSlot> slot)
{
    lua_getfield(state, LUA_REGISTRYINDEX, "bahamut.lua.handle.runtime");
    auto* runtime = lua_islightuserdata(state, -1) != 0
                        ? static_cast<LuaHandleRuntime*>(lua_touserdata(state, -1))
                        : nullptr;
    lua_pop(state, 1);
    if (runtime == nullptr)
    {
        lua_pushnil(state);
        return;
    }
    runtime->PushHandle(state, key, std::move(slot));
}

void PushLuaHandleReference(lua_State* state, LuaHandleReference reference, std::shared_ptr<LuaHandleResolverSlot> slot)
{
    PushLuaHandle(state, reference.key, std::move(slot));
    LuaHandleUserdata* handle = CheckHandle(state, -1);
    handle->path              = std::move(reference.path);
    if (reference.identity != 0)
    {
        handle->identity = reference.identity;
    }
}

std::optional<LuaHandleReference> ReadLuaHandleReference(lua_State* state, int index)
{
    LuaHandleUserdata* handle = nullptr;
    for (const char* name : { kEntityMetatable, kQuestMetatable, kZoneMetatable, kStatusMetatable })
    {
        if (luaL_testudata(state, index, name) != nullptr)
        {
            handle = static_cast<LuaHandleUserdata*>(lua_touserdata(state, index));
            break;
        }
    }
    if (handle == nullptr)
    {
        return std::nullopt;
    }
    return LuaHandleReference{ handle->key, handle->path, handle->identity };
}

void LuaHandleRuntime::RegisterCoroutine(std::uint64_t                          id,
                                         std::shared_ptr<LuaHandleResolverSlot> slot,
                                         LuaCoroutineOwnership                  ownership)
{
    impl_->coroutines[id] = { std::move(slot), ownership };
}

bool LuaHandleRuntime::SetCoroutineOwnership(std::uint64_t id, LuaCoroutineOwnership ownership)
{
    const auto found = impl_->coroutines.find(id);
    if (found == impl_->coroutines.end())
    {
        return false;
    }
    found->second.ownership = ownership;
    return true;
}

bool LuaHandleRuntime::SetCoroutineResolver(
    std::uint64_t                            id,
    std::shared_ptr<const LuaHandleResolver> resolver)
{
    const auto found = impl_->coroutines.find(id);
    if (found == impl_->coroutines.end() || !found->second.resolverSlot)
    {
        return false;
    }
    found->second.resolverSlot->SetResolver(std::move(resolver));
    return true;
}

void LuaHandleRuntime::UnregisterCoroutine(std::uint64_t id)
{
    impl_->coroutines.erase(id);
}

std::optional<LuaHandleCoroutineState> LuaHandleRuntime::Coroutine(std::uint64_t id) const
{
    const auto found = impl_->coroutines.find(id);
    return found == impl_->coroutines.end()
               ? std::nullopt
               : std::optional<LuaHandleCoroutineState>(found->second);
}

bool LuaHandleRuntime::ValidateResume(std::uint64_t                id,
                                      const LuaCoroutineOwnership* owner,
                                      std::uint64_t                currentGeneration,
                                      std::string&                 message) const
{
    const std::optional<LuaHandleCoroutineState> state = Coroutine(id);
    if (!state.has_value())
    {
        message = "Lua coroutine is missing";
        return false;
    }
    if (owner != nullptr && *owner != state->ownership)
    {
        message = "Lua coroutine ownership mismatch";
        return false;
    }
    if (currentGeneration != 0 && state->ownership.scriptGeneration != 0 &&
        state->ownership.scriptGeneration < currentGeneration)
    {
        message = "Lua coroutine belongs to a prior script generation";
        return false;
    }
    return true;
}

std::size_t LuaHandleRuntime::CancelCoroutinesBeforeGeneration(
    std::uint64_t                                               generation,
    const std::function<void(std::uint64_t, std::string_view)>& callback)
{
    std::vector<std::uint64_t> cancelled;
    for (const auto& [id, state] : impl_->coroutines)
    {
        if (state.ownership.scriptGeneration != 0 && state.ownership.scriptGeneration < generation)
        {
            cancelled.push_back(id);
        }
    }
    for (const std::uint64_t id : cancelled)
    {
        impl_->coroutines.erase(id);
        if (callback)
        {
            callback(id, "Lua coroutine cancelled by script reload");
        }
    }
    return cancelled.size();
}

} // namespace bahamut::lua
