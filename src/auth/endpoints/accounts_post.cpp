#include "auth/endpoints/accounts_post.h"

#include "auth/api_error.h"
#include "auth/clock.h"
#include "auth/json_io.h"
#include "auth/rate_limiter.h"
#include "auth/validation.h"
#include "common/crypto/argon2_hasher.h"

#include <httplib.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::auth
{

AccountCreateResult CreateAccount(
    std::string_view username,
    std::string_view passwordHash)
{
    AccountCreateResult result;

    std::unique_ptr<db::ResultSet> insertResult = db::PreparedStmt(
        std::string(kInsertAccountSql),
        std::string(username),
        std::string(passwordHash));
    if (insertResult == nullptr)
    {
        result.error = AccountQueryError::QueryFailed;
        return result;
    }

    // The insert and this LAST_INSERT_ID() read share this thread's own
    // connection (db-layer connections are thread-local), so a concurrent
    // insert on another auth worker thread cannot change the value read
    // back here. This still cannot distinguish a UNIQUE-key collision from
    // any other insert failure. Handlers call LookupAccountByUsername first
    // to report 409 vs 500.
    std::unique_ptr<db::ResultSet> idResult = db::PreparedStmt(std::string(kSelectLastInsertIdSql));
    if (idResult == nullptr)
    {
        result.error = AccountQueryError::QueryFailed;
        return result;
    }

    if (!idResult->Next())
    {
        result.error = AccountQueryError::QueryFailed;
        return result;
    }

    const std::uint32_t accountId = idResult->Get<std::uint32_t>(0);
    if (accountId == kInvalidAccountId)
    {
        result.error = AccountQueryError::InvalidRow;
        return result;
    }

    result.accountId = accountId;
    return result;
}

} // namespace bahamut::auth

namespace bahamut::auth::endpoints
{
namespace
{

void HandleRegister(
    const httplib::Request&        request,
    httplib::Response&             response,
    bahamut::crypto::Argon2Hasher& hasher,
    IClock&                        clock,
    FixedWindowRateLimiter*        registerLimiter,
    bool                           accountCreationEnabled)
{
    if (!accountCreationEnabled)
    {
        WriteErrorEnvelope(
            response,
            ErrorCode::ServerError,
            "account creation disabled",
            500);
        return;
    }

    if (registerLimiter != nullptr)
    {
        RateLimitDecision decision = registerLimiter->CheckAndConsume(
            request.remote_addr,
            clock.SteadyNow());
        if (decision.status == RateLimitStatus::CapacityReached)
        {
            WriteErrorEnvelope(
                response,
                ErrorCode::ServerError,
                "authentication is temporarily unavailable",
                503);
            return;
        }
        if (decision.status == RateLimitStatus::Limited)
        {
            WriteErrorEnvelope(
                response,
                ErrorCode::RateLimited,
                "too many registration attempts from this address",
                429,
                FormatRetryAfter(decision.retryAfter));
            return;
        }
    }

    std::optional<common::Json> parsed = json::ParseFlatObject(request.body);
    if (!parsed.has_value())
    {
        WriteErrorEnvelope(
            response,
            ErrorCode::ValidationError,
            "request body must be a JSON object with username and password",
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
    const std::string* passwordField = json::FindStringField(*parsed, "password");
    if (passwordField == nullptr)
    {
        WriteErrorEnvelope(
            response,
            ErrorCode::ValidationError,
            "password is required and must be a string",
            400);
        return;
    }

    const std::string& username = *usernameField;
    const std::string& password = *passwordField;

    ValidationResult usernameCheck = ValidateUsername(username);
    if (!usernameCheck.Succeeded())
    {
        WriteErrorEnvelope(response, ErrorCode::ValidationError, usernameCheck.message, 400);
        return;
    }

    ValidationResult passwordCheck = ValidatePassword(password);
    if (!passwordCheck.Succeeded())
    {
        WriteErrorEnvelope(response, ErrorCode::ValidationError, passwordCheck.message, 400);
        return;
    }

    AccountLookupResult existing = LookupAccountByUsername(username);
    if (existing.error == AccountQueryError::QueryFailed)
    {
        WriteErrorEnvelope(response, ErrorCode::ServerError, "internal error", 500);
        return;
    }
    if (existing.error == AccountQueryError::None && existing.account.id != kInvalidAccountId)
    {
        WriteErrorEnvelope(
            response,
            ErrorCode::UsernameTaken,
            "username is already registered",
            409);
        return;
    }

    bahamut::crypto::Argon2HashResult hashResult = hasher.HashPassword(password);
    if (!hashResult.Succeeded())
    {
        WriteErrorEnvelope(response, ErrorCode::ServerError, "internal error", 500);
        return;
    }

    AccountCreateResult created = CreateAccount(username, hashResult.phc);
    if (!created.Succeeded())
    {
        if (created.error == AccountQueryError::QueryFailed)
        {
            AccountLookupResult raceCheck = LookupAccountByUsername(username);
            if (raceCheck.error == AccountQueryError::None && raceCheck.account.id != kInvalidAccountId)
            {
                WriteErrorEnvelope(
                    response,
                    ErrorCode::UsernameTaken,
                    "username is already registered",
                    409);
                return;
            }
        }
        WriteErrorEnvelope(response, ErrorCode::ServerError, "internal error", 500);
        return;
    }

    const std::string createdAt = FormatRfc3339Utc(clock.Now());

    std::string body;
    body.reserve(96);
    body.append("{\"username\":");
    body.append(json::EncodeJsonString(username));
    body.append(",\"created_at\":");
    body.append(json::EncodeJsonString(createdAt));
    body.append("}");

    response.status = 201;
    response.set_content(body, "application/json");
}

} // namespace

void RegisterAccountsPost(
    httplib::Server&               server,
    bahamut::crypto::Argon2Hasher& hasher,
    IClock&                        clock,
    FixedWindowRateLimiter*        registerLimiter,
    bool                           accountCreationEnabled)
{
    server.Post(
        std::string(kAccountsPath),
        [&hasher, &clock, registerLimiter, accountCreationEnabled](
            const httplib::Request& request,
            httplib::Response&      response)
        {
            HandleRegister(
                request,
                response,
                hasher,
                clock,
                registerLimiter,
                accountCreationEnabled);
        });
}

} // namespace bahamut::auth::endpoints
