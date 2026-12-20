#include "protocol/game/c2s/0x00cc_lock_target.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

namespace
{

inline constexpr std::size_t kTargetStatePayloadPrefixSize = 0x08;

} // namespace

bool LockTargetPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

LockTargetPacketParseResult ParseLockTargetPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::LockTarget))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kTargetStatePayloadPrefixSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> actorId  = reader.ReadUInt32();
    std::optional<std::uint32_t> otherVal = reader.ReadUInt32();
    if (!actorId.has_value() || !otherVal.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { LockTargetPacket{ *actorId, *otherVal }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
