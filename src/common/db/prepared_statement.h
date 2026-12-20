#pragma once

#include "db/bound_value.h"
#include "db/result_set.h"

#include <memory>
#include <string>

namespace bahamut::db
{

class PreparedStatement
{
public:
    virtual ~PreparedStatement() = default;

    // Binds a single value to the given (1-indexed) parameter slot.
    virtual void Bind(int index, const BoundValue& value) = 0;

    // Executes as a SELECT-like query, returning a queryable result set.
    virtual std::unique_ptr<ResultSet> ExecuteQuery(const std::string& query) = 0;

    // Executes as an UPDATE-like query, returning a rows-affected result set.
    virtual std::unique_ptr<ResultSet> ExecuteUpdate(const std::string& query) = 0;
};

} // namespace bahamut::db
