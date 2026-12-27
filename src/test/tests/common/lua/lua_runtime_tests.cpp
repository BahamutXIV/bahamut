#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <sol/sol.hpp>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "log/warning_capture.h"
#include "lua/lua_filewatcher.h"
#include "lua/lua_host.h"
#include "lua/lua_reloader.h"

namespace
{

static_assert(!std::is_move_constructible_v<bahamut::lua::LuaHost>);
static_assert(!std::is_move_assignable_v<bahamut::lua::LuaHost>);
static_assert(!std::is_copy_constructible_v<bahamut::lua::LuaHost>);
static_assert(!std::is_copy_assignable_v<bahamut::lua::LuaHost>);

std::filesystem::path ScriptsRoot()
{
    return std::filesystem::current_path() / "scripts";
}

std::filesystem::path PreloadFixtureRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "preload";
}

std::filesystem::path CallbackFixtureRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "callbacks";
}

std::filesystem::path ResumeCompletionFixtureRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "resume_completion";
}

std::filesystem::path QuestDispatchFixtureRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "quest_dispatch";
}

bool IsGlobalFunction(const bahamut::lua::LuaHost& host, const char* name)
{
    return sol::state_view(host.RawState())[name].get_type() == sol::type::function;
}

sol::function GlobalFunction(const bahamut::lua::LuaHost& host, const char* name)
{
    return sol::state_view(host.RawState())[name];
}

TEST_CASE("Lua host math.random follows a seeded isolated stream", "[common][lua-runtime]")
{
    constexpr std::uint64_t         seed     = 0x0123456789abcdefULL;
    constexpr std::array<double, 4> expected = {
        0.19316539637479802,
        0.95139259309356816,
        0.71082762279843992,
        0.66229846473502940,
    };

    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::state_view       state(host.RawState());
    BAHAMUT_REQUIRE(state["bahamut"].is<sol::table>(), "Lua host should preserve the bahamut root table");
    BAHAMUT_REQUIRE(state["math"]["random"].is<sol::function>(), "Lua host should preserve global math.random");
    BAHAMUT_REQUIRE(state["math"]["randomFloat"].is<sol::function>(), "Lua host should expose math.randomFloat");
    BAHAMUT_REQUIRE(!state["bahamut"]["random"].is<sol::function>(), "Lua host should not expose a Bahamut random function");
    BAHAMUT_REQUIRE(!state["math"]["randomseed"].is<sol::function>(), "Lua host should not expose math.randomseed");

    const auto nextUnit = [](bahamut::lua::LuaHost& current) -> std::optional<double>
    {
        sol::state_view                currentState(current.RawState());
        sol::protected_function_result result = currentState.safe_script(
            "return math.random()",
            sol::script_pass_on_error);
        if (!result.valid())
        {
            sol::error error = result;
            std::cerr << "math.random failed: " << error.what() << '\n';
            return std::nullopt;
        }
        return result.get<double>();
    };

    const auto callFloat = [](bahamut::lua::LuaHost& current, const char* script)
        -> std::optional<double>
    {
        sol::state_view                currentState(current.RawState());
        sol::protected_function_result result = currentState.safe_script(
            script,
            sol::script_pass_on_error);
        if (!result.valid())
        {
            sol::error error = result;
            std::cerr << "math.randomFloat failed: " << error.what() << '\n';
            return std::nullopt;
        }
        return result.get<double>();
    };

    host.ReseedRandomForTesting(seed);
    for (double expectedValue : expected)
    {
        const std::optional<double> actual = nextUnit(host);
        BAHAMUT_REQUIRE(actual.has_value(), "math.random should return a number");
        BAHAMUT_REQUIRE(actual == expectedValue, "math.random should match its fixed seeded vector");
    }

    host.ReseedRandomForTesting(0);
    for (int index = 0; index < 256; ++index)
    {
        const std::optional<double> actual = nextUnit(host);
        BAHAMUT_REQUIRE((actual.has_value() && *actual >= 0.0 && *actual < 1.0), "math.random should stay within [0, 1)");
    }

    const auto callInteger = [](bahamut::lua::LuaHost& current, const char* script)
        -> std::optional<lua_Integer>
    {
        sol::state_view                currentState(current.RawState());
        sol::protected_function_result result = currentState.safe_script(
            script,
            sol::script_pass_on_error);
        if (!result.valid())
        {
            sol::error error = result;
            std::cerr << "math.random integer form failed: " << error.what() << '\n';
            return std::nullopt;
        }
        return result.get<lua_Integer>();
    };

    host.ReseedRandomForTesting(seed);
    const std::optional<lua_Integer> oneArgument  = callInteger(host, "return math.random(7)");
    const std::optional<lua_Integer> twoArguments = callInteger(host, "return math.random(-3, 3)");
    const std::optional<lua_Integer> fixedRange   = callInteger(host, "return math.random(5, 5)");
    const std::optional<lua_Integer> wideRange    = callInteger(host, "return math.random(4294967296)");
    BAHAMUT_REQUIRE((oneArgument.has_value() && *oneArgument >= 1 && *oneArgument <= 7), "math.random(n) should return an integer in [1, n]");
    BAHAMUT_REQUIRE((twoArguments.has_value() && *twoArguments >= -3 && *twoArguments <= 3), "math.random(m, n) should return an integer in [m, n]");
    BAHAMUT_REQUIRE((fixedRange.has_value() && *fixedRange == 5), "math.random(m, m) should return its inclusive endpoint");
    BAHAMUT_REQUIRE((wideRange.has_value() && *wideRange == 1207088631LL), "math.random should match its fixed wide-range seeded vector");

    struct IntegerBoundsResult final
    {
        bool        valid = false;
        lua_Integer value = 0;
        std::string error;
    };

    const auto callIntegerBounds = [&state](lua_Number lower, lua_Number upper)
        -> IntegerBoundsResult
    {
        IntegerBoundsResult result;
        lua_State*          luaState = state.lua_state();
        lua_getglobal(luaState, "math");
        lua_getfield(luaState, -1, "random");
        lua_remove(luaState, -2);
        lua_pushnumber(luaState, lower);
        lua_pushnumber(luaState, upper);
        if (lua_pcall(luaState, 2, 1, 0) != LUA_OK)
        {
            const char* error = lua_tostring(luaState, -1);
            result.error      = error != nullptr ? error : "unknown Lua error";
            lua_pop(luaState, 1);
            return result;
        }
        result.valid = true;
        result.value = lua_tointeger(luaState, -1);
        lua_pop(luaState, 1);
        return result;
    };
    constexpr lua_Integer     exactIntegerLimit = static_cast<lua_Integer>(1ULL << 53);
    const IntegerBoundsResult lowerBoundary =
        callIntegerBounds(-static_cast<lua_Number>(exactIntegerLimit),
                          -static_cast<lua_Number>(exactIntegerLimit));
    const IntegerBoundsResult upperBoundary =
        callIntegerBounds(static_cast<lua_Number>(exactIntegerLimit),
                          static_cast<lua_Number>(exactIntegerLimit));
    BAHAMUT_REQUIRE((lowerBoundary.valid && lowerBoundary.value == -exactIntegerLimit), "math.random should accept the lower exact integer boundary");
    BAHAMUT_REQUIRE((upperBoundary.valid && upperBoundary.value == exactIntegerLimit), "math.random should accept the upper exact integer boundary");

    const IntegerBoundsResult belowLowerBoundary =
        callIntegerBounds(-1.0e100, -1.0e100);
    const IntegerBoundsResult aboveUpperBoundary =
        callIntegerBounds(1.0e100, 1.0e100);
    BAHAMUT_REQUIRE(!belowLowerBoundary.valid, "math.random should reject integers below the exact domain");
    BAHAMUT_REQUIRE(!aboveUpperBoundary.valid, "math.random should reject integers above the exact domain");
    BAHAMUT_REQUIRE(std::string_view(belowLowerBoundary.error).find("[-2^53, 2^53]") != std::string_view::npos, "math.random should report its exact integer domain");
    BAHAMUT_REQUIRE(std::string_view(aboveUpperBoundary.error).find("[-2^53, 2^53]") != std::string_view::npos, "math.random should report its exact integer domain");

    host.ReseedRandomForTesting(seed);
    const std::optional<double> expectedAfterFixedRange = nextUnit(host);
    host.ReseedRandomForTesting(seed);
    const std::optional<lua_Integer> fixedRangeAgain       = callInteger(host, "return math.random(5, 5)");
    const std::optional<double>      actualAfterFixedRange = nextUnit(host);
    BAHAMUT_REQUIRE((fixedRangeAgain.has_value() && *fixedRangeAgain == 5), "math.random(m, m) should return its inclusive endpoint");
    BAHAMUT_REQUIRE((expectedAfterFixedRange.has_value() && actualAfterFixedRange.has_value() && expectedAfterFixedRange == actualAfterFixedRange), "math.random(m, m) should not consume a stream draw");

    host.ReseedRandomForTesting(seed);
    const std::optional<double> randomFloatFirst = callFloat(host, "return math.randomFloat(-3.14, 3.14)");
    host.ReseedRandomForTesting(seed);
    const std::optional<double> randomFloatSecond = callFloat(host, "return math.randomFloat(-3.14, 3.14)");
    BAHAMUT_REQUIRE((randomFloatFirst.has_value() && *randomFloatFirst >= -3.14 && *randomFloatFirst < 3.14), "math.randomFloat should return a value in its half-open interval");
    BAHAMUT_REQUIRE(randomFloatFirst == randomFloatSecond, "math.randomFloat should reproduce the same ordered draw after reseeding");

    host.ReseedRandomForTesting(seed);
    const std::optional<double> wideRandomFloat = callFloat(host, "return math.randomFloat(-1e308, 1e308)");
    BAHAMUT_REQUIRE((wideRandomFloat.has_value() && std::isfinite(*wideRandomFloat) && *wideRandomFloat >= -1.0e308 && *wideRandomFloat < 1.0e308), "math.randomFloat should keep finite wide intervals finite");

    sol::protected_function_result randomSeedResult = state.safe_script(
        "return math.randomseed == nil",
        sol::script_pass_on_error);
    BAHAMUT_REQUIRE((randomSeedResult.valid() && randomSeedResult.get<bool>()), "math.randomseed should be unavailable");

    host.ReseedRandomForTesting(seed);
    const std::optional<double> first  = nextUnit(host);
    const std::optional<double> second = nextUnit(host);
    host.ReseedRandomForTesting(seed);
    const std::optional<double> repeatedFirst  = nextUnit(host);
    const std::optional<double> repeatedSecond = nextUnit(host);
    BAHAMUT_REQUIRE((first.has_value() && second.has_value() && repeatedFirst.has_value() && repeatedSecond.has_value()), "math.random should advance and reseed successfully");
    BAHAMUT_REQUIRE((first == repeatedFirst && second == repeatedSecond), "math.random should reproduce the same ordered draws after reseeding");
    BAHAMUT_REQUIRE(first != second, "math.random should advance after each draw");

    bahamut::lua::LuaHost isolated(ScriptsRoot());
    isolated.ReseedRandomForTesting(seed);
    host.ReseedRandomForTesting(seed);
    const std::optional<double> isolatedFirst  = nextUnit(isolated);
    const std::optional<double> hostFirst      = nextUnit(host);
    const std::optional<double> hostSecond     = nextUnit(host);
    const std::optional<double> isolatedSecond = nextUnit(isolated);
    BAHAMUT_REQUIRE((isolatedFirst.has_value() && hostFirst.has_value() && hostSecond.has_value() && isolatedSecond.has_value()), "isolated Lua hosts should expose math.random streams");
    BAHAMUT_REQUIRE(isolatedFirst == hostFirst, "same-seeded Lua hosts should begin at the same draw");
    BAHAMUT_REQUIRE(hostFirst != hostSecond, "one host's draw should not freeze its own stream");
    BAHAMUT_REQUIRE(isolatedSecond == hostSecond, "one host's draws should not advance the other host's stream");
}

void WriteScriptCacheFile(const std::filesystem::path& path, std::string_view contents)
{
    std::error_code errorCode;
    std::filesystem::create_directories(path.parent_path(), errorCode);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

TEST_CASE("Lua host loads the global script", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    std::optional<double> activeState = host.GetGlobalNumber("bahamut.actorState.ACTIVE");

    BAHAMUT_REQUIRE(IsGlobalFunction(host, "wait"), "Lua host should expose global wait helper");
    BAHAMUT_REQUIRE(IsGlobalFunction(host, "waitForSignal"), "Lua host should expose global waitForSignal helper");
    BAHAMUT_REQUIRE((activeState.has_value() && *activeState == 2.0), "Lua host should preserve global constants");
}

TEST_CASE("Lua host script log forwards each level to the service log", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_lua_runtime_tests", "ScriptLogLevels");

    struct ScopedLogReset
    {
        ~ScopedLogReset()
        {
            bahamut::common::ShutdownLog();
            bahamut::common::UninstallWarningCapture();
            bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
        }
    };

    const ScopedLogReset logReset;
    bahamut::common::UninstallWarningCapture();
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    bahamut::common::InitializeLog("testsvc", (tempDirectory.Path() / "script-log.log").string());
    bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);
    bahamut::common::InstallWarningCapture();

    const auto waitForWrites = [](std::size_t expected)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        while (bahamut::common::WarningOrErrorWriteCount() < expected && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return bahamut::common::WarningOrErrorWriteCount() >= expected;
    };

    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::state_view       state(host.RawState());
    const auto            run = [&state](const char* script)
    {
        sol::protected_function_result result = state.safe_script(script, sol::script_pass_on_error);
        return result.valid();
    };

    BAHAMUT_REQUIRE(run("bahamut.log.debug('script debug line') bahamut.log.info('script info line')"), "debug and info should accept a string");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    BAHAMUT_REQUIRE(!bahamut::common::SeenWarningOrError(), "debug and info should stay below the warning capture");

    BAHAMUT_REQUIRE(run("bahamut.log.warn('script warning line')"), "warn should accept a string");
    BAHAMUT_REQUIRE(waitForWrites(1), "warn should reach the warning role");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().find("script warning line") != std::string::npos, "warn should carry the message text");

    bahamut::common::ResetWarningCapture();
    BAHAMUT_REQUIRE(run("bahamut.log.error('script error line')"), "error should accept a string");
    BAHAMUT_REQUIRE(waitForWrites(1), "error should reach the error role");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().find("script error line") != std::string::npos, "error should carry the message text");

    BAHAMUT_REQUIRE(!run("bahamut.log.warn()"), "a missing message should raise a Lua error");

    // A startup-tier script logs while it loads, before the host finishes constructing.
    const std::filesystem::path startupRoot = tempDirectory.Path() / "startup_scripts";
    std::filesystem::create_directories(startupRoot / "utils");
    {
        std::ofstream script(startupRoot / "utils" / "logs_at_load.lua", std::ios::binary | std::ios::trunc);
        script << "bahamut = bahamut or {}\nbahamut.log.warn('startup script log line')\n";
    }
    bahamut::common::ResetWarningCapture();
    bahamut::lua::LuaHost startupHost(startupRoot);
    BAHAMUT_REQUIRE(startupHost.StartupLoadFailures().empty(), "a startup script should be able to call bahamut.log");
    BAHAMUT_REQUIRE(waitForWrites(1), "the startup log line should reach the warning role");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().find("startup script log line") != std::string::npos, "the startup line should carry its text");
}

