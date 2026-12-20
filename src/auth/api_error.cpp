#include "auth/api_error.h"

#include "auth/json_io.h"

#include <httplib.h>

#include <chrono>
#include <string>

namespace bahamut::auth
{

std::string_view ErrorCodeToWire(ErrorCode code)
{
    switch (code)
    {
        case ErrorCode::ValidationError:
            return "validation_error";
        case ErrorCode::UsernameTaken:
            return "username_taken";
        case ErrorCode::InvalidCredentials:
            return "invalid_credentials";
        case ErrorCode::Forbidden:
            return "forbidden";
        case ErrorCode::RateLimited:
            return "rate_limited";
        case ErrorCode::ServerError:
            return "server_error";
    }
    return "server_error";
}

std::string FormatRetryAfter(std::chrono::seconds retry)
{
    return std::to_string(retry.count());
}

void WriteErrorEnvelope(
    httplib::Response& response,
    ErrorCode          code,
    std::string        message,
    int                httpStatus,
    std::string_view   retryAfter)
{
    std::string body;
    body.reserve(64 + message.size());
    body.append("{\"error\":{\"code\":\"");
    body.append(ErrorCodeToWire(code));
    body.append("\",\"message\":");
    body.append(json::EncodeJsonString(message));
    body.append("}}");

    response.status = httpStatus;
    response.set_content(body, "application/json");

    if (!retryAfter.empty())
    {
        response.set_header("Retry-After", std::string(retryAfter));
    }
}

} // namespace bahamut::auth
