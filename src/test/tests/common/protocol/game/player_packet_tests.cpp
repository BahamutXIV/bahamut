#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0134_set_player_title.h"
#include "protocol/game/s2c/0x0133_user_data.h"
#include "protocol/game/s2c/0x0192_send_addiction_limit_message.h"
#include "protocol/game/s2c/0x0194_set_grand_company.h"
#include "protocol/game/s2c/0x0196_set_special_event_work.h"
#include "protocol/game/s2c/0x0197_chocobo_grade.h"
#include "protocol/game/s2c/0x0198_set_chocobo_name.h"
#include "protocol/game/s2c/0x0199_set_has_chocobo.h"
#include "protocol/game/s2c/0x019a_set_completed_achievements.h"
#include "protocol/game/s2c/0x019b_set_latest_achievements.h"
#include "protocol/game/s2c/0x019c_set_achievement_points.h"
#include "protocol/game/s2c/0x019d_set_player_title.h"
#include "protocol/game/s2c/0x019e_achievement_earned.h"
#include "protocol/game/s2c/0x01a0_set_current_mount_goobbue.h"
#include "protocol/game/s2c/0x01a1_vehicle_grade.h"
#include "protocol/game/s2c/0x01a3_set_cutscene_book.h"
#include "protocol/game/s2c/0x01a4_set_current_job.h"
#include "protocol/game/s2c/0x01a5_set_player_item_storage.h"
#include "protocol/game/s2c/0x01a7_set_player_dream.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

TEST_CASE("Set player title request parses the title id and rejects truncated records", "[protocol][common][player-packet]")
{
    using namespace bahamut::protocol;
    const std::array<std::uint8_t, 24> record{
        0x12, 0x34, 0x56, 0x78, 0xEF, 0xBE, 0xAD, 0xDE, 'a', 'B', 'c', 'D', 'e', 'F', 'g', 'H', 'i', 'J', 'k', 'L', 'm', 'N', 'o', 0
    };
    auto request = MakeGameMessageSubPacket(0x0134, 0x100, record);
    REQUIRE(request);
    const auto parsed = map::ParseSetPlayerTitleRequestPacket(*request);
    INFO("The title is the first little-endian dword of the 24-byte application record");
    REQUIRE(parsed.Succeeded());
    REQUIRE(parsed.packet->titleId == 0x78563412U);
    const std::array<std::uint8_t, 20> opaque{
        0xEF, 0xBE, 0xAD, 0xDE, 'a', 'B', 'c', 'D', 'e', 'F', 'g', 'H', 'i', 'J', 'k', 'L', 'm', 'N', 'o', 0
    };
    REQUIRE(parsed.packet->opaque == opaque);

    for (std::size_t length = 0; length < 24; ++length)
    {
        INFO("Every truncated record is incomplete, including opaque bytes: " << length);
        request->payload.assign(record.begin(), record.begin() + length);
        const auto shortRecord = map::ParseSetPlayerTitleRequestPacket(*request);
        REQUIRE(shortRecord.error == PacketParseError::Incomplete);
        REQUIRE_FALSE(shortRecord.packet.has_value());
    }
    request->payload.assign(record.begin(), record.end());
    request->gameMessage->opcode = 0x0135;
    INFO("An adjacent request opcode cannot be decoded as title selection");
    const auto wrongOpcode = map::ParseSetPlayerTitleRequestPacket(*request);
    REQUIRE(wrongOpcode.error == PacketParseError::InvalidOpcode);
    REQUIRE_FALSE(wrongOpcode.packet.has_value());

    request->gameMessage->opcode = 0x0134;
    std::fill(request->payload.begin() + 4, request->payload.end(), 0xFF);
    const auto uninterpreted = map::ParseSetPlayerTitleRequestPacket(*request);
    INFO("Opaque data is preserved without requiring ASCII, a clock value or a terminator");
    REQUIRE(uninterpreted.Succeeded());
    std::array<std::uint8_t, 20> arbitrary;
    arbitrary.fill(0xFF);
    REQUIRE(uninterpreted.packet->opaque == arbitrary);
}

std::optional<std::uint8_t> ReadUInt8At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt8();
}

std::optional<std::uint16_t> ReadUInt16At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt16();
}

std::optional<std::uint32_t> ReadUInt32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<std::uint64_t> ReadUInt64At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt64();
}

