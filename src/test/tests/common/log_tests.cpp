#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "log/log.h"
#include "log/log_initialization.h"
#include "log/logging_settings.h"

#include <nlohmann/json.hpp>

#include <spdlog/async.h>
#include <spdlog/details/registry.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <share.h>
#endif

namespace
{
namespace fs = std::filesystem;

struct ScopedLogReset
{
    ~ScopedLogReset()
    {
        bahamut::common::ShutdownLog();
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    }
};

// Holds the logging thread inside a write until released.
class BlockingSink final : public spdlog::sinks::base_sink<std::mutex>
{
public:
    std::promise<void> entered;
    std::promise<void> release;

protected:
    void sink_it_(const spdlog::details::log_msg&) override
    {
        entered.set_value();
        release.get_future().wait();
    }

    void flush_() override
    {
    }
};

[[nodiscard]] std::string ReadFile(const fs::path& path)
{
    std::ifstream      file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

[[nodiscard]] std::vector<std::string> SplitLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream       stream(text);
    std::string              line;
    while (std::getline(stream, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (!line.empty())
        {
            lines.push_back(line);
        }
    }
    return lines;
}

[[nodiscard]] std::string FindLineContaining(const std::string& content, std::string_view marker)
{
    for (const std::string& line : SplitLines(content))
    {
        if (line.find(marker) != std::string::npos)
        {
            return line;
        }
    }
    return {};
}

[[nodiscard]] bool HasSourceLocTail(const std::string& line)
{
    static const std::regex kTailPattern(R"(\(.*:[0-9]+\)\s*$)");
    return std::regex_search(line, kTailPattern);
}

[[nodiscard]] bahamut::common::LogSettings AllGatesOffSettings()
{
    bahamut::common::LogSettings settings;
    settings.jsonEnabled   = false;
    settings.logDebug      = false;
    settings.logInfo       = false;
    settings.logWarning    = false;
    settings.debugPackets  = false;
    settings.debugLua      = false;
    settings.debugEvents   = false;
    settings.debugIpc      = false;
    settings.debugSessions = false;
    settings.debugSockets  = false;
    settings.debugSql      = false;
    return settings;
}

void EmitShowDebug(const char* marker)
{
    ShowDebugFmt("{}", marker);
}

void EmitShowInfo(const char* marker)
{
    ShowInfoFmt("{}", marker);
}

void EmitShowWarning(const char* marker)
{
    ShowWarningFmt("{}", marker);
}

void EmitDebugPackets(const char* marker)
{
    DebugPacketsFmt("{}", marker);
}

void EmitDebugLua(const char* marker)
{
    DebugLuaFmt("{}", marker);
}

void EmitDebugEvents(const char* marker)
{
    DebugEventsFmt("{}", marker);
}

void EmitDebugIpc(const char* marker)
{
    DebugIpcFmt("{}", marker);
}

void EmitDebugSessions(const char* marker)
{
    DebugSessionsFmt("{}", marker);
}

void EmitDebugSockets(const char* marker)
{
    DebugSocketsFmt("{}", marker);
}

void EmitDebugSql(const char* marker)
{
    DebugSqlFmt("{}", marker);
}

struct GateCase
{
    const char* label;
    void (*emit)(const char*);
    bool bahamut::common::LogSettings::* member;
};

const GateCase kGateCases[] = {
    { "logDebug", &EmitShowDebug, &bahamut::common::LogSettings::logDebug },
    { "logInfo", &EmitShowInfo, &bahamut::common::LogSettings::logInfo },
    { "logWarning", &EmitShowWarning, &bahamut::common::LogSettings::logWarning },
    { "debugPackets", &EmitDebugPackets, &bahamut::common::LogSettings::debugPackets },
    { "debugLua", &EmitDebugLua, &bahamut::common::LogSettings::debugLua },
    { "debugEvents", &EmitDebugEvents, &bahamut::common::LogSettings::debugEvents },
    { "debugIpc", &EmitDebugIpc, &bahamut::common::LogSettings::debugIpc },
    { "debugSessions", &EmitDebugSessions, &bahamut::common::LogSettings::debugSessions },
    { "debugSockets", &EmitDebugSockets, &bahamut::common::LogSettings::debugSockets },
    { "debugSql", &EmitDebugSql, &bahamut::common::LogSettings::debugSql },
};

TEST_CASE("Log pattern renders each level", "[common][log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_log_tests", "TestPatternRendersEachLevel");
    const ScopedLogReset                                logReset;

    const fs::path path = tempDirectory.Path() / "pattern.log";

    bahamut::common::LogSettings settings;
    settings.logDebug    = true;
    settings.logInfo     = true;
    settings.logWarning  = true;
    settings.jsonEnabled = false;
    bahamut::common::SetActiveLogSettings(settings);

    bahamut::common::InitializeLog("testsvc", path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);

    ShowDebugFmt("marker-debug");
    ShowInfoFmt("marker-info");
    ShowWarningFmt("marker-warning");
    ShowErrorFmt("marker-error");
    ShowCriticalFmt("marker-critical");

    bahamut::common::ShutdownLog();

    const std::string content = ReadFile(path);

    struct Expectation
    {
        std::string_view marker;
        std::string_view levelTag;
    };

    const Expectation expectations[] = {
        { "marker-debug", "[testsvc][debug]" },
        { "marker-info", "[testsvc][info]" },
        { "marker-warning", "[testsvc][warning]" },
        { "marker-error", "[testsvc][error]" },
        { "marker-critical", "[testsvc][critical]" },
    };
    for (const Expectation& expectation : expectations)
    {
        const std::string line = FindLineContaining(content, expectation.marker);
        BAHAMUT_REQUIRE(!line.empty(), std::string(expectation.marker) + " should appear in the log file");
        BAHAMUT_REQUIRE(line.find(expectation.levelTag) != std::string::npos, std::string(expectation.marker) + " should carry " + std::string(expectation.levelTag));
        BAHAMUT_REQUIRE(HasSourceLocTail(line), std::string(expectation.marker) + " should carry a (function:line) tail");
    }

    for (const std::string& line : SplitLines(content))
    {
        BAHAMUT_REQUIRE(line.find('%') == std::string::npos, "rendered line should not contain a literal '%': " + line);
    }
}

TEST_CASE("Log gates suppress or pass each level", "[common][log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_log_tests", "TestGatesSuppressAndPass");
    const ScopedLogReset                                logReset;