TEST_CASE("Lua startup dependencies share one reload identity", "[common][lua-runtime]")
{
    const auto            root = std::filesystem::current_path() / "src/test/tests/fixtures/lua/startup_modules";
    bahamut::lua::LuaHost host(root);
    sol::state_view       lua(host.RawState());
    BAHAMUT_REQUIRE(host.StartupSucceeded(), "Dependencies should load before their consumers");
    BAHAMUT_REQUIRE(host.RequireModule("globals/provider").Succeeded(), "Repeated require should succeed");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("providerLoads") == 1.0, "Startup must not repeat a required dependency");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("functionLoads") == 1.0, "Require caching must also preserve function modules");

    bahamut::lua::LuaReloader           reloader(host, root);
    const bahamut::lua::FileChangeEvent event{ root / "globals/provider.lua", bahamut::lua::FileChangeKind::Modified };
    const auto                          reloaded = reloader.ReloadFile(event);
    auto                                check    = lua.safe_script(
        "assert(readRetainedModule() == 2)\n"
        "assert(require('globals/provider') == retainedModule)\n",
        sol::script_pass_on_error);
    BAHAMUT_REQUIRE((reloaded.action == bahamut::lua::LuaReloadAction::Reloaded && check.valid()), "Existing consumers must see the new implementation through the same module");

    lua["rejectProvider"] = true;
    const auto rejected   = reloader.ReloadFile(event);
    check                 = lua.safe_script(
        "assert(readRetainedModule() == 2)\n"
        "assert(require('globals/provider') == retainedModule)\n",
        sol::script_pass_on_error);
    BAHAMUT_REQUIRE((rejected.action == bahamut::lua::LuaReloadAction::Failed && check.valid()), "A failed load must not replace the published module");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("providerLoads") == 2.0, "Repeated require must not reinitialize the module");
}

TEST_CASE("Lua host loads the class and job catalog", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::state_view       stateView(host.RawState());
    sol::object           bahamutObject = stateView["bahamut"];
    BAHAMUT_REQUIRE(host.StartupSucceeded(), "Lua host should load class/job startup scripts");
    BAHAMUT_REQUIRE(bahamutObject.is<sol::table>(), "Lua host should expose the bahamut table");

    sol::table  bahamutTable        = bahamutObject.as<sol::table>();
    sol::object classIdObject       = bahamutTable["classId"];
    sol::object classNameObject     = bahamutTable["className"];
    sol::object jobNameObject       = bahamutTable["jobName"];
    sol::object equipmentSlotObject = bahamutTable["equipmentSlot"];
    BAHAMUT_REQUIRE(classIdObject.is<sol::table>(), "Lua host should expose the class id table");
    BAHAMUT_REQUIRE(classNameObject.is<sol::table>(), "Lua host should expose the class name table");
    BAHAMUT_REQUIRE(equipmentSlotObject.is<sol::table>(), "Lua host should expose the equipment slot table");
    BAHAMUT_REQUIRE(jobNameObject.is<sol::table>(), "Lua host should expose the job name table");

    sol::table classIds      = classIdObject.as<sol::table>();
    sol::table classNames    = classNameObject.as<sol::table>();
    sol::table equipmentSlot = equipmentSlotObject.as<sol::table>();
    sol::table jobNames      = jobNameObject.as<sol::table>();

    sol::table pugilist  = classNames[2];
    sol::table fisher    = classNames[41];
    sol::table whiteMage = jobNames[27];

    BAHAMUT_REQUIRE((classIds["PUG"].get<int>() == 2 && classIds["WHM"].get<int>() == 27), "class id table should expose class and job ids");
    BAHAMUT_REQUIRE((equipmentSlot["MAIN_HAND"].get<int>() == 0 && equipmentSlot["WAIST"].get<int>() == 15), "equipment slot table should expose starter loadout slots");
    BAHAMUT_REQUIRE(pugilist[1].get<std::string>() == "PUG", "class name table should expose Pugilist at class 2");
    BAHAMUT_REQUIRE(fisher[2].get<std::string>() == "Fisher", "class name table should expose Fisher at class 41");
    BAHAMUT_REQUIRE((whiteMage[2].get<std::string>() == "White Mage" && whiteMage[3].get<int>() == 23), "job name table should expose White Mage at job 27 with base class 23");
}

TEST_CASE("Lua host loads the equipment parameter projection", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    BAHAMUT_REQUIRE(host.StartupSucceeded(), "Lua host should load equipment parameter projection");

    sol::state_view                state(host.RawState());
    sol::protected_function_result result = state.safe_script(
        "local ids, values = bahamut.equipmentParameters.combine("
        "3900000, 2, {10, 20, 10, -1, -1, -1, -1, -1}, "
        "{1, 2, 3, 0, 0, 0, 0, 0}) "
        "return #ids == 2 and ids[1] == 10 and values[1] == 4 "
        "and ids[2] == 20 and values[2] == 2",
        sol::script_pass_on_error);
    BAHAMUT_REQUIRE(result.valid(), "Lua host should execute equipment parameter projection");

    BAHAMUT_REQUIRE(result.get<bool>(), "Lua host should preserve equipment parameter combination order");
}

TEST_CASE("Lua host preloads the global script", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(ScriptsRoot());
    bahamut::lua::LuaHostStatus status      = host.PreloadGlobalScript();
    std::optional<double>       activeState = host.GetGlobalNumber("bahamut.actorState.ACTIVE");

    BAHAMUT_REQUIRE(status.Succeeded(), "Lua host should preload scripts/global.lua");
    BAHAMUT_REQUIRE(IsGlobalFunction(host, "wait"), "Lua host preload should expose global wait helper");
    BAHAMUT_REQUIRE((activeState.has_value() && *activeState == 2.0), "Lua host preload should expose global constants");
}

TEST_CASE("Lua host preload uses the require cache", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(PreloadFixtureRoot());
    bahamut::lua::LuaHostStatus preload       = host.PreloadGlobalScript();
    bahamut::lua::LuaHostStatus secondPreload = host.PreloadGlobalScript();
    bahamut::lua::LuaHostStatus scriptLoad    = host.LoadScript("script_requires_global");

    std::optional<double> loadCount      = host.GetGlobalNumber("GLOBAL_LOAD_COUNT");
    std::optional<double> localSeenCount = host.GetGlobalNumber("LOCAL_SCRIPT_SEES_GLOBAL");

    BAHAMUT_REQUIRE(preload.Succeeded(), "Lua host fixture should preload global");
    BAHAMUT_REQUIRE(secondPreload.Succeeded(), "Lua host fixture should allow repeated preload");
    BAHAMUT_REQUIRE(scriptLoad.Succeeded(), "Lua host fixture should load script with require");
    BAHAMUT_REQUIRE((loadCount.has_value() && *loadCount == 1.0), "Lua host preload should use package.loaded cache");
    BAHAMUT_REQUIRE((localSeenCount.has_value() && *localSeenCount == 1.0), "Lua script require should observe cached global module");
}

TEST_CASE("Lua host resume accepts a global that completes", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ResumeCompletionFixtureRoot());
    BAHAMUT_REQUIRE(IsGlobalFunction(host, "returnsFromResume"), "resume-completion fixture should load the returning global");

    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Number(5.0)
    };
    bahamut::lua::LuaCoroutineResult result = host.StartGlobalCoroutine("returnsFromResume", arguments);

    BAHAMUT_REQUIRE(result.Succeeded(), "a global that returns should resume to success, not CoroutineFailed");
    BAHAMUT_REQUIRE(result.completed, "a returning global should report completion");
    BAHAMUT_REQUIRE(!result.waitReason.has_value(), "a returning global should carry no wait reason");
}

TEST_CASE("Lua host classifies wait yields", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(ScriptsRoot());
    bahamut::lua::LuaHostStatus status = host.PreloadGlobalScript();
    BAHAMUT_REQUIRE(status.Succeeded(), "Lua host wait test should load global script");

    const std::array<bahamut::lua::LuaCallbackArgument, 1> waitArguments = {
        bahamut::lua::LuaCallbackArgument::Number(2.5)
    };
    bahamut::lua::LuaCoroutineResult wait = host.StartGlobalCoroutine("wait", waitArguments);
    static_cast<void>(host.ReleaseCoroutine(wait.coroutineId));
    const std::array<bahamut::lua::LuaCallbackArgument, 1> signalArguments = {
        bahamut::lua::LuaCallbackArgument::String("door_open")
    };
    bahamut::lua::LuaCoroutineResult signal =
        host.StartGlobalCoroutine("waitForSignal", signalArguments);
    static_cast<void>(host.ReleaseCoroutine(signal.coroutineId));
    const std::array<bahamut::lua::LuaCallbackArgument, 2> alternateArguments = {
        bahamut::lua::LuaCallbackArgument::String("playerAttack"),
        bahamut::lua::LuaCallbackArgument::String("battleComplete"),
    };
    bahamut::lua::LuaCoroutineResult alternate =
        host.StartGlobalCoroutine("waitForSignalOr", alternateArguments);
    static_cast<void>(host.ReleaseCoroutine(alternate.coroutineId));

    BAHAMUT_REQUIRE(wait.Succeeded(), "Lua host should resume wait coroutine");
    BAHAMUT_REQUIRE(wait.waitReason == bahamut::lua::LuaWaitReason::Time, "Lua host should classify _WAIT_TIME");
    BAHAMUT_REQUIRE((wait.numberValue.has_value() && *wait.numberValue == 2.5), "Lua host should preserve wait seconds");
    BAHAMUT_REQUIRE(signal.Succeeded(), "Lua host should resume waitForSignal coroutine");
    BAHAMUT_REQUIRE(signal.waitReason == bahamut::lua::LuaWaitReason::Signal, "Lua host should classify _WAIT_SIGNAL");
    BAHAMUT_REQUIRE((signal.stringValue.has_value() && *signal.stringValue == "door_open"), "Lua host should preserve wait signal");
    BAHAMUT_REQUIRE(alternate.Succeeded(), "Lua host should resume waitForSignalOr coroutine");
    BAHAMUT_REQUIRE(alternate.waitReason == bahamut::lua::LuaWaitReason::Signal, "Lua host should classify waitForSignalOr as a signal wait");
    BAHAMUT_REQUIRE((alternate.stringValue.has_value() && *alternate.stringValue == "playerAttack"), "Lua host should preserve the primary signal");
    BAHAMUT_REQUIRE((alternate.alternateStringValue.has_value() && *alternate.alternateStringValue == "battleComplete"), "Lua host should preserve the alternate signal");
}

TEST_CASE("Lua host retains an event coroutine", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(PreloadFixtureRoot());
    bahamut::lua::LuaHostStatus status = host.PreloadGlobalScript();
    BAHAMUT_REQUIRE(status.Succeeded(), "Lua host event wait test should load global script");

    const std::array<bahamut::lua::LuaCallbackArgument, 1> startArguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", 0x1234) },
            {})
    };
    bahamut::lua::LuaCoroutineResult wait =
        host.StartGlobalCoroutine("waitForEvent", startArguments);
    const std::uint64_t coroutineId = wait.coroutineId;

    const std::array<bahamut::lua::LuaCallbackArgument, 2> resumeArguments = {
        bahamut::lua::LuaCallbackArgument::Number(7.0),
        bahamut::lua::LuaCallbackArgument::String("accepted")
    };
    bahamut::lua::LuaCoroutineResult resumed =
        host.ResumeCoroutine(coroutineId, resumeArguments);

    BAHAMUT_REQUIRE(wait.Succeeded(), "Lua host should start event coroutine");
    BAHAMUT_REQUIRE(!wait.completed, "Lua host event coroutine should pause");
    BAHAMUT_REQUIRE(wait.waitReason == bahamut::lua::LuaWaitReason::Event, "Lua host should classify retained _WAIT_EVENT");
    BAHAMUT_REQUIRE((wait.actorIdValue.has_value() && *wait.actorIdValue == 0x1234), "Lua host should preserve event wait actor id");
    BAHAMUT_REQUIRE(coroutineId != 0, "Lua host should assign retained coroutine id");
    BAHAMUT_REQUIRE(resumed.Succeeded(), "Lua host should resume event coroutine");
    BAHAMUT_REQUIRE(resumed.completed, "Lua host resumed coroutine should complete");
    BAHAMUT_REQUIRE(!host.HasCoroutine(coroutineId), "Lua host should release completed event coroutine");
    BAHAMUT_REQUIRE(resumed.returnValues.size() == 2, "Lua host should preserve resumed return values");
    BAHAMUT_REQUIRE((resumed.returnValues[0].type == bahamut::lua::LuaCallbackArgumentType::Number && resumed.returnValues[0].numberValue == 7.0), "Lua host should preserve resumed number value");
    BAHAMUT_REQUIRE((resumed.returnValues[1].type == bahamut::lua::LuaCallbackArgumentType::String && resumed.returnValues[1].stringValue == "accepted"), "Lua host should preserve resumed string value");
}

TEST_CASE("Lua host runs the callClientFunction coroutine flow", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(PreloadFixtureRoot());
    bahamut::lua::LuaHostStatus status = host.PreloadGlobalScript();
    BAHAMUT_REQUIRE(status.Succeeded(), "Lua host callClientFunction test should load global script");

    const std::array<bahamut::lua::LuaCallbackArgument, 1> startArguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", 0x1234) },
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("runEventFunction") })
    };
    bahamut::lua::LuaCoroutineResult wait =
        host.StartCoroutineAndReadArgumentTable(
            GlobalFunction(host, "runClientFunctionFlow"),
            startArguments,
            0,
            {});
    const std::uint64_t coroutineId = wait.coroutineId;

    const std::array<bahamut::lua::LuaCallbackArgument, 2> resumeArguments = {
        bahamut::lua::LuaCallbackArgument::Number(2.0),
        bahamut::lua::LuaCallbackArgument::String("done")
    };
    bahamut::lua::LuaCoroutineResult resumed =
        host.ResumeCoroutine(coroutineId, resumeArguments);

    BAHAMUT_REQUIRE(wait.Succeeded(), "Lua host should run callClientFunction flow");
    BAHAMUT_REQUIRE(wait.waitReason == bahamut::lua::LuaWaitReason::Event, "Lua host callClientFunction should pause on _WAIT_EVENT");
    BAHAMUT_REQUIRE((wait.actorIdValue.has_value() && *wait.actorIdValue == 0x1234), "Lua host callClientFunction should preserve wait actor id");
    BAHAMUT_REQUIRE(wait.recordedCalls.size() == 1, "Lua host should capture RunEventFunction before event wait");
    BAHAMUT_REQUIRE(wait.recordedCalls[0].name == "runEventFunction", "Lua host should capture callClientFunction RunEventFunction name");
    BAHAMUT_REQUIRE(wait.recordedCalls[0].arguments.size() == 3, "Lua host should capture callClientFunction RunEventFunction args");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::String && wait.recordedCalls[0].arguments[0].stringValue == "openChoice"), "Lua host should preserve client function name");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && wait.recordedCalls[0].arguments[1].numberValue == 12.0), "Lua host should preserve client number param");
    BAHAMUT_REQUIRE((wait.recordedCalls[0].arguments[2].type == bahamut::lua::LuaCallbackArgumentType::String && wait.recordedCalls[0].arguments[2].stringValue == "start"), "Lua host should preserve client string param");
    BAHAMUT_REQUIRE(resumed.Succeeded(), "Lua host should resume callClientFunction flow");
    BAHAMUT_REQUIRE(resumed.completed, "Lua host callClientFunction coroutine should complete after event update");
    BAHAMUT_REQUIRE(resumed.recordedCalls.size() == 1, "Lua host should capture continuation RunEventFunction");
    BAHAMUT_REQUIRE(resumed.recordedCalls[0].arguments.size() == 3, "Lua host should capture continuation args");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::String && resumed.recordedCalls[0].arguments[0].stringValue == "afterChoice"), "Lua host should preserve continuation function name");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && resumed.recordedCalls[0].arguments[1].numberValue == 2.0), "Lua host should preserve event update number result");
    BAHAMUT_REQUIRE((resumed.recordedCalls[0].arguments[2].type == bahamut::lua::LuaCallbackArgumentType::String && resumed.recordedCalls[0].arguments[2].stringValue == "done"), "Lua host should preserve event update string result");
    BAHAMUT_REQUIRE(resumed.returnValues.size() == 2, "Lua host should return callClientFunction event results");
    BAHAMUT_REQUIRE(!host.HasCoroutine(coroutineId), "Lua host should release completed callClientFunction coroutine");
}

