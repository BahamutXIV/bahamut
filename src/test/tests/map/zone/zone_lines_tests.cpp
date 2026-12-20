#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "zone/zone_lines.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "source_zone_id", "source_bounding_box_x1", "source_bounding_box_z1", "source_bounding_box_x2", "source_bounding_box_z2", "source_height_min", "source_height_max", "destination_zone_id", "spawn_type", "destination_x", "destination_y", "destination_z", "destination_rotation", "destination_lateral_spread"
};

Row MakeZoneLineRow(
    std::uint32_t id                = 1,
    std::uint32_t sourceZoneId      = 154,
    std::uint32_t destinationZoneId = 171)
{
    return Row{
        static_cast<std::int64_t>(id),
        static_cast<std::int64_t>(sourceZoneId),
        755.0,
        1795.0,
        800.0,
        1852.0,
        -25.0,
        5.0,
        static_cast<std::int64_t>(destinationZoneId),
        static_cast<std::int64_t>(15),
        1923.790,
        280.162,
        -1155.275,
        -0.800,
        4.000
    };
}

TEST_CASE("Zone line query maps rows", "[map][zone-lines]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeZoneLineRow() });

    bahamut::map::QueryZoneLines repository;

    bahamut::map::ZoneLinesResult result = repository.GetZoneLines();

    BAHAMUT_REQUIRE(result.Succeeded(), "zone line query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zone line query should execute once");
    BAHAMUT_REQUIRE(result.lines.size() == 1, "zone line query should map one row");

    const bahamut::map::ZoneLine& line = result.lines[0];
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetMapZoneLinesSql, "zone line query should use column names");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "zone line query should not bind parameters");
    BAHAMUT_REQUIRE(line.id == 1, "zone line should map id");
    BAHAMUT_REQUIRE(line.sourceZoneId == 154, "zone line should map source zone");
    BAHAMUT_REQUIRE(line.destinationZoneId == 171, "zone line should map destination zone");
    BAHAMUT_REQUIRE(line.spawnType == 15, "zone line should map spawn type");
    BAHAMUT_REQUIRE(line.sourceBox.x1 == 755.0, "zone line should map box x1");
    BAHAMUT_REQUIRE(line.sourceBox.z1 == 1795.0, "zone line should map box z1");
    BAHAMUT_REQUIRE(line.sourceBox.x2 == 800.0, "zone line should map box x2");
    BAHAMUT_REQUIRE(line.sourceBox.z2 == 1852.0, "zone line should map box z2");
    BAHAMUT_REQUIRE((line.heightMin.has_value() && *line.heightMin == -25.0), "zone line should map the band floor");
    BAHAMUT_REQUIRE((line.heightMax.has_value() && *line.heightMax == 5.0), "zone line should map the band ceiling");
    BAHAMUT_REQUIRE(line.destinationX == 1923.790, "zone line should map landing x");
    BAHAMUT_REQUIRE(line.destinationY == 280.162, "zone line should map landing y");
    BAHAMUT_REQUIRE(line.destinationZ == -1155.275, "zone line should map landing z");
    BAHAMUT_REQUIRE(line.destinationRotation == -0.800, "zone line should map landing rotation");
    BAHAMUT_REQUIRE(line.lateralSpread == 4.000, "zone line should map lateral spread");
}

TEST_CASE("An empty zone line query succeeds", "[map][zone-lines]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, {});

    bahamut::map::QueryZoneLines repository;

    bahamut::map::ZoneLinesResult result = repository.GetZoneLines();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty zone line query should succeed");
    BAHAMUT_REQUIRE(result.lines.empty(), "empty zone line query should return no rows");
}

TEST_CASE("Zone line query failure reports query failed", "[map][zone-lines]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::QueryZoneLines repository;

    bahamut::map::ZoneLinesResult result = repository.GetZoneLines();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed zone line query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneLinesError::QueryFailed, "failed zone line query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed zone line query should preserve db status");
}

