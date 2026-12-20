#pragma once

#include <cstdint>

namespace bahamut::auth
{

inline constexpr char kAccountCreationKey[]          = "ACCOUNT_CREATION";
inline constexpr char kPerIpRegisterHourKey[]        = "PER_IP_REGISTER_HOUR";
inline constexpr char kPerIpLoginMinuteKey[]         = "PER_IP_LOGIN_MINUTE";
inline constexpr char kPerUsernameFailThresholdKey[] = "PER_USERNAME_FAIL_THRESHOLD";
inline constexpr char kPerUsernameFailWindowMinKey[] = "PER_USERNAME_FAIL_WINDOW_MIN";
inline constexpr char kLockoutWindowMinKey[]         = "LOCKOUT_WINDOW_MIN";
inline constexpr char kLogUserIpKey[]                = "LOG_USER_IP";

struct LoginSettings
{
    bool          accountCreation          = true;
    std::uint32_t perIpRegisterHour        = 5;
    std::uint32_t perIpLoginMinute         = 10;
    std::uint32_t perUsernameFailThreshold = 5;
    std::uint32_t perUsernameFailWindowMin = 15;
    std::uint32_t lockoutWindowMin         = 15;
    bool          logUserIp                = false;
};

// Reads each field from the process settings map (populated by
// bahamut::settings::Init() at Application boot) under the "auth." domain,
// falling back to the struct's built-in default for any key absent from the
// map. A plain read with no file or error handling of its own.
[[nodiscard]] LoginSettings LoadLoginSettingsFromProcessSettings();

} // namespace bahamut::auth
