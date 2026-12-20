#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "lua/lua_host.h"

#include "lua.hpp"

#include <sol/sol.hpp>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace
{

using namespace bahamut::lua;

class LuaHandleResolverCallbacks final : public LuaHandleResolver
{
public:
    using ResolveEntityFn = std::function<std::optional<LuaHandleValue>(LuaEntityKey)>;
    using ResolveQuestFn  = std::function<std::optional<LuaHandleValue>(LuaQuestKey)>;
    using ResolveZoneFn   = std::function<std::optional<LuaHandleValue>(LuaZoneKey)>;
    using ResolveStatusFn = std::function<std::optional<LuaHandleValue>(LuaStatusKey)>;
    using CallMethodFn    = std::function<std::optional<LuaHandleValue>(
        LuaHandleKey, std::string_view, std::span<const LuaHandleValue>)>;

    ResolveEntityFn                                           resolveEntityCallback;
    ResolveQuestFn                                            resolveQuestCallback;
    ResolveZoneFn                                             resolveZoneCallback;
    ResolveStatusFn                                           resolveStatusCallback;
    CallMethodFn                                              callMethodCallback;
    std::function<std::optional<std::uint64_t>(LuaHandleKey)> handleIdentityCallback;
    std::function<std::optional<LuaHandleValue>(
        std::string_view, std::span<const LuaHandleValue>)>
        callGlobalMethodCallback;

    [[nodiscard]] std::optional<LuaHandleValue> ResolveEntity(LuaEntityKey key) const override
    {
        return resolveEntityCallback ? resolveEntityCallback(key) : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> ResolveQuest(LuaQuestKey key) const override
    {
        return resolveQuestCallback ? resolveQuestCallback(key) : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> ResolveZone(LuaZoneKey key) const override
    {
        return resolveZoneCallback ? resolveZoneCallback(key) : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> ResolveStatus(LuaStatusKey key) const override
    {
        return resolveStatusCallback ? resolveStatusCallback(key) : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> CallEntityMethod(
        LuaEntityKey key, std::string_view name, std::span<const LuaHandleValue> arguments) const override
    {
        return callMethodCallback
                   ? callMethodCallback(LuaHandleKey::Entity(key), name, arguments)
                   : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> CallQuestMethod(
        LuaQuestKey key, std::string_view name, std::span<const LuaHandleValue> arguments) const override
    {
        return callMethodCallback
                   ? callMethodCallback(LuaHandleKey::Quest(key), name, arguments)
                   : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> CallZoneMethod(
        LuaZoneKey key, std::string_view name, std::span<const LuaHandleValue> arguments) const override
    {
        return callMethodCallback
                   ? callMethodCallback(LuaHandleKey::Zone(key), name, arguments)
                   : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> CallStatusMethod(
        LuaStatusKey key, std::string_view name, std::span<const LuaHandleValue> arguments) const override
    {
        return callMethodCallback
                   ? callMethodCallback(LuaHandleKey::Status(key), name, arguments)
                   : std::nullopt;
    }

    [[nodiscard]] std::optional<std::uint64_t> HandleIdentity(
        LuaHandleKey key) const override
    {
        return handleIdentityCallback ? handleIdentityCallback(key) : std::nullopt;
    }

    [[nodiscard]] std::optional<LuaHandleValue> CallGlobalMethod(
        std::string_view name, std::span<const LuaHandleValue> arguments) const override
    {
        return callGlobalMethodCallback ? callGlobalMethodCallback(name, arguments)
                                        : std::nullopt;
    }
};

std::shared_ptr<LuaHandleResolverCallbacks> Resolver(double hp)
{
    auto resolver                   = std::make_shared<LuaHandleResolverCallbacks>();
    resolver->resolveEntityCallback = [hp](LuaEntityKey key) -> std::optional<LuaHandleValue>
    {
        if (key.actorId != 7)
        {
            return std::nullopt;
        }
        return LuaHandleValue::Table({ { "hp", LuaHandleValue(hp) },
                                       { "nested", LuaHandleValue::Table({ { "value", LuaHandleValue(hp + 1) } }) },
                                       { "getHP", LuaHandleValue::Method("getHP") } });
    };
    resolver->callMethodCallback = [hp](LuaHandleKey key, std::string_view name, std::span<const LuaHandleValue>)
        -> std::optional<LuaHandleValue>
    {
        if (key.kind == LuaHandleKind::Entity && key.entity.actorId == 7 && name == "getHP")
        {
            return LuaHandleValue(hp);
        }
        return std::nullopt;
    };
    return resolver;
}

std::shared_ptr<LuaHandleResolverCallbacks> ValueResolver(
    std::uint64_t actorId,
    double        value)
{
    auto resolver                   = std::make_shared<LuaHandleResolverCallbacks>();
    resolver->resolveEntityCallback = [actorId, value](LuaEntityKey key)
        -> std::optional<LuaHandleValue>
    {
        if (key.actorId != actorId)
        {
            return std::nullopt;
        }
        return LuaHandleValue::Table({ { "value", LuaHandleValue(value) } });
    };
    resolver->callGlobalMethodCallback = [actorId](
                                             std::string_view                name,
                                             std::span<const LuaHandleValue> arguments) -> std::optional<LuaHandleValue>
    {
        if (name == "resolveGlobal" && arguments.empty())
        {
            return LuaHandleValue::Reference(
                LuaHandleKey::Entity(LuaEntityKey{ actorId }));
        }
        return std::nullopt;
    };
    return resolver;
}

std::shared_ptr<LuaHandleResolverCallbacks> IdentityResolver(
    double        value,
    std::uint64_t identity)
{
    auto resolver                    = ValueResolver(7, value);
    resolver->handleIdentityCallback = [identity](LuaHandleKey key)
        -> std::optional<std::uint64_t>
    {
        return key == LuaHandleKey::Entity(LuaEntityKey{ 7 })
                   ? std::optional<std::uint64_t>(identity)
                   : std::nullopt;
    };
    return resolver;
}

std::shared_ptr<LuaHandleResolverCallbacks> FourKindResolver(
    std::optional<double> entityValue,
    std::optional<double> questValue,
    std::optional<double> zoneValue,
    std::optional<double> statusValue)
{
    auto resolver                   = std::make_shared<LuaHandleResolverCallbacks>();
    resolver->resolveEntityCallback = [entityValue](LuaEntityKey key)
        -> std::optional<LuaHandleValue>
    {
        if (key.actorId != 7 || !entityValue.has_value())
        {
            return std::nullopt;
        }
        return LuaHandleValue::Table({ { "value", LuaHandleValue(*entityValue) } });
    };
    resolver->resolveQuestCallback = [questValue](LuaQuestKey key)
        -> std::optional<LuaHandleValue>
    {
        if (key.characterId != 11 || key.questId != 8 || !questValue.has_value())
        {
            return std::nullopt;
        }
        return LuaHandleValue::Table({ { "value", LuaHandleValue(*questValue) } });
    };
    resolver->resolveZoneCallback = [zoneValue](LuaZoneKey key)
        -> std::optional<LuaHandleValue>
    {
        if (key.zoneId != 9 || key.instanceId != 10 || !zoneValue.has_value())
        {
            return std::nullopt;
        }
        return LuaHandleValue::Table({ { "value", LuaHandleValue(*zoneValue) } });
    };
    resolver->resolveStatusCallback = [statusValue](LuaStatusKey key)
        -> std::optional<LuaHandleValue>
    {
        if (key.ownerActorId != 7 || key.statusEffectId != 10 || !statusValue.has_value())
        {
            return std::nullopt;
        }
        return LuaHandleValue::Table({ { "value", LuaHandleValue(*statusValue) } });
    };
    return resolver;
}

TEST_CASE("Lua handles resolve dynamically and report a stale typed handle", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    static_cast<void>(host.PreloadGlobalScript());
    host.SetHandleResolver(Resolver(10));
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Entity(LuaEntityKey{ 7 }));
    lua_setglobal(host.RawState(), "held");

    const char* source =
        "return held.hp, held.nested.value, held:getHP(), held:isValid()";
    if (luaL_dostring(host.RawState(), source) != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "dynamic typed handle access should execute");
    }
    const bool valuesOk = lua_tonumber(host.RawState(), -4) == 10.0 &&
                          lua_tonumber(host.RawState(), -3) == 11.0 &&
                          lua_tonumber(host.RawState(), -2) == 10.0 &&
                          lua_toboolean(host.RawState(), -1) != 0;
    lua_settop(host.RawState(), 0);
    host.SetHandleResolver(std::make_shared<LuaHandleResolverCallbacks>());
    if (luaL_dostring(host.RawState(),
                      "local ok,e=pcall(function() return held:getHP() end); "
                      "return ok,e.kind,e.code,held.missing,held:isValid()") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "stale typed handle access should execute through pcall");
    }
    const bool staleOk = lua_toboolean(host.RawState(), -5) == 0 &&
                         std::string(lua_tostring(host.RawState(), -4)) == "stale_handle" &&
                         std::string(lua_tostring(host.RawState(), -3)) == "LUA_HANDLE_STALE" &&
                         lua_isnil(host.RawState(), -2) && lua_toboolean(host.RawState(), -1) == 0;
    lua_settop(host.RawState(), 0);
    BAHAMUT_REQUIRE((valuesOk && staleOk), "typed handle should dynamically resolve and report stale errors");
}

TEST_CASE("Lua live handle rejected call is not classified as stale", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    auto    resolver             = Resolver(10);
    resolver->callMethodCallback = [](
                                       LuaHandleKey,
                                       std::string_view,
                                       std::span<const LuaHandleValue>)
        -> std::optional<LuaHandleValue>
    {
        return std::nullopt;
    };
    host.SetHandleResolver(std::move(resolver));
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Entity(LuaEntityKey{ 7 }));
    lua_setglobal(host.RawState(), "held");

    if (luaL_dostring(
            host.RawState(),
            "local ok,e=pcall(function() return held:getHP('bad') end); "
            "return ok,e.kind,e.code,held:isValid()") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "live rejected handle call should execute through pcall");
    }
    const bool rejected = lua_toboolean(host.RawState(), -4) == 0 &&
                          std::string(lua_tostring(host.RawState(), -3)) ==
                              "invalid_arguments" &&
                          std::string(lua_tostring(host.RawState(), -2)) ==
                              "LUA_HANDLE_ARGUMENT" &&
                          lua_toboolean(host.RawState(), -1) != 0;
    lua_settop(host.RawState(), 0);
    BAHAMUT_REQUIRE(rejected, "live method rejection must not be classified as a stale handle");
}

TEST_CASE("Lua known handle method avoids repeated resolution", "[common][lua-handles]")
{
    LuaHost    host(std::filesystem::current_path() / "scripts");
    auto       resolver             = Resolver(10);
    int        resolutions          = 0;
    const auto resolve              = resolver->resolveEntityCallback;
    resolver->resolveEntityCallback = [resolve, &resolutions](LuaEntityKey key)
    {
        ++resolutions;
        return resolve(key);
    };
    host.SetHandleResolver(std::move(resolver));
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Entity(LuaEntityKey{ 7 }));
    lua_setglobal(host.RawState(), "held");

    if (luaL_dostring(host.RawState(), "return held:getHP(), held:getHP()") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "known handle method should execute twice");
    }
    const bool result = lua_tonumber(host.RawState(), -2) == 10.0 &&
                        lua_tonumber(host.RawState(), -1) == 10.0 &&
                        resolutions == 4;
    lua_settop(host.RawState(), 0);

    if (luaL_dostring(
            host.RawState(),
            "local rootMethod=held.getHP; "
            "return rootMethod(),held.nested.getHP") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "nested handle method freshness should execute");
    }
    const bool nestedFresh = lua_tonumber(host.RawState(), -2) == 10.0 &&
                             lua_isnil(host.RawState(), -1) != 0;
    lua_settop(host.RawState(), 0);

    host.SetHandleResolver(ValueResolver(7, 22.0));
    if (luaL_dostring(host.RawState(), "return held.value,held.getHP") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "resolver replacement method freshness should execute");
    }
    const bool replacementFresh = lua_tonumber(host.RawState(), -2) == 22.0 &&
                                  lua_isnil(host.RawState(), -1) != 0;
    lua_settop(host.RawState(), 0);
    BAHAMUT_REQUIRE((result && nestedFresh && replacementFresh), "handle method lookup should avoid duplicate resolution and stay fresh");
}

