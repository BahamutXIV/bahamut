#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/keyed_fake_database.h"
#include "group/retainer_group_manager.h"
#include "harness/require.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

const std::vector<std::string> kRetainerColumns = {
    "id", "name", "actor_class_id", "cd_id_offset", "place_name", "conditions", "level"
};

Row MakeRetainerRow(
    std::uint32_t id,
    std::string   name,
    std::uint32_t actorClassId,
    std::uint32_t cdIDOffset,
    std::uint32_t placeName,
    std::uint32_t conditions,
    std::uint32_t level)
{
    return Row{
        static_cast<std::int64_t>(id),
        std::move(name),
        static_cast<std::int64_t>(actorClassId),
        static_cast<std::int64_t>(cdIDOffset),
        static_cast<std::int64_t>(placeName),
        static_cast<std::int64_t>(conditions),
        static_cast<std::int64_t>(level)
    };
}

TEST_CASE("Retainer group load maps rows from the retainer SQL", "[world][world-retainer-group-load]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadWorldRetainersSql),
        kRetainerColumns,
        { MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50),
          MakeRetainerRow(0x102, "Wardhand", 3001102, 4, 0x1235, 5, 51) });

    bahamut::world::RetainerGroupLoadResult result = bahamut::world::LoadWorldRetainers(0x4200);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainer group load should succeed");
    BAHAMUT_REQUIRE(result.retainers.size() == 2, "retainer group load should map all rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "retainer group load should issue one query");

    const auto&                                      params = fake.db.calls[0].params;
    const bahamut::world::RetainerGroupMemberRecord& first  = result.retainers[0];
    const bahamut::world::RetainerGroupMemberRecord& second = result.retainers[1];

    BAHAMUT_REQUIRE(fake.db.calls[0].query == std::string(bahamut::world::kLoadWorldRetainersSql), "retainer group load should preserve the retainer SQL shape");
    BAHAMUT_REQUIRE(params.size() == 1, "retainer group load should bind character id");
    BAHAMUT_REQUIRE(first.actorId == (0x101U | bahamut::world::kRetainerActorIdHighBits), "retainer group load should apply retainer actor high bits");
    BAHAMUT_REQUIRE((first.name == "Bellkeep" && second.name == "Wardhand"), "retainer group load should preserve row order and names");
    BAHAMUT_REQUIRE((first.actorClassId == 3001101 && first.cdIDOffset == 2 && first.placeName == 0x1234 && first.conditions == 3 && first.level == 50), "retainer group load should map member save fields");
}

TEST_CASE("Empty retainer group row set loads as an owner-only group", "[world][world-retainer-group-load]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(bahamut::world::kLoadWorldRetainersSql), kRetainerColumns, {});

    bahamut::world::RetainerGroupLoadResult result = bahamut::world::LoadWorldRetainers(0x4200);

    BAHAMUT_REQUIRE(result.Succeeded(), "empty retainer group row set should be a valid owner-only group");
    BAHAMUT_REQUIRE(result.retainers.empty(), "empty retainer group row set should map no retainer members");
}

TEST_CASE("Retainer group load maps a query failure to QueryFailed", "[world][world-retainer-group-load]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onFailure(std::string(bahamut::world::kLoadWorldRetainersSql), 0);

    bahamut::world::RetainerGroupLoadResult result = bahamut::world::LoadWorldRetainers(0x4200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "retainer group query failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::RetainerGroupRepositoryError::QueryFailed, "retainer group query failure should map to QueryFailed");
}

TEST_CASE("Retainer group load maps an invalid row to InvalidRow", "[world][world-retainer-group-load]")
{
    ScopedKeyedFakeDatabase fake;
    Row                     invalidRow = MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50);
    invalidRow[6]                      = Cell{}; // null level: a required column missing from the row
    fake.db.onSelect(std::string(bahamut::world::kLoadWorldRetainersSql), kRetainerColumns, { invalidRow });

    bahamut::world::RetainerGroupLoadResult result = bahamut::world::LoadWorldRetainers(0x4200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid retainer group row should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::RetainerGroupRepositoryError::InvalidRow, "invalid retainer group row should map to InvalidRow");
}

} // namespace
