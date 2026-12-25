#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include "env.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "lua/lua_host.h"
#include "lua/lua_reloader.h"
#include "map_settings.h"
#include "settings.h"

#include <nlohmann/json.hpp>
#include <sol/sol.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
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

fs::path FixtureRoot(std::string_view caseName)
{
    fs::path        root = fs::temp_directory_path() / "bahamut_map_settings_tests" / std::string(caseName);
    std::error_code errorCode;
    fs::remove_all(root, errorCode);
    fs::create_directories(root / "settings" / "default", errorCode);
    return root;
}

void ResetSettingsMap()
{
    bahamut::settings::Init(FixtureRoot("reset"));
}

TEST_CASE("Map settings default when no Map domain is present", "[map][map-settings]")
{
    ResetSettingsMap();

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.teleportAnimaRequired, "teleport should require anima by default");
    BAHAMUT_REQUIRE(!settings.calamityMode, "Calamity mode should default off");
    BAHAMUT_REQUIRE(!settings.arrivalWeatherDalamud, "Dalamud weather should default off");
    BAHAMUT_REQUIRE(!settings.arrivalDalamudMoon, "Dalamud moon should default off");
    BAHAMUT_REQUIRE(settings.auditGmCmd == 0U, "GM command auditing should default off");
    BAHAMUT_REQUIRE((settings.mobHpMult == 1.0 && settings.mobMpMult == 1.0 && settings.mobStatsMult == 1.0 && settings.mobTpGainMult == 1.0), "mob battle multipliers should default to the retail baseline");
    BAHAMUT_REQUIRE((settings.playerHpMult == 1.0 && settings.playerMpMult == 1.0 && settings.playerStatsMult == 1.0 && settings.playerTpGainMult == 1.0), "player battle multipliers should default to the retail baseline");
    BAHAMUT_REQUIRE((settings.nmHpMult == 1.0 && settings.nmMpMult == 1.0 && settings.nmStatsMult == 1.0 && settings.nmTpGainMult == 1.0), "notorious monster battle multipliers should default to the retail baseline");
}

TEST_CASE("Map settings fields populate from the Map domain", "[map][map-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("main.TELEPORT_ANIMA_REQUIRED", false);
    bahamut::settings::Set("main.CALAMITY_MODE", true);
    bahamut::settings::Set("map.ARRIVAL_WEATHER_DALAMUD", true);
    bahamut::settings::Set("map.ARRIVAL_DALAMUD_MOON", true);
    bahamut::settings::Set("map.AUDIT_GM_CMD", 3.0);

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(!settings.teleportAnimaRequired, "TELEPORT_ANIMA_REQUIRED should load");
    BAHAMUT_REQUIRE(settings.calamityMode, "CALAMITY_MODE should load");
    BAHAMUT_REQUIRE(settings.arrivalWeatherDalamud, "ARRIVAL_WEATHER_DALAMUD should load");
    BAHAMUT_REQUIRE(settings.arrivalDalamudMoon, "ARRIVAL_DALAMUD_MOON should load");
    BAHAMUT_REQUIRE(settings.auditGmCmd == 3U, "AUDIT_GM_CMD should load");
}

TEST_CASE("Unending journey unlocked defaults and loads", "[map][settings][map-settings]")
{
    // The tracked default unlocks every replay for local testing; a missing key keeps it off.
    const fs::path root = FixtureRoot("unending_journey");
    fs::copy_file(fs::current_path() / "settings" / "default" / "main.lua", root / "settings" / "default" / "main.lua");
    bahamut::settings::Init(root);
    CHECK(bahamut::map::LoadMapSettingsFromProcessSettings().unendingJourneyUnlocked);

    ResetSettingsMap();
    CHECK_FALSE(bahamut::map::LoadMapSettingsFromProcessSettings().unendingJourneyUnlocked);
    bahamut::settings::Set("main.UNENDING_JOURNEY_UNLOCKED", false);
    CHECK_FALSE(bahamut::map::LoadMapSettingsFromProcessSettings().unendingJourneyUnlocked);
}

