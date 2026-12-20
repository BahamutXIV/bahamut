#pragma once

#include "auth/account_lookup.h"
#include "auth/account_session.h"
#include "db/database.h"

#include <cstdint>
#include <string_view>

namespace httplib
{

class Server;

}

namespace bahamut::crypto
{

class Argon2Hasher;

}

namespace bahamut::auth
{

class IClock;
class FixedWindowRateLimiter;
class LockoutTracker;

inline constexpr std::string_view kSelectIsBannedSql =
    "SELECT 1 FROM accounts_banned WHERE account_id = ? AND unbanned_at > NOW() LIMIT 1";

struct AccountIsBannedResult
{
    AccountQueryError error  = AccountQueryError::None;
    bool              banned = false;

    [[nodiscard]] bool Succeeded() const
    {
        return error == AccountQueryError::None;
    }
};

// Checks accounts_banned for an active ban row.
[[nodiscard]] AccountIsBannedResult IsAccountBanned(std::uint32_t accountId);

inline constexpr std::uint32_t kUnknownUsernameSentinelAccountId = 0;

inline constexpr std::string_view kInsertAccountIpRecordSql =
    "INSERT IGNORE INTO account_ip_record (login_time, account_id, client_ip, outcome) "
    "VALUES (NOW(), ?, ?, ?)";

enum class AuditOutcome
{
    Success,
    Fail,
    Lockout
};

[[nodiscard]] std::string_view AuditOutcomeToWire(AuditOutcome outcome);

// Records a login audit row.
[[nodiscard]] db::DbStatus LogLoginAttempt(
    std::uint32_t    accountId,
    std::string_view clientIp,
    AuditOutcome     outcome);

} // namespace bahamut::auth

namespace bahamut::auth::endpoints
{

inline constexpr std::string_view kSessionsPath = "/api/v1/sessions";

void RegisterSessionsPost(
    httplib::Server&               server,
    ISessionIdGenerator&           sessionIdGenerator,
    bahamut::crypto::Argon2Hasher& hasher,
    IClock&                        clock,
    FixedWindowRateLimiter*        loginLimiter,
    LockoutTracker*                lockoutTracker,
    bool                           auditLoginAttempts);

} // namespace bahamut::auth::endpoints
