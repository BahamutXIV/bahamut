#include "auth/account_session_lookup.h"

#include <memory>
#include <string>

namespace bahamut::auth
{

AccountSessionLookupResult LookupAccountIdFromSession(std::string_view sessionId)
{
    AccountSessionLookupResult result;

    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(
        std::string(kSelectAccountIdFromSessionSql),
        std::string(sessionId));
    if (rset == nullptr)
    {
        result.error    = AccountSessionQueryError::QueryFailed;
        result.dbStatus = { db::DbError::QueryFailed, "session lookup failed" };
        return result;
    }

    if (!rset->Next())
    {
        result.error = AccountSessionQueryError::NotFound;
        return result;
    }

    if (rset->IsNull("account_id"))
    {
        result.error = AccountSessionQueryError::InvalidRow;
        return result;
    }

    const std::uint32_t accountId = rset->Get<std::uint32_t>("account_id");
    if (accountId == 0)
    {
        result.error = AccountSessionQueryError::InvalidRow;
        return result;
    }

    result.accountId = accountId;
    return result;
}

} // namespace bahamut::auth
