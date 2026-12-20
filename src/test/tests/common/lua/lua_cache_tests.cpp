#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "lua/lua_cache.h"

#include <sol/sol.hpp>

namespace
{

sol::state MakeLuaState()
{
    sol::state state;
    state.open_libraries(sol::lib::base);
    return state;
}

TEST_CASE("Lua cache store and find round-trip", "[common][lua-cache]")
{
    sol::state             state = MakeLuaState();
    bahamut::lua::LuaCache cache;

    sol::function fn = state.script("return function() return 42 end");
    cache.Store("some/script::onTest", sol::reference(fn));

    sol::reference found = cache.Find("some/script::onTest");
    const bool     valid = found.valid();

    BAHAMUT_REQUIRE(valid, "find should return the stored reference for a known key");
}

TEST_CASE("Lua cache find entry distinguishes a miss from a cached negative", "[common][lua-cache]")
{
    bahamut::lua::LuaCache cache;

    const bool neverCached = cache.FindEntry("absent::hook") == nullptr;

    cache.Store("known::hook", sol::reference());
    const sol::reference* negativeEntry = cache.FindEntry("known::hook");
    const bool            negativeFound = negativeEntry != nullptr && !negativeEntry->valid();

    BAHAMUT_REQUIRE(neverCached, "FindEntry should return nullptr for a key that was never stored");
    BAHAMUT_REQUIRE(negativeFound, "FindEntry should return a non-null pointer to an invalid reference for a cached negative");
}

TEST_CASE("Lua cache clear empties the cache", "[common][lua-cache]")
{
    sol::state             state = MakeLuaState();
    bahamut::lua::LuaCache cache;

    sol::function fn = state.script("return function() return 7 end");
    cache.Store("x::y", sol::reference(fn));
    cache.Clear();

    BAHAMUT_REQUIRE(cache.FindEntry("x::y") == nullptr, "Clear() should drop the cached entry");
}

} // namespace