TEST_CASE("Lua host provides the bit library", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::state_view       state(host.RawState());

    sol::protected_function_result shifted = state.safe_script(
        "return bit.lshift(8, 24)", sol::script_pass_on_error);

    BAHAMUT_REQUIRE(shifted.valid(), "Lua host should expose the global bit table to scripts");
    BAHAMUT_REQUIRE(shifted.get<double>() == 134217728.0, "Lua host bit.lshift should shift 32-bit values");
}

bool IsEnumMemberName(std::string_view value)
{
    if (value.empty() || value.front() < 'A' || value.front() > 'Z')
    {
        return false;
    }

    for (const char ch : value)
    {
        if ((ch < 'A' || ch > 'Z') && (ch < '0' || ch > '9') && ch != '_')
        {
            return false;
        }
    }
    return true;
}

TEST_CASE("Lua loaded enum members are all present", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    BAHAMUT_REQUIRE(host.StartupSucceeded(), "Lua enum member check requires a successful startup");

    std::error_code errorCode;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(ScriptsRoot() / "enum", errorCode))
    {
        if (!entry.is_regular_file(errorCode) || entry.path().extension() != ".lua")
        {
            continue;
        }

        std::ifstream              input(entry.path());
        std::string                enumPath;
        std::vector<std::string>   nestedPath;
        std::optional<std::string> pendingTable;
        std::string                line;
        while (std::getline(input, line))
        {
            constexpr std::string_view kEnumPrefix = "---@enum ";
            if (line.starts_with(kEnumPrefix))
            {
                enumPath = line.substr(kEnumPrefix.size());
                nestedPath.clear();
                pendingTable.reset();
                continue;
            }
            if (enumPath.empty())
            {
                continue;
            }

            const std::size_t first = line.find_first_not_of(" \t");
            if (first == std::string::npos)
            {
                continue;
            }
            if (pendingTable.has_value() && line[first] == '{')
            {
                nestedPath.push_back(*pendingTable);
                pendingTable.reset();
                continue;
            }
            if (line[first] == '}')
            {
                if (!nestedPath.empty())
                {
                    nestedPath.pop_back();
                }
                pendingTable.reset();
                continue;
            }

            const std::size_t equal = line.find('=', first);
            if (equal == std::string::npos)
            {
                continue;
            }
            const std::size_t end    = line.find_last_not_of(" \t", equal - 1);
            const std::string member = line.substr(first, end - first + 1);
            if (!IsEnumMemberName(member))
            {
                continue;
            }

            const std::size_t value = line.find_first_not_of(" \t", equal + 1);
            if (value == std::string::npos)
            {
                pendingTable = member;
                continue;
            }
            if (line[value] == '{')
            {
                nestedPath.push_back(member);
                pendingTable.reset();
                continue;
            }

            std::string path = enumPath;
            for (const std::string& component : nestedPath)
            {
                path += "." + component;
            }
            path += "." + member;
            const bool present = host.GetGlobalNumber(path).has_value() ||
                                 host.GetGlobalString(path).has_value();
            BAHAMUT_REQUIRE(present, entry.path().generic_string() + ": loaded enum member " + path + " must not be nil");
        }
    }

    BAHAMUT_REQUIRE(!errorCode, "Lua enum directory should be readable");
}

TEST_CASE("Lua host calls a global callback", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus load        = host.LoadScript("callbacks");
    bahamut::lua::LuaHostStatus firstCall   = host.CallGlobalFunction("init");
    bahamut::lua::LuaHostStatus secondCall  = host.CallGlobalFunction("init");
    bahamut::lua::LuaHostStatus missingCall = host.CallGlobalFunction("not_here");
    bahamut::lua::LuaHostStatus failingCall = host.CallGlobalFunction("fail");
    std::optional<double>       callCount   = host.GetGlobalNumber("CALLBACK_COUNT");

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load callback fixture");
    BAHAMUT_REQUIRE(firstCall.Succeeded(), "Lua host should call fixture init callback");
    BAHAMUT_REQUIRE(secondCall.Succeeded(), "Lua host should call fixture init callback twice");
    BAHAMUT_REQUIRE((callCount.has_value() && *callCount == 2.0), "Lua host callback should mutate script globals");
    BAHAMUT_REQUIRE(!missingCall.Succeeded(), "Lua host should reject missing callback");
    BAHAMUT_REQUIRE(missingCall.error == bahamut::lua::LuaHostError::MissingGlobal, "Lua host should report missing callback as MissingGlobal");
    BAHAMUT_REQUIRE(!failingCall.Succeeded(), "Lua host should reject failing callback");
    BAHAMUT_REQUIRE(failingCall.error == bahamut::lua::LuaHostError::ScriptCallFailed, "Lua host should report failing callback as ScriptCallFailed");
}

TEST_CASE("Lua host clears a global callback", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus load  = host.LoadScript("callbacks");
    bahamut::lua::LuaHostStatus clear = host.ClearGlobal("init");
    bahamut::lua::LuaHostStatus call  = host.CallGlobalFunction("init");

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load callback fixture before clear");
    BAHAMUT_REQUIRE(clear.Succeeded(), "Lua host should clear a global callback");
    BAHAMUT_REQUIRE(!call.Succeeded(), "Lua host should reject cleared callback");
    BAHAMUT_REQUIRE(call.error == bahamut::lua::LuaHostError::MissingGlobal, "Lua host should report cleared callback as MissingGlobal");
}

TEST_CASE("Lua host passes callback arguments", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost                                  host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus                            load      = host.LoadScript("callbacks");
    const std::array<bahamut::lua::LuaCallbackArgument, 4> arguments = {
        bahamut::lua::LuaCallbackArgument::Nil(),
        bahamut::lua::LuaCallbackArgument::Nil(),
        bahamut::lua::LuaCallbackArgument::String("inspect"),
        bahamut::lua::LuaCallbackArgument::Number(17.0)
    };
    bahamut::lua::LuaHostStatus call = host.CallGlobalFunction("onEventStarted", arguments);

    std::optional<double> playerWasNil   = host.GetGlobalNumber("CALLBACK_PLAYER_WAS_NIL");
    std::optional<double> npcWasNil      = host.GetGlobalNumber("CALLBACK_NPC_WAS_NIL");
    std::optional<double> triggerMatched = host.GetGlobalNumber("CALLBACK_TRIGGER_MATCHED");
    std::optional<double> amountSeen     = host.GetGlobalNumber("CALLBACK_AMOUNT_SEEN");

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load argument callback fixture");
    BAHAMUT_REQUIRE(call.Succeeded(), "Lua host should call callback with arguments");
    BAHAMUT_REQUIRE((playerWasNil.has_value() && *playerWasNil == 1.0), "Lua host should pass nil player placeholder");
    BAHAMUT_REQUIRE((npcWasNil.has_value() && *npcWasNil == 1.0), "Lua host should pass nil npc placeholder");
    BAHAMUT_REQUIRE((triggerMatched.has_value() && *triggerMatched == 1.0), "Lua host should pass string trigger argument");
    BAHAMUT_REQUIRE((amountSeen.has_value() && *amountSeen == 17.0), "Lua host should pass numeric callback argument");
}

TEST_CASE("Lua host passes callback table arguments", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost                                  host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus                            load      = host.LoadScript("callbacks");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Table(
                  "charaWork",
                  { bahamut::lua::LuaCallbackTableField::Table(
                      "parameterSave",
                      { bahamut::lua::LuaCallbackTableField::Table(
                          "state_mainSkill",
                          { bahamut::lua::LuaCallbackTableField::NumberIndex(
                              0,
                              3.0) }) }) }),
              bahamut::lua::LuaCallbackTableField::Table(
                  "playerWork",
                  { bahamut::lua::LuaCallbackTableField::Number("tribe", 2.0) }) },
            { bahamut::lua::LuaCallbackTableFunction::Number("getZoneId", 23001.0),
              bahamut::lua::LuaCallbackTableFunction::Number("getPlaytime", 900.0),
              bahamut::lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet(
                  "hasQuest",
                  { 110001 }),
              bahamut::lua::LuaCallbackTableFunction::Nil("setHomePoint"),
              bahamut::lua::LuaCallbackTableFunction::Nil("addDirector"),
              bahamut::lua::LuaCallbackTableFunction::Nil("setLoginDirector"),
              bahamut::lua::LuaCallbackTableFunction::Nil("kickEvent"),
              bahamut::lua::LuaCallbackTableFunction::Table(
                  "getZone",
                  { bahamut::lua::LuaCallbackTableFunction::Table(
                      "createDirector",
                      { bahamut::lua::LuaCallbackTableFunction::Nil("startDirector") }) }),
              bahamut::lua::LuaCallbackTableFunction::Table(
                  "getQuest",
                  { bahamut::lua::LuaCallbackTableFunction::Nil("clearQuestData"),
                    bahamut::lua::LuaCallbackTableFunction::Nil("clearQuestFlags") }),
              bahamut::lua::LuaCallbackTableFunction::Table(
                  "getItemPackage",
                  { bahamut::lua::LuaCallbackTableFunction::Nil("addItem") }),
              bahamut::lua::LuaCallbackTableFunction::Table(
                  "getEquipment",
                  { bahamut::lua::LuaCallbackTableFunction::Nil("set") }) })
    };
    bahamut::lua::LuaHostStatus call = host.CallGlobalFunction("inspectPlayer", arguments);

    std::optional<double> zoneId   = host.GetGlobalNumber("CALLBACK_PLAYER_ZONE_ID");
    std::optional<double> playTime = host.GetGlobalNumber("CALLBACK_PLAYER_PLAY_TIME");
    std::optional<double> hasQuest = host.GetGlobalNumber("CALLBACK_PLAYER_HAS_QUEST");
    std::optional<double> hasOtherQuest =
        host.GetGlobalNumber("CALLBACK_PLAYER_HAS_OTHER_QUEST");
    std::optional<double> mainSkill    = host.GetGlobalNumber("CALLBACK_PLAYER_MAIN_SKILL");
    std::optional<double> tribe        = host.GetGlobalNumber("CALLBACK_PLAYER_TRIBE");
    std::optional<double> setHomepoint = host.GetGlobalNumber("CALLBACK_PLAYER_SET_HOMEPOINT");
    std::optional<double> directorFlow = host.GetGlobalNumber("CALLBACK_PLAYER_DIRECTOR_FLOW");

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load table callback fixture");
    BAHAMUT_REQUIRE(call.Succeeded(), "Lua host should call callback with table argument");
    BAHAMUT_REQUIRE((zoneId.has_value() && *zoneId == 23001.0), "Lua host callback table should expose numeric methods");
    BAHAMUT_REQUIRE((playTime.has_value() && *playTime == 900.0), "Lua host callback table should ignore method arguments");
    BAHAMUT_REQUIRE((hasQuest.has_value() && *hasQuest == 1.0), "Lua host callback table should expose argument-matched boolean methods");
    BAHAMUT_REQUIRE((hasOtherQuest.has_value() && *hasOtherQuest == 0.0), "Lua host callback table should reject unmatched number arguments");
    BAHAMUT_REQUIRE((mainSkill.has_value() && *mainSkill == 3.0), "Lua host callback table should expose nested indexed fields");
    BAHAMUT_REQUIRE((tribe.has_value() && *tribe == 2.0), "Lua host callback table should expose nested named fields");
    BAHAMUT_REQUIRE((setHomepoint.has_value() && *setHomepoint == 1.0), "Lua host callback table should expose nil-return and table-return methods");
    BAHAMUT_REQUIRE((directorFlow.has_value() && *directorFlow == 1.0), "Lua host callback table should expose nested director and quest methods");
}

TEST_CASE("Lua host returns callback values", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost           host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus     load   = host.LoadScript("callbacks");
    bahamut::lua::LuaCallbackResult result = host.CallFunctionWithResult(GlobalFunction(host, "returnValues"), {});

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load return callback fixture");
    BAHAMUT_REQUIRE(result.Succeeded(), "Lua host should call returning callback");
    BAHAMUT_REQUIRE(result.returnValues.size() == 4, "Lua host should preserve callback return count");
    BAHAMUT_REQUIRE(result.returnValues[0].type == bahamut::lua::LuaCallbackArgumentType::Nil, "Lua host should preserve nil return");
    BAHAMUT_REQUIRE((result.returnValues[1].type == bahamut::lua::LuaCallbackArgumentType::Boolean && result.returnValues[1].boolValue), "Lua host should preserve boolean return");
    BAHAMUT_REQUIRE((result.returnValues[2].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[2].numberValue == 12.0), "Lua host should preserve numeric return");
    BAHAMUT_REQUIRE((result.returnValues[3].type == bahamut::lua::LuaCallbackArgumentType::String && result.returnValues[3].stringValue == "done"), "Lua host should preserve string return");
}