TEST_CASE("Lua handle argument conversion rejects cycles and excessive depth", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    host.SetHandleResolver(Resolver(10));
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Entity(LuaEntityKey{ 7 }));
    lua_setglobal(host.RawState(), "held");

    if (luaL_dostring(
            host.RawState(),
            "local cycle={}; cycle.self=cycle; "
            "local ok,err=pcall(function() return held:getHP(cycle) end); "
            "return ok,err") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "cyclic handle arguments should execute through pcall");
    }
    const bool cycleRejected = lua_toboolean(host.RawState(), -2) == 0 &&
                               lua_gettop(host.RawState()) == 2 &&
                               lua_isstring(host.RawState(), -1) != 0 &&
                               std::string(lua_tostring(host.RawState(), -1)).find("cyclic or too deep") != std::string::npos;
    lua_settop(host.RawState(), 0);

    if (luaL_dostring(
            host.RawState(),
            "local root={}; local cursor=root; "
            "for i=1,64 do cursor.next={}; cursor=cursor.next end; "
            "local ok,err=pcall(function() return held:getHP(root) end); "
            "return ok,err") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "deep handle arguments should execute through pcall");
    }
    const bool depthRejected = lua_toboolean(host.RawState(), -2) == 0 &&
                               lua_gettop(host.RawState()) == 2 &&
                               lua_isstring(host.RawState(), -1) != 0 &&
                               std::string(lua_tostring(host.RawState(), -1)).find("cyclic or too deep") != std::string::npos;
    lua_settop(host.RawState(), 0);
    BAHAMUT_REQUIRE((cycleRejected && depthRejected), "handle argument conversion should reject cycles and excessive depth");
}

