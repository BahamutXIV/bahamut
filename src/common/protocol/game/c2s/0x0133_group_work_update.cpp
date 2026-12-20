#include "protocol/game/c2s/0x0133_group_work_update.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

namespace
{

inline constexpr std::size_t kGroupWorkUpdateGroupIdSize = 0x08;

[[nodiscard]] std::optional<std::size_t> FindNullTerminator(std::span<const std::uint8_t> bytes)
{
    for (std::size_t index = 0; index < bytes.size(); ++index)
    {
        if (bytes[index] == 0)
        {
            return index;
        }
    }

    return std::nullopt;
}

} // namespace

bool GroupWorkUpdatePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

GroupWorkUpdatePacketParseResult ParseGroupWorkUpdatePacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::GroupWorkUpdate))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() <= kGroupWorkUpdateGroupIdSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> groupId = reader.ReadUInt64();
    if (!groupId.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::span<const std::uint8_t> workStringBytes =
        std::span<const std::uint8_t>(subPacket.payload).subspan(kGroupWorkUpdateGroupIdSize);
    std::optional<std::size_t> workStringEnd = FindNullTerminator(workStringBytes);
    if (!workStringEnd.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return {
        GroupWorkUpdatePacket{ *groupId, support::ReadAsciiString(workStringBytes, *workStringEnd) },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
