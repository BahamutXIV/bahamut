#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace bahamut::protocol::lobby
{

bool IsAscii(std::string_view value)
{
    return std::all_of(value.begin(), value.end(), [](char character)
                       {
                           return static_cast<unsigned char>(character) <= 0x7F;
                       });
}

bool WritePaddedAscii(ByteWriter& writer, std::string_view value, std::size_t size)
{
    if (!IsAscii(value) || value.size() > size)
    {
        return false;
    }

    std::vector<std::uint8_t> bytes;
    bytes.reserve(size);
    for (char character : value)
    {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }

    bytes.resize(size, 0);
    if (!writer.WriteBytes(bytes))
    {
        return false;
    }

    return true;
}

bool PadPayload(ByteWriter& writer)
{
    std::vector<std::uint8_t> padding(writer.Remaining(), 0);
    return writer.WriteBytes(padding);
}

bool WriteListHeader(ByteWriter& writer, std::uint64_t sequence, std::uint8_t listTracker, std::uint32_t count)
{
    return writer.WriteUInt64(sequence) && writer.WriteUInt8(listTracker) && writer.WriteUInt32(count) && writer.WriteUInt8(0) && writer.WriteUInt16(0);
}

std::optional<std::uint8_t> MakeListTracker(
    std::size_t maxPerPacket,
    std::size_t packetCount,
    std::size_t remainingCount)
{
    std::size_t cursor = maxPerPacket * 2 * packetCount;
    if (cursor > std::numeric_limits<std::uint8_t>::max())
    {
        return std::nullopt;
    }

    std::uint8_t listTracker = static_cast<std::uint8_t>(cursor);
    if (remainingCount <= maxPerPacket)
    {
        ++listTracker;
    }

    return listTracker;
}

std::optional<SubPacket> MakeLobbyGameMessage(
    LobbyOpcode       opcode,
    const ByteWriter& writer,
    std::uint32_t     timestamp)
{
    std::optional<SubPacket> packet = MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(opcode),
        kLobbyActorId,
        writer.Bytes(),
        timestamp);

    if (!packet.has_value())
    {
        return std::nullopt;
    }

    packet->header.targetId = kLobbyActorId;
    return packet;
}

std::optional<std::string> DecodeNullTrimmedAscii(std::span<const std::uint8_t> bytes)
{
    auto isNotNull = [](std::uint8_t value)
    {
        return value != 0;
    };

    auto begin = std::find_if(bytes.begin(), bytes.end(), isNotNull);
    auto end   = std::find_if(bytes.rbegin(), bytes.rend(), isNotNull).base();

    if (begin >= end)
    {
        return std::string();
    }

    std::string decoded;
    decoded.reserve(static_cast<std::size_t>(end - begin));

    for (auto it = begin; it != end; ++it)
    {
        if (*it > 0x7F)
        {
            return std::nullopt;
        }

        decoded.push_back(static_cast<char>(*it));
    }

    return decoded;
}

} // namespace bahamut::protocol::lobby
