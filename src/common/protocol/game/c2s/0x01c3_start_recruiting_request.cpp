#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::ReadNulTerminatedText;

bool StartRecruitingRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

StartRecruitingRequestPacketParseResult ParseStartRecruitingRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::StartRecruitingRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kStartRecruitingRequestPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> purposeId  = reader.ReadUInt32();
    std::optional<std::uint32_t> locationId = reader.ReadUInt32();
    std::optional<std::uint32_t> subTaskId  = reader.ReadUInt32();
    if (!purposeId.has_value() || !locationId.has_value() || !subTaskId.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    StartRecruitingRequestPacket packet;
    packet.purposeId  = *purposeId;
    packet.locationId = *locationId;
    packet.subTaskId  = *subTaskId;

    for (RecruitmentRequirement& requirement : packet.requirements)
    {
        std::optional<std::uint32_t> discipleId = reader.ReadUInt32();
        std::optional<std::uint32_t> classjobId = reader.ReadUInt32();
        std::optional<std::uint8_t>  minLvl     = reader.ReadUInt8();
        std::optional<std::uint8_t>  maxLvl     = reader.ReadUInt8();
        std::optional<std::uint8_t>  num        = reader.ReadUInt8();
        std::optional<std::uint8_t>  unknown    = reader.ReadUInt8();
        if (!discipleId.has_value() || !classjobId.has_value() || !minLvl.has_value() || !maxLvl.has_value() || !num.has_value() || !unknown.has_value())
        {
            return { std::nullopt, PacketParseError::Incomplete };
        }

        requirement.discipleId = *discipleId;
        requirement.classjobId = *classjobId;
        requirement.minLvl     = *minLvl;
        requirement.maxLvl     = *maxLvl;
        requirement.num        = *num;
        requirement.unknown    = *unknown;
    }

    std::optional<std::vector<std::uint8_t>> commentBytes =
        reader.ReadBytes(kStartRecruitingRequestCommentSize);
    if (!commentBytes.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    packet.comment = ReadNulTerminatedText(*commentBytes);
    return { std::move(packet), PacketParseError::None };
}

} // namespace bahamut::protocol::map
