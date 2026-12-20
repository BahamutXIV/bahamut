#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool RecruitmentDetailsRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

RecruitmentDetailsRequestPacketParseResult ParseRecruitmentDetailsRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::RecruitmentDetailsRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < sizeof(std::uint64_t))
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> recruitmentId = reader.ReadUInt64();
    if (!recruitmentId.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { RecruitmentDetailsRequestPacket{ *recruitmentId }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
