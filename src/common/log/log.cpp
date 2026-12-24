#include "log/log.h"

#include "log/log_initialization.h"

#include <spdlog/async.h>
#include <spdlog/details/registry.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <exception>
#include <filesystem>
#include <utility>

namespace bahamut::common
{
namespace
{

inline constexpr std::size_t kRoleCount = 5;
static_assert(kRoleCount == detail::kLoggerIdCount, "kRoleCount must match detail::kLoggerIdCount");

[[nodiscard]] std::size_t RoleIndex(LoggerId role)
{
    return static_cast<std::size_t>(role);
}

[[nodiscard]] std::array<std::shared_ptr<spdlog::logger>, kRoleCount>& Loggers()
{
    static std::array<std::shared_ptr<spdlog::logger>, kRoleCount> loggers;
    return loggers;
}

// The pool thread walks a logger's own sink list unlocked, so extra sinks join
// through this locked one, which every role holds from the start.
[[nodiscard]] std::shared_ptr<spdlog::sinks::dist_sink_mt>& ExtraSinks()
{
    static std::shared_ptr<spdlog::sinks::dist_sink_mt> extraSinks;
    return extraSinks;
}

[[nodiscard]] std::string& ServiceNameSlot()
{
    static std::string serviceName;
    return serviceName;
}

[[nodiscard]] bool& JsonModeSlot()
{
    static bool jsonMode = false;
    return jsonMode;
}

[[nodiscard]] spdlog::level::level_enum ToSpdlogLevel(LoggerId role)
{
    switch (role)
    {
        case LoggerId::Critical:
            return spdlog::level::critical;
        case LoggerId::Error:
            return spdlog::level::err;
        case LoggerId::Warn:
            return spdlog::level::warn;
        case LoggerId::Info:
            return spdlog::level::info;
        case LoggerId::Debug:
            return spdlog::level::debug;
    }
    return spdlog::level::info;
}

[[nodiscard]] std::string_view RoleName(LoggerId role)
{
    switch (role)
    {
        case LoggerId::Critical:
            return "critical";
        case LoggerId::Error:
            return "error";
        case LoggerId::Warn:
            return "warning";
        case LoggerId::Info:
            return "info";
        case LoggerId::Debug:
            return "debug";
    }
    return "info";
}

[[nodiscard]] std::string BaseName(const char* filename)
{
    if (filename == nullptr)
    {
        return {};
    }
    return std::filesystem::path(filename).filename().string();
}

[[nodiscard]] std::string FormatTimestampUtc(std::chrono::system_clock::time_point timePoint)
{
    const auto        secondsPoint = std::chrono::time_point_cast<std::chrono::seconds>(timePoint);
    const std::time_t time         = std::chrono::system_clock::to_time_t(secondsPoint);
    const auto        milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(timePoint - secondsPoint).count();

    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &time);
#else
    gmtime_r(&time, &tm);
#endif

    char      buffer[40];
    const int written = std::snprintf(
        buffer,
        sizeof(buffer),
        "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec,
        static_cast<int>(milliseconds));
    if (written <= 0)
    {
        return {};
    }
    return std::string(buffer, static_cast<std::size_t>(written));
}

// Everything an InitializeLog attempt has acquired but not yet published. The
// destructor unwinds it unless Publish() disarmed it. Cleanup never throws, so
// the original failure keeps propagating.
class InitCandidate
{
public:
    InitCandidate() = default;
    ~InitCandidate();

    InitCandidate(const InitCandidate&)            = delete;
    InitCandidate& operator=(const InitCandidate&) = delete;

    std::string                                             service;
    std::shared_ptr<spdlog::details::thread_pool>           pool;
    spdlog::sink_ptr                                        consoleSink;
    spdlog::sink_ptr                                        fileSink;
    std::shared_ptr<spdlog::sinks::dist_sink_mt>            extraSinks;
    std::array<std::shared_ptr<spdlog::logger>, kRoleCount> roles;
    bool                                                    poolOwned      = false;
    bool                                                    infoRegistered = false;
    bool                                                    flusherOwned   = false;
    bool                                                    armed          = true;

    void Publish() noexcept
    {
        for (std::size_t index = 0; index < kRoleCount; ++index)
        {
            Loggers()[index].swap(roles[index]);
        }
        ExtraSinks().swap(extraSinks);
        ServiceNameSlot().swap(service);
        armed = false;
    }
};

[[nodiscard]] std::unique_ptr<spdlog::details::periodic_worker>& FlusherSlot()
{
    return spdlog::details::registry::instance().get_flusher();
}

// Drops the registry entry only when it is this run's Info logger, so a
// foreign logger registered under the same name stays with its owner.
void DropRegistration(const std::string& service, const std::shared_ptr<spdlog::logger>& info)
{
    bool ours = false;
    {
        const std::shared_ptr<spdlog::logger> registered = spdlog::get(service);
        ours                                             = registered != nullptr && registered == info;
    }
    if (ours)
    {
        spdlog::drop(service);
    }
}

// Runs every step even if an earlier one throws; the first exception is kept.
class StepRunner
{
public:
    template <typename Step>
    void Run(Step&& step) noexcept
    {
        try
        {
            step();
        }
        catch (...)
        {
            if (!first_)
            {
                first_ = std::current_exception();
            }
        }
    }