TEST_CASE("Typed handle kinds cover numeric paths and global calls", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    auto    resolver                = std::make_shared<LuaHandleResolverCallbacks>();
    resolver->resolveEntityCallback = [](LuaEntityKey key) -> std::optional<LuaHandleValue>
    {
        if (key.actorId != 7)
        {
            return std::nullopt;
        }
        return LuaHandleValue::Table(
            { { "value", LuaHandleValue(42.0) } },
            { { 1, LuaHandleValue(99.0) } });
    };
    resolver->resolveQuestCallback = [](LuaQuestKey key) -> std::optional<LuaHandleValue>
    {
        return key.questId == 8 ? std::optional<LuaHandleValue>(LuaHandleValue::Table(
                                      { { "value", LuaHandleValue(8.0) } }))
                                : std::nullopt;
    };
    resolver->resolveZoneCallback = [](LuaZoneKey key) -> std::optional<LuaHandleValue>
    {
        return key.zoneId == 9 ? std::optional<LuaHandleValue>(LuaHandleValue::Table(
                                     { { "value", LuaHandleValue(9.0) } }))
                               : std::nullopt;
    };
    resolver->resolveStatusCallback = [](LuaStatusKey key) -> std::optional<LuaHandleValue>
    {
        return key.statusEffectId == 10 ? std::optional<LuaHandleValue>(LuaHandleValue::Table(
                                              { { "value", LuaHandleValue(10.0) } }))
                                        : std::nullopt;
    };
    resolver->callGlobalMethodCallback = [](std::string_view                name,
                                            std::span<const LuaHandleValue> arguments)
        -> std::optional<LuaHandleValue>
    {
        if (name != "resolveGlobal" || arguments.size() != 1 ||
            !std::holds_alternative<double>(arguments[0].value))
        {
            return std::nullopt;
        }
        return LuaHandleValue(std::get<double>(arguments[0].value) + 1.0);
    };
    host.SetHandleResolver(resolver);
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Entity(LuaEntityKey{ 7 }));
    lua_setglobal(host.RawState(), "entity");
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Quest(LuaQuestKey{ 1, 8 }));
    lua_setglobal(host.RawState(), "quest");
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Zone(LuaZoneKey{ 9, 2 }));
    lua_setglobal(host.RawState(), "zone");
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Status(LuaStatusKey{ 7, 10 }));
    lua_setglobal(host.RawState(), "status");
    BAHAMUT_REQUIRE(host.SetGlobalCallbackFunction(LuaCallbackTableFunction::HandleResolverCall("resolveGlobal")).Succeeded(), "global handle resolver callback should install");
    if (luaL_dostring(host.RawState(),
                      "return entity[1], entity:get('value'), quest.value, zone.value, "
                      "status.value, quest:id(), zone:id(), status:id(), resolveGlobal(4)") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "typed handle kind and numeric path access should execute");
    }
    const bool valuesOk = lua_tonumber(host.RawState(), -9) == 99.0 &&
                          lua_tonumber(host.RawState(), -8) == 42.0 &&
                          lua_tonumber(host.RawState(), -7) == 8.0 &&
                          lua_tonumber(host.RawState(), -6) == 9.0 &&
                          lua_tonumber(host.RawState(), -5) == 10.0 &&
                          lua_tointeger(host.RawState(), -4) == 8 &&
                          lua_tointeger(host.RawState(), -3) == 9 &&
                          lua_tointeger(host.RawState(), -2) == 10 &&
                          lua_tonumber(host.RawState(), -1) == 5.0;
    lua_settop(host.RawState(), 0);
    if (luaL_dostring(
            host.RawState(),
            "local ok,e=pcall(function() entity[2]=55 end); return ok,e") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "immutable numeric handle assignment should execute through pcall");
    }
    const bool indexedAssignmentOk = lua_toboolean(host.RawState(), -2) == 0 &&
                                     std::string(lua_tostring(host.RawState(), -1)).find("immutable") !=
                                         std::string::npos;
    lua_settop(host.RawState(), 0);
    if (luaL_dostring(host.RawState(),
                      "local ok,e=pcall(function() entity.value=12 end); return ok,e") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "immutable named handle assignment should execute through pcall");
    }
    const bool immutableAssignmentOk = lua_toboolean(host.RawState(), -2) == 0 &&
                                       std::string(lua_tostring(host.RawState(), -1)).find("immutable") != std::string::npos;
    lua_settop(host.RawState(), 0);

    if (luaL_dostring(host.RawState(), "function returnEntityHandle() return entity end") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "handle return fixture should compile");
    }
    const LuaCoroutineResult returned = host.StartGlobalCoroutine("returnEntityHandle", {});
    BAHAMUT_REQUIRE((returned.Succeeded() && returned.completed && returned.returnValues.size() == 1), "returned typed handle should round-trip through coroutine results");
    const LuaCallbackArgument& returnedHandle  = returned.returnValues.front();
    const bool                 handleRoundTrip = returnedHandle.type == LuaCallbackArgumentType::Handle &&
                                                 returnedHandle.handleKey == LuaHandleKey::Entity(LuaEntityKey{ 7 });

    auto isolatedResolver                   = std::make_shared<LuaHandleResolverCallbacks>();
    isolatedResolver->resolveEntityCallback = [](LuaEntityKey key)
        -> std::optional<LuaHandleValue>
    {
        if (key.actorId == 7)
        {
            return LuaHandleValue::Table({ { "other", LuaHandleValue::Reference(LuaHandleKey::Entity(LuaEntityKey{ 8 })) } });
        }
        if (key.actorId == 8)
        {
            return LuaHandleValue::Table({ { "value", LuaHandleValue(88.0) } });
        }
        return std::nullopt;
    };
    const std::shared_ptr<LuaHandleResolverSlot> isolatedSlot = host.Handles().CreateResolverSlot();
    isolatedSlot->SetResolver(isolatedResolver);
    host.Handles().PushHandle(host.RawState(), LuaHandleKey::Entity(LuaEntityKey{ 7 }), isolatedSlot);
    lua_setglobal(host.RawState(), "isolated");
    if (luaL_dostring(host.RawState(),
                      "local nested=isolated.other; return nested.value, nested:isValid()") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "nested reference should resolve through its owning slot");
    }
    const bool nestedSlotOk = lua_tonumber(host.RawState(), -2) == 88.0 &&
                              lua_toboolean(host.RawState(), -1) != 0;
    lua_settop(host.RawState(), 0);
    if (luaL_dostring(host.RawState(), "nested=isolated.other") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "nested reference should be retained for stale check");
    }
    lua_settop(host.RawState(), 0);
    isolatedSlot->SetResolver(std::make_shared<LuaHandleResolverCallbacks>());
    if (luaL_dostring(host.RawState(), "return nested:isValid()") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "nested stale reference should execute");
    }
    const bool nestedStale = lua_toboolean(host.RawState(), -1) == 0;
    lua_settop(host.RawState(), 0);

    auto nilResolver                   = std::make_shared<LuaHandleResolverCallbacks>();
    nilResolver->resolveEntityCallback = [](LuaEntityKey) -> std::optional<LuaHandleValue>
    {
        return LuaHandleValue();
    };
    host.SetHandleResolver(nilResolver);
    if (luaL_dostring(host.RawState(),
                      "local ok,e=pcall(function() return entity:id() end); "
                      "return ok,e.code,entity:isValid()") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "nil handle payload should execute through pcall");
    }
    const bool nilIsStale = lua_toboolean(host.RawState(), -3) == 0 &&
                            std::string(lua_tostring(host.RawState(), -2)) == "LUA_HANDLE_STALE" &&
                            lua_toboolean(host.RawState(), -1) == 0;
    lua_settop(host.RawState(), 0);
    BAHAMUT_REQUIRE((valuesOk && indexedAssignmentOk && immutableAssignmentOk && handleRoundTrip && nestedSlotOk && nestedStale && nilIsStale), "typed kinds, numeric paths, global calls, and nil payloads should be safe");
}