TEST_CASE("Lua host reads mutated callback table fields", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost                                  host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus                            load      = host.LoadScript("callbacks");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table({}, {})
    };
    const std::array<std::string_view, 4> fields = {
        "positionX",
        "positionY",
        "positionZ",
        "rotation"
    };
    bahamut::lua::LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable("writePlayerPosition", arguments, 0, fields);

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load callback operation fixture");
    BAHAMUT_REQUIRE(result.Succeeded(), "Lua host should call callback that mutates table");
    BAHAMUT_REQUIRE(result.numberFields.size() == 4, "Lua host should preserve requested number field count");
    BAHAMUT_REQUIRE((result.numberFields[0].value.has_value() && *result.numberFields[0].value == 1.25), "Lua host should read mutated positionX");
    BAHAMUT_REQUIRE((result.numberFields[1].value.has_value() && *result.numberFields[1].value == 2.5), "Lua host should read mutated positionY");
    BAHAMUT_REQUIRE((result.numberFields[2].value.has_value() && *result.numberFields[2].value == -3.75), "Lua host should read mutated positionZ");
    BAHAMUT_REQUIRE((result.numberFields[3].value.has_value() && *result.numberFields[3].value == 0.125), "Lua host should read mutated rotation");
}

TEST_CASE("Lua host records callback table calls", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost                                  host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus                            load      = host.LoadScript("callbacks");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            { bahamut::lua::LuaCallbackTableField::Number("actorId", 0x100) },
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("Recordable") })
    };
    bahamut::lua::LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable("recordPlayerCalls", arguments, 0, {});

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load callback recording fixture");
    BAHAMUT_REQUIRE(result.Succeeded(), "Lua host should call callback with recording table");
    BAHAMUT_REQUIRE(result.recordedCalls.size() == 1, "Lua host should capture one table method call");
    BAHAMUT_REQUIRE(result.recordedCalls[0].name == "Recordable", "Lua host should preserve recorded method name");
    BAHAMUT_REQUIRE(result.recordedCalls[0].arguments.size() == 5, "Lua host should preserve recorded method argument count");
    BAHAMUT_REQUIRE((result.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::ActorId && result.recordedCalls[0].arguments[0].actorId == 0x100), "Lua host should record table arguments by actor id");
    BAHAMUT_REQUIRE((result.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && result.recordedCalls[0].arguments[1].numberValue == 25061.0), "Lua host should record numeric call arguments");
    BAHAMUT_REQUIRE((result.recordedCalls[0].arguments[2].type == bahamut::lua::LuaCallbackArgumentType::String && result.recordedCalls[0].arguments[2].stringValue == "notice"), "Lua host should record string call arguments");
    BAHAMUT_REQUIRE((result.recordedCalls[0].arguments[3].type == bahamut::lua::LuaCallbackArgumentType::Boolean && result.recordedCalls[0].arguments[3].boolValue), "Lua host should record boolean call arguments");
    BAHAMUT_REQUIRE(result.recordedCalls[0].arguments[4].type == bahamut::lua::LuaCallbackArgumentType::Nil, "Lua host should preserve nil call arguments");
}

TEST_CASE("Lua host types the status effect owner as an actor", "[common][lua-runtime]")
{
    // A routed status-effect call must carry its owner as an actor: a number
    // owner cannot be told apart from the status id that follows it.
    bahamut::lua::LuaHost                                  host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus                            load      = host.LoadScript("callbacks");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            {},
            { bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId("removeStatusEffect", 777.0),
              bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId("addStatusEffect", 777.0),
              bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId("setMod", 777.0) })
    };
    bahamut::lua::LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable("recordTargetStatusCalls", arguments, 0, {});

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load callback recording fixture");
    BAHAMUT_REQUIRE(result.Succeeded(), "Lua host should call the status recording fixture");
    BAHAMUT_REQUIRE(result.recordedCalls.size() == 3, "Lua host should capture the three target calls");
    BAHAMUT_REQUIRE((result.recordedCalls[0].name == "removeStatusEffect" && result.recordedCalls[0].arguments.size() == 2 && result.recordedCalls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::ActorId && result.recordedCalls[0].arguments[0].actorId == 777U), "removeStatusEffect should record its owner as an actor");
    BAHAMUT_REQUIRE((result.recordedCalls[0].arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && result.recordedCalls[0].arguments[1].numberValue == 223129.0), "removeStatusEffect should keep the status id after the owner");
    BAHAMUT_REQUIRE((result.recordedCalls[1].name == "addStatusEffect" && result.recordedCalls[1].arguments.size() == 3 && result.recordedCalls[1].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::ActorId && result.recordedCalls[1].arguments[0].actorId == 777U), "addStatusEffect should record its owner as an actor");
    BAHAMUT_REQUIRE((result.recordedCalls[2].name == "setMod" && result.recordedCalls[2].arguments.size() == 3 && result.recordedCalls[2].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::Number && result.recordedCalls[2].arguments[0].numberValue == 777.0), "other owner calls should keep a number owner");
}

TEST_CASE("Lua host runs the equip command with an item record", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost                                  host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus                            load      = host.LoadScript("callbacks");
    const std::array<bahamut::lua::LuaCallbackArgument, 2> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            {},
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("changeEquipment"),
              bahamut::lua::LuaCallbackTableFunction::RecordCall("endEvent") }),
        bahamut::lua::LuaCallbackArgument::ItemRef(0x100, 0, 4, 0)
    };
    bahamut::lua::LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable(
            "inspectEquipCommandItemRecord", arguments, 0, {});

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load item callback fixture");
    BAHAMUT_REQUIRE(result.Succeeded(), "real EquipCommand should accept an item reference");
    BAHAMUT_REQUIRE(result.recordedCalls.size() == 2, "EquipCommand should emit one equipment change and end the event");
    BAHAMUT_REQUIRE((result.recordedCalls[0].name == "changeEquipment" && result.recordedCalls[0].arguments.size() == 3 && result.recordedCalls[0].arguments[0].numberValue == 0.0 && result.recordedCalls[0].arguments[1].numberValue == 0.0 && result.recordedCalls[0].arguments[2].numberValue == 4.0), "EquipCommand should preserve the equipment and inventory slots");
    BAHAMUT_REQUIRE(result.recordedCalls[1].name == "endEvent", "EquipCommand should end the client event");
}

TEST_CASE("Lua host mirrors currency accumulation on item add", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus load = host.LoadScript("callbacks");

    bahamut::lua::LuaCallbackItemPackageLookupEntry currency;
    currency.packageId = 99;
    currency.capacity  = 2;
    // Package ids do not decide accumulation. This package deliberately
    // disables it even though 99 is the historical currency id.
    currency.accumulatesByKey = false;
    currency.items            = {
        bahamut::lua::LuaCallbackItemPackageLookupItem{ 1000001, 100, 1 },
        bahamut::lua::LuaCallbackItemPackageLookupItem{ 1000200, 5, 1 }
    };

    bahamut::lua::LuaCallbackItemPackageLookupEntry normal;
    normal.packageId        = 0;
    normal.capacity         = 1;
    normal.accumulatesByKey = true;
    normal.items            = {
        bahamut::lua::LuaCallbackItemPackageLookupItem{ 8040001, 1, 1 }
    };

    bahamut::lua::LuaCallbackItemPackageLookupEntry unknownCapacity;
    unknownCapacity.packageId        = 1;
    unknownCapacity.capacity         = 0;
    unknownCapacity.accumulatesByKey = false;

    bahamut::lua::LuaCallbackItemPackageLookupEntry exclusiveStack;
    exclusiveStack.packageId        = 2;
    exclusiveStack.capacity         = 1;
    exclusiveStack.accumulatesByKey = false;
    exclusiveStack.items            = {
        bahamut::lua::LuaCallbackItemPackageLookupItem{ 8040003, 1, 1 }
    };

    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            {},
            { bahamut::lua::LuaCallbackTableFunction::ItemPackageLookupById(
                "getItemPackage",
                { currency, normal, unknownCapacity, exclusiveStack },
                { std::string("addItem"), std::string("addItems") },
                { bahamut::lua::LuaCallbackItemEntry{
                      1000001, "bounded item", "test", 1, 0, false, false },
                  bahamut::lua::LuaCallbackItemEntry{
                      1000200, "bounded item", "test", 1, 0, false, false },
                  bahamut::lua::LuaCallbackItemEntry{
                      8040001, "non-stacking item", "test", 1, 0, false, false },
                  bahamut::lua::LuaCallbackItemEntry{
                      8040002, "deferred-capacity item", "test", 1, 0, false, false },
                  bahamut::lua::LuaCallbackItemEntry{
                      8040003, "exclusive stack item", "test", 99, 0, false, true } }) })
    };

    bahamut::lua::LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable(
            "inspectItemPackageAdds", arguments, 0, {});

    std::optional<double> existingCurrency =
        host.GetGlobalNumber("ITEM_ADD_EXISTING_CURRENCY");
    std::optional<double> newCurrency       = host.GetGlobalNumber("ITEM_ADD_NEW_CURRENCY");
    std::optional<double> batchExisting     = host.GetGlobalNumber("ITEM_ADD_BATCH_EXISTING");
    std::optional<double> normalFull        = host.GetGlobalNumber("ITEM_ADD_NORMAL_FULL");
    std::optional<double> normalAccumulates = host.GetGlobalNumber("ITEM_ADD_NORMAL_ACCUMULATES");
    std::optional<double> zeroCapacity      = host.GetGlobalNumber("ITEM_ADD_ZERO_CAPACITY");
    std::optional<double> exclusiveAdd      = host.GetGlobalNumber("ITEM_ADD_EXCLUSIVE_STACK");

    std::size_t addItemCalls          = 0;
    std::size_t addItemsCalls         = 0;
    bool        recordedNewKey        = false;
    bool        recordedNormalPackage = false;
    bool        recordedZeroCapacity  = false;
    bool        recordedExclusive     = false;
    for (const auto& call : result.recordedCalls)
    {
        if (call.name == "addItem" && call.arguments.size() >= 2)
        {
            ++addItemCalls;
            if (call.arguments[1].numberValue == 1000005.0)
            {
                recordedNewKey = true;
            }
            if (call.arguments[0].numberValue == 0.0)
            {
                recordedNormalPackage = true;
            }
            if (call.arguments[0].numberValue == 1.0)
            {
                recordedZeroCapacity = true;
            }
            if (call.arguments[0].numberValue == 2.0)
            {
                recordedExclusive = true;
            }
        }
        else if (call.name == "addItems")
        {
            ++addItemsCalls;
        }
    }

    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load add-mirror fixture");
    BAHAMUT_REQUIRE(result.Succeeded(), "Lua host should run add-mirror callback");
    BAHAMUT_REQUIRE((existingCurrency.has_value() && *existingCurrency == 1.0), "a non-accumulating package should enforce stack and capacity");
    BAHAMUT_REQUIRE((newCurrency.has_value() && *newCurrency == 1.0), "a new key in a full non-accumulating package must report full");
    BAHAMUT_REQUIRE((batchExisting.has_value() && *batchExisting == 1.0), "an AddItems batch in a full non-accumulating package must report full");
    BAHAMUT_REQUIRE((normalFull.has_value() && *normalFull == 0.0), "a data-driven accumulating package should merge despite its item max stack");
    BAHAMUT_REQUIRE((normalAccumulates.has_value() && *normalAccumulates == 1.0), "runtime package tables should expose the accumulation rule");
    BAHAMUT_REQUIRE((zeroCapacity.has_value() && *zeroCapacity == 0.0), "zero capacity should defer fullness");
    BAHAMUT_REQUIRE((exclusiveAdd.has_value() && *exclusiveAdd == 0.0), "exclusive non-rare items should remain stackable");
    BAHAMUT_REQUIRE((addItemCalls == 3 && !recordedNewKey && recordedNormalPackage && recordedZeroCapacity && recordedExclusive), "only the data-driven accumulation, deferred-capacity, and exclusive stack grants should be recorded");
    BAHAMUT_REQUIRE(addItemsCalls == 0, "a failed AddItems batch must not be recorded");
}

TEST_CASE("Lua host installs a global callback function", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus global = host.SetGlobalCallbackFunction(
        bahamut::lua::LuaCallbackTableFunction::Table(
            "getWorldMaster",
            { bahamut::lua::LuaCallbackTableField::Number("actorId", 0x5FF80001) },
            {}));
    bahamut::lua::LuaHostStatus load = host.LoadScript("callbacks");
    bahamut::lua::LuaHostStatus call = host.CallGlobalFunction("inspectWorldMaster");

    std::optional<double> actorId = host.GetGlobalNumber("CALLBACK_WORLD_MASTER_ACTOR_ID");

    BAHAMUT_REQUIRE(global.Succeeded(), "Lua host should install global callback functions");
    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load global callback fixture");
    BAHAMUT_REQUIRE(call.Succeeded(), "Lua host should call script using global callback");
    BAHAMUT_REQUIRE((actorId.has_value() && *actorId == 0x5FF80001), "Lua host global callback should return table fields");
}

TEST_CASE("Lua host recipe materials lookup ignores selection order", "[common][lua-runtime]")
{
    bahamut::lua::LuaCallbackRecipeEntry lumberAndOil;
    lumberAndOil.id        = 2;
    lumberAndOil.materials = { 10008203, 10009216, 0, 0, 0, 0, 0, 0 };
    bahamut::lua::LuaCallbackRecipeEntry tripleStack;
    tripleStack.id        = 3;
    tripleStack.materials = { 10008003, 10008003, 10008003, 0, 0, 0, 0, 0 };

    bahamut::lua::LuaHost       host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus global = host.SetGlobalCallbackFunction(
        bahamut::lua::LuaCallbackTableFunction::Table(
            "getRecipeResolver",
            { bahamut::lua::LuaCallbackTableFunction::RecipeLookupByMats(
                "getRecipeFromMats",
                { lumberAndOil, tripleStack }) }));
    bahamut::lua::LuaHostStatus load = host.LoadScript("callbacks");
    bahamut::lua::LuaHostStatus call = host.CallGlobalFunction("inspectRecipeMats");

    BAHAMUT_REQUIRE(global.Succeeded(), "Lua host should install the recipe resolver global");
    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load recipe mats fixture");
    BAHAMUT_REQUIRE(call.Succeeded(), "Lua host should call recipe mats fixture");

    const auto idOf = [&host](const char* name)
    {
        const std::optional<double> value = host.GetGlobalNumber(name);
        return value.has_value() ? *value : -1.0;
    };
    BAHAMUT_REQUIRE(idOf("RECIPE_MATS_CATALOG_ORDER") == 2.0, "catalog-order materials should find the recipe");
    BAHAMUT_REQUIRE(idOf("RECIPE_MATS_REVERSED") == 2.0, "reversed selection order should find the same recipe");
    BAHAMUT_REQUIRE(idOf("RECIPE_MATS_GAPS") == 2.0, "empty slots between selections should not change the match");
    BAHAMUT_REQUIRE(idOf("RECIPE_MATS_MISSING") == 0.0, "a missing material occurrence must still refuse");
    BAHAMUT_REQUIRE(idOf("RECIPE_MATS_EXTRA") == 0.0, "an extra material occurrence must still refuse");
    BAHAMUT_REQUIRE(idOf("RECIPE_MATS_DUPLICATES") == 3.0, "a repeated material occurrence count should match");
    BAHAMUT_REQUIRE(idOf("RECIPE_MATS_SHORT_DUPLICATES") == 0.0, "too few repeated material occurrences must still refuse");
}

