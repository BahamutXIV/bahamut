#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::ReadNulTerminatedText;

bool RecruitmentSearchRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

RecruitmentSearchRequestPacketParseResult ParseRecruitmentSearchRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::RecruitmentSearchRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kRecruitmentSearchRequestPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> purposeId  = reader.ReadUInt32();
    std::optional<std::uint32_t> locationId = reader.ReadUInt32();
    std::optional<std::uint32_t> discipleId = reader.ReadUInt32();
    std::optional<std::uint32_t> classjobId = reader.ReadUInt32();
    std::optional<std::uint8_t>  level      = reader.ReadUInt8();
    std::optional<std::uint8_t>  classMode  = reader.ReadUInt8();
    if (!purposeId.has_value() || !locationId.has_value() || !discipleId.has_value() || !classjobId.has_value() || !level.has_value() || !classMode.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    const std::size_t                        textSize  = reader.Remaining() < kRecruitmentSearchRequestTextSize
                                                             ? reader.Remaining()
                                                             : kRecruitmentSearchRequestTextSize;
    std::optional<std::vector<std::uint8_t>> textBytes = reader.ReadBytes(textSize);
    if (!textBytes.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return {
        RecruitmentSearchRequestPacket{
            *purposeId,
            *locationId,
            *discipleId,
            *classjobId,
            *level,
            *classMode,
            ReadNulTerminatedText(*textBytes) },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
