#pragma once

#include <string_view>

namespace httplib
{

class Server;

}

namespace bahamut::auth::endpoints
{

inline constexpr std::string_view kSessionCurrentPath = "/api/v1/sessions/current";

// GET /api/v1/sessions/current validates the session token in the
// `Authorization: Bearer <token>` header:
//   200 {"valid":true}  - the session exists and has not expired
//   401 {"valid":false} - no/expired/unknown session (e.g. the DB was wiped)
//   503 {"valid":false} - the lookup query failed (transient backend error)
// The launcher uses this to decide whether a locally-retained login should
// stay logged in or fall back to the login screen.
void RegisterSessionCurrent(httplib::Server& server);

} // namespace bahamut::auth::endpoints