TEST_CASE("Lua active resolver slots stay isolated between coroutines", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    host.SetHandleResolver(ValueResolver(99, 99.0));
    if (luaL_dostring(host.RawState(),
                      "function resolveAfterWait() wait(1); "
                      "local h=resolveGlobal(); return h.value end") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "active-slot coroutine fixture should compile");
    }
    BAHAMUT_REQUIRE(host.SetGlobalCallbackFunction(LuaCallbackTableFunction::HandleResolverCall("resolveGlobal")).Succeeded(), "active-slot global resolver callback should install");
    const LuaCoroutineResult first  = host.StartGlobalCoroutine("resolveAfterWait", {});
    const LuaCoroutineResult second = host.StartGlobalCoroutine("resolveAfterWait", {});
    BAHAMUT_REQUIRE((first.Succeeded() && second.Succeeded()), "two active-slot coroutines should park successfully");
    BAHAMUT_REQUIRE((host.SetCoroutineResolver(first.coroutineId, ValueResolver(7, 7.0)).Succeeded() && host.SetCoroutineResolver(second.coroutineId, ValueResolver(8, 8.0)).Succeeded()), "each parked coroutine should accept its own resolver");
    const LuaCoroutineResult resumedFirst  = host.ResumeCoroutine(first.coroutineId, {});
    const sol::function      resolveGlobal = sol::state_view(host.RawState())["resolveGlobal"];
    const LuaCallbackResult  globalCall    = host.CallFunctionWithResult(resolveGlobal, {});
    const LuaCoroutineResult resumedSecond = host.ResumeCoroutine(second.coroutineId, {});
    const bool               isolated      = resumedFirst.Succeeded() && resumedFirst.completed &&
                                             resumedFirst.returnValues.size() == 1 &&
                                             resumedFirst.returnValues[0].type == LuaCallbackArgumentType::Number &&
                                             resumedFirst.returnValues[0].numberValue == 7.0 &&
                                             globalCall.Succeeded() && globalCall.returnValues.size() == 1 &&
                                             globalCall.returnValues[0].type == LuaCallbackArgumentType::Handle &&
                                             globalCall.returnValues[0].handleKey ==
                                                 LuaHandleKey::Entity(LuaEntityKey{ 99 }) &&
                                             resumedSecond.Succeeded() && resumedSecond.completed &&
                                             resumedSecond.returnValues.size() == 1 &&
                                             resumedSecond.returnValues[0].type == LuaCallbackArgumentType::Number &&
                                             resumedSecond.returnValues[0].numberValue == 8.0;
    BAHAMUT_REQUIRE(isolated, "intervening global dispatch must not cross coroutine resolver slots");
}