    const fs::path path = tempDirectory.Path() / "gates.log";

    const bahamut::common::LogSettings baseline = AllGatesOffSettings();

    bahamut::common::SetActiveLogSettings(baseline);
    bahamut::common::InitializeLog("testsvc", path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);

    for (const GateCase& gateCase : kGateCases)
    {
        gateCase.emit(("alloff-" + std::string(gateCase.label)).c_str());
    }
    ShowErrorFmt("alloff-error");
    ShowCriticalFmt("alloff-critical");

    for (const GateCase& active : kGateCases)
    {
        bahamut::common::LogSettings settings = baseline;
        settings.*(active.member)             = true;
        bahamut::common::SetActiveLogSettings(settings);

        for (const GateCase& gateCase : kGateCases)
        {
            gateCase.emit(("only-" + std::string(active.label) + "-" + gateCase.label).c_str());
        }
    }

    bahamut::common::ShutdownLog();
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});

    const std::string content = ReadFile(path);

    for (const GateCase& gateCase : kGateCases)
    {
        BAHAMUT_REQUIRE(content.find("alloff-" + std::string(gateCase.label)) == std::string::npos, std::string(gateCase.label) + " off should suppress its own macro");
    }
    BAHAMUT_REQUIRE(content.find("alloff-error") != std::string::npos, "ShowErrorFmt is unconditional");
    BAHAMUT_REQUIRE(content.find("alloff-critical") != std::string::npos, "ShowCriticalFmt is unconditional");

    for (const GateCase& active : kGateCases)
    {
        for (const GateCase& gateCase : kGateCases)
        {
            const std::string marker       = "only-" + std::string(active.label) + "-" + gateCase.label;
            const bool        shouldAppear = (&gateCase == &active);
            const bool        appears      = content.find(marker) != std::string::npos;
            BAHAMUT_REQUIRE(appears == shouldAppear, marker + (shouldAppear ? " should appear when its own gate is on" : " should stay suppressed by another gate"));
        }
    }
}

TEST_CASE("Log format failure does not throw", "[common][log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_log_tests", "TestFormatFailureDoesNotThrow");
    const ScopedLogReset                                logReset;

    const fs::path path = tempDirectory.Path() / "format_failure.log";

    bahamut::common::LogSettings settings; // defaults: LOG_* gates on
    bahamut::common::SetActiveLogSettings(settings);
    bahamut::common::InitializeLog("testsvc", path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);

    bool threw = false;
    try
    {
        ShowInfoFmt(fmt::runtime("{:d}"), std::string("not-a-number"));
    }
    catch (...)
    {
        threw = true;
    }

    ShowInfoFmt("post-failure-marker");

    bahamut::common::ShutdownLog();

    const std::string content = ReadFile(path);

    BAHAMUT_REQUIRE(!threw, "a bad format conversion must not throw out of the macro");
    BAHAMUT_REQUIRE(content.find("logging format failure") != std::string::npos, "a swallowed format exception should still emit an error line");
    BAHAMUT_REQUIRE(content.find("post-failure-marker") != std::string::npos, "the logger must still be usable after a swallowed format failure");
}