TEST_CASE("Lua host installs the actor lookup globals", "[common][lua-runtime]")
{
    std::vector<bahamut::lua::LuaCallbackActorLookupEntry> entries = {
        { "DftSea", 0xA0F00010 },
        { "PlaceDrivenCommand", 0xA0F055F7 }
    };

    bahamut::lua::LuaHost       host(CallbackFixtureRoot());
    bahamut::lua::LuaHostStatus nameGlobal = host.SetGlobalCallbackFunction(
        bahamut::lua::LuaCallbackTableFunction::ActorLookupByName(
            "getStaticActor",
            entries));
    bahamut::lua::LuaHostStatus idGlobal = host.SetGlobalCallbackFunction(
        bahamut::lua::LuaCallbackTableFunction::ActorLookupById(
            "getStaticActorById",
            entries));
    bahamut::lua::LuaHostStatus load = host.LoadScript("callbacks");
    bahamut::lua::LuaHostStatus call = host.CallGlobalFunction("inspectStaticActors");

    std::optional<double> nameActorId = host.GetGlobalNumber("CALLBACK_STATIC_NAME_ACTOR_ID");
    std::optional<double> nameMatched = host.GetGlobalNumber("CALLBACK_STATIC_NAME_MATCHED");
    std::optional<double> idActorId   = host.GetGlobalNumber("CALLBACK_STATIC_ID_ACTOR_ID");
    std::optional<double> idNameMatched =
        host.GetGlobalNumber("CALLBACK_STATIC_ID_NAME_MATCHED");
    std::optional<double> missingName =
        host.GetGlobalNumber("CALLBACK_STATIC_MISSING_NAME_WAS_NIL");
    std::optional<double> missingId =
        host.GetGlobalNumber("CALLBACK_STATIC_MISSING_ID_WAS_NIL");

    BAHAMUT_REQUIRE(nameGlobal.Succeeded(), "Lua host should install actor name lookup global");
    BAHAMUT_REQUIRE(idGlobal.Succeeded(), "Lua host should install actor id lookup global");
    BAHAMUT_REQUIRE(load.Succeeded(), "Lua host should load static actor lookup fixture");
    BAHAMUT_REQUIRE(call.Succeeded(), "Lua host should call static actor lookup fixture");
    BAHAMUT_REQUIRE((nameActorId.has_value() && *nameActorId == 0xA0F00010), "Lua host actor lookup should return actors by name");
    BAHAMUT_REQUIRE((nameMatched.has_value() && *nameMatched == 1.0), "Lua host actor lookup should expose actorName");
    BAHAMUT_REQUIRE((idActorId.has_value() && *idActorId == 0xA0F055F7), "Lua host actor lookup should return actors by id");
    BAHAMUT_REQUIRE((idNameMatched.has_value() && *idNameMatched == 1.0), "Lua host actor id lookup should expose actorName");
    BAHAMUT_REQUIRE((missingName.has_value() && *missingName == 1.0), "Lua host actor name lookup should return nil for missing names");
    BAHAMUT_REQUIRE((missingId.has_value() && *missingId == 1.0), "Lua host actor id lookup should return nil for missing ids");
}

TEST_CASE("Lua host reads init return values", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::function         initFn =
        host.ResolveFunctionFromActorTemplate("actor_templates/mapobj/MapObjStandard", "init");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Nil()
    };
    bahamut::lua::LuaCallbackResult result =
        host.CallFunctionWithResult(initFn, arguments);

    BAHAMUT_REQUIRE(initFn.valid(), "Lua host should resolve MapObjStandard.init from cache");
    BAHAMUT_REQUIRE(result.Succeeded(), "Lua host should call init for returns");
    BAHAMUT_REQUIRE(result.returnValues.size() == 6, "Lua host should preserve init return count");
    BAHAMUT_REQUIRE((result.returnValues[0].type == bahamut::lua::LuaCallbackArgumentType::Boolean && !result.returnValues[0].boolValue), "Lua host should preserve first init boolean");
    BAHAMUT_REQUIRE((result.returnValues[1].type == bahamut::lua::LuaCallbackArgumentType::Boolean && !result.returnValues[1].boolValue), "Lua host should preserve second init boolean");
    BAHAMUT_REQUIRE((result.returnValues[2].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[2].numberValue == 0.0), "Lua host should preserve first init number");
    BAHAMUT_REQUIRE((result.returnValues[3].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[3].numberValue == 0.0), "Lua host should preserve second init number");
    BAHAMUT_REQUIRE((result.returnValues[4].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[4].numberValue == 303.0), "Lua host should preserve init event id");
    BAHAMUT_REQUIRE((result.returnValues[5].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[5].numberValue == 10405.0), "Lua host should preserve init event flag");
}

TEST_CASE("Lua host calls the init callback", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::function         initFn =
        host.ResolveFunctionFromActorTemplate("actor_templates/populace/PopulaceStandard", "init");
    bahamut::lua::LuaCallbackResult init = host.CallFunctionWithResult(initFn, {});

    BAHAMUT_REQUIRE(initFn.valid(), "Lua host should resolve PopulaceStandard.init from cache");
    BAHAMUT_REQUIRE(init.Succeeded(), "Lua host should call init callback");
}

TEST_CASE("Lua host reports a missing script", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost       host(ScriptsRoot());
    bahamut::lua::LuaHostStatus status = host.LoadScript("missing/not_here");

    BAHAMUT_REQUIRE(!status.Succeeded(), "Lua host should reject missing scripts");
    BAHAMUT_REQUIRE(status.error == bahamut::lua::LuaHostError::ScriptResolveFailed, "Lua host should report script resolve failure");
    BAHAMUT_REQUIRE(status.resolveError == bahamut::lua::LuaScriptResolveError::NotFound, "Lua host should preserve resolver failure reason");
}

TEST_CASE("Lua host exposes the quest constants", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    std::optional<double> sunderedSkies =
        host.GetGlobalNumber("bahamut.quest.mainScenario.SUNDERED_SKIES");
    std::optional<double> shapelessMelody =
        host.GetGlobalNumber("bahamut.quest.mainScenario.SHAPELESS_MELODY");
    std::optional<double> flowersForAll =
        host.GetGlobalNumber("bahamut.quest.mainScenario.FLOWERS_FOR_ALL");
    std::optional<double> seeingTheSeers =
        host.GetGlobalNumber("bahamut.quest.side.SEEING_THE_SEERS");
    std::optional<double> wasteNotWantNot =
        host.GetGlobalNumber("bahamut.quest.side.WASTE_NOT_WANT_NOT");

    BAHAMUT_REQUIRE((sunderedSkies.has_value() && *sunderedSkies == 110005.0), "bahamut.quest.mainScenario.SUNDERED_SKIES should map to 110005");
    BAHAMUT_REQUIRE((shapelessMelody.has_value() && *shapelessMelody == 110001.0), "bahamut.quest.mainScenario.SHAPELESS_MELODY should map to 110001");
    BAHAMUT_REQUIRE((flowersForAll.has_value() && *flowersForAll == 110009.0), "bahamut.quest.mainScenario.FLOWERS_FOR_ALL should map to 110009");
    BAHAMUT_REQUIRE((seeingTheSeers.has_value() && *seeingTheSeers == 110674.0), "bahamut.quest.side.SEEING_THE_SEERS should map to 110674");
    BAHAMUT_REQUIRE((wasteNotWantNot.has_value() && *wasteNotWantNot == 110828.0), "bahamut.quest.side.WASTE_NOT_WANT_NOT should map to 110828");
}

TEST_CASE("Lua host loads the data tables", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    std::optional<double> limsaZone =
        host.GetGlobalNumber("bahamut.aetheryte.teleportPositions[1280001][5]");

    BAHAMUT_REQUIRE((limsaZone.has_value() && *limsaZone == 133.0), "bahamut.aetheryte.teleportPositions[1280001][5] should load 133 from scripts/data/");
}

TEST_CASE("Lua host loads the interaction classes", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::state_view       state(host.RawState());
    sol::object           actorNew    = state["Actor"]["new"];
    sol::object           questNew    = state["Quest"]["new"];
    sol::object           directorNew = state["Director"]["new"];

    BAHAMUT_REQUIRE(actorNew.is<sol::function>(), "Actor.new should load as a callable constructor");
    BAHAMUT_REQUIRE(questNew.is<sol::function>(), "Quest.new should load as a callable constructor");
    BAHAMUT_REQUIRE(directorNew.is<sol::function>(), "Director.new should load as a callable constructor");
}

TEST_CASE("Lua host auto-loads the quests tree", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost          host(ScriptsRoot());
    sol::state_view                state(host.RawState());
    sol::protected_function_result guildleveInit = state.safe_script(
        "local common = bahamut.director._byClassPath['Guildleve/GuildleveCommon']\n"
        "GUILDLEVE_INIT_PATH = common.init({ guildleveId = 12487 })\n"
        "GUILDLEVE_MISSING_DEFINITION_REJECTED = "
        "    pcall(function() common.init({ guildleveId = 99999 }) end) and 0 or 1\n"
        "local starters = {\n"
        "    3200,\n"
        "    3400,\n"
        "    3600,\n"
        "    4000,\n"
        "    4200,\n"
        "    4400,\n"
        "    4800,\n"
        "    5000,\n"
        "    5200,\n"
        "}\n"
        "GUILDLEVE_ADOPTED_STARTER_PATH = common.init({ guildleveId = 10801 })\n"
        "GUILDLEVE_ADOPTED_BLACK_BRUSH_PATH = common.init({ guildleveId = 11601 })\n"
        "GUILDLEVE_ADOPTED_BENTBRANCH_PATH = common.init({ guildleveId = 12401 })\n"
        "GUILDLEVE_STARTER_DEFINITIONS_MATCHED = 1\n"
        "local starterClass = '/Director/Guildleve/PrivateGLBattleGatherNormal'\n"
        "for _, starter in ipairs(starters) do\n"
        "    local guildleveId = starter\n"
        "    local definition = bahamut.guildleve._byId[guildleveId]\n"
        "    local source = 'scripts/guildleves/regional.lua'\n"
        "    if definition == nil or definition.guildleveId ~= guildleveId or\n"
        "        definition.category ~= 'regional' or definition._source ~= source or\n"
        "        definition.contentScript ~= 'content/Fieldcraft' or definition.directorClassPath ~= starterClass or\n"
        "        common.init({ guildleveId = guildleveId }) ~= starterClass then\n"
        "        GUILDLEVE_STARTER_DEFINITIONS_MATCHED = 0\n"
        "    end\n"
        "end\n"
        "GUILDLEVE_STARTER_INIT_PATH = common.init({ guildleveId = 3200 })\n",
        sol::script_pass_on_error);
    BAHAMUT_REQUIRE(guildleveInit.valid(), "GuildleveCommon init should resolve the authored Guildleve definition");

    std::optional<double> man0l0QuestId =
        host.GetGlobalNumber("bahamut.quest._byQuestId[110001].questId");
    std::optional<double> man0g0QuestId =
        host.GetGlobalNumber("bahamut.quest._byQuestId[110005].questId");
    std::optional<double> etc3g0QuestId =
        host.GetGlobalNumber("bahamut.quest._byQuestId[110674].questId");
    std::optional<std::string> openingDirectorClassPath =
        host.GetGlobalString(
            "bahamut.director._byClassPath.OpeningDirector.classPath");
    std::optional<std::string> guildleveCommonClassPath =
        host.GetGlobalString(
            "bahamut.director._byClassPath.Guildleve/GuildleveCommon.classPath");
    std::optional<double> celeritousImpetusId =
        host.GetGlobalNumber(
            "bahamut.guildleve._byId[12487].guildleveId");
    std::optional<std::string> celeritousImpetusDirector =
        host.GetGlobalString(
            "bahamut.guildleve._byId[12487].directorClassPath");
    std::optional<std::string> resolvedGuildleveDirector =
        host.GetGlobalString("GUILDLEVE_INIT_PATH");
    std::optional<double> missingGuildleveRejected =
        host.GetGlobalNumber("GUILDLEVE_MISSING_DEFINITION_REJECTED");
    std::optional<std::string> adoptedStarterPath =
        host.GetGlobalString("GUILDLEVE_ADOPTED_STARTER_PATH");
    std::optional<std::string> adoptedStarterSource =
        host.GetGlobalString("bahamut.guildleve._byId[10801]._source");
    std::optional<std::string> adoptedBlackBrushPath =
        host.GetGlobalString("GUILDLEVE_ADOPTED_BLACK_BRUSH_PATH");
    std::optional<std::string> adoptedBlackBrushSource =
        host.GetGlobalString("bahamut.guildleve._byId[11601]._source");
    std::optional<std::string> adoptedBentbranchPath =
        host.GetGlobalString("GUILDLEVE_ADOPTED_BENTBRANCH_PATH");
    std::optional<std::string> adoptedBentbranchSource =
        host.GetGlobalString("bahamut.guildleve._byId[12401]._source");
    std::optional<double> starterDefinitionsMatched =
        host.GetGlobalNumber("GUILDLEVE_STARTER_DEFINITIONS_MATCHED");
    std::optional<std::string> starterInitPath =
        host.GetGlobalString("GUILDLEVE_STARTER_INIT_PATH");
    BAHAMUT_REQUIRE((man0l0QuestId.has_value() && *man0l0QuestId == 110001.0), "Man0l0 entity should register questId=110001 after auto-load");
    BAHAMUT_REQUIRE((man0g0QuestId.has_value() && *man0g0QuestId == 110005.0), "Man0g0 entity should register questId=110005 after auto-load");
    BAHAMUT_REQUIRE((etc3g0QuestId.has_value() && *etc3g0QuestId == 110674.0), "Etc3g0 entity should register questId=110674 after auto-load");
    BAHAMUT_REQUIRE((openingDirectorClassPath.has_value() && *openingDirectorClassPath == "OpeningDirector"), "OpeningDirector entity should register in _byClassPath after auto-load");
    BAHAMUT_REQUIRE((guildleveCommonClassPath.has_value() && *guildleveCommonClassPath == "Guildleve/GuildleveCommon"), "Guildleve/GuildleveCommon should register after the guildleves/ startup walk");
    BAHAMUT_REQUIRE((celeritousImpetusId.has_value() && *celeritousImpetusId == 12487.0), "Necrologos: Celeritous Impetus should register after the guildleves/ startup walk");
    BAHAMUT_REQUIRE((celeritousImpetusDirector.has_value() && *celeritousImpetusDirector == "/Director/Guildleve/PrivateGLBattleOrbNormal"), "Necrologos: Celeritous Impetus should retain its client Director class path");
    BAHAMUT_REQUIRE(resolvedGuildleveDirector == celeritousImpetusDirector, "GuildleveCommon should dispatch through the authored definition");
    BAHAMUT_REQUIRE(missingGuildleveRejected == 1.0, "GuildleveCommon should reject an id without authored content");
    BAHAMUT_REQUIRE((adoptedStarterPath == "/Director/Guildleve/PrivateGLBattleSweepNormal" && adoptedStarterSource == "scripts/guildleves/regional.lua"), "applied starter 10801 should dispatch through its regional registration");
    BAHAMUT_REQUIRE((adoptedBlackBrushPath == "/Director/Guildleve/PrivateGLBattleSweepNormal" && adoptedBlackBrushSource == "scripts/guildleves/regional.lua"), "applied starter 11601 should dispatch through its regional registration");
    BAHAMUT_REQUIRE((adoptedBentbranchPath == "/Director/Guildleve/PrivateGLBattleSweepNormal" && adoptedBentbranchSource == "scripts/guildleves/regional.lua"), "applied starter 12401 should dispatch through its regional registration");
    BAHAMUT_REQUIRE(starterDefinitionsMatched == 1.0, "admitted Fieldcraft starters should retain their registration, content route and Director class");
    BAHAMUT_REQUIRE(starterInitPath == "/Director/Guildleve/PrivateGLBattleGatherNormal", "GuildleveCommon should dispatch starter 3200 through its authored definition");
}

