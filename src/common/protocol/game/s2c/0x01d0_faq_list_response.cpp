#include "protocol/game/s2c/0x01d0_faq_list_response.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteFixedWidthTextRows;

std::optional<SubPacket> BuildFaqListResponsePacket(
    std::uint32_t                     sourceActorId,
    std::span<const std::string_view> faqTitles,
    std::uint32_t                     timestamp)
{
    ByteWriter payload(kFaqListResponsePayloadSize);
    if (!WriteFixedWidthTextRows(payload, faqTitles, kFaqListResponseMaxTitles, kFaqListResponseTitleSize))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::FaqListResponse,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