TEST_CASE("Log JSON line has the expected shape", "[common][log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_log_tests", "TestJsonLineShape");
    const ScopedLogReset                                logReset;

    const fs::path path = tempDirectory.Path() / "json.log";

    bahamut::common::LogSettings settings;
    settings.jsonEnabled = true;
    settings.logDebug    = true;
    settings.logInfo     = true;
    settings.logWarning  = true;
    bahamut::common::SetActiveLogSettings(settings);

    bahamut::common::InitializeLog("testsvc", path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);

    ShowInfoFmt("json marker {}", 7);

    bahamut::common::ShutdownLog();

    const std::vector<std::string> lines = SplitLines(ReadFile(path));

    BAHAMUT_REQUIRE(!lines.empty(), "the json log file should have at least one line");

    nlohmann::json parsed;
    bool           parsedOk = true;
    try
    {
        parsed = nlohmann::json::parse(lines.front());
    }
    catch (const std::exception&)
    {
        parsedOk = false;
    }
    BAHAMUT_REQUIRE(parsedOk, "the json line should parse as valid JSON");

    const std::string ts = parsed.value("ts", std::string());
    BAHAMUT_REQUIRE((!ts.empty() && ts.back() == 'Z'), "ts should be an ISO 8601 UTC timestamp ending in Z");
    BAHAMUT_REQUIRE(parsed.value("service", std::string()) == "testsvc", "service should be the initialized service name");
    BAHAMUT_REQUIRE(parsed.value("lvl", std::string()) == "info", "lvl should be info for ShowInfoFmt");
    BAHAMUT_REQUIRE((parsed.contains("source") && parsed["source"].contains("file") && parsed["source"].contains("line") && parsed["source"].contains("function")), "source should carry file/line/function");
    BAHAMUT_REQUIRE(parsed.value("msg", std::string()) == "json marker 7", "msg should be the formatted message");
}

TEST_CASE("Log file sink appends across init", "[common][log]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_log_tests", "TestFileSinkAppendsAcrossInit");
    const ScopedLogReset                                logReset;

    const fs::path  path = tempDirectory.Path() / "append.log";
    std::error_code errorCode;
    fs::remove(path, errorCode);

    bahamut::common::LogSettings settings;
    bahamut::common::SetActiveLogSettings(settings);

    bahamut::common::InitializeLog("testsvc", path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);
    ShowInfoFmt("append-marker-a");
    bahamut::common::ShutdownLog();

    const std::uintmax_t sizeAfterFirst = fs::file_size(path, errorCode);

    bahamut::common::InitializeLog("testsvc", path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);
    ShowInfoFmt("append-marker-b");
    bahamut::common::ShutdownLog();

    const std::uintmax_t sizeAfterSecond = fs::file_size(path, errorCode);

    const std::string content = ReadFile(path);

    BAHAMUT_REQUIRE(content.find("append-marker-a") != std::string::npos, "the first init's line should survive a re-init");
    BAHAMUT_REQUIRE(content.find("append-marker-b") != std::string::npos, "the second init's line should be appended");
    BAHAMUT_REQUIRE(sizeAfterSecond > sizeAfterFirst, "the file should grow across a re-init, not truncate");
}

namespace init = bahamut::detail;

constexpr std::uint8_t kAllRolesMask      = static_cast<std::uint8_t>((1U << init::kLoggerIdCount) - 1U);
constexpr int          kInjectedCode      = 4207;
constexpr const char*  kInjectedText      = "log-init-injected";
constexpr const char*  kSentinelName      = "log-init-sentinel";
constexpr std::size_t  kRoleCountForTests = init::kLoggerIdCount;

struct InjectedFailure
{
    const int*  token;
    int         code;
    const char* payload;
};

enum class Fault
{
    None,
    PoolAcquired,
    SinksReady,
    RoleWarn,
    InfoRegistered,
    FlusherStarted
};

// Records weak views of every acquisition and throws at the selected point.
struct InitProbe
{
    Fault              fault = Fault::None;
    std::exception_ptr failure;

    std::array<init::InitStage, 8> events{};
    std::size_t                    eventCount                    = 0;
    bool                           snapshotZeroDuringPreparation = true;

    std::weak_ptr<spdlog::details::thread_pool>                   pool;
    std::weak_ptr<spdlog::sinks::sink>                            consoleSink;
    std::weak_ptr<spdlog::sinks::sink>                            fileSink;
    std::array<std::weak_ptr<spdlog::logger>, kRoleCountForTests> roles;

