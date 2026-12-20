#include "protocol/game/c2s/0x00ce_unknown_0xce.h"

#include "protocol/opcodes.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace bahamut::protocol::map
{

namespace
{

inline constexpr std::size_t kSceneNameOffset = 4;

} // namespace

bool Unknown0xCECommandPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

Unknown0xCECommandPacketParseResult ParseUnknown0xCECommandPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::Unknown0xCE))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    Unknown0xCECommandPacket packet;
    packet.operands = subPacket.payload;
    if (subPacket.payload.size() >= kSceneNameOffset)
    {
        packet.lifecycleSelector = static_cast<std::uint32_t>(subPacket.payload[0]) |
                                   (static_cast<std::uint32_t>(subPacket.payload[1]) << 8) |
                                   (static_cast<std::uint32_t>(subPacket.payload[2]) << 16) |
                                   (static_cast<std::uint32_t>(subPacket.payload[3]) << 24);
    }
    // The client sends short payloads that represent an empty scene name.
    if (subPacket.payload.size() <= kSceneNameOffset)
    {
        return { std::move(packet), PacketParseError::None };
    }

    // Wire layout is u32 flag followed by a first-NUL-terminated char[0x20].
    const std::uint8_t* begin = subPacket.payload.data() + kSceneNameOffset;
    const std::uint8_t* end   = subPacket.payload.data() + subPacket.payload.size();
    const std::uint8_t* nul   = std::find(begin, end, static_cast<std::uint8_t>(0));

    packet.sceneName.assign(reinterpret_cast<const char*>(begin), reinterpret_cast<const char*>(nul));
    return { std::move(packet), PacketParseError::None };
}

} // namespace bahamut::protocol::map
