#pragma once

#include <string_view>

namespace httplib
{

class Server;

}

namespace bahamut::auth::endpoints
{

inline constexpr std::string_view kHealthzPath         = "/healthz";
inline constexpr std::string_view kHealthzResponseBody = "{\"status\":\"ok\"}";
inline constexpr std::string_view kHealthzContentType  = "application/json";

void RegisterHealthz(httplib::Server& server);

} // namespace bahamut::auth::endpoints
