#include "protocol/game/s2c/0x01c8_current_recruitment_details.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteZeroBytes;

namespace
{

[[nodiscard]] bool WriteRequirement(ByteWriter& writer, const RecruitmentRequirement& requirement, std::uint8_t current)
{
    return writer.WriteUInt32(requirement.discipleId) && writer.WriteUInt32(requirement.classjobId) && writer.WriteUInt8(requirement.minLvl) && writer.WriteUInt8(requirement.maxLvl) && writer.WriteUInt8(requirement.num) && writer.WriteUInt8(current);
}

} // namespace

std::optional<SubPacket> BuildCurrentRecruitmentDetailsPacket(
    std::uint32_t                          sourceActorId,
    const CurrentRecruitmentDetailsPacket& details,
    std::uint32_t                          timestamp)
{
    ByteWriter payload(kCurrentRecruitmentDetailsPayloadSize);
    if (!payload.WriteUInt32(details.purposeId) || !payload.WriteUInt32(details.locationId) || !payload.WriteUInt32(details.subTaskId) || !payload.WriteUInt32(details.timeSinceStart))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < details.requirements.size(); ++index)
    {
        if (!WriteRequirement(payload, details.requirements[index], details.currentCounts[index]))
        {
            return std::nullopt;
        }
    }

    if (!WriteAsciiLimited(payload, details.comment, kStartRecruitingRequestCommentSize) || !WriteZeroBytes(payload, kCurrentRecruitmentDetailsRecruiterNameOffset - payload.Size()) || !WriteAsciiLimited(payload, details.recruiterName, kCurrentRecruitmentDetailsRecruiterNameSize) || !WriteZeroBytes(payload, kCurrentRecruitmentDetailsStateFlagOffset - payload.Size()) || !payload.WriteUInt8(1))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::CurrentRecruitmentDetails,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

std::optional<SubPacket> BuildEmptyCurrentRecruitmentDetailsPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kCurrentRecruitmentDetailsPayloadSize);

    return MakeMapServerPacket(
        MapServerOpcode::CurrentRecruitmentDetails,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
