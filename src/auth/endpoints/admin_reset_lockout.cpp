#include "auth/endpoints/admin_reset_lockout.h"

#include "auth/api_error.h"
#include "auth/json_io.h"
#include "auth/lockout_tracker.h"

#include <httplib.h>

#include <optional>
#include <string>
#include <string_view>

namespace bahamut::auth::endpoints
{

// This admin endpoint has no auth token; its trust boundary is the auth
// server binding to a loopback interface (auth_engine bindHost defaults to
// 127.0.0.1), so request.remote_addr is the real peer socket address and not
// a client-supplied, spoofable forwarding header. If the server is ever bound
// to a non-loopback interface, or fronted by a proxy that rewrites the peer
// address, this gate must be replaced by a constant-time admin token.
bool IsLoopbackRemoteAddr(std::string_view remoteAddr)
{
    return remoteAddr == "127.0.0.1" || remoteAddr == "::1";
}

namespace
{

void HandleResetLockout(
    const httplib::Request& request,
    httplib::Response&      response,
    LockoutTracker&         lockoutTracker)
{
    if (!IsLoopbackRemoteAddr(request.remote_addr))
    {
        WriteErrorEnvelope(
            response,
            ErrorCode::Forbidden,
            "admin endpoint is loopback-only",
            403);
        return;
    }

    std::optional<common::Json> parsed = json::ParseFlatObject(request.body);
    if (!parsed.has_value())
    {
        WriteErrorEnvelope(
            response,
            ErrorCode::ValidationError,
            "request body must be a JSON object with username",
            400);
        return;
    }

    const std::string* usernameField = json::FindStringField(*parsed, "username");
    if (usernameField == nullptr)
    {
        WriteErrorEnvelope(
            response,
            ErrorCode::ValidationError,
            "username is required and must be a string",
            400);
        return;
    }

    lockoutTracker.Reset(*usernameField);

    std::string body;
    body.append("{\"status\":\"ok\",\"username\":");
    body.append(json::EncodeJsonString(*usernameField));
    body.append("}");

    response.status = 200;
    response.set_content(body, "application/json");
}

} // namespace

void RegisterAdminResetLockout(
    httplib::Server& server,
    LockoutTracker&  lockoutTracker)
{
    server.Post(
        std::string(kAdminResetLockoutPath),
        [&lockoutTracker](const httplib::Request& request, httplib::Response& response)
        {
            HandleResetLockout(request, response, lockoutTracker);
        });
}

} // namespace bahamut::auth::endpoints
