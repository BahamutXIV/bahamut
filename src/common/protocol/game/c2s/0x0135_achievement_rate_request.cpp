#include "protocol/game/c2s/0x0135_achievement_rate_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool AchievementRateRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

AchievementRateRequestPacketParseResult ParseAchievementRateRequestPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::AchievementRateRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kAchievementRateRequestPayloadPrefixSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> achievementId = reader.ReadUInt32();
    if (!achievementId.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return {
        AchievementRateRequestPacket{ *achievementId },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
