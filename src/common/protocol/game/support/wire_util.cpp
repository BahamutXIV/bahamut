#include "protocol/game/support/wire_util.h"

#include <algorithm>
#include <cstring>

namespace bahamut::protocol::game::support
{
namespace
{

[[nodiscard]] std::optional<std::size_t> Utf8SequenceLength(
    std::span<const std::uint8_t> bytes,
    std::size_t                   offset)
{
    const std::uint8_t lead = bytes[offset];
    if (lead <= 0x7F)
    {
        return 1;
    }

    std::size_t length = 0;
    if (lead >= 0xC2 && lead <= 0xDF)
    {
        length = 2;
    }
    else if (lead >= 0xE0 && lead <= 0xEF)
    {
        length = 3;
    }
    else if (lead >= 0xF0 && lead <= 0xF4)
    {
        length = 4;
    }
    else
    {
        return std::nullopt;
    }

    if (length > bytes.size() - offset)
    {
        return std::nullopt;
    }

    for (std::size_t index = 1; index < length; ++index)
    {
        const std::uint8_t byte = bytes[offset + index];
        if (byte < 0x80 || byte > 0xBF)
        {
            return std::nullopt;
        }
    }

    const std::uint8_t second = bytes[offset + 1];
    if ((lead == 0xE0 && second < 0xA0) ||
        (lead == 0xED && second > 0x9F) ||
        (lead == 0xF0 && second < 0x90) ||
        (lead == 0xF4 && second > 0x8F))
    {
        return std::nullopt;
    }

    return length;
}

} // namespace

std::vector<std::uint8_t> PadPayload(protocol::ByteWriter& writer)
{
    std::vector<std::uint8_t> payload(writer.Bytes().begin(), writer.Bytes().end());
    payload.resize(writer.Capacity(), 0);
    return payload;
}

bool WriteZeroBytes(protocol::ByteWriter& writer, std::size_t count)
{
    const std::vector<std::uint8_t> zeros(count, 0);
    return writer.WriteBytes(zeros);
}

bool WriteAsciiLimited(
    protocol::ByteWriter& writer,
    std::string_view      value,
    std::size_t           limit)
{
    const std::size_t count = std::min(value.size(), limit);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (!writer.WriteUInt8(static_cast<std::uint8_t>(value[index])))
        {
            return false;
        }
    }

    return true;
}

bool WriteAsciiLimitedToRemaining(
    protocol::ByteWriter& writer,
    std::string_view      value,
    std::size_t           limit)
{
    return WriteAsciiLimited(writer, value, std::min(limit, writer.Remaining()));
}

bool WriteFixedWidthTextRows(
    protocol::ByteWriter&             writer,
    std::span<const std::string_view> rows,
    std::size_t                       maxRows,
    std::size_t                       rowBytes)
{
    const std::size_t count = std::min(rows.size(), maxRows);
    for (std::size_t index = 0; index < count; ++index)
    {
        // The client reads each row to its NUL.
        if (!WriteAsciiLimited(writer, Utf8Truncated(rows[index], rowBytes - 1), rowBytes))
        {
            return false;
        }

        while (writer.Size() < (index + 1) * rowBytes)
        {
            if (!writer.WriteUInt8(0))
            {
                return false;
            }
        }
    }

    return true;
}

std::string ReadNulTerminatedText(std::span<const std::uint8_t> bytes)
{
    std::string result;
    for (std::uint8_t byte : bytes)
    {
        if (byte == 0)
        {
            break;
        }
        result.push_back(static_cast<char>(byte));
    }

    return result;
}

std::optional<std::size_t> FindNullTerminator(
    std::span<const std::uint8_t> bytes,
    std::size_t                   start)
{
    for (std::size_t index = start; index < bytes.size(); ++index)
    {
        if (bytes[index] == 0)
        {
            return index;
        }
    }

    return std::nullopt;
}

std::string ReadAsciiString(
    std::span<const std::uint8_t> bytes,
    std::size_t                   end)
{
    std::string value;
    value.reserve(end);

    for (std::size_t index = 0; index < end; ++index)
    {
        value.push_back(static_cast<char>(bytes[index]));
    }

    return value;
}

bool IsValidUtf8(std::span<const std::uint8_t> bytes)
{
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        std::optional<std::size_t> length = Utf8SequenceLength(bytes, offset);
        if (!length.has_value())
        {
            return false;
        }
        offset += *length;
    }

    return true;
}