bool PayloadMatchesString(const bahamut::protocol::SubPacket& packet, std::string_view value)
{
    if (packet.payload.size() != value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (packet.payload.size() < offset + value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

bool PayloadMatchesBytes(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::span<const std::uint8_t>       bytes)
{
    if (packet.payload.size() < offset + bytes.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < bytes.size(); ++index)
    {
        if (packet.payload[offset + index] != bytes[index])
        {
            return false;
        }
    }

    return true;
}

void AppendLuaString(std::vector<std::uint8_t>& bytes, std::string_view value)
{
    bytes.push_back(0x02);
    for (char character : value)
    {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }
    bytes.push_back(0);
}

void AppendLuaInt32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(0x00);
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
}

void AppendLuaNil(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(0x05);
}

std::vector<std::uint8_t> BuildRequestInformationLuaParams(
    std::uint32_t requestedIndex)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaString(bytes, "requestedData");
    AppendLuaString(bytes, "activegl");
    AppendLuaInt32(bytes, requestedIndex);
    for (std::size_t index = 0; index < 7; ++index)
    {
        AppendLuaNil(bytes);
    }
    bytes.push_back(0x0F);
    return bytes;
}

std::vector<std::uint8_t> BuildRequestQuestJournalDataLuaParams(
    std::uint32_t questId,
    std::uint32_t questPhase)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaString(bytes, "requestedData");
    AppendLuaString(bytes, "qtdata");
    AppendLuaInt32(bytes, questId);
    AppendLuaInt32(bytes, questPhase);
    bytes.push_back(0x0F);
    return bytes;
}

std::vector<std::uint8_t> BuildRequestQuestJournalMapLuaParams(std::uint32_t questId)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaString(bytes, "requestedData");
    AppendLuaString(bytes, "qtmap");
    AppendLuaInt32(bytes, questId);
    bytes.push_back(0x0F);
    return bytes;
}