TEST_CASE("Zone line query rejects a non-finite row as invalid", "[map][zone-lines]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneLineRow();
    row[2]                 = std::numeric_limits<double>::quiet_NaN();
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneLines repository;

    bahamut::map::ZoneLinesResult result = repository.GetZoneLines();

    BAHAMUT_REQUIRE(!result.Succeeded(), "non-finite zone line row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneLinesError::InvalidRow, "non-finite zone line row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "non-finite zone line row should report db query failed status");
}

TEST_CASE("Zone line query rejects a non-finite height band as invalid", "[map][zone-lines]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneLineRow();
    row[6]                 = std::numeric_limits<double>::infinity();
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneLines repository;

    bahamut::map::ZoneLinesResult result = repository.GetZoneLines();

    BAHAMUT_REQUIRE(!result.Succeeded(), "non-finite zone line band should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneLinesError::InvalidRow, "non-finite zone line band should report invalid row");
}

TEST_CASE("Zone line query rejects a short row as invalid", "[map][zone-lines]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneLineRow();
    row[2]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneLines repository;

    bahamut::map::ZoneLinesResult result = repository.GetZoneLines();

    BAHAMUT_REQUIRE(!result.Succeeded(), "short zone line row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneLinesError::InvalidRow, "short zone line row should report invalid row");
}

TEST_CASE("Zone line query loads a NULL height band as no band", "[map][zone-lines]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeZoneLineRow();
    row[6]                 = Cell{};
    row[7]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });

    bahamut::map::QueryZoneLines repository;

    bahamut::map::ZoneLinesResult result = repository.GetZoneLines();

    BAHAMUT_REQUIRE(result.Succeeded(), "a NULL height band should keep the row");
    BAHAMUT_REQUIRE(result.lines.size() == 1, "a NULL height band should map one row");

    const bahamut::map::ZoneLine& line = result.lines[0];
    BAHAMUT_REQUIRE(!line.heightMin.has_value(), "a NULL band floor should load as absent");
    BAHAMUT_REQUIRE(!line.heightMax.has_value(), "a NULL band ceiling should load as absent");
    BAHAMUT_REQUIRE((bahamut::map::IsHeightInZoneLineBand(-1000.0, line) && bahamut::map::IsHeightInZoneLineBand(1000.0, line)), "a row with no band should accept any height");
}

// The zone_lines.sql rows for source zone `sourceZoneId`, parsed from the seed
// so the test guards the shipped values.
std::vector<bahamut::map::ZoneLine> SeededZoneLines(std::uint32_t sourceZoneId)
{
    std::ifstream      input(std::filesystem::current_path() / "sql" / "zone_lines.sql", std::ios::binary);
    std::ostringstream bytes;
    bytes << input.rdbuf();
    const std::string text = bytes.str();

    const std::string number  = R"re(([-0-9.]+))re";
    std::string       pattern = R"re(INSERT INTO `zone_lines` VALUES \()re";
    pattern += R"re(([0-9]+), )re" + std::to_string(sourceZoneId) + ", ";
    for (int index = 0; index < 6; ++index)
    {
        pattern += number + ", ";
    }
    pattern += R"re(([0-9]+), ([0-9]+), )re";
    for (int index = 0; index < 4; ++index)
    {
        pattern += number + ", ";
    }
    pattern += number + R"re(\);)re";
    const std::regex rowPattern(pattern);

    std::vector<bahamut::map::ZoneLine> lines;
    for (std::sregex_iterator it(text.begin(), text.end(), rowPattern), end; it != end; ++it)
    {
        const std::smatch& m = *it;

        bahamut::map::ZoneLine line;
        line.id                  = static_cast<std::uint32_t>(std::stoul(m[1].str()));
        line.sourceZoneId        = sourceZoneId;
        line.sourceBox           = { std::stod(m[2].str()), std::stod(m[3].str()), std::stod(m[4].str()), std::stod(m[5].str()) };
        line.heightMin           = std::stod(m[6].str());
        line.heightMax           = std::stod(m[7].str());
        line.destinationZoneId   = static_cast<std::uint32_t>(std::stoul(m[8].str()));
        line.spawnType           = static_cast<std::uint16_t>(std::stoul(m[9].str()));
        line.destinationX        = std::stod(m[10].str());
        line.destinationY        = std::stod(m[11].str());
        line.destinationZ        = std::stod(m[12].str());
        line.destinationRotation = std::stod(m[13].str());
        line.lateralSpread       = std::stod(m[14].str());
        lines.push_back(line);
    }
    return lines;
}

