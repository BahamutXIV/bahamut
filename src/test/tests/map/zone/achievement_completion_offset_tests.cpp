#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "actor/achievement_data.h"
#include "common/db/fake_database.h"
#include "protocol/game/s2c/0x019a_set_completed_achievements.h"

TEST_CASE("Unproven achievement completion offsets do not project into the completed packet", "[map][achievement-completion-offset]")
{
    using bahamut::db::testing::Row;
    using bahamut::db::testing::ScopedFakeDatabase;

    // The five unproven seed rows share a non-projecting unsigned-smallint sentinel.
    for (bool completedAchievement100 : { false, true })
    {
        INFO("achievement 100 completed: " << completedAchievement100);
        ScopedFakeDatabase fake;
        std::vector<Row>   completedRows(5, Row{ std::int64_t{ 65535 }, std::int64_t{ 0 } });
        if (completedAchievement100)
        {
            completedRows.push_back(Row{ std::int64_t{ 0 }, std::int64_t{ 0 } });
        }
        fake.db.enqueueSelect({ "achievement_id" }, {});
        fake.db.enqueueSelect({ "packet_offset_id", "title_collected" }, completedRows);

        const auto summary = bahamut::map::GetAchievementSummary(0x100);
        REQUIRE(summary.Succeeded());
        REQUIRE(summary.summary.has_value());
        CHECK(summary.summary->completedPacketOffsets.size() == completedRows.size());

        const auto packet = bahamut::protocol::map::BuildSetCompletedAchievementsPacket(
            0x100, summary.summary->completedPacketOffsets);
        REQUIRE(packet.has_value());
        REQUIRE(packet->payload.size() == 0x80);
        for (std::size_t index = 0; index < packet->payload.size(); ++index)
        {
            const std::uint8_t expected = index == 0 && completedAchievement100 ? 0x80 : 0;
            CHECK(packet->payload[index] == expected);
        }
    }
}

TEST_CASE("The completed packet carries the title parent of a listed achievement", "[map][player-titles]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "achievement_id" }, {});
    fake.db.enqueueSelect({ "packet_offset_id", "title_collected" }, { bahamut::db::testing::Row{ std::int64_t{ 6 }, std::int64_t{ 1 } } });

    const auto summary = bahamut::map::GetAchievementSummary(0x100);
    REQUIRE(summary.Succeeded());
    const auto packet = bahamut::protocol::map::BuildSetCompletedAchievementsPacket(
        0x100, summary.summary->completedPacketOffsets);
    REQUIRE(packet.has_value());
    // Ordinal 6 is row 106 and ordinal 18 is its parent 197, most significant bit first.
    CHECK(packet->payload[0] == 0x02);
    CHECK(packet->payload[2] == 0x20);
}

TEST_CASE("An uncollected title sends no parent bit", "[map][player-titles]")
{
    using bahamut::db::testing::Row;
    bahamut::db::testing::ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "achievement_id" }, {});
    // Listed row 106 and a saved parent row 198, neither collected.
    fake.db.enqueueSelect({ "packet_offset_id", "title_collected" },
                          { Row{ std::int64_t{ 6 }, std::int64_t{ 0 } }, Row{ std::int64_t{ 19 }, std::int64_t{ 0 } } });

    const auto summary = bahamut::map::GetAchievementSummary(0x100);
    REQUIRE(summary.Succeeded());
    CHECK(summary.summary->completedPacketOffsets == std::vector<std::uint32_t>{ 6 });
}
