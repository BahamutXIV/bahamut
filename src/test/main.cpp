#include "framework/reporters/reporter_container.h"
#include "framework/test_case.h"
#include "framework/test_collector.h"
#include "framework/test_runner.h"
#include "framework/test_settings.h"
#include "framework/test_suite.h"
#include "harness/test_application.h"
#include "harness/test_lua_bindings.h"
#include "json.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "log/warning_capture.h"
#include "lua/lua_host.h"
#include "map_settings.h"
#include "settings.h"

#include <sol/sol.hpp>

#include <catch2/catch_session.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <regex>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{

class ProcessSettingsListener : public Catch::EventListenerBase
{
public:
    using Catch::EventListenerBase::EventListenerBase;

    void testCaseStarting(const Catch::TestCaseInfo&) override
    {
        previous_            = bahamut::settings::settingsMap;
        previousMapSettings_ = bahamut::map::ActiveMapSettings();
        // Tests stay date independent; seasonal cases opt in explicitly.
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string("off"));
        auto mapSettings          = previousMapSettings_;
        mapSettings.allSaintsWake = bahamut::map::AllSaintsWakeMode::Off;
        bahamut::map::SetActiveMapSettings(mapSettings);
    }

    void testCaseEnded(const Catch::TestCaseStats&) override
    {
        // Fixture settings must not become another test's fresh DB connection.
        bahamut::settings::settingsMap = std::move(previous_);
        bahamut::settings::detail::generation.fetch_add(1, std::memory_order_release);
        bahamut::map::SetActiveMapSettings(previousMapSettings_);
    }

private:
    bahamut::settings::SettingsMap previous_;
    bahamut::map::MapSettings      previousMapSettings_;
};

CATCH_REGISTER_LISTENER(ProcessSettingsListener)

bool loadInteractionGlobals(sol::state& lua)
{
    constexpr std::array<std::string_view, 33> kInteractionGlobals = {
        "scripts/enum/class_name.lua",
        "scripts/enum/ui_text.lua",
        "scripts/enum/item.lua",
        "scripts/enum/quest.lua",
        "scripts/enum/game_message.lua",
        "scripts/enum/quest_text.lua",
        "scripts/enum/actor_id.lua",
        "scripts/enum/display_name.lua",
        "scripts/enum/bnpc_class.lua",
        "scripts/enum/battle_npc_spawn.lua",
        "scripts/enum/quest_graphic.lua",
        "scripts/globals/events.lua",
        "scripts/globals/interaction/actor_base.lua",
        "scripts/globals/interaction/director.lua",
        "scripts/globals/interaction/quest.lua",
        "scripts/globals/interaction/quest_dispatch.lua",
        "scripts/globals/interaction/quest_transition.lua",
        "scripts/globals/interaction/quest_rewards.lua",
        "scripts/globals/npc_registry.lua",
        "scripts/globals/grand_company.lua",
        "scripts/enum/zone.lua",
        "scripts/enum/npc_linkshell.lua",
        "scripts/enum/command.lua",
        "scripts/enum/controller.lua",
        "scripts/enum/tutorial.lua",
        "scripts/enum/spawn.lua",
        "scripts/data/instance_routes.lua",
        "scripts/data/teleports.lua",
        "scripts/globals/teleports.lua",
        "scripts/globals/widgets.lua",
        "scripts/globals/tutorial.lua",
        "scripts/data/city_guides.lua",
        "scripts/globals/city_guides.lua",
    };
    for (const std::string_view path : kInteractionGlobals)
    {
        const sol::protected_function_result result = lua.safe_script_file(
            std::string(path),
            sol::script_pass_on_error);
        if (!result.valid())
        {
            const sol::error err = result;
            std::cerr << "bahamut_test: failed to load " << path << ": " << err.what() << '\n';
            return false;
        }
    }
    return true;
}

std::string testEnvironmentValue(const char* name)
{
#ifdef _WIN32
    char*       value  = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0)
    {
        return {};
    }

    const std::string result = value ? value : "";
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value ? value : "";
#endif
}

bool skipNativeTests()
{
    return testEnvironmentValue("BAHAMUT_TEST_SKIP_NATIVE") == "1";
}

bool skipLuaTests()
{
    return testEnvironmentValue("BAHAMUT_TEST_SKIP_LUA") == "1";
}

std::string nativeReportPath()
{
    return testEnvironmentValue("BAHAMUT_TEST_NATIVE_REPORT");
}

bool nativeListRequested()
{
    return testEnvironmentValue("BAHAMUT_TEST_NATIVE_LIST") == "1";
}