TEST_CASE("Moved keys resolve from the main and auth domains", "[map][settings][map-settings]")
{
    const fs::path root = FixtureRoot("moved_keys");
    for (const char* name : { "main.lua", "map.lua", "auth.lua" })
    {
        fs::copy_file(fs::current_path() / "settings" / "default" / name, root / "settings" / "default" / name);
    }
    {
        std::ofstream local(root / "settings" / "main.lua", std::ios::binary | std::ios::trunc);
        local << "bahamut.settings.main.EXP_RATE = 1.5\n";
    }

    // The old BAHAMUT_MAP_ names of moved keys are not declared in the map domain, so they are never applied.
    const ScopedEnvVar mobHp("BAHAMUT_MAIN_MOB_HP_MULT", "2");
    const ScopedEnvVar logUserIp("BAHAMUT_AUTH_LOG_USER_IP", "true");
    const ScopedEnvVar auditGmCmd("BAHAMUT_MAP_AUDIT_GM_CMD", "3");
    const ScopedEnvVar oldExpRate("BAHAMUT_MAP_EXP_RATE", "9");
    const ScopedEnvVar oldMobHp("BAHAMUT_MAP_MOB_HP_MULT", "7");

    bahamut::settings::Init(root);
    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    CHECK(settings.expRate == 1.5);
    CHECK(settings.mobHpMult == 2.0);
    CHECK(settings.auditGmCmd == 3U);
    CHECK(bahamut::settings::Get<bool>("auth.LOG_USER_IP"));
    CHECK_FALSE(bahamut::settings::Contains("map.EXP_RATE"));
    CHECK_FALSE(bahamut::settings::Contains("map.MOB_HP_MULT"));

    ResetSettingsMap();
}

TEST_CASE("Audit GM cmd setting loads when present", "[map][map-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("map.AUDIT_GM_CMD", 3.0);

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.auditGmCmd == 3U, "present AUDIT_GM_CMD should read via settings::Get");
}

TEST_CASE("Audit GM cmd absent keeps default", "[map][map-settings]")
{
    ResetSettingsMap();

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.auditGmCmd == 0U, "absent AUDIT_GM_CMD should keep its zero default");
}

TEST_CASE("Audit GM cmd setting falls back for out-of-range and negative values and reads text as true", "[map][map-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("map.AUDIT_GM_CMD", 300.0);
    const bahamut::map::MapSettings outOfRange = bahamut::map::LoadMapSettingsFromProcessSettings();

    ResetSettingsMap();
    bahamut::settings::Set("map.AUDIT_GM_CMD", -2.0);
    const bahamut::map::MapSettings negative = bahamut::map::LoadMapSettingsFromProcessSettings();

    ResetSettingsMap();
    bahamut::settings::Set("map.AUDIT_GM_CMD", std::string("banana"));
    const bahamut::map::MapSettings text = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(outOfRange.auditGmCmd == 0U, "AUDIT_GM_CMD past the uint8 range should fall back to the zero default");
    BAHAMUT_REQUIRE(negative.auditGmCmd == 0U, "negative AUDIT_GM_CMD should fall back to the zero default");
    BAHAMUT_REQUIRE(text.auditGmCmd == 1U, "string AUDIT_GM_CMD should read via truthiness as 1");
}

TEST_CASE("Battle multipliers populate from the Map domain", "[map][map-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("main.MOB_HP_MULT", 2.0);
    bahamut::settings::Set("main.MOB_MP_MULT", 1.5);
    bahamut::settings::Set("main.MOB_STATS_MULT", 1.25);
    bahamut::settings::Set("main.MOB_TP_GAIN_MULT", 0.5);
    bahamut::settings::Set("main.PLAYER_HP_MULT", 1.5);
    bahamut::settings::Set("main.PLAYER_MP_MULT", 1.5);
    bahamut::settings::Set("main.PLAYER_STATS_MULT", 2.0);
    bahamut::settings::Set("main.PLAYER_TP_GAIN_MULT", 2.0);
    bahamut::settings::Set("main.NM_HP_MULT", 4.0);
    bahamut::settings::Set("main.NM_MP_MULT", 4.0);
    bahamut::settings::Set("main.NM_STATS_MULT", 2.5);
    bahamut::settings::Set("main.NM_TP_GAIN_MULT", 1.5);

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE((settings.mobHpMult == 2.0 && settings.mobMpMult == 1.5 && settings.mobStatsMult == 1.25 && settings.mobTpGainMult == 0.5), "mob battle multipliers should load");
    BAHAMUT_REQUIRE((settings.playerHpMult == 1.5 && settings.playerMpMult == 1.5 && settings.playerStatsMult == 2.0 && settings.playerTpGainMult == 2.0), "player battle multipliers should load");
    BAHAMUT_REQUIRE((settings.nmHpMult == 4.0 && settings.nmMpMult == 4.0 && settings.nmStatsMult == 2.5 && settings.nmTpGainMult == 1.5), "notorious monster battle multipliers should load");
}