    bool earlierRolesLiveAtFault = false;
    bool infoAbsentAtFault       = false;
    bool registeredAtFault       = false;
    bool flusherPresentAtFault   = false;
};

[[nodiscard]] bool FaultMatchesStage(Fault fault, init::InitStage stage)
{
    switch (stage)
    {
        case init::InitStage::PoolAcquired:
            return fault == Fault::PoolAcquired;
        case init::InitStage::SinksReady:
            return fault == Fault::SinksReady;
        case init::InitStage::InfoRegistered:
            return fault == Fault::InfoRegistered;
        case init::InitStage::FlusherStarted:
            return fault == Fault::FlusherStarted;
    }
    return false;
}

std::shared_ptr<spdlog::logger> ProbeMakeRole(
    void*                                                context,
    bahamut::common::LoggerId                            role,
    const std::string&                                   service,
    const spdlog::sink_ptr&                              consoleSink,
    const spdlog::sink_ptr&                              fileSink,
    const std::shared_ptr<spdlog::details::thread_pool>& pool)
{
    InitProbe& probe = *static_cast<InitProbe*>(context);

    if (probe.fault == Fault::RoleWarn && role == bahamut::common::LoggerId::Warn)
    {
        probe.earlierRolesLiveAtFault = !probe.roles[0].expired() && !probe.roles[1].expired();
        probe.infoAbsentAtFault       = probe.roles[static_cast<std::size_t>(bahamut::common::LoggerId::Info)].expired();
        std::rethrow_exception(probe.failure);
    }

    std::shared_ptr<spdlog::logger> logger      = init::DefaultMakeRole(nullptr, role, service, consoleSink, fileSink, pool);
    probe.roles[static_cast<std::size_t>(role)] = logger;
    return logger;
}

void ProbeCheckpoint(void* context, const init::InitObservation& observation)
{
    InitProbe& probe = *static_cast<InitProbe*>(context);

    probe.events[probe.eventCount++] = observation.stage;
    probe.pool                       = observation.pool;
    probe.consoleSink                = observation.consoleSink;
    probe.fileSink                   = observation.fileSink;
    for (std::size_t index = 0; index < kRoleCountForTests; ++index)
    {
        if (!observation.roles[index].expired())
        {
            probe.roles[index] = observation.roles[index];
        }
    }
    if (init::SnapshotInitState().publishedRoleMask != 0)
    {
        probe.snapshotZeroDuringPreparation = false;
    }

    if (observation.stage == init::InitStage::InfoRegistered)
    {
        probe.registeredAtFault = observation.infoRegistered && spdlog::get(*observation.service) != nullptr;
    }
    if (observation.stage == init::InitStage::FlusherStarted)
    {
        probe.flusherPresentAtFault = observation.flusherStarted && spdlog::details::registry::instance().get_flusher() != nullptr;
    }

    if (FaultMatchesStage(probe.fault, observation.stage))
    {
        std::rethrow_exception(probe.failure);
    }
}

[[nodiscard]] init::InitCallbacks CallbacksFor(InitProbe& probe)
{
    init::InitCallbacks callbacks;
    callbacks.context    = &probe;
    callbacks.makeRole   = &ProbeMakeRole;
    callbacks.checkpoint = &ProbeCheckpoint;
    return callbacks;
}

[[nodiscard]] std::size_t CountOccurrences(const std::string& text, const std::string& needle)
{
    std::size_t count = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size()))
    {
        ++count;
    }
    return count;
}

[[nodiscard]] std::shared_ptr<spdlog::logger> RegisterSentinel(const std::string& name)
{
    auto sentinel = std::make_shared<spdlog::logger>(name, std::make_shared<spdlog::sinks::null_sink_mt>());
    spdlog::register_logger(sentinel);
    return sentinel;
}

// Owns a unique directory and the active settings for one case. Teardown
// shuts logging down before the directory is removed.
class LogInitFixture
{
public:
    explicit LogInitFixture(std::string_view caseName)
    : directory_("bahamut_log_tests", caseName)
    , savedSettings_(bahamut::common::ActiveLogSettings())
    {
        // JSON on makes every retry prove that init resets it before SetPattern.
        bahamut::common::LogSettings settings;
        settings.jsonEnabled = true;
        bahamut::common::SetActiveLogSettings(settings);
    }

    ~LogInitFixture()
    {
        try
        {
            bahamut::common::ShutdownLog();
        }
        catch (...)
        {
        }
        bahamut::common::SetActiveLogSettings(savedSettings_);
    }

    LogInitFixture(const LogInitFixture&)            = delete;
    LogInitFixture& operator=(const LogInitFixture&) = delete;

