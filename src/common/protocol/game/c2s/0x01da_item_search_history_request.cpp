#include "protocol/game/c2s/0x01da_item_search_history_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

std::optional<ItemSearchHistoryRequest> ParseItemSearchHistoryRequestPacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::ItemSearchHistoryRequest) ||
        packet.payload.size() != kItemSearchHistoryRequestPayloadSize)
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
    return ItemSearchHistoryRequest{ *city, *itemKind, *itemId };
}

} // namespace bahamut::protocol::map
