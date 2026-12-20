#include "auth/endpoints/session_current.h"

#include "auth/account_session.h"

#include <httplib.h>

#include <string>
#include <string_view>

namespace bahamut::auth::endpoints
{
namespace
{

constexpr std::string_view kBearerPrefix = "Bearer ";
constexpr std::string_view kContentType  = "application/json";
constexpr std::string_view kValidBody    = "{\"valid\":true}";
constexpr std::string_view kInvalidBody  = "{\"valid\":false}";

[[nodiscard]] std::string ExtractToken(const httplib::Request& request)
{
    const std::string authorization = request.get_header_value("Authorization");
    if (authorization.size() > kBearerPrefix.size() && authorization.compare(0, kBearerPrefix.size(), kBearerPrefix) == 0)
    {
        return authorization.substr(kBearerPrefix.size());
    }
    return {};
}

} // namespace

void RegisterSessionCurrent(httplib::Server& server)
{
    server.Get(
        std::string(kSessionCurrentPath),
        [](const httplib::Request& request, httplib::Response& response)
        {
            const std::string token = ExtractToken(request);
            if (token.empty())
            {
                response.status = 401;
                response.set_content(std::string(kInvalidBody), std::string(kContentType));
                return;
            }

            const AccountSessionLookupResult lookup = LookupAccountIdFromSession(token);
            if (lookup.Succeeded())
            {
                response.status = 200;
                response.set_content(std::string(kValidBody), std::string(kContentType));
                return;
            }

            // A failed query is a transient backend problem, not proof the
            // session is gone; signal 503 so the launcher does not force a
            // logout. Everything else (not found, expired) is a definitive
            // 401 that the launcher treats as "log back in".
            response.status =
                lookup.error == AccountSessionQueryError::QueryFailed ? 503 : 401;
            response.set_content(std::string(kInvalidBody), std::string(kContentType));
        });
}

} // namespace bahamut::auth::endpoints
