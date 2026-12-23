#include <catch2/catch_test_macros.hpp>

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
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c5_recruiter_state_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/s2c/0x01c3_start_recruiting_response.h"
#include "protocol/game/s2c/0x01c4_end_recruitment.h"
#include "protocol/game/s2c/0x01c5_recruiter_state.h"
#include "protocol/game/s2c/0x01c6_recruitment_acceptance_answer.h"
#include "protocol/game/s2c/0x01c7_recruitment_search_results.h"
#include "protocol/game/s2c/0x01c8_current_recruitment_details.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

using Requirement = bahamut::protocol::map::RecruitmentRequirement;

std::array<Requirement, bahamut::protocol::map::kRecruitmentRequirementCount> MakeRequirements()
{
    return {
        Requirement{ 1, 2, 10, 20, 3, 0 },
        Requirement{ 4, 5, 11, 21, 2, 0 },
        Requirement{ 6, 7, 12, 22, 1, 0 },
        Requirement{ 8, 9, 13, 23, 4, 0 }
    };
}

[[nodiscard]] bool WriteString(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value)
{
    std::vector<std::uint8_t> bytes(value.begin(), value.end());
    return writer.WriteBytes(bytes);
}

[[nodiscard]] bool WriteFixedString(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value,
    std::size_t                    size)
{
    const std::size_t writeSize = value.size() < size ? value.size() : size;
    if (!WriteString(writer, value.substr(0, writeSize)))
    {
        return false;
    }

    while (writer.Size() < bahamut::protocol::map::kStartRecruitingRequestPayloadSize)
    {
        if (!writer.WriteUInt8(0))
        {
            return false;
        }
    }

    return true;
}

[[nodiscard]] bool WriteRequirement(
    bahamut::protocol::ByteWriter& writer,
    const Requirement&             requirement)
{
    return writer.WriteUInt32(requirement.discipleId) && writer.WriteUInt32(requirement.classjobId) && writer.WriteUInt8(requirement.minLvl) && writer.WriteUInt8(requirement.maxLvl) && writer.WriteUInt8(requirement.num) && writer.WriteUInt8(requirement.unknown);
}

std::optional<bahamut::protocol::SubPacket> BuildStartRecruitingRequestPacket(
    std::uint32_t             sessionId,
    std::uint32_t             purposeId,
    std::uint32_t             locationId,
    std::uint32_t             subTaskId,
    std::string_view          comment,
    std::vector<std::uint8_t> trailingBytes = {})
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kStartRecruitingRequestPayloadSize + trailingBytes.size());
    std::array<Requirement, bahamut::protocol::map::kRecruitmentRequirementCount> requirements =
        MakeRequirements();

    if (!payload.WriteUInt32(purposeId) || !payload.WriteUInt32(locationId) || !payload.WriteUInt32(subTaskId))
    {
        return std::nullopt;
    }

    for (const Requirement& requirement : requirements)
    {
        if (!WriteRequirement(payload, requirement))
        {
            return std::nullopt;
        }
    }

    if (!WriteFixedString(payload, comment, bahamut::protocol::map::kStartRecruitingRequestCommentSize) || !payload.WriteBytes(trailingBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::StartRecruitingRequest),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildEmptyRecruitmentRequestPacket(
    std::uint32_t                      sessionId,
    bahamut::protocol::MapClientOpcode opcode,
    std::vector<std::uint8_t>          payloadBytes = {})
{
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(opcode),
        sessionId,
        payloadBytes);
}

std::optional<bahamut::protocol::SubPacket> BuildRecruitmentDetailsRequestPacket(
    std::uint32_t             sessionId,
    std::uint64_t             recruitmentId,
    std::vector<std::uint8_t> trailingBytes = {})
{
    bahamut::protocol::ByteWriter payload(8 + trailingBytes.size());
    if (!payload.WriteUInt64(recruitmentId) || !payload.WriteBytes(trailingBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitmentDetailsRequest),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildRecruitmentSearchRequestPacket(
    std::uint32_t             sessionId,
    std::uint32_t             purposeId,
    std::uint32_t             locationId,
    std::uint32_t             discipleId,
    std::uint32_t             classjobId,
    std::uint8_t              unknown1,
    std::uint8_t              unknown2,
    std::string_view          text,
    std::vector<std::uint8_t> trailingBytes = {})
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kRecruitmentSearchRequestPayloadSize + trailingBytes.size());
    if (!payload.WriteUInt32(purposeId) || !payload.WriteUInt32(locationId) || !payload.WriteUInt32(discipleId) || !payload.WriteUInt32(classjobId) || !payload.WriteUInt8(unknown1) || !payload.WriteUInt8(unknown2) || !WriteString(payload, text) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    while (payload.Size() < bahamut::protocol::map::kRecruitmentSearchRequestPayloadSize)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }
    if (!payload.WriteBytes(trailingBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitmentSearchRequest),
        sessionId,
        payload.Bytes());
}

