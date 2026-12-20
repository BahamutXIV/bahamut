#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include "env.h"
#include "harness/require.h"
#include "map_settings.h"
#include "settings.h"

#include <sol/sol.hpp>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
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
    fs::path        root = fs::temp_directory_path() / "bahamut_settings_tests" / std::string(caseName);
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

TEST_CASE("Settings defaults load", "[common][settings]")
{
    const fs::path root = FixtureRoot("defaults_load");
    WriteFile(
        root / "settings" / "default" / "example.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.example = { NAME = 'default-name', PORT = 100, ENABLED = true }\n");

    bahamut::settings::Init(root);

    BAHAMUT_REQUIRE(bahamut::settings::Get<std::string>("example.NAME") == "default-name", "Get<std::string> should read the default file's string value");
    BAHAMUT_REQUIRE(bahamut::settings::Get<double>("example.PORT") == 100.0, "Get<double> should read the default file's numeric value");
    BAHAMUT_REQUIRE(bahamut::settings::Get<bool>("example.ENABLED") == true, "Get<bool> should read the default file's boolean value");
}

TEST_CASE("Settings user override wins over the default", "[common][settings]")
{
    const fs::path root = FixtureRoot("user_override");
    WriteFile(
        root / "settings" / "default" / "override_example.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.override_example = { NAME = 'default-name', PORT = 100, ENABLED = false }\n");
    WriteFile(
        root / "settings" / "override_example.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.override_example = { NAME = 'user-name' }\n");

    bahamut::settings::Init(root);

    BAHAMUT_REQUIRE(bahamut::settings::Get<std::string>("override_example.NAME") == "user-name", "the user settings file should win over the default for the key it sets");
    BAHAMUT_REQUIRE(bahamut::settings::Get<double>("override_example.PORT") == 100.0, "a key the user file does not set should keep its default value");
    BAHAMUT_REQUIRE(bahamut::settings::Get<bool>("override_example.ENABLED") == false, "a key the user file does not set should keep its default value");
}

TEST_CASE("Settings generic environment override wins over the user file", "[common][settings]")
{
    const fs::path root = FixtureRoot("env_generic");
    WriteFile(
        root / "settings" / "default" / "env_example.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.env_example = { RATIO = 1.0, HOST = 'default.host' }\n");
    WriteFile(
        root / "settings" / "env_example.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.env_example.RATIO = 1.0\n"
        "bahamut.settings.env_example.HOST = 'user.host'\n");

    ScopedEnvVar ratioGuard("BAHAMUT_ENV_EXAMPLE_RATIO", "1.5");
    ScopedEnvVar hostGuard("BAHAMUT_ENV_EXAMPLE_HOST", "127.0.0.1");

    bahamut::settings::Init(root);

    BAHAMUT_REQUIRE(bahamut::settings::Get<double>("env_example.RATIO") == 1.5, "a fully-numeric env override should win over the user file and store as a double");
    BAHAMUT_REQUIRE(bahamut::settings::Get<std::string>("env_example.HOST") == "127.0.0.1", "a non-numeric env override should win over the user file and stay a string");
}

TEST_CASE("Settings canonical SQL host name wins and the legacy alias is ignored", "[common][settings]")
{
    const fs::path root = FixtureRoot("canonical_sql_host");
    WriteFile(
        root / "settings/default/network.lua",
        "bahamut = { settings = { network = { SQL_HOST = 'default.host' } } }\n");
    ScopedEnvVar canonical("BAHAMUT_NETWORK_SQL_HOST", nullptr);
    ScopedEnvVar legacy("BAHAMUT_DB_HOST", "legacy.host");

    bahamut::settings::Init(root);
    BAHAMUT_REQUIRE(bahamut::settings::Get<std::string>("network.SQL_HOST") == "default.host", "an old SQL name must not override the default");
    WriteFile(root / "settings/network.lua", "bahamut.settings.network.SQL_HOST = 'local.host'\n");
    bahamut::settings::Init(root);
    BAHAMUT_REQUIRE(bahamut::settings::Get<std::string>("network.SQL_HOST") == "local.host", "an old SQL name must not override local settings");
    ScopedEnvVar canonicalHost("BAHAMUT_NETWORK_SQL_HOST", " 00123 ");
    bahamut::settings::Init(root);
    BAHAMUT_REQUIRE(bahamut::settings::Get<std::string>("network.SQL_HOST") == " 00123 ", "the canonical SQL name must preserve bytes and override local settings");
}

