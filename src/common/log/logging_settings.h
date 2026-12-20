#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace bahamut::common
{

inline constexpr char kDefaultLogPattern[] = "[%m/%d/%C %H:%M:%S:%e][%n][%l] %v (%!:%#)";

inline constexpr char kPatternKey[]       = "PATTERN";
inline constexpr char kJsonEnabledKey[]   = "JSON_ENABLED";
inline constexpr char kLogDebugKey[]      = "LOG_DEBUG";
inline constexpr char kLogInfoKey[]       = "LOG_INFO";
inline constexpr char kLogWarningKey[]    = "LOG_WARNING";
inline constexpr char kDebugPacketsKey[]  = "DEBUG_PACKETS";
inline constexpr char kDebugLuaKey[]      = "DEBUG_LUA";
inline constexpr char kDebugEventsKey[]   = "DEBUG_EVENTS";
inline constexpr char kDebugIpcKey[]      = "DEBUG_IPC";
inline constexpr char kDebugSessionsKey[] = "DEBUG_SESSIONS";
inline constexpr char kDebugSocketsKey[]  = "DEBUG_SOCKETS";
inline constexpr char kDebugSqlKey[]      = "DEBUG_SQL";

inline constexpr char kSqlSlowQueryLogEnableKey[]   = "SQL_SLOW_QUERY_LOG_ENABLE";
inline constexpr char kSqlSlowQueryWarningTimeKey[] = "SQL_SLOW_QUERY_WARNING_TIME";
inline constexpr char kSqlSlowQueryErrorTimeKey[]   = "SQL_SLOW_QUERY_ERROR_TIME";

struct LogSettings
{
    std::string pattern     = kDefaultLogPattern;
    bool        jsonEnabled = false;

    bool logDebug   = true;
    bool logInfo    = true;
    bool logWarning = true;

    bool debugPackets  = false;
    bool debugLua      = false;
    bool debugEvents   = false;
    bool debugIpc      = false;
    bool debugSessions = false;
    bool debugSockets  = false;
    bool debugSql      = false;

    bool          sqlSlowQueryLogEnable   = true;
    std::uint32_t sqlSlowQueryWarningTime = 100;
    std::uint32_t sqlSlowQueryErrorTime   = 250;
};

// Reads each field from the process settings map (populated by
// bahamut::settings::Init() at Application boot) under the "logging."
// domain, falling back to the struct's built-in default for any key absent
// from the map. BAHAMUT_* environment overrides are already folded into the
// map by settings::Init()'s alias whitelist, so this is a plain read with no
// env or file handling of its own. The returned view only reflects the map
// as of this call; call again after a settings reload to refresh it.
[[nodiscard]] LogSettings LoadLogSettingsFromProcessSettings();

// Process-wide active snapshot, set once at service startup and queried at the
// logging sites. Defaults to LogSettings{} when never set (e.g. in unit
// tests): LOG_* gates on, DEBUG_* categories off, JSON off.
void                             SetActiveLogSettings(const LogSettings& settings);
[[nodiscard]] const LogSettings& ActiveLogSettings();

// Aliases map established names to the active debug category fields.
[[nodiscard]] bool IsFullHexLogEnabled();
[[nodiscard]] bool IsLuaDiagEnabled();
[[nodiscard]] bool IsTraceEventsEnabled();

[[nodiscard]] bool IsLogDebugEnabled();
[[nodiscard]] bool IsLogInfoEnabled();
[[nodiscard]] bool IsLogWarningEnabled();

[[nodiscard]] bool IsDebugPacketsEnabled();
[[nodiscard]] bool IsDebugLuaEnabled();
[[nodiscard]] bool IsDebugEventsEnabled();
[[nodiscard]] bool IsDebugIpcEnabled();
[[nodiscard]] bool IsDebugSessionsEnabled();
[[nodiscard]] bool IsDebugSocketsEnabled();
[[nodiscard]] bool IsDebugSqlEnabled();

} // namespace bahamut::common
