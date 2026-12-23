#include "protocol/game/s2c/0x0003_send_message.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::Utf8Truncated;
using support::WriteAsciiLimited;
using support::WriteZeroBytes;

std::optional<SubPacket> BuildSendMessagePacket(
    std::uint32_t    sourceActorId,
    std::uint32_t    messageType,
    std::string_view sender,
    std::string_view message,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kSendMessagePayloadSize);
    if (!WriteAsciiLimited(payload, Utf8Truncated(sender, kSendMessageSenderSize), kSendMessageSenderSize) || !WriteZeroBytes(payload, kSendMessageTypeOffset - payload.Size()) || !payload.WriteUInt32(messageType) || !WriteAsciiLimited(payload, Utf8Truncated(message, kChatMessageTextSize), kChatMessageTextSize))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::SendMessage,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
