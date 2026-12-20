#include "protocol/game/s2c/0x01c5_recruiter_state.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteZeroBytes;

std::optional<SubPacket> BuildRecruiterStatePacket(
    std::uint32_t sourceActorId,
    bool          isRecruiting,
    bool          isRecruiter,
    std::uint64_t recruitmentId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kRecruiterStatePayloadSize);
    if (!payload.WriteUInt64(recruitmentId) || !payload.WriteUInt32(0) || !payload.WriteUInt8(isRecruiter ? 1 : 0) || !payload.WriteUInt8(isRecruiting ? 1 : 0) || !WriteZeroBytes(payload, payload.Remaining()))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::RecruiterState,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
