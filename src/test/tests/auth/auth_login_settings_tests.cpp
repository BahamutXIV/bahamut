#include <catch2/catch_test_macros.hpp>

#include "auth/auth_login_settings.h"
#include "harness/require.h"
#include "harness/temp_directory.h"
#include "settings.h"

#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <tuple>

namespace
{
namespace fs = std::filesystem;

void ResetSettingsMap(const fs::path& root)
{
    std::error_code errorCode;
    fs::create_directories(root / "settings" / "default", errorCode);
    bahamut::settings::Init(root);
}

TEST_CASE("Auth login settings keep defaults when no login domain is present", "[auth][auth-login-settings]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_auth_login_settings_tests", "TestDefaultsWhenNoLoginDomainPresent");
    ResetSettingsMap(tempDirectory.Path());

    const bahamut::auth::LoginSettings settings = bahamut::auth::LoadLoginSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.accountCreation == true, "accountCreation should keep its built-in default");
    BAHAMUT_REQUIRE(settings.perIpRegisterHour == 5, "perIpRegisterHour should keep its built-in default");
    BAHAMUT_REQUIRE(settings.perIpLoginMinute == 10, "perIpLoginMinute should keep its built-in default");
    BAHAMUT_REQUIRE(settings.perUsernameFailThreshold == 5, "perUsernameFailThreshold should keep its built-in default");
    BAHAMUT_REQUIRE(settings.perUsernameFailWindowMin == 15, "perUsernameFailWindowMin should keep its built-in default");
    BAHAMUT_REQUIRE(settings.lockoutWindowMin == 15, "lockoutWindowMin should keep its built-in default");
    BAHAMUT_REQUIRE(settings.logUserIp == false, "logUserIp should keep its built-in default");
}

TEST_CASE("Auth login settings read bool fields from the map", "[auth][auth-login-settings]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_auth_login_settings_tests", "TestBoolFieldsPopulatedFromMap");
    ResetSettingsMap(tempDirectory.Path());
    bahamut::settings::Set("auth.ACCOUNT_CREATION", false);
    bahamut::settings::Set("auth.LOG_USER_IP", true);

    const bahamut::auth::LoginSettings settings = bahamut::auth::LoadLoginSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(!settings.accountCreation, "ACCOUNT_CREATION = false should disable accountCreation");
    BAHAMUT_REQUIRE(settings.logUserIp, "LOG_USER_IP = true should enable logUserIp");
}

TEST_CASE("Auth login settings read number fields from the map", "[auth][auth-login-settings]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_auth_login_settings_tests", "TestNumberFieldsPopulatedFromMap");
    ResetSettingsMap(tempDirectory.Path());
    bahamut::settings::Set("auth.PER_IP_REGISTER_HOUR", 9.0);
    bahamut::settings::Set("auth.PER_IP_LOGIN_MINUTE", 11.0);
    bahamut::settings::Set("auth.PER_USERNAME_FAIL_THRESHOLD", 3.0);
    bahamut::settings::Set("auth.PER_USERNAME_FAIL_WINDOW_MIN", 12.0);
    bahamut::settings::Set("auth.LOCKOUT_WINDOW_MIN", 20.0);

    const bahamut::auth::LoginSettings settings = bahamut::auth::LoadLoginSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.perIpRegisterHour == 9, "PER_IP_REGISTER_HOUR should read via settings::Get<std::uint32_t>");
    BAHAMUT_REQUIRE(settings.perIpLoginMinute == 11, "PER_IP_LOGIN_MINUTE should read via settings::Get<std::uint32_t>");
    BAHAMUT_REQUIRE(settings.perUsernameFailThreshold == 3, "PER_USERNAME_FAIL_THRESHOLD should read via settings::Get<std::uint32_t>");
    BAHAMUT_REQUIRE(settings.perUsernameFailWindowMin == 12, "PER_USERNAME_FAIL_WINDOW_MIN should read via settings::Get<std::uint32_t>");
    BAHAMUT_REQUIRE(settings.lockoutWindowMin == 20, "LOCKOUT_WINDOW_MIN should read via settings::Get<std::uint32_t>");
}

TEST_CASE("Auth login settings keep the default for each absent key", "[auth][auth-login-settings]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_auth_login_settings_tests", "TestAbsentKeyKeepsDefaultPerField");
    ResetSettingsMap(tempDirectory.Path());
    bahamut::settings::Set("auth.PER_IP_LOGIN_MINUTE", 42.0);

    const bahamut::auth::LoginSettings settings = bahamut::auth::LoadLoginSettingsFromProcessSettings();

    BAHAMUT_REQUIRE(settings.perIpLoginMinute == 42, "the present PER_IP_LOGIN_MINUTE key should be read");
    BAHAMUT_REQUIRE(settings.accountCreation == true, "absent ACCOUNT_CREATION should keep its default");
    BAHAMUT_REQUIRE(settings.perIpRegisterHour == 5, "absent PER_IP_REGISTER_HOUR should keep its default");
    BAHAMUT_REQUIRE(settings.perUsernameFailThreshold == 5, "absent PER_USERNAME_FAIL_THRESHOLD should keep its default");
    BAHAMUT_REQUIRE(settings.lockoutWindowMin == 15, "absent LOCKOUT_WINDOW_MIN should keep its default");
    BAHAMUT_REQUIRE(settings.logUserIp == false, "absent LOG_USER_IP should keep its default");
}

TEST_CASE("Auth login settings throw on a zero number field", "[auth][auth-login-settings]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_auth_login_settings_tests", "TestZeroNumberFieldThrows");
    ResetSettingsMap(tempDirectory.Path());
    bahamut::settings::Set("auth.PER_IP_LOGIN_MINUTE", 0.0);

    bool threw = false;
    try
    {
        std::ignore = bahamut::auth::LoadLoginSettingsFromProcessSettings();
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }

    BAHAMUT_REQUIRE(threw, "a configured 0 for PER_IP_LOGIN_MINUTE should throw rather than boot");
}

} // namespace
