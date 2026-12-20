#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x019f_achievement_achieved_count.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

TEST_CASE("Send achievement rate packet builds its shape", "[common][achievement-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildAchievementAchievedCountPacket(0x100, 0x1234, 25, 0xAABBCCDD);

    BAHAMUT_REQUIRE(packet.has_value(), "SendAchievementRate packet should build");

    std::optional<std::uint16_t> opcode = packet->GameOpcode();

    BAHAMUT_REQUIRE((opcode.has_value() && *opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::AchievementAchievedCount)), "SendAchievementRate should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "SendAchievementRate should preserve source actor id");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kAchievementAchievedCountPayloadSize, "SendAchievementRate should use payload size");
    BAHAMUT_REQUIRE((packet->payload[0] == 0x34 && packet->payload[1] == 0x12), "SendAchievementRate should write achievement id little-endian");
    BAHAMUT_REQUIRE((packet->payload[4] == 25 && packet->payload[5] == 0), "SendAchievementRate should write progress little-endian");
    BAHAMUT_REQUIRE((packet->payload[8] == 0xDD && packet->payload[9] == 0xCC && packet->payload[10] == 0xBB && packet->payload[11] == 0xAA), "SendAchievementRate should write progress flags little-endian");
    BAHAMUT_REQUIRE((packet->payload[12] == 0 && packet->payload[13] == 0 && packet->payload[14] == 0 && packet->payload[15] == 0), "SendAchievementRate should zero the trailing payload bytes");
}

} // namespace