bahamut::protocol::map::CurrentRecruitmentDetailsPacket MakeCurrentRecruitmentDetails()
{
    bahamut::protocol::map::CurrentRecruitmentDetailsPacket details;
    details.recruiterName    = "Aldric";
    details.comment          = "Looking for party";
    details.purposeId        = 2;
    details.locationId       = 1;
    details.subTaskId        = 9;
    details.remainingSeconds = 7;
    details.requirements     = MakeRequirements();
    return details;
}

TEST_CASE("Start recruiting request packet parses its fields", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildStartRecruitingRequestPacket(0x100, 2, 1, 9, "Looking for party");

    BAHAMUT_REQUIRE(packet.has_value(), "start recruiting request packet should build");

    bahamut::protocol::map::StartRecruitingRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseStartRecruitingRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "start recruiting request should parse");
    BAHAMUT_REQUIRE(parsed.packet->purposeId == 2, "start recruiting request should preserve purpose id");
    BAHAMUT_REQUIRE(parsed.packet->locationId == 1, "start recruiting request should preserve location id");
    BAHAMUT_REQUIRE(parsed.packet->subTaskId == 9, "start recruiting request should preserve sub task id");
    BAHAMUT_REQUIRE(parsed.packet->requirements[0].discipleId == 1, "start recruiting request should preserve first disciple id");
    BAHAMUT_REQUIRE(parsed.packet->requirements[3].classjobId == 9, "start recruiting request should preserve fourth classjob id");
    BAHAMUT_REQUIRE(parsed.packet->requirements[3].num == 4, "start recruiting request should preserve fourth slot count");
    BAHAMUT_REQUIRE(parsed.packet->comment == "Looking for party", "start recruiting request should preserve comment");
}

TEST_CASE("Recruitment comment at the editor limit survives request and details", "[common][recruitment-packet]")
{
    const std::string                                 comment(360, 'a');
    const std::optional<bahamut::protocol::SubPacket> request = BuildStartRecruitingRequestPacket(0x100, 2, 1, 9, comment);
    BAHAMUT_REQUIRE(request.has_value(), "long comment request should build");
    const auto parsed = bahamut::protocol::map::ParseStartRecruitingRequestPacket(*request);
    BAHAMUT_REQUIRE((parsed.Succeeded() && parsed.packet->comment == comment), "long comment should parse whole");

    bahamut::protocol::map::CurrentRecruitmentDetailsPacket details = MakeCurrentRecruitmentDetails();
    details.comment                                                 = parsed.packet->comment;
    const auto reply                                                = bahamut::protocol::map::BuildCurrentRecruitmentDetailsPacket(0x100, details);
    BAHAMUT_REQUIRE(reply.has_value(), "long comment details should build");
    const auto begin = reply->payload.begin() + static_cast<std::ptrdiff_t>(bahamut::protocol::map::kCurrentRecruitmentDetailsCommentOffset);
    BAHAMUT_REQUIRE(std::string(begin, begin + 360) == comment, "long comment should be written whole");
    BAHAMUT_REQUIRE(begin[360] == 0, "long comment should stay NUL terminated");
}

TEST_CASE("Start recruiting request packet allows trailing bytes", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildStartRecruitingRequestPacket(0x100, 2, 1, 9, "Trailing", { 0xAA, 0xBB });

    BAHAMUT_REQUIRE(packet.has_value(), "start recruiting request trailing packet should build");

    bahamut::protocol::map::StartRecruitingRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseStartRecruitingRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "start recruiting request should allow trailing bytes");
    BAHAMUT_REQUIRE(parsed.packet->comment == "Trailing", "start recruiting request trailing packet should preserve comment");
}

