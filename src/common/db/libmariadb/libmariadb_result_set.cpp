#include "db/libmariadb/libmariadb_result_set.h"

#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <utility>

namespace bahamut::db
{
namespace
{

[[noreturn]] void failAbsentColumn(const std::string& key, const std::string& query)
{
    ShowErrorFmt("LibMariaDbResultSet: unknown column '{}' (Query: {})", key, query);
    throw std::runtime_error("LibMariaDbResultSet: unknown column '" + key + "'");
}

[[noreturn]] void failNumericExtraction(const std::string& key, const std::string& rawValue, const char* destName, const std::string& query)
{
    ShowErrorFmt("LibMariaDbResultSet: column '{}' value '{}' is not a valid {} (Query: {})", key, rawValue, destName, query);
    throw std::runtime_error("LibMariaDbResultSet: column '" + key + "' value '" + rawValue + "' is not a valid " + destName);
}

// Checked integral extraction: a text cell must be fully consumed by
// from_chars (rejects "12x"); a native numeric cell must fit DestT after
// narrowing (rejects 300 -> uint8_t).
template <typename DestT>
DestT extractIntegral(const LibMariaDbResultSet::Cell& cell, const std::string& key, const std::string& query, const char* destName)
{
    return std::visit(
        [&](const auto& v) -> DestT
        {
            using U = std::remove_cvref_t<decltype(v)>;
            if constexpr (std::is_same_v<U, std::monostate>)
            {
                // Callers filter NULL out before reaching a raw getter; kept as a
                // defensive fallback rather than an unreachable-path assumption.
                return DestT{};
            }
            else if constexpr (std::is_same_v<U, std::string>)
            {
                DestT       result{};
                const char* begin = v.data();
                const char* end   = v.data() + v.size();
                const auto  res   = std::from_chars(begin, end, result);
                if (begin == end || res.ec != std::errc{} || res.ptr != end)
                {
                    failNumericExtraction(key, v, destName, query);
                }
                return result;
            }
            else if constexpr (std::is_same_v<U, double>)
            {
                // Native FLOAT/DOUBLE column narrowed to an integral destination.
                if (v < static_cast<double>(std::numeric_limits<DestT>::lowest()) ||
                    v > static_cast<double>(std::numeric_limits<DestT>::max()))
                {
                    failNumericExtraction(key, std::to_string(v), destName, query);
                }
                return static_cast<DestT>(v);
            }
            else
            {
                // Native int64_t/uint64_t column.
                if (!std::in_range<DestT>(v))
                {
                    failNumericExtraction(key, std::to_string(v), destName, query);
                }
                return static_cast<DestT>(v);
            }
        },
        cell);
}

template <typename DestT>
DestT parseFloatingString(const std::string& text, const std::string& key, const std::string& query, const char* destName)
{
#if defined(__cpp_lib_to_chars)
    DestT       result{};
    const char* begin = text.data();
    const char* end   = text.data() + text.size();
    const auto  res   = std::from_chars(begin, end, result);
    if (begin == end || res.ec != std::errc{} || res.ptr != end)
    {
        failNumericExtraction(key, text, destName, query);
    }
    return result;
#else
    // Fallback for toolchains whose <charconv> lacks the floating-point
    // overloads: strtod, with the same full-token-consumed and range checks
    // from_chars would otherwise provide.
    if (text.empty())
    {
        failNumericExtraction(key, text, destName, query);
    }
    errno               = 0;
    char*        endPtr = nullptr;
    const double parsed = std::strtod(text.c_str(), &endPtr);
    if (endPtr != text.c_str() + text.size() || errno == ERANGE)
    {
        failNumericExtraction(key, text, destName, query);
    }
    if (parsed < static_cast<double>(std::numeric_limits<DestT>::lowest()) ||
        parsed > static_cast<double>(std::numeric_limits<DestT>::max()))
    {
        failNumericExtraction(key, text, destName, query);
    }
    return static_cast<DestT>(parsed);
#endif
}

template <typename DestT>
DestT extractFloating(const LibMariaDbResultSet::Cell& cell, const std::string& key, const std::string& query, const char* destName)
{
    return std::visit(
        [&](const auto& v) -> DestT
        {
            using U = std::remove_cvref_t<decltype(v)>;
            if constexpr (std::is_same_v<U, std::monostate>)
            {
                return DestT{};
            }
            else if constexpr (std::is_same_v<U, std::string>)
            {
                return parseFloatingString<DestT>(v, key, query, destName);
            }
            else
            {
                return static_cast<DestT>(v);
            }
        },
        cell);
}

} // namespace

LibMariaDbResultSet::LibMariaDbResultSet(const std::string& query, std::shared_ptr<const ColumnSchema> schema, std::vector<Row> rows)
: ResultSet(query, ResultSetType::Select)
, schema_(std::move(schema))
, rows_(std::move(rows))
{
}

LibMariaDbResultSet::LibMariaDbResultSet(std::size_t rowsAffected, const std::string& query)
: ResultSet(query, ResultSetType::Update, rowsAffected)
{
}

bool LibMariaDbResultSet::RawNext()
{
    ++cursor_;
    return cursor_ >= 0 && static_cast<std::size_t>(cursor_) < rows_.size();
}

std::size_t LibMariaDbResultSet::RawRowsCount() const
{
    return rows_.size();
}

std::size_t LibMariaDbResultSet::RawColumnCount() const
{
    return schema_ ? schema_->names.size() : 0;
}

bool LibMariaDbResultSet::RawIsNull(const std::string& key) const
{
    return std::holds_alternative<std::monostate>(CellAt(key));
}

std::string LibMariaDbResultSet::RawColumnLabel(std::uint32_t index) const
{
    // index is 1-based.
    if (schema_ && index >= 1 && static_cast<std::size_t>(index) <= schema_->names.size())
    {
        return schema_->names[index - 1];
    }
    return {};
}

std::int64_t LibMariaDbResultSet::RawGetInt64(const std::string& key) const
{
    return extractIntegral<std::int64_t>(CellAt(key), key, Query(), "int64");
}

std::uint64_t LibMariaDbResultSet::RawGetUInt64(const std::string& key) const
{
    return extractIntegral<std::uint64_t>(CellAt(key), key, Query(), "uint64");
}

std::int32_t LibMariaDbResultSet::RawGetInt32(const std::string& key) const
{
    return extractIntegral<std::int32_t>(CellAt(key), key, Query(), "int32");
}

std::uint32_t LibMariaDbResultSet::RawGetUInt32(const std::string& key) const
{
    return extractIntegral<std::uint32_t>(CellAt(key), key, Query(), "uint32");
}

std::int16_t LibMariaDbResultSet::RawGetInt16(const std::string& key) const
{
    return extractIntegral<std::int16_t>(CellAt(key), key, Query(), "int16");
}

std::uint16_t LibMariaDbResultSet::RawGetUInt16(const std::string& key) const
{
    return extractIntegral<std::uint16_t>(CellAt(key), key, Query(), "uint16");
}

std::int8_t LibMariaDbResultSet::RawGetInt8(const std::string& key) const
{
    return extractIntegral<std::int8_t>(CellAt(key), key, Query(), "int8");
}

std::uint8_t LibMariaDbResultSet::RawGetUInt8(const std::string& key) const
{
    return extractIntegral<std::uint8_t>(CellAt(key), key, Query(), "uint8");
}

bool LibMariaDbResultSet::RawGetBool(const std::string& key) const
{
    return extractIntegral<std::int64_t>(CellAt(key), key, Query(), "bool") != 0;
}

float LibMariaDbResultSet::RawGetFloat(const std::string& key) const
{
    return extractFloating<float>(CellAt(key), key, Query(), "float");
}

double LibMariaDbResultSet::RawGetDouble(const std::string& key) const
{
    return extractFloating<double>(CellAt(key), key, Query(), "double");
}

std::string LibMariaDbResultSet::RawGetString(const std::string& key) const
{
    return ToText(CellAt(key));
}

std::string LibMariaDbResultSet::RawGetBlobBytes(const std::string& key) const
{
    // Blob/text columns are stored as a std::string holding the full bytes.
    return ToText(CellAt(key));
}

const LibMariaDbResultSet::Cell& LibMariaDbResultSet::CellAt(const std::string& key) const
{
    static const Cell nullCell{};

    // An absent column name is a caller bug (typo, renamed column) distinct
    // from a present column holding SQL NULL; conflating the two would let
    // Get<T> silently return T{} for the wrong reason, so this throws instead
    // of falling through to nullCell.
    if (!schema_)
    {
        failAbsentColumn(key, Query());
    }

    const auto it = schema_->index.find(key);
    if (it == schema_->index.end())
    {
        failAbsentColumn(key, Query());
    }

    if (cursor_ < 0 || static_cast<std::size_t>(cursor_) >= rows_.size())
    {
        // No current row (cursor not advanced, or exhausted): a legitimately
        // present column just has nothing to read yet, so this stays NULL
        // rather than an absent-column error.
        return nullCell;
    }

    return rows_[cursor_][it->second];
}

std::string LibMariaDbResultSet::ToText(const Cell& cell)
{
    return std::visit(
        [](const auto& v) -> std::string
        {
            using U = std::remove_cvref_t<decltype(v)>;
            if constexpr (std::is_same_v<U, std::monostate>)
            {
                return {};
            }
            else if constexpr (std::is_same_v<U, std::string>)
            {
                return v;
            }
            else
            {
                return std::to_string(v);
            }
        },
        cell);
}

} // namespace bahamut::db
