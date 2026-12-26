#include "protocol/game/c2s/0x01d8_item_search_list_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

std::optional<ItemSearchListRequest> ParseItemSearchListRequestPacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::ItemSearchListRequest) ||
        packet.payload.size() != kItemSearchListRequestPayloadSize)
    {
        return std::nullopt;
    }
    ByteReader reader(packet.payload);
    const auto city          = reader.ReadUInt32();
    const auto districtIndex = reader.ReadUInt32();
    const auto itemKind      = reader.ReadUInt32();
    const auto maximumLevel  = reader.ReadUInt32();
    const auto minimumLevel  = reader.ReadUInt32();
    if (!city || !districtIndex || !itemKind || !maximumLevel || !minimumLevel)
    {
        return std::nullopt;
    }
    return ItemSearchListRequest{ *city, *districtIndex, *itemKind, *maximumLevel, *minimumLevel };
}

} // namespace bahamut::protocol::map
