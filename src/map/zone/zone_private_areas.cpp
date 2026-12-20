#include "zone/zone_private_areas.h"

#include "db/row_readers.h"

#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<ZonePrivateArea> makeZonePrivateArea(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("parent_zone_id") || rset.IsNull("class_path") || rset.IsNull("private_area_name") || rset.IsNull("private_area_type"))
    {
        return std::nullopt;
    }

    std::optional<std::uint16_t> dayMusic    = ReadUInt16(rset, "day_music");
    std::optional<std::uint16_t> nightMusic  = ReadUInt16(rset, "night_music");
    std::optional<std::uint16_t> battleMusic = ReadUInt16(rset, "battle_music");
    if (!dayMusic.has_value() || !nightMusic.has_value() || !battleMusic.has_value())
    {
        return std::nullopt;
    }

    return ZonePrivateArea{
        rset.Get<std::uint32_t>("id"),
        rset.Get<std::uint32_t>("parent_zone_id"),
        rset.Get<std::string>("class_path"),
        rset.Get<std::string>("private_area_name"),
        rset.Get<std::uint32_t>("private_area_type"),
        *dayMusic,
        *nightMusic,
        *battleMusic
    };
}

} // namespace

bool ZonePrivateAreasResult::Succeeded() const
{
    return error == ZonePrivateAreasError::None && dbStatus.Succeeded();
}

ZonePrivateAreasResult QueryZonePrivateAreas::GetZonePrivateAreas()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetMapZonePrivateAreasSql));
    if (rset == nullptr)
    {
        return { ZonePrivateAreasError::QueryFailed, { db::DbError::QueryFailed, "zone_private_areas query failed" }, {} };
    }

    ZonePrivateAreasResult result;
    while (rset->Next())
    {
        std::optional<ZonePrivateArea> privateArea = makeZonePrivateArea(*rset);
        if (!privateArea.has_value())
        {
            return {
                ZonePrivateAreasError::InvalidRow,
                { db::DbError::QueryFailed,
                  "zone_private_areas query returned an invalid row" },
                {}
            };
        }

        result.privateAreas.push_back(std::move(*privateArea));
    }

    return result;
}

} // namespace bahamut::map
