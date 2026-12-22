#include "env.h"
#include "framework/enums/test_status.h"
#include "framework/reporters/ctrf_reporter.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "json.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace
{
namespace fs = std::filesystem;

fs::path CurrentExecutablePath()
{
#ifdef _WIN32
    std::vector<char> path(MAX_PATH);
    const DWORD       length = GetModuleFileNameA(
        nullptr,
        path.data(),
        static_cast<DWORD>(path.size()));
    return length == 0 || length == path.size()
               ? fs::path{}
               : fs::path(std::string(path.data(), length));
#elif defined(__APPLE__)
    // macOS has no /proc; the dyld lookup reports the required size when the buffer is short.
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> path(size);
    if (size == 0 || _NSGetExecutablePath(path.data(), &size) != 0)
    {
        return fs::path{};
    }
    std::error_code error;
    const fs::path  resolved = fs::canonical(fs::path(path.data()), error);
    return error ? fs::path{} : resolved;
#else
    std::vector<char> path(4096);
    const ssize_t     length = readlink("/proc/self/exe", path.data(), path.size());
    return length <= 0 || static_cast<std::size_t>(length) == path.size()
               ? fs::path{}
               : fs::path(std::string(path.data(), static_cast<std::size_t>(length)));
#endif
}

std::optional<std::string> GetEnvironmentValue(const char* name)
{
    return bahamut::common::GetEnv(name);
}

void SetEnvironmentValue(const char* name, const std::optional<std::string>& value)
{
#ifdef _WIN32
    _putenv_s(name, value ? value->c_str() : "");
#else
    if (value)
    {
        setenv(name, value->c_str(), 1);
    }
    else
    {
        unsetenv(name);
    }
#endif
}

// Child runs must reach the Lua CLI, so they drop native selection and
// reporting state a parallel shard sets for its own process and restore it afterwards.
class SkipNativeTests
{
public:
    SkipNativeTests()
    {
        for (const char* name : kVariables)
        {
            saved_.emplace_back(name, GetEnvironmentValue(name));
            SetEnvironmentValue(name, std::nullopt);
        }
        SetEnvironmentValue("BAHAMUT_TEST_SKIP_NATIVE", std::string("1"));
    }

    ~SkipNativeTests()
    {
        for (const auto& [name, value] : saved_)
        {
            SetEnvironmentValue(name, value);
        }
    }

private:
    static constexpr std::array<const char*, 9> kVariables{
        "BAHAMUT_TEST_SKIP_NATIVE",
        "BAHAMUT_TEST_SKIP_LUA",
        "BAHAMUT_TEST_NATIVE_SHARD",
        "BAHAMUT_TEST_NATIVE_CASES",
        "BAHAMUT_TEST_NATIVE_FILTER",
        "BAHAMUT_TEST_NATIVE_LIST",
        "BAHAMUT_TEST_NATIVE_REPORT",
        "BAHAMUT_TEST_LUA_FILES",
        "BAHAMUT_TEST_LUA_LIST",
    };
    std::vector<std::pair<const char*, std::optional<std::string>>> saved_;
};

class ScopedEnvironment
{
public:
    ScopedEnvironment(const char* name, const std::optional<std::string>& value)
    : name_(name)
    , previous_(GetEnvironmentValue(name))
    {
        SetEnvironmentValue(name_, value);
    }

    ~ScopedEnvironment()
    {
        SetEnvironmentValue(name_, previous_);
    }

private:
    const char*                name_;
    std::optional<std::string> previous_;
};

struct ProcessResult
{
    bool          started{};
    bool          timedOut{};
    std::uint32_t exitCode{};
    std::string   output;
};

std::string ReadFile(const fs::path& path)
{
    std::ifstream      input(path, std::ios::binary);
    std::ostringstream contents;
    contents << input.rdbuf();
    return contents.str();
}

bool WriteFile(const fs::path& path, std::string_view contents)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    return output.good();
}

#ifdef _WIN32
std::string QuoteArgument(const std::string& argument)
{
    std::string quoted = "\"";
    std::size_t backslashes{};

    for (const char character : argument)
    {
        if (character == '\\')
        {
            ++backslashes;
            continue;
        }
        if (character == '"')
        {
            quoted.append(backslashes * 2 + 1, '\\');
            quoted.push_back('"');
            backslashes = 0;
            continue;
        }

        quoted.append(backslashes, '\\');
        backslashes = 0;
        quoted.push_back(character);
    }

    quoted.append(backslashes * 2, '\\');
    quoted.push_back('"');
    return quoted;
}
#else
std::string QuoteArgument(const std::string& argument)
{
    std::string quoted = "'";
    for (const char character : argument)
    {
        if (character == '\'')
        {
            quoted += "'\\''";
        }
        else
        {
            quoted.push_back(character);
        }
    }
    quoted.push_back('\'');
    return quoted;
}
#endif