    [[nodiscard]] const fs::path& Directory() const noexcept
    {
        return directory_.Path();
    }

private:
    bahamut::tests::harness::ProcessTempDirectory directory_;
    bahamut::common::LogSettings                  savedSettings_;
};

template <typename Call>
void RequireInjectedFailure(Call&& call, const int* token)
{
    bool caught = false;
    try
    {
        call();
    }
    catch (const InjectedFailure& failure)
    {
        caught = true;
        BAHAMUT_REQUIRE(failure.token == token, "the injected token should survive the rethrow");
        BAHAMUT_REQUIRE(failure.code == kInjectedCode, "the injected code should survive the rethrow");
        BAHAMUT_REQUIRE(std::string_view(failure.payload) == kInjectedText, "the injected payload should survive the rethrow");
    }
    BAHAMUT_REQUIRE(caught, "InitializeLog should rethrow the injected failure unchanged");
}

// Empty failed-init baseline. An empty service skips the registry-name check
// for a case where a foreign logger legitimately owns that name.
void RequireFailedBaseline(const InitProbe& probe, const std::string& service)
{
    const init::InitState state = init::SnapshotInitState();
    BAHAMUT_REQUIRE(state.publishedRoleMask == 0, "no role should be published after a failed init");
    BAHAMUT_REQUIRE(state.serviceEmpty, "the service name should be empty after a failed init");
    BAHAMUT_REQUIRE(!state.jsonMode, "JSON mode should be reset after a failed init");

    if (!service.empty())
    {
        BAHAMUT_REQUIRE(spdlog::get(service) == nullptr, "the candidate Info registration should be gone");
    }
    BAHAMUT_REQUIRE(spdlog::thread_pool() == nullptr, "the global pool should be released");
    BAHAMUT_REQUIRE(spdlog::details::registry::instance().get_flusher() == nullptr, "the periodic flusher should be stopped");

    BAHAMUT_REQUIRE(probe.pool.expired(), "the candidate pool should be released");
    BAHAMUT_REQUIRE(probe.consoleSink.expired(), "the candidate console sink should be released");
    BAHAMUT_REQUIRE(probe.fileSink.expired(), "the candidate file sink should be released");
    for (const std::weak_ptr<spdlog::logger>& role : probe.roles)
    {
        BAHAMUT_REQUIRE(role.expired(), "every candidate role should be released");
    }
}

void RequireSentinelSurvives(const std::string& name, const std::shared_ptr<spdlog::logger>& sentinel)
{
    const std::shared_ptr<spdlog::logger> found = spdlog::get(name);
    BAHAMUT_REQUIRE(found == sentinel, "an unrelated registry entry should keep its identity");
}

void RequireFileReleased(const fs::path& path)
{
#ifdef _WIN32
    // A retained handle would block this exclusive open.
    std::FILE* handle = _wfsopen(path.c_str(), L"ab", _SH_DENYRW);
    BAHAMUT_REQUIRE(handle != nullptr, "the log file handle should be released");
    if (handle != nullptr)
    {
        std::fclose(handle);
    }
#else
    static_cast<void>(path);
#endif
}

void EmitAllRoles(const std::string& tag)
{
    ShowCriticalFmt("{}", (tag + "-critical").c_str());
    ShowErrorFmt("{}", (tag + "-error").c_str());
    ShowWarningFmt("{}", (tag + "-warning").c_str());
    ShowInfoFmt("{}", (tag + "-info").c_str());
    ShowDebugFmt("{}", (tag + "-debug").c_str());
}

// One normal init/emit/shutdown cycle through the public entry with native
// defaults.
void RunValidCycle(const std::string& service, const fs::path& path, const std::string& tag)
{
    bahamut::common::InitializeLog(service, path.string());

    const init::InitState published = init::SnapshotInitState();
    BAHAMUT_REQUIRE(published.publishedRoleMask == kAllRolesMask, "all five roles should publish together");
    BAHAMUT_REQUIRE(!published.serviceEmpty, "the service name should be published");
    BAHAMUT_REQUIRE(!published.jsonMode, "JSON mode should be false before SetPattern");
    BAHAMUT_REQUIRE(spdlog::get(service) != nullptr, "the Info logger should be registered");
    BAHAMUT_REQUIRE(spdlog::thread_pool() != nullptr, "the pool should be live");
    BAHAMUT_REQUIRE(spdlog::details::registry::instance().get_flusher() != nullptr, "the flusher should be live");

    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);
    EmitAllRoles(tag);

    bahamut::common::ShutdownLog();

    const init::InitState closed = init::SnapshotInitState();
    BAHAMUT_REQUIRE(closed.publishedRoleMask == 0, "shutdown should release every role");
    BAHAMUT_REQUIRE(closed.serviceEmpty, "shutdown should clear the service name");
    BAHAMUT_REQUIRE(spdlog::thread_pool() == nullptr, "shutdown should release the pool");
    BAHAMUT_REQUIRE(spdlog::details::registry::instance().get_flusher() == nullptr, "shutdown should stop the flusher");
}

