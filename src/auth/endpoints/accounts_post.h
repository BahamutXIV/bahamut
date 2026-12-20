#pragma once

#include "auth/account_lookup.h"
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

inline constexpr std::string_view kInsertAccountSql =
    "INSERT INTO accounts (username, password_hash) VALUES (?, ?)";
inline constexpr std::string_view kSelectLastInsertIdSql = "SELECT LAST_INSERT_ID()";

struct AccountCreateResult
{
    AccountQueryError error     = AccountQueryError::None;
    std::uint32_t     accountId = kInvalidAccountId;

    [[nodiscard]] bool Succeeded() const
    {
        return error == AccountQueryError::None && accountId != kInvalidAccountId;
    }
};

// Inserts an account row and returns its generated id.
[[nodiscard]] AccountCreateResult CreateAccount(
    std::string_view username,
    std::string_view passwordHash);

} // namespace bahamut::auth

namespace bahamut::auth::endpoints
{

inline constexpr std::string_view kAccountsPath = "/api/v1/accounts";

void RegisterAccountsPost(
    httplib::Server&               server,
    bahamut::crypto::Argon2Hasher& hasher,
    IClock&                        clock,
    FixedWindowRateLimiter*        registerLimiter,
    bool                           accountCreationEnabled);

} // namespace bahamut::auth::endpoints
