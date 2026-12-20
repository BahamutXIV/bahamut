#include "zone/seamless_boundaries.h"

#include "db/row_readers.h"

#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<SeamlessBoundaryBox> readBox(const db::ResultSet& rset, const std::string& prefix)
{
    std::optional<double> x1 = ReadFloat(rset, prefix + "_x1");
    std::optional<double> z1 = ReadFloat(rset, prefix + "_z1");
    std::optional<double> x2 = ReadFloat(rset, prefix + "_x2");
    std::optional<double> z2 = ReadFloat(rset, prefix + "_z2");
    if (!x1.has_value() || !z1.has_value() || !x2.has_value() || !z2.has_value())
    {
        return std::nullopt;
    }

    SeamlessBoundaryBox box{ *x1, *z1, *x2, *z2, std::nullopt, std::nullopt };
    if (!ReadOptionalFloat(rset, prefix + "_height_min", box.heightMin) ||
        !ReadOptionalFloat(rset, prefix + "_height_max", box.heightMax))
    {
        return std::nullopt;
    }

    return box;
}

[[nodiscard]] std::optional<SeamlessBoundary> makeSeamlessBoundary(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("region_id") || rset.IsNull("zone1_id") || rset.IsNull("zone2_id"))
    {
        return std::nullopt;
    }

    std::optional<SeamlessBoundaryBox> zone1Box = readBox(rset, "zone1_bounding_box");
    std::optional<SeamlessBoundaryBox> zone2Box = readBox(rset, "zone2_bounding_box");
    std::optional<SeamlessBoundaryBox> mergeBox = readBox(rset, "merge_bounding_box");

    if (!zone1Box.has_value() || !zone2Box.has_value() || !mergeBox.has_value())
    {
        return std::nullopt;
    }

    return SeamlessBoundary{
        rset.Get<std::uint32_t>("id"),
        rset.Get<std::uint32_t>("region_id"),
        rset.Get<std::uint32_t>("zone1_id"),
        rset.Get<std::uint32_t>("zone2_id"),
        *zone1Box,
        *zone2Box,
        *mergeBox
    };
}

} // namespace

bool SeamlessBoundariesResult::Succeeded() const
{
    return error == SeamlessBoundariesError::None && dbStatus.Succeeded();
}

SeamlessBoundariesResult QuerySeamlessBoundaries::GetSeamlessBoundaries()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetMapSeamlessBoundariesSql));
    if (rset == nullptr)
    {
        return { SeamlessBoundariesError::QueryFailed, { db::DbError::QueryFailed, "seamless_zone_change_bounds query failed" }, {} };
    }

    SeamlessBoundariesResult result;
    while (rset->Next())
    {
        std::optional<SeamlessBoundary> boundary = makeSeamlessBoundary(*rset);
        if (!boundary.has_value())
        {
            return {
                SeamlessBoundariesError::InvalidRow,
                { db::DbError::QueryFailed,
                  "seamless_zone_change_bounds query returned an invalid row" },
                {}
            };
        }

        result.boundaries.push_back(*boundary);
    }

    return result;
}

} // namespace bahamut::map