ProcessResult RunProcess(
    const fs::path&                 executable,
    const fs::path&                 workingDirectory,
    const fs::path&                 outputPath,
    const std::vector<std::string>& arguments)
{
    ProcessResult result;

#ifdef _WIN32
    std::string commandLine = QuoteArgument(executable.string());
    for (const std::string& argument : arguments)
    {
        commandLine += ' ';
        commandLine += QuoteArgument(argument);
    }
    std::vector<char> commandLineBuffer(commandLine.begin(), commandLine.end());
    commandLineBuffer.push_back('\0');

    SECURITY_ATTRIBUTES securityAttributes{};
    securityAttributes.nLength        = sizeof(securityAttributes);
    securityAttributes.bInheritHandle = TRUE;
    const HANDLE outputHandle         = CreateFileA(
        outputPath.string().c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        &securityAttributes,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (outputHandle == INVALID_HANDLE_VALUE)
    {
        return result;
    }

    STARTUPINFOA startupInfo{};
    startupInfo.cb         = sizeof(startupInfo);
    startupInfo.dwFlags    = STARTF_USESTDHANDLES;
    startupInfo.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);
    startupInfo.hStdOutput = outputHandle;
    startupInfo.hStdError  = outputHandle;
    PROCESS_INFORMATION processInfo{};

    const BOOL created = CreateProcessA(
        executable.string().c_str(),
        commandLineBuffer.data(),
        nullptr,
        nullptr,
        TRUE,
        0,
        nullptr,
        workingDirectory.string().c_str(),
        &startupInfo,
        &processInfo);
    if (!created)
    {
        CloseHandle(outputHandle);
        return result;
    }
    result.started = true;

    // Only a hang guard: a loaded CI machine can take over a minute.
    DWORD waitResult = WaitForSingleObject(processInfo.hProcess, 300000);
    if (waitResult == WAIT_TIMEOUT)
    {
        result.timedOut = true;
        TerminateProcess(processInfo.hProcess, 1);
        waitResult = WaitForSingleObject(processInfo.hProcess, INFINITE);
    }
    if (waitResult == WAIT_OBJECT_0)
    {
        DWORD exitCode{};
        GetExitCodeProcess(processInfo.hProcess, &exitCode);
        result.exitCode = static_cast<std::uint32_t>(exitCode);
    }

    CloseHandle(processInfo.hThread);
    CloseHandle(processInfo.hProcess);
    CloseHandle(outputHandle);
    result.output = ReadFile(outputPath);
#else
    std::string commandLine = "cd " + QuoteArgument(workingDirectory.string()) + " && " + QuoteArgument(executable.string());
    for (const std::string& argument : arguments)
    {
        commandLine += ' ';
        commandLine += QuoteArgument(argument);
    }
    commandLine += " > " + QuoteArgument(outputPath.string()) + " 2>&1";

    const int status = std::system(commandLine.c_str());
    result.started   = status != -1;
    if (result.started && WIFEXITED(status))
    {
        result.exitCode = static_cast<std::uint32_t>(WEXITSTATUS(status));
    }
    else if (result.started)
    {
        result.exitCode = 1;
    }
    result.output = ReadFile(outputPath);
#endif
    return result;
}

class RunnerFixture
{
public:
    RunnerFixture(fs::path executable, fs::path projectRoot, fs::path scratchRoot)
    : executable_(std::move(executable))
    , projectRoot_(std::move(projectRoot))
    , scratchRoot_(std::move(scratchRoot))
    , suitesRoot_(scratchRoot_ / "suites")
    {
    }

    ProcessResult Run(std::string_view caseName, std::vector<std::string> arguments) const
    {
        arguments.insert(arguments.begin(), { "--suites", suitesRoot_.string() });
        return RunProcess(executable_, projectRoot_, scratchRoot_ / (std::string(caseName) + ".txt"), arguments);
    }

    const fs::path& SuitesRoot() const
    {
        return suitesRoot_;
    }

    fs::path ReportPath(std::string_view name) const
    {
        return scratchRoot_ / (std::string(name) + ".json");
    }

private:
    fs::path executable_;
    fs::path projectRoot_;
    fs::path scratchRoot_;
    fs::path suitesRoot_;
};

void ExpectExit(const ProcessResult& result, std::uint32_t expected, std::string_view context)
{
    BAHAMUT_REQUIRE(result.started, std::string(context) + " should start the runner");
    BAHAMUT_REQUIRE(!result.timedOut, std::string(context) + " should not time out");
    {
        INFO(context << " expected exit " << expected << " but got " << result.exitCode
                     << "\n--- runner output ---\n"
                     << result.output << "--- end output ---");
        BAHAMUT_REQUIRE(result.exitCode == expected, std::string(context) + " should have the expected exit code");
    }
}

bool Contains(const std::string& text, std::string_view needle)
{
    return text.find(needle) != std::string::npos;
}

