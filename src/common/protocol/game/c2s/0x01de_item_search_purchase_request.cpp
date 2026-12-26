#include "protocol/game/c2s/0x01de_item_search_purchase_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

std::optional<ItemSearchPurchaseRequest> ParseItemSearchPurchaseRequestPacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::ItemSearchPurchaseRequest) ||
        packet.payload.size() != kItemSearchPurchaseRequestPayloadSize)
    {
        return std::nullopt;
    }
    ByteReader reader(packet.payload);
    const auto listingId       = reader.ReadUInt64();
    const auto itemId          = reader.ReadUInt32();
    const auto districtIndex   = reader.ReadUInt32();
    const auto price           = reader.ReadUInt32();
    const auto listingQuantity = reader.ReadUInt32();
    const auto quantity        = reader.ReadUInt32();
    const auto setSale         = reader.ReadUInt8();
    const auto quality         = reader.ReadUInt8();
    if (!listingId || !itemId || !districtIndex || !price || !listingQuantity || !quantity || !setSale || !quality)
    {
        return std::nullopt;
    }
    return ItemSearchPurchaseRequest{ *listingId,
                                      *itemId,
                                      *districtIndex,
                                      static_cast<std::int32_t>(*price),
                                      static_cast<std::int32_t>(*listingQuantity),
                                      *quantity,
                                      *setSale != 0,
                                      *quality };
}

} // namespace bahamut::protocol::map
