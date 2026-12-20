#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <string_view>

#include "harness/require.h"
#include "lua/script_resolver.h"
#include "lua/wait_reason.h"

namespace
{

std::filesystem::path ScriptsRoot()
{
    return std::filesystem::current_path() / "scripts";
}

bool HasRelativePath(
    const bahamut::lua::LuaScriptResolveResult& result,
    std::string_view                            expected)
{
    return result.relativePath.generic_string() == expected;
}

TEST_CASE("Lua host resolves short require modules", "[common][lua-host]")
{
    bahamut::lua::LuaScriptResolver      resolver(ScriptsRoot());
    bahamut::lua::LuaScriptResolveResult events       = resolver.ResolveModule("globals.events");
    bahamut::lua::LuaScriptResolveResult statusEffect = resolver.ResolveModule("Enum.Status_Effect");

    BAHAMUT_REQUIRE(events.Succeeded(), "Lua resolver should resolve require(\"globals.events\")");
    BAHAMUT_REQUIRE(HasRelativePath(events, "globals/events.lua"), "Lua resolver should resolve module path to globals/events.lua");
    BAHAMUT_REQUIRE(statusEffect.Succeeded(), "Lua resolver should resolve require casing");
    BAHAMUT_REQUIRE(HasRelativePath(statusEffect, "enum/status_effect.lua"), "Lua resolver should match enum/status_effect.lua case-insensitively");
}

TEST_CASE("Lua host resolves project script paths", "[common][lua-host]")
{
    bahamut::lua::LuaScriptResolver      resolver(ScriptsRoot());
    bahamut::lua::LuaScriptResolveResult player  = resolver.ResolveScript("./scripts/globals/player.lua");
    bahamut::lua::LuaScriptResolveResult command = resolver.ResolveScript("commands/gm/weather");

    BAHAMUT_REQUIRE(player.Succeeded(), "Lua resolver should resolve ./scripts/globals/player.lua");
    BAHAMUT_REQUIRE(HasRelativePath(player, "globals/player.lua"), "Lua resolver should strip Project scripts prefix");
    BAHAMUT_REQUIRE(command.Succeeded(), "Lua resolver should resolve command path without extension");
    BAHAMUT_REQUIRE(HasRelativePath(command, "commands/gm/weather.lua"), "Lua resolver should append .lua for script paths");
}

TEST_CASE("Lua host rejects unsafe script paths", "[common][lua-host]")
{
    bahamut::lua::LuaScriptResolver      resolver(ScriptsRoot());
    bahamut::lua::LuaScriptResolveResult parent   = resolver.ResolveScript("../AGENTS.md");
    bahamut::lua::LuaScriptResolveResult absolute = resolver.ResolveScript("/global.lua");

    BAHAMUT_REQUIRE(!parent.Succeeded(), "Lua resolver should reject parent traversal");
    BAHAMUT_REQUIRE(parent.error == bahamut::lua::LuaScriptResolveError::UnsafePath, "Lua resolver should report unsafe parent traversal");
    BAHAMUT_REQUIRE(!absolute.Succeeded(), "Lua resolver should reject absolute script paths");
    BAHAMUT_REQUIRE(absolute.error == bahamut::lua::LuaScriptResolveError::UnsafePath, "Lua resolver should report unsafe absolute paths");
}

TEST_CASE("Lua resolver reports a missing script", "[common][lua-host]")
{
    bahamut::lua::LuaScriptResolver      resolver(ScriptsRoot());
    bahamut::lua::LuaScriptResolveResult missing = resolver.ResolveScript("zones/Gridania/npcs/Not_Here");

    BAHAMUT_REQUIRE(!missing.Succeeded(), "Lua resolver should fail a missing script");
    BAHAMUT_REQUIRE(missing.error == bahamut::lua::LuaScriptResolveError::NotFound, "Lua resolver should report a missing script as not found");
}

TEST_CASE("Lua host classifies coroutine wait reasons", "[common][lua-host]")
{
    std::optional<bahamut::lua::LuaWaitReason> time =
        bahamut::lua::ParseLuaWaitReason("_WAIT_TIME");
    std::optional<bahamut::lua::LuaWaitReason> signal =
        bahamut::lua::ParseLuaWaitReason("_WAIT_SIGNAL");
    std::optional<bahamut::lua::LuaWaitReason> event =
        bahamut::lua::ParseLuaWaitReason("_WAIT_EVENT");
    std::optional<bahamut::lua::LuaWaitReason> unknown =
        bahamut::lua::ParseLuaWaitReason("_WAIT_UNKNOWN");

    BAHAMUT_REQUIRE(time == bahamut::lua::LuaWaitReason::Time, "Lua wait classifier should recognize _WAIT_TIME");
    BAHAMUT_REQUIRE(signal == bahamut::lua::LuaWaitReason::Signal, "Lua wait classifier should recognize _WAIT_SIGNAL");
    BAHAMUT_REQUIRE(event == bahamut::lua::LuaWaitReason::Event, "Lua wait classifier should recognize _WAIT_EVENT");
    BAHAMUT_REQUIRE(!unknown.has_value(), "Lua wait classifier should reject unknown waits");
    BAHAMUT_REQUIRE(bahamut::lua::ToString(bahamut::lua::LuaWaitReason::Event) == "_WAIT_EVENT", "Lua wait classifier should round trip wait names");
}

} // namespace
