#pragma once

#include "db/result_set.h"

#include <cstdint>
#include <functional>
#include <string>

namespace bahamut::map
{

// The columns every action-catalog row carries, already range-checked.
struct ActionMetadata
{
    std::uint32_t id            = 0;
    std::uint8_t  classId       = 0;
    std::uint16_t level         = 0;
    std::uint32_t recastSeconds = 0;
};

// Runs a catalog query that selects id, class_job, level and recast_time first
// and calls visit per row. Throws queryError when the query fails or returns
// fewer than minColumns columns, and invalidError for an out-of-range row or a
// visit that returns false.
void ReadActionMetadataRows(const std::string& sql, std::uint32_t minColumns, const char* queryError, const char* invalidError, const std::function<bool(const ActionMetadata&, const db::ResultSet&)>& visit);

template <typename Action>
void ApplyActionMetadata(Action& action, const ActionMetadata& metadata)
{
    action.classId       = metadata.classId;
    action.level         = metadata.level;
    action.recastSeconds = metadata.recastSeconds;
}

} // namespace bahamut::map