std::optional<std::size_t> Utf8PrefixLength(
    std::string_view value,
    std::size_t      maxBytes)
{
    const auto*                         data = reinterpret_cast<const std::uint8_t*>(value.data());
    const std::span<const std::uint8_t> bytes(data, value.size());
    std::size_t                         offset = 0;
    std::size_t                         prefix = 0;
    while (offset < bytes.size())
    {
        std::optional<std::size_t> length = Utf8SequenceLength(bytes, offset);
        if (!length.has_value())
        {
            return std::nullopt;
        }
        offset += *length;
        if (offset <= maxBytes)
        {
            prefix = offset;
        }
    }

    return prefix;
}

std::string_view Utf8Truncated(
    std::string_view value,
    std::size_t      maxBytes)
{
    if (value.size() <= maxBytes)
    {
        return value;
    }

    std::size_t end = maxBytes;
    while (end > 0 && (static_cast<std::uint8_t>(value[end]) & 0xC0) == 0x80)
    {
        --end;
    }

    return value.substr(0, end);
}

std::string SanitizeUtf8(std::string_view value)
{
    const auto*                         data = reinterpret_cast<const std::uint8_t*>(value.data());
    const std::span<const std::uint8_t> bytes(data, value.size());
    std::string                         result;
    result.reserve(value.size());

    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const std::optional<std::size_t> length = Utf8SequenceLength(bytes, offset);
        if (length.has_value())
        {
            result.append(value.substr(offset, *length));
            offset += *length;
        }
        else
        {
            result.push_back('?');
            ++offset;
        }
    }

    return result;
}

bool CanWriteAt(
    std::span<const std::uint8_t> payload,
    std::size_t                   offset,
    std::size_t                   count)
{
    return offset <= payload.size() && count <= payload.size() - offset;
}

bool WriteUInt8At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint8_t               value)
{
    if (!CanWriteAt(payload, offset, 1))
    {
        return false;
    }

    payload[offset] = value;
    return true;
}

bool WriteUInt16At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint16_t              value)
{
    if (!CanWriteAt(payload, offset, sizeof(std::uint16_t)))
    {
        return false;
    }

    payload[offset]     = static_cast<std::uint8_t>(value & 0xFF);
    payload[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    return true;
}

bool WriteUInt32At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint32_t              value)
{
    if (!CanWriteAt(payload, offset, sizeof(std::uint32_t)))
    {
        return false;
    }

    payload[offset]     = static_cast<std::uint8_t>(value & 0xFF);
    payload[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    payload[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFF);
    payload[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFF);
    return true;
}

bool WriteUInt64At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint64_t              value)
{
    if (!CanWriteAt(payload, offset, sizeof(std::uint64_t)))
    {
        return false;
    }

    for (std::size_t index = 0; index < sizeof(std::uint64_t); ++index)
    {
        payload[offset + index] =
            static_cast<std::uint8_t>((value >> (8 * index)) & 0xFF);
    }

    return true;
}

bool WriteFloat32At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    float                      value)
{
    std::uint32_t encoded = 0;
    std::memcpy(&encoded, &value, sizeof(encoded));
    return WriteUInt32At(payload, offset, encoded);
}

void WriteAsciiLimitedAtUnchecked(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                limit,
    std::string_view           value)
{
    const std::size_t count = std::min(value.size(), limit);
    for (std::size_t index = 0; index < count; ++index)
    {
        payload[offset + index] = static_cast<std::uint8_t>(value[index]);
    }
}

void WriteAsciiLimitedAtTruncating(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                limit,
    std::string_view           value)
{
    // The last byte of the field stays NUL: the client reads names up to it.
    const std::size_t count = std::min(value.size(), limit == 0 ? 0 : limit - 1);
    for (std::size_t index = 0; index < count && offset + index < payload.size(); ++index)
    {
        payload[offset + index] = static_cast<std::uint8_t>(value[index]);
    }
}

bool WriteAsciiLimitedAtClamped(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                limit,
    std::string_view           value)
{
    if (offset > payload.size())
    {
        return false;
    }

    const std::size_t writable = std::min(limit, payload.size() - offset);
    const std::size_t count    = std::min(value.size(), writable);
    for (std::size_t index = 0; index < count; ++index)
    {
        payload[offset + index] = static_cast<std::uint8_t>(value[index]);
    }

    return true;
}

bool WriteNullTerminatedAsciiAt(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                fieldSize,
    std::string_view           value)
{
    if (value.size() >= fieldSize || !CanWriteAt(payload, offset, fieldSize))
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        payload[offset + index] = static_cast<std::uint8_t>(value[index]);
    }

    payload[offset + value.size()] = 0;
    return true;
}

} // namespace bahamut::protocol::game::support
