#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

bool RecruitingAcceptedPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

RecruitingAcceptedPacketParseResult ParseRecruitingAcceptedPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::RecruitingAccepted))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < 24)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }
    ByteReader               reader(subPacket.payload);
    RecruitingAcceptedPacket packet;
    packet.key[0]       = *reader.ReadUInt32();
    packet.key[1]       = *reader.ReadUInt32();
    packet.key[2]       = *reader.ReadUInt32();
    const auto reserved = reader.ReadUInt32();
    (void)reserved;
    packet.key[3] = *reader.ReadUInt32();
    packet.key[4] = *reader.ReadUInt32();
    return { packet, PacketParseError::None };
}

} // namespace bahamut::protocol::map