bool validateNativeReportPath(const std::string& report, std::string& error)
{
    if (report.empty())
    {
        error = "BAHAMUT_TEST_NATIVE_REPORT is required";
        return false;
    }

    const std::filesystem::path path(report);
    if (!path.is_absolute() || path.extension() != ".xml")
    {
        error = "BAHAMUT_TEST_NATIVE_REPORT must be an absolute .xml path";
        return false;
    }

    return true;
}

int runNativeInventory(const std::string& report, const std::string& nativeFilter)
{
    std::string error;
    if (!validateNativeReportPath(report, error))
    {
        std::cerr << "bahamut_test: " << error << '\n';
        return 2;
    }

    if (!testEnvironmentValue("BAHAMUT_TEST_NATIVE_SHARD").empty())
    {
        std::cerr << "bahamut_test: BAHAMUT_TEST_NATIVE_LIST cannot be combined with "
                     "BAHAMUT_TEST_NATIVE_SHARD\n";
        return 2;
    }

    std::vector<std::string> arguments{
        "bahamut_test",
        "--list-tests",
        "--reporter",
        "xml::out=" + report,
        "--colour-mode",
        "none",
    };
    if (!nativeFilter.empty())
    {
        arguments.push_back(nativeFilter);
    }
    if (const std::string cases = testEnvironmentValue("BAHAMUT_TEST_NATIVE_CASES"); !cases.empty())
    {
        if (!nativeFilter.empty())
        {
            std::cerr << "bahamut_test: BAHAMUT_TEST_NATIVE_CASES cannot be combined with "
                         "BAHAMUT_TEST_NATIVE_FILTER\n";
            return 2;
        }
        arguments.insert(arguments.end(), { "--input-file", cases });
    }

    std::vector<const char*> argv;
    argv.reserve(arguments.size());
    for (const std::string& argument : arguments)
    {
        argv.push_back(argument.c_str());
    }
    return Catch::Session().run(static_cast<int>(argv.size()), argv.data());
}

// BAHAMUT_TEST_NATIVE_SHARD is "index/count" with a zero-based index;
// BAHAMUT_TEST_NATIVE_CASES names a file of exact case specifications, one per
// line. The parallel runner gives each shard process its own database clone.
bool appendNativeShardArguments(std::vector<std::string>& arguments)
{
    const std::string shard = testEnvironmentValue("BAHAMUT_TEST_NATIVE_SHARD");
    const std::string cases = testEnvironmentValue("BAHAMUT_TEST_NATIVE_CASES");
    if (!cases.empty())
    {
        // A filter would widen the list, since Catch2 joins both as alternatives.
        if (!shard.empty() || !testEnvironmentValue("BAHAMUT_TEST_NATIVE_FILTER").empty())
        {
            std::cerr << "BAHAMUT_TEST_NATIVE_CASES cannot be combined with "
                         "BAHAMUT_TEST_NATIVE_SHARD or BAHAMUT_TEST_NATIVE_FILTER\n";
            return false;
        }
        arguments.insert(arguments.end(), { "--input-file", cases, "--allow-running-no-tests", "--durations", "yes" });
        return true;
    }
    if (shard.empty())
    {
        return true;
    }

    const auto parseWhole = [](std::string_view text, unsigned& value)
    {
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        return !text.empty() && result.ec == std::errc{} && result.ptr == text.data() + text.size();
    };

    const std::size_t slash = shard.find('/');
    unsigned          index = 0;
    unsigned          count = 0;
    if (slash == std::string::npos ||
        !parseWhole(std::string_view(shard).substr(0, slash), index) ||
        !parseWhole(std::string_view(shard).substr(slash + 1), count) ||
        count == 0 || index >= count)
    {
        std::cerr << "BAHAMUT_TEST_NATIVE_SHARD must be index/count with index < count: " << shard << '\n';
        return false;
    }

    // Declaration order clusters the slowest cases into one contiguous shard;
    // a fixed seed gives every shard the same shuffled list to split.
    // A filter can leave a shard empty; the runner judges the run as a whole.
    // Durations name each finished case, which locates a crash and slow cases.
    arguments.insert(arguments.end(), { "--order", "rand", "--rng-seed", "1012", "--shard-count", std::to_string(count), "--shard-index", std::to_string(index), "--allow-running-no-tests", "--durations", "yes" });
    return true;
}

void appendNativeReportArguments(std::vector<std::string>& arguments, const std::string& report)
{
    if (report.empty())
    {
        return;
    }

    arguments.insert(
        arguments.end(),
        {
            "--reporter",
            "console",
            "--reporter",
            "xml::out=" + report,
        });
}

