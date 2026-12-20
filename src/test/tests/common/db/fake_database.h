#pragma once

#include "db/database.h"
#include "db/query_validation.h"
#include "db/result_set.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::db::testing
{

// Strictly typed access makes a mismatched pending bind a test failure.
template <typename T>
T ParamAs(const BoundValue& value)
{
    if (const T* typed = std::get_if<T>(&value))
    {
        return *typed;
    }
    throw std::runtime_error("bound parameter is not the expected type");
}

// Models SELECT and UPDATE results with the same checked conversions as the live backend.
class InMemoryResultSet : public ResultSet
{
public:
    using Cell = std::variant<std::monostate, std::int64_t, std::uint64_t, double, std::string, std::vector<std::uint8_t>>;
    using Row  = std::vector<Cell>;

    InMemoryResultSet(std::string query, std::vector<std::string> columnNames, std::vector<Row> rows)
    : ResultSet(std::move(query), ResultSetType::Select)
    , columnNames_(std::move(columnNames))
    , rows_(std::move(rows))
    {
        for (std::size_t index = 0; index < columnNames_.size(); ++index)
        {
            columnIndex_.emplace(columnNames_[index], index);
        }
    }

    InMemoryResultSet(std::string query, std::size_t rowsAffected)
    : ResultSet(std::move(query), ResultSetType::Update, rowsAffected)
    {
    }

protected:
    bool RawNext() override
    {
        ++cursor_;
        return cursor_ >= 0 && static_cast<std::size_t>(cursor_) < rows_.size();
    }

    std::size_t RawRowsCount() const override
    {
        return rows_.size();
    }

    std::size_t RawColumnCount() const override
    {
        return columnNames_.size();
    }

    bool RawIsNull(const std::string& key) const override
    {
        return std::holds_alternative<std::monostate>(cellAt(key));
    }

    std::string RawColumnLabel(std::uint32_t index) const override
    {
        if (index >= 1 && static_cast<std::size_t>(index) <= columnNames_.size())
        {
            return columnNames_[index - 1];
        }
        return {};
    }

    std::int64_t RawGetInt64(const std::string& key) const override
    {
        return extractIntegral<std::int64_t>(key, "int64");
    }

    std::uint64_t RawGetUInt64(const std::string& key) const override
    {
        return extractIntegral<std::uint64_t>(key, "uint64");
    }

    std::int32_t RawGetInt32(const std::string& key) const override
    {
        return extractIntegral<std::int32_t>(key, "int32");
    }

    std::uint32_t RawGetUInt32(const std::string& key) const override
    {
        return extractIntegral<std::uint32_t>(key, "uint32");
    }

    std::int16_t RawGetInt16(const std::string& key) const override
    {
        return extractIntegral<std::int16_t>(key, "int16");
    }

    std::uint16_t RawGetUInt16(const std::string& key) const override
    {
        return extractIntegral<std::uint16_t>(key, "uint16");
    }

    std::int8_t RawGetInt8(const std::string& key) const override
    {
        return extractIntegral<std::int8_t>(key, "int8");
    }

    std::uint8_t RawGetUInt8(const std::string& key) const override
    {
        return extractIntegral<std::uint8_t>(key, "uint8");
    }

    bool RawGetBool(const std::string& key) const override
    {
        return extractIntegral<std::int64_t>(key, "bool") != 0;
    }

    float RawGetFloat(const std::string& key) const override
    {
        return extractFloating<float>(key, "float");
    }

    double RawGetDouble(const std::string& key) const override
    {
        return extractFloating<double>(key, "double");
    }

    std::string RawGetString(const std::string& key) const override
    {
        return asText(key);
    }

    std::string RawGetBlobBytes(const std::string& key) const override
    {
        const std::vector<std::uint8_t>& bytes = asBlob(key);
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

private:
    [[noreturn]] void failAbsentColumn(const std::string& key) const
    {
        ShowErrorFmt("InMemoryResultSet: unknown column '{}' (Query: {})", key, Query());
        throw std::runtime_error("InMemoryResultSet: unknown column '" + key + "'");
    }

    [[noreturn]] void failNumericExtraction(const std::string& key, const std::string& rawValue, const char* destName) const
    {
        ShowErrorFmt("InMemoryResultSet: column '{}' value '{}' is not a valid {} (Query: {})", key, rawValue, destName, Query());
        throw std::runtime_error("InMemoryResultSet: column '" + key + "' value '" + rawValue + "' is not a valid " + destName);
    }

    const Cell& cellAt(const std::string& key) const
    {
        static const Cell kMissing{};

        const auto columnIt = columnIndex_.find(key);
        if (columnIt == columnIndex_.end())
        {
            failAbsentColumn(key);
        }

        if (cursor_ < 0 || static_cast<std::size_t>(cursor_) >= rows_.size())
        {
            return kMissing;
        }

        return rows_[static_cast<std::size_t>(cursor_)].at(columnIt->second);
    }

    template <typename DestT>
    DestT extractIntegral(const std::string& key, const char* destName) const
    {
        const Cell& cell = cellAt(key);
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
                    DestT       result{};
                    const char* begin = v.data();
                    const char* end   = v.data() + v.size();
                    const auto  res   = std::from_chars(begin, end, result);
                    if (begin == end || res.ec != std::errc{} || res.ptr != end)
                    {
                        failNumericExtraction(key, v, destName);
                    }
                    return result;
                }
                else if constexpr (std::is_same_v<U, double>)
                {
                    if (v < static_cast<double>(std::numeric_limits<DestT>::lowest()) ||
                        v > static_cast<double>(std::numeric_limits<DestT>::max()))
                    {
                        failNumericExtraction(key, std::to_string(v), destName);
                    }
                    return static_cast<DestT>(v);
                }
                else if constexpr (std::is_same_v<U, std::int64_t> || std::is_same_v<U, std::uint64_t>)
                {
                    if (!std::in_range<DestT>(v))
                    {
                        failNumericExtraction(key, std::to_string(v), destName);
                    }
                    return static_cast<DestT>(v);
                }
                else
                {
                    throw std::runtime_error("fake column '" + key + "' is not an integer");
                }
            },
            cell);
    }

    template <typename DestT>
    DestT parseFloatingString(const std::string& text, const std::string& key, const char* destName) const
    {
#if defined(__cpp_lib_to_chars)
        DestT       result{};
        const char* begin = text.data();
        const char* end   = text.data() + text.size();
        const auto  res   = std::from_chars(begin, end, result);
        if (begin == end || res.ec != std::errc{} || res.ptr != end)
        {
            failNumericExtraction(key, text, destName);
        }
        return result;
#else
        if (text.empty())
        {
            failNumericExtraction(key, text, destName);
        }
        errno               = 0;
        char*        endPtr = nullptr;
        const double parsed = std::strtod(text.c_str(), &endPtr);
        if (endPtr != text.c_str() + text.size() || errno == ERANGE)
        {
            failNumericExtraction(key, text, destName);
        }
        if (parsed < static_cast<double>(std::numeric_limits<DestT>::lowest()) ||
            parsed > static_cast<double>(std::numeric_limits<DestT>::max()))
        {
            failNumericExtraction(key, text, destName);
        }
        return static_cast<DestT>(parsed);
#endif
    }

    template <typename DestT>
    DestT extractFloating(const std::string& key, const char* destName) const
    {
        const Cell& cell = cellAt(key);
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
                    return parseFloatingString<DestT>(v, key, destName);
                }
                else if constexpr (std::is_same_v<U, double> || std::is_same_v<U, std::int64_t> || std::is_same_v<U, std::uint64_t>)
                {
                    return static_cast<DestT>(v);
                }
                else
                {
                    throw std::runtime_error("fake column '" + key + "' is not a real number");
                }
            },
            cell);
    }

    const std::string& asText(const std::string& key) const
    {
        const Cell& cell = cellAt(key);
        if (const auto* value = std::get_if<std::string>(&cell))
        {
            return *value;
        }
        throw std::runtime_error("fake column '" + key + "' is not text");
    }

    const std::vector<std::uint8_t>& asBlob(const std::string& key) const
    {
        const Cell& cell = cellAt(key);
        if (const auto* value = std::get_if<std::vector<std::uint8_t>>(&cell))
        {
            return *value;
        }
        throw std::runtime_error("fake column '" + key + "' is not a blob");
    }

    std::vector<std::string>                     columnNames_;
    std::unordered_map<std::string, std::size_t> columnIndex_;
    std::vector<Row>                             rows_;
    std::ptrdiff_t                               cursor_ = -1;
};

