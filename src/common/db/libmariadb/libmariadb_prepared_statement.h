#pragma once

// Must precede any project header that could transitively include <windows.h>.
#include "db/libmariadb/libmariadb_include.h"

#include "db/bound_value.h"
#include "db/libmariadb/libmariadb_result_set.h"
#include "db/prepared_statement.h"
#include "db/result_set.h"

#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace bahamut::db
{

class LibMariaDbPreparedStatement final : public PreparedStatement
{
public:
    explicit LibMariaDbPreparedStatement(MYSQL_STMT* stmt);
    ~LibMariaDbPreparedStatement() override;

    LibMariaDbPreparedStatement(const LibMariaDbPreparedStatement&)            = delete;
    LibMariaDbPreparedStatement& operator=(const LibMariaDbPreparedStatement&) = delete;

    void                       Bind(int index, const BoundValue& value) override;
    std::unique_ptr<ResultSet> ExecuteQuery(const std::string& query) override;
    std::unique_ptr<ResultSet> ExecuteUpdate(const std::string& query) override;

private:
    enum class CellKind
    {
        Int64,
        UInt64,
        Double,
        Text,
    };

    void                                  ApplyBindings(const std::string& query);
    void                                  ResetBindings();
    void                                  EnsureSchema();
    std::vector<LibMariaDbResultSet::Row> FetchRows();

    MYSQL_STMT*   stmt_;
    unsigned long expectedParamCount_;

    std::vector<MYSQL_BIND>       paramBinds_;
    std::deque<std::vector<char>> paramBuffers_;
    std::deque<unsigned long>     paramLengths_;

    std::shared_ptr<const ColumnSchema> schema_;
    std::vector<CellKind>               kinds_;
    bool                                schemaInitialized_ = false;
};

} // namespace bahamut::db