TEST_CASE("Core player packets build their shapes", "[common][player-packet]")
{
    std::optional<bahamut::protocol::SubPacket> grandCompany =
        bahamut::protocol::map::BuildSetGrandCompanyPacket(0x100, 1, 2, 3, 4);
    std::optional<bahamut::protocol::SubPacket> currentJob =
        bahamut::protocol::map::BuildSetCurrentJobPacket(0x100, 22);
    std::optional<bahamut::protocol::SubPacket> playerTitle =
        bahamut::protocol::map::BuildSetPlayerTitlePacket(0x100, 99);
    std::optional<bahamut::protocol::SubPacket> specialEventWork =
        bahamut::protocol::map::BuildSetSpecialEventWorkPacket(0x100, bahamut::protocol::map::kSetSpecialEventWorkBombFestival);
    std::optional<bahamut::protocol::SubPacket> achievementPoints =
        bahamut::protocol::map::BuildSetAchievementPointsPacket(0x100, 1234);

    BAHAMUT_REQUIRE((grandCompany.has_value() && currentJob.has_value() && playerTitle.has_value() && specialEventWork.has_value() && achievementPoints.has_value()), "core player packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*grandCompany, bahamut::protocol::MapServerOpcode::SetGrandCompany), "SetGrandCompany should preserve opcode");
    BAHAMUT_REQUIRE(grandCompany->payload.size() == 0x08, "SetGrandCompany should use payload size");
    BAHAMUT_REQUIRE((ReadUInt8At(*grandCompany, 0) == 1 && ReadUInt8At(*grandCompany, 1) == 2 && ReadUInt8At(*grandCompany, 2) == 3 && ReadUInt8At(*grandCompany, 3) == 4), "SetGrandCompany should write allegiance and ranks");
    BAHAMUT_REQUIRE(HasOpcode(*currentJob, bahamut::protocol::MapServerOpcode::SetCurrentJob), "SetCurrentJob should preserve opcode");
    BAHAMUT_REQUIRE(currentJob->payload.size() == 0x08, "SetCurrentJob should preserve retail payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*currentJob, 0) == 22, "SetCurrentJob should write job id");
    BAHAMUT_REQUIRE(ReadUInt32At(*currentJob, 4) == 0, "SetCurrentJob should preserve trailing zero bytes");
    BAHAMUT_REQUIRE(HasOpcode(*playerTitle, bahamut::protocol::MapServerOpcode::SetPlayerTitle), "SetPlayerTitle should preserve opcode");
    BAHAMUT_REQUIRE(playerTitle->payload.size() == 0x08, "SetPlayerTitle should use UInt64 payload");
    BAHAMUT_REQUIRE(ReadUInt64At(*playerTitle, 0) == 99, "SetPlayerTitle should write title id");
    BAHAMUT_REQUIRE(HasOpcode(*specialEventWork, bahamut::protocol::MapServerOpcode::SetSpecialEventWork), "SetSpecialEventWork should preserve opcode");
    BAHAMUT_REQUIRE(specialEventWork->payload.size() == 0x18, "SetSpecialEventWork should preserve payload size");
    BAHAMUT_REQUIRE((ReadUInt16At(*specialEventWork, 0) == 0 && ReadUInt16At(*specialEventWork, 2) == bahamut::protocol::map::kSetSpecialEventWorkBombFestival), "SetSpecialEventWork should preserve bomb festival value");
    BAHAMUT_REQUIRE(HasOpcode(*achievementPoints, bahamut::protocol::MapServerOpcode::SetAchievementPoints), "SetAchievementPoints should preserve opcode");
    BAHAMUT_REQUIRE(achievementPoints->payload.size() == 0x08, "SetAchievementPoints should use UInt64 payload");
    BAHAMUT_REQUIRE(ReadUInt64At(*achievementPoints, 0) == 1234, "SetAchievementPoints should write point count");
}

TEST_CASE("Current job packet uses a one-byte state", "[common][player-packet]")
{
    // Literal retail jobs plus removal; wire width does not impose catalog recognition.
    for (const std::uint32_t jobId : std::array<std::uint32_t, 9>{ 0, 15, 16, 17, 18, 19, 26, 27, 255 })
    {
        INFO("0x01A4 actor 0x12345678, raw job " << jobId);
        const auto packet = bahamut::protocol::map::BuildSetCurrentJobPacket(0x12345678, jobId, 42);
        REQUIRE(packet.has_value());
        REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SetCurrentJob));
        REQUIRE(packet->header.sourceId == 0x12345678);
        REQUIRE(packet->header.targetId == 0);
        REQUIRE(packet->gameMessage.has_value());
        REQUIRE(packet->gameMessage->timestamp == 42);
        REQUIRE(packet->payload.size() == 8);
        REQUIRE(packet->payload[0] == jobId);
        for (std::size_t offset = 1; offset < 8; ++offset)
        {
            INFO("opaque payload byte " << offset);
            REQUIRE(packet->payload[offset] == 0);
        }
    }

    // 272 must not alias Paladin 16, and no high byte may enter the opaque tail.
    for (const std::uint32_t jobId : std::array<std::uint32_t, 5>{ 256, 272, 0x10000, 0x1000000, 0xFFFFFFFF })
    {
        INFO("out-of-range raw job " << jobId);
        REQUIRE(!bahamut::protocol::map::BuildSetCurrentJobPacket(0x12345678, jobId).has_value());
    }
}

