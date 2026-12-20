#pragma once

#include <chrono>
#include <string>

namespace httplib
{

struct Response;

}

namespace bahamut::auth::endpoints
{

enum class SessionsPostOutcome
{
    RateLimited,
    InvalidRequestBody,
    MissingUsername,
    MissingPassword,
    ServerError,
    TemporarilyUnavailable,
    AccountLocked,
    InvalidCredentials,
    Success,
};

struct SessionsPostResult
{
    SessionsPostOutcome  outcome = SessionsPostOutcome::ServerError;
    std::chrono::seconds retryAfter{};
    std::string          sessionId;
    std::string          username;
    std::string          expiresAt;
};

void WriteSessionsPostResponse(
    httplib::Response&        response,
    const SessionsPostResult& result);

} // namespace bahamut::auth::endpoints
