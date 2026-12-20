#include "auth/endpoints/sessions_post.h"

#include "auth/clock.h"
#include "auth/dummy_hash.h"
#include "auth/endpoints/sessions_post_response.h"
#include "auth/json_io.h"
#include "auth/lockout_tracker.h"
#include "auth/rate_limiter.h"
#include "common/crypto/argon2_hasher.h"

#include <httplib.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::auth
{

AccountIsBannedResult IsAccountBanned(std::uint32_t accountId)
{
    AccountIsBannedResult result;

    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kSelectIsBannedSql), accountId);
    if (rset == nullptr)
    {
        result.error = AccountQueryError::QueryFailed;
        return result;
    }

    result.banned = rset->Next();
    return result;
}

std::string_view AuditOutcomeToWire(AuditOutcome outcome)
{
    switch (outcome)
    {
        case AuditOutcome::Success:
            return "success";
        case AuditOutcome::Fail:
            return "fail";
        case AuditOutcome::Lockout:
            return "lockout";
    }
    return "fail";
}

db::DbStatus LogLoginAttempt(
    std::uint32_t    accountId,
    std::string_view clientIp,
    AuditOutcome     outcome)
{
    std::unique_ptr<db::ResultSet> result = db::PreparedStmt(
        std::string(kInsertAccountIpRecordSql),
        accountId,
        std::string(clientIp),
        std::string(AuditOutcomeToWire(outcome)));
    if (result == nullptr)
    {
        return { db::DbError::QueryFailed, "account ip audit insert failed" };
    }

    return {};
}

} // namespace bahamut::auth

