#pragma once

#include "db/database.h"

#include <cstdint>
#include <string_view>

namespace bahamut::auth
{

inline constexpr std::string_view kSelectAccountIdFromSessionSql =
    "SELECT account_id FROM accounts_sessions WHERE id = ? AND expires_at > NOW()";

enum class AccountSessionQueryError
{
    None,
    NotFound,
    QueryFailed,
    InvalidRow,
    RandomSourceUnavailable
};

struct AccountSessionLookupResult
{
    AccountSessionQueryError error = AccountSessionQueryError::None;
    db::DbStatus             dbStatus;
    std::uint32_t            accountId = 0;

    [[nodiscard]] bool Succeeded() const
    {
        return error == AccountSessionQueryError::None && accountId != 0;
    }
};

[[nodiscard]] AccountSessionLookupResult LookupAccountIdFromSession(std::string_view sessionId);

} // namespace bahamut::auth