bool HasCtrfShape(const fs::path& path, std::size_t expectedTests, std::size_t expectedPassed, std::size_t expectedFailed)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        std::cerr << "CTRF file was not created: " << path << '\n';
        return false;
    }

    const bahamut::common::Json report = bahamut::common::Json::parse(input, nullptr, false);
    if (report.is_discarded())
    {
        std::cerr << "CTRF file is not valid JSON: " << path << '\n';
        return false;
    }

    try
    {
        const auto& results        = report.at("results");
        const auto& summary        = results.at("summary");
        const auto& tests          = results.at("tests");
        bool        testShapeValid = tests.is_array();
        if (testShapeValid)
        {
            for (const auto& test : tests)
            {
                testShapeValid = test.is_object() &&
                                 test.contains("name") && test.at("name").is_string() &&
                                 test.contains("status") && test.at("status").is_string() &&
                                 test.contains("duration") && test.at("duration").is_number_integer();
                if (!testShapeValid)
                {
                    break;
                }
            }
        }

        const bool valid = report.at("reportFormat") == "CTRF" &&
                           report.at("specVersion").is_string() &&
                           report.at("generatedBy").is_string() &&
                           results.at("tool").at("name").is_string() &&
                           testShapeValid &&
                           tests.size() == expectedTests &&
                           summary.at("tests") == expectedTests &&
                           summary.at("passed") == expectedPassed &&
                           summary.at("failed") == expectedFailed &&
                           summary.at("pending").is_number_integer() &&
                           summary.at("skipped").is_number_integer() &&
                           summary.at("other").is_number_integer() &&
                           summary.at("start").is_number_integer() &&
                           summary.at("stop").is_number_integer() &&
                           summary.at("duration").is_number_integer();
        if (!valid)
        {
            std::cerr << "CTRF shape or counts did not match: " << report.dump() << '\n';
        }
        return valid;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "CTRF shape check failed: " << exception.what() << '\n';
        return false;
    }
}

void SetUpRunnerFixture(const RunnerFixture& fixture)
{
    const std::string selectorSpec                  = R"LUA(describe('selector fixture', function()
    it('selected case #alpha', function()
        assert(true)
    end)

    it('prefix case #alphabet', function()
        assert(true)
    end)

    it('other case #beta', function()
        assert(true)
    end)
end)
)LUA";
    const std::string envIsolationLeakSpec          = R"LUA(describe('env isolation leak source', function()
    it('sees the bare global inside its own environment', function()
        envIsolationLeakProbe = true
        assert(envIsolationLeakProbe == true, 'the leak-source global should be visible in this spec env')
    end)
end)
)LUA";
    const std::string envIsolationProbeSpec         = R"LUA(describe('env isolation probe', function()
    it('does not find the leak source global in _G', function()
        assert(rawget(_G, 'envIsolationLeakProbe') == nil, 'envIsolationLeakProbe leaked into _G across spec files')
    end)
end)
)LUA";
    const std::string noHelpersSpec                 = R"LUA(describe('binding fixture', function()
    it('has only production test bindings', function()
        assert(bahamut.test.matchHarnessSelection == nil, 'selector helper binding leaked into the runner')
        assert(bahamut.test.ctrfFixture == nil, 'CTRF helper binding leaked into the runner')
    end)
end)
)LUA";
    const std::string retrySpec                     = R"LUA(local attempts = 0
describe('retry fixture', function()
    it('passes on the second attempt', function()
        attempts = attempts + 1
        assert(attempts >= 2, 'first attempt should fail')
    end)
end)
)LUA";
    const std::string settingsPassSpec              = R"LUA(local original = bahamut.test.getSetting('main.SERVER_NAME')
local function baseline()
    assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
    assert(bahamut.settings.main.SERVER_NAME == original)
end

local ok, err = pcall(function()
    bahamut.test.setSetting('main.SERVER_NAME', 'outside scope')
end)
assert(not ok, tostring(err))

describe('settings synchronization', function()
    setup(function()
        bahamut.test.setSetting('main.SERVER_NAME', 'suite')
    end)

    teardown(function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'suite')
        bahamut.test.setSetting('main.SERVER_NAME', 'teardown')
    end)

    it('publishes and restores values', function()
        local held = bahamut.settings.main
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'suite')
        bahamut.test.setSetting('main.SERVER_NAME', 'first')
        bahamut.test.setSetting('main.SERVER_NAME', 'last')
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'last')
        assert(held.SERVER_NAME == 'last')
        assert(bahamut.settings.main.SERVER_NAME == 'last')

        local bad, badErr = pcall(function()
            bahamut.test.setSetting('main.SERVER_NAME', {})
        end)
        assert(not bad, tostring(badErr))

        bad, badErr = pcall(function()
            bahamut.test.setSetting('main.DOES_NOT_EXIST', 'unknown')
        end)
        assert(not bad, tostring(badErr))
    end)

    it('restores the suite value for the following test', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'suite')
        assert(bahamut.settings.main.SERVER_NAME == 'suite')
    end)

    describe('nested suite', function()
        setup(function()
            bahamut.test.setSetting('main.SERVER_NAME', 'nested')
        end)
        teardown(function()
            assert(bahamut.test.getSetting('main.SERVER_NAME') == 'nested')
        end)
        it('inherits and restores nested values', function()
            assert(bahamut.test.getSetting('main.SERVER_NAME') == 'nested')
            bahamut.test.setSetting('main.SERVER_NAME', 'nested test')
        end)
    end)

    it('restores the outer suite after the nested suite', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'suite')
    end)
