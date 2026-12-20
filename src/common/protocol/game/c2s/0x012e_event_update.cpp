#include "protocol/game/c2s/0x012e_event_update.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"

#include <cstddef>
#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

namespace
{

inline constexpr std::size_t kEventPrefixSize = 0x11;

[[nodiscard]] std::vector<std::uint8_t> CopyBytes(std::span<const std::uint8_t> bytes)
{
    return { bytes.begin(), bytes.end() };
}

} // namespace

bool EventUpdatePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

EventUpdatePacketParseResult ParseEventUpdatePacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::EventUpdate))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() <= kEventPrefixSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> triggerActorId = reader.ReadUInt32();
    std::optional<std::uint32_t> serverCodes    = reader.ReadUInt32();
    std::optional<std::uint32_t> unknown1       = reader.ReadUInt32();
    std::optional<std::uint32_t> unknown2       = reader.ReadUInt32();
    std::optional<std::uint8_t>  eventType      = reader.ReadUInt8();
    if (!triggerActorId.has_value() || !serverCodes.has_value() || !unknown1.has_value() || !unknown2.has_value() || !eventType.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::span<const std::uint8_t> luaTail =
        std::span<const std::uint8_t>(subPacket.payload).subspan(kEventPrefixSize);
    std::optional<std::size_t> luaEnd = support::FindLuaParamTerminator(luaTail);
    if (!luaEnd.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return {
        EventUpdatePacket{
            *triggerActorId,
            *serverCodes,
            *unknown1,
            *unknown2,
            *eventType,
            CopyBytes(luaTail.subspan(0, *luaEnd + 1)) },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