bool publishSideQuestFiles(sol::state& lua)
{
    std::vector<std::string> paths;
    std::error_code          errorCode;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator("scripts/quests/side", errorCode))
    {
        if (entry.is_regular_file(errorCode) && entry.path().extension() == ".lua")
        {
            paths.push_back(entry.path().generic_string());
        }
    }
    if (errorCode)
    {
        std::cerr << "bahamut_test: failed to enumerate side quests: "
                  << errorCode.message() << '\n';
        return false;
    }
    std::sort(paths.begin(), paths.end());

    sol::table files = lua.create_table(static_cast<int>(paths.size()), 0);
    for (std::size_t index = 0; index < paths.size(); ++index)
    {
        files[static_cast<int>(index + 1)] = paths[index];
    }
    sol::table bahamut     = lua["bahamut"];
    sol::table test        = bahamut["test"];
    test["sideQuestFiles"] = files;
    return true;
}

bool hasSelectors(const bahamut::test::FilterConfig& filters)
{
    return filters.luaFiles.has_value() || !filters.includePatterns.empty() || !filters.excludePatterns.empty() || !filters.includeFilters.empty();
}

bool addRegex(std::vector<std::string>& patterns, const std::string& value, std::string& error)
{
    try
    {
        static_cast<void>(std::regex(value));
    }
    catch (const std::regex_error& ex)
    {
        error = "invalid regex '" + value + "': " + ex.what();
        return false;
    }

    patterns.push_back(value);
    return true;
}

bool addSelector(
    bahamut::test::FilterConfig& filters,
    std::string_view             option,
    const std::string&           value,
    std::string&                 error)
{
    if (option == "--file")
    {
        return addRegex(filters.includePatterns, value, error);
    }
    if (option == "--no-file")
    {
        return addRegex(filters.excludePatterns, value, error);
    }
    if (option == "--filter")
    {
        return addRegex(filters.includeFilters, value, error);
    }

    return false;
}

bool parseArgs(
    const std::vector<std::string>& args,
    bahamut::test::RunConfig&       config,
    std::filesystem::path&          suitesPath,
    std::string&                    error)
{
    for (std::size_t i = 0; i < args.size(); ++i)
    {
        const std::string_view arg(args[i]);
        if (arg == "--keep-going")
        {
            config.keepGoing = true;
        }
        else if (arg == "--output" || arg == "--suites" || arg == "--retry" || arg == "--file" || arg == "--no-file" || arg == "--filter")
        {
            if (i + 1 >= args.size() || std::string_view(args[i + 1]).starts_with('-'))
            {
                error = std::string(arg) + " requires a value";
                return false;
            }

            const std::string& value = args[++i];
            if (arg == "--output")
            {
                if (std::filesystem::path(value).extension() != ".json")
                {
                    error = "--output requires a .json path";
                    return false;
                }
                config.output = value;
            }
            else if (arg == "--suites")
            {
                suitesPath = value;
            }
            else if (arg == "--retry")
            {
                const char* end    = value.data() + value.size();
                const auto  result = std::from_chars(value.data(), end, config.retries);
                if (result.ec != std::errc{} || result.ptr != end)
                {
                    error = "--retry requires a non-negative integer";
                    return false;
                }
            }
            else if (!addSelector(config.filters, arg, value, error))
            {
                return false;
            }
        }
        else
        {
            error = "unknown argument '" + std::string(arg) + "'";
            return false;
        }
    }
    return true;
}

bool readLuaFiles(
    bahamut::test::FilterConfig& filters,
    const std::filesystem::path& suitesPath,
    std::string&                 error)
{
    const std::string listPath = testEnvironmentValue("BAHAMUT_TEST_LUA_FILES");
    if (listPath.empty())
    {
        return true;
    }
    std::ifstream input(listPath);
    if (!input)
    {
        error = "cannot read BAHAMUT_TEST_LUA_FILES list: " + listPath;
        return false;
    }
    filters.luaFiles.emplace();
    std::string line;
    while (std::getline(input, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }
        const std::filesystem::path path(line);
        std::error_code             pathError;
        if (path.is_absolute() || path.has_root_path() || path.extension() != ".lua" ||
            std::ranges::find(path, std::filesystem::path("..")) != path.end() ||
            !std::filesystem::is_regular_file(suitesPath / path, pathError))
        {
            error = "invalid or missing path in BAHAMUT_TEST_LUA_FILES: " + line;
            return false;
        }
        filters.luaFiles->push_back(path.lexically_normal().generic_string());
    }
    if (input.bad())
    {
        error = "cannot read BAHAMUT_TEST_LUA_FILES list: " + listPath;
        return false;
    }
    return true;
}