void RequireCycleMarkers(const std::string& content, const std::string& tag)
{
    for (const char* suffix : { "-critical", "-error", "-warning", "-info", "-debug" })
    {
        BAHAMUT_REQUIRE(CountOccurrences(content, tag + suffix) == 1, tag + suffix + " should appear exactly once");
    }
}

// Retries twice on the same file and requires append preservation.
void RequireRetryCycles(const std::string& service, const fs::path& path)
{
    RunValidCycle(service, path, "retry1");
    std::error_code      errorCode;
    const std::uintmax_t sizeAfterFirst = fs::file_size(path, errorCode);

    RunValidCycle(service, path, "retry2");
    const std::uintmax_t sizeAfterSecond = fs::file_size(path, errorCode);

    const std::string content = ReadFile(path);
    RequireCycleMarkers(content, "retry1");
    RequireCycleMarkers(content, "retry2");
    BAHAMUT_REQUIRE(sizeAfterSecond > sizeAfterFirst, "the second cycle should append");
}

void RunFaultThenRetry(Fault fault, std::string_view caseName)
{
    const LogInitFixture fixture(caseName);
    const std::string    service = "log-init-fault";
    const fs::path       path    = fixture.Directory() / "fault.log";
    const int            token   = 17;

    InitProbe probe;
    probe.fault   = fault;
    probe.failure = std::make_exception_ptr(InjectedFailure{ &token, kInjectedCode, kInjectedText });

    const std::shared_ptr<spdlog::logger> sentinel = RegisterSentinel(kSentinelName);

    RequireInjectedFailure([&]
                           {
                               init::InitializeLog(service, path.string(), CallbacksFor(probe));
                           },
                           &token);

    RequireFailedBaseline(probe, service);
    RequireSentinelSurvives(kSentinelName, sentinel);
    BAHAMUT_REQUIRE(bahamut::common::ActiveLogSettings().jsonEnabled, "initialization should keep the active settings");
    BAHAMUT_REQUIRE(probe.snapshotZeroDuringPreparation, "no role should publish during preparation");
    BAHAMUT_REQUIRE((probe.eventCount > 0 || fault == Fault::None), "the probe should have seen the checkpoints");

    switch (fault)
    {
        case Fault::RoleWarn:
            BAHAMUT_REQUIRE(probe.earlierRolesLiveAtFault, "Critical and Error should be live when Warn fails");
            BAHAMUT_REQUIRE(probe.infoAbsentAtFault, "Info should not exist when Warn fails");
            break;
        case Fault::InfoRegistered:
            BAHAMUT_REQUIRE(probe.registeredAtFault, "the candidate should own its registry name");
            break;
        case Fault::FlusherStarted:
            BAHAMUT_REQUIRE(probe.registeredAtFault, "the candidate should own its registry name");
            BAHAMUT_REQUIRE(probe.flusherPresentAtFault, "the flusher slot should be populated");
            break;
        case Fault::None:
        case Fault::PoolAcquired:
        case Fault::SinksReady:
            break;
    }
    if (fault != Fault::PoolAcquired)
    {
        RequireFileReleased(path);
    }

    RequireRetryCycles(service, path);
}

TEST_CASE("InitializeLog acquisition failure retries", "[common][logging][log]")
{
    SECTION("pool acquired")
    {
        RunFaultThenRetry(Fault::PoolAcquired, "AcquisitionPool");
    }

    SECTION("sinks ready")
    {
        RunFaultThenRetry(Fault::SinksReady, "AcquisitionSinks");
    }
}

TEST_CASE("InitializeLog sink failure retries", "[common][logging][log]")
{
    const LogInitFixture fixture("SinkFailure");
    const std::string    service = "log-init-sink";
    const fs::path       parent  = fixture.Directory() / "parent";
    const fs::path       path    = parent / "child.log";

    {
        std::ofstream blocker(parent, std::ios::binary);
        blocker << "regular file";
    }

    bool        thrown = false;
    std::string message;
    try
    {
        bahamut::common::InitializeLog(service, path.string());
    }
    catch (const spdlog::spdlog_ex& ex)
    {
        thrown  = true;
        message = ex.what();
    }

    BAHAMUT_REQUIRE(thrown, "a file sink that cannot open should throw spdlog_ex");
    BAHAMUT_REQUIRE(message.rfind("Failed opening file ", 0) == 0, "the failure should carry the opening prefix");
    BAHAMUT_REQUIRE(message.find(path.string()) != std::string::npos, "the failure should name the path");

    const InitProbe none{};
    RequireFailedBaseline(none, service);

    RequireRetryCycles(service, fixture.Directory() / "retry.log");
}

