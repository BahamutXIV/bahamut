#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "zone/aetheryte_spawns.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "aetheryte_id", "position_x", "position_y", "position_z", "rotation", "zone_id"
};

Row MakeAetheryteRow(
    std::uint32_t aetheryteId = 1280001,
    std::uint32_t zoneId      = 133,
    double        x           = -407.000,
    double        y           = 42.500,
    double        z           = 337.000,
    double        rotation    = 1.25)
{
    return Row{ static_cast<std::int64_t>(aetheryteId), x, y, z, rotation, static_cast<std::int64_t>(zoneId) };
}

TEST_CASE("Aetheryte spawn query maps a row", "[map][aetheryte-spawns]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeAetheryteRow() });

    bahamut::map::QueryAetheryteSpawns repository;

    bahamut::map::AetheryteSpawnsResult result = repository.GetAetheryteSpawns();

    BAHAMUT_REQUIRE(result.Succeeded(), "aetheryte query should succeed");
    BAHAMUT_REQUIRE(result.spawns.size() == 1, "aetheryte query should map one row");

    const bahamut::map::AetheryteSpawn& spawn = result.spawns[0];
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "aetheryte query should execute once");
    BAHAMUT_REQUIRE(spawn.aetheryteId == 1280001U, "aetheryte spawn should map id");
    BAHAMUT_REQUIRE(spawn.zoneId == 133U, "aetheryte spawn should map zone id");
    BAHAMUT_REQUIRE(spawn.position.x == -407.0, "aetheryte spawn should map position x");
    BAHAMUT_REQUIRE(spawn.position.z == 337.0, "aetheryte spawn should map position z");
    BAHAMUT_REQUIRE(spawn.position.rotation == 1.25, "aetheryte spawn should map rotation");
}

TEST_CASE("An empty aetheryte spawn query succeeds", "[map][aetheryte-spawns]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, {});

    bahamut::map::QueryAetheryteSpawns repository;

    bahamut::map::AetheryteSpawnsResult result = repository.GetAetheryteSpawns();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty aetheryte query should succeed");
    BAHAMUT_REQUIRE(result.spawns.empty(), "empty aetheryte query should return no rows");
}

TEST_CASE("Aetheryte spawn query failure reports query failed", "[map][aetheryte-spawns]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::QueryAetheryteSpawns repository;

    bahamut::map::AetheryteSpawnsResult result = repository.GetAetheryteSpawns();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed aetheryte query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::AetheryteSpawnsError::QueryFailed, "failed aetheryte query should report query failed");
}

TEST_CASE("Aetheryte spawn query rejects a NaN coordinate as an invalid row", "[map][aetheryte-spawns]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeAetheryteRow();
    row[2]                 = std::nan("");
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryAetheryteSpawns repository;

    bahamut::map::AetheryteSpawnsResult result = repository.GetAetheryteSpawns();

    BAHAMUT_REQUIRE(!result.Succeeded(), "non-finite aetheryte coordinate should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::AetheryteSpawnsError::InvalidRow, "non-finite aetheryte coordinate should report invalid row");
}

TEST_CASE("Aetheryte spawn query rejects an infinite coordinate as an invalid row", "[map][aetheryte-spawns]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeAetheryteRow();
    row[1]                 = std::numeric_limits<double>::infinity();
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryAetheryteSpawns repository;

    bahamut::map::AetheryteSpawnsResult result = repository.GetAetheryteSpawns();

    BAHAMUT_REQUIRE(!result.Succeeded(), "infinite aetheryte coordinate should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::AetheryteSpawnsError::InvalidRow, "infinite aetheryte coordinate should report invalid row");
}

} // namespace
