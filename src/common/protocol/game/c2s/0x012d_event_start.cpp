#include "protocol/game/c2s/0x012d_event_start.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <cstddef>
#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

namespace
{

inline constexpr std::size_t kEventPrefixSize           = 0x11;
inline constexpr std::size_t kEventFixedStringFieldSize = 0x20;
// Retail captures (xivl-captures studies/c2s-012d-event-start) use only the 0x11 form: selector
// at 0x10, name at 0x11. The 0x18/0x19 form is an unverified live observation with no capture
// support, kept as a fallback. In that form the byte at 0x10 is field data, not the event type.
inline constexpr std::size_t kEventHashedTypeOffset = 0x18;
inline constexpr std::size_t kEventHashedPrefixSize = 0x19;

[[nodiscard]] bool IsPlausibleEventName(const std::string& value)
{
    if (value.empty())
    {
        return false;
    }
    for (char ch : value)
    {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '_';
        if (!ok)
        {
            return false;
        }
    }
    return true;
}

// The client marks an empty param list with a lone float tag at the head of the field, followed
// by zeros and unrelated stack bytes. A float32 param never holds zero.
[[nodiscard]] bool IsEmptyLuaParamMarker(std::span<const std::uint8_t> tail)
{
    if (tail.empty() || tail[0] != support::LUA_PARAM_FLOAT)
    {
        return false;
    }

    const bool zeroValue = tail.size() >= 5 && tail[1] == 0 && tail[2] == 0 && tail[3] == 0 && tail[4] == 0;
    return zeroValue || !support::FindLuaParamTerminator(tail).has_value();
}

[[nodiscard]] std::string ReadAsciiString(
    std::span<const std::uint8_t> bytes,
    std::size_t                   start,
    std::size_t                   end)
{
    std::string value;
    value.reserve(end - start);

    for (std::size_t index = start; index < end; ++index)
    {
        value.push_back(static_cast<char>(bytes[index]));
    }

    return value;
}

// The client may leave nonzero stack bytes after the first NUL in this field.
[[nodiscard]] std::string ReadFixedCString(
    std::span<const std::uint8_t> bytes,
    std::size_t                   start,
    std::size_t                   count)
{
    std::size_t end        = start + count;
    std::size_t terminator = start;
    while (terminator < end && bytes[terminator] != 0)
    {
        ++terminator;
    }

    return ReadAsciiString(bytes, start, terminator);
}

[[nodiscard]] std::vector<std::uint8_t> CopyBytes(std::span<const std::uint8_t> bytes)
{
    return { bytes.begin(), bytes.end() };
}

void TrimRight(std::string& value)
{
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r' || value.back() == ' '))
    {
        value.pop_back();
    }
}

} // namespace

bool EventStartPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

EventStartPacketParseResult ParseEventStartPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::EventStart))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() <= kEventPrefixSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> triggerActorId = reader.ReadUInt32();
    std::optional<std::uint32_t> ownerActorId   = reader.ReadUInt32();
    std::optional<std::uint32_t> serverCodes    = reader.ReadUInt32();
    std::optional<std::uint32_t> unknown        = reader.ReadUInt32();
    std::optional<std::uint8_t>  eventType      = reader.ReadUInt8();
    if (!triggerActorId.has_value() || !ownerActorId.has_value() || !serverCodes.has_value() || !unknown.has_value() || !eventType.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::span<const std::uint8_t> payload(subPacket.payload);
    std::string                   eventName;
    std::span<const std::uint8_t> luaTail;

    if (subPacket.payload.size() >= kEventPrefixSize + kEventFixedStringFieldSize)
    {
        eventName = ReadFixedCString(
            payload,
            kEventPrefixSize,
            kEventFixedStringFieldSize);
        luaTail = payload.subspan(kEventPrefixSize + kEventFixedStringFieldSize);

        // Unverified fallback: an empty name at 0x11 may be the 0x19 form. Apply it only when its
        // params tail also validates, so a false positive degrades to the empty-name path.
        if (eventName.empty() &&
            subPacket.payload.size() >= kEventHashedPrefixSize + kEventFixedStringFieldSize)
        {
            std::string hashedFormName = ReadFixedCString(
                payload,
                kEventHashedPrefixSize,
                kEventFixedStringFieldSize);
            std::span<const std::uint8_t> hashedFormTail = payload.subspan(
                kEventHashedPrefixSize + kEventFixedStringFieldSize);
            const bool tailValid = IsEmptyLuaParamMarker(hashedFormTail) ||
                                   support::FindLuaParamTerminator(hashedFormTail).has_value();
            if (IsPlausibleEventName(hashedFormName) && tailValid)
            {
                eventName = std::move(hashedFormName);
                luaTail   = hashedFormTail;
                // The type moves with the name; echoing the byte at 0x10 wedges the client's event.
                eventType = payload[kEventHashedTypeOffset];
            }
        }
    }
    else
    {
        std::optional<std::size_t> nameEnd = support::FindNullTerminator(payload, kEventPrefixSize);
        if (!nameEnd.has_value() || *nameEnd + 1 >= subPacket.payload.size())
        {
            return { std::nullopt, PacketParseError::Incomplete };
        }

        eventName = ReadAsciiString(payload, kEventPrefixSize, *nameEnd);
        luaTail   = payload.subspan(*nameEnd + 1);
    }

    if (luaTail.empty())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::vector<std::uint8_t> encodedLuaParams;
    std::vector<std::uint8_t> diagnosticPayload;
    if (!IsEmptyLuaParamMarker(luaTail))
    {
        std::optional<std::size_t> luaEnd = support::FindLuaParamTerminator(luaTail);
        if (luaEnd.has_value())
        {
            encodedLuaParams = CopyBytes(luaTail.subspan(0, *luaEnd + 1));
        }
        else if (!eventName.empty())
        {
            return { std::nullopt, PacketParseError::Incomplete };
        }
    }

    if (*eventType == kEventStartDiagnosticEventType && eventName.empty())
    {
        diagnosticPayload = CopyBytes(luaTail);
    }

    return {
        EventStartPacket{
            *triggerActorId,
            *ownerActorId,
            *serverCodes,
            *unknown,
            *eventType,
            std::move(eventName),
            std::move(encodedLuaParams),
            std::move(diagnosticPayload) },
        PacketParseError::None
    };
}

std::optional<std::string> ExtractEventStartDiagnosticText(const EventStartPacket& packet)
{
    if (packet.eventType != kEventStartDiagnosticEventType || !packet.eventName.empty() || packet.diagnosticPayload.empty())
    {
        return std::nullopt;
    }

    std::string text;
    text.reserve(packet.diagnosticPayload.size());
    for (std::uint8_t value : packet.diagnosticPayload)
    {
        if (value == 0)
        {
            continue;
        }

        if (value == '\n' || value == '\r')
        {
            text.push_back('\n');
            continue;
        }

        if (value >= 0x20 && value <= 0x7E)
        {
            text.push_back(static_cast<char>(value));
            continue;
        }

        if (!text.empty())
        {
            break;
        }
    }

    TrimRight(text);
    if (text.empty())
    {
        return std::nullopt;
    }

    return text;
}

} // namespace bahamut::protocol::map