end)

describe('settings following suite', function()
    it('sees the baseline', baseline)
end)
)LUA";
    const std::string settingsAssertionFailureSpec  = R"LUA(local original = bahamut.test.getSetting('main.SERVER_NAME')
describe('settings assertion failure', function()
    it('restores after an assertion failure', function()
        bahamut.test.setSetting('main.SERVER_NAME', 'failed assertion')
        assert(false, 'intentional settings assertion failure')
    end)

    it('following test sees the baseline', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
        assert(bahamut.settings.main.SERVER_NAME == original)
        print('SETTINGS_ASSERTION_BASELINE_OK')
    end)
end)
)LUA";
    const std::string settingsSetupFailureSpec      = R"LUA(local original = bahamut.test.getSetting('main.SERVER_NAME')
describe('settings setup failure', function()
    setup(function()
        bahamut.test.setSetting('main.SERVER_NAME', 'failed setup')
        error('intentional settings setup failure')
    end)

    it('does not run after setup failure', function()
        error('setup should have prevented this test')
    end)
end)

describe('settings setup following suite', function()
    it('following suite sees the baseline', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
        assert(bahamut.settings.main.SERVER_NAME == original)
        print('SETTINGS_SETUP_BASELINE_OK')
    end)
end)
)LUA";
    const std::string settingsBeforeEachFailureSpec = R"LUA(local original = bahamut.test.getSetting('main.SERVER_NAME')
describe('settings before_each failure', function()
    before_each(function()
        bahamut.test.setSetting('main.SERVER_NAME', 'failed before_each')
        error('intentional settings before_each failure')
    end)
    after_each(function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'failed before_each')
    end)

    it('does not run after before_each failure', function()
        error('before_each should have prevented this test')
    end)
end)

describe('settings before_each following suite', function()
    it('following suite sees the baseline', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
        assert(bahamut.settings.main.SERVER_NAME == original)
        print('SETTINGS_BEFORE_EACH_BASELINE_OK')
    end)
end)
)LUA";
    const std::string settingsAfterEachFailureSpec  = R"LUA(local original = bahamut.test.getSetting('main.SERVER_NAME')
local afterEachCalls = 0
describe('settings after_each failure', function()
    after_each(function()
        afterEachCalls = afterEachCalls + 1
        if afterEachCalls == 1 then
            bahamut.test.setSetting('main.SERVER_NAME', 'failed after_each')
            error('intentional settings after_each failure')
        end
    end)

    it('runs before the failing hook', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
    end)

    it('following test sees the baseline', function()
        assert(afterEachCalls == 1, 'the failing after_each hook did not run')
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
        assert(bahamut.settings.main.SERVER_NAME == original)
    end)
end)
)LUA";
    const std::string settingsTeardownFailureSpec   = R"LUA(local original = bahamut.test.getSetting('main.SERVER_NAME')
describe('settings teardown failure', function()
    teardown(function()
        bahamut.test.setSetting('main.SERVER_NAME', 'failed teardown')
        error('intentional settings teardown failure')
    end)

    it('runs before teardown', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
    end)
end)

describe('settings teardown following suite', function()
    it('following suite sees the baseline', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
        assert(bahamut.settings.main.SERVER_NAME == original)
        print('SETTINGS_TEARDOWN_BASELINE_OK')
    end)
end)
)LUA";
    const std::string settingsRetrySpec             = R"LUA(local original = bahamut.test.getSetting('main.SERVER_NAME')
local attempts = 0
describe('settings retry', function()
    before_each(function()
        attempts = attempts + 1
        bahamut.test.setSetting('main.SERVER_NAME', 'attempt ' .. attempts)
    end)
    after_each(function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'test ' .. attempts)
    end)

    it('restores each failed attempt before retrying', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == 'attempt ' .. attempts)
        bahamut.test.setSetting('main.SERVER_NAME', 'test ' .. attempts)
        if attempts == 1 then
            error('intentional settings retry failure')
        end
    end)
end)

describe('settings retry following suite', function()
    it('following suite sees the baseline', function()
        assert(bahamut.test.getSetting('main.SERVER_NAME') == original)
        assert(bahamut.settings.main.SERVER_NAME == original)
    end)
end)
)LUA";
    std::string       highByteSpec                  = "describe('byte fixture', function()\n    it('raw ";
    highByteSpec.push_back(static_cast<char>(0xE9));
    highByteSpec += " byte', function()\n        error('expected failure')\n    end)\nend)\n";

    fs::create_directories(fixture.SuitesRoot() / "helpers");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "helpers/walkthrough.lua", R"LUA(
