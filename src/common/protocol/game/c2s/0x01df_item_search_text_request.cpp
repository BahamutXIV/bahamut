#include "protocol/game/c2s/0x01df_item_search_text_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <span>

namespace bahamut::protocol::map
{

std::optional<ItemSearchTextRequest> ParseItemSearchTextRequestPacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::ItemSearchTextRequest) ||
        packet.payload.size() != kItemSearchTextRequestPayloadSize)
    {
        return std::nullopt;
    }
    ByteReader reader(packet.payload);
    const auto city = reader.ReadUInt32();
    if (!city)
    {
        return std::nullopt;
    }
    return ItemSearchTextRequest{ *city, game::support::ReadNulTerminatedText(std::span(packet.payload).subspan(0x18)) };
}

} // namespace bahamut::protocol::map