TEST_CASE("Lua host auto-loads the mob actor templates", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/mob/WolfStandard", "init").valid(), "WolfStandard should register in bahamut.actorTemplate._byClassPath at startup");
}

TEST_CASE("Lua host loads the MapObjPortDoor template", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    sol::function         initFn =
        host.ResolveFunctionFromActorTemplate("actor_templates/mapobj/MapObjPortDoor", "init");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Nil()
    };
    bahamut::lua::LuaCallbackResult result =
        host.CallFunctionWithResult(initFn, arguments);

    BAHAMUT_REQUIRE(initFn.valid(), "Lua host should resolve MapObjPortDoor.init from cache");
    BAHAMUT_REQUIRE(result.Succeeded(), "Lua host should call MapObjPortDoor.init");
    BAHAMUT_REQUIRE(result.returnValues.size() == 6, "MapObjPortDoor should return the six-value DoorStandard init shape");
    BAHAMUT_REQUIRE((result.returnValues[0].type == bahamut::lua::LuaCallbackArgumentType::Boolean && !result.returnValues[0].boolValue), "MapObjPortDoor should leave its first actor flag false");
    BAHAMUT_REQUIRE((result.returnValues[1].type == bahamut::lua::LuaCallbackArgumentType::Boolean && !result.returnValues[1].boolValue), "MapObjPortDoor should leave its second actor flag false");
    BAHAMUT_REQUIRE((result.returnValues[2].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[2].numberValue == 0.0), "MapObjPortDoor should leave its first numeric field zero");
    BAHAMUT_REQUIRE((result.returnValues[3].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[3].numberValue == 0.0), "MapObjPortDoor should leave its second numeric field zero");
    BAHAMUT_REQUIRE((result.returnValues[4].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[4].numberValue == 0.0), "MapObjPortDoor should leave its event id zero");
    BAHAMUT_REQUIRE((result.returnValues[5].type == bahamut::lua::LuaCallbackArgumentType::Number && result.returnValues[5].numberValue == 0.0), "MapObjPortDoor should leave its event flag zero");
}

TEST_CASE("Lua host populace fallback uses the concrete zone", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    static_cast<void>(host.EnsureZoneLoaded("Gridania"));
    static_cast<void>(host.EnsureZoneLoaded("Limsa_Lominsa"));

    sol::state_view                state(host.RawState());
    sol::protected_function_result setup = state.script(
        "bahamut.npc.register(133, 'ZoneFallbackNpc', { defaultTalk = { actor = 'L', eventName = 'limsaFallback' } })\n"
        "bahamut.npc.register(155, 'ZoneFallbackNpc', { defaultTalk = { actor = 'G', eventName = 'gridaniaFallback' } })\n"
        "FALLBACK_EVENT = nil\n"
        "function callClientFunction(_, _, _, _, eventName) FALLBACK_EVENT = eventName end\n"
        "function getStaticActor(actor) return actor end\n"
        "function runZoneFallback(zoneId, handler)\n"
        "    local player = { getZoneId = function() return zoneId end, endEvent = function() end }\n"
        "    local npc = { actorName = 'ZoneFallbackNpc', getActorClassId = function() return 1 end }\n"
        "    handler(player, npc)\n"
        "end\n");
    BAHAMUT_REQUIRE(setup.valid(), "zone fallback fixture should install Lua helpers");

    sol::function handler = host.ResolveFunctionFromActorTemplate(
        "actor_templates/populace/PopulaceStandard", "onEventStarted");
    state["zoneFallbackHandler"]         = handler;
    sol::protected_function_result limsa = state.script(
        "runZoneFallback(133, zoneFallbackHandler)");
    const std::optional<std::string> limsaEvent =
        host.GetGlobalString("FALLBACK_EVENT");
    sol::protected_function_result gridania = state.script(
        "runZoneFallback(155, zoneFallbackHandler)");
    const std::optional<std::string> gridaniaEvent =
        host.GetGlobalString("FALLBACK_EVENT");

    BAHAMUT_REQUIRE(handler.valid(), "PopulaceStandard should resolve onEventStarted");
    BAHAMUT_REQUIRE((limsa.valid() && limsaEvent.has_value() && *limsaEvent == "limsaFallback"), "PopulaceStandard should use the Limsa zone default");
    BAHAMUT_REQUIRE((gridania.valid() && gridaniaEvent.has_value() && *gridaniaEvent == "gridaniaFallback"), "PopulaceStandard should use the Gridania zone default");
}

TEST_CASE("Lua host keeps the NPC fallback zone scoped", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());

    const std::optional<std::string> preEnsureVnabyano =
        host.GetGlobalString(
            "bahamut.npc._byZoneId[155].vnabyano.defaultTalk.eventName");

    static_cast<void>(host.EnsureZoneLoaded("Gridania"));
    static_cast<void>(host.EnsureZoneLoaded("Limsa_Lominsa"));
    static_cast<void>(host.EnsureZoneLoaded("Eastern_La_Noscea"));

    std::optional<std::string> vnabyanoEventName =
        host.GetGlobalString(
            "bahamut.npc._byZoneId[155].vnabyano.defaultTalk.eventName");
    std::optional<std::string> vnabyanoActor =
        host.GetGlobalString(
            "bahamut.npc._byZoneId[155].vnabyano.defaultTalk.actor");
    std::optional<std::string> frailoiseEventName =
        host.GetGlobalString(
            "bahamut.npc._byZoneId[133].frailoise.defaultTalk.eventName");
    std::optional<std::string> frailoiseOtherZoneEventName =
        host.GetGlobalString(
            "bahamut.npc._byZoneId[230].frailoise.defaultTalk.eventName");
    std::optional<std::string> vnabyanoSource =
        host.GetGlobalString(
            "bahamut.npc._byZoneId[155].vnabyano._source");
    std::optional<std::string> frailoiseSource =
        host.GetGlobalString(
            "bahamut.npc._byZoneId[133].frailoise._source");
    sol::state_view state(host.RawState());
    sol::object     filenameRegistry =
        state["bahamut"]["npc"]["_byActorName"];
    const bahamut::lua::LuaHostStatus childStatus = host.LoadScriptCached(
        "zones/Gridania/npcs/Vkorolon");
    sol::function childHook = host.ResolveFunctionFromScriptCache(
        "zones/Gridania/npcs/Vkorolon",
        "onEventStarted");

    BAHAMUT_REQUIRE(!preEnsureVnabyano.has_value(), "NPC registry should be empty until EnsureZoneLoaded fires");
    BAHAMUT_REQUIRE((vnabyanoEventName.has_value() && *vnabyanoEventName == "defaultTalkWithVnabyano_001"), "Vnabyano declarative entity should register defaultTalk event name");
    BAHAMUT_REQUIRE((vnabyanoActor.has_value() && *vnabyanoActor == "DftFst"), "Vnabyano declarative entity should register Gridania default actor");
    BAHAMUT_REQUIRE((frailoiseEventName.has_value() && *frailoiseEventName == "defaultTalkWithFrailoise_001"), "Frailoise declarative entity should register defaultTalk event name");
    BAHAMUT_REQUIRE((frailoiseOtherZoneEventName.has_value() && *frailoiseOtherZoneEventName == "defaultTalkWithFrailoise_001"), "Frailoise defaults should be available in both Limsa zone ids");
    BAHAMUT_REQUIRE((vnabyanoSource.has_value() && *vnabyanoSource == "scripts/zones/Gridania/DefaultActions.lua"), "Vnabyano registry entry should track its source defaults file");
    BAHAMUT_REQUIRE((frailoiseSource.has_value() && *frailoiseSource == "scripts/zones/Limsa_Lominsa/DefaultActions.lua"), "Frailoise registry entry should track its source defaults file");
    BAHAMUT_REQUIRE((!filenameRegistry.valid() || filenameRegistry.get_type() == sol::type::nil), "per-NPC files should not populate a filename fallback registry");
    BAHAMUT_REQUIRE((childStatus.Succeeded() && childHook.valid()), "per-NPC hooks should remain directly resolvable as child scripts");
}

TEST_CASE("Lua host quest dispatch cache reports registered entries", "[common][lua-runtime]")
{
    bahamut::lua::LuaHost host(QuestDispatchFixtureRoot());

    const bool hasQuest     = host.HasCachedQuestById(8001);
    const bool missQuest    = host.HasCachedQuestById(9999);
    const bool hasDirector  = host.HasCachedDirectorEntity("Test/TestDirector");
    const bool missDirector = host.HasCachedDirectorEntity("Missing/Director");

    sol::function questFn =
        host.ResolveFunctionFromQuestById(8001, "onCreateContentArea");
    bahamut::lua::LuaCallbackResult questCall = host.CallFunctionWithResult(questFn, {});

    sol::function directorFn =
        host.ResolveFunctionFromDirectorEntity("Test/TestDirector", "onCreateContentArea");
    bahamut::lua::LuaCallbackResult directorCall = host.CallFunctionWithResult(directorFn, {});

    sol::function missingFn =
        host.ResolveFunctionFromQuestById(8001, "onMissingFunction");
    sol::function missingQuestFn =
        host.ResolveFunctionFromQuestById(9999, "onCreateContentArea");

    BAHAMUT_REQUIRE(hasQuest, "HasCachedQuestById should return true for registered quest id");
    BAHAMUT_REQUIRE(!missQuest, "HasCachedQuestById should return false for unknown quest id");
    BAHAMUT_REQUIRE(hasDirector, "HasCachedDirectorEntity should return true for registered class path");
    BAHAMUT_REQUIRE(!missDirector, "HasCachedDirectorEntity should return false for unknown class path");
    BAHAMUT_REQUIRE(questFn.valid(), "ResolveFunctionFromQuestById should resolve a valid function for cached entity + function");
    BAHAMUT_REQUIRE((questCall.Succeeded() && questCall.returnValues.size() == 1 && questCall.returnValues[0].numberValue == 42.0), "resolved quest function should run and return the entity's value");
    BAHAMUT_REQUIRE(directorFn.valid(), "ResolveFunctionFromDirectorEntity should resolve a valid function for cached entity + function");
    BAHAMUT_REQUIRE((directorCall.Succeeded() && directorCall.returnValues.size() == 1 && directorCall.returnValues[0].numberValue == 42.0), "resolved director function should run and return the entity's value");
    BAHAMUT_REQUIRE(!missingFn.valid(), "ResolveFunctionFromQuestById should return an invalid function when the entity lacks the function");
    BAHAMUT_REQUIRE(!missingQuestFn.valid(), "ResolveFunctionFromQuestById should return an invalid function when the quest is not cached");
}

