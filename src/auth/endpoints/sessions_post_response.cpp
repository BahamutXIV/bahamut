#include "auth/endpoints/sessions_post_response.h"

#include "auth/api_error.h"
#include "auth/json_io.h"

#include <httplib.h>

#include <string>
#include <string_view>

namespace bahamut::auth::endpoints
{
namespace
{

constexpr std::string_view kInvalidCredentialsMessage = "invalid credentials";

void WriteInvalidCredentials(httplib::Response& response)
{
    WriteErrorEnvelope(
        response,
        ErrorCode::InvalidCredentials,
        std::string(kInvalidCredentialsMessage),
        401);
}

void WriteSuccess(
    httplib::Response&        response,
    const SessionsPostResult& result)
{
    std::string body;
    body.reserve(160);
    body.append("{\"session_id\":");
    body.append(json::EncodeJsonString(result.sessionId));
    body.append(",\"username\":");
    body.append(json::EncodeJsonString(result.username));
    body.append(",\"expires_at\":");
    body.append(json::EncodeJsonString(result.expiresAt));
    body.append("}");

    response.status = 200;
    response.set_content(body, "application/json");
}

} // namespace

void WriteSessionsPostResponse(
    httplib::Response&        response,
    const SessionsPostResult& result)
{
    switch (result.outcome)
    {
        case SessionsPostOutcome::RateLimited:
            WriteErrorEnvelope(
                response,
                ErrorCode::RateLimited,
                "too many login attempts from this address",
                429,
                FormatRetryAfter(result.retryAfter));
            return;
        case SessionsPostOutcome::InvalidRequestBody:
            WriteErrorEnvelope(
                response,
                ErrorCode::ValidationError,
                "request body must be a JSON object with username and password",
                400);
            return;
        case SessionsPostOutcome::MissingUsername:
            WriteErrorEnvelope(
                response,
                ErrorCode::ValidationError,
                "username is required and must be a string",
                400);
            return;
        case SessionsPostOutcome::MissingPassword:
            WriteErrorEnvelope(
                response,
                ErrorCode::ValidationError,
                "password is required and must be a string",
                400);
            return;
        case SessionsPostOutcome::ServerError:
            WriteErrorEnvelope(response, ErrorCode::ServerError, "internal error", 500);
            return;
        case SessionsPostOutcome::TemporarilyUnavailable:
            WriteErrorEnvelope(response, ErrorCode::ServerError, "authentication is temporarily unavailable", 503);
            return;
        case SessionsPostOutcome::AccountLocked:
            WriteErrorEnvelope(
                response,
                ErrorCode::RateLimited,
                "account temporarily locked due to failed login attempts",
                429,
                FormatRetryAfter(result.retryAfter));
            return;
        case SessionsPostOutcome::InvalidCredentials:
            WriteInvalidCredentials(response);
            return;
        case SessionsPostOutcome::Success:
            WriteSuccess(response, result);
            return;
    }
}

} // namespace bahamut::auth::endpoints