TEST_CASE("Exp rate takes its defaults", "[map][map-settings]")
{
    ResetSettingsMap();

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.expRate == 1.0, "the experience rate should default to the retail baseline");
}

TEST_CASE("Exp rate populates from the Map domain", "[map][map-settings]")
{
    ResetSettingsMap();
    bahamut::settings::Set("main.EXP_RATE", 2.5);

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.expRate == 2.5, "EXP_RATE should load");
}

TEST_CASE("Active Map settings accessor reflects the set value", "[map][map-settings]")
{
    bahamut::map::MapSettings settings;
    settings.teleportAnimaRequired = false;
    bahamut::map::SetActiveMapSettings(settings);

    BAHAMUT_REQUIRE(!bahamut::map::ActiveMapSettings().teleportAnimaRequired, "active map settings should reflect the set value");

    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});
}

class ScopedLogRestore
{
public:
    ScopedLogRestore()
    : previous_(bahamut::common::ActiveLogSettings())
    {
    }

    ~ScopedLogRestore()
    {
        bahamut::common::ShutdownLog();
        bahamut::common::SetActiveLogSettings(previous_);
        bahamut::common::SetPattern(previous_.pattern);
    }

private:
    bahamut::common::LogSettings previous_;
};

[[nodiscard]] std::string ReadFile(const fs::path& path)
{
    std::ifstream      file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

[[nodiscard]] std::string FindLineContaining(const std::string& content, std::string_view marker)
{
    std::istringstream stream(content);
    std::string        line;
    while (std::getline(stream, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.find(marker) != std::string::npos)
        {
            return line;
        }
    }
    return {};
}

TEST_CASE("Refresh process settings views applies log pattern", "[map][map-settings]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("map_settings_tests", "TestRefreshProcessSettingsViewsAppliesLogPattern");
    const fs::path                                      logDir = tempDirectory.Path();
    const ScopedLogRestore                              logRestore;
    std::error_code                                     errorCode;
    fs::create_directories(logDir, errorCode);
    const fs::path path = logDir / "refresh.log";
    fs::remove(path, errorCode);

    ResetSettingsMap();

    bahamut::common::SetActiveLogSettings(bahamut::common::LoadLogSettingsFromProcessSettings());
    bahamut::common::InitializeLog("refreshsvc", path.string());
    bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);

    bahamut::settings::Set("logging.JSON_ENABLED", true);
    bahamut::map::RefreshProcessSettingsViews();

    ShowInfoFmt("refresh marker {}", 1);

    bahamut::common::ShutdownLog();
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    ResetSettingsMap();
    bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);

    const std::string content = ReadFile(path);
    const std::string line    = FindLineContaining(content, "refresh marker 1");

    BAHAMUT_REQUIRE(!line.empty(), "the marker line should appear in the log file");

    bool parsedAsJson = true;
    try
    {
        static_cast<void>(nlohmann::json::parse(line));
    }
    catch (const std::exception&)
    {
        parsedAsJson = false;
    }

    BAHAMUT_REQUIRE(parsedAsJson, "the marker line should parse as JSON after the hot reload, proving "
                                  "RefreshProcessSettingsViews re-applied SetPattern");
}

} // namespace

