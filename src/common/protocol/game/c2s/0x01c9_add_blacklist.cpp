#include "protocol/game/c2s/0x01c9_add_blacklist.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::ReadNulTerminatedText;

bool AddRemoveSocialPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

AddRemoveSocialPacketParseResult ParseAddRemoveSocialPacket(
    const SubPacket& subPacket,
    MapClientOpcode  expectedOpcode)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(expectedOpcode))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kSocialNameSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::span<const std::uint8_t> nameBytes =
        std::span<const std::uint8_t>(subPacket.payload).subspan(0, kSocialNameSize);

    return { AddRemoveSocialPacket{ ReadNulTerminatedText(nameBytes) }, PacketParseError::None };
}

AddRemoveSocialPacketParseResult ParseAddBlacklistPacket(const SubPacket& subPacket)
{
    return ParseAddRemoveSocialPacket(subPacket, MapClientOpcode::AddBlacklist);
}

} // namespace bahamut::protocol::map
