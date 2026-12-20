#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "zone/zone_entrances.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "zone_id", "private_area_name", "spawn_type", "spawn_x", "spawn_y", "spawn_z", "spawn_rotation"
};

Row MakeZoneEntranceRow(
    std::uint32_t id,
    std::uint32_t zoneId,
    Cell          privateAreaName,
    std::uint32_t spawnType,
    double        x,
    double        y,
    double        z,
    double        rotation)
{
    return Row{
        static_cast<std::int64_t>(id),
        static_cast<std::int64_t>(zoneId),
        std::move(privateAreaName),
        static_cast<std::int64_t>(spawnType),
        x,
        y,
        z,
        rotation
    };
}

TEST_CASE("Zone entrance query maps rows", "[map][zone-entrances]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZoneEntranceRow(1, 155, Cell{}, 15, 58.92, 4.0, -1219.07, 0.52), MakeZoneEntranceRow(8, 230, std::string("PrivateAreaMasterPast"), 15, -838.1, 6.0, 231.94, 1.1) });

    bahamut::map::QueryZoneEntrances  repository;
    bahamut::map::ZoneEntrancesResult result = repository.GetZoneEntrances();

    BAHAMUT_REQUIRE(result.Succeeded(), "zone entrance query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zone entrance query should execute once");
    BAHAMUT_REQUIRE(result.entrances.size() == 2, "zone entrance query should map two rows");

    const bahamut::map::ZoneEntrance& first  = result.entrances[0];
    const bahamut::map::ZoneEntrance& second = result.entrances[1];

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetMapZoneEntrancesSql, "zone entrance query should use Project spawnlocation columns");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "zone entrance query should not bind endpoint");
    BAHAMUT_REQUIRE(first.id == 1, "zone entrance should map id");
    BAHAMUT_REQUIRE(first.zoneId == 155, "zone entrance should map zone id");
    BAHAMUT_REQUIRE(!first.privateAreaName.has_value(), "zone entrance should map null private area");
    BAHAMUT_REQUIRE(first.privateAreaType == 1, "zone entrance should preserve default private area type");
    BAHAMUT_REQUIRE(first.spawnType == 15, "zone entrance should map spawn type");
    BAHAMUT_REQUIRE(first.position.x == 58.92, "zone entrance should map spawn x");
    BAHAMUT_REQUIRE(first.position.y == 4.0, "zone entrance should map spawn y");
    BAHAMUT_REQUIRE(first.position.z == -1219.07, "zone entrance should map spawn z");
    BAHAMUT_REQUIRE(first.position.rotation == 0.52, "zone entrance should map spawn rotation");
    BAHAMUT_REQUIRE((second.privateAreaName.has_value() && *second.privateAreaName == "PrivateAreaMasterPast"), "zone entrance should map private area name");
}

TEST_CASE("Zone entrance query maps an empty private area to none", "[map][zone-entrances]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZoneEntranceRow(1, 155, std::string(""), 15, 1.0, 2.0, 3.0, 4.0) });

    bahamut::map::QueryZoneEntrances  repository;
    bahamut::map::ZoneEntrancesResult result = repository.GetZoneEntrances();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty private area zone entrance query should succeed");
    BAHAMUT_REQUIRE(result.entrances.size() == 1, "empty private area query should return row");
    BAHAMUT_REQUIRE(!result.entrances[0].privateAreaName.has_value(), "empty private area should map to no private area");
}

TEST_CASE("An empty zone entrance query succeeds", "[map][zone-entrances]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, {});

    bahamut::map::QueryZoneEntrances  repository;
    bahamut::map::ZoneEntrancesResult result = repository.GetZoneEntrances();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty zone entrance query should succeed");
    BAHAMUT_REQUIRE(result.entrances.empty(), "empty zone entrance query should return no entrances");
}

TEST_CASE("Zone entrance query failure reports query failed", "[map][zone-entrances]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::QueryZoneEntrances  repository;
    bahamut::map::ZoneEntrancesResult result = repository.GetZoneEntrances();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed zone entrance query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneEntrancesError::QueryFailed, "failed zone entrance query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed zone entrance query should preserve db status");
    BAHAMUT_REQUIRE(result.entrances.empty(), "failed zone entrance query should return no entrances");
}

TEST_CASE("Zone entrance query rejects an invalid row", "[map][zone-entrances]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneEntranceRow(1, 155, Cell{}, 15, 1.0, 2.0, 3.0, 4.0);
    row[3]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneEntrances  repository;
    bahamut::map::ZoneEntrancesResult result = repository.GetZoneEntrances();

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid zone entrance row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneEntrancesError::InvalidRow, "invalid zone entrance row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid zone entrance row should report db query failed status");
}

TEST_CASE("Zone entrance query rejects a spawn type overflow as an invalid row", "[map][zone-entrances]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZoneEntranceRow(1, 155, Cell{}, 300, 1.0, 2.0, 3.0, 4.0) });

    bahamut::map::QueryZoneEntrances  repository;
    bahamut::map::ZoneEntrancesResult result = repository.GetZoneEntrances();

    BAHAMUT_REQUIRE(!result.Succeeded(), "overflow zone entrance row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneEntrancesError::InvalidRow, "overflow zone entrance row should report invalid row");
}

} // namespace