TEST_CASE("Force cast defaults and populates from the Map domain", "[map][map-settings]")
{
    ResetSettingsMap();

    {
        const bahamut::map::MapSettings defaults =
            bahamut::map::LoadMapSettingsFromProcessSettings();
        BAHAMUT_REQUIRE(defaults.forceCastOverrideMs == 0U, "force-cast override should default to disabled");
        BAHAMUT_REQUIRE(defaults.forceCastMult == 1.0, "force-cast multiplier should default to the retail baseline");
    }

    bahamut::settings::Set("main.FORCE_CAST_OVERRIDE_MS", 500.0);
    bahamut::settings::Set("main.FORCE_CAST_MULT", 0.5);

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.forceCastOverrideMs == 500U, "FORCE_CAST_OVERRIDE_MS should load");
    BAHAMUT_REQUIRE(settings.forceCastMult == 0.5, "FORCE_CAST_MULT should load");
}

TEST_CASE("Magic output multiplier takes its defaults", "[map][map-settings]")
{
    ResetSettingsMap();

    const bahamut::map::MapSettings settings = bahamut::map::LoadMapSettingsFromProcessSettings();

    BAHAMUT_REQUIRE((settings.whmMagicDamageMult == 1.0 && settings.blmMagicDamageMult == 1.0), "job magic damage mults should default to the retail baseline");
    BAHAMUT_REQUIRE(settings.whmHealingMult == 1.0, "WHM healing mult should default to 1.0");
    BAHAMUT_REQUIRE((settings.mobMagicDamageMult == 1.0 && settings.nmMagicDamageMult == 1.0), "mob magic damage mults should default to 1.0");
    BAHAMUT_REQUIRE((settings.mobHealingMult == 1.0 && settings.nmHealingMult == 1.0), "mob healing mults should default to 1.0");
}

TEST_CASE("Player speed settings validate each independent scalar", "[map][settings][player-speed][map-settings]")
{
    using namespace bahamut::map;
    ResetSettingsMap();
    const auto absent = LoadMapSettingsFromProcessSettings();
    CHECK(absent.baseSpeed == 50.0);
    CHECK(absent.mountSpeed == 90.0);

    for (const double value : { 0.0, 12.5, 255.0 })
    {
        CAPTURE(value);
        bahamut::settings::Set("main.BASE_SPEED", value);
        bahamut::settings::Set("main.MOUNT_SPEED", 120.0);
        const auto foot = LoadMapSettingsFromProcessSettings();
        CHECK(foot.baseSpeed == value);
        CHECK(foot.mountSpeed == 120.0);
        bahamut::settings::Set("main.BASE_SPEED", 75.0);
        bahamut::settings::Set("main.MOUNT_SPEED", value);
        const auto mount = LoadMapSettingsFromProcessSettings();
        CHECK(mount.baseSpeed == 75.0);
        CHECK(mount.mountSpeed == value);
    }

    for (const bahamut::settings::SettingsVariant& invalid : {
             bahamut::settings::SettingsVariant{ true },
             bahamut::settings::SettingsVariant{ std::string("100") },
             bahamut::settings::SettingsVariant{ -1.0 },
             bahamut::settings::SettingsVariant{ 256.0 },
             bahamut::settings::SettingsVariant{ std::numeric_limits<double>::infinity() },
             bahamut::settings::SettingsVariant{ std::numeric_limits<double>::quiet_NaN() } })
    {
        bahamut::settings::Set("main.BASE_SPEED", invalid);
        bahamut::settings::Set("main.MOUNT_SPEED", 120.0);
        const auto foot = LoadMapSettingsFromProcessSettings();
        CHECK(foot.baseSpeed == 50.0);
        CHECK(foot.mountSpeed == 120.0);
        bahamut::settings::Set("main.BASE_SPEED", 75.0);
        bahamut::settings::Set("main.MOUNT_SPEED", invalid);
        const auto mount = LoadMapSettingsFromProcessSettings();
        CHECK(mount.baseSpeed == 75.0);
        CHECK(mount.mountSpeed == 90.0);
    }
}

TEST_CASE("Weekly reset offset setting defaults to Central standard time", "[map][map-settings]")
{
    using namespace bahamut::map;
    ResetSettingsMap();
    CHECK(LoadMapSettingsFromProcessSettings().weeklyResetUtcOffsetSeconds == -6 * 60 * 60);
    bahamut::settings::Set("main.WEEKLY_RESET_UTC_OFFSET_MINUTES", 60.0);
    CHECK(LoadMapSettingsFromProcessSettings().weeklyResetUtcOffsetSeconds == 3600);
    bahamut::settings::Set("main.WEEKLY_RESET_UTC_OFFSET_MINUTES", 841.0);
    CHECK_THROWS(LoadMapSettingsFromProcessSettings());
    ResetSettingsMap();
}