TEST_CASE("Cached script load executes the file once", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestLoadScriptCachedExecutesFileOnce");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    const std::filesystem::path scriptPath = root / "cached" / "versioned.lua";
    WriteScriptCacheFile(scriptPath, "function getVersion() return 1 end\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus firstLoad = host.LoadScriptCached("cached/versioned");
    sol::function               firstResolved =
        host.ResolveFunctionFromScriptCache("cached/versioned", "getVersion");
    bahamut::lua::LuaCallbackResult firstCall = host.CallFunctionWithResult(firstResolved, {});

    WriteScriptCacheFile(scriptPath, "function getVersion() return 2 end\n");

    bahamut::lua::LuaHostStatus secondLoad = host.LoadScriptCached("cached/versioned");
    sol::function               secondResolved =
        host.ResolveFunctionFromScriptCache("cached/versioned", "getVersion");
    bahamut::lua::LuaCallbackResult secondCall = host.CallFunctionWithResult(secondResolved, {});

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE(firstLoad.Succeeded(), "LoadScriptCached should load the script on first call");
    BAHAMUT_REQUIRE(firstResolved.valid(), "ResolveFunctionFromScriptCache should find getVersion on first load");
    BAHAMUT_REQUIRE((firstCall.Succeeded() && firstCall.returnValues.size() == 1 && firstCall.returnValues[0].numberValue == 1.0), "First cached dispatch should run version 1");
    BAHAMUT_REQUIRE(secondLoad.Succeeded(), "LoadScriptCached should succeed on a cache hit without touching disk");
    BAHAMUT_REQUIRE(secondResolved.valid(), "ResolveFunctionFromScriptCache should still find getVersion on cache hit");
    BAHAMUT_REQUIRE((secondCall.Succeeded() && secondCall.returnValues.size() == 1 && secondCall.returnValues[0].numberValue == 1.0), "Second dispatch should still run version 1: LoadScriptCached must not re-read the mutated file");
}

TEST_CASE("Cached script load survives a Lua side override", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestLoadScriptCachedSurvivesLuaSideOverride");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    WriteScriptCacheFile(root / "cached" / "overridable.lua", "function getValue() return 10 end\n");
    WriteScriptCacheFile(
        root / "cached" / "override_patch.lua",
        "bahamut.scriptCache._byScriptPath[\"cached/overridable\"].getValue = function() return 99 end\n");

    bahamut::lua::LuaHost host(root);

    static_cast<void>(host.LoadScriptCached("cached/overridable"));
    sol::function                   firstResolved = host.ResolveFunctionFromScriptCache("cached/overridable", "getValue");
    bahamut::lua::LuaCallbackResult firstCall     = host.CallFunctionWithResult(firstResolved, {});

    bahamut::lua::LuaHostStatus patch = host.LoadScript("cached/override_patch");

    bahamut::lua::LuaHostStatus secondLoad = host.LoadScriptCached("cached/overridable");
    sol::function               secondResolved =
        host.ResolveFunctionFromScriptCache("cached/overridable", "getValue");
    bahamut::lua::LuaCallbackResult secondCall = host.CallFunctionWithResult(secondResolved, {});

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE((firstCall.Succeeded() && firstCall.returnValues.size() == 1 && firstCall.returnValues[0].numberValue == 10.0), "First dispatch should run the original getValue");
    BAHAMUT_REQUIRE(patch.Succeeded(), "override_patch should replace the cached slot's function");
    BAHAMUT_REQUIRE(secondLoad.Succeeded(), "LoadScriptCached should stay a cache hit after the Lua-side override");
    BAHAMUT_REQUIRE(secondResolved.valid(), "ResolveFunctionFromScriptCache should find the replacement function");
    BAHAMUT_REQUIRE((secondCall.Succeeded() && secondCall.returnValues.size() == 1 && secondCall.returnValues[0].numberValue == 99.0), "Second dispatch should run the Lua-side replacement, proving the cache slot is stable and mutable");
}

TEST_CASE("Clearing script cache entries picks up a mutated file", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestClearScriptCacheEntriesFromSourcePicksUpMutatedFile");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    const std::filesystem::path scriptPath = root / "cached" / "invalidated.lua";
    WriteScriptCacheFile(scriptPath, "function getVersion() return 1 end\n");

    bahamut::lua::LuaHost host(root);

    static_cast<void>(host.LoadScriptCached("cached/invalidated"));
    sol::function                   firstResolved     = host.ResolveFunctionFromScriptCache("cached/invalidated", "getVersion");
    bahamut::lua::LuaCallbackResult firstCall         = host.CallFunctionWithResult(firstResolved, {});
    const bool                      cachedBeforeClear = host.ResolveFunctionFromScriptCache("cached/invalidated", "getVersion").valid();

    WriteScriptCacheFile(scriptPath, "function getVersion() return 2 end\n");
    host.ClearScriptCacheEntriesFromSource("scripts/cached/invalidated.lua");
    const bool cachedAfterClear = host.ResolveFunctionFromScriptCache("cached/invalidated", "getVersion").valid();

    bahamut::lua::LuaHostStatus     reload         = host.LoadScriptCached("cached/invalidated");
    sol::function                   secondResolved = host.ResolveFunctionFromScriptCache("cached/invalidated", "getVersion");
    bahamut::lua::LuaCallbackResult secondCall     = host.CallFunctionWithResult(secondResolved, {});

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE((firstCall.Succeeded() && firstCall.returnValues.size() == 1 && firstCall.returnValues[0].numberValue == 1.0), "First dispatch should run version 1");
    BAHAMUT_REQUIRE(cachedBeforeClear, "The entry should be cached before invalidation");
    BAHAMUT_REQUIRE(!cachedAfterClear, "ClearScriptCacheEntriesFromSource should drop the cache entry");
    BAHAMUT_REQUIRE(reload.Succeeded(), "LoadScriptCached should re-read the file after invalidation");
    BAHAMUT_REQUIRE((secondCall.Succeeded() && secondCall.returnValues.size() == 1 && secondCall.returnValues[0].numberValue == 2.0), "Dispatch after invalidation should pick up the mutated file (version 2)");
}

TEST_CASE("Cached script load preserves a file-level global across dispatches", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestLoadScriptCachedPreservesFileLevelGlobalAcrossDispatches");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    WriteScriptCacheFile(
        root / "cached" / "withdata.lua",
        "multiplier = 5\n"
        "function scaled(x) return x * multiplier end\n");

    bahamut::lua::LuaHost host(root);

    static_cast<void>(host.LoadScriptCached("cached/withdata"));
    sol::function                                          firstScaledFn = host.ResolveFunctionFromScriptCache("cached/withdata", "scaled");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> firstArgs     = {
        bahamut::lua::LuaCallbackArgument::Number(3.0)
    };
    bahamut::lua::LuaCallbackResult firstCall =
        host.CallFunctionWithResult(firstScaledFn, firstArgs);

    static_cast<void>(host.LoadScriptCached("cached/withdata"));
    sol::function                                          secondScaledFn = host.ResolveFunctionFromScriptCache("cached/withdata", "scaled");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> secondArgs     = {
        bahamut::lua::LuaCallbackArgument::Number(4.0)
    };
    bahamut::lua::LuaCallbackResult secondCall =
        host.CallFunctionWithResult(secondScaledFn, secondArgs);

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE((firstCall.Succeeded() && firstCall.returnValues.size() == 1 && firstCall.returnValues[0].numberValue == 15.0), "First cached dispatch should read the file-level multiplier (3 * 5)");
    BAHAMUT_REQUIRE((secondCall.Succeeded() && secondCall.returnValues.size() == 1 && secondCall.returnValues[0].numberValue == 20.0), "Second cached dispatch should still read the same file-level multiplier (4 * 5)");
}

TEST_CASE("Lua reloader clears the command script cache entry", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestReloaderClearsCommandScriptCacheEntry");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    const std::filesystem::path scriptsRoot = root / "scripts";
    const std::filesystem::path scriptPath  = scriptsRoot / "commands" / "TestCacheCommand.lua";
    WriteScriptCacheFile(scriptPath, "function onCommand() return 1 end\n");

    bahamut::lua::LuaHost host(scriptsRoot);
    static_cast<void>(host.LoadScriptCached("commands/TestCacheCommand"));
    const bool cachedBefore = host.ResolveFunctionFromScriptCache("commands/TestCacheCommand", "onCommand").valid();

    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent event{ scriptPath, bahamut::lua::FileChangeKind::Modified };
    bahamut::lua::LuaReloadResult result = reloader.ReloadFile(event);

    const bool cachedAfter = host.ResolveFunctionFromScriptCache("commands/TestCacheCommand", "onCommand").valid();

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE(cachedBefore, "commands/ script should be cached before the reload event");
    BAHAMUT_REQUIRE(result.action == bahamut::lua::LuaReloadAction::Skipped, "Reloader should still report Skipped for commands/* (no re-exec)");
    BAHAMUT_REQUIRE(!cachedAfter, "Reloader should clear the commands/ script's cache entry on file change");
}

TEST_CASE("Resolving from the script cache ignores a global fallback", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestResolveFromScriptCacheIgnoresGlobalFallback");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    WriteScriptCacheFile(root / "cached" / "ghost_def.lua", "function ghostFunction() return 7 end\n");
    WriteScriptCacheFile(root / "cached" / "no_ghost.lua", "function unrelatedFunction() return 1 end\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus globalDef  = host.LoadScript("cached/ghost_def");
    bahamut::lua::LuaHostStatus cachedLoad = host.LoadScriptCached("cached/no_ghost");
    sol::function               ghostResolved =
        host.ResolveFunctionFromScriptCache("cached/no_ghost", "ghostFunction");
    sol::function ownResolved =
        host.ResolveFunctionFromScriptCache("cached/no_ghost", "unrelatedFunction");

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE(globalDef.Succeeded(), "plain LoadScript should define ghostFunction in _G");
    BAHAMUT_REQUIRE(cachedLoad.Succeeded(), "LoadScriptCached should load the script without ghostFunction");
    BAHAMUT_REQUIRE(!ghostResolved.valid(), "ResolveFunctionFromScriptCache must not report a _G fallback as script-defined");
    BAHAMUT_REQUIRE(ownResolved.valid(), "ResolveFunctionFromScriptCache should find the script's own function");
}

TEST_CASE("Cached script load canonicalizes resolver aliases", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestLoadScriptCachedCanonicalizesResolverAliases");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    const std::filesystem::path scriptPath = root / "cached" / "Alias.lua";
    WriteScriptCacheFile(
        scriptPath,
        "_G.ALIAS_SCRIPT_LOADS = (_G.ALIAS_SCRIPT_LOADS or 0) + 1\n"
        "function getAliasVersion() return 1 end\n");

    bahamut::lua::LuaHost host(root);

    bahamut::lua::LuaHostStatus aliasLoad =
        host.LoadScriptCached("./scripts\\CACHED//Alias.LUA");
    bahamut::lua::LuaHostStatus canonicalLoad = host.LoadScriptCached("cached/alias");
    sol::function               firstResolved =
        host.ResolveFunctionFromScriptCache("scripts/cached/ALIAS.lua", "getAliasVersion");
    bahamut::lua::LuaCallbackResult firstCall =
        host.CallFunctionWithResult(firstResolved, {});
    const std::optional<double> loadCount = host.GetGlobalNumber("ALIAS_SCRIPT_LOADS");

    WriteScriptCacheFile(scriptPath, "function getAliasVersion() return 2 end\n");
    host.ClearScriptCacheEntriesFromSource("scripts/cached/Alias.lua");
    const bool cachedAfterClear = host.ResolveFunctionFromScriptCache("./CACHED/Alias.LUA", "getAliasVersion").valid();

    bahamut::lua::LuaHostStatus reload         = host.LoadScriptCached("cached/alias");
    sol::function               secondResolved = host.ResolveFunctionFromScriptCache(
        "scripts\\CACHED\\ALIAS.LUA", "getAliasVersion");
    bahamut::lua::LuaCallbackResult secondCall =
        host.CallFunctionWithResult(secondResolved, {});

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE(aliasLoad.Succeeded(), "Resolver alias should load the cached script");
    BAHAMUT_REQUIRE(canonicalLoad.Succeeded(), "Canonical spelling should hit the alias-loaded cache");
    BAHAMUT_REQUIRE(firstResolved.valid(), "Resolve should accept an equivalent resolver spelling");
    BAHAMUT_REQUIRE((firstCall.Succeeded() && firstCall.returnValues.size() == 1 && firstCall.returnValues[0].numberValue == 1.0), "Alias-loaded cache should expose version 1");
    BAHAMUT_REQUIRE((loadCount.has_value() && *loadCount == 1.0), "Equivalent resolver spellings should execute one script environment");
    BAHAMUT_REQUIRE(!cachedAfterClear, "Source-path invalidation should clear an alias-loaded cache entry");
    BAHAMUT_REQUIRE(reload.Succeeded(), "Canonical spelling should reload after alias invalidation");
    BAHAMUT_REQUIRE((secondCall.Succeeded() && secondCall.returnValues.size() == 1 && secondCall.returnValues[0].numberValue == 2.0), "Dispatch after alias invalidation should execute version 2");
}

TEST_CASE("Cached script load prefers the returned table over the environment", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestLoadScriptCachedPrefersReturnedTableOverEnvironment");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    WriteScriptCacheFile(
        root / "cached" / "returns_table.lua",
        "function bareGlobalFn() return 1 end\n"
        "local content = {}\n"
        "function content.tableFn() return 2 end\n"
        "return content\n");

    bahamut::lua::LuaHost host(root);

    static_cast<void>(host.LoadScriptCached("cached/returns_table"));
    sol::function tableResolved =
        host.ResolveFunctionFromScriptCache("cached/returns_table", "tableFn");
    bahamut::lua::LuaCallbackResult tableCall = host.CallFunctionWithResult(tableResolved, {});
    sol::function                   bareResolved =
        host.ResolveFunctionFromScriptCache("cached/returns_table", "bareGlobalFn");

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE(tableResolved.valid(), "ResolveFunctionFromScriptCache should find a function on the returned table");
    BAHAMUT_REQUIRE((tableCall.Succeeded() && tableCall.returnValues.size() == 1 && tableCall.returnValues[0].numberValue == 2.0), "Dispatch through the returned table should run its function");
    BAHAMUT_REQUIRE(!bareResolved.valid(), "ResolveFunctionFromScriptCache must not see a bare global once the chunk returns a table");
}

TEST_CASE("Cached table-shaped script survives a Lua side override", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestLoadScriptCachedTableShapeSurvivesLuaSideOverride");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    WriteScriptCacheFile(
        root / "cached" / "table_overridable.lua",
        "local content = {}\n"
        "function content.getValue() return 10 end\n"
        "return content\n");
    WriteScriptCacheFile(
        root / "cached" / "table_override_patch.lua",
        "bahamut.scriptCache._byScriptPath[\"cached/table_overridable\"].getValue = function() return 99 end\n");

    bahamut::lua::LuaHost host(root);

    static_cast<void>(host.LoadScriptCached("cached/table_overridable"));
    sol::function                   firstResolved = host.ResolveFunctionFromScriptCache("cached/table_overridable", "getValue");
    bahamut::lua::LuaCallbackResult firstCall     = host.CallFunctionWithResult(firstResolved, {});

    bahamut::lua::LuaHostStatus patch = host.LoadScript("cached/table_override_patch");

    bahamut::lua::LuaHostStatus secondLoad = host.LoadScriptCached("cached/table_overridable");
    sol::function               secondResolved =
        host.ResolveFunctionFromScriptCache("cached/table_overridable", "getValue");
    bahamut::lua::LuaCallbackResult secondCall = host.CallFunctionWithResult(secondResolved, {});

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE((firstCall.Succeeded() && firstCall.returnValues.size() == 1 && firstCall.returnValues[0].numberValue == 10.0), "First dispatch should run the original table-shaped getValue");
    BAHAMUT_REQUIRE(patch.Succeeded(), "override patch should replace the cached table's function");
    BAHAMUT_REQUIRE(secondLoad.Succeeded(), "LoadScriptCached should stay a cache hit after the Lua-side override");
    BAHAMUT_REQUIRE(secondResolved.valid(), "ResolveFunctionFromScriptCache should find the replacement function");
    BAHAMUT_REQUIRE((secondCall.Succeeded() && secondCall.returnValues.size() == 1 && secondCall.returnValues[0].numberValue == 99.0), "Second dispatch should run the Lua-side replacement on the returned-table cache entry");
}

TEST_CASE("Cached script load supports bare global and table shapes together", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestLoadScriptCachedSupportsBareGlobalAndTableShapesTogether");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    WriteScriptCacheFile(root / "cached" / "legacy_shape.lua", "function getVersion() return 1 end\n");
    WriteScriptCacheFile(
        root / "cached" / "table_shape.lua",
        "local content = {}\n"
        "function content.getVersion() return 2 end\n"
        "return content\n");

    bahamut::lua::LuaHost host(root);

    static_cast<void>(host.LoadScriptCached("cached/legacy_shape"));
    sol::function legacyResolved =
        host.ResolveFunctionFromScriptCache("cached/legacy_shape", "getVersion");
    bahamut::lua::LuaCallbackResult legacyCall = host.CallFunctionWithResult(legacyResolved, {});

    static_cast<void>(host.LoadScriptCached("cached/table_shape"));
    sol::function tableResolved =
        host.ResolveFunctionFromScriptCache("cached/table_shape", "getVersion");
    bahamut::lua::LuaCallbackResult tableCall = host.CallFunctionWithResult(tableResolved, {});

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE(legacyResolved.valid(), "bare-global cache entry should still resolve getVersion");
    BAHAMUT_REQUIRE((legacyCall.Succeeded() && legacyCall.returnValues.size() == 1 && legacyCall.returnValues[0].numberValue == 1.0), "bare-global cache entry should dispatch its own getVersion");
    BAHAMUT_REQUIRE(tableResolved.valid(), "returned-table cache entry should resolve getVersion");
    BAHAMUT_REQUIRE((tableCall.Succeeded() && tableCall.returnValues.size() == 1 && tableCall.returnValues[0].numberValue == 2.0), "returned-table cache entry should dispatch its own getVersion");
}