bahamut.test.bootstrapLoads = (bahamut.test.bootstrapLoads or 0) + 1
bootstrapFileLocal = true
bahamut.test.bootstrap = function() return bahamut.test.bootstrapLoads end
describe('bootstrap self-test', function()
    it('registers once', function() assert(bahamut.test.bootstrap() == 1) end)
end)
)LUA"),
                    "should write framework bootstrap fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "bootstrap_spec.lua", R"LUA(
describe('bootstrap spec', function()
    it('uses the helper once', function()
        assert(bahamut.test.bootstrap() == 1)
        assert(bootstrapFileLocal == nil)
    end)
end)
)LUA"),
                    "should write bootstrap consumer fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "inventory_spec.lua", R"LUA(
describe('inventory fixture', function()
    assert(bahamut.test.bootstrap() == 1)
    setup(function() error('inventory ran setup') end)
    teardown(function() error('inventory ran teardown') end)
    before_each(function() error('inventory ran before_each') end)
    after_each(function() error('inventory ran after_each') end)
    it('selected #alpha', function() error('inventory ran a test') end)
    it('excluded #alpha', function() error('inventory ran a test') end)
    it('selected #beta', function() error('inventory ran a test') end)
end)
)LUA"),
                    "should write inventory fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "selector.lua", selectorSpec), "should write selector fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "no_helpers.lua", noHelpersSpec), "should write binding fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "env_isolation_leak.lua", envIsolationLeakSpec), "should write env isolation leak fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "env_isolation_probe.lua", envIsolationProbeSpec), "should write env isolation probe fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "retry.lua", retrySpec), "should write retry fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "settings_pass.lua", settingsPassSpec), "should write settings passing fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "settings_assertion_failure.lua", settingsAssertionFailureSpec), "should write settings assertion failure fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "settings_setup_failure.lua", settingsSetupFailureSpec), "should write settings setup failure fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "settings_before_each_failure.lua", settingsBeforeEachFailureSpec), "should write settings before_each failure fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "settings_after_each_failure.lua", settingsAfterEachFailureSpec), "should write settings after_each failure fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "settings_teardown_failure.lua", settingsTeardownFailureSpec), "should write settings teardown failure fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "settings_retry.lua", settingsRetrySpec), "should write settings retry fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "high_byte.lua", highByteSpec), "should write high-byte fixture");
    BAHAMUT_REQUIRE(WriteFile(fixture.SuitesRoot() / "broken.lua", "local =\n"), "should write broken fixture");
}

TEST_CASE("Current executable path resolves", "[runner][misc][cli]")
{
    const fs::path executable = CurrentExecutablePath();
    REQUIRE_FALSE(executable.empty());
    REQUIRE(fs::is_regular_file(executable));
}

TEST_CASE("Runner selection and exclusion filters pick the matching Lua tests", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestSelectionAndExclusion");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const ProcessResult included = fixture.Run(
        "include",
        { "--file", "selector[.]lua$", "--filter", "selected case" });
    ExpectExit(included, 0, "combined include selection");
    BAHAMUT_REQUIRE(Contains(included.output, "selector fixture::selected case #alpha"), "combined include selection should execute the selected test");
    BAHAMUT_REQUIRE((Contains(included.output, "1 test ran.") && Contains(included.output, "1 test.")), "combined include selection should report exactly one executed test");

    const ProcessResult fileExcluded = fixture.Run(
        "exclude_file",
        { "--file", "selector[.]lua$", "--no-file", "selector[.]lua$" });
    ExpectExit(fileExcluded, 1, "matching file exclusion");
    BAHAMUT_REQUIRE(Contains(fileExcluded.output, "selection matched no tests"), "matching file exclusion should fail through the zero-selection path");
}

TEST_CASE("Runner reports a failure for each malformed argument", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestArgumentFailures");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const ProcessResult zeroSelection = fixture.Run(
        "zero_selection",
        { "--file", "selector[.]lua$", "--filter", "missing" });
    ExpectExit(zeroSelection, 1, "zero selection");
    BAHAMUT_REQUIRE(Contains(zeroSelection.output, "bahamut_test: selection matched no tests"), "zero selection should print the documented message");

    const ProcessResult invalidRegex = fixture.Run("invalid_regex", { "--file", "[" });
    ExpectExit(invalidRegex, 2, "invalid regex");
    BAHAMUT_REQUIRE(Contains(invalidRegex.output, "bahamut_test: invalid regex '['"), "invalid regex should report the malformed selector");

    const ProcessResult missingValue = fixture.Run("missing_value", { "--filter" });
    ExpectExit(missingValue, 2, "missing selector value");
    BAHAMUT_REQUIRE(Contains(missingValue.output, "bahamut_test: --filter requires a value"), "missing selector value should report the malformed argument");

    const ProcessResult invalidRetry = fixture.Run("invalid_retry", { "--retry", "many" });
    ExpectExit(invalidRetry, 2, "invalid retry count");
    BAHAMUT_REQUIRE(Contains(invalidRetry.output, "bahamut_test: --retry requires a non-negative integer"), "invalid retry count should report the malformed argument");
}

