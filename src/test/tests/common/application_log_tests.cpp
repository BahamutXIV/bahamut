#include <catch2/catch_test_macros.hpp>

#include "application.h"
#include "engine.h"
#include "env.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "log/log.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{
namespace fs = std::filesystem;

#if defined(_MSC_VER)
void SetEnvVar(const char* name, const char* value)
{
    _putenv_s(name, value);
}

void ClearEnvVar(const char* name)
{
    _putenv_s(name, "");
}
#else
void SetEnvVar(const char* name, const char* value)
{
    setenv(name, value, 1);
}

void ClearEnvVar(const char* name)
{
    unsetenv(name);
}
#endif

class ScopedEnvVar
{
public:
    ScopedEnvVar(const char* name, const char* value)
    : name_(name)
    , previous_(bahamut::common::GetEnv(name))
    {
        if (value)
        {
            SetEnvVar(name_, value);
        }
        else
        {
            ClearEnvVar(name_);
        }
    }

    ~ScopedEnvVar()
    {
        if (previous_)
        {
            SetEnvVar(name_, previous_->c_str());
        }
        else
        {
            ClearEnvVar(name_);
        }
    }

    ScopedEnvVar(const ScopedEnvVar&)            = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    const char*                name_;
    std::optional<std::string> previous_;
};

struct ScopedLogReset
{
    ~ScopedLogReset()
    {
        bahamut::common::ShutdownLog();
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    }
};

[[nodiscard]] std::string ReadFile(const fs::path& path)
{
    std::ifstream      file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

[[nodiscard]] std::size_t CountOccurrences(const std::string& haystack, std::string_view needle)
{
    std::size_t count = 0;
    std::size_t pos   = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos)
    {
        ++count;
        pos += needle.size();
    }
    return count;
}

constexpr char kBannerSeparator[] =
    "================================================================";

class TrivialEngine final : public bahamut::common::Engine
{
public:
    int Run() override
    {
        return 0;
    }
};

enum class TimerEvent : std::uint8_t
{
    Raise,
    RestoreTrue,
    RestoreFalse,
    EngineDestroyed
};

// Timer callbacks are noexcept, so the probe records into fixed storage only.
struct TimerProbe
{
    static constexpr std::size_t kCapacity = 16;

    bool                              forcedResult = false;
    std::array<TimerEvent, kCapacity> events{};
    std::size_t                       eventCount        = 0;
    bool                              overflow          = false;
    int                               raises            = 0;
    int                               restoreAttempts   = 0;
    int                               effectiveReleases = 0;
    int                               outstanding       = 0;
    int                               factoryCalls      = 0;
    int                               runCalls          = 0;
    int                               engineDestroyed   = 0;

    void Record(TimerEvent event) noexcept
    {
        if (eventCount == kCapacity)
        {
            overflow = true;
            return;
        }
        events[eventCount++] = event;
    }

    [[nodiscard]] std::vector<TimerEvent> Events(bool timerOnly) const
    {
        std::vector<TimerEvent> result;
        for (std::size_t index = 0; index < eventCount; ++index)
        {
            if (!timerOnly || events[index] != TimerEvent::EngineDestroyed)
            {
                result.push_back(events[index]);
            }
        }
        return result;
    }
};

bool ProbeRaise(void* context) noexcept
{
    TimerProbe& probe = *static_cast<TimerProbe*>(context);
    ++probe.raises;
    probe.Record(TimerEvent::Raise);
    if (probe.forcedResult)
    {
        ++probe.outstanding;
    }
    return probe.forcedResult;
}

void ProbeRestore(void* context, bool raised) noexcept
{
    TimerProbe& probe = *static_cast<TimerProbe*>(context);
    ++probe.restoreAttempts;
    probe.Record(raised ? TimerEvent::RestoreTrue : TimerEvent::RestoreFalse);
    if (raised)
    {
        ++probe.effectiveReleases;
        --probe.outstanding;
    }
}

class ProbeEngine final : public bahamut::common::Engine
{
public:
    ProbeEngine(TimerProbe& probe, std::string marker)
    : probe_(probe)
    , marker_(std::move(marker))
    {
    }

    ~ProbeEngine() override
    {
        ShowInfoFmt("{}", marker_);
        ++probe_.engineDestroyed;
        probe_.Record(TimerEvent::EngineDestroyed);
    }