TEST_CASE("Settings convert held values to bool int and string by their rules", "[common][settings]")
{
    const fs::path root = FixtureRoot("conversion");
    WriteFile(
        root / "settings" / "default" / "conv.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.conv = {\n"
        "    FALSE_STRING = 'false',\n"
        "    ZERO_STRING = '0',\n"
        "    OTHER_STRING = 'yes',\n"
        "    NUM = 7.0,\n"
        "    FLAG = true,\n"
        "}\n");

    bahamut::settings::Init(root);

    BAHAMUT_REQUIRE(bahamut::settings::Get<bool>("conv.FALSE_STRING") == false, "the string \"false\" should convert to bool false");
    BAHAMUT_REQUIRE(bahamut::settings::Get<bool>("conv.ZERO_STRING") == false, "the string \"0\" should convert to bool false");
    BAHAMUT_REQUIRE(bahamut::settings::Get<bool>("conv.OTHER_STRING") == true, "a nonempty, non-\"false\", non-\"0\" string should convert to bool true");
    BAHAMUT_REQUIRE(bahamut::settings::Get<int>("conv.NUM") == 7, "a held double should convert to int via static_cast");
    BAHAMUT_REQUIRE(bahamut::settings::Get<std::string>("conv.FLAG") == "true", "a held bool should convert to the string \"true\"");
}

TEST_CASE("Settings out-of-range numeric reads fall back", "[common][settings]")
{
    const fs::path root = FixtureRoot("numeric-range");
    WriteFile(
        root / "settings" / "default" / "range.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.range = {\n"
        "    HUGE = 1e30,\n"
        "    NEGATIVE = -5.0,\n"
        "    INFINITE = math.huge,\n"
        "    NOT_A_NUMBER = 0 / 0,\n"
        "    ORDINARY = 7.0,\n"
        "}\n");

    std::optional<std::runtime_error> exception;
    try
    {
        bahamut::settings::Init(root);
    }
    catch (const std::exception& ex)
    {
        exception.emplace(ex.what());
    }
    if (!exception)
    {
        BAHAMUT_REQUIRE(bahamut::settings::Get<int>("range.HUGE") == 0, "a double past int range should fall back to the default");
        BAHAMUT_REQUIRE(bahamut::settings::Get<std::uint32_t>("range.NEGATIVE") == 0u, "a negative double read as unsigned should fall back to the default");
        BAHAMUT_REQUIRE(bahamut::settings::Get<int>("range.INFINITE") == 0, "an infinite double should fall back to the default");
        BAHAMUT_REQUIRE(bahamut::settings::Get<int>("range.NOT_A_NUMBER") == 0, "a NaN double should fall back to the default");
        BAHAMUT_REQUIRE(bahamut::settings::Get<int>("range.ORDINARY") == 7, "an in-range double should still convert normally");
        BAHAMUT_REQUIRE(bahamut::settings::Get<double>("range.HUGE") == 1e30, "a floating read should keep the value the range check rejects for integrals");
    }
    if (exception)
    {
        const std::exception& ex = *exception;
        BAHAMUT_REQUIRE(false, std::string("an out-of-range numeric read must not throw: ") + ex.what());
    }
}

TEST_CASE("Settings missing key returns the default", "[common][settings]")
{
    bool        missingBool   = true;
    double      missingDouble = -1.0;
    std::string missingString = "not-empty";

    std::optional<std::runtime_error> exception;
    try
    {
        missingBool   = bahamut::settings::Get<bool>("settings_tests_missing.NOPE");
        missingDouble = bahamut::settings::Get<double>("settings_tests_missing.NOPE");
        missingString = bahamut::settings::Get<std::string>("settings_tests_missing.NOPE");
    }
    catch (const std::exception& ex)
    {
        exception.emplace(ex.what());
    }
    if (exception)
    {
        const std::exception& ex = *exception;
        BAHAMUT_REQUIRE(false, std::string("Get<T> on a missing key must not throw: ") + ex.what());
    }

    BAHAMUT_REQUIRE(missingBool == false, "a missing bool key should return T{} (false)");
    BAHAMUT_REQUIRE(missingDouble == 0.0, "a missing double key should return T{} (0.0)");
    BAHAMUT_REQUIRE(missingString.empty(), "a missing string key should return T{} (empty)");
}