TEST_CASE("Runner retries a failing Lua test until it passes", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestRetry");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const ProcessResult result = fixture.Run("retry", { "--file", "retry[.]lua$", "--retry", "1" });
    ExpectExit(result, 0, "retrying Lua test");
    BAHAMUT_REQUIRE(Contains(result.output, "retry fixture::passes on the second attempt"), "the retried case should be reported once after it passes");
}

TEST_CASE("Runner restores settings after each Lua suite scope", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestSettingsScopes");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const ProcessResult pass = fixture.Run(
        "settings_pass",
        { "--file", "settings_pass[.]lua$", "--keep-going" });
    ExpectExit(pass, 0, "settings scope passing run");
    BAHAMUT_REQUIRE(Contains(pass.output, "settings synchronization::publishes and restores values"), "settings scope passing run should execute the synchronization case");

    const ProcessResult assertionFailure = fixture.Run(
        "settings_assertion_failure",
        { "--file", "settings_assertion_failure[.]lua$", "--keep-going" });
    ExpectExit(assertionFailure, 1, "settings scope assertion failure run");
    BAHAMUT_REQUIRE(Contains(assertionFailure.output, "SETTINGS_ASSERTION_BASELINE_OK"), "settings scope assertion failure run should restore before the following test");

    const ProcessResult setupFailure = fixture.Run(
        "settings_setup_failure",
        { "--file", "settings_setup_failure[.]lua$", "--keep-going" });
    ExpectExit(setupFailure, 1, "settings scope setup failure run");
    BAHAMUT_REQUIRE(Contains(setupFailure.output, "SETTINGS_SETUP_BASELINE_OK"), "settings scope setup failure run should restore before the following suite");

    const ProcessResult beforeEachFailure = fixture.Run(
        "settings_before_each_failure",
        { "--file", "settings_before_each_failure[.]lua$", "--keep-going" });
    ExpectExit(beforeEachFailure, 1, "settings scope before_each failure run");
    BAHAMUT_REQUIRE(Contains(beforeEachFailure.output, "SETTINGS_BEFORE_EACH_BASELINE_OK"), "settings scope before_each failure run should restore before the following suite");

    const ProcessResult afterEachFailure = fixture.Run(
        "settings_after_each_failure",
        { "--file", "settings_after_each_failure[.]lua$", "--keep-going" });
    ExpectExit(afterEachFailure, 1, "settings scope after_each failure run");
    BAHAMUT_REQUIRE(Contains(afterEachFailure.output, "settings after_each failure::following test sees the baseline"), "settings scope after_each failure run should restore before the following test");

    const ProcessResult teardownFailure = fixture.Run(
        "settings_teardown_failure",
        { "--file", "settings_teardown_failure[.]lua$", "--keep-going" });
    ExpectExit(teardownFailure, 1, "settings scope teardown failure run");
    BAHAMUT_REQUIRE(Contains(teardownFailure.output, "SETTINGS_TEARDOWN_BASELINE_OK"), "settings scope teardown failure run should restore before the following suite");

    const ProcessResult retry = fixture.Run(
        "settings_retry",
        { "--file", "settings_retry[.]lua$", "--retry", "1", "--keep-going" });
    ExpectExit(retry, 0, "settings scope retry run");
    BAHAMUT_REQUIRE(Contains(retry.output, "settings retry following suite::following suite sees the baseline"), "settings scope retry run should restore every attempt before the following suite");
}

TEST_CASE("Runner emits a valid CTRF report for passing and failing runs", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestCtrfReports");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const fs::path      passReport = fixture.ReportPath("pass");
    const ProcessResult pass       = fixture.Run(
        "ctrf_pass",
        { "--file", "selector[.]lua$", "--filter", "selected case", "--output", passReport.string() });
    ExpectExit(pass, 0, "passing CTRF run");
    BAHAMUT_REQUIRE(HasCtrfShape(passReport, 3, 1, 0), "passing CTRF run should emit the required shape");

    const fs::path      highByteReport = fixture.ReportPath("high_byte");
    const ProcessResult highByte       = fixture.Run(
        "ctrf_high_byte",
        { "--file", "high_byte[.]lua$", "--output", highByteReport.string() });
    ExpectExit(highByte, 1, "high-byte CTRF run");
    BAHAMUT_REQUIRE(!ReadFile(highByteReport).empty(), "high-byte CTRF report should not be empty");
    BAHAMUT_REQUIRE(HasCtrfShape(highByteReport, 1, 0, 1), "high-byte CTRF report should remain valid and reflect the failed test");

    const fs::path      loadErrorReport = fixture.ReportPath("load_error");
    const ProcessResult loadError       = fixture.Run(
        "ctrf_load_error",
        { "--file", "broken[.]lua$", "--output", loadErrorReport.string() });
    ExpectExit(loadError, 1, "Lua load error CTRF run");
    BAHAMUT_REQUIRE(Contains(loadError.output, "near '='"), "console output should contain the real Lua parser error");
    BAHAMUT_REQUIRE(HasCtrfShape(loadErrorReport, 1, 0, 1), "Lua load error should emit a failed CTRF result");

    std::ifstream               input(loadErrorReport, std::ios::binary);
    const bahamut::common::Json report = bahamut::common::Json::parse(input, nullptr, false);
    if (!report.is_discarded())
    {
        const std::string message = report["results"]["tests"][0].value("message", "");
        BAHAMUT_REQUIRE(Contains(message, "near '='"), "CTRF failure text should contain the real Lua parser error");
        BAHAMUT_REQUIRE(message != "Test loading or setup failed", "CTRF failure text should not use the generic load error");
    }
}

