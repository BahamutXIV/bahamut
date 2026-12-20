#pragma once

#include <functional>

namespace bahamut::db
{

// A marker thrown from a RunTransaction work function to request a rollback
// for a genuine failure. A business rejection returns normally instead, so its
// (empty) transaction commits.
struct TransactionAbort
{
};

// Runs work() between START TRANSACTION and COMMIT, rolling back if work()
// throws TransactionAbort or if the commit itself fails. Returns true only if
// the transaction committed.
[[nodiscard]] bool RunTransaction(const std::function<void()>& work);

} // namespace bahamut::db
