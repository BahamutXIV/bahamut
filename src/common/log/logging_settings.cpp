#include "log/logging_settings.h"
#include "settings.h"

#include <string>

namespace bahamut::common
{
namespace
{

[[nodiscard]] std::string LoggingKey(std::string_view key)
{
    return "logging." + std::string(key);
}

[[nodiscard]] LogSettings& ActiveSlot()
{
    static LogSettings active;
    return active;
}

} // namespace

LogSettings LoadLogSettingsFromProcessSettings()
{
    LogSettings settings;

    if (bahamut::settings::Contains(LoggingKey(kPatternKey)))
    {
        settings.pattern = bahamut::settings::Get<std::string>(LoggingKey(kPatternKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kJsonEnabledKey)))
    {
        settings.jsonEnabled = bahamut::settings::Get<bool>(LoggingKey(kJsonEnabledKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kLogDebugKey)))
    {
        settings.logDebug = bahamut::settings::Get<bool>(LoggingKey(kLogDebugKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kLogInfoKey)))
    {
        settings.logInfo = bahamut::settings::Get<bool>(LoggingKey(kLogInfoKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kLogWarningKey)))
    {
        settings.logWarning = bahamut::settings::Get<bool>(LoggingKey(kLogWarningKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kDebugPacketsKey)))
    {
        settings.debugPackets = bahamut::settings::Get<bool>(LoggingKey(kDebugPacketsKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kDebugLuaKey)))
    {
        settings.debugLua = bahamut::settings::Get<bool>(LoggingKey(kDebugLuaKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kDebugEventsKey)))
    {
        settings.debugEvents = bahamut::settings::Get<bool>(LoggingKey(kDebugEventsKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kDebugIpcKey)))
    {
        settings.debugIpc = bahamut::settings::Get<bool>(LoggingKey(kDebugIpcKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kDebugSessionsKey)))
    {
        settings.debugSessions = bahamut::settings::Get<bool>(LoggingKey(kDebugSessionsKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kDebugSocketsKey)))
    {
        settings.debugSockets = bahamut::settings::Get<bool>(LoggingKey(kDebugSocketsKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kDebugSqlKey)))
    {
        settings.debugSql = bahamut::settings::Get<bool>(LoggingKey(kDebugSqlKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kSqlSlowQueryLogEnableKey)))
    {
        settings.sqlSlowQueryLogEnable = bahamut::settings::Get<bool>(LoggingKey(kSqlSlowQueryLogEnableKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kSqlSlowQueryWarningTimeKey)))
    {
        settings.sqlSlowQueryWarningTime =
            bahamut::settings::Get<std::uint32_t>(LoggingKey(kSqlSlowQueryWarningTimeKey));
    }
    if (bahamut::settings::Contains(LoggingKey(kSqlSlowQueryErrorTimeKey)))
    {
        settings.sqlSlowQueryErrorTime =
            bahamut::settings::Get<std::uint32_t>(LoggingKey(kSqlSlowQueryErrorTimeKey));
    }

    return settings;
}

void SetActiveLogSettings(const LogSettings& settings)
{
    ActiveSlot() = settings;
}

const LogSettings& ActiveLogSettings()
{
    return ActiveSlot();
}

bool IsFullHexLogEnabled()
{
    return ActiveSlot().debugPackets;
}

bool IsLuaDiagEnabled()
{
    return ActiveSlot().debugLua;
}

bool IsTraceEventsEnabled()
{
    return ActiveSlot().debugEvents;
}

bool IsLogDebugEnabled()
{
    return ActiveSlot().logDebug;
}

bool IsLogInfoEnabled()
{
    return ActiveSlot().logInfo;
}

bool IsLogWarningEnabled()
{
    return ActiveSlot().logWarning;
}

bool IsDebugPacketsEnabled()
{
    return ActiveSlot().debugPackets;
}

bool IsDebugLuaEnabled()
{
    return ActiveSlot().debugLua;
}

bool IsDebugEventsEnabled()
{
    return ActiveSlot().debugEvents;
}

bool IsDebugIpcEnabled()
{
    return ActiveSlot().debugIpc;
}

bool IsDebugSessionsEnabled()
{
    return ActiveSlot().debugSessions;
}

bool IsDebugSocketsEnabled()
{
    return ActiveSlot().debugSockets;
}

bool IsDebugSqlEnabled()
{
    return ActiveSlot().debugSql;
}

} // namespace bahamut::common
