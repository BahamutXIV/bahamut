#include "db/result_set.h"

namespace bahamut::db
{

ResultSet::ResultSet(std::string query, ResultSetType type, std::size_t rowsAffected)
: query_(std::move(query))
, type_(type)
, rowsAffected_(rowsAffected)
{
}

ResultSetType ResultSet::Type() const
{
    return type_;
}

const std::string& ResultSet::Query() const
{
    return query_;
}

bool ResultSet::Next()
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::Next: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return false;
    }

    return RawNext();
}

std::uint32_t ResultSet::RowsCount() const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::RowsCount: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return 0;
    }

    DebugSqlFmt("RowsCount: {}", RawRowsCount());
    return static_cast<std::uint32_t>(RawRowsCount());
}

std::uint32_t ResultSet::RowsAffected() const
{
    if (type_ != ResultSetType::Update)
    {
        ShowErrorFmt("ResultSet::RowsAffected: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return 0;
    }

    DebugSqlFmt("RowsAffected: {}", rowsAffected_);
    return static_cast<std::uint32_t>(rowsAffected_);
}

std::uint32_t ResultSet::ColumnCount() const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::ColumnCount: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return 0;
    }

    return static_cast<std::uint32_t>(RawColumnCount());
}

std::string ResultSet::ColumnName(std::uint32_t index) const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::ColumnName: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return {};
    }

    return RawColumnLabel(index + 1);
}

bool ResultSet::IsNull(const std::string& key) const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::IsNull: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return false;
    }

    return RawIsNull(key);
}

std::string ResultSet::GetBlobBytes(const std::string& key) const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::GetBlobBytes: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return {};
    }

    return RawGetBlobBytes(key);
}

} // namespace bahamut::db