TEST_CASE("Lua retained handles refresh across a yield", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    host.SetHandleResolver(FourKindResolver(1.0, 2.0, 3.0, 4.0));
    if (luaL_dostring(
            host.RawState(),
            "function retainFourHandles(player,quest,zone,status) "
            "wait(1); "
            "local ok,err=pcall(function() return status:id() end); "
            "return player.value,quest.value,zone.value,status.value,"
            "player:isValid(),quest:isValid(),zone:isValid(),status:isValid(),"
            "ok,ok and '' or err.code end") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "retained four-kind handle fixture should compile");
    }

    const std::array<LuaCallbackArgument, 4> arguments = {
        LuaCallbackArgument::Handle(LuaHandleKey::Entity({ 7 })),
        LuaCallbackArgument::Handle(LuaHandleKey::Quest({ 11, 8 })),
        LuaCallbackArgument::Handle(LuaHandleKey::Zone({ 9, 10 })),
        LuaCallbackArgument::Handle(LuaHandleKey::Status({ 7, 10 }))
    };
    const LuaCoroutineResult started = host.StartGlobalCoroutine("retainFourHandles", arguments);
    BAHAMUT_REQUIRE((started.Succeeded() && !started.completed && started.coroutineId != 0), "four-kind handle fixture should yield");

    BAHAMUT_REQUIRE(host.SetCoroutineResolver(started.coroutineId, FourKindResolver(11.0, 12.0, 13.0, std::nullopt)).Succeeded(), "yielded coroutine should accept a fresh resolver");
    const LuaCoroutineResult resumed = host.ResumeCoroutine(started.coroutineId, {});
    const auto&              values  = resumed.returnValues;
    const bool               fresh   = resumed.Succeeded() && resumed.completed && values.size() == 10 &&
                                       values[0].type == LuaCallbackArgumentType::Number &&
                                       values[0].numberValue == 11.0 &&
                                       values[1].type == LuaCallbackArgumentType::Number &&
                                       values[1].numberValue == 12.0 &&
                                       values[2].type == LuaCallbackArgumentType::Number &&
                                       values[2].numberValue == 13.0 &&
                                       values[3].type == LuaCallbackArgumentType::Nil &&
                                       values[4].type == LuaCallbackArgumentType::Boolean &&
                                       values[4].boolValue && values[5].boolValue && values[6].boolValue &&
                                       values[7].type == LuaCallbackArgumentType::Boolean && !values[7].boolValue &&
                                       values[8].type == LuaCallbackArgumentType::Boolean && !values[8].boolValue &&
                                       values[9].type == LuaCallbackArgumentType::String &&
                                       values[9].stringValue == "LUA_HANDLE_STALE";
    BAHAMUT_REQUIRE(fresh, "retained handles should resolve fresh values after yield");
}

