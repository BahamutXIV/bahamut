#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "zone/seamless_boundaries.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "region_id", "zone1_id", "zone2_id", "zone1_bounding_box_x1", "zone1_bounding_box_z1", "zone1_bounding_box_x2", "zone1_bounding_box_z2", "zone2_bounding_box_x1", "zone2_bounding_box_z1", "zone2_bounding_box_x2", "zone2_bounding_box_z2", "merge_bounding_box_x1", "merge_bounding_box_z1", "merge_bounding_box_x2", "merge_bounding_box_z2", "zone1_bounding_box_height_min", "zone1_bounding_box_height_max", "zone2_bounding_box_height_min", "zone2_bounding_box_height_max", "merge_bounding_box_height_min", "merge_bounding_box_height_max"
};

Row MakeBoundaryRow(
    std::uint32_t id       = 1,
    std::uint32_t regionId = 103,
    std::uint32_t zoneId1  = 155,
    std::uint32_t zoneId2  = 206)
{
    return Row{
        static_cast<std::int64_t>(id),
        static_cast<std::int64_t>(regionId),
        static_cast<std::int64_t>(zoneId1),
        static_cast<std::int64_t>(zoneId2),
        115.0,
        -1219.0,
        55.0,
        -1217.0,
        33.0,
        -1279.0,
        95.0,
        -1261.0,
        55.0,
        -1219.0,
        95.0,
        -1261.0,
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{}
    };
}

TEST_CASE("Seamless boundary query maps rows", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeBoundaryRow() });

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(result.Succeeded(), "seamless boundary query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "seamless boundary query should execute once");
    BAHAMUT_REQUIRE(result.boundaries.size() == 1, "seamless boundary query should map one row");

    const bahamut::map::SeamlessBoundary& boundary = result.boundaries[0];
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetMapSeamlessBoundariesSql, "seamless boundary query should use column names");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "seamless boundary query should not bind endpoint");
    BAHAMUT_REQUIRE(boundary.id == 1, "seamless boundary should map id");
    BAHAMUT_REQUIRE(boundary.regionId == 103, "seamless boundary should map region id");
    BAHAMUT_REQUIRE(boundary.zoneId1 == 155, "seamless boundary should map first zone");
    BAHAMUT_REQUIRE(boundary.zoneId2 == 206, "seamless boundary should map second zone");
    BAHAMUT_REQUIRE(boundary.zone1Box.x1 == 115.0, "seamless boundary should map zone1 x1");
    BAHAMUT_REQUIRE(boundary.zone1Box.z2 == -1217.0, "seamless boundary should map zone1 z2");
    BAHAMUT_REQUIRE(boundary.zone2Box.x1 == 33.0, "seamless boundary should map zone2 x1");
    BAHAMUT_REQUIRE(boundary.zone2Box.z1 == -1279.0, "seamless boundary should map zone2 z1");
    BAHAMUT_REQUIRE(boundary.zone2Box.x2 == 95.0, "seamless boundary should map zone2 x2");
    BAHAMUT_REQUIRE(boundary.mergeBox.z2 == -1261.0, "seamless boundary should map merge z2");
}

TEST_CASE("An empty seamless boundary query succeeds", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, {});

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty seamless boundary query should succeed");
    BAHAMUT_REQUIRE(result.boundaries.empty(), "empty seamless boundary query should return no rows");
}

TEST_CASE("Seamless boundary query failure reports query failed", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed seamless boundary query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::SeamlessBoundariesError::QueryFailed, "failed seamless boundary query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed seamless boundary query should preserve db status");
}

TEST_CASE("Seamless boundary query rejects a non-finite row as invalid", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeBoundaryRow();
    row[4]                 = std::numeric_limits<double>::quiet_NaN();
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(!result.Succeeded(), "non-finite seamless boundary row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::SeamlessBoundariesError::InvalidRow, "non-finite seamless boundary row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "non-finite seamless boundary row should report db query failed status");
}

TEST_CASE("Seamless boundary query rejects a short row as invalid", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeBoundaryRow();
    row[4]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(!result.Succeeded(), "short seamless boundary row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::SeamlessBoundariesError::InvalidRow, "short seamless boundary row should report invalid row");
}

TEST_CASE("Seamless boundary query loads NULL height band cells as no band", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeBoundaryRow() });

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(result.Succeeded(), "NULL seamless band cells should keep the row");
    BAHAMUT_REQUIRE(result.boundaries.size() == 1, "NULL seamless band cells should map one row");

    const bahamut::map::SeamlessBoundary& boundary = result.boundaries[0];
    BAHAMUT_REQUIRE((!boundary.zone1Box.heightMin.has_value() && !boundary.zone1Box.heightMax.has_value()), "NULL zone1 band cells should load as absent");
    BAHAMUT_REQUIRE((!boundary.zone2Box.heightMin.has_value() && !boundary.zone2Box.heightMax.has_value()), "NULL zone2 band cells should load as absent");
    BAHAMUT_REQUIRE((!boundary.mergeBox.heightMin.has_value() && !boundary.mergeBox.heightMax.has_value()), "NULL merge band cells should load as absent");
    BAHAMUT_REQUIRE((bahamut::map::IsHeightInSeamlessBand(-1000.0, boundary.zone2Box) && bahamut::map::IsHeightInSeamlessBand(1000.0, boundary.zone2Box)), "a box with no band should accept any height");
}

TEST_CASE("Seamless boundary query maps height band cells", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeBoundaryRow();
    row[18]                = -10.0;
    row[19]                = 10.0;
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(result.Succeeded(), "seamless band cells should keep the row");
    BAHAMUT_REQUIRE(result.boundaries.size() == 1, "seamless band cells should map one row");

    const bahamut::map::SeamlessBoundary& boundary = result.boundaries[0];
    BAHAMUT_REQUIRE((boundary.zone2Box.heightMin.has_value() && *boundary.zone2Box.heightMin == -10.0), "seamless boundary should map zone2 band floor");
    BAHAMUT_REQUIRE((boundary.zone2Box.heightMax.has_value() && *boundary.zone2Box.heightMax == 10.0), "seamless boundary should map zone2 band ceiling");
    BAHAMUT_REQUIRE((!boundary.zone1Box.heightMin.has_value() && !boundary.mergeBox.heightMax.has_value()), "seamless band cells should map only their own box");
}

TEST_CASE("Seamless boundary query rejects a non-finite band as invalid", "[map][seamless-boundaries]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeBoundaryRow();
    row[16]                = std::numeric_limits<double>::quiet_NaN();
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QuerySeamlessBoundaries repository;

    bahamut::map::SeamlessBoundariesResult result = repository.GetSeamlessBoundaries();

    BAHAMUT_REQUIRE(!result.Succeeded(), "non-finite seamless band should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::SeamlessBoundariesError::InvalidRow, "non-finite seamless band should report invalid row");
}

} // namespace
