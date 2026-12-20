#include "protocol/game/s2c/0x00d0_set_actor_speed.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt8At;
using support::WriteZeroBytes;

namespace
{

inline constexpr std::size_t kSetActorSpeedPayloadSize  = 0x88;
inline constexpr std::size_t kSetActorSpeedFooterOffset = 0x80;
inline constexpr std::size_t kSetActorSpeedBandSize     = 8;

[[nodiscard]] bool WriteSpeedEntry(ByteWriter& writer, float speed, std::uint32_t index)
{
    return writer.WriteFloat32(speed) && writer.WriteUInt32(index);
}

} // namespace

std::optional<SubPacket> BuildSetActorSpeedPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return BuildSetActorSpeedPacket(
        sourceActorId,
        kSetActorSpeedDefaultStop,
        kSetActorSpeedDefaultWalk,
        kSetActorSpeedDefaultRun,
        kSetActorSpeedDefaultActive,
        timestamp);
}

std::optional<SubPacket> BuildSetActorSpeedPacket(
    std::uint32_t sourceActorId,
    float         stopSpeed,
    float         walkSpeed,
    float         runSpeed,
    float         activeSpeed,
    std::uint32_t timestamp)
{
    const std::array<float, 4> speeds = { stopSpeed, walkSpeed, runSpeed, activeSpeed };
    return BuildSetActorSpeedBandsPacket(sourceActorId, speeds, timestamp);
}

std::optional<SubPacket> BuildSetActorSpeedBandsPacket(
    std::uint32_t          sourceActorId,
    std::span<const float> speeds,
    std::uint32_t          timestamp)
{
    // 8-byte bands precede a footer at offset 0x80 in the 0x88-byte body.
    if (speeds.size() * kSetActorSpeedBandSize > kSetActorSpeedFooterOffset)
    {
        return std::nullopt;
    }
    ByteWriter payload(kSetActorSpeedPayloadSize);
    for (std::size_t index = 0; index < speeds.size(); ++index)
    {
        if (!WriteSpeedEntry(payload, speeds[index], static_cast<std::uint32_t>(index)))
        {
            return std::nullopt;
        }
    }
    if (!WriteZeroBytes(payload, kSetActorSpeedFooterOffset - payload.Size()) || !payload.WriteUInt32(static_cast<std::uint32_t>(speeds.size())))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetActorSpeed,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
