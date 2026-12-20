#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "zone/zone_private_areas.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "parent_zone_id", "class_path", "private_area_name", "private_area_type", "day_music", "night_music", "battle_music"
};

Row MakeZonePrivateAreaRow(
    std::uint32_t id,
    std::uint32_t parentZoneId,
    std::string   classPath,
    std::string   privateAreaName,
    std::uint32_t privateAreaType,
    std::uint32_t dayMusic,
    std::uint32_t nightMusic,
    std::uint32_t battleMusic)
{
    return Row{
        static_cast<std::int64_t>(id),
        static_cast<std::int64_t>(parentZoneId),
        std::move(classPath),
        std::move(privateAreaName),
        static_cast<std::int64_t>(privateAreaType),
        static_cast<std::int64_t>(dayMusic),
        static_cast<std::int64_t>(nightMusic),
        static_cast<std::int64_t>(battleMusic)
    };
}

TEST_CASE("Zone private area query maps rows", "[map][zone-private-areas]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZonePrivateAreaRow(8, 175, "/Area/PrivateArea/PrivateAreaMasterPast", "PrivateAreaMasterPast", 3, 66, 0, 0), MakeZonePrivateAreaRow(10, 180, "/Area/PrivateArea/PrivateAreaMasterBranch", "PrivateAreaMasterMarket", 102, 48, 48, 48) });

    bahamut::map::QueryZonePrivateAreas  repository;
    bahamut::map::ZonePrivateAreasResult result = repository.GetZonePrivateAreas();

    BAHAMUT_REQUIRE(result.Succeeded(), "zone private area query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zone private area query should execute once");
    BAHAMUT_REQUIRE(result.privateAreas.size() == 2, "zone private area query should map two rows");

    const bahamut::map::ZonePrivateArea& first  = result.privateAreas[0];
    const bahamut::map::ZonePrivateArea& second = result.privateAreas[1];

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetMapZonePrivateAreasSql, "zone private area query should use Project private area columns");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "zone private area query should not bind endpoint");
    BAHAMUT_REQUIRE(first.id == 8, "zone private area should map id");
    BAHAMUT_REQUIRE(first.parentZoneId == 175, "zone private area should map parent zone");
    BAHAMUT_REQUIRE(first.classPath == "/Area/PrivateArea/PrivateAreaMasterPast", "zone private area should map class path");
    BAHAMUT_REQUIRE(first.privateAreaName == "PrivateAreaMasterPast", "zone private area should map private area name");
    BAHAMUT_REQUIRE(first.privateAreaType == 3, "zone private area should map private area type");
    BAHAMUT_REQUIRE(first.dayMusic == 66, "zone private area should map day music");
    BAHAMUT_REQUIRE(first.nightMusic == 0, "zone private area should map night music");
    BAHAMUT_REQUIRE(first.battleMusic == 0, "zone private area should map battle music");
    BAHAMUT_REQUIRE(second.privateAreaType == 102, "zone private area should map market type");
}

TEST_CASE("Empty zone private area query succeeds", "[map][zone-private-areas]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, {});

    bahamut::map::QueryZonePrivateAreas  repository;
    bahamut::map::ZonePrivateAreasResult result = repository.GetZonePrivateAreas();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty zone private area query should succeed");
    BAHAMUT_REQUIRE(result.privateAreas.empty(), "empty zone private area query should return no rows");
}

TEST_CASE("Zone private area query failure maps to QueryFailed", "[map][zone-private-areas]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::QueryZonePrivateAreas  repository;
    bahamut::map::ZonePrivateAreasResult result = repository.GetZonePrivateAreas();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed zone private area query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZonePrivateAreasError::QueryFailed, "failed zone private area query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed zone private area query should preserve db status");
    BAHAMUT_REQUIRE(result.privateAreas.empty(), "failed zone private area query should return no rows");
}

TEST_CASE("Zone private area query maps a null type column to InvalidRow", "[map][zone-private-areas]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZonePrivateAreaRow(8, 175, "/Area/PrivateArea/PrivateAreaMasterPast", "PrivateAreaMasterPast", 3, 66, 0, 0);
    row[4]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZonePrivateAreas  repository;
    bahamut::map::ZonePrivateAreasResult result = repository.GetZonePrivateAreas();

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid zone private area row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZonePrivateAreasError::InvalidRow, "invalid zone private area row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid zone private area row should report db query failed status");
}

TEST_CASE("Zone private area query maps an overflowing music id to InvalidRow", "[map][zone-private-areas]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZonePrivateAreaRow(8, 175, "/Area/PrivateArea/PrivateAreaMasterPast", "PrivateAreaMasterPast", 3, 70000, 0, 0) });

    bahamut::map::QueryZonePrivateAreas  repository;
    bahamut::map::ZonePrivateAreasResult result = repository.GetZonePrivateAreas();

    BAHAMUT_REQUIRE(!result.Succeeded(), "overflow zone private area row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZonePrivateAreasError::InvalidRow, "overflow zone private area row should report invalid row");
}

} // namespace
