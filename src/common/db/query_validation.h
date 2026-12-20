#pragma once

#include "db/result_set.h"

#include <cstddef>
#include <string>

namespace bahamut::db::detail
{

// Classifies the leading keyword of a query as Select (queryable), Update
// (rows-affected only), or Invalid.
ResultSetType validateQueryLeadingKeyword(const std::string& query);

// Sanity-checks the body of a query (rejects stray "{}" format holes and ';').
bool validateQueryContent(const std::string& query);

// Finer-grained classification than ResultSetType: distinguishes reads,
// writes, and the three transaction-control statements so the caching layer
// can decide whether a statement is safe to re-run after a connection error.
// Callers must only invoke this after validateQueryLeadingKeyword() accepted
// the query.
enum class StatementKind
{
    Read,
    Write,
    TransactionStart,
    TransactionCommit,
    TransactionRollback,
};

StatementKind statementKind(const std::string& query);

// Counts the '?' placeholder characters in a query, for arity validation.
// Not string-literal-aware: a '?' inside a quoted string is counted the same
// as a real placeholder.
std::size_t countPlaceholders(const std::string& query);

} // namespace bahamut::db::detail
