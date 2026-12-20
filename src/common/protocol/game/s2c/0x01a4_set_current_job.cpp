#include "protocol/game/s2c/0x01a4_set_current_job.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <array>
#include <limits>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildSetCurrentJobPacket(
    std::uint32_t sourceActorId,
    std::uint32_t jobId,
    std::uint32_t timestamp)
{
    if (jobId > std::numeric_limits<std::uint8_t>::max())
    {
        return std::nullopt;
    }

    // The receiver reads one byte: xivl-decomp:docs/actor/job-soulstone-state.md.
    constexpr std::array<std::uint8_t, 7> opaqueBytes{};
    ByteWriter                            payload(0x08);
    if (!payload.WriteUInt8(static_cast<std::uint8_t>(jobId)) || !payload.WriteBytes(opaqueBytes))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetCurrentJob,
        sourceActorId,
        payload.Bytes(),
        timestamp);
}

} // namespace bahamut::protocol::map