    int Run() override
    {
        ++probe_.runCalls;
        return 0;
    }

private:
    TimerProbe& probe_;
    std::string marker_;
};

class TestApplication final : public bahamut::common::Application
{
public:
    TestApplication(bahamut::common::ApplicationConfig config, int argc, char** argv)
    : bahamut::common::Application(std::move(config), argc, argv)
    {
    }

    TestApplication(
        bahamut::common::ApplicationConfig config, int argc, char** argv, TimerProbe& probe, std::string marker)
    : bahamut::common::Application(
          std::move(config), argc, argv, TimerCallbacks{ &probe, &ProbeRaise, &ProbeRestore })
    , probe_(&probe)
    , marker_(std::move(marker))
    {
    }

protected:
    std::unique_ptr<bahamut::common::Engine> CreateEngine() override
    {
        if (probe_ != nullptr)
        {
            ++probe_->factoryCalls;
            return std::make_unique<ProbeEngine>(*probe_, marker_);
        }
        return std::make_unique<TrivialEngine>();
    }

private:
    TimerProbe* probe_ = nullptr;
    std::string marker_;
};

void ConstructAndDestroy(const fs::path& logPath, const fs::path& settingsRoot)
{
    std::vector<std::string> argStrings = { "exe", "--log=" + logPath.string() };
    std::vector<char*>       argv;
    argv.reserve(argStrings.size());
    for (std::string& arg : argStrings)
    {
        argv.push_back(arg.data());
    }

    TestApplication app(
        bahamut::common::ApplicationConfig{ "testsvc", {}, settingsRoot },
        static_cast<int>(argv.size()),
        argv.data());
}

TEST_CASE("Application log writes the run banner and default pattern on init", "[common][application-log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_application_log_tests", "TestBannerAndPatternOnInit");
    const ScopedLogReset                                logReset;
    const ScopedEnvVar                                  infoEnvironment("BAHAMUT_LOG_INFO", nullptr);
    const fs::path                                      settingsRoot = tempDirectory.Path() / "settings-root";
    fs::create_directories(settingsRoot / "settings" / "default");

    const fs::path  path = tempDirectory.Path() / "app_a.log";
    std::error_code errorCode;
    fs::remove(path, errorCode);

    ConstructAndDestroy(path, settingsRoot);

    BAHAMUT_REQUIRE(fs::exists(path), "the log file should exist after construction");

    const std::string content = ReadFile(path);

    BAHAMUT_REQUIRE(content.find(kBannerSeparator) != std::string::npos, "the banner separator should appear");
    BAHAMUT_REQUIRE(content.find("Begin testsvc-server init...") != std::string::npos, "the run boundary banner should appear");
    BAHAMUT_REQUIRE(content.find("[testsvc][info]") != std::string::npos, "the default pattern should render the service and level tokens");
}

TEST_CASE("Application log appends across constructions", "[common][application-log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_application_log_tests", "TestAppendsAcrossConstruction");
    const ScopedLogReset                                logReset;
    const ScopedEnvVar                                  infoEnvironment("BAHAMUT_LOG_INFO", nullptr);
    const fs::path                                      settingsRoot = tempDirectory.Path() / "settings-root";
    fs::create_directories(settingsRoot / "settings" / "default");

    const fs::path  path = tempDirectory.Path() / "app_b.log";
    std::error_code errorCode;
    fs::remove(path, errorCode);

    ConstructAndDestroy(path, settingsRoot);
    const std::uintmax_t sizeAfterFirst = fs::file_size(path, errorCode);

    ConstructAndDestroy(path, settingsRoot);
    const std::uintmax_t sizeAfterSecond = fs::file_size(path, errorCode);

    const std::string content     = ReadFile(path);
    const std::size_t bannerCount = CountOccurrences(content, "Begin testsvc-server init...");

    BAHAMUT_REQUIRE(bannerCount == 2, "two constructions on the same path should produce two run banners");
    BAHAMUT_REQUIRE(sizeAfterSecond > sizeAfterFirst, "the file should grow, not truncate, across constructions");
}

