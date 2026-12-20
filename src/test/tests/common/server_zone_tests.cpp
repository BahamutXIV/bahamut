#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "zone/server_zone.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = { "id", "server_ip", "server_port" };

Row MakeServerZoneRow(std::uint32_t id, std::string serverIp, std::uint32_t serverPort)
{
    return Row{ static_cast<std::int64_t>(id), std::move(serverIp), static_cast<std::int64_t>(serverPort) };
}

TEST_CASE("Server zones query maps rows", "[common][server-zone]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeServerZoneRow(193, "127.0.0.1", 1989), MakeServerZoneRow(184, "127.0.0.2", 1990) });

    bahamut::ServerZoneRecordsResult result = bahamut::GetServerZones();

    BAHAMUT_REQUIRE(result.Succeeded(), "zones query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zones should execute one query");
    BAHAMUT_REQUIRE(result.records.size() == 2, "zones should map two records");

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::kGetServerZoneEndpointsSql, "zones should use Project endpoint columns");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "zones should not bind parameters");
    BAHAMUT_REQUIRE(result.records[0].id == 193, "zones should map first zone id");
    BAHAMUT_REQUIRE(result.records[0].endpoint.has_value(), "zones should map first endpoint");
    BAHAMUT_REQUIRE(result.records[0].endpoint->serverIp == "127.0.0.1", "zones should map serverIp");
    BAHAMUT_REQUIRE(result.records[0].endpoint->serverPort == 1989, "zones should map serverPort");
    BAHAMUT_REQUIRE(result.records[1].id == 184, "zones should map second zone id");
}

TEST_CASE("An empty server zones query succeeds", "[common][server-zone]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, {});

    bahamut::ServerZoneRecordsResult result = bahamut::GetServerZones();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty zones query should still succeed");
    BAHAMUT_REQUIRE(result.records.empty(), "empty zones query should return no records");
}

TEST_CASE("Server zones query failure maps to query failed", "[common][server-zone]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::ServerZoneRecordsResult result = bahamut::GetServerZones();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed zones query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::ServerZoneRepositoryError::QueryFailed, "failed zones query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed zones query should preserve db status");
    BAHAMUT_REQUIRE(result.records.empty(), "failed zones query should return no records");
}

TEST_CASE("Server zones invalid row maps to invalid row", "[common][server-zone]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeServerZoneRow(193, "127.0.0.1", 1989);
    row[2]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::ServerZoneRecordsResult result = bahamut::GetServerZones();

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid zones row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::ServerZoneRepositoryError::InvalidRow, "invalid zones row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid zones row should report db query failed status");
}

TEST_CASE("Server zones port overflow maps to invalid row", "[common][server-zone]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeServerZoneRow(193, "127.0.0.1", 70000) });

    bahamut::ServerZoneRecordsResult result = bahamut::GetServerZones();

    BAHAMUT_REQUIRE(!result.Succeeded(), "overflow serverPort row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::ServerZoneRepositoryError::InvalidRow, "overflow serverPort row should report invalid row");
}

} // namespace