TEST_CASE("CTRF report records retries and flaky tests and test logs", "[runner][misc][cli]")
{
    using bahamut::test::TestResult;
    using bahamut::test::TestStatus;

    const std::vector<TestResult> results = {
        { "suite", "steady", TestStatus::Passed, std::chrono::milliseconds(1), {}, {}, "a.lua", 1, false },
        { "suite", "recovers", TestStatus::Passed, std::chrono::milliseconds(2), {}, { "first line", "second line" }, "a.lua", 2, true },
        { "suite", "keeps failing", TestStatus::Failed, std::chrono::milliseconds(3), "boom", {}, "a.lua", 3, false },
    };
    const bahamut::common::Json report = bahamut::common::Json::parse(
        bahamut::test::CtrfReporter::Serialize(results, std::chrono::milliseconds(10), 0));
    const auto& tests = report["results"]["tests"];
    BAHAMUT_REQUIRE(tests.size() == 3, "all results should be reported");
    BAHAMUT_REQUIRE((!tests[0].contains("retries") && !tests[0].contains("flaky") && !tests[0].contains("extra")), "a first-attempt pass should carry no retry fields");
    BAHAMUT_REQUIRE((tests[1].value("retries", 0) == 1 && tests[1].value("flaky", false) && tests[1]["extra"]["logs"].size() == 2), "a recovered test should be flaky with its logs");
    BAHAMUT_REQUIRE((tests[2].value("retries", 0) == 2 && !tests[2].contains("flaky")), "a failing test should report its retries and no flaky flag");

    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestCtrfFlaky");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const fs::path      retryReport = fixture.ReportPath("retry");
    const ProcessResult retry       = fixture.Run("ctrf_retry", { "--file", "retry[.]lua$", "--no-file", "settings_retry", "--retry", "1", "--output", retryReport.string() });
    ExpectExit(retry, 0, "retried CTRF run");
    std::ifstream               input(retryReport, std::ios::binary);
    const bahamut::common::Json retryJson = bahamut::common::Json::parse(input, nullptr, false);
    BAHAMUT_REQUIRE((!retryJson.is_discarded() && retryJson["results"]["tests"].size() == 1), "retried CTRF run should report one test");
    if (!retryJson.is_discarded() && retryJson["results"]["tests"].size() == 1)
    {
        const auto& test = retryJson["results"]["tests"][0];
        BAHAMUT_REQUIRE((test.value("status", "") == "passed" && test.value("flaky", false) && test.value("retries", 0) == 1), "a test that passes on retry should be flagged flaky");
    }
}

TEST_CASE("Runner exposes only production test bindings to Lua", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestHelperBindingsAreAbsent");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const ProcessResult result = fixture.Run("helper_bindings", { "--file", "no_helpers[.]lua$" });
    INFO(result.output);
    ExpectExit(result, 0, "helper binding absence");
    BAHAMUT_REQUIRE(Contains(result.output, "binding fixture::has only production test bindings"), "the real runner should execute the helper-binding absence fixture");
}

TEST_CASE("Runner keeps spec globals from leaking across Lua files", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestEnvIsolation");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    // The probe file sorts after the leak file, so it runs second.
    const ProcessResult result = fixture.Run("env_isolation", { "--file", "env_isolation_" });
    INFO(result.output);
    ExpectExit(result, 0, "env isolation run");
    const std::size_t leakAt  = result.output.find("env isolation leak source::sees the bare global inside its own environment");
    const std::size_t probeAt = result.output.find("env isolation probe::does not find the leak source global in _G");
    BAHAMUT_REQUIRE((leakAt != std::string::npos && probeAt != std::string::npos && leakAt < probeAt), "the leak spec should run before the probe spec");
}

