#include "db/transaction.h"

#include "db/database.h"

namespace bahamut::db
{

bool RunTransaction(const std::function<void()>& work)
{
    if (!TransactionStart())
    {
        return false;
    }

    try
    {
        work();
    }
    catch (const TransactionAbort&)
    {
        TransactionRollback();
        return false;
    }
    catch (...)
    {
        // If work() throws anything else (e.g. bad_alloc building a query),
        // roll back so the transaction is not left open on the connection.
        TransactionRollback();
        throw;
    }

    if (!TransactionCommit())
    {
        TransactionRollback();
        return false;
    }

    return true;
}

} // namespace bahamut::db
