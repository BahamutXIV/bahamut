#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/keyed_fake_database.h"
#include "harness/require.h"
#include "route/route_loader.h"
#include "route/route_table.h"
#include "zone/zone_record.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

const std::vector<std::string> kServerZoneColumns = { "id", "server_ip", "server_port" };

Row MakeServerZoneRow(std::uint32_t id, std::string serverIp, std::uint32_t serverPort)
{
    return Row{ static_cast<std::int64_t>(id), std::move(serverIp), static_cast<std::int64_t>(serverPort) };
}

TEST_CASE("Route loader builds a route table", "[world][route-loader]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::kGetServerZoneEndpointsSql),
        kServerZoneColumns,
        { MakeServerZoneRow(193, "127.0.0.1", 1989), MakeServerZoneRow(166, "127.0.0.1", 1989), MakeServerZoneRow(184, "127.0.0.2", 1990) });

    bahamut::world::RouteTableLoadResult result = bahamut::world::LoadRouteTable();

    BAHAMUT_REQUIRE(result.Succeeded(), "route loader should build route table");
    BAHAMUT_REQUIRE(result.table.has_value(), "route loader should return route table");

    const bahamut::world::RouteTable& table        = *result.table;
    const bahamut::world::ZoneServer* firstServer  = table.GetZoneServer(193);
    const bahamut::world::ZoneServer* secondServer = table.GetZoneServer(184);

    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "route loader should query repository once");
    BAHAMUT_REQUIRE(table.ZoneCount() == 3, "route loader should preserve all zone ids");
    BAHAMUT_REQUIRE(table.ZoneServerCount() == 2, "route loader should group unique map endpoints");
    BAHAMUT_REQUIRE((firstServer != nullptr && firstServer->OwnsZone(166)), "route loader should group zones on same endpoint");
    BAHAMUT_REQUIRE((secondServer != nullptr && secondServer->Endpoint() == bahamut::ZoneEndpoint{ "127.0.0.2", 1990 }), "route loader should map second endpoint");
}

TEST_CASE("Route loader rejects empty zone rows", "[world][route-loader]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(bahamut::kGetServerZoneEndpointsSql), kServerZoneColumns, {});

    bahamut::world::RouteTableLoadResult result = bahamut::world::LoadRouteTable();

    BAHAMUT_REQUIRE(!result.Succeeded(), "route loader should reject empty zones");
    BAHAMUT_REQUIRE(result.dbStatus.Succeeded(), "empty zones should not report a database failure");
    BAHAMUT_REQUIRE(!result.table.has_value(), "empty zones should not return route table");
}

TEST_CASE("Route loader rejects a repository query failure", "[world][route-loader]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onFailure(std::string(bahamut::kGetServerZoneEndpointsSql), 0);

    bahamut::world::RouteTableLoadResult result = bahamut::world::LoadRouteTable();

    BAHAMUT_REQUIRE(!result.Succeeded(), "route loader query failure should fail");
    BAHAMUT_REQUIRE(!result.table.has_value(), "route loader query failure should not return route table");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "route loader query failure should preserve db status");
}

TEST_CASE("Route loader rejects a repository invalid row", "[world][route-loader]")
{
    ScopedKeyedFakeDatabase fake;
    Row                     row = MakeServerZoneRow(193, "127.0.0.1", 1989);
    row[1]                      = bahamut::db::testing::Cell{};
    fake.db.onSelect(std::string(bahamut::kGetServerZoneEndpointsSql), kServerZoneColumns, { row });

    bahamut::world::RouteTableLoadResult result = bahamut::world::LoadRouteTable();

    BAHAMUT_REQUIRE(!result.Succeeded(), "route loader invalid row should fail");
    BAHAMUT_REQUIRE(!result.table.has_value(), "route loader invalid row should not return route table");
}

TEST_CASE("Route builder maps a missing endpoint", "[world][route-loader]")
{
    bahamut::ServerZoneRecord missingEndpoint;
    missingEndpoint.id = 193;

    bahamut::world::RouteTableBuildResult result = bahamut::world::BuildRouteTable({ &missingEndpoint, 1 });

    BAHAMUT_REQUIRE(!result.Succeeded(), "route builder missing endpoint should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::RouteTableError::MissingEndpoint, "route builder missing endpoint should report route error");
    BAHAMUT_REQUIRE(result.zoneId == 193, "route builder missing endpoint should preserve zone id");
}

TEST_CASE("Route loader rejects a duplicate zone id", "[world][route-loader]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::kGetServerZoneEndpointsSql),
        kServerZoneColumns,
        { MakeServerZoneRow(193, "127.0.0.1", 1989), MakeServerZoneRow(193, "127.0.0.2", 1990) });

    bahamut::world::RouteTableLoadResult result = bahamut::world::LoadRouteTable();

    BAHAMUT_REQUIRE(!result.Succeeded(), "route loader duplicate zone should fail");
    BAHAMUT_REQUIRE(!result.table.has_value(), "route loader duplicate zone should not return route table");
}

} // namespace