TEST_CASE("InitializeLog role failure retries", "[common][logging][log]")
{
    RunFaultThenRetry(Fault::RoleWarn, "RoleFailure");
}

TEST_CASE("InitializeLog registered failure retries", "[common][logging][log]")
{
    SECTION("Info registered")
    {
        RunFaultThenRetry(Fault::InfoRegistered, "RegisteredInfo");
    }

    SECTION("flusher started")
    {
        RunFaultThenRetry(Fault::FlusherStarted, "RegisteredFlusher");
    }
}

TEST_CASE("InitializeLog name collision preserves foreign logger", "[common][logging][log]")
{
    const LogInitFixture fixture("NameCollision");
    const std::string    service = "log-init-collision";
    const fs::path       path    = fixture.Directory() / "collision.log";

    const std::shared_ptr<spdlog::logger> foreign   = RegisterSentinel(service);
    const std::shared_ptr<spdlog::logger> unrelated = RegisterSentinel(kSentinelName);

    InitProbe probe;

    bool        thrown = false;
    std::string message;
    try
    {
        init::InitializeLog(service, path.string(), CallbacksFor(probe));
    }
    catch (const spdlog::spdlog_ex& ex)
    {
        thrown  = true;
        message = ex.what();
    }

    BAHAMUT_REQUIRE(thrown, "a duplicate registry name should throw");
    BAHAMUT_REQUIRE(message.find(service) != std::string::npos, "the failure should name the duplicate logger");
    BAHAMUT_REQUIRE(probe.eventCount == 2, "registration failed before the Info checkpoint");

    RequireFailedBaseline(probe, std::string());
    RequireSentinelSurvives(service, foreign);
    RequireSentinelSurvives(kSentinelName, unrelated);
    RequireFileReleased(path);

    spdlog::drop(service);

    RequireRetryCycles(service, path);
}

TEST_CASE("InitializeLog reinit failure closes old run", "[common][logging][log]")
{
    const LogInitFixture fixture("ReinitFailure");
    const std::string    oldService = "log-init-old";
    const std::string    newService = "log-init-new";
    const fs::path       path       = fixture.Directory() / "reinit.log";
    const int            token      = 29;

    std::weak_ptr<spdlog::logger>               oldInfo;
    std::weak_ptr<spdlog::details::thread_pool> oldPool;
    std::weak_ptr<spdlog::sinks::sink>          oldConsole;
    std::weak_ptr<spdlog::sinks::sink>          oldFile;

    bahamut::common::InitializeLog(oldService, path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);
    {
        const std::shared_ptr<spdlog::logger> info = spdlog::get(oldService);
        oldInfo                                    = info;
        oldPool                                    = spdlog::thread_pool();
        oldConsole                                 = info->sinks()[0];
        oldFile                                    = info->sinks()[1];
    }
    ShowInfoFmt("{}", "reinit-old-marker");

    const std::shared_ptr<spdlog::logger> sentinel = RegisterSentinel(kSentinelName);

    InitProbe probe;
    probe.fault   = Fault::RoleWarn;
    probe.failure = std::make_exception_ptr(InjectedFailure{ &token, kInjectedCode, kInjectedText });

    RequireInjectedFailure([&]
                           {
                               init::InitializeLog(newService, path.string(), CallbacksFor(probe));
                           },
                           &token);

    RequireFailedBaseline(probe, newService);
    BAHAMUT_REQUIRE(spdlog::get(oldService) == nullptr, "the old Info registration should be closed");
    BAHAMUT_REQUIRE(oldInfo.expired(), "the old Info logger should be released");
    BAHAMUT_REQUIRE(oldPool.expired(), "the old pool should be released");
    BAHAMUT_REQUIRE(oldConsole.expired(), "the old console sink should be released");
    BAHAMUT_REQUIRE(oldFile.expired(), "the old file sink should be released");
    RequireSentinelSurvives(kSentinelName, sentinel);
    RequireFileReleased(path);
    BAHAMUT_REQUIRE(CountOccurrences(ReadFile(path), "reinit-old-marker") == 1, "the queued old-run marker should be flushed once");

    RequireRetryCycles(newService, path);
}

