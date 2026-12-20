#include "protocol/game/s2c/0x01c3_start_recruiting_response.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildStartRecruitingResponsePacket(
    std::uint32_t sourceActorId,
    bool          success,
    std::uint32_t timestamp)
{
    ByteWriter payload(kStartRecruitingResponsePayloadSize);
    if (!payload.WriteUInt8(success ? 1 : 0))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::StartRecruitingResponse,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
