#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "log/logging_settings.h"
#include "settings.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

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

// main.cpp restores the settings maps per case, not the active log settings.
struct ScopedActiveLogSettingsReset
{
    ~ScopedActiveLogSettingsReset()
    {
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    }
};

class ScopedEnvVar
{
public:
    ScopedEnvVar(const char* name, const char* value)
    : name_(name)
    {
        SetEnvVar(name_, value);
    }

    ~ScopedEnvVar()
    {
        ClearEnvVar(name_);
    }

    ScopedEnvVar(const ScopedEnvVar&)            = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    const char* name_;
};

fs::path FixtureRoot(std::string_view caseName)
{
    fs::path        root = fs::temp_directory_path() / "bahamut_logging_settings_tests" / std::string(caseName);
    std::error_code errorCode;
    fs::remove_all(root, errorCode);
    fs::create_directories(root / "settings" / "default", errorCode);
    return root;
}

void WriteFile(const fs::path& path, std::string_view contents)
{
    std::error_code errorCode;
    fs::create_directories(path.parent_path(), errorCode);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

void ClearAmbientLoggingEnv()
{
    static constexpr const char* kNames[] = {
        "BAHAMUT_PATTERN",
        "BAHAMUT_JSON_ENABLED",
        "BAHAMUT_LOG_DEBUG",
        "BAHAMUT_LOG_INFO",
        "BAHAMUT_LOG_WARNING",
        "BAHAMUT_DEBUG_PACKETS",
        "BAHAMUT_DEBUG_LUA",
        "BAHAMUT_DEBUG_EVENTS",
        "BAHAMUT_DEBUG_IPC",
        "BAHAMUT_DEBUG_SESSIONS",
        "BAHAMUT_DEBUG_SOCKETS",
        "BAHAMUT_DEBUG_SQL",
        "BAHAMUT_SQL_SLOW_QUERY_LOG_ENABLE",
        "BAHAMUT_SQL_SLOW_QUERY_WARNING_TIME",
        "BAHAMUT_SQL_SLOW_QUERY_ERROR_TIME",
    };
    for (const char* name : kNames)
    {
        ClearEnvVar(name);
    }
}

void ResetSettingsMap()
{
    ClearAmbientLoggingEnv();
    bahamut::settings::Init(FixtureRoot("reset"));
}

TEST_CASE("Logging settings keep defaults when no logging domain is present", "[common][logging-settings]")
{
    ResetSettingsMap();

    const bahamut::common::LogSettings settings = bahamut::common::LoadLogSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.pattern == bahamut::common::kDefaultLogPattern, "pattern should keep its built-in default");
    BAHAMUT_REQUIRE(settings.jsonEnabled == false, "jsonEnabled should keep its built-in default");
    BAHAMUT_REQUIRE(settings.logDebug, "logDebug should keep its built-in default");
    BAHAMUT_REQUIRE(settings.logInfo, "logInfo should keep its built-in default");
    BAHAMUT_REQUIRE(settings.logWarning, "logWarning should keep its built-in default");
    BAHAMUT_REQUIRE(!settings.debugPackets, "debugPackets should keep its built-in default");
    BAHAMUT_REQUIRE(!settings.debugLua, "debugLua should keep its built-in default");
    BAHAMUT_REQUIRE(!settings.debugEvents, "debugEvents should keep its built-in default");
    BAHAMUT_REQUIRE(!settings.debugIpc, "debugIpc should keep its built-in default");
    BAHAMUT_REQUIRE(!settings.debugSessions, "debugSessions should keep its built-in default");
    BAHAMUT_REQUIRE(!settings.debugSockets, "debugSockets should keep its built-in default");
    BAHAMUT_REQUIRE(!settings.debugSql, "debugSql should keep its built-in default");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryLogEnable, "sqlSlowQueryLogEnable should keep its built-in default");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryWarningTime == 100, "sqlSlowQueryWarningTime should keep its built-in default");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryErrorTime == 250, "sqlSlowQueryErrorTime should keep its built-in default");
}