namespace bahamut::auth::endpoints
{
namespace
{

[[nodiscard]] SessionsPostResult HandleLogin(
    const httplib::Request&        request,
    ISessionIdGenerator&           sessionIdGenerator,
    bahamut::crypto::Argon2Hasher& hasher,
    IClock&                        clock,
    FixedWindowRateLimiter*        loginLimiter,
    LockoutTracker*                lockoutTracker,
    bool                           auditLoginAttempts)
{
    const TimePoint       now        = clock.Now();
    const SteadyTimePoint elapsedNow = clock.SteadyNow();

    if (loginLimiter != nullptr)
    {
        RateLimitDecision decision = loginLimiter->CheckAndConsume(
            request.remote_addr,
            elapsedNow);
        if (decision.status == RateLimitStatus::CapacityReached)
        {
            return { SessionsPostOutcome::TemporarilyUnavailable };
        }
        if (decision.status == RateLimitStatus::Limited)
        {
            return {
                SessionsPostOutcome::RateLimited,
                decision.retryAfter,
            };
        }
    }

    std::optional<common::Json> parsed = json::ParseFlatObject(request.body);
    if (!parsed.has_value())
    {
        return { SessionsPostOutcome::InvalidRequestBody };
    }

    const std::string* usernameField = json::FindStringField(*parsed, "username");
    if (usernameField == nullptr)
    {
        return { SessionsPostOutcome::MissingUsername };
    }
    const std::string* passwordField = json::FindStringField(*parsed, "password");
    if (passwordField == nullptr)
    {
        return { SessionsPostOutcome::MissingPassword };
    }

    const std::string& username = *usernameField;
    const std::string& password = *passwordField;

    AccountLookupResult lookup = LookupAccountByUsername(username);
    if (lookup.error == AccountQueryError::QueryFailed)
    {
        return { SessionsPostOutcome::ServerError };
    }

    const bool          accountFound      = lookup.error == AccountQueryError::None && lookup.account.id != kInvalidAccountId;
    const std::uint32_t accountIdForAudit = accountFound
                                                ? lookup.account.id
                                                : kUnknownUsernameSentinelAccountId;

    auto logOutcome = [&](AuditOutcome outcome)
    {
        if (auditLoginAttempts)
        {
            (void)LogLoginAttempt(
                accountIdForAudit,
                request.remote_addr,
                outcome);
        }
    };

    if (lockoutTracker != nullptr)
    {
        LockoutState lockState = lockoutTracker->IsLocked(username, elapsedNow);
        if (lockState.locked)
        {
            logOutcome(AuditOutcome::Lockout);
            return {
                SessionsPostOutcome::AccountLocked,
                lockState.retryAfter,
            };
        }

        if (lockoutTracker->AdmitAttempt(username, elapsedNow) == LockoutTracker::AdmissionResult::CapacityReached)
        {
            return { SessionsPostOutcome::TemporarilyUnavailable };
        }
    }

    auto releaseUnusedAdmission = [&]()
    {
        if (lockoutTracker != nullptr)
        {
            lockoutTracker->ReleaseUnusedAdmission(username);
        }
    };

    if (!accountFound)
    {
        (void)hasher.VerifyPassword(password, kDummyArgon2idPhc);
        if (lockoutTracker != nullptr && !lockoutTracker->RecordFailure(username, elapsedNow))
        {
            logOutcome(AuditOutcome::Fail);
            return { SessionsPostOutcome::TemporarilyUnavailable };
        }
        logOutcome(AuditOutcome::Fail);
        return { SessionsPostOutcome::InvalidCredentials };
    }

    const bool passwordMatches = hasher.VerifyPassword(password, lookup.account.passwordHash);
    if (!passwordMatches)
    {
        if (lockoutTracker != nullptr && !lockoutTracker->RecordFailure(username, elapsedNow))
        {
            logOutcome(AuditOutcome::Fail);
            return { SessionsPostOutcome::TemporarilyUnavailable };
        }
        logOutcome(AuditOutcome::Fail);
        return { SessionsPostOutcome::InvalidCredentials };
    }

    // A suspended/disabled account authenticates but must not receive a
    // session. Fail closed on any non-active status and mirror the ban
    // path (opaque invalid_credentials so an attacker cannot distinguish
    // suspended from wrong-password). No lockout charge on a correct
    // password.
    if (lookup.account.status != kActiveAccountStatus)
    {
        releaseUnusedAdmission();
        logOutcome(AuditOutcome::Fail);
        return { SessionsPostOutcome::InvalidCredentials };
    }

    AccountIsBannedResult bannedResult = IsAccountBanned(lookup.account.id);
    if (bannedResult.error == AccountQueryError::QueryFailed)
    {
        releaseUnusedAdmission();
        return { SessionsPostOutcome::ServerError };
    }
    if (bannedResult.banned)
    {
        releaseUnusedAdmission();
        logOutcome(AuditOutcome::Fail);
        return { SessionsPostOutcome::InvalidCredentials };
    }

    const std::chrono::seconds ttl     = kAccountSessionDefaultTtl;
    AccountSessionCreateResult created = CreateAccountSession(sessionIdGenerator, lookup.account.id, ttl);
    if (!created.Succeeded())
    {
        releaseUnusedAdmission();
        return { SessionsPostOutcome::ServerError };
    }

    if (lockoutTracker != nullptr)
    {
        lockoutTracker->RecordSuccess(username);
    }

    logOutcome(AuditOutcome::Success);

    const std::string expiresAt = FormatRfc3339Utc(now + ttl);

    return {
        SessionsPostOutcome::Success,
        std::chrono::seconds{},
        created.sessionId,
        lookup.account.username,
        expiresAt,
    };
}

} // namespace

void RegisterSessionsPost(
    httplib::Server&               server,
    ISessionIdGenerator&           sessionIdGenerator,
    bahamut::crypto::Argon2Hasher& hasher,
    IClock&                        clock,
    FixedWindowRateLimiter*        loginLimiter,
    LockoutTracker*                lockoutTracker,
    bool                           auditLoginAttempts)
{
    server.Post(
        std::string(kSessionsPath),
        [&sessionIdGenerator, &hasher, &clock, loginLimiter, lockoutTracker, auditLoginAttempts](
            const httplib::Request& request,
            httplib::Response&      response)
        {
            const SessionsPostResult result = HandleLogin(
                request,
                sessionIdGenerator,
                hasher,
                clock,
                loginLimiter,
                lockoutTracker,
                auditLoginAttempts);
            WriteSessionsPostResponse(response, result);
        });
}

} // namespace bahamut::auth::endpoints