TEST_CASE("Lua retained handle identity rejects a same-key replacement", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    host.SetHandleResolver(IdentityResolver(11.0, 1));
    if (luaL_dostring(
            host.RawState(),
            "function retainIdentityHandle() "
            "local held=resolveGlobal(); wait(1); "
            "local ok=pcall(function() return held:id() end); "
            "local fresh=resolveGlobal(); "
            "return ok,held:isValid(),fresh.value,fresh:isValid() end") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "identity handle yield fixture should compile");
    }
    BAHAMUT_REQUIRE(host.SetGlobalCallbackFunction(LuaCallbackTableFunction::HandleResolverCall("resolveGlobal")).Succeeded(), "identity handle global resolver callback should install");

    const LuaCoroutineResult started = host.StartGlobalCoroutine("retainIdentityHandle", {});
    BAHAMUT_REQUIRE((started.Succeeded() && !started.completed && started.coroutineId != 0), "identity handle fixture should yield");
    BAHAMUT_REQUIRE(host.SetCoroutineResolver(started.coroutineId, IdentityResolver(22.0, 2)).Succeeded(), "identity handle fixture should accept resolver replacement");

    const LuaCoroutineResult resumed  = host.ResumeCoroutine(started.coroutineId, {});
    const auto&              values   = resumed.returnValues;
    const bool               rejected = resumed.Succeeded() && resumed.completed && values.size() == 4 &&
                                        values[0].type == LuaCallbackArgumentType::Boolean && !values[0].boolValue &&
                                        values[1].type == LuaCallbackArgumentType::Boolean && !values[1].boolValue &&
                                        values[2].type == LuaCallbackArgumentType::Number && values[2].numberValue == 22.0 &&
                                        values[3].type == LuaCallbackArgumentType::Boolean && values[3].boolValue;
    BAHAMUT_REQUIRE(rejected, "same-key replacement must stale held identity while fresh lookup remains valid");
}

