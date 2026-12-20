#pragma once

#include "db/traits.h"
#include "log/log.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iterator>
#include <string>
#include <type_traits>

// Everything in db-land is 1-indexed, not 0-indexed.
namespace bahamut::db
{

enum class ResultSetType
{
    Select,  // The rset can be queried for data.
    Update,  // Only RowsCount()/RowsAffected() are populated.
    Invalid, // The query is invalid and nothing can be done with it.
};

// Forward declaration so ResultSet::Get<T>() can reference it.
template <typename WrapperPtrT, typename T>
void extractFromBlob(const WrapperPtrT& rset, const std::string& blobKey, T& destination);

class ResultSet
{
public:
    ResultSet(std::string query, ResultSetType type, std::size_t rowsAffected = 0);
    virtual ~ResultSet() = default;

    ResultSet(const ResultSet&)            = delete;
    ResultSet& operator=(const ResultSet&) = delete;

    [[nodiscard]] ResultSetType      Type() const;
    [[nodiscard]] const std::string& Query() const;

    bool Next();

    [[nodiscard]] std::uint32_t RowsCount() const;
    [[nodiscard]] std::uint32_t RowsAffected() const;
    [[nodiscard]] std::uint32_t ColumnCount() const;

    [[nodiscard]] std::string ColumnName(std::uint32_t index) const;

    [[nodiscard]] bool IsNull(const std::string& key) const;

    // Gets the raw, untruncated bytes of a blob column.
    // Unlike Get<std::string>, this preserves embedded nulls and the full length.
    [[nodiscard]] std::string GetBlobBytes(const std::string& key) const;

    // Gets the value of the associated key.
    template <typename T>
    T Get(const std::string& key) const;

    // Gets the value of the 0-indexed column.
    template <typename T>
    T Get(std::uint32_t index) const;

    // Gets the value of the associated key, or the default value if it is null/not-populated.
    template <typename T>
    T GetOrDefault(const std::string& key, T defaultValue) const;

protected:
    virtual bool        RawNext()                                 = 0;
    virtual std::size_t RawRowsCount() const                      = 0;
    virtual std::size_t RawColumnCount() const                    = 0;
    virtual bool        RawIsNull(const std::string& key) const   = 0;
    virtual std::string RawColumnLabel(std::uint32_t index) const = 0;

    virtual std::int64_t  RawGetInt64(const std::string& key) const     = 0;
    virtual std::uint64_t RawGetUInt64(const std::string& key) const    = 0;
    virtual std::int32_t  RawGetInt32(const std::string& key) const     = 0;
    virtual std::uint32_t RawGetUInt32(const std::string& key) const    = 0;
    virtual std::int16_t  RawGetInt16(const std::string& key) const     = 0;
    virtual std::uint16_t RawGetUInt16(const std::string& key) const    = 0;
    virtual std::int8_t   RawGetInt8(const std::string& key) const      = 0;
    virtual std::uint8_t  RawGetUInt8(const std::string& key) const     = 0;
    virtual bool          RawGetBool(const std::string& key) const      = 0;
    virtual float         RawGetFloat(const std::string& key) const     = 0;
    virtual double        RawGetDouble(const std::string& key) const    = 0;
    virtual std::string   RawGetString(const std::string& key) const    = 0;
    virtual std::string   RawGetBlobBytes(const std::string& key) const = 0;

