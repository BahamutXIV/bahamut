#include "protocol/game/s2c/0x0197_chocobo_grade.h"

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

} // namespace

std::optional<SubPacket> BuildChocoboGradePacket(
    std::uint32_t sourceActorId,
    std::uint8_t  chocoboAppearance,
    std::uint32_t rentalExpireTime,
    std::uint8_t  rentalMinutesLeft,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt32(rentalExpireTime) || !payload.WriteUInt8(rentalMinutesLeft) || !payload.WriteUInt8(chocoboAppearance))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::ChocoboGrade,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