using Cell = InMemoryResultSet::Cell;
using Row  = InMemoryResultSet::Row;

class FakeDatabase final : public Database
{
public:
    struct RecordedCall
    {
        std::string             query;
        std::vector<BoundValue> params;
    };

    void enqueueSelect(std::vector<std::string> columnNames, std::vector<Row> rows = {})
    {
        Step step;
        step.kind        = StepKind::Select;
        step.columnNames = std::move(columnNames);
        step.rows        = std::move(rows);
        steps_.push_back(std::move(step));
    }

    void enqueueUpdate(std::size_t rowsAffected)
    {
        Step step;
        step.kind         = StepKind::Update;
        step.rowsAffected = rowsAffected;
        steps_.push_back(std::move(step));
    }

    void enqueueFailure(unsigned int errnum)
    {
        Step step;
        step.kind   = StepKind::Failure;
        step.errnum = errnum;
        steps_.push_back(std::move(step));
    }

    std::unique_ptr<ResultSet> Execute(const std::string& query, const std::vector<BoundValue>& params) override
    {
        calls.push_back({ query, params });

        if (detail::validateQueryLeadingKeyword(query) == ResultSetType::Invalid ||
            !detail::validateQueryContent(query))
        {
            detail::SetLastErrorNumber(0);
            return nullptr;
        }

        const std::size_t expectedParamCount = detail::countPlaceholders(query);
        if (params.size() != expectedParamCount)
        {
            throw std::runtime_error(
                "FakeDatabase::Execute: parameter count mismatch for query '" + query + "': expected " +
                std::to_string(expectedParamCount) + ", provided " + std::to_string(params.size()));
        }

        if (stepIndex_ >= steps_.size())
        {
            if (!defaultEmptySelect)
            {
                detail::SetLastErrorNumber(0);
                return nullptr;
            }

            detail::SetLastErrorNumber(0);
            return std::make_unique<InMemoryResultSet>(query, std::vector<std::string>{}, std::vector<Row>{});
        }

        Step step = std::move(steps_[stepIndex_++]);
        switch (step.kind)
        {
            case StepKind::Select:
                detail::SetLastErrorNumber(0);
                return std::make_unique<InMemoryResultSet>(query, std::move(step.columnNames), std::move(step.rows));
            case StepKind::Update:
                detail::SetLastErrorNumber(0);
                return std::make_unique<InMemoryResultSet>(query, step.rowsAffected);
            case StepKind::Failure:
                detail::SetLastErrorNumber(step.errnum);
                return nullptr;
        }

        return nullptr;
    }

