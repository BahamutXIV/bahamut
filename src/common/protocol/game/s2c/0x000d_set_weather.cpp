#include "protocol/game/s2c/0x000d_set_weather.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <limits>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kSmallZoneInPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildSetWeatherPacket(
    std::uint32_t sourceActorId,
    std::uint32_t weatherId,
    std::uint32_t transitionTime,
    std::uint32_t timestamp)
{
    (void)sourceActorId;
    if (weatherId > std::numeric_limits<std::uint16_t>::max() ||
        transitionTime > std::numeric_limits<std::uint8_t>::max())
    {
        return std::nullopt;
    }
    std::uint64_t combined = static_cast<std::uint64_t>(
        static_cast<std::uint32_t>(weatherId) | (static_cast<std::uint32_t>(transitionTime) << 16));

    ByteWriter payload(kSmallZoneInPayloadSize);
    if (!payload.WriteUInt64(combined))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::SetWeather, 0, PadPayload(payload), timestamp);
}

} // namespace bahamut::protocol::map
