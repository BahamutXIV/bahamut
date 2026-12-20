#include "protocol/game/c2s/0x012f_actor_work_update.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

namespace
{

inline constexpr std::size_t kActorWorkUpdateActorSize = 0x04;

[[nodiscard]] std::optional<std::size_t> FindNullTerminator(
    std::span<const std::uint8_t> bytes,
    std::size_t                   limit)
{
    const std::size_t searchSize = std::min(bytes.size(), limit + 1);
    for (std::size_t index = 0; index < searchSize; ++index)
    {
        if (bytes[index] == 0)
        {
            return index;
        }
    }

    return std::nullopt;
}

} // namespace

bool ActorWorkUpdatePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

ActorWorkUpdatePacketParseResult ParseActorWorkUpdatePacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::ActorWorkUpdate))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() <= kActorWorkUpdateActorSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> actorId = reader.ReadUInt32();
    if (!actorId.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    // Bitfield requests carry a 0x09 marker plus the u16 window ahead of the
    // path; without the branch the window decodes as a one-byte path name and
    // the request is dropped.
    const bool isBitfield =
        subPacket.payload.size() >= kActorWorkUpdateBitfieldHeaderSize && subPacket.payload[kActorWorkUpdateActorSize] == kActorWorkUpdateBitfieldMarker;

    std::uint16_t bitFrom = 0;
    std::uint16_t bitTo   = 0;
    if (isBitfield)
    {
        std::optional<std::uint8_t>  marker = reader.ReadUInt8();
        std::optional<std::uint16_t> from   = reader.ReadUInt16();
        std::optional<std::uint16_t> to     = reader.ReadUInt16();
        if (!marker.has_value() || !from.has_value() || !to.has_value())
        {
            return { std::nullopt, PacketParseError::Incomplete };
        }

        bitFrom = *from;
        bitTo   = *to;
    }

    const std::size_t nameOffset =
        isBitfield ? kActorWorkUpdateBitfieldHeaderSize : kActorWorkUpdateActorSize;
    if (subPacket.payload.size() <= nameOffset)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::span<const std::uint8_t> nameBytes =
        std::span<const std::uint8_t>(subPacket.payload).subspan(nameOffset);
    std::optional<std::size_t> nameEnd = FindNullTerminator(nameBytes, kActorWorkUpdateNameLimit);
    if (!nameEnd.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return {
        ActorWorkUpdatePacket{ *actorId, support::ReadAsciiString(nameBytes, *nameEnd), isBitfield, bitFrom, bitTo },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
