#include "protocol/game/s2c/0x01c4_end_recruitment.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildEndRecruitmentPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kEndRecruitmentPayloadSize);
    if (!payload.WriteUInt8(1))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::EndRecruitment,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