TEST_CASE("Logging settings read the string field from the map", "[common][logging-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("logging.PATTERN", std::string("[%n] %v"));

    const bahamut::common::LogSettings settings = bahamut::common::LoadLogSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.pattern == "[%n] %v", "pattern should read from logging.PATTERN via settings::Get<std::string>");
}

TEST_CASE("Logging settings read bool fields from the map", "[common][logging-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("logging.JSON_ENABLED", true);
    bahamut::settings::Set("logging.LOG_DEBUG", false);
    bahamut::settings::Set("logging.LOG_INFO", false);
    bahamut::settings::Set("logging.LOG_WARNING", false);
    bahamut::settings::Set("logging.DEBUG_PACKETS", true);
    bahamut::settings::Set("logging.DEBUG_LUA", true);
    bahamut::settings::Set("logging.DEBUG_EVENTS", true);
    bahamut::settings::Set("logging.DEBUG_IPC", true);
    bahamut::settings::Set("logging.DEBUG_SESSIONS", true);
    bahamut::settings::Set("logging.DEBUG_SOCKETS", true);
    bahamut::settings::Set("logging.DEBUG_SQL", true);
    bahamut::settings::Set("logging.SQL_SLOW_QUERY_LOG_ENABLE", false);

    const bahamut::common::LogSettings settings = bahamut::common::LoadLogSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.jsonEnabled, "JSON_ENABLED = true should enable jsonEnabled");
    BAHAMUT_REQUIRE(!settings.logDebug, "LOG_DEBUG = false should disable logDebug");
    BAHAMUT_REQUIRE(!settings.logInfo, "LOG_INFO = false should disable logInfo");
    BAHAMUT_REQUIRE(!settings.logWarning, "LOG_WARNING = false should disable logWarning");
    BAHAMUT_REQUIRE(settings.debugPackets, "DEBUG_PACKETS = true should enable debugPackets");
    BAHAMUT_REQUIRE(settings.debugLua, "DEBUG_LUA = true should enable debugLua");
    BAHAMUT_REQUIRE(settings.debugEvents, "DEBUG_EVENTS = true should enable debugEvents");
    BAHAMUT_REQUIRE(settings.debugIpc, "DEBUG_IPC = true should enable debugIpc");
    BAHAMUT_REQUIRE(settings.debugSessions, "DEBUG_SESSIONS = true should enable debugSessions");
    BAHAMUT_REQUIRE(settings.debugSockets, "DEBUG_SOCKETS = true should enable debugSockets");
    BAHAMUT_REQUIRE(settings.debugSql, "DEBUG_SQL = true should enable debugSql");
    BAHAMUT_REQUIRE(!settings.sqlSlowQueryLogEnable, "SQL_SLOW_QUERY_LOG_ENABLE = false should disable sqlSlowQueryLogEnable");
}

TEST_CASE("Logging settings read uint32 fields from the map", "[common][logging-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("logging.SQL_SLOW_QUERY_WARNING_TIME", 42.0);
    bahamut::settings::Set("logging.SQL_SLOW_QUERY_ERROR_TIME", 84.0);

    const bahamut::common::LogSettings settings = bahamut::common::LoadLogSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.sqlSlowQueryWarningTime == 42, "SQL_SLOW_QUERY_WARNING_TIME should read via settings::Get<std::uint32_t>");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryErrorTime == 84, "SQL_SLOW_QUERY_ERROR_TIME should read via settings::Get<std::uint32_t>");
}