TEST_CASE("Lua reloader clears a cache entry that differs only by subdirectory case", "[common][lua-runtime]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_runtime_tests", "TestReloaderClearsCaseInsensitiveSubdirCacheEntry");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    const std::filesystem::path root = fixtureRoot;
    std::error_code             errorCode;
    std::filesystem::remove_all(root, errorCode);
    const std::filesystem::path scriptsRoot = root / "scripts";
    const std::filesystem::path scriptPath  = scriptsRoot / "commands" / "gm" / "TestCaseCommand.lua";
    WriteScriptCacheFile(scriptPath, "function onCommand() return 1 end\n");

    bahamut::lua::LuaHost host(scriptsRoot);

    static_cast<void>(host.LoadScriptCached("commands/GM/testcasecommand"));
    const bool cachedBefore = host.ResolveFunctionFromScriptCache("commands/GM/testcasecommand", "onCommand").valid();

    bahamut::lua::LuaReloader     reloader(host, scriptsRoot);
    bahamut::lua::FileChangeEvent event{ scriptPath, bahamut::lua::FileChangeKind::Modified };
    static_cast<void>(reloader.ReloadFile(event));

    const bool cachedAfter = host.ResolveFunctionFromScriptCache("commands/GM/testcasecommand", "onCommand").valid();

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    BAHAMUT_REQUIRE(cachedBefore, "case-divergent subdir command key should be cached before reload");
    BAHAMUT_REQUIRE(!cachedAfter, "Reloader should clear a cache key that differs from the file path only by case");
}

} // namespace

TEST_CASE("cached NPC topics keep source ownership through nested loads", "[common][lua][quests][lua-runtime]")
{
    bahamut::lua::LuaHost host(ScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    sol::state_view state(host.RawState());
    state["loadNestedZone"] = [&host]()
    {
        REQUIRE(host.EnsureZoneLoaded("Uldah").Succeeded());
    };
    REQUIRE(host.EnsureZoneLoaded("Gridania").Succeeded());
    REQUIRE(state.safe_script(R"lua(
        local original = bahamut.questDispatch.registerTopic
        bahamut.questDispatch.registerTopic = function(spec)
            assert(bahamut._currentLoadingFile == 'scripts/zones/Gridania/npcs/Miounne.lua')
            loadNestedZone()
            assert(bahamut._currentLoadingFile == 'scripts/zones/Gridania/npcs/Miounne.lua')
            return original(spec)
        end
        bahamut._currentLoadingFile = 'scripts/tests/outer.lua'
    )lua",
                              sol::script_pass_on_error)
                .valid());
    REQUIRE(host.LoadScriptCached("zones/Gridania/npcs/Miounne").Succeeded());
    CHECK(host.GetGlobalString("bahamut._currentLoadingFile") == "scripts/tests/outer.lua");
    REQUIRE(state.safe_script(R"lua(
        local topics = bahamut.questDispatch._topics[1000230]
        assert(#topics == 1)
        assert(topics[1]._source == 'scripts/zones/Gridania/npcs/Miounne.lua')
        topics[1]._source = 'scripts/zones/Other/npcs/Conflicting.lua'
    )lua",
                              sol::script_pass_on_error)
                .valid());
    host.ClearScriptCacheEntry("zones/Gridania/npcs/Miounne");
    CHECK_FALSE(host.LoadScriptCached("zones/Gridania/npcs/Miounne").Succeeded());
    CHECK(host.GetGlobalString("bahamut._currentLoadingFile") == "scripts/tests/outer.lua");
}

TEST_CASE("global item lookups preserve per-install row ownership", "[common][lua][items][lua-runtime]")
{
    bahamut::lua::LuaHost host(CallbackFixtureRoot());
    REQUIRE(host.StartupSucceeded());
    sol::state_view                                 state(host.RawState());
    std::vector<bahamut::lua::LuaCallbackItemEntry> entries = {
        { 100, "First Item", "Items", 99, 5 },
        { 200, "Second Item", "Items", 10, 7 }
    };
    entries[0].repairSkill = 29;
    entries[0].repairLevel = 20;
    const auto install     = [&]()
    {
        REQUIRE(host.SetGlobalCallbackFunction(
                        bahamut::lua::LuaCallbackTableFunction::ItemLookupById("getItemData", entries))
                    .Succeeded());
    };
    install();
    REQUIRE(state.safe_script(R"lua(
        heldLookup = getItemData
        heldRow = getItemData(100)
        assert(heldRow.repairSkill == 29 and heldRow.repairLevel == 20)
        heldRow.maxStack = 3
        heldRow.name = 'Renamed Item'
        assert(getItemData('100') == nil)
        assert(rawequal(heldRow, getItemData('renamed_item')))
        assert(rawequal(heldRow, getItemData("  renamed   ite'm ")))
        getItemData(200).name = ''
        assert(getItemData("'") == nil)
        assert(getItemData(100).maxStack == 3)
        assert(getItemData('First Item') == nil)
        assert(getItemData(999) == nil)
        assert(not pcall(getItemData, {}))
    )lua",
                              sol::script_pass_on_error)
                .valid());

    install();
    REQUIRE(state.safe_script(R"lua(
        assert(not rawequal(heldRow, getItemData(100)))
        assert(getItemData(100).maxStack == 99)
        assert(getItemData(100).name == 'First Item')
        assert(heldRow.maxStack == 3)
        assert(rawequal(heldRow, heldLookup(100)))
    )lua",
                              sol::script_pass_on_error)
                .valid());

    entries[0].name     = "Changed Item";
    entries[0].maxStack = 27;
    install();
    REQUIRE(state.safe_script(R"lua(
        assert(getItemData(100).maxStack == 27)
        assert(rawequal(getItemData(100), getItemData('changed_item')))
        assert(getItemData('First Item') == nil)
        assert(heldLookup(100).name == 'Renamed Item')
        getItemData(200).name = 'Changed Item'
        local ambiguous, candidates = getItemData('changed_item')
        assert(ambiguous == nil and #candidates == 2)
        assert(candidates[1] == 100 and candidates[2] == 200)
        candidates[1] = 999
        local repeated, freshCandidates = getItemData('changed_item')
        assert(repeated == nil and #freshCandidates == 2)
        assert(freshCandidates[1] == 100 and freshCandidates[2] == 200)
    )lua",
                              sol::script_pass_on_error)
                .valid());

    install();
    REQUIRE(state.safe_script(R"lua(
        local item, candidates = getItemData('changed_item')
        assert(item.itemId == 100 and candidates == nil)
    )lua",
                              sol::script_pass_on_error)
                .valid());

    REQUIRE(host.ClearGlobal("getItemData").Succeeded());
    state.collect_garbage();
    REQUIRE(state.safe_script(R"lua(
        assert(getItemData == nil)
        assert(heldLookup(100).maxStack == 3)
    )lua",
                              sol::script_pass_on_error)
                .valid());
}

TEST_CASE("recorded calls keep numeric strings and fractions distinct", "[common][lua][numerics][lua-runtime]")
{
    bahamut::lua::LuaHost host(CallbackFixtureRoot());
    REQUIRE(host.StartupSucceeded());
    sol::state_view state(host.RawState());
    REQUIRE(state.safe_script(R"lua(
        function recordTyped(target)
            target:setValue('5', 7, 1.5, { itemPackage = 1.5, slot = 2 }, { itemPackage = 1, slot = 2 })
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());

    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            {},
            { bahamut::lua::LuaCallbackTableFunction::RecordCall("setValue") })
    };
    const bahamut::lua::LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable("recordTyped", arguments, 0, {});

    REQUIRE(result.Succeeded());
    REQUIRE(result.recordedCalls.size() == 1);
    const auto& recorded = result.recordedCalls[0].arguments;
    REQUIRE(recorded.size() == 5);
    CHECK(recorded[0].type == bahamut::lua::LuaCallbackArgumentType::String);
    CHECK(recorded[0].stringValue == "5");
    CHECK(recorded[1].type == bahamut::lua::LuaCallbackArgumentType::Number);
    CHECK(recorded[1].numberValue == 7.0);
    CHECK(recorded[2].type == bahamut::lua::LuaCallbackArgumentType::Number);
    CHECK(recorded[2].numberValue == 1.5);
    CHECK(recorded[3].type == bahamut::lua::LuaCallbackArgumentType::Table);
    CHECK(recorded[4].type == bahamut::lua::LuaCallbackArgumentType::ItemRef);
}

TEST_CASE("argument closures reject wrong typed arguments", "[common][lua][numerics][lua-runtime]")
{
    bahamut::lua::LuaHost host(CallbackFixtureRoot());
    REQUIRE(host.StartupSucceeded());
    sol::state_view state(host.RawState());
    REQUIRE(state.safe_script(R"lua(
        function checkTypedClosures(target)
            local function rejected(name, ...)
                local ok, message = pcall(target[name], target, ...)
                return not ok and tostring(message):find('expected', 1, true) ~= nil
            end
            assert(target:hasQuest(110001) == true)
            assert(target:hasQuest(nil) == false)
            assert(target:getRank('a') == 3)
            assert(target:getRank(nil) == 0)
            assert(rejected('hasQuest', '110001'))
            assert(rejected('hasQuest', 110001.5))
            assert(rejected('hasQuest', 0 / 0))
            assert(rejected('hasQuest', 1 / 0))
            assert(rejected('hasQuest', true))
            assert(rejected('getRank', 5))
            assert(rejected('getSlot', 1.5))
            assert(rejected('getSlot', '1'))
            assert(target:getSlot(1) == 9)
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());

    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            {},
            { bahamut::lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet("hasQuest", { 110001 }),
              bahamut::lua::LuaCallbackTableFunction::NumberForStringArgumentMap("getRank", { { "a", 3.0 } }),
              bahamut::lua::LuaCallbackTableFunction::NumberForNumberArgumentMap("getSlot", { 0, 9 }) })
    };
    const bahamut::lua::LuaHostStatus status = host.CallGlobalFunction("checkTypedClosures", arguments);
    INFO(status.message);
    CHECK(status.Succeeded());
}

TEST_CASE("lookup closures take exact integers or names", "[common][lua][numerics][lua-runtime]")
{
    bahamut::lua::LuaHost host(CallbackFixtureRoot());
    REQUIRE(host.StartupSucceeded());
    sol::state_view                                 state(host.RawState());
    std::vector<bahamut::lua::LuaCallbackItemEntry> entries = { { 100, "First Item", "Items", 99, 5 } };
    REQUIRE(host.SetGlobalCallbackFunction(
                    bahamut::lua::LuaCallbackTableFunction::ItemLookupById("getItemData", entries))
                .Succeeded());
    REQUIRE(state.safe_script(R"lua(
        assert(getItemData(100).itemId == 100)
        assert(getItemData(nil) == nil)
        assert(getItemData() == nil)
        assert(getItemData('100') == nil)
        for _, bad in ipairs({ 100.5, 0 / 0, 1 / 0, true }) do
            local ok, message = pcall(getItemData, bad)
            assert(not ok and tostring(message):find('integer or string expected', 1, true))
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());
}

TEST_CASE("item package reads and adds reject invalid arguments without changing the package", "[common][lua][numerics][lua-runtime]")
{
    bahamut::lua::LuaHost host(CallbackFixtureRoot());
    REQUIRE(host.StartupSucceeded());
    sol::state_view state(host.RawState());
    REQUIRE(state.safe_script(R"lua(
        function checkPackageArguments(target)
            local package = target:getItemPackage(5)
            local function rejected(method, ...)
                local ok, message = pcall(package[method], package, ...)
                return not ok and tostring(message):find('bad argument', 1, true) ~= nil
            end
            assert(package:addItem(1000001, 2, 1) == 0)
            assert(package:hasItem(1000001, 2) == true)

            -- A present value the decoder would drop never reaches the package.
            assert(rejected('addItem', 1000002, 1.5))
            assert(rejected('addItem', 1000002, 1, '1'))
            assert(rejected('addItem', 1000002, 1, 65536))
            assert(rejected('addItem', 1000002.5))
            assert(rejected('addItem', 4294967296))
            assert(rejected('addItem'))
            assert(rejected('addItems', { 1000002 }, { 1.5 }))
            assert(rejected('addItems', { 1000002 }, 5))
            assert(rejected('addItems', { 1000002 }, { 1 }, { 'q' }))
            assert(rejected('addItems', { 1000002.5 }))
            assert(package:hasItem(1000002) == false)

            -- Absent and nil parallel tables mean one of each.
            assert(package:addItems({ 1000003 }, nil, nil) == 0)
            assert(package:hasItem(1000003) == true)

            -- An out-of-range read raises instead of wrapping to another key.
            assert(rejected('hasItem', 1000001, 1, 65537))
            assert(rejected('hasItem', 4294967297))
            assert(rejected('hasItem', 1000001, -1))
            assert(rejected('getItemCount', 1000001, 65537))
            assert(rejected('getItemAtSlot', 2147483647))
            assert(package:getItemAtSlot(-1) == nil)
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());

    bahamut::lua::LuaCallbackItemPackageLookupEntry package;
    package.packageId        = 5;
    package.capacity         = 0;
    package.accumulatesByKey = true;

    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
        bahamut::lua::LuaCallbackArgument::Table(
            {},
            { bahamut::lua::LuaCallbackTableFunction::ItemPackageLookupById(
                "getItemPackage",
                { package },
                { std::string("addItem"), std::string("addItems") },
                {}) })
    };
    const bahamut::lua::LuaCallbackTableReadResult result =
        host.CallGlobalFunctionAndReadArgumentTable("checkPackageArguments", arguments, 0, {});
    INFO(result.message);
    CHECK(result.Succeeded());
}

TEST_CASE("variable scratch only takes values the action decoder accepts", "[common][lua][numerics][lua-runtime]")
{
    bahamut::lua::LuaHost host(CallbackFixtureRoot());
    REQUIRE(host.StartupSucceeded());
    sol::state_view state(host.RawState());
    REQUIRE(state.safe_script(R"lua(
        function checkVarScratch(target)
            assert(target:getCharVar('V') == 3)
            -- The calls are still recorded; the scratch keeps what the decoder will apply.
            target:setCharVar('V', 1.5)
            target:setCharVar('V', 2147483648)
            target:setCharVar('V', 0 / 0)
            target:setCharVar('V', 5, 2.5)
            assert(target:getCharVar('V') == 3)
            target:setCharVar('V', 5, 10)
            assert(target:getCharVar('V') == 5)
            target:setCharVar('V', -2147483648)
            assert(target:getCharVar('V') == -2147483648)
            target:setCharVar('V', 5)
            target:incrementCharVar('V', 0.5)
            target:incrementCharVar('V', 1 / 0)
            assert(target:getCharVar('V') == 5)
            target:incrementCharVar('V', nil)
            target:incrementCharVar('V')
            assert(target:getCharVar('V') == 7)
            target:setLocalVar('L', -1)
            target:setLocalVar('L', 4294967296)
            assert(target:getLocalVar('L') == 0)
            target:setLocalVar('L', 4294967295)
            assert(target:getLocalVar('L') == 4294967295)
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());

    bahamut::lua::LuaCallbackArgument player                         = bahamut::lua::LuaCallbackArgument::Table({}, {});
    player.installVarAccessors                                       = true;
    player.varAccessorCharacterVars                                  = { { "V", 3.0 } };
    const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = { player };
    const bahamut::lua::LuaCallbackTableReadResult         result =
        host.CallGlobalFunctionAndReadArgumentTable("checkVarScratch", arguments, 0, {});
    INFO(result.message);
    CHECK(result.Succeeded());
}
