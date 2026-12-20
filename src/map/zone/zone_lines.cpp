#include "zone/zone_lines.h"

#include "db/row_readers.h"

#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<ZoneLine> makeZoneLine(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("source_zone_id") ||
        rset.IsNull("destination_zone_id") || rset.IsNull("spawn_type"))
    {
        return std::nullopt;
    }

    std::optional<double> x1 = ReadFloat(rset, "source_bounding_box_x1");
    std::optional<double> z1 = ReadFloat(rset, "source_bounding_box_z1");
    std::optional<double> x2 = ReadFloat(rset, "source_bounding_box_x2");
    std::optional<double> z2 = ReadFloat(rset, "source_bounding_box_z2");
    if (!x1.has_value() || !z1.has_value() || !x2.has_value() || !z2.has_value())
    {
        return std::nullopt;
    }

    std::optional<double> destinationX        = ReadFloat(rset, "destination_x");
    std::optional<double> destinationY        = ReadFloat(rset, "destination_y");
    std::optional<double> destinationZ        = ReadFloat(rset, "destination_z");
    std::optional<double> destinationRotation = ReadFloat(rset, "destination_rotation");
    std::optional<double> lateralSpread       = ReadFloat(rset, "destination_lateral_spread");
    if (!destinationX.has_value() || !destinationY.has_value() || !destinationZ.has_value() ||
        !destinationRotation.has_value() || !lateralSpread.has_value())
    {
        return std::nullopt;
    }

    std::optional<double> heightMin;
    std::optional<double> heightMax;
    if (!ReadOptionalFloat(rset, "source_height_min", heightMin) ||
        !ReadOptionalFloat(rset, "source_height_max", heightMax))
    {
        return std::nullopt;
    }

    return ZoneLine{
        rset.Get<std::uint32_t>("id"),
        rset.Get<std::uint32_t>("source_zone_id"),
        ZoneLineBox{ *x1, *z1, *x2, *z2 },
        heightMin,
        heightMax,
        rset.Get<std::uint32_t>("destination_zone_id"),
        static_cast<std::uint16_t>(rset.Get<std::uint32_t>("spawn_type")),
        *destinationX,
        *destinationY,
        *destinationZ,
        *destinationRotation,
        *lateralSpread
    };
}

} // namespace

bool ZoneLinesResult::Succeeded() const
{
    return error == ZoneLinesError::None && dbStatus.Succeeded();
}

ZoneLinesResult QueryZoneLines::GetZoneLines()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetMapZoneLinesSql));
    if (rset == nullptr)
    {
        return { ZoneLinesError::QueryFailed, { db::DbError::QueryFailed, "zone_lines query failed" }, {} };
    }

    ZoneLinesResult result;
    while (rset->Next())
    {
        std::optional<ZoneLine> line = makeZoneLine(*rset);
        if (!line.has_value())
        {
            return {
                ZoneLinesError::InvalidRow,
                { db::DbError::QueryFailed, "zone_lines query returned an invalid row" },
                {}
            };
        }

        result.lines.push_back(*line);
    }

    return result;
}

} // namespace bahamut::map