TEST_CASE("Guildleve phase setting validates minutes and remains fixed during refresh", "[map][map-settings]")
{
    using namespace bahamut::map;
    const MapSettings previous = ActiveMapSettings();
    ResetSettingsMap();
    CHECK(LoadMapSettingsFromProcessSettings().guildleveResetUtcOffsetSeconds == 0);
    for (double minutes : { -720.0, -300.0, 0.0, 540.0, 840.0 })
    {
        bahamut::settings::Set("main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES", minutes);
        CHECK(LoadMapSettingsFromProcessSettings().guildleveResetUtcOffsetSeconds == static_cast<std::int32_t>(minutes) * 60);
    }
    for (double invalid : { -721.0, 841.0, 1.5, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() })
    {
        bahamut::settings::Set("main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES", invalid);
        CHECK_THROWS_WITH(LoadMapSettingsFromProcessSettings(), "main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES must be a finite integer from -720 through 840");
    }
    bahamut::settings::Set("main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES", std::string("540"));
    CHECK_THROWS(LoadMapSettingsFromProcessSettings());
    bahamut::settings::Set("main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES", true);
    CHECK_THROWS(LoadMapSettingsFromProcessSettings());
    MapSettings started;
    started.guildleveResetUtcOffsetSeconds = 540 * 60;
    SetActiveMapSettings(started);
    bahamut::settings::Set("main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES", -300.0);
    bahamut::settings::Set("main.TELEPORT_ANIMA_REQUIRED", false);
    RefreshProcessSettingsViews();
    CHECK(ActiveMapSettings().guildleveResetUtcOffsetSeconds == 540 * 60);
    CHECK_FALSE(ActiveMapSettings().teleportAnimaRequired);
    SetActiveMapSettings(previous);
    ResetSettingsMap();
}

TEST_CASE("Local Guildleve appraisal multiplier validates and hot reloads", "[map][guildleve][map-settings]")
{
    using namespace bahamut::map;
    const auto previous = ActiveMapSettings();
    ResetSettingsMap();
    CHECK(LoadMapSettingsFromProcessSettings().localGuildleveAppraisalMult == 1.0);
    for (double value : { 0.0, 0.5, 1.0, 2.0 })
    {
        bahamut::settings::Set("main.LOCAL_GUILDLEVE_APPRAISAL_MULT", value);
        RefreshProcessSettingsViews();
        CHECK(ActiveMapSettings().localGuildleveAppraisalMult == value);
    }
    for (double value : { -0.5, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() })
    {
        bahamut::settings::Set("main.LOCAL_GUILDLEVE_APPRAISAL_MULT", value);
        CHECK_THROWS(LoadMapSettingsFromProcessSettings());
    }
    bahamut::settings::Set("main.LOCAL_GUILDLEVE_APPRAISAL_MULT", std::string("1.0"));
    CHECK_THROWS(LoadMapSettingsFromProcessSettings());
    SetActiveMapSettings(previous);
    ResetSettingsMap();
}

TEST_CASE("All Saints' Wake setting validates and rejects bad reloads", "[map][settings][asw][map-settings]")
{
    using namespace bahamut::map;
    const auto previous = ActiveMapSettings();
    ResetSettingsMap();
    CHECK(LoadMapSettingsFromProcessSettings().allSaintsWake == AllSaintsWakeMode::Auto);
    for (const auto mode : { AllSaintsWakeMode::Auto, AllSaintsWakeMode::On, AllSaintsWakeMode::Off })
    {
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string(AllSaintsWakeModeName(mode)));
        CHECK(LoadMapSettingsFromProcessSettings().allSaintsWake == mode);
        RefreshProcessSettingsViews();
        CHECK(ActiveMapSettings().allSaintsWake == mode);
    }
    for (const bahamut::settings::SettingsVariant& invalid : {
             bahamut::settings::SettingsVariant{ std::string("ON") },
             bahamut::settings::SettingsVariant{ std::string("") },
             bahamut::settings::SettingsVariant{ std::string("yes") },
             bahamut::settings::SettingsVariant{ true },
             bahamut::settings::SettingsVariant{ 1.0 } })
    {
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", invalid);
        CHECK_THROWS_WITH(LoadMapSettingsFromProcessSettings(), "main.ALL_SAINTS_WAKE must be auto, on, or off");
        CHECK_THROWS_WITH(RefreshProcessSettingsViews(), "main.ALL_SAINTS_WAKE must be auto, on, or off");
        CHECK(ActiveMapSettings().allSaintsWake == AllSaintsWakeMode::Off);
    }
    SetActiveMapSettings(previous);
    ResetSettingsMap();
}

