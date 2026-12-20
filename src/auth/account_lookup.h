#pragma once

#include "db/database.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace bahamut::auth
{

inline constexpr std::uint32_t kInvalidAccountId = 0;

// accounts.status: only Active may log in. Non-active values (suspended,
// disabled, pending review) are set out-of-band by an operator editing the
// row; the login path must fail closed on anything but Active even though no
// server code writes a non-Active value yet.
inline constexpr std::uint8_t kActiveAccountStatus = 1;

inline constexpr std::string_view kSelectAccountByUsernameSql =
    "SELECT id, username, password_hash, status FROM accounts WHERE username = ?";

enum class AccountQueryError
{
    None,
    NotFound,
    QueryFailed,
    InvalidRow
};

struct Account
{
    std::uint32_t id = kInvalidAccountId;
    std::string   username;
    std::string   passwordHash;
    std::uint8_t  status = 1;
};

struct AccountLookupResult
{
    AccountQueryError error = AccountQueryError::None;
    Account           account;

    [[nodiscard]] bool Succeeded() const
    {
        return error == AccountQueryError::None && account.id != kInvalidAccountId;
    }
};

// Looks up an account by username.
[[nodiscard]] AccountLookupResult LookupAccountByUsername(std::string_view username);

} // namespace bahamut::auth
