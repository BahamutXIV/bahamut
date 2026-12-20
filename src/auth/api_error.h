#pragma once

#include <chrono>
#include <string>
#include <string_view>

namespace httplib
{

struct Response;

}

namespace bahamut::auth
{

enum class ErrorCode
{
    ValidationError,
    UsernameTaken,
    InvalidCredentials,
    Forbidden,
    RateLimited,
    ServerError
};

[[nodiscard]] std::string_view ErrorCodeToWire(ErrorCode code);

// Retry-After header value: whole seconds.
[[nodiscard]] std::string FormatRetryAfter(std::chrono::seconds retry);

void WriteErrorEnvelope(
    httplib::Response& response,
    ErrorCode          code,
    std::string        message,
    int                httpStatus,
    std::string_view   retryAfter = std::string_view{});

} // namespace bahamut::auth