TEST_CASE("Start recruiting request packet stops the comment at the first NUL", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildStartRecruitingRequestPacket(0x100, 2, 1, 9, std::string_view("Party\0junk", 10));

    BAHAMUT_REQUIRE(packet.has_value(), "start recruiting request with post-NUL bytes should build");

    bahamut::protocol::map::StartRecruitingRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseStartRecruitingRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "start recruiting request with post-NUL bytes should parse");
    BAHAMUT_REQUIRE(parsed.packet->comment == "Party", "start recruiting comment should end at the first NUL");
}

TEST_CASE("Start recruiting request packet yields an empty comment for a leading NUL", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildStartRecruitingRequestPacket(0x100, 2, 1, 9, std::string_view("\0Party", 6));

    BAHAMUT_REQUIRE(packet.has_value(), "start recruiting request with leading NUL should build");

    bahamut::protocol::map::StartRecruitingRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseStartRecruitingRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "start recruiting request with leading NUL should parse");
    BAHAMUT_REQUIRE(parsed.packet->comment.empty(), "start recruiting comment starting with NUL should be empty");
}

TEST_CASE("Start recruiting request packet rejects an invalid shape", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> good =
        BuildStartRecruitingRequestPacket(0x100, 2, 1, 9, "Good");
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::StartRecruitingRequest),
            0x100,
            std::vector<std::uint8_t>(
                bahamut::protocol::map::kStartRecruitingRequestPayloadSize - 1,
                0));

    BAHAMUT_REQUIRE((good.has_value() && shortPayload.has_value()), "invalid start recruiting request packets should build");

    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::AchievementRateRequest),
            0x100,
            good->payload);

    BAHAMUT_REQUIRE(wrongOpcode.has_value(), "wrong opcode start recruiting request should build");

    bahamut::protocol::map::StartRecruitingRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseStartRecruitingRequestPacket(*wrongOpcode);
    bahamut::protocol::map::StartRecruitingRequestPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseStartRecruitingRequestPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "start recruiting request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "start recruiting request should report wrong opcode");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "start recruiting request should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "start recruiting request should report short payload as incomplete");
}

TEST_CASE("Empty recruitment request parsers accept their opcodes", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> end =
        BuildEmptyRecruitmentRequestPacket(
            0x100,
            bahamut::protocol::MapClientOpcode::EndRecruitingRequest,
            { 0xAA });
    std::optional<bahamut::protocol::SubPacket> state =
        BuildEmptyRecruitmentRequestPacket(
            0x100,
            bahamut::protocol::MapClientOpcode::RecruiterStateRequest,
            { 0xBB });

    BAHAMUT_REQUIRE((end.has_value() && state.has_value()), "empty recruitment request packets should build");

    bahamut::protocol::map::EmptyRecruitmentRequestPacketParseResult endResult =
        bahamut::protocol::map::ParseEndRecruitingRequestPacket(*end);
    bahamut::protocol::map::EmptyRecruitmentRequestPacketParseResult stateResult =
        bahamut::protocol::map::ParseRecruiterStateRequestPacket(*state);

    BAHAMUT_REQUIRE(endResult.Succeeded(), "end recruiting request should parse by opcode");
    BAHAMUT_REQUIRE(stateResult.Succeeded(), "recruiter state request should parse by opcode");
}

TEST_CASE("Recruitment details request packet parses its fields", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildRecruitmentDetailsRequestPacket(0x100, 0x1122334455667788, { 0xAA });

    BAHAMUT_REQUIRE(packet.has_value(), "recruitment details request packet should build");

    bahamut::protocol::map::RecruitmentDetailsRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseRecruitmentDetailsRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "recruitment details request should parse");
    BAHAMUT_REQUIRE(parsed.packet->recruitmentId == 0x1122334455667788, "recruitment details request should preserve recruitment id");
}

