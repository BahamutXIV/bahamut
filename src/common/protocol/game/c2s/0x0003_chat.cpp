#include "protocol/game/c2s/0x0003_chat.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::ReadNulTerminatedText;

bool ChatMessagePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

ChatMessagePacketParseResult ParseChatMessagePacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::Chat))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kChatMessagePrefixSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> unknown  = reader.ReadUInt64();
    std::optional<float>         x        = reader.ReadFloat32();
    std::optional<float>         y        = reader.ReadFloat32();
    std::optional<float>         z        = reader.ReadFloat32();
    std::optional<float>         rotation = reader.ReadFloat32();
    std::optional<std::uint32_t> logType  = reader.ReadUInt32();
    if (!unknown.has_value() || !x.has_value() || !y.has_value() || !z.has_value() || !rotation.has_value() || !logType.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    const std::size_t messageSize =
        std::min(reader.Remaining(), kChatMessageTextSize);
    std::optional<std::vector<std::uint8_t>> messageBytes = reader.ReadBytes(messageSize);
    if (!messageBytes.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    // Preserve control-bearing bytes to the first NUL or fixed-field end.
    std::string message = ReadNulTerminatedText(*messageBytes);

    return {
        ChatMessagePacket{
            *unknown,
            *x,
            *y,
            *z,
            *rotation,
            *logType,
            std::move(message) },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