TEST_CASE("Chocobo and mount packets build their shapes", "[common][player-packet]")
{
    std::optional<bahamut::protocol::SubPacket> chocoboName =
        bahamut::protocol::map::BuildSetChocoboNamePacket(0x100, "Boko");
    std::optional<bahamut::protocol::SubPacket> longChocoboName =
        bahamut::protocol::map::BuildSetChocoboNamePacket(0x100, "ABCDEFGHIJKLMNOP");
    std::optional<bahamut::protocol::SubPacket> hasChocobo =
        bahamut::protocol::map::BuildSetHasChocoboPacket(0x100, true);
    std::optional<bahamut::protocol::SubPacket> hasGoobbue =
        bahamut::protocol::map::BuildVehicleGradePacket(0x100, true);
    std::optional<bahamut::protocol::SubPacket> currentChocobo =
        bahamut::protocol::map::BuildChocoboGradePacket(0x100, 7, 0x12345678, 9);
    std::optional<bahamut::protocol::SubPacket> currentGoobbue =
        bahamut::protocol::map::BuildSetCurrentMountGoobbuePacket(0x100, 1);

    BAHAMUT_REQUIRE((chocoboName.has_value() && longChocoboName.has_value() && hasChocobo.has_value() && hasGoobbue.has_value() && currentChocobo.has_value() && currentGoobbue.has_value()), "chocobo and mount packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*chocoboName, bahamut::protocol::MapServerOpcode::SetChocoboName), "SetChocoboName should preserve opcode");
    const auto paddedName = [](std::string_view name)
    {
        std::vector<std::uint8_t> expected(name.begin(), name.end());
        expected.resize(0x20, 0);
        return expected;
    };
    BAHAMUT_REQUIRE(chocoboName->payload == paddedName("Boko"), "SetChocoboName should send a NUL padded name");
    BAHAMUT_REQUIRE(longChocoboName->payload == paddedName(bahamut::protocol::map::kSetChocoboNameTooLong), "SetChocoboName should preserve too-long fallback");
    BAHAMUT_REQUIRE(HasOpcode(*hasChocobo, bahamut::protocol::MapServerOpcode::SetHasChocobo), "SetHasChocobo should preserve opcode");
    BAHAMUT_REQUIRE((hasChocobo->payload.size() == 0x08 && ReadUInt8At(*hasChocobo, 0) == 1), "SetHasChocobo should write boolean flag");
    BAHAMUT_REQUIRE(HasOpcode(*hasGoobbue, bahamut::protocol::MapServerOpcode::VehicleGrade), "SetHasGoobbue should preserve opcode");
    BAHAMUT_REQUIRE((hasGoobbue->payload.size() == 0x08 && ReadUInt8At(*hasGoobbue, 0) == 1), "SetHasGoobbue should write boolean flag");
    BAHAMUT_REQUIRE(HasOpcode(*currentChocobo, bahamut::protocol::MapServerOpcode::ChocoboGrade), "SetCurrentMountChocobo should preserve opcode");
    BAHAMUT_REQUIRE((ReadUInt32At(*currentChocobo, 0) == 0x12345678 && ReadUInt8At(*currentChocobo, 4) == 9 && ReadUInt8At(*currentChocobo, 5) == 7), "SetCurrentMountChocobo should write rental state and appearance");
    BAHAMUT_REQUIRE(HasOpcode(*currentGoobbue, bahamut::protocol::MapServerOpcode::SetCurrentMountGoobbue), "SetCurrentMountGoobbue should preserve opcode");
    BAHAMUT_REQUIRE((currentGoobbue->payload.size() == 0x08 && ReadUInt8At(*currentGoobbue, 0) == 1), "SetCurrentMountGoobbue should write appearance id");
}

TEST_CASE("Achievement list packets build their shapes", "[common][player-packet]")
{
    const std::uint32_t                         latest[]           = { 101, 202, 303, 404, 505, 606, 707, 808, 909 };
    const std::uint32_t                         completedOffsets[] = { 0, 7, 8, 1023, 1024 };
    std::optional<bahamut::protocol::SubPacket> latestPacket =
        bahamut::protocol::map::BuildSetLatestAchievementsPacket(0x100, latest);
    std::optional<bahamut::protocol::SubPacket> completedPacket =
        bahamut::protocol::map::BuildSetCompletedAchievementsPacket(0x100, completedOffsets);

    BAHAMUT_REQUIRE((latestPacket.has_value() && completedPacket.has_value()), "achievement list packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*latestPacket, bahamut::protocol::MapServerOpcode::SetLatestAchievements), "SetLatestAchievements should preserve opcode");
    BAHAMUT_REQUIRE(latestPacket->payload.size() == bahamut::protocol::map::kSetLatestAchievementsPayloadSize, "SetLatestAchievements should preserve payload size");
    for (std::size_t slot = 0; slot < 8; ++slot)
    {
        CAPTURE(slot);
        CHECK(ReadUInt32At(*latestPacket, slot * 4) == latest[slot]);
    }
    const auto shortPacket = bahamut::protocol::map::BuildSetLatestAchievementsPacket(0x100, std::span{ latest }.first(2));
    REQUIRE(shortPacket.has_value());
    CHECK(shortPacket->payload.size() == bahamut::protocol::map::kSetLatestAchievementsPayloadSize);
    CHECK(ReadUInt32At(*shortPacket, 4) == 202);
    CHECK(ReadUInt32At(*shortPacket, 8) == 0);
    CHECK(ReadUInt32At(*shortPacket, 28) == 0);
    BAHAMUT_REQUIRE(HasOpcode(*completedPacket, bahamut::protocol::MapServerOpcode::SetCompletedAchievements), "SetCompletedAchievements should preserve opcode");
    BAHAMUT_REQUIRE(completedPacket->payload.size() == bahamut::protocol::map::kSetCompletedAchievementsPayloadSize, "SetCompletedAchievements should preserve payload size");
    BAHAMUT_REQUIRE(completedPacket->payload[0] == 0x81, "SetCompletedAchievements should pack offsets 0 and 7 into the first byte");
    BAHAMUT_REQUIRE(completedPacket->payload[1] == 0x80, "SetCompletedAchievements should pack offset 8 into the second byte");
    BAHAMUT_REQUIRE(completedPacket->payload[127] == 0x01, "SetCompletedAchievements should pack offset 1023 into the last byte");
    BAHAMUT_REQUIRE(completedPacket->payload[126] == 0, "SetCompletedAchievements should ignore out-of-range offsets");
}

TEST_CASE("Additional player packets build their shapes", "[common][player-packet]")
{
    std::optional<bahamut::protocol::SubPacket> achievementEarned =
        bahamut::protocol::map::BuildAchievementEarnedPacket(0x100, 0x1234, 42);
    std::optional<bahamut::protocol::SubPacket> playerDream =
        bahamut::protocol::map::BuildSetPlayerDreamPacket(0x100, 0x16, 3, 43);

    BAHAMUT_REQUIRE((achievementEarned.has_value() && playerDream.has_value()), "additional player packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*achievementEarned, bahamut::protocol::MapServerOpcode::AchievementEarned), "AchievementEarned should preserve opcode");
    BAHAMUT_REQUIRE((achievementEarned->gameMessage.has_value() && achievementEarned->gameMessage->timestamp == 42), "AchievementEarned should preserve timestamp");
    BAHAMUT_REQUIRE(achievementEarned->payload.size() == 0x08, "AchievementEarned should use UInt64 payload");
    BAHAMUT_REQUIRE(ReadUInt64At(*achievementEarned, 0) == 0x1234, "AchievementEarned should write achievement id");
    BAHAMUT_REQUIRE(HasOpcode(*playerDream, bahamut::protocol::MapServerOpcode::SetPlayerDream), "SetPlayerDream should preserve opcode");
    BAHAMUT_REQUIRE((playerDream->gameMessage.has_value() && playerDream->gameMessage->timestamp == 43), "SetPlayerDream should preserve timestamp");
    BAHAMUT_REQUIRE(playerDream->payload.size() == 0x08, "SetPlayerDream should use payload size");
    BAHAMUT_REQUIRE((ReadUInt8At(*playerDream, 0) == 0x16 && ReadUInt8At(*playerDream, 1) == 3), "SetPlayerDream should write dream and inn ids");
}

TEST_CASE("Armoire storage projects its bits into the packet payload", "[common][player-packet]")
{
    struct ProjectionCase
    {
        std::string_view             name;
        std::array<std::uint8_t, 32> storageBits;
        std::vector<std::uint8_t>    expectedPayload;
    };

    // clang-format off
    const std::array cases = {
        ProjectionCase{
            "empty",
            {
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
            {
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
        },
        ProjectionCase{
            "singleton bit 0",
            {
                0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
            {
                0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
        },
        ProjectionCase{
            "bit 153",
            {
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
            {
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
        },
        ProjectionCase{
            "all 130 entries",
            {
                0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x3F,
                0x00, 0x00, 0xC0, 0x03, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
            {
                0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x3F,
                0x00, 0x00, 0xC0, 0x03, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
        },
        ProjectionCase{
            "last byte of the explicit protocol vector",
            {
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
            },
            {
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            },
        },
    };

    // clang-format on

    for (const ProjectionCase& testCase : cases)
    {
        INFO(testCase.name);
        const std::optional<bahamut::protocol::SubPacket> built =
            bahamut::protocol::map::BuildSetPlayerItemStoragePacket(0x100, testCase.storageBits, 44);
        REQUIRE(built.has_value());
        const bahamut::protocol::SubPacket& packet = *built;
        REQUIRE(packet.payload == testCase.expectedPayload);
        REQUIRE(packet.payload.size() == 0x30);
        REQUIRE(HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetPlayerItemStorage));
        REQUIRE(packet.gameMessage.has_value());
        REQUIRE(packet.gameMessage->timestamp == 44);
    }
}

TEST_CASE("Set cutscene book packet builds its shape", "[common][player-packet]")
{
    std::array<bool, bahamut::protocol::map::kSetCutsceneBookFlagCount> flags{};
    flags[0]    = true;
    flags[7]    = true;
    flags[8]    = true;
    flags[2047] = true;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetCutsceneBookPacket(
            0x100,
            flags,
            "Momo",
            11,
            1,
            2,
            45);

    BAHAMUT_REQUIRE(packet.has_value(), "SetCutsceneBook should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SetCutsceneBook), "SetCutsceneBook should preserve opcode");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 45), "SetCutsceneBook should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kSetCutsceneBookPayloadSize, "SetCutsceneBook should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0) == 0, "SetCutsceneBook should leave unestablished special completions disabled");
    BAHAMUT_REQUIRE(ReadUInt16At(*packet, 4) == 11, "SetCutsceneBook should write companion skin");
    BAHAMUT_REQUIRE((packet->payload[6] == 1 && packet->payload[7] == 2), "SetCutsceneBook should write companion personality and coordinate");
    BAHAMUT_REQUIRE(packet->payload[8] == 0, "SetCutsceneBook should not enable special entries through byte 8");
    BAHAMUT_REQUIRE((packet->payload[9] == 0x81 && packet->payload[10] == 0x01 && packet->payload[264] == 0x80), "SetCutsceneBook should pack normal flags at byte 9 least significant first");
    BAHAMUT_REQUIRE(std::string_view(reinterpret_cast<const char*>(&packet->payload[bahamut::protocol::map::kSetCutsceneBookNpcNameOffset]), 4) == "Momo", "SetCutsceneBook should write companion NPC name");
    BAHAMUT_REQUIRE(packet->payload[bahamut::protocol::map::kSetCutsceneBookNpcNameOffset + 4] == 0, "SetCutsceneBook should zero terminate by payload padding");
}

TEST_CASE("User data packet builds its shape", "[common][player-packet]")
{
    const std::array<std::uint8_t, 29> encodedLuaParams = {
        0x02,
        'a',
        't',
        't',
        'e',
        'n',
        't',
        'i',
        'o',
        'n',
        0x00,
        0x06,
        0x00,
        0x00,
        0xF0,
        0xA0,
        0x02,
        0x00,
        0x00,
        0x89,
        0x62,
        0x00,
        0x00,
        0x00,
        0xC5,
        0xD4,
        0x01,
        0x00,
        0x0F
    };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUserDataPacket(
            0x100,
            encodedLuaParams,
            46);

    std::array<std::uint8_t, bahamut::protocol::map::kUserDataPayloadSize + 1>
                                                tooLarge{};
    std::optional<bahamut::protocol::SubPacket> oversized =
        bahamut::protocol::map::BuildUserDataPacket(0x100, tooLarge);

    BAHAMUT_REQUIRE(packet.has_value(), "UserData should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::UserData), "UserData should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "UserData should use player actor source");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 46), "UserData should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kUserDataPayloadSize, "UserData should use payload size");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 1, "attention"), "UserData should write attention string");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 12) == 0xA0F00000, "UserData should write world master actor");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 19) == 25225, "UserData should write completion text id");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 24) == 120005, "UserData should write quest id");
    BAHAMUT_REQUIRE(packet->payload[28] == 0x0F, "UserData should terminate Lua params");
    BAHAMUT_REQUIRE(packet->payload[29] == 0, "UserData should zero pad after Lua params");
    BAHAMUT_REQUIRE(!oversized.has_value(), "UserData should reject payloads larger than shape");
}

TEST_CASE("User data packet builds the requested data shapes", "[common][player-packet]")
{
    constexpr std::uint32_t         requestedIndex = 15;
    const std::vector<std::uint8_t> activeGuildleveParams =
        BuildRequestInformationLuaParams(requestedIndex);
    const std::vector<std::uint8_t> questDataParams =
        BuildRequestQuestJournalDataLuaParams(120005, 3);
    const std::vector<std::uint8_t> questMapParams =
        BuildRequestQuestJournalMapLuaParams(120005);

    std::optional<bahamut::protocol::SubPacket> activeGuildlevePacket =
        bahamut::protocol::map::BuildUserDataPacket(
            0x100,
            activeGuildleveParams,
            47);
    std::optional<bahamut::protocol::SubPacket> questDataPacket =
        bahamut::protocol::map::BuildUserDataPacket(
            0x100,
            questDataParams,
            48);
    std::optional<bahamut::protocol::SubPacket> questMapPacket =
        bahamut::protocol::map::BuildUserDataPacket(
            0x100,
            questMapParams,
            49);

    BAHAMUT_REQUIRE((activeGuildlevePacket.has_value() && questDataPacket.has_value() && questMapPacket.has_value()), "requested-data UserData packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*activeGuildlevePacket, bahamut::protocol::MapServerOpcode::UserData), "active guildleve requested-data should preserve opcode");
    BAHAMUT_REQUIRE(PayloadMatchesBytes(*activeGuildlevePacket, 0, activeGuildleveParams), "active guildleve requested-data should preserve Lua values");
    BAHAMUT_REQUIRE(PayloadMatchesString(*activeGuildlevePacket, 1, "requestedData"), "active guildleve requested-data should write packet name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*activeGuildlevePacket, 16, "activegl"), "active guildleve requested-data should write data name");
    BAHAMUT_REQUIRE(ReadUInt32At(*activeGuildlevePacket, 26) == requestedIndex, "active guildleve requested-data should write sourced activegl argument");
    BAHAMUT_REQUIRE((activeGuildlevePacket->payload[30] == 0x05 && activeGuildlevePacket->payload[36] == 0x05 && activeGuildlevePacket->payload[37] == 0x0F), "active guildleve requested-data should write seven nils and terminator");
    BAHAMUT_REQUIRE(PayloadMatchesBytes(*questDataPacket, 0, questDataParams), "quest-data requested-data should preserve Lua values");
    BAHAMUT_REQUIRE(PayloadMatchesString(*questDataPacket, 16, "qtdata"), "quest-data requested-data should write data name");
    BAHAMUT_REQUIRE(ReadUInt32At(*questDataPacket, 24) == 120005, "quest-data requested-data should write quest id");
    BAHAMUT_REQUIRE(ReadUInt32At(*questDataPacket, 29) == 3, "quest-data requested-data should write quest phase");
    BAHAMUT_REQUIRE(questDataPacket->payload[33] == 0x0F, "quest-data requested-data should terminate Lua params");
    BAHAMUT_REQUIRE(PayloadMatchesBytes(*questMapPacket, 0, questMapParams), "quest-map requested-data should preserve Lua values");
    BAHAMUT_REQUIRE(PayloadMatchesString(*questMapPacket, 16, "qtmap"), "quest-map requested-data should write data name");
    BAHAMUT_REQUIRE(ReadUInt32At(*questMapPacket, 23) == 120005, "quest-map requested-data should write quest id only");
    BAHAMUT_REQUIRE(questMapPacket->payload[27] == 0x0F, "quest-map requested-data should terminate after quest id");
}

TEST_CASE("Send addiction limit message packet builds its shape", "[common][player-packet]")
{
    // Receiver 0x0089c800 reads kind from body[0]. Handler 0x00704230 accepts 0 through 4.
    std::optional<bahamut::protocol::SubPacket> firstWarning =
        bahamut::protocol::map::BuildSendAddictionLimitMessagePacket(
            0x100, bahamut::protocol::map::kAddictionLimitKindFirstWarning);
    std::optional<bahamut::protocol::SubPacket> finalWarning =
        bahamut::protocol::map::BuildSendAddictionLimitMessagePacket(
            0x100, bahamut::protocol::map::kAddictionLimitKindMaxValid);

    BAHAMUT_REQUIRE((firstWarning.has_value() && finalWarning.has_value()), "SendAddictionLimitMessage should build for kind 0 and kind 4");

    BAHAMUT_REQUIRE(HasOpcode(*firstWarning, bahamut::protocol::MapServerOpcode::SendAddictionLimitMessage), "SendAddictionLimitMessage should preserve opcode");
    BAHAMUT_REQUIRE(firstWarning->payload.size() == bahamut::protocol::map::kSendAddictionLimitMessagePayloadSize, "SendAddictionLimitMessage should pad to 8-byte body");
    BAHAMUT_REQUIRE(ReadUInt8At(*firstWarning, 0) == 0, "SendAddictionLimitMessage should write kindByte at offset 0 (first warning)");
    BAHAMUT_REQUIRE(ReadUInt8At(*finalWarning, 0) == bahamut::protocol::map::kAddictionLimitKindMaxValid, "SendAddictionLimitMessage should write the highest valid kind unchanged");
    BAHAMUT_REQUIRE(ReadUInt64At(*firstWarning, 0) == 0, "SendAddictionLimitMessage padding bytes should be zero for kind 0");
}

} // namespace