    std::string   query_;
    ResultSetType type_;
    std::size_t   rowsAffected_{ 0 };
};

//
// Out-of-line template definitions
//

template <typename T>
T ResultSet::Get(const std::string& key) const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::Get: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return T{};
    }

    // Enum support: use the underlying type to select the database accessor.
    using UnderlyingT = detail::enum_decay_t<T>;
    UnderlyingT value{};

    if constexpr (!detail::is_blob_v<UnderlyingT>)
    {
        if (RawIsNull(key))
        {
            // NULL is legitimate data (e.g. a LEFT JOIN column); callers wanting a
            // fallback should use GetOrDefault() instead of treating this as an error.
            DebugSqlFmt("ResultSet::Get: key {} is null (Query: {})", key, query_);
            if constexpr (std::is_enum_v<T>)
            {
                return static_cast<T>(value);
            }
            else
            {
                return value;
            }
        }
    }

    // An invalid, incorrectly sized, or incorrectly signed value throws from the
    // backend, so the whole extraction step is wrapped in try/catch.
    try
    {
        if constexpr (std::is_same_v<UnderlyingT, std::int64_t>)
        {
            value = static_cast<UnderlyingT>(RawGetInt64(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::uint64_t>)
        {
            value = static_cast<UnderlyingT>(RawGetUInt64(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::int32_t>)
        {
            value = static_cast<UnderlyingT>(RawGetInt32(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::uint32_t>)
        {
            value = static_cast<UnderlyingT>(RawGetUInt32(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::int16_t>)
        {
            value = static_cast<UnderlyingT>(RawGetInt16(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::uint16_t>)
        {
            value = static_cast<UnderlyingT>(RawGetUInt16(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::int8_t>)
        {
            value = static_cast<UnderlyingT>(RawGetInt8(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::uint8_t>)
        {
            value = static_cast<UnderlyingT>(RawGetUInt8(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, bool>)
        {
            value = static_cast<UnderlyingT>(RawGetBool(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, double>)
        {
            value = static_cast<UnderlyingT>(RawGetDouble(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, float>)
        {
            value = static_cast<UnderlyingT>(RawGetFloat(key));
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::string>)
        {
            value = RawGetString(key);
        }
        else if constexpr (std::is_same_v<UnderlyingT, std::size_t>)
        {
            // size_t reads use the 32-bit unsigned database accessor.
            value = static_cast<UnderlyingT>(RawGetUInt32(key));
        }
        else if constexpr (detail::is_blob_v<UnderlyingT>)
        {
            extractFromBlob(this, key, value);
        }
        else
        {
            static_assert(detail::always_false_v<T>, "Trying to extract unsupported type from ResultSet");
        }
    }
    catch (const std::exception& e)
    {
        ShowErrorFmt("ResultSet::Get: Error: {}", e.what());
        ShowErrorFmt("Key: {}", key);
        ShowErrorFmt("Query: {}", query_);
        return T{};
    }
    catch (...)
    {
        ShowErrorFmt("ResultSet::Get: Unknown error");
        ShowErrorFmt("Key: {}", key);
        ShowErrorFmt("Query: {}", query_);
        return T{};
    }

    if constexpr (std::is_enum_v<T>)
    {
        return static_cast<T>(value);
    }
    else
    {
        return value;
    }
}

template <typename T>
T ResultSet::Get(std::uint32_t index) const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::Get: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return T{};
    }

    return Get<T>(RawColumnLabel(index + 1));
}

template <typename T>
T ResultSet::GetOrDefault(const std::string& key, T defaultValue) const
{
    if (type_ != ResultSetType::Select)
    {
        ShowErrorFmt("ResultSet::GetOrDefault: Invalid type {}", static_cast<int>(type_));
        ShowErrorFmt("Query: {}", query_);
        return defaultValue;
    }

    // Never-fail contract: an absent column (which throws from the backend,
    // unlike a present NULL) degrades to the caller's default here.
    try
    {
        if (RawIsNull(key))
        {
            return defaultValue;
        }

        return Get<T>(key);
    }
    catch (const std::exception&)
    {
        return defaultValue;
    }
}

// Extracts a trivially-copyable struct out of a blob column.
template <typename WrapperPtrT, typename T>
void extractFromBlob(const WrapperPtrT& rset, const std::string& blobKey, T& destination)
{
    static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");

    // Reading a null blob would otherwise leave garbage data in destination,
    // which is hard to track down later as a crash or a corrupt save.
    if (!rset->IsNull(blobKey))
    {
        // GetBlobBytes preserves the full length (including embedded nulls),
        // unlike Get<std::string>, which would truncate at the first null.
        const std::string blobStr = rset->GetBlobBytes(blobKey);

        if constexpr (std::is_array_v<T>)
        {
            using Element = std::remove_extent_t<T>;
            std::fill(std::begin(destination), std::end(destination), Element{});
        }
        else if constexpr (std::is_assignable_v<T&, T>)
        {
            destination = T{};
        }
        else
        {
            std::fill_n(reinterpret_cast<std::uint8_t*>(&destination), sizeof(T), 0);
        }

        std::memcpy(&destination, blobStr.data(), std::min(sizeof(T), blobStr.size()));
    }
}

} // namespace bahamut::db