    std::string GetVersion() override
    {
        return "FakeDatabase 1.0";
    }

    std::string GetDriverVersion() override
    {
        return "FakeDatabase Driver 1.0";
    }

    std::vector<RecordedCall> calls;
    bool                      defaultEmptySelect = false;

private:
    enum class StepKind
    {
        Select,
        Update,
        Failure
    };

    struct Step
    {
        StepKind                 kind = StepKind::Select;
        std::vector<std::string> columnNames;
        std::vector<Row>         rows;
        std::size_t              rowsAffected = 0;
        unsigned int             errnum       = 0;
    };

    std::vector<Step> steps_;
    std::size_t       stepIndex_ = 0;
};

class ScopedDatabaseInstall
{
public:
    explicit ScopedDatabaseInstall(Database* database)
    : database_(database)
    {
        liveInstalls().push_back(database_);
        SetDatabase(database_);
    }

    ~ScopedDatabaseInstall()
    {
        std::vector<Database*>& stack = liveInstalls();
        const auto              self  = std::find(stack.rbegin(), stack.rend(), database_);
        if (self != stack.rend())
        {
            stack.erase(std::next(self).base());
        }

        if (OverrideDatabase() == database_)
        {
            SetDatabase(stack.empty() ? nullptr : stack.back());
        }
    }

    ScopedDatabaseInstall(const ScopedDatabaseInstall&)            = delete;
    ScopedDatabaseInstall& operator=(const ScopedDatabaseInstall&) = delete;

private:
    static std::vector<Database*>& liveInstalls()
    {
        static std::vector<Database*> installs;
        return installs;
    }

    Database* database_ = nullptr;
};

struct ScopedFakeDatabase
{
    FakeDatabase db;

    ScopedFakeDatabase() = default;

    ScopedFakeDatabase(const ScopedFakeDatabase&)            = delete;
    ScopedFakeDatabase& operator=(const ScopedFakeDatabase&) = delete;

private:
    ScopedDatabaseInstall install_{ &db };
};

} // namespace bahamut::db::testing
