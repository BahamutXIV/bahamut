#include "event_packet_harness.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <cstddef>

namespace bahamut::tests::harness
{
namespace
{

[[nodiscard]] bool WritePaddedAscii(
    bahamut::protocol::ByteWriter&   writer,
    std::string_view                 value,
    std::size_t                      width,
    const std::vector<std::uint8_t>& junkAfterTerminator)
{
    std::size_t index = 0;
    for (; index < value.size() && index < width; ++index)
    {
        if (!writer.WriteUInt8(static_cast<std::uint8_t>(value[index])))
        {
            return false;
        }
    }

    std::size_t junkIndex = 0;
    for (; index < width; ++index)
    {
        std::uint8_t fill = 0;
        if (index > value.size() && junkIndex < junkAfterTerminator.size())
        {
            fill = junkAfterTerminator[junkIndex];
            ++junkIndex;
        }

        if (!writer.WriteUInt8(fill))
        {
            return false;
        }
    }

    return true;
}

} // namespace

std::optional<bahamut::protocol::SubPacket> BuildEventStartPacket(
    std::uint32_t                    sessionId,
    std::uint32_t                    triggerActorId,
    std::uint32_t                    ownerActorId,
    std::uint32_t                    serverCodes,
    std::uint32_t                    unknown,
    std::uint8_t                     eventType,
    std::string_view                 eventName,
    const std::vector<std::uint8_t>& luaParams,
    const std::vector<std::uint8_t>& nameFieldJunk)
{
    bahamut::protocol::ByteWriter payload(0x11 + 0x20 + luaParams.size());
    if (!payload.WriteUInt32(triggerActorId) || !payload.WriteUInt32(ownerActorId) || !payload.WriteUInt32(serverCodes) || !payload.WriteUInt32(unknown) || !payload.WriteUInt8(eventType) || !WritePaddedAscii(payload, eventName, 0x20, nameFieldJunk) || !payload.WriteBytes(luaParams))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildEventUpdatePacket(
    std::uint32_t                    sessionId,
    std::uint32_t                    triggerActorId,
    std::uint32_t                    serverCodes,
    std::uint32_t                    unknown1,
    std::uint32_t                    unknown2,
    std::uint8_t                     eventType,
    const std::vector<std::uint8_t>& luaTail)
{
    bahamut::protocol::ByteWriter payload(0x11 + luaTail.size());
    if (!payload.WriteUInt32(triggerActorId) || !payload.WriteUInt32(serverCodes) || !payload.WriteUInt32(unknown1) || !payload.WriteUInt32(unknown2) || !payload.WriteUInt8(eventType) || !payload.WriteBytes(luaTail))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventUpdate),
        sessionId,
        payload.Bytes());
}

} // namespace bahamut::tests::harness
