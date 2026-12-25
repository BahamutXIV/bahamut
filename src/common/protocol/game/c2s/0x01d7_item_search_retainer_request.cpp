#include "protocol/game/c2s/0x01d7_item_search_retainer_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

std::optional<ItemSearchRetainerRequest> ParseItemSearchRetainerRequestPacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::ItemSearchRetainerRequest) ||
        packet.payload.size() != kItemSearchRetainerRequestPayloadSize)
    {
        return std::nullopt;
    }
    ByteReader reader(packet.payload);
    const auto itemId = reader.ReadUInt32();
    if (!itemId)
    {
        return std::nullopt;
    }
    return ItemSearchRetainerRequest{ *itemId };
}

} // namespace bahamut::protocol::map