    void RethrowIfFailed() const
    {
        if (first_)
        {
            std::rethrow_exception(first_);
        }
    }

private:
    std::exception_ptr first_;
};

InitCandidate::~InitCandidate()
{
    if (!armed)
    {
        return;
    }

    StepRunner steps;
    if (flusherOwned)
    {
        steps.Run([]
                  {
                      FlusherSlot().reset();
                  });
    }
    if (infoRegistered)
    {
        steps.Run([this]
                  {
                      DropRegistration(service, roles[RoleIndex(LoggerId::Info)]);
                  });
    }
    steps.Run([this]
              {
                  roles.fill(nullptr);
              });
    steps.Run([this]
              {
                  consoleSink.reset();
              });
    steps.Run([this]
              {
                  fileSink.reset();
              });
    if (poolOwned)
    {
        steps.Run([]
                  {
                      spdlog::details::registry::instance().set_tp(nullptr);
                  });
    }
    steps.Run([this]
              {
                  pool.reset();
              });
}

// Closes the run InitializeLog is replacing. Unlike ShutdownLog it leaves
// unrelated registry entries alone. A throwing flush does not skip the later
// releases; the first failure is rethrown once everything is released.
void CloseOwnedRun()
{
    std::array<std::shared_ptr<spdlog::logger>, kRoleCount>& loggers = Loggers();

    const bool owned = std::any_of(loggers.begin(), loggers.end(), [](const std::shared_ptr<spdlog::logger>& logger)
                                   {
                                       return logger != nullptr;
                                   });
    if (!owned)
    {
        ServiceNameSlot().clear();
        return;
    }

    StepRunner steps;
    for (std::shared_ptr<spdlog::logger>& logger : loggers)
    {
        if (logger)
        {
            steps.Run([&logger]
                      {
                          logger->flush();
                      });
        }
    }
    steps.Run([]
              {
                  FlusherSlot().reset();
              });
    steps.Run([&loggers]
              {
                  DropRegistration(ServiceNameSlot(), loggers[RoleIndex(LoggerId::Info)]);
              });
    steps.Run([&loggers]
              {
                  loggers.fill(nullptr);
                  ExtraSinks().reset();
              });
    steps.Run([]
              {
                  spdlog::details::registry::instance().set_tp(nullptr);
              });
    ServiceNameSlot().clear();
    JsonModeSlot() = false;
    steps.RethrowIfFailed();
}

void Checkpoint(const detail::InitCallbacks& callbacks, detail::InitStage stage, const InitCandidate& candidate)
{
    if (callbacks.checkpoint == nullptr)
    {
        return;
    }

    detail::InitObservation observation;
    observation.stage          = stage;
    observation.service        = &candidate.service;
    observation.pool           = candidate.pool;
    observation.consoleSink    = candidate.consoleSink;
    observation.fileSink       = candidate.fileSink;
    observation.infoRegistered = candidate.infoRegistered;
    observation.flusherStarted = candidate.flusherOwned;
    for (std::size_t index = 0; index < kRoleCount; ++index)
    {
        observation.roles[index] = candidate.roles[index];
    }
    callbacks.checkpoint(callbacks.context, observation);
}

} // namespace

} // namespace bahamut::common

namespace bahamut::detail
{

std::shared_ptr<spdlog::logger> DefaultMakeRole(
    void*,
    common::LoggerId,
    const std::string&                                   service,
    const spdlog::sink_ptr&                              consoleSink,
    const spdlog::sink_ptr&                              fileSink,
    const std::shared_ptr<spdlog::details::thread_pool>& pool)
{
    return std::make_shared<spdlog::async_logger>(
        service,
        spdlog::sinks_init_list{ consoleSink, fileSink },
        pool,
        spdlog::async_overflow_policy::block);
}

void InitializeLog(const std::string& serviceName, const std::string& logPath, const InitCallbacks& callbacks)
{
    // Tests re-init within one process. The previous run holds the one global
    // pool and its service name in the registry, so it is closed first.
    common::CloseOwnedRun();

    // A re-init must not inherit the previous run's JSON mode when the
    // caller has not yet applied SetPattern.
    common::JsonModeSlot() = false;

    common::InitCandidate candidate;
    candidate.service = serviceName;

    // A single worker thread preserves message order across the six role
    // loggers; a pool with more than one thread could interleave lines from
    // one call site.
    spdlog::init_thread_pool(8192, 1);
    candidate.poolOwned = true;
    candidate.pool      = spdlog::thread_pool();
    common::Checkpoint(callbacks, InitStage::PoolAcquired, candidate);

    candidate.consoleSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    // truncate=false appends: a service owns its log file across restarts.
    candidate.fileSink   = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath, false);
    candidate.extraSinks = std::make_shared<spdlog::sinks::dist_sink_mt>();
    common::Checkpoint(callbacks, InitStage::SinksReady, candidate);

