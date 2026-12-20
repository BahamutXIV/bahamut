#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"

#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

namespace
{

[[nodiscard]] EmptyRecruitmentRequestPacketParseResult ParseEmptyRequestPacket(
    const SubPacket& subPacket,
    MapClientOpcode  expectedOpcode)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(expectedOpcode))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    return { EmptyRecruitmentRequestPacket{}, PacketParseError::None };
}

} // namespace

bool EmptyRecruitmentRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

EmptyRecruitmentRequestPacketParseResult ParseEndRecruitingRequestPacket(
    const SubPacket& subPacket)
{
    return ParseEmptyRequestPacket(subPacket, MapClientOpcode::EndRecruitingRequest);
}

} // namespace bahamut::protocol::map