void appendLuaInventory(
    const bahamut::test::TestSuite& suite,
    const std::filesystem::path&    suitesPath,
    bahamut::common::Json&          tests)
{
    for (const auto& test : suite.TestCases())
    {
        if (!test.IsSkipped())
        {
            tests.push_back({
                { "identity", test.FullName() },
                { "filePath", std::filesystem::relative(suite.SourceFile(), suitesPath).generic_string() },
            });
        }
    }
    for (const auto& child : suite.ChildSuites())
    {
        appendLuaInventory(child, suitesPath, tests);
    }
}

int writeLuaInventory(
    const std::string&                  path,
    const bahamut::test::TestCollector& collector,
    const std::filesystem::path&        suitesPath)
{
    if (collector.HasErrors())
    {
        std::cerr << "bahamut_test: Lua inventory collection failed\n";
        return 1;
    }
    bahamut::common::Json tests = bahamut::common::Json::array();
    appendLuaInventory(collector.RootSuite(), suitesPath, tests);
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << bahamut::common::Json({ { "tests", std::move(tests) } })
                  .dump(2, ' ', false, bahamut::common::Json::error_handler_t::replace)
           << '\n';
    if (!output)
    {
        std::cerr << "bahamut_test: cannot write Lua inventory: " << path << '\n';
        return 2;
    }
    return 0;
}

std::size_t countSelectedTests(const bahamut::test::TestSuite& suite)
{
    std::size_t count{};
    for (const bahamut::test::TestCase& testCase : suite.TestCases())
    {
        if (!testCase.IsSkipped())
        {
            ++count;
        }
    }
    for (const bahamut::test::TestSuite& child : suite.ChildSuites())
    {
        count += countSelectedTests(child);
    }
    return count;
}

std::string emptySelectionError(
    std::size_t                        selectedTests,
    const bahamut::test::FilterConfig& filters,
    const std::filesystem::path&       suitesPath)
{
    if (selectedTests != 0)
    {
        return {};
    }
    if (hasSelectors(filters))
    {
        return "selection matched no tests";
    }
    return "no tests collected from " + suitesPath.string();
}

} // namespace

