#include "auth/endpoints/healthz.h"

#include <httplib.h>

#include <string>

namespace bahamut::auth::endpoints
{

void RegisterHealthz(httplib::Server& server)
{
    server.Get(
        std::string(kHealthzPath),
        [](const httplib::Request&, httplib::Response& response)
        {
            response.status = 200;
            response.set_content(
                std::string(kHealthzResponseBody),
                std::string(kHealthzContentType));
        });
}

} // namespace bahamut::auth::endpoints
