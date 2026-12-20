#include "action_metadata.h"
#include "db/database.h"

#include <stdexcept>

namespace bahamut::map
{

void ReadActionMetadataRows(const std::string& sql, std::uint32_t minColumns, const char* queryError, const char* invalidError, const std::function<bool(const ActionMetadata&, const db::ResultSet&)>& visit)
{
    auto rows = db::PreparedStmt(sql);
    if (!rows || rows->ColumnCount() < minColumns)
    {
        throw std::runtime_error(queryError);
    }
    while (rows->Next())
    {
        const auto id      = rows->Get<std::uint32_t>("id");
        const auto classId = rows->Get<std::uint32_t>("class_job");
        const auto level   = rows->Get<std::uint32_t>("level");
        if (classId > 255 || level > 255)
        {
            throw std::runtime_error(invalidError);
        }
        const ActionMetadata metadata{
            .id            = id,
            .classId       = static_cast<std::uint8_t>(classId),
            .level         = static_cast<std::uint16_t>(level),
            .recastSeconds = rows->IsNull("recast_time") ? 0U : rows->Get<std::uint32_t>("recast_time"),
        };
        if (!visit(metadata, *rows))
        {
            throw std::runtime_error(invalidError);
        }
    }
}

} // namespace bahamut::map
