#pragma once

// Must precede any project header that could transitively include <windows.h>.
#include "db/libmariadb/libmariadb_include.h"

#include "db/result_set.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace bahamut::db
{

// Column name/order metadata for one prepared statement. Shared (and owned)
// across every result set that statement produces.
struct ColumnSchema
{
    std::vector<std::string>                     names;
    std::unordered_map<std::string, std::size_t> index;
};

class LibMariaDbResultSet final : public ResultSet
{
public:
    using Cell = std::variant<std::monostate, std::int64_t, std::uint64_t, double, std::string>;
    using Row  = std::vector<Cell>;

    // SELECT-like result.
    LibMariaDbResultSet(const std::string& query, std::shared_ptr<const ColumnSchema> schema, std::vector<Row> rows);

    // UPDATE-like result.
    LibMariaDbResultSet(std::size_t rowsAffected, const std::string& query);

protected:
    bool        RawNext() override;
    std::size_t RawRowsCount() const override;
    std::size_t RawColumnCount() const override;
    bool        RawIsNull(const std::string& key) const override;
    std::string RawColumnLabel(std::uint32_t index) const override;

    std::int64_t  RawGetInt64(const std::string& key) const override;
    std::uint64_t RawGetUInt64(const std::string& key) const override;
    std::int32_t  RawGetInt32(const std::string& key) const override;
    std::uint32_t RawGetUInt32(const std::string& key) const override;
    std::int16_t  RawGetInt16(const std::string& key) const override;
    std::uint16_t RawGetUInt16(const std::string& key) const override;
    std::int8_t   RawGetInt8(const std::string& key) const override;
    std::uint8_t  RawGetUInt8(const std::string& key) const override;
    bool          RawGetBool(const std::string& key) const override;
    float         RawGetFloat(const std::string& key) const override;
    double        RawGetDouble(const std::string& key) const override;
    std::string   RawGetString(const std::string& key) const override;
    std::string   RawGetBlobBytes(const std::string& key) const override;

private:
    const Cell& CellAt(const std::string& key) const;

    static std::string ToText(const Cell& cell);

    std::shared_ptr<const ColumnSchema> schema_;
    std::vector<Row>                    rows_;
    std::ptrdiff_t                      cursor_ = -1;
};

} // namespace bahamut::db
