#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "route/route_table.h"
#include "zone/zone_ownership.h"
#include "zone/zone_record.h"

namespace
{

std::vector<bahamut::ServerZoneRecord> MakeZoneRecords()
{
    return {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 166, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } },
        { 200, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };
}

TEST_CASE("Route table groups zones by server endpoint", "[world][route]")
{
    std::vector<bahamut::ServerZoneRecord> records = MakeZoneRecords();
    bahamut::world::RouteTableBuildResult  result  = bahamut::world::BuildRouteTable(records);

    BAHAMUT_REQUIRE(result.Succeeded(), "route table should build from valid zones records");

    const bahamut::world::RouteTable& table       = *result.table;
    const bahamut::world::ZoneServer* limsaServer = table.GetZoneServer(193);
    const bahamut::world::ZoneServer* uldahServer = table.GetZoneServer(184);

    BAHAMUT_REQUIRE((limsaServer != nullptr && uldahServer != nullptr), "route table should find known zones");

    BAHAMUT_REQUIRE(table.ZoneServerCount() == 2, "route table should group by unique endpoint");
    BAHAMUT_REQUIRE(table.ZoneCount() == 4, "route table should track all zone ids");
    BAHAMUT_REQUIRE(limsaServer->Endpoint().serverIp == "127.0.0.1", "first endpoint should own zone 193");
    BAHAMUT_REQUIRE(limsaServer->OwnsZone(166), "first endpoint should also own zone 166");
    BAHAMUT_REQUIRE(uldahServer->Endpoint().serverIp == "127.0.0.2", "second endpoint should own zone 184");
    BAHAMUT_REQUIRE(table.GetZoneServer(999) == nullptr, "unknown zones should not resolve");
}

TEST_CASE("Route table rejects bad rows", "[world][route]")
{
    std::vector<bahamut::ServerZoneRecord> missingEndpoint = {
        { 193, std::nullopt }
    };

    bahamut::world::RouteTableBuildResult missingResult = bahamut::world::BuildRouteTable(missingEndpoint);
    BAHAMUT_REQUIRE(!missingResult.Succeeded(), "route table should reject missing endpoint");

    std::vector<bahamut::ServerZoneRecord> duplicate = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 193, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };

    bahamut::world::RouteTableBuildResult duplicateResult = bahamut::world::BuildRouteTable(duplicate);
    BAHAMUT_REQUIRE(missingResult.error == bahamut::world::RouteTableError::MissingEndpoint, "missing endpoint error should be explicit");
    BAHAMUT_REQUIRE(!duplicateResult.Succeeded(), "route table should reject duplicate zone id");
    BAHAMUT_REQUIRE(duplicateResult.error == bahamut::world::RouteTableError::DuplicateZoneId, "duplicate zone error should be explicit");
    BAHAMUT_REQUIRE(duplicateResult.zoneId == 193, "duplicate result should preserve failing zone id");
}

TEST_CASE("Map zone ownership filters by the bind endpoint", "[world][route]")
{
    std::vector<bahamut::ServerZoneRecord> records = MakeZoneRecords();
    bahamut::ZoneEndpoint                  bindEndpoint{ "127.0.0.1", 1989 };

    bahamut::map::ZoneOwnership ownership = bahamut::map::BuildZoneOwnership(bindEndpoint, records);

    BAHAMUT_REQUIRE(ownership.BindEndpoint() == bindEndpoint, "map ownership should preserve bind endpoint");
    BAHAMUT_REQUIRE(ownership.ZoneIds().size() == 2, "map ownership should include only matching zones");
    BAHAMUT_REQUIRE(ownership.OwnsZone(193), "map endpoint should own zone 193");
    BAHAMUT_REQUIRE(ownership.OwnsZone(166), "map endpoint should own zone 166");
    BAHAMUT_REQUIRE(!ownership.OwnsZone(184), "map endpoint should not own another endpoint's zone");
}

TEST_CASE("Zone endpoint formatting matches the key shape", "[world][route]")
{
    bahamut::ZoneEndpoint endpoint{ "127.0.0.1", 1989 };
    BAHAMUT_REQUIRE(bahamut::FormatZoneEndpoint(endpoint) == "127.0.0.1:1989", "zone endpoint formatting should match the expected key shape");
}

} // namespace
