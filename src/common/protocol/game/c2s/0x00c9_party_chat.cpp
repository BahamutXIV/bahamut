#include "protocol/game/c2s/0x00c9_party_chat.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::protocol::world
{

bool PartyChatMessagePacketParseResult::Succeeded() const
{
    return error == PacketParseError::None && packet.has_value();
}

PartyChatMessagePacketParseResult ParsePartyChatMessagePacket(const SubPacket& subPacket)
{
    if (!subPacket.gameMessage.has_value() || subPacket.gameMessage->opcode != static_cast<std::uint16_t>(WorldClientOpcode::PartyChat))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.gameMessage->magic != 0x14 ||
        subPacket.gameMessage->unknown5 != 0 ||
        subPacket.gameMessage->timestamp != kPartyChatSelector ||
        subPacket.gameMessage->unknown6 != 0 ||
        subPacket.payload.size() != kPartyChatPayloadSize)
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    ByteReader                               reader(subPacket.payload);
    std::optional<std::uint32_t>             selectedGroupEntryToken = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> messageBytes =
        reader.ReadBytes(kPartyChatMessageTextSize);
    std::optional<std::vector<std::uint8_t>> opaqueTailBytes =
        reader.ReadBytes(kPartyChatOpaqueTailSize);
    if (!selectedGroupEntryToken.has_value() || !messageBytes.has_value() || !opaqueTailBytes.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    // Controls are opaque bytes, and a full field need not contain a NUL.
    // See docs/protocol/chat-text.md and AT-CHAT-002.
    std::string                                        message = game::support::ReadNulTerminatedText(*messageBytes);
    std::array<std::uint8_t, kPartyChatOpaqueTailSize> opaqueTail{};
    std::copy(opaqueTailBytes->begin(), opaqueTailBytes->end(), opaqueTail.begin());

    return {
        SelectedGroupChatMessagePacket{ *selectedGroupEntryToken, std::move(message), opaqueTail },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::world
