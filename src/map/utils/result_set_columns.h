#pragma once

#include "db/result_set.h"

#include <cstdint>
#include <string_view>

namespace bahamut::map
{

// True when the result set carries a column of this name; optional columns
// are absent from older catalog schemas.
[[nodiscard]] inline bool HasColumn(const db::ResultSet& rset, std::string_view name)
{
    for (std::uint32_t index = 0; index < rset.ColumnCount(); ++index)
    {
        if (rset.ColumnName(index) == name)
        {
            return true;
        }
    }

    return false;
}

} // namespace bahamut::map