// Each Grand Company office leaves to its city through a zone line. Arriving at
// the office entry landing (160, 0, -155) must not fire it, and walking from
// the landing into the box must.
TEST_CASE("Grand Company office lines fire toward their city", "[map][zone-lines]")
{
    struct Office
    {
        std::uint32_t officeZoneId;
        std::uint32_t cityZoneId;
        double        x, y, z, rotation;
    };

    const Office offices[] = {
        { 232, 230, -420.0, 41.0, 435.0, -3.14 },
        { 233, 175, -210.0, 190.0, 25.0, 0.65 },
        { 234, 206, -180.0, 22.0, -1408.0, 1.5 },
    };

    bahamut::map::ZoneLineRegistry registry;

    for (const Office& office : offices)
    {
        const std::vector<bahamut::map::ZoneLine> lines = SeededZoneLines(office.officeZoneId);
        BAHAMUT_REQUIRE(lines.size() == 1, "zone_lines.sql should seed exactly one line per Grand Company office");
        registry.AddLine(lines[0]);
    }

    for (const Office& office : offices)
    {
        const bahamut::map::ZoneLine* line = nullptr;
        for (const bahamut::map::ZoneLine& candidate : registry.Lines())
        {
            if (candidate.sourceZoneId == office.officeZoneId)
            {
                line = &candidate;
            }
        }
        REQUIRE(line != nullptr);

        const bahamut::map::ZoneLineAction inside = registry.Evaluate(office.officeZoneId, 160.0, -148.0, 0.0);
        BAHAMUT_REQUIRE((inside.kind == bahamut::map::ZoneLineActionKind::ZoneChange && inside.destinationZoneId == office.cityZoneId && inside.spawnType == 15 && std::abs(inside.destinationX - office.x) < 0.001 && std::abs(inside.destinationY - office.y) < 0.001 && std::abs(inside.destinationZ - office.z) < 0.001 && std::abs(inside.destinationRotation - office.rotation) < 0.001), "an office position inside the box should fire toward its city landing");

        const bahamut::map::ZoneLineAction arrival = registry.Evaluate(office.officeZoneId, 160.0, -155.0, 0.0);
        BAHAMUT_REQUIRE(arrival.kind == bahamut::map::ZoneLineActionKind::None, "arriving at the office entry landing should not fire the exit");

        const bahamut::map::ZoneLineAction walkIn =
            registry.Evaluate(office.officeZoneId, 160.0, -148.0, 0.0, true, 160.0, -155.0);
        BAHAMUT_REQUIRE((walkIn.kind == bahamut::map::ZoneLineActionKind::ZoneChange && walkIn.destinationZoneId == office.cityZoneId), "walking from the entry landing into the box should fire the exit");

        const bahamut::map::ZoneLineAction aloft = registry.Evaluate(office.officeZoneId, 160.0, -148.0, 10.0);
        BAHAMUT_REQUIRE(aloft.kind == bahamut::map::ZoneLineActionKind::None, "a position above the height band should not fire the exit");

        // The city landing, across its spread, sits in no line of the city zone.
        for (const double lateralSample : { -1.0, 0.0, 1.0 })
        {
            const bahamut::map::CharacterPosition landing = bahamut::map::ZoneLineLanding(*line, lateralSample);
            BAHAMUT_REQUIRE(registry.Evaluate(office.cityZoneId, landing.x, landing.z, landing.y).kind == bahamut::map::ZoneLineActionKind::None, "a city landing should not fire a zone line");
        }
    }
}

} // namespace