TEST_CASE("Settings set then get invalidates the cache", "[common][settings]")
{
    const fs::path root = FixtureRoot("mutate");
    WriteFile(
        root / "settings" / "default" / "mutate.lua",
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.mutate = { VALUE = 1.0 }\n");

    bahamut::settings::Init(root);

    const double first = bahamut::settings::Get<double>("mutate.VALUE");

    bahamut::settings::Set("mutate.VALUE", 42.0);

    const double second = bahamut::settings::Get<double>("mutate.VALUE");

    BAHAMUT_REQUIRE(first == 1.0, "the initial cached read should see the fixture value");
    BAHAMUT_REQUIRE(second == 42.0, "a previously cached key must observe Set()'s new value once the generation bumps");
}

TEST_CASE("Settings reinit refreshes values and invalidates the cache", "[common][settings]")
{
    const fs::path root        = FixtureRoot("reinit");
    const fs::path fixtureFile = root / "settings" / "default" / "reinit.lua";

    WriteFile(
        fixtureFile,
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.reinit = { VALUE = 'first' }\n");
    bahamut::settings::Init(root);
    const std::string first = bahamut::settings::Get<std::string>("reinit.VALUE");

    WriteFile(
        fixtureFile,
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.reinit = { VALUE = 'second' }\n");
    bahamut::settings::Init(root);
    const std::string second = bahamut::settings::Get<std::string>("reinit.VALUE");

    BAHAMUT_REQUIRE(first == "first", "the first Init() should read the fixture's original value");
    BAHAMUT_REQUIRE(second == "second", "re-running Init() should pick up the edited fixture file and invalidate the cached read");
}

TEST_CASE("Settings publish mutates the existing table in place", "[common][settings]")
{
    std::optional<std::runtime_error> exception;
    double                            initial              = 0.0;
    double                            throughHeldReference = 0.0;
    sol::state                        luaState;
    sol::table                        holder;
    try
    {
        const fs::path root = FixtureRoot("publish");
        WriteFile(
            root / "settings" / "default" / "publish_example.lua",
            "bahamut = bahamut or {}\n"
            "bahamut.settings = bahamut.settings or {}\n"
            "bahamut.settings.publish_example = { VALUE = 1.0 }\n");

        bahamut::settings::Init(root);

        luaState.open_libraries(sol::lib::base);

        bahamut::settings::Publish(luaState.lua_state());

        initial = luaState["bahamut"]["settings"]["publish_example"]["VALUE"];
    }
    catch (const std::exception& ex)
    {
        exception.emplace(ex.what());
    }
    if (!exception)
    {
        BAHAMUT_REQUIRE(initial == 1.0, "Publish() should write the scraped value onto the given Lua state");
        try
        {
            holder = luaState["bahamut"]["settings"]["publish_example"];

            bahamut::settings::Set("publish_example.VALUE", 2.0);
            bahamut::settings::Publish(luaState.lua_state());

            throughHeldReference = holder["VALUE"];
        }
        catch (const std::exception& ex)
        {
            exception.emplace(ex.what());
        }
        if (!exception)
        {
            BAHAMUT_REQUIRE(throughHeldReference == 2.0, "a Lua reference held before a re-publish must observe the new value through the same table object");
        }
    }
    if (exception)
    {
        const std::exception& ex = *exception;
        BAHAMUT_REQUIRE(false, std::string("TestPublishMutatesExistingTableInPlace threw: ") + ex.what());
    }
}

TEST_CASE("Settings publish retracts a key removed from the settings map", "[common][settings]")
{
    std::optional<std::runtime_error> exception;
    fs::path                          root;
    fs::path                          fixtureFile;
    sol::state                        luaState;
    sol::table                        holder;
    sol::object                       freshDrop;
    sol::object                       heldDrop;
    double                            keepValue = 0.0;
    try
    {
        root        = FixtureRoot("publish_retract");
        fixtureFile = root / "settings" / "default" / "retract_example.lua";
        WriteFile(
            fixtureFile,
            "bahamut = bahamut or {}\n"
            "bahamut.settings = bahamut.settings or {}\n"
            "bahamut.settings.retract_example = { KEEP = 1.0, DROP = 2.0 }\n");

        bahamut::settings::Init(root);

        luaState.open_libraries(sol::lib::base);

        bahamut::settings::Publish(luaState.lua_state());

        holder = luaState["bahamut"]["settings"]["retract_example"];
    }
    catch (const std::exception& ex)
    {
        exception.emplace(ex.what());
    }
    if (!exception)
    {
        BAHAMUT_REQUIRE(holder["DROP"] == 2.0, "the held reference should see the key before it is removed");
        try
        {
            WriteFile(
                fixtureFile,
                "bahamut = bahamut or {}\n"
                "bahamut.settings = bahamut.settings or {}\n"
                "bahamut.settings.retract_example = { KEEP = 1.0 }\n");

            bahamut::settings::Init(root);
            bahamut::settings::Publish(luaState.lua_state());

            freshDrop = luaState["bahamut"]["settings"]["retract_example"]["DROP"];
            heldDrop  = holder["DROP"];
            keepValue = luaState["bahamut"]["settings"]["retract_example"]["KEEP"];
        }
        catch (const std::exception& ex)
        {
            exception.emplace(ex.what());
        }
        if (!exception)
        {
            BAHAMUT_REQUIRE(!freshDrop.valid(), "a fresh lookup of a key removed from settingsMap should read nil");
            BAHAMUT_REQUIRE(!heldDrop.valid(), "the previously held table reference should also read nil for the removed key");
            BAHAMUT_REQUIRE(keepValue == 1.0, "a key still present in settingsMap should keep reading correctly");
        }
    }
    if (exception)
    {
        const std::exception& ex = *exception;
        BAHAMUT_REQUIRE(false, std::string("TestPublishRetractsKeyRemovedFromSettingsMap threw: ") + ex.what());
    }
}

TEST_CASE("Settings malformed file throws", "[common][settings]")
{
    const fs::path root = FixtureRoot("malformed");
    WriteFile(root / "settings" / "default" / "broken.lua", "this is not valid lua @@@ {{{\n");

    bool threw = false;
    try
    {
        bahamut::settings::Init(root);
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }

    BAHAMUT_REQUIRE(threw, "Init() should throw std::runtime_error on a malformed settings file");
}

TEST_CASE("Settings file executes exactly once per init", "[common][settings]")
{
    const fs::path root        = FixtureRoot("execute_once");
    const fs::path fixtureFile = root / "settings" / "default" / "probe.lua";
    WriteFile(
        fixtureFile,
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "_G.__settingsTestProbeCount = (_G.__settingsTestProbeCount or 0) + 1\n"
        "bahamut.settings.probe = { COUNT = _G.__settingsTestProbeCount }\n");

    bahamut::settings::Init(root);
    const double afterFirst = bahamut::settings::Get<double>("probe.COUNT");

    bahamut::settings::Init(root);
    const double afterSecond = bahamut::settings::Get<double>("probe.COUNT");

    BAHAMUT_REQUIRE(afterFirst == 1.0, "the fixture file should execute exactly once on the first Init()");
    BAHAMUT_REQUIRE(afterSecond == 2.0, "the fixture file should execute exactly once more on the second Init(), not twice");
}

TEST_CASE("Settings domain whose file was deleted does not survive reinit", "[common][settings]")
{
    const fs::path root        = FixtureRoot("deleted_domain");
    const fs::path fixtureFile = root / "settings" / "default" / "foo.lua";
    WriteFile(
        fixtureFile,
        "bahamut = bahamut or {}\n"
        "bahamut.settings = bahamut.settings or {}\n"
        "bahamut.settings.deleted_domain_foo = { KEY = 'present' }\n");

    bahamut::settings::Init(root);
    const std::string present = bahamut::settings::Get<std::string>("deleted_domain_foo.KEY");

    std::error_code errorCode;
    fs::remove(fixtureFile, errorCode);

    bahamut::settings::Init(root);
    const std::string afterDelete = bahamut::settings::Get<std::string>("deleted_domain_foo.KEY");

    BAHAMUT_REQUIRE(present == "present", "the fixture domain should be present after the first Init()");
    BAHAMUT_REQUIRE(afterDelete.empty(), "a domain whose file was deleted must not survive a re-init (Init() truly rebuilds from scratch)");
}

} // namespace

TEST_CASE("settings preserve string environment values", "[common][settings]")
{
    const fs::path root = FixtureRoot("env_strings");
    WriteFile(
        root / "settings/default/example.lua",
        "bahamut = { settings = { env_strings = { VALUE = 'default' } } }\n");

    for (const char* raw : { "00123", "+00123", "-00123", "1e3", "false", "0", " true ", " password ", " \t "
#if !defined(_MSC_VER)
                             ,
                             ""
#endif
         })
    {
        ScopedEnvVar guard("BAHAMUT_ENV_STRINGS_VALUE", raw);
        bahamut::settings::Init(root);
        CHECK(bahamut::settings::Get<std::string>("env_strings.VALUE") == raw);

        sol::state lua;
        bahamut::settings::Publish(lua.lua_state());
        const sol::object value = lua["bahamut"]["settings"]["env_strings"]["VALUE"];
        REQUIRE(value.get_type() == sol::type::string);
        CHECK(value.as<std::string>() == raw);
    }
}

TEST_CASE("settings canonical SQL strings ignore aliases", "[common][settings]")
{
    const fs::path root = FixtureRoot("canonical_sql_strings");
    WriteFile(
        root / "settings/default/network.lua",
        "bahamut = { settings = { network = { SQL_LOGIN = 'default-login', "
        "SQL_PASSWORD = 'default-password', SQL_DATABASE = 'default_db' } } }\n");
    ScopedEnvVar login("BAHAMUT_NETWORK_SQL_LOGIN", nullptr);
    ScopedEnvVar password("BAHAMUT_NETWORK_SQL_PASSWORD", nullptr);
    ScopedEnvVar database("BAHAMUT_NETWORK_SQL_DATABASE", nullptr);
    ScopedEnvVar oldLogin("BAHAMUT_DB_USER", "legacy-user");
    ScopedEnvVar oldPassword("BAHAMUT_DB_PASSWORD", "legacy-password");
    ScopedEnvVar oldDatabase("BAHAMUT_DB_NAME", "legacy;invalid");
    bahamut::settings::Init(root);
    CHECK(bahamut::settings::Get<std::string>("network.SQL_LOGIN") == "default-login");
    CHECK(bahamut::settings::Get<std::string>("network.SQL_PASSWORD") == "default-password");
    CHECK(bahamut::settings::Get<std::string>("network.SQL_DATABASE") == "default_db");

    WriteFile(
        root / "settings/network.lua",
        "bahamut.settings.network = { SQL_LOGIN = '00456', "
        "SQL_PASSWORD = ' 00789 ', SQL_DATABASE = 'local_db' }\n");
    bahamut::settings::Init(root);
    CHECK(bahamut::settings::Get<std::string>("network.SQL_LOGIN") == "00456");
    CHECK(bahamut::settings::Get<std::string>("network.SQL_PASSWORD") == " 00789 ");
    CHECK(bahamut::settings::Get<std::string>("network.SQL_DATABASE") == "local_db");
    {
        ScopedEnvVar canonicalLogin("BAHAMUT_NETWORK_SQL_LOGIN", "00123");
        ScopedEnvVar canonicalPassword("BAHAMUT_NETWORK_SQL_PASSWORD", " 00456 ");
        ScopedEnvVar canonicalDatabase("BAHAMUT_NETWORK_SQL_DATABASE", "00123");
        bahamut::settings::Init(root);
        CHECK(bahamut::settings::Get<std::string>("network.SQL_LOGIN") == "00123");
        CHECK(bahamut::settings::Get<std::string>("network.SQL_PASSWORD") == " 00456 ");
        CHECK(bahamut::settings::Get<std::string>("network.SQL_DATABASE") == "00123");
    }

    WriteFile(
        root / "settings/default/zexample.lua",
        "bahamut.settings.env_strings = { VALUE = 123 }\n");
    WriteFile(
        root / "settings/example.lua",
        "bahamut.settings.env_strings = { VALUE = 'local' }\n");
    ScopedEnvVar localType("BAHAMUT_ENV_STRINGS_VALUE", "00123");
    bahamut::settings::Init(root);
    CHECK(bahamut::settings::Get<std::string>("env_strings.VALUE") == "00123");
}

TEST_CASE("speed environment overrides reach their independent range validator", "[common][settings][player-speed]")
{
    const fs::path root = FixtureRoot("player_speed_env");
    WriteFile(root / "settings/default/main.lua",
              "bahamut = { settings = { main = { BASE_SPEED = 50, MOUNT_SPEED = 90 } } }\n");
    for (const char* raw : { "invalid", "nan", "inf", "-1", "256" })
    {
        for (const bool invalidFoot : { true, false })
        {
            CAPTURE(raw, invalidFoot);
            ScopedEnvVar foot("BAHAMUT_MAIN_BASE_SPEED", invalidFoot ? raw : "75");
            ScopedEnvVar mount("BAHAMUT_MAIN_MOUNT_SPEED", invalidFoot ? "120" : raw);
            REQUIRE_NOTHROW(bahamut::settings::Init(root));
            const auto loaded = bahamut::map::LoadMapSettingsFromProcessSettings();
            CHECK(loaded.baseSpeed == (invalidFoot ? 50.0 : 75.0));
            CHECK(loaded.mountSpeed == (invalidFoot ? 120.0 : 90.0));
        }
    }

    struct Valid
    {
        const char* text;
        double      value;
    };

    for (const Valid value : { Valid{ "0", 0.0 }, Valid{ "12.5", 12.5 }, Valid{ "255", 255.0 } })
    {
        CAPTURE(value.text);
        ScopedEnvVar foot("BAHAMUT_MAIN_BASE_SPEED", value.text);
        ScopedEnvVar mount("BAHAMUT_MAIN_MOUNT_SPEED", "120");
        REQUIRE_NOTHROW(bahamut::settings::Init(root));
        const auto loaded = bahamut::map::LoadMapSettingsFromProcessSettings();
        CHECK(loaded.baseSpeed == value.value);
        CHECK(loaded.mountSpeed == 120.0);
    }
}

TEST_CASE("settings numeric environment values parse strictly", "[common][settings]")
{
    const fs::path root = FixtureRoot("env_numbers");
    WriteFile(
        root / "settings/default/example.lua",
        "bahamut = { settings = { env_numbers = { VALUE = 42 } } }\n");
    {
        ScopedEnvVar guard("BAHAMUT_ENV_NUMBERS_VALUE", " 003306 ");
        bahamut::settings::Init(root);
        CHECK(bahamut::settings::Get<std::uint16_t>("env_numbers.VALUE") == 3306);
    }
    {
        ScopedEnvVar guard("BAHAMUT_ENV_NUMBERS_VALUE", "-12.5");
        bahamut::settings::Init(root);
        CHECK(bahamut::settings::Get<double>("env_numbers.VALUE") == -12.5);
    }
    for (const char* raw : { "3306oops", "+3306", "1e999", "nan", "inf", " "
#if !defined(_MSC_VER)
                             ,
                             ""
#endif
         })
    {
        ScopedEnvVar guard("BAHAMUT_ENV_NUMBERS_VALUE", raw);
        REQUIRE_THROWS_WITH(bahamut::settings::Init(root),
                            "settings: invalid numeric environment override for env_numbers.VALUE");
        CHECK(bahamut::settings::Get<double>("env_numbers.VALUE") == -12.5);
    }
}

TEST_CASE("settings boolean aliases retain truth rules", "[common][settings]")
{
    const fs::path root = FixtureRoot("env_booleans");
    WriteFile(
        root / "settings/default/logging.lua",
        "bahamut = { settings = { logging = { LOG_INFO = true } } }\n");
    ScopedEnvVar generic("BAHAMUT_LOGGING_LOG_INFO", "false");
    for (const char* raw : { "false", " 0 ", "0.0", "-0", " "
#if !defined(_MSC_VER)
                             ,
                             ""
#endif
         })
    {
        ScopedEnvVar alias("BAHAMUT_LOG_INFO", raw);
        bahamut::settings::Init(root);
        CHECK_FALSE(bahamut::settings::Get<bool>("logging.LOG_INFO"));
        REQUIRE(std::holds_alternative<bool>(bahamut::settings::settingsMap.at("logging.LOG_INFO")));
    }
    for (const char* raw : { "true", "1", "-1", "yes" })
    {
        ScopedEnvVar alias("BAHAMUT_LOG_INFO", raw);
        bahamut::settings::Init(root);
        CHECK(bahamut::settings::Get<bool>("logging.LOG_INFO"));
        REQUIRE(std::holds_alternative<bool>(bahamut::settings::settingsMap.at("logging.LOG_INFO")));
    }
}

TEST_CASE("settings canonical SQL numbers ignore aliases", "[common][settings]")
{
    const fs::path root = FixtureRoot("canonical_sql_numbers");
    WriteFile(
        root / "settings/default/network.lua",
        "bahamut = { settings = { network = { SQL_PORT = 3306, SQL_QUERY_RETRY_COUNT = 2 } } }\n");
    ScopedEnvVar port("BAHAMUT_NETWORK_SQL_PORT", nullptr);
    ScopedEnvVar retry("BAHAMUT_NETWORK_SQL_QUERY_RETRY_COUNT", nullptr);
    ScopedEnvVar oldPort("BAHAMUT_DB_PORT", "invalid");
    ScopedEnvVar oldRetry("BAHAMUT_DB_QUERY_RETRY_COUNT", "invalid");
    bahamut::settings::Init(root);
    CHECK(bahamut::settings::Get<std::uint16_t>("network.SQL_PORT") == 3306);
    CHECK(bahamut::settings::Get<std::uint16_t>("network.SQL_QUERY_RETRY_COUNT") == 2);

    WriteFile(
        root / "settings/network.lua",
        "bahamut.settings.network = { SQL_PORT = 3307, SQL_QUERY_RETRY_COUNT = 3 }\n");
    bahamut::settings::Init(root);
    CHECK(bahamut::settings::Get<std::uint16_t>("network.SQL_PORT") == 3307);
    CHECK(bahamut::settings::Get<std::uint16_t>("network.SQL_QUERY_RETRY_COUNT") == 3);
    {
        ScopedEnvVar canonicalPort("BAHAMUT_NETWORK_SQL_PORT", " 003308 ");
        ScopedEnvVar canonicalRetry("BAHAMUT_NETWORK_SQL_QUERY_RETRY_COUNT", "0004");
        bahamut::settings::Init(root);
        CHECK(bahamut::settings::Get<std::uint16_t>("network.SQL_PORT") == 3308);
        CHECK(bahamut::settings::Get<std::uint16_t>("network.SQL_QUERY_RETRY_COUNT") == 4);
    }
    {
        ScopedEnvVar canonicalPort("BAHAMUT_NETWORK_SQL_PORT", "3307oops");
        ScopedEnvVar legacyPort("BAHAMUT_DB_PORT", "3307");
        REQUIRE_THROWS_WITH(bahamut::settings::Init(root),
                            "settings: invalid numeric environment override for network.SQL_PORT");
    }
    {
        ScopedEnvVar canonicalRetry("BAHAMUT_NETWORK_SQL_QUERY_RETRY_COUNT", "invalid");
        ScopedEnvVar legacyRetry("BAHAMUT_DB_QUERY_RETRY_COUNT", "4");
        REQUIRE_THROWS_WITH(bahamut::settings::Init(root),
                            "settings: invalid numeric environment override for network.SQL_QUERY_RETRY_COUNT");
    }
}
