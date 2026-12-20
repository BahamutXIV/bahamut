#include "protocol/game/c2s/0x01c5_recruiter_state_request.h"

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

EmptyRecruitmentRequestPacketParseResult ParseRecruiterStateRequestPacket(
    const SubPacket& subPacket)
{
    return ParseEmptyRequestPacket(subPacket, MapClientOpcode::RecruiterStateRequest);
}

} // namespace bahamut::protocol::map