TEST_CASE("Application log seconds since start measures from construction", "[common][application-log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_application_log_tests", "TestSecondsSinceStartMeasuresFromConstruction");
    const ScopedLogReset                                logReset;
    const ScopedEnvVar                                  infoEnvironment("BAHAMUT_LOG_INFO", nullptr);
    const fs::path                                      settingsRoot = tempDirectory.Path() / "settings-root";
    fs::create_directories(settingsRoot / "settings" / "default");

    const fs::path  path = tempDirectory.Path() / "app_d.log";
    std::error_code errorCode;
    fs::remove(path, errorCode);

    ConstructAndDestroy(path, settingsRoot);

    const double elapsed = bahamut::common::Application::SecondsSinceStart();
    BAHAMUT_REQUIRE(elapsed >= 0.0, "elapsed seconds since construction should be non-negative");
    BAHAMUT_REQUIRE(elapsed < 60.0, "elapsed seconds since construction should be well under a minute");
}

void LogFromSiteAlpha()
{
    ShowInfoFmt("call-site-marker-alpha");
}

void LogFromSiteBeta()
{
    ShowInfoFmt("call-site-marker-beta");
}

TEST_CASE("Application log info lines render distinct call site scopes", "[common][application-log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_application_log_tests", "TestInfoLinesRenderDistinctCallSiteScopes");
    const ScopedLogReset                                logReset;
    const ScopedEnvVar                                  infoEnvironment("BAHAMUT_LOG_INFO", nullptr);
    const fs::path                                      settingsRoot = tempDirectory.Path() / "settings-root";
    fs::create_directories(settingsRoot / "settings" / "default");

    const fs::path  path = tempDirectory.Path() / "app_e.log";
    std::error_code errorCode;
    fs::remove(path, errorCode);

    {
        std::vector<std::string> argStrings = { "exe", "--log=" + path.string() };
        std::vector<char*>       argv;
        argv.reserve(argStrings.size());
        for (std::string& arg : argStrings)
        {
            argv.push_back(arg.data());
        }

        TestApplication app(
            bahamut::common::ApplicationConfig{ "testsvc", {}, settingsRoot },
            static_cast<int>(argv.size()),
            argv.data());

        LogFromSiteAlpha();
        LogFromSiteBeta();
    }

    const std::string content = ReadFile(path);

    const std::size_t alphaLinePos = content.find("call-site-marker-alpha");
    const std::size_t betaLinePos  = content.find("call-site-marker-beta");
    BAHAMUT_REQUIRE(alphaLinePos != std::string::npos, "the alpha marker line should appear");
    BAHAMUT_REQUIRE(betaLinePos != std::string::npos, "the beta marker line should appear");

    const std::size_t alphaLineEnd = content.find('\n', alphaLinePos);
    const std::size_t betaLineEnd  = content.find('\n', betaLinePos);
    const std::string alphaLine    = content.substr(alphaLinePos, alphaLineEnd - alphaLinePos);
    const std::string betaLine     = content.substr(betaLinePos, betaLineEnd - betaLinePos);

    BAHAMUT_REQUIRE(alphaLine.find("LogFromSiteAlpha") != std::string::npos, "the alpha line should carry the LogFromSiteAlpha call-site scope");
    BAHAMUT_REQUIRE(betaLine.find("LogFromSiteBeta") != std::string::npos, "the beta line should carry the LogFromSiteBeta call-site scope");
    BAHAMUT_REQUIRE(alphaLine.find("LogFromSiteBeta") == std::string::npos, "the alpha line should not carry the beta call-site scope");
    BAHAMUT_REQUIRE(betaLine.find("LogFromSiteAlpha") == std::string::npos, "the beta line should not carry the alpha call-site scope");
}

TEST_CASE("Application log banner is written when the info gate is off", "[common][application-log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_application_log_tests", "TestBannerUnconditionalWhenInfoGateOff");
    const ScopedLogReset                                logReset;
    const ScopedEnvVar                                  infoEnvironment("BAHAMUT_LOG_INFO", nullptr);
    const fs::path                                      settingsRoot = tempDirectory.Path() / "settings-root";
    fs::create_directories(settingsRoot / "settings" / "default");

    const fs::path  path = tempDirectory.Path() / "app_c.log";
    std::error_code errorCode;
    fs::remove(path, errorCode);

    const ScopedEnvVar disabledInfo("BAHAMUT_LOG_INFO", "0");

    std::vector<std::string> argStrings = { "exe", "--log=" + path.string() };
    std::vector<char*>       argv;
    argv.reserve(argStrings.size());
    for (std::string& arg : argStrings)
    {
        argv.push_back(arg.data());
    }

    {
        TestApplication app(
            bahamut::common::ApplicationConfig{ "testsvc", {}, settingsRoot },
            static_cast<int>(argv.size()),
            argv.data());

        ShowInfoFmt("should-be-gated-marker");
    }

    const std::string content = ReadFile(path);

    BAHAMUT_REQUIRE(content.find(kBannerSeparator) != std::string::npos, "the banner separator should appear even with LOG_INFO=0");
    BAHAMUT_REQUIRE(content.find("Begin testsvc-server init...") != std::string::npos, "the run boundary banner should appear even with LOG_INFO=0");
    BAHAMUT_REQUIRE(content.find("should-be-gated-marker") == std::string::npos, "a normal ShowInfoFmt call should stay suppressed by LOG_INFO=0");
}