TEST_CASE("Logging settings keep the default for each absent key", "[common][logging-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("logging.DEBUG_SQL", true);

    const bahamut::common::LogSettings settings = bahamut::common::LoadLogSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.debugSql, "the present DEBUG_SQL key should be read");
    BAHAMUT_REQUIRE(settings.pattern == bahamut::common::kDefaultLogPattern, "absent PATTERN should keep its default");
    BAHAMUT_REQUIRE(settings.jsonEnabled == false, "absent JSON_ENABLED should keep its default");
    BAHAMUT_REQUIRE(settings.logDebug, "absent LOG_DEBUG should keep its default");
    BAHAMUT_REQUIRE(!settings.debugPackets, "absent DEBUG_PACKETS should keep its default");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryLogEnable, "absent SQL_SLOW_QUERY_LOG_ENABLE should keep its default");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryWarningTime == 100, "absent SQL_SLOW_QUERY_WARNING_TIME should keep its default");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryErrorTime == 250, "absent SQL_SLOW_QUERY_ERROR_TIME should keep its default");
}

TEST_CASE("Logging settings active accessors reflect the active settings", "[common][logging-settings]")
{
    bahamut::common::LogSettings settings;
    settings.debugPackets = true;
    settings.debugLua     = false;
    settings.debugEvents  = true;
    bahamut::common::SetActiveLogSettings(settings);
    const ScopedActiveLogSettingsReset activeLogSettingsReset;

    BAHAMUT_REQUIRE(bahamut::common::IsFullHexLogEnabled(), "active full-hex should be on");
    BAHAMUT_REQUIRE(!bahamut::common::IsLuaDiagEnabled(), "active lua-diag should be off");
    BAHAMUT_REQUIRE(bahamut::common::IsTraceEventsEnabled(), "active trace-events should be on");
}

TEST_CASE("Logging settings defaults match the current shape", "[common][logging-settings]")
{
    bahamut::common::LogSettings settings;

    BAHAMUT_REQUIRE(settings.pattern == bahamut::common::kDefaultLogPattern, "pattern should default to kDefaultLogPattern");
    BAHAMUT_REQUIRE(settings.jsonEnabled == false, "jsonEnabled should default off");
    BAHAMUT_REQUIRE(settings.logDebug, "logDebug should default on");
    BAHAMUT_REQUIRE(settings.logInfo, "logInfo should default on");
    BAHAMUT_REQUIRE(settings.logWarning, "logWarning should default on");
    BAHAMUT_REQUIRE(!settings.debugPackets, "debugPackets should default off");
    BAHAMUT_REQUIRE(!settings.debugLua, "debugLua should default off");
    BAHAMUT_REQUIRE(!settings.debugEvents, "debugEvents should default off");
    BAHAMUT_REQUIRE(!settings.debugIpc, "debugIpc should default off");
    BAHAMUT_REQUIRE(!settings.debugSessions, "debugSessions should default off");
    BAHAMUT_REQUIRE(!settings.debugSockets, "debugSockets should default off");
    BAHAMUT_REQUIRE(!settings.debugSql, "debugSql should default off");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryLogEnable, "sqlSlowQueryLogEnable should default on");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryWarningTime == 100, "sqlSlowQueryWarningTime should default to 100ms");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryErrorTime == 250, "sqlSlowQueryErrorTime should default to 250ms");
}

TEST_CASE("Logging settings environment overrides flow through settings init", "[common][logging-settings]")
{
    ScopedEnvVar debugSqlGuard("BAHAMUT_DEBUG_SQL", "1");
    ScopedEnvVar warningTimeGuard("BAHAMUT_SQL_SLOW_QUERY_WARNING_TIME", "42");

    const fs::path root = FixtureRoot("env_end_to_end");
    WriteFile(
        root / "settings" / "default" / "logging.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.logging = {}\n");

    bahamut::settings::Init(root);

    const bahamut::common::LogSettings settings = bahamut::common::LoadLogSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.debugSql, "BAHAMUT_DEBUG_SQL = 1 should flow through settings::Init into debugSql");
    BAHAMUT_REQUIRE(settings.sqlSlowQueryWarningTime == 42, "BAHAMUT_SQL_SLOW_QUERY_WARNING_TIME = 42 should flow through settings::Init into sqlSlowQueryWarningTime");
}

} // namespace