TEST_CASE("Runner applies the Lua file list together with include and exclude selectors", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestLuaFileSelection");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const ProcessResult bootstrap = fixture.Run(
        "bootstrap", { "--file", "bootstrap_spec[.]lua$", "--no-file", "helpers/" });
    ExpectExit(bootstrap, 0, "helper bootstrap under file selectors");
    BAHAMUT_REQUIRE(Contains(bootstrap.output, "bootstrap spec::uses the helper once"), "selected spec should use the bootstrapped helper");
    BAHAMUT_REQUIRE(!Contains(bootstrap.output, "bootstrap self-test::"), "excluded helper self-tests should not register");

    const fs::path files = fixture.ReportPath("lua_files");
    BAHAMUT_REQUIRE(WriteFile(files, "bootstrap_spec.lua\nselector.lua\n"), "should write Lua file list");
    {
        const ScopedEnvironment selection("BAHAMUT_TEST_LUA_FILES", files.string());
        const ProcessResult     restricted = fixture.Run(
            "restricted", { "--file", "bootstrap_spec[.]lua$", "--file", "retry[.]lua$" });
        ExpectExit(restricted, 0, "file list AND include selectors");
        BAHAMUT_REQUIRE((Contains(restricted.output, "bootstrap spec::uses the helper once") && !Contains(restricted.output, "selector fixture::") && !Contains(restricted.output, "retry fixture::")), "file lists should intersect the OR of include selectors");
        const ProcessResult excluded = fixture.Run("restricted_excluded", { "--no-file", "bootstrap_spec|selector" });
        ExpectExit(excluded, 1, "file list AND exclude selectors");
        BAHAMUT_REQUIRE(Contains(excluded.output, "selection matched no tests"), "exclusions should still apply");
    }
    {
        const ScopedEnvironment selection("BAHAMUT_TEST_LUA_FILES", (files.string() + ".missing"));
        const ProcessResult     missing = fixture.Run("missing_lua_list", {});
        ExpectExit(missing, 2, "missing Lua file list");
        BAHAMUT_REQUIRE(Contains(missing.output, "cannot read BAHAMUT_TEST_LUA_FILES"), "missing list should name its variable");
    }
    BAHAMUT_REQUIRE(WriteFile(files, "missing.lua\n"), "should write invalid Lua file list");
    {
        const ScopedEnvironment selection("BAHAMUT_TEST_LUA_FILES", files.string());
        const ProcessResult     missing = fixture.Run("missing_lua_file", {});
        ExpectExit(missing, 2, "missing listed Lua file");
        BAHAMUT_REQUIRE(Contains(missing.output, "invalid or missing path in BAHAMUT_TEST_LUA_FILES: missing.lua"), "missing spec should identify the listed path");
    }
    BAHAMUT_REQUIRE(WriteFile(files, "helpers/walkthrough.lua\n"), "should write helper self-test file list");
    {
        const ScopedEnvironment selection("BAHAMUT_TEST_LUA_FILES", files.string());
        const ProcessResult     selfTest = fixture.Run("bootstrap_self_test", {});
        ExpectExit(selfTest, 0, "selected helper self-test");
        BAHAMUT_REQUIRE(Contains(selfTest.output, "bootstrap self-test::registers once"), "selected helper self-test should execute");
    }
}

TEST_CASE("Runner lists the selected Lua tests without a database or execution", "[runner][misc][cli]")
{
    const SkipNativeTests                               skipNativeTests;
    const bahamut::tests::harness::ProcessTempDirectory scratch("cli", "TestLuaInventory");
    const RunnerFixture                                 fixture(CurrentExecutablePath(), fs::current_path(), scratch.Path());
    SetUpRunnerFixture(fixture);

    const fs::path          report = fixture.ReportPath("lua_inventory");
    const ScopedEnvironment inventory("BAHAMUT_TEST_LUA_LIST", report.string());
    const ScopedEnvironment skipLua("BAHAMUT_TEST_SKIP_LUA", std::string("1"));
    const ScopedEnvironment sqlHost("BAHAMUT_NETWORK_SQL_HOST", std::string("invalid.invalid"));
    const ProcessResult     result = fixture.Run(
        "lua_inventory", { "--file", "inventory_spec[.]lua$", "--filter", "selected #alpha" });
    ExpectExit(result, 0, "Lua inventory without database or execution");
    std::ifstream               input(report, std::ios::binary);
    const bahamut::common::Json data = bahamut::common::Json::parse(input, nullptr, false);
    input.close();
    BAHAMUT_REQUIRE((!data.is_discarded() && data.contains("tests") && data["tests"].size() == 1), "inventory should contain only selected tests");
    if (!data.is_discarded() && data.contains("tests") && data["tests"].size() == 1)
    {
        BAHAMUT_REQUIRE((data["tests"][0].value("identity", "") == "inventory fixture > selected #alpha" && data["tests"][0].value("filePath", "") == "inventory_spec.lua"), "inventory should retain the full identity and relative source file");
    }
    const ProcessResult broken = fixture.Run("broken_inventory", { "--file", "broken[.]lua$" });
    ExpectExit(broken, 1, "inventory collection error");
    const ProcessResult highByte = fixture.Run("high_byte_inventory", { "--file", "high_byte[.]lua$" });
    ExpectExit(highByte, 0, "high-byte inventory");
    std::ifstream               highByteInput(report, std::ios::binary);
    const bahamut::common::Json highByteData = bahamut::common::Json::parse(highByteInput, nullptr, false);
    BAHAMUT_REQUIRE((!highByteData.is_discarded() && highByteData.contains("tests") && highByteData["tests"].size() == 1), "inventory should serialize the same high-byte identity as CTRF");
}

} // namespace