TEST_CASE("Lua composite recorded handle round-trips", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    if (luaL_dostring(host.RawState(),
                      "function recordComposite(t) "
                      "t:record(t.quest,t.zone,t.status) end") != LUA_OK)
    {
        BAHAMUT_REQUIRE(false, "composite recorded-handle fixture should compile");
    }
    LuaCallbackTableField quest;
    quest.name       = "quest";
    quest.type       = LuaCallbackArgumentType::Handle;
    quest.handleKey  = LuaHandleKey::Quest(LuaQuestKey{ 11, 22 });
    quest.handlePath = { std::string("payload"), std::int64_t(3) };
    LuaCallbackTableField zone;
    zone.name      = "zone";
    zone.type      = LuaCallbackArgumentType::Handle;
    zone.handleKey = LuaHandleKey::Zone(LuaZoneKey{ 33, 44 });
    LuaCallbackTableField status;
    status.name                                        = "status";
    status.type                                        = LuaCallbackArgumentType::Handle;
    status.handleKey                                   = LuaHandleKey::Status(LuaStatusKey{ 55, 66 });
    const std::array<LuaCallbackArgument, 1> arguments = {
        LuaCallbackArgument::Table(
            { quest, zone, status },
            { LuaCallbackTableFunction::RecordCall("record") })
    };
    const LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable("recordComposite", arguments, 0, {});
    BAHAMUT_REQUIRE((result.Succeeded() && result.recordedCalls.size() == 1), "composite handles should record one callback");
    const auto& recorded  = result.recordedCalls.front().arguments;
    const bool  roundTrip = recorded.size() == 3 &&
                            recorded[0].type == LuaCallbackArgumentType::Handle &&
                            recorded[0].handleKey == quest.handleKey &&
                            recorded[0].handlePath == quest.handlePath &&
                            recorded[1].type == LuaCallbackArgumentType::Handle &&
                            recorded[1].handleKey == zone.handleKey &&
                            recorded[2].type == LuaCallbackArgumentType::Handle &&
                            recorded[2].handleKey == status.handleKey;
    BAHAMUT_REQUIRE(roundTrip, "quest/zone/status handle identity and paths should round-trip");
}

TEST_CASE("Lua coroutine teardown releases the resolver slot", "[common][lua-handles]")
{
    std::weak_ptr<LuaHandleResolverSlot> weakSlot;
    {
        LuaHost                                  host(std::filesystem::current_path() / "scripts");
        const std::array<LuaCallbackArgument, 1> arguments = {
            LuaCallbackArgument::Number(1.0)
        };
        const LuaCoroutineResult started = host.StartGlobalCoroutine("wait", arguments);
        BAHAMUT_REQUIRE((started.Succeeded() && started.coroutineId != 0), "teardown fixture should retain a coroutine");
        const std::optional<LuaHandleCoroutineState> state =
            host.Handles().Coroutine(started.coroutineId);
        BAHAMUT_REQUIRE((state.has_value() && state->resolverSlot), "retained coroutine should expose its resolver slot");
        weakSlot = state->resolverSlot;
    }
    BAHAMUT_REQUIRE(weakSlot.expired(), "LuaHost teardown should release parked resolver slots");
}

