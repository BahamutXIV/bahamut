#pragma once

#include <string_view>

namespace httplib
{

class Server;

}

namespace bahamut::auth
{

class LockoutTracker;

}

namespace bahamut::auth::endpoints
{

inline constexpr std::string_view kAdminResetLockoutPath = "/api/v1/admin/reset-lockout";

[[nodiscard]] bool IsLoopbackRemoteAddr(std::string_view remoteAddr);

void RegisterAdminResetLockout(
    httplib::Server& server,
    LockoutTracker&  lockoutTracker);

} // namespace bahamut::auth::endpoints
