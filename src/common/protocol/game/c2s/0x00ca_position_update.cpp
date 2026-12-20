#include "protocol/game/c2s/0x00ca_position_update.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

namespace
{

inline constexpr std::size_t kUpdatePlayerPositionPayloadPrefixSize = 0x1A;

} // namespace

bool UpdatePlayerPositionPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

UpdatePlayerPositionPacketParseResult ParseUpdatePlayerPositionPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::PositionUpdate))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kUpdatePlayerPositionPayloadPrefixSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> timestamp = reader.ReadUInt64();
    std::optional<float>         x         = reader.ReadFloat32();
    std::optional<float>         y         = reader.ReadFloat32();
    std::optional<float>         z         = reader.ReadFloat32();
    std::optional<float>         rotation  = reader.ReadFloat32();
    std::optional<std::uint16_t> moveState = reader.ReadUInt16();
    if (!timestamp.has_value() || !x.has_value() || !y.has_value() || !z.has_value() || !rotation.has_value() || !moveState.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    // A non-finite sample would reach the stored pose, persistence and peer
    // broadcasts; drop it before the session layer writes any state.
    if (!std::isfinite(*x) || !std::isfinite(*y) || !std::isfinite(*z) || !std::isfinite(*rotation))
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    return {
        UpdatePlayerPositionPacket{ *timestamp, *x, *y, *z, *rotation, *moveState },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