TEST_CASE("Recruitment details request packet rejects an invalid shape", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> good =
        BuildRecruitmentDetailsRequestPacket(0x100, 0x1122334455667788);
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitmentDetailsRequest),
            0x100,
            std::vector<std::uint8_t>(7, 0));

    BAHAMUT_REQUIRE((good.has_value() && shortPayload.has_value()), "invalid recruitment details request packets should build");

    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruiterStateRequest),
            0x100,
            good->payload);

    BAHAMUT_REQUIRE(wrongOpcode.has_value(), "wrong opcode recruitment details request should build");

    bahamut::protocol::map::RecruitmentDetailsRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseRecruitmentDetailsRequestPacket(*wrongOpcode);
    bahamut::protocol::map::RecruitmentDetailsRequestPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseRecruitmentDetailsRequestPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "recruitment details request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "recruitment details request should report wrong opcode");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "recruitment details request should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "recruitment details request should report short payload as incomplete");
}

TEST_CASE("Recruitment search request packet parses its fields", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildRecruitmentSearchRequestPacket(0x100, 2, 1, 22, 17, 0xAA, 0xBB, "healer");

    BAHAMUT_REQUIRE(packet.has_value(), "recruitment search request packet should build");

    bahamut::protocol::map::RecruitmentSearchRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseRecruitmentSearchRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "recruitment search request should parse");
    BAHAMUT_REQUIRE(parsed.packet->purposeId == 2, "recruitment search request should preserve purpose id");
    BAHAMUT_REQUIRE(parsed.packet->locationId == 1, "recruitment search request should preserve location id");
    BAHAMUT_REQUIRE(parsed.packet->discipleId == 22, "recruitment search request should preserve disciple id");
    BAHAMUT_REQUIRE(parsed.packet->classjobId == 17, "recruitment search request should preserve classjob id");
    BAHAMUT_REQUIRE((parsed.packet->level == 0xAA && parsed.packet->classMode == 0xBB), "recruitment search request should preserve level and class mode");
    BAHAMUT_REQUIRE(parsed.packet->text == "healer", "recruitment search request should preserve text");
}

TEST_CASE("Recruitment search request rejects an invalid shape", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> good =
        BuildRecruitmentSearchRequestPacket(0x100, 2, 1, 22, 17, 0, 0, "healer");
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitmentSearchRequest),
            0x100,
            std::vector<std::uint8_t>(
                bahamut::protocol::map::kRecruitmentSearchRequestPrefixSize - 1,
                0));

    BAHAMUT_REQUIRE((good.has_value() && shortPayload.has_value()), "invalid recruitment search request packets should build");

    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitmentDetailsRequest),
            0x100,
            good->payload);

    BAHAMUT_REQUIRE(wrongOpcode.has_value(), "wrong opcode recruitment search request should build");

    bahamut::protocol::map::RecruitmentSearchRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseRecruitmentSearchRequestPacket(*wrongOpcode);
    bahamut::protocol::map::RecruitmentSearchRequestPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseRecruitmentSearchRequestPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "recruitment search request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "recruitment search request should report wrong opcode");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "recruitment search request should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "recruitment search request should report short payload as incomplete");
}

