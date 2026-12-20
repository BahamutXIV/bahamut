#include "auth/auth_login_settings.h"
#include "log/log.h"
#include "settings.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace bahamut::auth
{
namespace
{

[[nodiscard]] std::string AuthKey(std::string_view key)
{
    return "auth." + std::string(key);
}

// Reject zero duration and threshold values so invalid settings fail at boot.
void ReadPositiveU32(std::string_view key, std::uint32_t& target)
{
    const std::string fullKey = AuthKey(key);
    if (!bahamut::settings::Contains(fullKey))
    {
        return;
    }

    const std::uint32_t value = bahamut::settings::Get<std::uint32_t>(fullKey);
    if (value == 0)
    {
        ShowErrorFmt("settings: {} must be a positive integer", fullKey);
        throw std::runtime_error("settings: " + fullKey + " must be a positive integer");
    }

    target = value;
}

} // namespace

LoginSettings LoadLoginSettingsFromProcessSettings()
{
    LoginSettings settings;

    if (bahamut::settings::Contains(AuthKey(kAccountCreationKey)))
    {
        settings.accountCreation = bahamut::settings::Get<bool>(AuthKey(kAccountCreationKey));
    }

    ReadPositiveU32(kPerIpRegisterHourKey, settings.perIpRegisterHour);
    ReadPositiveU32(kPerIpLoginMinuteKey, settings.perIpLoginMinute);
    ReadPositiveU32(kPerUsernameFailThresholdKey, settings.perUsernameFailThreshold);
    ReadPositiveU32(kPerUsernameFailWindowMinKey, settings.perUsernameFailWindowMin);
    ReadPositiveU32(kLockoutWindowMinKey, settings.lockoutWindowMin);

    if (bahamut::settings::Contains(AuthKey(kLogUserIpKey)))
    {
        settings.logUserIp = bahamut::settings::Get<bool>(AuthKey(kLogUserIpKey));
    }

    return settings;
}

} // namespace bahamut::auth
