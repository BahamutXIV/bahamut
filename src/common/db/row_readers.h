#pragma once

#include "db/result_set.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>

namespace bahamut::db
{

// Reads a 32-bit column and rejects a value above the 16-bit range instead of
// truncating it. A NULL cell reads as empty.
[[nodiscard]] inline std::optional<std::uint16_t> ReadUInt16(const ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const std::uint32_t value = rset.Get<std::uint32_t>(key);
    if (value > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(value);
}

// Reads a double column; a NULL or non-finite cell reads as empty.
[[nodiscard]] inline std::optional<double> ReadFloat(const ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const double value = rset.Get<double>(key);
    if (!std::isfinite(value))
    {
        return std::nullopt;
    }

    return value;
}

// A NULL height cell means the row has no band, so the reader has to tell an
// absent cell from a present but unusable one; a non-finite value still fails
// the row.
[[nodiscard]] inline bool ReadOptionalFloat(
    const ResultSet&       rset,
    const std::string&     key,
    std::optional<double>& out)
{
    if (rset.IsNull(key))
    {
        out = std::nullopt;
        return true;
    }

    const double value = rset.Get<double>(key);
    if (!std::isfinite(value))
    {
        return false;
    }

    out = value;
    return true;
}

// A NULL or empty cell leaves the output empty.
inline void ReadOptionalString(
    const ResultSet&            rset,
    const std::string&          key,
    std::optional<std::string>& output)
{
    if (rset.IsNull(key))
    {
        output = std::nullopt;
        return;
    }

    std::string text = rset.Get<std::string>(key);
    if (text.empty())
    {
        output = std::nullopt;
        return;
    }

    output = std::move(text);
}

[[nodiscard]] inline std::uint32_t ReadUInt32OrZero(const ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return 0;
    }
    return rset.Get<std::uint32_t>(key);
}

} // namespace bahamut::db