TEST_CASE("Lua coroutine ownership guards resolver swaps and cancellation", "[common][lua-handles]")
{
    LuaHost host(std::filesystem::current_path() / "scripts");
    host.SetHandleResolver(ValueResolver(7, 1.0));
    const std::array<LuaCallbackArgument, 1> waitArguments = {
        LuaCallbackArgument::Number(1.0)
    };
    const LuaCoroutineResult started = host.StartGlobalCoroutine("wait", waitArguments);
    BAHAMUT_REQUIRE((started.Succeeded() && started.coroutineId != 0), "wait should retain a coroutine");
    LuaCoroutineOwnership owner;
    owner.sessionId  = 42;
    owner.playerId   = 7;
    owner.zoneId     = 8;
    owner.instanceId = 9;
    owner.waitKind   = LuaHandleWaitKind::Event;
    BAHAMUT_REQUIRE(host.SetCoroutineOwnership(started.coroutineId, owner).Succeeded(), "coroutine ownership should be set");
    owner.scriptGeneration                                       = host.ScriptGeneration();
    const auto                                     retainedState = host.Handles().Coroutine(started.coroutineId);
    const std::shared_ptr<const LuaHandleResolver> originalResolver =
        retainedState.has_value() && retainedState->resolverSlot
            ? retainedState->resolverSlot->Resolver()
            : nullptr;
    bool ownershipGuards = retainedState.has_value() && originalResolver != nullptr;
    auto checkWrongOwner = [&](auto mutate, const char* label)
    {
        LuaCoroutineOwnership wrong = owner;
        mutate(wrong);
        const LuaHostStatus resolverRejected = host.SetCoroutineResolverChecked(
            started.coroutineId, ValueResolver(7, 100.0), &wrong);
        const auto               afterResolver     = host.Handles().Coroutine(started.coroutineId);
        const bool               resolverUnchanged = afterResolver.has_value() && afterResolver->resolverSlot &&
                                                     afterResolver->resolverSlot->Resolver() == originalResolver;
        const LuaCoroutineResult rejected          = host.ResumeCoroutine(started.coroutineId, {}, wrong);
        const bool               rejectedBeforeLua = rejected.error == LuaHostError::CoroutineFailed;
        BAHAMUT_REQUIRE((resolverRejected.error == LuaHostError::CoroutineFailed && resolverUnchanged && rejectedBeforeLua), label);
    };
    checkWrongOwner([](LuaCoroutineOwnership& wrong)
                    {
                        wrong.sessionId = 99;
                    },
                    "wrong-session resume should be rejected before Lua runs");
    checkWrongOwner([](LuaCoroutineOwnership& wrong)
                    {
                        wrong.sessionGeneration = 99;
                    },
                    "wrong-session-generation resume should be rejected before Lua runs");
    checkWrongOwner([](LuaCoroutineOwnership& wrong)
                    {
                        wrong.playerId = 99;
                    },
                    "wrong-player resume should be rejected before Lua runs");
    checkWrongOwner([](LuaCoroutineOwnership& wrong)
                    {
                        wrong.zoneId = 99;
                    },
                    "wrong-zone resume should be rejected before Lua runs");
    checkWrongOwner([](LuaCoroutineOwnership& wrong)
                    {
                        wrong.instanceId = 99;
                    },
                    "wrong-instance resume should be rejected before Lua runs");
    checkWrongOwner([&owner](LuaCoroutineOwnership& wrong)
                    {
                        wrong.scriptGeneration = owner.scriptGeneration + 1;
                    },
                    "wrong-generation resume should be rejected before Lua runs");
    checkWrongOwner([](LuaCoroutineOwnership& wrong)
                    {
                        wrong.waitKind = LuaHandleWaitKind::Signal;
                    },
                    "wrong-wait-kind resume should be rejected before Lua runs");
    BAHAMUT_REQUIRE(ownershipGuards, "all retained ownership fields should guard resolver swaps");
    std::size_t       logs      = 0;
    const std::size_t cancelled = host.CancelCoroutinesBeforeGeneration(
        host.ScriptGeneration() + 1,
        [&](std::uint64_t, std::string_view)
        {
            ++logs;
        });
    {
        INFO("cancelled=" << cancelled << " logs=" << logs << " has="
                          << host.HasCoroutine(started.coroutineId));
        BAHAMUT_REQUIRE((cancelled == 1 && logs == 1 && !host.HasCoroutine(started.coroutineId)), "generation cancellation should release and log each coroutine once");
    }
}

} // namespace
