#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/keyed_fake_database.h"
#include "harness/require.h"
#include "zone/zone_ownership_loader.h"
#include "zone/zone_record.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

const std::vector<std::string> kServerZoneColumns = { "id", "server_ip", "server_port" };

Row MakeServerZoneRow(std::uint32_t id, std::string serverIp, std::uint32_t serverPort)
{
    return Row{ static_cast<std::int64_t>(id), std::move(serverIp), static_cast<std::int64_t>(serverPort) };
}

TEST_CASE("Zone ownership loader keeps only the zones on the bind endpoint", "[map][zone-ownership-loader]")
{
    bahamut::ZoneEndpoint   bindEndpoint{ "127.0.0.1", 1989 };
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::kGetServerZoneEndpointsSql),
        kServerZoneColumns,
        { MakeServerZoneRow(193, "127.0.0.1", 1989), MakeServerZoneRow(166, "127.0.0.1", 1989), MakeServerZoneRow(184, "127.0.0.2", 1990) });

    bahamut::map::ZoneOwnershipLoadResult result = bahamut::map::LoadZoneOwnership(bindEndpoint);

    BAHAMUT_REQUIRE(result.Succeeded(), "zone ownership loader should succeed");
    BAHAMUT_REQUIRE(result.ownership.has_value(), "zone ownership loader should return ownership");

    const bahamut::map::ZoneOwnership& ownership = *result.ownership;

    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zone ownership loader should query repository once");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneOwnershipLoadError::None, "zone ownership loader success should report no error");
    BAHAMUT_REQUIRE(ownership.BindEndpoint() == bindEndpoint, "zone ownership loader should preserve bind endpoint");
    BAHAMUT_REQUIRE(ownership.ZoneIds().size() == 2, "zone ownership loader should include only matching zones");
    BAHAMUT_REQUIRE(ownership.OwnsZone(193), "zone ownership loader should own first matching zone");
    BAHAMUT_REQUIRE(ownership.OwnsZone(166), "zone ownership loader should own second matching zone");
    BAHAMUT_REQUIRE(!ownership.OwnsZone(184), "zone ownership loader should ignore other endpoints");
}

TEST_CASE("Zone ownership loader rejects an empty zone table", "[map][zone-ownership-loader]")
{
    bahamut::ZoneEndpoint   bindEndpoint{ "127.0.0.1", 1989 };
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(bahamut::kGetServerZoneEndpointsSql), kServerZoneColumns, {});

    bahamut::map::ZoneOwnershipLoadResult result = bahamut::map::LoadZoneOwnership(bindEndpoint);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone ownership loader should reject empty zones");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneOwnershipLoadError::NoZones, "empty zones should report no zones");
    BAHAMUT_REQUIRE(result.repositoryError == bahamut::ServerZoneRepositoryError::None, "empty zones should not blame repository row parsing");
    BAHAMUT_REQUIRE(!result.ownership.has_value(), "empty zones should not return ownership");
}

TEST_CASE("Zone ownership loader rejects a bind endpoint with no zones", "[map][zone-ownership-loader]")
{
    bahamut::ZoneEndpoint   bindEndpoint{ "127.0.0.1", 1989 };
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(bahamut::kGetServerZoneEndpointsSql), kServerZoneColumns, { MakeServerZoneRow(184, "127.0.0.2", 1990) });

    bahamut::map::ZoneOwnershipLoadResult result = bahamut::map::LoadZoneOwnership(bindEndpoint);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone ownership loader should reject missing endpoint assignment");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneOwnershipLoadError::NoZonesForEndpoint, "missing endpoint assignment should report no zones for endpoint");
    BAHAMUT_REQUIRE(!result.ownership.has_value(), "missing endpoint assignment should not return ownership");
}

TEST_CASE("Zone ownership loader maps a repository query failure", "[map][zone-ownership-loader]")
{
    bahamut::ZoneEndpoint   bindEndpoint{ "127.0.0.1", 1989 };
    ScopedKeyedFakeDatabase fake;
    fake.db.onFailure(std::string(bahamut::kGetServerZoneEndpointsSql), 0);

    bahamut::map::ZoneOwnershipLoadResult result = bahamut::map::LoadZoneOwnership(bindEndpoint);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone ownership loader query failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneOwnershipLoadError::QueryFailed, "zone ownership loader query failure should map to query failed");
    BAHAMUT_REQUIRE(result.repositoryError == bahamut::ServerZoneRepositoryError::QueryFailed, "zone ownership loader query failure should preserve repository error");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "zone ownership loader query failure should preserve db status");
}

TEST_CASE("Zone ownership loader maps a repository invalid row", "[map][zone-ownership-loader]")
{
    bahamut::ZoneEndpoint   bindEndpoint{ "127.0.0.1", 1989 };
    ScopedKeyedFakeDatabase fake;
    Row                     row = MakeServerZoneRow(193, "127.0.0.1", 1989);
    row[1]                      = Cell{};
    fake.db.onSelect(std::string(bahamut::kGetServerZoneEndpointsSql), kServerZoneColumns, { row });

    bahamut::map::ZoneOwnershipLoadResult result = bahamut::map::LoadZoneOwnership(bindEndpoint);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone ownership loader invalid row should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneOwnershipLoadError::InvalidRow, "zone ownership loader invalid row should map to invalid row");
    BAHAMUT_REQUIRE(result.repositoryError == bahamut::ServerZoneRepositoryError::InvalidRow, "zone ownership loader invalid row should preserve repository error");
}

TEST_CASE("Zone ownership loader deduplicates repeated matching zones", "[map][zone-ownership-loader]")
{
    bahamut::ZoneEndpoint   bindEndpoint{ "127.0.0.1", 1989 };
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::kGetServerZoneEndpointsSql),
        kServerZoneColumns,
        { MakeServerZoneRow(193, "127.0.0.1", 1989), MakeServerZoneRow(193, "127.0.0.1", 1989) });

    bahamut::map::ZoneOwnershipLoadResult result = bahamut::map::LoadZoneOwnership(bindEndpoint);

    BAHAMUT_REQUIRE(result.Succeeded(), "zone ownership loader should tolerate duplicate matching rows");
    BAHAMUT_REQUIRE(result.ownership.has_value(), "duplicate matching rows should still return ownership");

    BAHAMUT_REQUIRE(result.ownership->ZoneIds().size() == 1, "zone ownership should deduplicate matching zone ids");
}

} // namespace
