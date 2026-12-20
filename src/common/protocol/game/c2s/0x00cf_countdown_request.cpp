#include "protocol/game/c2s/0x00cf_countdown_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace
{

inline constexpr std::size_t kCountdownRequestPayloadPrefixSize = 0x10;

inline constexpr std::size_t kCountdownSyncTimeOffset = 0x08;

// Retail request payload is 0x30 bytes: count, sync time, then a 32-byte span at 0x10 that
// the client sends all zero. Text position is unconfirmed. The span is read as NUL-terminated text.
inline constexpr std::size_t kCountdownTextOffset = 0x10;
inline constexpr std::size_t kCountdownTextMax    = 31;

} // namespace

bool CountdownRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

CountdownRequestPacketParseResult ParseCountdownRequestPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::CountdownRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kCountdownRequestPayloadPrefixSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                  lengthReader(subPacket.payload);
    std::optional<std::uint8_t> countdownLength = lengthReader.ReadUInt8();

    ByteReader syncReader(subPacket.payload);
    (void)syncReader.ReadBytes(kCountdownSyncTimeOffset);
    std::optional<std::uint64_t> syncTime = syncReader.ReadUInt64();
    if (!countdownLength.has_value() || !syncTime.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::string text;
    for (std::size_t index = kCountdownTextOffset;
         index < subPacket.payload.size() && index < kCountdownTextOffset + kCountdownTextMax;
         ++index)
    {
        const std::uint8_t byte = subPacket.payload[index];
        if (byte == 0)
        {
            break;
        }
        text.push_back(static_cast<char>(byte));
    }

    return { CountdownRequestPacket{ *countdownLength, *syncTime, std::move(text) }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