    for (std::size_t index = 0; index < common::kRoleCount; ++index)
    {
        std::shared_ptr<spdlog::logger> logger = callbacks.makeRole(
            callbacks.context,
            static_cast<common::LoggerId>(index),
            candidate.service,
            candidate.consoleSink,
            candidate.fileSink,
            candidate.pool);
        logger->set_level(spdlog::level::trace);
        logger->flush_on(spdlog::level::warn);
        logger->sinks().push_back(candidate.extraSinks);
        candidate.roles[index] = std::move(logger);
    }

    // Only the Info-role logger needs to sit in the registry: the registry
    // rejects a duplicate name (every role shares serviceName), and one
    // registered logger is enough for flush_every's periodic worker to reach
    // the two shared sinks.
    spdlog::register_logger(candidate.roles[common::RoleIndex(common::LoggerId::Info)]);
    candidate.infoRegistered = true;
    common::Checkpoint(callbacks, InitStage::InfoRegistered, candidate);

    spdlog::flush_every(std::chrono::seconds(5));
    candidate.flusherOwned = true;
    common::Checkpoint(callbacks, InitStage::FlusherStarted, candidate);

    candidate.Publish();
}

InitState SnapshotInitState() noexcept
{
    InitState state;
    for (std::size_t index = 0; index < common::kRoleCount; ++index)
    {
        if (common::Loggers()[index] != nullptr)
        {
            state.publishedRoleMask = static_cast<std::uint8_t>(state.publishedRoleMask | (1u << index));
        }
    }
    state.serviceEmpty = common::ServiceNameSlot().empty();
    state.jsonMode     = common::JsonModeSlot();
    return state;
}

} // namespace bahamut::detail

namespace bahamut::common
{

void InitializeLog(const std::string& serviceName, const std::string& logPath)
{
    detail::InitializeLog(serviceName, logPath, detail::InitCallbacks{});
}

void SetPattern(const std::string& pattern)
{
    JsonModeSlot() = ActiveLogSettings().jsonEnabled;

    if (JsonModeSlot())
    {
        // A JSON line arrives from EmitLog pre-rendered as one object; "%v"
        // passes it through without the text pattern's decoration.
        for (std::shared_ptr<spdlog::logger>& logger : Loggers())
        {
            if (logger)
            {
                logger->set_pattern("%v");
            }
        }
        return;
    }

    auto formatter = std::make_unique<spdlog::pattern_formatter>();
    formatter->set_pattern(pattern);
    for (std::shared_ptr<spdlog::logger>& logger : Loggers())
    {
        if (logger)
        {
            logger->set_formatter(formatter->clone());
        }
    }
}

void ShutdownLog()
{
    for (std::shared_ptr<spdlog::logger>& logger : Loggers())
    {
        if (logger)
        {
            logger->flush();
        }
    }

    if (!ServiceNameSlot().empty())
    {
        spdlog::drop(ServiceNameSlot());
    }

    for (std::shared_ptr<spdlog::logger>& logger : Loggers())
    {
        logger.reset();
    }
    ExtraSinks().reset();

    spdlog::shutdown();
    ServiceNameSlot().clear();
}

void AttachExtraSink(spdlog::sink_ptr sink)
{
    if (ExtraSinks())
    {
        ExtraSinks()->add_sink(std::move(sink));
    }
}

void DetachExtraSink(const spdlog::sink_ptr& sink)
{
    if (ExtraSinks())
    {
        ExtraSinks()->remove_sink(sink);
    }
}

} // namespace bahamut::common

namespace bahamut::detail
{

void EmitLog(common::LoggerId role, spdlog::source_loc loc, std::string_view msg)
{
    std::shared_ptr<spdlog::logger> logger = common::Loggers()[common::RoleIndex(role)];
    if (!logger)
    {
        return;
    }

    const spdlog::level::level_enum level = common::ToSpdlogLevel(role);

    if (!common::JsonModeSlot())
    {
        logger->log(loc, level, msg);
        return;
    }

    nlohmann::ordered_json line;
    line["ts"]      = common::FormatTimestampUtc(std::chrono::system_clock::now());
    line["service"] = common::ServiceNameSlot();
    line["lvl"]     = std::string(common::RoleName(role));
    line["source"]  = nlohmann::ordered_json{
        { "file", common::BaseName(loc.filename) },
        { "line", loc.line },
        { "function", loc.funcname ? loc.funcname : "" },
    };
    line["msg"] = std::string(msg);

    logger->log(loc, level, line.dump());
}

} // namespace bahamut::detail