int main(int argc, char** argv)
{
    const std::string luaList      = testEnvironmentValue("BAHAMUT_TEST_LUA_LIST");
    const bool        nativeList   = nativeListRequested();
    const std::string nativeReport = nativeReportPath();
    if (nativeList)
    {
        return runNativeInventory(nativeReport, testEnvironmentValue("BAHAMUT_TEST_NATIVE_FILTER"));
    }

    if (!nativeReport.empty() && skipNativeTests() && luaList.empty())
    {
        std::cerr << "bahamut_test: BAHAMUT_TEST_NATIVE_REPORT cannot be combined with "
                     "BAHAMUT_TEST_SKIP_NATIVE\n";
        return 2;
    }

    if (skipNativeTests() && skipLuaTests() && luaList.empty())
    {
        std::cerr << "BAHAMUT_TEST_SKIP_NATIVE and BAHAMUT_TEST_SKIP_LUA together would run nothing.\n";
        return 1;
    }

    std::filesystem::path    suitesPath = "scripts/tests";
    bahamut::test::RunConfig config;
    if (!skipLuaTests() || !luaList.empty())
    {
        std::vector<std::string> args;
        args.reserve(static_cast<std::size_t>(argc - 1));
        for (int i = 1; i < argc; ++i)
        {
            args.emplace_back(argv[i]);
        }
        std::string argumentError;
        if (!parseArgs(args, config, suitesPath, argumentError) ||
            !readLuaFiles(config.filters, suitesPath, argumentError))
        {
            std::cerr << "bahamut_test: " << argumentError << '\n';
            return 2;
        }
    }

    if (!skipNativeTests() && luaList.empty())
    {
        bahamut::common::InitializeLog("test", "logs/test-server.log");
        bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);
        try
        {
            bahamut::settings::Init(".");
            static_cast<void>(bahamut::test::ProductionMapStaticData());
        }
        catch (const std::exception& ex)
        {
            std::cerr << "bahamut_test: database test data initialization failed: "
                      << ex.what() << '\n';
            bahamut::common::ShutdownLog();
            return 1;
        }
        bahamut::common::ShutdownLog();

        std::vector<std::string> catchArguments{ argv[0] };
        const std::string        nativeFilter = testEnvironmentValue("BAHAMUT_TEST_NATIVE_FILTER");
        if (!nativeFilter.empty())
        {
            catchArguments.push_back(nativeFilter);
        }
        if (!appendNativeShardArguments(catchArguments))
        {
            return 1;
        }
        std::string reportError;
        if (!nativeReport.empty() && !validateNativeReportPath(nativeReport, reportError))
        {
            std::cerr << "bahamut_test: " << reportError << '\n';
            return 2;
        }
        appendNativeReportArguments(catchArguments, nativeReport);

        std::vector<const char*> catchArgv;
        catchArgv.reserve(catchArguments.size());
        for (const std::string& argument : catchArguments)
        {
            catchArgv.push_back(argument.c_str());
        }
        if (Catch::Session().run(static_cast<int>(catchArgv.size()), catchArgv.data()) != 0)
        {
            std::cerr << "Native tests failed; skipping the Lua test suite.\n";
            return 1;
        }
    }

    if (skipLuaTests() && luaList.empty())
    {
        return 0;
    }

    bahamut::common::InitializeLog("test", "logs/test-server.log");
    bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);

    bahamut::common::InstallWarningCapture();

    sol::state lua;
    lua.open_libraries(sol::lib::base, sol::lib::package, sol::lib::string, sol::lib::table, sol::lib::math, sol::lib::os);
    lua["package"]["path"] = "scripts/?.lua;" + lua["package"]["path"].get<std::string>();
    static_cast<void>(bahamut::lua::InstallBitLibrary(lua));

    try
    {
        bahamut::settings::Init(".");
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string("off"));
        // A slow query on a loaded host must not fail a passing run through the warning check below.
        bahamut::settings::Set("logging.SQL_SLOW_QUERY_LOG_ENABLE", false);
        bahamut::map::RefreshProcessSettingsViews();
        // The runner's own tests pass other suites, which never build an application.
        if (luaList.empty() && suitesPath == "scripts/tests")
        {
            static_cast<void>(bahamut::test::ProductionMapStaticData());
        }
        bahamut::settings::Publish(lua.lua_state());
    }
    catch (const std::exception& ex)
    {
        std::cerr << "bahamut_test: settings::Init failed: " << ex.what() << '\n';
        return 1;
    }

    int exitCode = 0;

    try
    {
        bahamut::test::ReporterContainer           reporters(luaList.empty() ? config.output : "");
        std::unique_ptr<bahamut::test::TestRunner> runner;
        bahamut::test::SettingsScopeManager        inventorySettings(lua);
        if (luaList.empty())
        {
            runner = std::make_unique<bahamut::test::TestRunner>(lua, config, reporters);
        }
        else
        {
            // Inventory executes describe callbacks, but never gameplay factories or hooks.
            sol::table root = lua["bahamut"].get_or_create<sol::table>();
            sol::table test = root["test"].get_or_create<sol::table>();
            test.set_function("getSetting", [&inventorySettings](const std::string& key)
                              {
                                  return inventorySettings.GetSetting(key);
                              });
            test.set_function("setSetting", [&inventorySettings](const std::string& key, const sol::object& value)
                              {
                                  inventorySettings.SetSetting(key, value);
                              });
        }

        if (!loadInteractionGlobals(lua) || !publishSideQuestFiles(lua))
        {
            std::cerr << "bahamut_test: aborted; 5.C interaction globals failed to load\n";
            exitCode = 1;
        }
        else
        {
            bahamut::test::TestCollector collector(lua, suitesPath, config.filters, reporters);

            if (!luaList.empty())
            {
                exitCode = writeLuaInventory(luaList, collector, suitesPath);
                bahamut::common::ShutdownLog();
                return exitCode;
            }

            const std::size_t selectedTests = countSelectedTests(collector.RootSuite());
            if (const std::string selectionError = emptySelectionError(
                    selectedTests,
                    config.filters,
                    suitesPath);
                !selectionError.empty())
            {
                std::cerr << "bahamut_test: " << selectionError << '\n';
                exitCode = 1;
            }
            else
            {
                const bool allPassed = runner->Execute(collector.RootSuite());

                bahamut::common::ShutdownLog();

                if (allPassed && bahamut::common::SeenWarningOrError())
                {
                    std::cout << "bahamut_test: " << bahamut::common::WarningOrErrorWriteCount()
                              << " warning-or-error log line(s) during passing run; first: "
                              << bahamut::common::FirstCapturedLine() << '\n';
                    exitCode = 1;
                }
                else
                {
                    exitCode = allPassed ? 0 : 1;
                }
            }
        }
    }
    catch (const std::exception& ex)
    {
        std::cerr << "bahamut_test: " << ex.what() << '\n';
        exitCode = 1;
    }

    bahamut::common::ShutdownLog();
    return exitCode;
}