// Saves what the fixture's logging touches and restores it after logging shuts
// down.
class ScopedLogState
{
public:
    ScopedLogState()
    : settings_(bahamut::common::ActiveLogSettings())
    {
    }

    ~ScopedLogState()
    {
        bahamut::common::ShutdownLog();
        bahamut::common::SetActiveLogSettings(settings_);
    }

    ScopedLogState(const ScopedLogState&)            = delete;
    ScopedLogState& operator=(const ScopedLogState&) = delete;

private:
    bahamut::common::LogSettings settings_;
};

void WriteTextFile(const fs::path& path, std::string_view text)
{
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file << text;
    file.flush();
    BAHAMUT_REQUIRE(file.good(), "the fixture file should be written");
}

constexpr char kValidLoggingLua[] =
    "bahamut = bahamut or {}\n"
    "bahamut.settings = bahamut.settings or {}\n"
    "bahamut.settings.logging = { PATTERN = '%v', JSON_ENABLED = false, LOG_INFO = true }\n";

void RunTimerConstructionScenario(bool forcedResult)
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory(
        "bahamut_application_log_tests", forcedResult ? "TimerAcquisitionTrue" : "TimerAcquisitionFalse");
    const ScopedLogState logState;
    const ScopedEnvVar   genericPattern("BAHAMUT_LOGGING_PATTERN", "%v");
    const ScopedEnvVar   aliasPattern("BAHAMUT_PATTERN", "%v");
    const ScopedEnvVar   genericJson("BAHAMUT_LOGGING_JSON_ENABLED", "0");
    const ScopedEnvVar   aliasJson("BAHAMUT_JSON_ENABLED", "0");
    const ScopedEnvVar   genericInfo("BAHAMUT_LOGGING_LOG_INFO", "1");
    const ScopedEnvVar   aliasInfo("BAHAMUT_LOG_INFO", "1");

    const fs::path brokenRoot = tempDirectory.Path() / "broken";
    const fs::path validRoot  = tempDirectory.Path() / "valid";
    const fs::path brokenFile = brokenRoot / "settings" / "default" / "broken.lua";
    const fs::path retryLog   = tempDirectory.Path() / "retry.log";
    WriteTextFile(brokenFile, "this is not valid lua @@@ {{{\n");
    WriteTextFile(validRoot / "settings" / "default" / "logging.lua", kValidLoggingLua);

    // Argument storage outlives both constructions.
    std::vector<std::string> argStrings = { "exe", "--log=" + retryLog.string() };
    std::vector<char*>       argv;
    argv.reserve(argStrings.size());
    for (std::string& arg : argStrings)
    {
        argv.push_back(arg.data());
    }
    const int argc = static_cast<int>(argv.size());

    const std::string marker = forcedResult ? "engine-destroyed-marker-true" : "engine-destroyed-marker-false";
    TimerProbe        probe;
    probe.forcedResult = forcedResult;

    const TimerEvent restoreEvent = forcedResult ? TimerEvent::RestoreTrue : TimerEvent::RestoreFalse;
    const int        releases     = forcedResult ? 1 : 0;
    bool             threw        = false;
    std::string      message;
    try
    {
        TestApplication app(
            bahamut::common::ApplicationConfig{ "timersvc", {}, brokenRoot }, argc, argv.data(), probe, marker);
    }
    catch (const std::runtime_error& error)
    {
        threw   = true;
        message = error.what();
    }

    const std::string prefix = "settings: failed to execute " + brokenFile.string() + ": ";
    BAHAMUT_REQUIRE(threw, "construction over a malformed settings file should throw std::runtime_error");
    BAHAMUT_REQUIRE((message.size() > prefix.size() && message.compare(0, prefix.size(), prefix) == 0),
                    "the error should name the broken file followed by a Lua diagnostic");
    BAHAMUT_REQUIRE((probe.factoryCalls == 0 && probe.runCalls == 0 && probe.engineDestroyed == 0),
                    "a failed construction should create no engine");

    // Checked before retry or cleanup so a later successful destructor cannot hide a missing rollback.
    const std::vector<TimerEvent> failedEvents   = probe.Events(false);
    const std::vector<TimerEvent> expectedFailed = { TimerEvent::Raise, restoreEvent };
    BAHAMUT_REQUIRE(!probe.overflow, "the probe should not overflow");
    BAHAMUT_REQUIRE(failedEvents == expectedFailed, "failed construction should raise once then restore the saved result");
    BAHAMUT_REQUIRE(probe.raises == 1, "failed construction should raise once");
    BAHAMUT_REQUIRE(probe.restoreAttempts == 1, "failed construction should attempt exactly one restore");
    BAHAMUT_REQUIRE(probe.effectiveReleases == releases, "only a true acquisition should be effectively released");
    BAHAMUT_REQUIRE(probe.outstanding == 0, "failed construction should leave no outstanding timer request");

    {
        TestApplication app(
            bahamut::common::ApplicationConfig{ "timersvc", {}, validRoot }, argc, argv.data(), probe, marker);

        BAHAMUT_REQUIRE((probe.raises == 2 && probe.restoreAttempts == 1), "a live Application should not have restored yet");
        BAHAMUT_REQUIRE(probe.effectiveReleases == releases, "a live Application should not release its request");
        BAHAMUT_REQUIRE(probe.outstanding == releases, "a live Application should own its request");
        BAHAMUT_REQUIRE((probe.factoryCalls == 0 && probe.runCalls == 0 && probe.engineDestroyed == 0),
                        "construction alone should create no engine");

        BAHAMUT_REQUIRE(app.Run() == 0, "Run should return the engine result");
        BAHAMUT_REQUIRE((probe.factoryCalls == 1 && probe.runCalls == 1 && probe.engineDestroyed == 0),
                        "Run should create and keep one engine");
    }

    BAHAMUT_REQUIRE(probe.raises == 2, "the retry should raise once more");
    BAHAMUT_REQUIRE(probe.restoreAttempts == 2, "the retry should restore once");
    BAHAMUT_REQUIRE(probe.effectiveReleases == releases * 2, "effective releases should match the true acquisitions");
    BAHAMUT_REQUIRE(probe.outstanding == 0, "normal teardown should leave no outstanding timer request");
    BAHAMUT_REQUIRE((probe.factoryCalls == 1 && probe.runCalls == 1 && probe.engineDestroyed == 1),
                    "the engine should be created, run and destroyed once");
    BAHAMUT_REQUIRE(!probe.overflow, "the probe should not overflow");

    const std::vector<TimerEvent> timerEvents   = probe.Events(true);
    const std::vector<TimerEvent> expectedTimer = { TimerEvent::Raise, restoreEvent, TimerEvent::Raise, restoreEvent };
    BAHAMUT_REQUIRE(timerEvents == expectedTimer, "timer calls should pair Raise with Restore twice");

    const std::vector<TimerEvent> allEvents   = probe.Events(false);
    const std::vector<TimerEvent> expectedAll = {
        TimerEvent::Raise, restoreEvent, TimerEvent::Raise, TimerEvent::EngineDestroyed, restoreEvent
    };
    BAHAMUT_REQUIRE(allEvents == expectedAll, "engine teardown should precede the final restore");

    const std::string content = ReadFile(retryLog);
    BAHAMUT_REQUIRE(CountOccurrences(content, marker) == 1, "the engine destructor marker should reach the log once");
    BAHAMUT_REQUIRE(CountOccurrences(content, "Begin timersvc-server init...") == 1,
                    "only the valid construction should write the run banner");
}

TEST_CASE("Application construction balances timer acquisition", "[common][application][application-log]")
{
    SECTION("acquisition succeeds")
    {
        RunTimerConstructionScenario(true);
    }

    SECTION("acquisition fails")
    {
        RunTimerConstructionScenario(false);
    }
}

} // namespace
