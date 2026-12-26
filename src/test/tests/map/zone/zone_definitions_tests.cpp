#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "zone/zone_definitions.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "zone_name", "place_name", "region_id", "class_path", "day_music", "night_music", "battle_music", "is_isolated", "is_inn", "can_ride_chocobo", "can_stealth", "is_instance_raid", "load_nav_mesh", "is_ward"
};

bahamut::ZoneEndpoint MakeBindEndpoint()
{
    return { "127.0.0.1", 1989 };
}

Row MakeZoneDefinitionRow(
    std::uint32_t id,
    std::string   zoneName,
    std::uint32_t regionId,
    std::string   classPath,
    std::string   placeName = {})
{
    return Row{
        static_cast<std::int64_t>(id),
        std::move(zoneName),
        std::move(placeName),
        static_cast<std::int64_t>(regionId),
        std::move(classPath),
        static_cast<std::int64_t>(60),
        static_cast<std::int64_t>(61),
        static_cast<std::int64_t>(21),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(0)
    };
}

TEST_CASE("Zone definition query maps rows and binds the endpoint", "[map][zone-definitions]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZoneDefinitionRow(128, "sea0Field01", 101, "/Area/Zone/ZoneMasterSeaS0", "Lower La Noscea"), MakeZoneDefinitionRow(193, "ocn0Battle02", 111, "/Area/Zone/ZoneMasterBattleOcnO0") });

    bahamut::map::QueryZoneDefinitions repository(MakeBindEndpoint());

    bahamut::map::ZoneDefinitionsResult result = repository.GetZoneDefinitions();

    BAHAMUT_REQUIRE(result.Succeeded(), "zone definition query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zone definition query should execute once");
    BAHAMUT_REQUIRE(result.zones.size() == 2, "zone definition query should map two rows");

    const auto&                         params = fake.db.calls[0].params;
    const bahamut::map::ZoneDefinition& zone   = result.zones[0];

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetMapZoneDefinitionsSql, "zone definition query should use Project zone columns");
    BAHAMUT_REQUIRE(params.size() == 2, "zone definition query should bind endpoint");
    BAHAMUT_REQUIRE(ParamAs<std::string>(params[0]) == "127.0.0.1", "zone definition query should bind serverIp");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(params[1]) == 1989, "zone definition query should bind serverPort");
    BAHAMUT_REQUIRE(zone.id == 128, "zone definition should map id");
    BAHAMUT_REQUIRE(zone.zoneName == "sea0Field01", "zone definition should map zoneName");
    BAHAMUT_REQUIRE(zone.placeName == "Lower La Noscea", "zone definition should map placeName");
    BAHAMUT_REQUIRE(zone.regionId == 101, "zone definition should map regionId");
    BAHAMUT_REQUIRE(zone.classPath == "/Area/Zone/ZoneMasterSeaS0", "zone definition should map classPath");
    BAHAMUT_REQUIRE(zone.dayMusic == 60, "zone definition should map dayMusic");
    BAHAMUT_REQUIRE(zone.nightMusic == 61, "zone definition should map nightMusic");
    BAHAMUT_REQUIRE(zone.battleMusic == 21, "zone definition should map battleMusic");
    BAHAMUT_REQUIRE(zone.isIsolated, "zone definition should map isIsolated");
    BAHAMUT_REQUIRE(!zone.isInn, "zone definition should map isInn");
    BAHAMUT_REQUIRE(zone.canRideChocobo, "zone definition should map canRideChocobo");
    BAHAMUT_REQUIRE(!zone.canStealth, "zone definition should map canStealth");
    BAHAMUT_REQUIRE(zone.isInstanceRaid, "zone definition should map isInstanceRaid");
    BAHAMUT_REQUIRE(!zone.loadNavMesh, "zone definition should map loadNavMesh");
}

TEST_CASE("Unscoped zone definition query maps rows without binding an endpoint", "[map][zone-definitions]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZoneDefinitionRow(184, "wil0Battle01", 110, "/Area/Zone/ZoneMasterBattleWilW0") });

    bahamut::map::QueryZoneDefinitions repository;

    bahamut::map::ZoneDefinitionsResult result = repository.GetZoneDefinitions();

    BAHAMUT_REQUIRE(result.Succeeded(), "unscoped zone definition query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "unscoped zone definition query should execute once");
    BAHAMUT_REQUIRE(result.zones.size() == 1, "unscoped zone definition query should map rows");

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetAllMapZoneDefinitionsSql, "unscoped zone definition query should use all concrete zone SQL");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "unscoped zone definition query should not bind endpoint");
    BAHAMUT_REQUIRE(result.zones[0].id == 184, "unscoped zone definition query should preserve zone id");
}

TEST_CASE("An empty zone definition query succeeds", "[map][zone-definitions]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, {});

    bahamut::map::QueryZoneDefinitions repository(MakeBindEndpoint());

    bahamut::map::ZoneDefinitionsResult result = repository.GetZoneDefinitions();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty zone definition query should succeed");
    BAHAMUT_REQUIRE(result.zones.empty(), "empty zone definition query should return no zones");
}

TEST_CASE("Zone definition query failure reports query failed", "[map][zone-definitions]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::QueryZoneDefinitions repository(MakeBindEndpoint());

    bahamut::map::ZoneDefinitionsResult result = repository.GetZoneDefinitions();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed zone definition query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneDefinitionsError::QueryFailed, "failed zone definition query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed zone definition query should preserve db status");
    BAHAMUT_REQUIRE(result.zones.empty(), "failed zone definition query should return no zones");
}

TEST_CASE("Zone definition query rejects an invalid row", "[map][zone-definitions]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneDefinitionRow(128, "sea0Field01", 101, "/Area/Zone/ZoneMasterSeaS0");
    row[3]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneDefinitions repository(MakeBindEndpoint());

    bahamut::map::ZoneDefinitionsResult result = repository.GetZoneDefinitions();

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid zone definition row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneDefinitionsError::InvalidRow, "invalid zone definition row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid zone definition row should report db query failed status");
}

TEST_CASE("Zone definition query rejects a music overflow as an invalid row", "[map][zone-definitions]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneDefinitionRow(128, "sea0Field01", 101, "/Area/Zone/ZoneMasterSeaS0");
    row[5]                 = static_cast<std::int64_t>(70000);
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneDefinitions repository(MakeBindEndpoint());

    bahamut::map::ZoneDefinitionsResult result = repository.GetZoneDefinitions();

    BAHAMUT_REQUIRE(!result.Succeeded(), "overflow zone definition row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneDefinitionsError::InvalidRow, "overflow zone definition row should report invalid row");
}

TEST_CASE("Zone definition query rejects an invalid boolean as an invalid row", "[map][zone-definitions]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneDefinitionRow(128, "sea0Field01", 101, "/Area/Zone/ZoneMasterSeaS0");
    row[8]                 = static_cast<std::int64_t>(2);
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneDefinitions repository(MakeBindEndpoint());

    bahamut::map::ZoneDefinitionsResult result = repository.GetZoneDefinitions();

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid boolean zone definition row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneDefinitionsError::InvalidRow, "invalid boolean zone definition row should report invalid row");
}

} // namespace
