#include "protocol/game/s2c/0x01d1_faq_body_response.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;

std::optional<SubPacket> BuildFaqBodyResponsePacket(
    std::uint32_t    sourceActorId,
    std::string_view bodyText,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kFaqBodyResponsePayloadSize);
    if (!payload.WriteUInt32(0) || !WriteAsciiLimited(payload, bodyText, kFaqBodyResponseTextSize))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::FaqBodyResponse,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
