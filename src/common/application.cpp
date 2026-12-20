#include "application.h"

#include "debug.h"
#include "log/log.h"
#include "settings.h"
#include "timer_resolution.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <utility>

namespace bahamut::common
{
namespace
{

std::atomic_bool gCloseRequested{ false };

// Elapsed base for the per-service ready line; re-stamped per Application so
// the measurement starts at process init, but static init still leaves a
// sane value for engine-only unit tests that never construct an Application.
std::chrono::steady_clock::time_point gStartTime = std::chrono::steady_clock::now();

void HandleSignal(int)
{
    gCloseRequested.store(true);
}

bool RaiseNativeTimerResolution(void*) noexcept
{
    return RaiseTimerResolution();
}

void RestoreNativeTimerResolution(void*, bool raised) noexcept
{
    RestoreTimerResolution(raised);
}

constexpr char kRunBannerSeparator[] =
    "================================================================";

} // namespace

ApplicationConfig Application::WithCommonArguments(ApplicationConfig config)
{
    config.arguments.push_back(ArgumentDefinition{ "--log", "Log file path override.", ArgumentType::Single });
    return config;
}

Application::Application(ApplicationConfig config, int argc, char** argv)
: Application(
      std::move(config),
      argc,
      argv,
      TimerCallbacks{ nullptr, &RaiseNativeTimerResolution, &RestoreNativeTimerResolution })
{
}

Application::Application(ApplicationConfig config, int argc, char** argv, TimerCallbacks timer)
: config_(WithCommonArguments(std::move(config)))
, args_(config_.arguments, argc, argv)
, timer_(timer)
{
    bahamut::debug::Init(config_.serverName);

    gStartTime = std::chrono::steady_clock::now();
    gCloseRequested.store(false);
    std::signal(SIGINT, &HandleSignal);
    std::signal(SIGTERM, &HandleSignal);

    // Raise the OS timer resolution for the service's lifetime so tick
    // scheduling and network timing are not coarsely quantized on Windows.
    timerResolutionRaised_ = timer_.raise(timer_.context);

    // Settings are the configuration root; logging reads them via
    // LoadLogSettingsFromProcessSettings below. A broken settings file is
    // fatal at boot: the timer request is released, then the exception
    // propagates. A failed constructor never runs the destructor.
    try
    {
        bahamut::settings::Init(config_.settingsRoot);

        SetActiveLogSettings(LoadLogSettingsFromProcessSettings());

        const std::optional<std::string_view> logPathArg = args_.Value("--log");
        const std::string                     logPath =
            logPathArg.has_value() ? std::string(*logPathArg) : "logs/" + config_.serverName + "-server.log";

        InitializeLog(config_.serverName, logPath);
        SetPattern(ActiveLogSettings().pattern);

        // The banner is the scanners' run boundary and ignores the info gate on
        // purpose: it bypasses ShowInfoFmt (which would suppress under
        // LOG_INFO=0) and calls the formatter directly at info level.
        detail::LogFormat(LoggerId::Info, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, "{}", kRunBannerSeparator);
        detail::LogFormat(LoggerId::Info, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, "Begin {}-server init...", config_.serverName);
    }
    catch (...)
    {
        timer_.restore(timer_.context, timerResolutionRaised_);
        timerResolutionRaised_ = false;
        throw;
    }
}

Application::~Application()
{
    // Engine teardown may log, so it must complete before the loggers shut down.
    engine_.reset();
    timer_.restore(timer_.context, timerResolutionRaised_);
    ShutdownLog();
}

int Application::Run()
{
    engine_ = CreateEngine();
    if (!engine_)
    {
        return 1;
    }
    return engine_->Run();
}

bool Application::CloseRequested() noexcept
{
    return gCloseRequested.load();
}

double Application::SecondsSinceStart() noexcept
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - gStartTime).count();
}

const Arguments& Application::Args() const noexcept
{
    return args_;
}

} // namespace bahamut::common