TEST_CASE("Recruitment response packets build their shapes", "[common][recruitment-packet]")
{
    std::optional<bahamut::protocol::SubPacket> start =
        bahamut::protocol::map::BuildStartRecruitingResponsePacket(0x100, true);
    std::optional<bahamut::protocol::SubPacket> startFailed =
        bahamut::protocol::map::BuildStartRecruitingResponsePacket(0x100, false);
    std::optional<bahamut::protocol::SubPacket> end =
        bahamut::protocol::map::BuildEndRecruitmentPacket(0x100);
    std::optional<bahamut::protocol::SubPacket> state =
        bahamut::protocol::map::BuildRecruiterStatePacket(
            0x100,
            true,
            false,
            0x1122334455667788);

    BAHAMUT_REQUIRE((start.has_value() && startFailed.has_value() && end.has_value() && state.has_value()), "recruitment response packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*start, bahamut::protocol::MapServerOpcode::StartRecruitingResponse), "start recruiting response should preserve opcode");
    BAHAMUT_REQUIRE(start->payload.size() == bahamut::protocol::map::kStartRecruitingResponsePayloadSize, "start recruiting response should use payload size");
    BAHAMUT_REQUIRE(start->payload[0] == 1, "start recruiting response should write success byte");
    BAHAMUT_REQUIRE(startFailed->payload[0] == 0, "start recruiting response should write failure byte");
    BAHAMUT_REQUIRE(HasOpcode(*end, bahamut::protocol::MapServerOpcode::EndRecruitment), "end recruitment should preserve opcode");
    BAHAMUT_REQUIRE(end->payload.size() == bahamut::protocol::map::kEndRecruitmentPayloadSize, "end recruitment should use payload size");
    BAHAMUT_REQUIRE(end->payload[0] == 1, "end recruitment should write success byte");
    BAHAMUT_REQUIRE(HasOpcode(*state, bahamut::protocol::MapServerOpcode::RecruiterState), "recruiter state should preserve opcode");
    BAHAMUT_REQUIRE(state->payload.size() == bahamut::protocol::map::kRecruiterStatePayloadSize, "recruiter state should use payload size");
    BAHAMUT_REQUIRE((state->payload[0] == 0x88 && state->payload[7] == 0x11), "recruiter state should write recruitment id little-endian");
    BAHAMUT_REQUIRE(state->payload[12] == 0, "recruiter state should write recruiter flag");
    BAHAMUT_REQUIRE(state->payload[13] == 1, "recruiter state should write recruiting flag");
    BAHAMUT_REQUIRE((state->payload[14] == 0 && state->payload[23] == 0), "recruiter state should zero trailing payload bytes");
}

TEST_CASE("Current recruitment details packet builds its shape", "[common][recruitment-packet]")
{
    bahamut::protocol::map::CurrentRecruitmentDetailsPacket details =
        MakeCurrentRecruitmentDetails();
    details.currentCounts = { 1, 2, 3, 4 };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildCurrentRecruitmentDetailsPacket(0x100, details);
    std::optional<bahamut::protocol::SubPacket> empty =
        bahamut::protocol::map::BuildEmptyCurrentRecruitmentDetailsPacket(0x100);

    BAHAMUT_REQUIRE((packet.has_value() && empty.has_value()), "current recruitment details packets should build");

    const std::size_t commentOffset =
        bahamut::protocol::map::kCurrentRecruitmentDetailsCommentOffset;
    const std::size_t nameOffset =
        bahamut::protocol::map::kCurrentRecruitmentDetailsRecruiterNameOffset;
    const std::size_t stateFlagOffset =
        bahamut::protocol::map::kCurrentRecruitmentDetailsStateFlagOffset;

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::CurrentRecruitmentDetails), "current recruitment details should preserve opcode");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kCurrentRecruitmentDetailsPayloadSize, "current recruitment details should use payload size");
    BAHAMUT_REQUIRE(packet->payload[0] == 2, "current recruitment details should write purpose id");
    BAHAMUT_REQUIRE(packet->payload[4] == 1, "current recruitment details should write location id");
    BAHAMUT_REQUIRE(packet->payload[8] == 9, "current recruitment details should write sub task id");
    BAHAMUT_REQUIRE(packet->payload[12] == 7, "current recruitment details should write time since start");
    BAHAMUT_REQUIRE((packet->payload[16] == 1 && packet->payload[20] == 2), "current recruitment details should write first requirement");
    BAHAMUT_REQUIRE((packet->payload[52] == 8 && packet->payload[56] == 9), "current recruitment details should write fourth requirement");
    // xivl-decomp:docs/net/current-recruitment-member-count.md: current counts at +0x1B+0x0C*i.
    BAHAMUT_REQUIRE((packet->payload[0x1B] == 1 && packet->payload[0x27] == 2 && packet->payload[0x33] == 3 && packet->payload[0x3F] == 4),
                    "current recruitment details should write each current member count");
    BAHAMUT_REQUIRE(packet->payload[commentOffset] == 'L', "current recruitment details should write comment at offset");
    BAHAMUT_REQUIRE(packet->payload[nameOffset] == 'A', "current recruitment details should write recruiter name at offset");
    BAHAMUT_REQUIRE(packet->payload[stateFlagOffset] == 1, "current recruitment details should set details state flag");
    BAHAMUT_REQUIRE(empty->payload.size() == bahamut::protocol::map::kCurrentRecruitmentDetailsPayloadSize, "empty current recruitment details should use payload size");
    BAHAMUT_REQUIRE((empty->payload[0] == 0 && empty->payload[stateFlagOffset] == 0), "empty current recruitment details should remain zero-filled");
}

} // namespace