TEST_CASE("InitializeLog reinit keeps a foreign logger under the old name", "[common][logging][log]")
{
    const LogInitFixture fixture("ForeignOldName");
    const std::string    oldService = "log-init-foreign-old";
    const std::string    newService = "log-init-foreign-new";
    const fs::path       path       = fixture.Directory() / "foreign.log";

    bahamut::common::InitializeLog(oldService, path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);

    // Someone else takes the old service name after our Info logger left it.
    spdlog::drop(oldService);
    const std::shared_ptr<spdlog::logger> foreign = RegisterSentinel(oldService);

    bahamut::common::InitializeLog(newService, path.string());

    RequireSentinelSurvives(oldService, foreign);
    BAHAMUT_REQUIRE(spdlog::get(newService) != nullptr, "the replacement should register its Info logger");

    spdlog::drop(oldService);
    bahamut::common::ShutdownLog();
}

TEST_CASE("InitializeLog active reinit appends", "[common][logging][log]")
{
    const LogInitFixture fixture("ActiveReinit");
    const std::string    service = "log-init-reinit";
    const fs::path       path    = fixture.Directory() / "active.log";

    std::weak_ptr<spdlog::logger>               oldInfo;
    std::weak_ptr<spdlog::details::thread_pool> oldPool;
    std::weak_ptr<spdlog::sinks::sink>          oldConsole;
    std::weak_ptr<spdlog::sinks::sink>          oldFile;

    bahamut::common::InitializeLog(service, path.string());
    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);
    {
        const std::shared_ptr<spdlog::logger> info = spdlog::get(service);
        oldInfo                                    = info;
        oldPool                                    = spdlog::thread_pool();
        oldConsole                                 = info->sinks()[0];
        oldFile                                    = info->sinks()[1];
    }
    ShowInfoFmt("{}", "reinit-old-marker");

    const std::shared_ptr<spdlog::logger> sentinel = RegisterSentinel(kSentinelName);

    bahamut::common::InitializeLog(service, path.string());

    BAHAMUT_REQUIRE(oldInfo.expired(), "the old Info logger should be released");
    BAHAMUT_REQUIRE(oldPool.expired(), "the old pool should be released");
    BAHAMUT_REQUIRE(oldConsole.expired(), "the old console sink should be released");
    BAHAMUT_REQUIRE(oldFile.expired(), "the old file sink should be released");
    RequireSentinelSurvives(kSentinelName, sentinel);

    const init::InitState published = init::SnapshotInitState();
    BAHAMUT_REQUIRE(published.publishedRoleMask == kAllRolesMask, "the replacement should publish all roles");
    BAHAMUT_REQUIRE(!published.serviceEmpty, "the replacement should publish its service name");
    BAHAMUT_REQUIRE(!published.jsonMode, "the replacement should reset JSON mode");

    BAHAMUT_REQUIRE(CountOccurrences(ReadFile(path), "reinit-old-marker") == 1, "the old marker should be flushed once before the new run emits");

    bahamut::common::SetPattern(bahamut::common::kDefaultLogPattern);
    ShowInfoFmt("{}", "reinit-new-marker");

    bahamut::common::ShutdownLog();

    const init::InitState closed = init::SnapshotInitState();
    BAHAMUT_REQUIRE(closed.publishedRoleMask == 0, "normal shutdown should release every role");
    BAHAMUT_REQUIRE(closed.serviceEmpty, "normal shutdown should clear the service name");
    BAHAMUT_REQUIRE(closed.jsonMode, "normal shutdown should keep the JSON flag");
    BAHAMUT_REQUIRE(spdlog::get(kSentinelName) == nullptr, "normal shutdown should drop unrelated entries");

    const std::string content = ReadFile(path);
    BAHAMUT_REQUIRE(CountOccurrences(content, "reinit-old-marker") == 1, "the old marker should appear once");
    BAHAMUT_REQUIRE(CountOccurrences(content, "reinit-new-marker") == 1, "the new marker should appear once");

    bahamut::common::InitializeLog(service, path.string());
    BAHAMUT_REQUIRE(!init::SnapshotInitState().jsonMode, "the next init should reset JSON before SetPattern");
    bahamut::common::ShutdownLog();
}

TEST_CASE("DetachExtraSink waits for a write in progress", "[common][logging][log]")
{
    const LogInitFixture fixture("DetachDuringWrite");
    bahamut::common::InitializeLog("log-detach", (fixture.Directory() / "detach.log").string());

    const auto sink    = std::make_shared<BlockingSink>();
    auto       entered = sink->entered.get_future();
    bahamut::common::AttachExtraSink(sink);
    ShowInfoFmt("{}", "held");
    entered.wait();

    std::atomic<bool> detached{ false };
    std::thread       detacher(
        [&]
        {
            bahamut::common::DetachExtraSink(sink);
            detached = true;
        });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const bool detachedDuringWrite = detached;

    sink->release.set_value();
    detacher.join();
    bahamut::common::ShutdownLog();
    BAHAMUT_REQUIRE(!detachedDuringWrite, "a sink was released while the logging thread was writing to it");
}

} // namespace
