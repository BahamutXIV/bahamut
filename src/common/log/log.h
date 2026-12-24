#pragma once

// Bahamut-owned logging wrapper over the vendored spdlog + fmt (ext/spdlog,
// ext/fmt), per the third-party-dependency wrapper rule in
// docs/style-guide.md. Consumer code includes this header and the macros
// below instead of depending on spdlog directly.

#include "log/logging_settings.h"

#include <spdlog/common.h>

#include <fmt/format.h>

#include <string>
#include <string_view>

namespace bahamut::common
{

enum class LoggerId
{
    Critical,
    Error,
    Warn,
    Info,
    Debug
};

// Opens the console and file sinks for serviceName, one logger per LoggerId,
// appending to logPath. Safe to call again: an already-initialized run is
// closed first (unrelated registry entries stay), and a failed call leaves
// logging uninitialized rather than restoring that run. A throw releases
// everything this call acquired. Not safe against concurrent lifecycle calls.
void InitializeLog(const std::string& serviceName, const std::string& logPath);

// Rebuilds every logger's formatter from ActiveLogSettings() (PATTERN, or
// a bare "%v" when JSON_ENABLED is on, since a JSON line arrives pre-rendered
// as one object). Call after SetActiveLogSettings so the running loggers pick
// up a settings change.
void SetPattern(const std::string& pattern);

// Flushes every role logger and drops the registry entry. Safe to call when
// never initialized.
void ShutdownLog();

// Adds sink to the sinks every role logger writes to. This is a no-op when logging
// is not initialized. Safe while messages are being written, since the sink joins
// a locked fan-out and never a logger's own sink list.
void AttachExtraSink(spdlog::sink_ptr sink);

// Removes sink, waiting out a write in progress so the caller may destroy it. This
// is a no-op when absent or logging is not initialized.
void DetachExtraSink(const spdlog::sink_ptr& sink);

} // namespace bahamut::common

namespace bahamut::detail
{

// Renders msg through the LoggerId's logger (or drops it when called before
// InitializeLog).
void EmitLog(common::LoggerId role, spdlog::source_loc loc, std::string_view msg);

// Catch runtime formatting failures from non-literal calls and throwing argument formatters.
template <typename... Args>
void LogFormat(common::LoggerId role, spdlog::source_loc loc, fmt::format_string<Args...> format, Args&&... args)
{
    try
    {
        std::string message = fmt::format(format, std::forward<Args>(args)...);
        EmitLog(role, loc, message);
    }
    catch (const std::exception& ex)
    {
        EmitLog(common::LoggerId::Error, loc, "logging format failure: " + std::string(ex.what()));
    }
    catch (...)
    {
        EmitLog(common::LoggerId::Error, loc, "logging format failure: unknown exception");
    }
}

} // namespace bahamut::detail

// __FUNCTION__ is qualified (Class::Method) on MSVC and unqualified on gcc,
// so the same call site renders a shorter scope in a Linux build. This is accepted,
// not a defect.
// clang-format off

#define ShowDebugFmt(...) \
    do \
    { \
        if (::bahamut::common::IsLogDebugEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define ShowInfoFmt(...) \
    do \
    { \
        if (::bahamut::common::IsLogInfoEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Info, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define ShowWarningFmt(...) \
    do \
    { \
        if (::bahamut::common::IsLogWarningEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Warn, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define ShowErrorFmt(...) \
    ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Error, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__)

#define ShowCriticalFmt(...) \
    ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Critical, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__)

#define DebugPacketsFmt(...) \
    do \
    { \
        if (::bahamut::common::IsDebugPacketsEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define DebugLuaFmt(...) \
    do \
    { \
        if (::bahamut::common::IsDebugLuaEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define DebugEventsFmt(...) \
    do \
    { \
        if (::bahamut::common::IsDebugEventsEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define DebugIpcFmt(...) \
    do \
    { \
        if (::bahamut::common::IsDebugIpcEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define DebugSessionsFmt(...) \
    do \
    { \
        if (::bahamut::common::IsDebugSessionsEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define DebugSocketsFmt(...) \
    do \
    { \
        if (::bahamut::common::IsDebugSocketsEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

#define DebugSqlFmt(...) \
    do \
    { \
        if (::bahamut::common::IsDebugSqlEnabled()) \
        { \
            ::bahamut::detail::LogFormat(::bahamut::common::LoggerId::Debug, spdlog::source_loc{ __FILE__, __LINE__, __FUNCTION__ }, __VA_ARGS__); \
        } \
    } while (0)

// clang-format on
