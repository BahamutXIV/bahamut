#include "protocol/game/c2s/0x01d9_item_search_price_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

std::optional<ItemSearchPriceRequest> ParseItemSearchPriceRequestPacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::ItemSearchPriceRequest) ||
        packet.payload.size() != kItemSearchPriceRequestPayloadSize)
    {
        return std::nullopt;
    }
    ByteReader reader(packet.payload);
    const auto city     = reader.ReadUInt32();
    const auto itemKind = reader.ReadUInt32();
    const auto itemId   = reader.ReadUInt32();
    if (!city || !itemKind || !itemId)
    {
        return std::nullopt;
    }
    return ItemSearchPriceRequest{ *city, *itemKind, *itemId };
}

} // namespace bahamut::protocol::map