TEST_CASE("Recruitment result rows encode and the echoed acceptance key parses", "[common][protocol][recruitment][recruitment-packet]")
{
    using namespace bahamut::protocol;
    map::RecruitmentSearchRow row;
    row.key                 = { 0x11223344, 0x00000001, 0x99AABBCC, 0xDDEEFF00, 0x01020304 };
    row.purposeId           = 16;
    row.locationId          = 200;
    row.discipleId          = 22;
    row.classjobId          = 17;
    row.demand              = 8;
    row.current             = 7;
    row.recruiterName       = "Recruiter One";
    const std::array rows   = { row };
    const auto       packet = map::BuildRecruitmentSearchResultsPacket(0x100, rows, 31);
    REQUIRE(packet);
    CHECK(packet->GameOpcode() == 0x01C7);
    REQUIRE(packet->payload.size() == 0x968);
    ByteReader header(packet->payload);
    CHECK(header.ReadUInt32() == row.key[0]);
    CHECK(header.ReadUInt32() == row.key[1]);
    CHECK(header.ReadUInt32() == row.key[2]);
    CHECK(header.ReadUInt32() == 0);
    CHECK(header.ReadUInt32() == row.key[3]);
    CHECK(header.ReadUInt32() == row.key[4]);
    CHECK(header.ReadUInt32() == 16);
    CHECK(header.ReadUInt32() == 200);
    CHECK(header.ReadUInt32() == 22);
    CHECK(header.ReadUInt32() == 17);
    CHECK(header.ReadUInt8() == 8);
    CHECK(header.ReadUInt8() == 7);
    CHECK(packet->payload[0x2A] == 'R');
    ByteReader counts(std::span<const std::uint8_t>(packet->payload).subspan(0x960));
    CHECK(counts.ReadUInt32() == 1);
    CHECK(counts.ReadUInt32() == 31);
    auto selectedKey   = std::vector<std::uint8_t>(packet->payload.begin(), packet->payload.begin() + 24);
    selectedKey[12]    = 0xFF;
    const auto request = MakeGameMessageSubPacket(0x01C6, 0x100, selectedKey);
    REQUIRE(request);
    const auto parsed = map::ParseRecruitingAcceptedPacket(*request);
    REQUIRE(parsed.Succeeded());
    CHECK(parsed.packet->key == row.key);
    for (std::size_t size = 0; size < 24; ++size)
    {
        const auto shortPacket = MakeGameMessageSubPacket(0x01C6, 0x100, std::span<const std::uint8_t>(selectedKey).first(size));
        REQUIRE(shortPacket);
        CHECK_FALSE(map::ParseRecruitingAcceptedPacket(*shortPacket).Succeeded());
    }
    for (const bool accepted : { false, true })
    {
        const auto answer = map::BuildRecruitmentAcceptanceAnswerPacket(0x100, accepted);
        REQUIRE(answer);
        CHECK(answer->GameOpcode() == 0x01C6);
        std::vector<std::uint8_t> expected(8, 0);
        expected[0] = accepted ? 1 : 0;
        CHECK(answer->payload == expected);
    }
    CHECK(map::BuildRecruitmentSearchResultsPacket(0x100, {}, 0)->payload[0x960] == 0);
    CHECK_FALSE(map::BuildRecruitmentSearchResultsPacket(0x100, std::vector<map::RecruitmentSearchRow>(31), 31));
    const auto search = MakeGameMessageSubPacket(0x01C7, 0x100, std::vector<std::uint8_t>(56, 0));
    REQUIRE(search);
    REQUIRE(map::ParseRecruitmentSearchRequestPacket(*search).Succeeded());
    for (std::size_t size = 0; size < 56; ++size)
    {
        const auto shortSearch = MakeGameMessageSubPacket(0x01C7, 0x100, std::span<const std::uint8_t>(search->payload).first(size));
        REQUIRE(shortSearch);
        CHECK_FALSE(map::ParseRecruitmentSearchRequestPacket(*shortSearch).Succeeded());
    }
}
