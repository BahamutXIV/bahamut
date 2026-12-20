#include "auth/account_lookup.h"

#include <memory>
#include <string>

namespace bahamut::auth
{

AccountLookupResult LookupAccountByUsername(std::string_view username)
{
    AccountLookupResult result;

    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(
        std::string(kSelectAccountByUsernameSql),
        std::string(username));
    if (rset == nullptr)
    {
        result.error = AccountQueryError::QueryFailed;
        return result;
    }

    if (!rset->Next())
    {
        result.error = AccountQueryError::NotFound;
        return result;
    }

    if (rset->IsNull("id") || rset->IsNull("username") || rset->IsNull("password_hash") || rset->IsNull("status"))
    {
        result.error = AccountQueryError::InvalidRow;
        return result;
    }

    const std::uint32_t accountId = rset->Get<std::uint32_t>("id");
    if (accountId == kInvalidAccountId)
    {
        result.error = AccountQueryError::InvalidRow;
        return result;
    }

    result.account.id           = accountId;
    result.account.username     = rset->Get<std::string>("username");
    result.account.passwordHash = rset->Get<std::string>("password_hash");
    result.account.status       = rset->Get<std::uint8_t>("status");
    return result;
}

} // namespace bahamut::auth