TEST_CASE("Typed Map settings reload rejection returns failure and a later edit succeeds", "[map][settings][asw][map-settings]")
{
    using namespace bahamut::map;
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("map_settings_tests", "TypedReloadRejection");

    std::error_code errorCode;
    const fs::path  root        = tempDirectory.Path() / "repo";
    const fs::path  scriptsRoot = root / "scripts";
    fs::remove_all(root, errorCode);
    fs::create_directories(scriptsRoot / "enum", errorCode);
    fs::create_directories(root / "settings" / "default", errorCode);

    const fs::path settingsFile = root / "settings" / "default" / "main.lua";
    const auto     writeMain    = [&](std::string_view allSaintsWake, std::string_view anima)
    {
        std::ofstream out(settingsFile, std::ios::binary | std::ios::trunc);
        out << "bahamut = bahamut or {}\n"
               "bahamut.settings = bahamut.settings or {}\n"
               "bahamut.settings.main = {\n"
               "    ALL_SAINTS_WAKE = '"
            << allSaintsWake << "',\n    TELEPORT_ANIMA_REQUIRED = " << anima << ",\n}\n";
    };

    const MapSettings previous = ActiveMapSettings();
    writeMain("auto", "false");
    bahamut::settings::Init(root);

    bahamut::lua::LuaHost host(scriptsRoot);
    bahamut::settings::Publish(host.RawState());
    RefreshProcessSettingsViews();
    REQUIRE(ActiveMapSettings().allSaintsWake == AllSaintsWakeMode::Auto);
    REQUIRE_FALSE(ActiveMapSettings().teleportAnimaRequired);

    sol::state_view(host.RawState()).script("function typedReloadWait(seconds) return coroutine.yield('_WAIT_TIME', seconds) end");
    const std::array<bahamut::lua::LuaCallbackArgument, 1> waitArguments = { bahamut::lua::LuaCallbackArgument::Number(1.0) };
    const auto                                             parked        = host.StartGlobalCoroutine("typedReloadWait", waitArguments);
    REQUIRE(parked.Succeeded());
    REQUIRE(parked.coroutineId != 0);

    bahamut::lua::LuaReloader           reloader(host, scriptsRoot, nullptr, &RefreshProcessSettingsViews);
    const bahamut::lua::FileChangeEvent event{ settingsFile, bahamut::lua::FileChangeKind::Modified };

    writeMain("invalid", "true");
    bahamut::lua::LuaReloadResult rejected;
    CHECK_NOTHROW(rejected = reloader.ReloadFile(event));
    CHECK(rejected.action == bahamut::lua::LuaReloadAction::Failed);
    CHECK(rejected.detail == "main.ALL_SAINTS_WAKE must be auto, on, or off");
    CHECK(ActiveMapSettings().allSaintsWake == AllSaintsWakeMode::Auto);
    CHECK_FALSE(ActiveMapSettings().teleportAnimaRequired);
    CHECK(host.HasCoroutine(parked.coroutineId));

    writeMain("on", "true");
    bahamut::lua::LuaReloadResult accepted;
    CHECK_NOTHROW(accepted = reloader.ReloadFile(event));
    CHECK(accepted.action == bahamut::lua::LuaReloadAction::Reloaded);
    CHECK(ActiveMapSettings().allSaintsWake == AllSaintsWakeMode::On);
    CHECK(ActiveMapSettings().teleportAnimaRequired);
    CHECK(host.HasCoroutine(parked.coroutineId));

    static_cast<void>(host.ReleaseCoroutine(parked.coroutineId));
    SetActiveMapSettings(previous);
    ResetSettingsMap();
}
