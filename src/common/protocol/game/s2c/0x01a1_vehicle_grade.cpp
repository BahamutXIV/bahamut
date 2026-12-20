#include "protocol/game/s2c/0x01a1_vehicle_grade.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kSmallPlayerPayloadSize = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildBooleanPlayerPacket(
    MapServerOpcode opcode,
    std::uint32_t   sourceActorId,
    bool            value,
    std::uint32_t   timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt8(value ? 1 : 0))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(opcode, sourceActorId, PadPayload(payload), timestamp);
}

} // namespace

std::optional<SubPacket> BuildVehicleGradePacket(
    std::uint32_t sourceActorId,
    bool          hasGoobbue,
    std::uint32_t timestamp)
{
    return BuildBooleanPlayerPacket(
        MapServerOpcode::VehicleGrade,
        sourceActorId,
        hasGoobbue,
        timestamp);
}

} // namespace bahamut::protocol::map
