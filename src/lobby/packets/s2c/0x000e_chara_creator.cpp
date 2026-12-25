#include "packets/s2c/0x000e_chara_creator.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::lobby
{

std::optional<SubPacket> BuildCharaCreatorPacket(
    const CharaCreatorPacket& packet,
    std::uint32_t             timestamp)
{
    ByteWriter writer(kCharaCreatorPayloadSize);
    if (!writer.WriteUInt64(packet.sequence) || !writer.WriteUInt8(1) || !writer.WriteUInt8(1) || !writer.WriteUInt16(packet.command) || !writer.WriteUInt32(0) || !writer.WriteUInt32(packet.pid) || !writer.WriteUInt32(packet.cid) || !writer.WriteUInt8(packet.slot) || !writer.WriteUInt8(packet.flags) || !writer.WriteUInt16(0) || !writer.WriteUInt32(packet.ticket) || !WritePaddedAscii(writer, packet.characterName, kLobbyCharaCreatorNameSize) || !WritePaddedAscii(writer, packet.worldName, kLobbyCharaCreatorWorldNameSize) || !PadPayload(writer))
    {
        return std::nullopt;
    }

    return MakeLobbyGameMessage(LobbyOpcode::CharaCreator, writer, timestamp);
}

} // namespace bahamut::protocol::lobby
