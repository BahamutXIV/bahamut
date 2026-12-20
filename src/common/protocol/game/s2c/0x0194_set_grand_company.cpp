#include "protocol/game/s2c/0x0194_set_grand_company.h"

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

std::optional<SubPacket> BuildSetGrandCompanyPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  currentAllegiance,
    std::uint8_t  rankLimsa,
    std::uint8_t  rankGridania,
    std::uint8_t  rankUldah,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt8(currentAllegiance) || !payload.WriteUInt8(rankLimsa) || !payload.WriteUInt8(rankGridania) || !payload.WriteUInt8(rankUldah))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetGrandCompany,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
