#pragma once

// Internal per-call test hook for InitializeLog, used by the logger tests to fail a
// chosen acquisition stage. Production code calls the two-argument
// InitializeLog in log.h, which supplies the native defaults below.

#include "log/log.h"

#include <spdlog/async_logger.h>
#include <spdlog/common.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace bahamut::detail
{

inline constexpr std::size_t kLoggerIdCount = 5;

enum class InitStage
{
    PoolAcquired,
    SinksReady,
    InfoRegistered,
    FlusherStarted
};

// Weak views only, so a probe cannot keep a failed candidate alive.
struct InitObservation
{
    InitStage                                                 stage   = InitStage::PoolAcquired;
    const std::string*                                        service = nullptr;
    std::weak_ptr<spdlog::details::thread_pool>               pool;
    std::weak_ptr<spdlog::sinks::sink>                        consoleSink;
    std::weak_ptr<spdlog::sinks::sink>                        fileSink;
    std::array<std::weak_ptr<spdlog::logger>, kLoggerIdCount> roles;
    bool                                                      infoRegistered = false;
    bool                                                      flusherStarted = false;
};

// Constructs one role logger over the shared sinks and pool. Level and flush
// behavior are applied by InitializeLog, not by the factory.
[[nodiscard]] std::shared_ptr<spdlog::logger> DefaultMakeRole(
    void*                                                context,
    common::LoggerId                                     role,
    const std::string&                                   service,
    const spdlog::sink_ptr&                              consoleSink,
    const spdlog::sink_ptr&                              fileSink,
    const std::shared_ptr<spdlog::details::thread_pool>& pool);

struct InitCallbacks
{
    using MakeRoleFn = std::shared_ptr<spdlog::logger> (*)(
        void*,
        common::LoggerId,
        const std::string&,
        const spdlog::sink_ptr&,
        const spdlog::sink_ptr&,
        const std::shared_ptr<spdlog::details::thread_pool>&);
    using CheckpointFn = void (*)(void*, const InitObservation&);

    void*        context    = nullptr;
    MakeRoleFn   makeRole   = &DefaultMakeRole;
    CheckpointFn checkpoint = nullptr;
};

// A callback may throw only before publication; none runs during cleanup.
void InitializeLog(const std::string& serviceName, const std::string& logPath, const InitCallbacks& callbacks);

struct InitState
{
    std::uint8_t publishedRoleMask = 0;
    bool         serviceEmpty      = true;
    bool         jsonMode          = false;
};

[[nodiscard]] InitState SnapshotInitState() noexcept;

} // namespace bahamut::detail
